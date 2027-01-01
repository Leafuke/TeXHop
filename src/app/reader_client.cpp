#include "app/reader_client.hpp"
#include <algorithm>
#include <format>
#include <cstring>

namespace texhop::reader {
using namespace std::chrono_literals;

std::wstring desktop_name() {
    auto name=[](HANDLE object) {
        wchar_t value[250]{};
        DWORD size{};
        if (!GetUserObjectInformationW(object,UOI_NAME,value,sizeof(value),&size))
            throw std::runtime_error("Desktop unavailable");
        return std::wstring(value);
    };
    return name(GetProcessWindowStation())+L"\\"+name(GetThreadDesktop(GetCurrentThreadId()));
}

Client::~Client() { close(); }
void Client::close() noexcept {
    // Closing our non-inherited job terminates only this read-only helper.
    job_.reset();
    if (process_) WaitForSingleObject(process_.get(),200);
    process_.reset();
    channel_.reset();
    mapping_.reset();
    request_.reset();
    response_.reset();
    cancel_.reset();
}
void Client::fault() noexcept {
    close();
    if (++failures_>=3) retry_=Clock::now()+5s;
}

bool Client::start() {
    if (process_) {
        if (WaitForSingleObject(process_.get(),0)==WAIT_TIMEOUT) return true;
        close();
    }
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    job_.reset(CreateJobObjectW(nullptr,nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job_ || !SetInformationJobObject(job_.get(),JobObjectExtendedLimitInformation,
                                           &limits,sizeof(limits))) return false;
    mapping_.reset(CreateFileMappingW(INVALID_HANDLE_VALUE,&inherit,PAGE_READWRITE,0,sizeof(Channel),nullptr));
    request_.reset(CreateEventW(&inherit,FALSE,FALSE,nullptr));
    response_.reset(CreateEventW(&inherit,FALSE,FALSE,nullptr));
    cancel_.reset(CreateEventW(nullptr,TRUE,FALSE,nullptr));
    wil::unique_handle parent(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,TRUE,GetCurrentProcessId()));
    if (!mapping_ || !request_ || !response_ || !cancel_ || !parent) return false;
    channel_.reset(static_cast<Channel*>(MapViewOfFile(mapping_.get(),FILE_MAP_ALL_ACCESS,0,0,sizeof(Channel))));
    if (!channel_) return false;
    auto desktop=desktop_name();
    channel_->protocol=version;
    channel_->generation=++generation_;
    channel_->parent_pid=GetCurrentProcessId();
    // The reader checks the final slot before treating this as a string.
    // Debug CRT wcscpy_s can fill the unused tail with nonzero bytes.
    if (desktop.size()>=std::size(channel_->desktop)) return false;
    std::copy_n(desktop.c_str(),desktop.size()+1,channel_->desktop);
    std::wstring path(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if (!n || n>=path.size()) return false;
    path.resize(n);
    HANDLE shared[]{mapping_.get(),request_.get(),response_.get(),parent.get()};
    auto cmd=std::format(L"\"{}\" {} {} {} {} {}",path,option,
        reinterpret_cast<UINT_PTR>(shared[0]),reinterpret_cast<UINT_PTR>(shared[1]),
        reinterpret_cast<UINT_PTR>(shared[2]),reinterpret_cast<UINT_PTR>(shared[3]));
    SIZE_T bytes{};
    InitializeProcThreadAttributeList(nullptr,2,0,&bytes);
    std::vector<std::byte> storage(bytes);
    auto attrs=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attrs,2,0,&bytes)) return false;
    auto cleanup=wil::scope_exit([&]{DeleteProcThreadAttributeList(attrs);});
    HANDLE job=job_.get();
    if (!UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,shared,sizeof(shared),nullptr,nullptr) ||
        !UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_JOB_LIST,&job,sizeof(job),nullptr,nullptr)) return false;
    STARTUPINFOEXW info{};
    info.StartupInfo.cb=sizeof(info);
    info.StartupInfo.lpDesktop=desktop.data();
    info.StartupInfo.dwFlags=STARTF_USESHOWWINDOW;
    info.StartupInfo.wShowWindow=SW_HIDE;
    info.lpAttributeList=attrs;
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT|CREATE_NO_WINDOW,
                        nullptr,nullptr,&info.StartupInfo,&child)) return false;
    process_.reset(child.hProcess);
    CloseHandle(child.hThread);
    ++launches_;
    return true;
}

void Client::warm() noexcept try {
    if (Clock::now()>=retry_ && !start()) fault();
} catch (...) { fault(); }

std::expected<Snapshot,ClipboardError> Client::read(const Request& req,Clock::time_point deadline) try {
    using enum ClipboardError;
    if (req.read_detail) *req.read_detail=ReadDetail::None;
    auto fail=[&](ReadDetail why, ClipboardError error=ReaderFailed) {
        if (req.read_detail) *req.read_detail=why;
        return std::unexpected(error);
    };
    if (req.stop.stop_requested()) return std::unexpected(Cancelled);
    if (Clock::now()<retry_) return std::unexpected(ServicePaused);
    if (Clock::now()>=deadline) return std::unexpected(ReadTimeout);
    if (!start()) {
        fault();
        return fail(ReadDetail::Start);
    }
    if (Clock::now()>=deadline) return std::unexpected(ReadTimeout);
    auto& wire=*channel_;
    const auto timeout=std::clamp(std::chrono::ceil<std::chrono::milliseconds>(deadline-Clock::now()),1ms,budget::read);
    RequestHeader h{req.job_id,generation_,++attempt_,req.request_seq,unsigned(req.mode),0,0,
                    static_cast<std::uint32_t>(timeout.count())};
    // Only the MathML eligibility bit crosses into the read-only process.
    h.wps=req.native_math();
    h.collect=req.collect;
    if (req.sources) {
        h.scope=unsigned(req.sources->scope);
        for (const auto& name:req.sources->names) {
            if (h.names==max_source_apps || !valid_app(name)) return fail(ReadDetail::PolicyInvalid,SourceDenied);
            std::copy_n(name.c_str(),name.size()+1,wire.names[h.names++]);
        }
    }
    wire.request=h;
    wire.reply={};
    ResetEvent(cancel_.get());
    if (!SetEvent(request_.get())) { fault(); return fail(ReadDetail::Signal); }
    bool cancelled=false;
    auto wait=[&]() -> DWORD {
        std::stop_callback on_stop(req.stop,[&]{SetEvent(cancel_.get());});
        const HANDLE handles[]{response_.get(),process_.get(),cancel_.get()};
        for (;;) {
            const auto left=std::chrono::ceil<std::chrono::milliseconds>(deadline-Clock::now());
            if (left<=0ms) return WAIT_TIMEOUT;
            const DWORD count=cancelled ? 2u : 3u;
            auto code=MsgWaitForMultipleObjectsEx(count,handles,static_cast<DWORD>(left.count()),
                                                   QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (code==WAIT_OBJECT_0+count) {
                MSG message{};
                while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
            } else if (code==WAIT_OBJECT_0+2) {
                // Let an ordinary in-flight read drain without churning processes.
                cancelled=true;
                deadline=std::min(deadline,Clock::now()+100ms);
            } else return code;
        }
    };
    const auto code=wait();
    if (code!=WAIT_OBJECT_0 || !valid(wire.reply,h)) {
        if (req.stop.stop_requested()) { close(); return std::unexpected(Cancelled); }
        fault();
        if (code==WAIT_TIMEOUT) return std::unexpected(ReadTimeout);
        return fail(code==WAIT_OBJECT_0 ? ReadDetail::Protocol :
                    code==WAIT_OBJECT_0+1 ? ReadDetail::Exit : ReadDetail::Wait);
    }
    const auto& r=wire.reply;
    const auto length=r.text_units*sizeof(wchar_t)+r.html_bytes;
    auto wipe=wil::scope_exit([&]{
        SecureZeroMemory(wire.payload,length);
        SecureZeroMemory(wire.formats,r.format_units*sizeof(wchar_t));
        SecureZeroMemory(&wire.reply,sizeof(wire.reply));
        SecureZeroMemory(wire.names,sizeof(wire.names[0])*h.names);
    });
    failures_=0;
    if (req.stop.stop_requested()) return std::unexpected(Cancelled);
    if (Clock::now()>=deadline || r.status==unsigned(Expired)) return std::unexpected(ReadTimeout);
    if (r.status) return fail(static_cast<ReadDetail>(r.detail),static_cast<ClipboardError>(r.status));
    if (r.capture_allowed && req.sources && !req.sources->allows(r.source))
        return fail(ReadDetail::Protocol);
    Snapshot s;
    s.capture_allowed=r.capture_allowed!=0;
    s.text_present=!r.no_text;
    s.skipped=static_cast<ClipboardError>(r.skipped);
    s.dedicated=r.dedicated!=0;
    s.format_names.incomplete=r.incomplete!=0;
    s.format_names.names.assign(wire.formats,r.format_units);
    s.job_id=req.job_id;
    s.request_seq=req.request_seq;
    s.snapshot_seq=r.seq;
    s.history_requested=(r.flags&1)!=0;
    s.cloud_requested=(r.flags&2)!=0;
    s.risk=static_cast<FormatRisk>(r.flags>>2);
    s.owner=r.owner;
    s.format_mask=r.format_mask;
    s.original.resize(r.text_units);
    std::memcpy(s.original.data(),wire.payload,r.text_units*sizeof(wchar_t));
    s.html_backup.assign(wire.payload+r.text_units*sizeof(wchar_t),wire.payload+length);
    s.source_exe=r.source;
    return s;
} catch (...) {
    if (req.read_detail) *req.read_detail=ReadDetail::Internal;
    fault();
    return std::unexpected(ClipboardError::ReaderFailed);
}
} // namespace texhop::reader
