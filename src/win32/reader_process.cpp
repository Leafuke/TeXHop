#include "app/reader_client.hpp"
#include "win32/clipboard.hpp"
#include <shellapi.h>
#include <tlhelp32.h>
#include <cstring>

namespace texhop::reader {
namespace {
bool parent_matches(HANDLE parent) {
    DWORD pid=GetProcessId(parent);
    if (!pid || WaitForSingleObject(parent,0)!=WAIT_TIMEOUT) return false;
    wil::unique_hfile snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    PROCESSENTRY32W entry{sizeof(entry)};
    if (!snapshot || !Process32FirstW(snapshot.get(),&entry)) return false;
    do {
        if (entry.th32ProcessID==GetCurrentProcessId()) break;
    } while (Process32NextW(snapshot.get(),&entry));
    if (entry.th32ProcessID!=GetCurrentProcessId() || entry.th32ParentProcessID!=pid) return false;
    std::wstring image(32768,L'\0'),ours(32768,L'\0');
    DWORD n=static_cast<DWORD>(image.size()),m=static_cast<DWORD>(ours.size());
    return QueryFullProcessImageNameW(parent,0,image.data(),&n) &&
        QueryFullProcessImageNameW(GetCurrentProcess(),0,ours.data(),&m) && n && n==m && n<image.size() &&
        CompareStringOrdinal(image.data(),static_cast<int>(n),ours.data(),static_cast<int>(m),TRUE)==CSTR_EQUAL;
}
bool serve(WinClipboard* clipboard,Read injected,Channel& wire,std::uint64_t generation) {
    const auto h=wire.request;
    if (!valid(h) || h.generation!=generation) return false;
    auto policy=std::make_shared<SourcePolicy>();
    policy->scope=static_cast<SourcePolicy::Scope>(h.scope);
    for (unsigned i=0;i<h.names;++i) {
        const auto& name=wire.names[i];
        if (name[max_app_units] || !valid_app(name)) return false;
        policy->names.emplace_back(name);
    }
    auto& r=wire.reply;
    r={};
    r.job=h.job;
    r.attempt=h.attempt;
    r.generation=generation;
    Request req{h.job,static_cast<Mode>(h.mode),h.seq,
                Clock::now()+std::chrono::milliseconds(h.timeout_ms),{},policy};
    req.wps=h.wps!=0;
    req.collect=h.collect!=0;
    ReadDetail detail{};
    req.read_detail=&detail;
    auto result=injected ? injected(req) : clipboard->read(req); // closes the session before copying anything to IPC
    if (!result) {
        r.detail=unsigned(detail);
        r.status=unsigned(result.error());
        return true;
    }
    const auto& s=*result;
    const auto bytes=s.original.size()*sizeof(wchar_t);
    if (s.original.size()>max_text || s.html_backup.size()>max_cf_html_bytes ||
        bytes+s.html_backup.size()>capacity || s.source_exe.size()>max_app_units) return false;
    if (s.capture_allowed) {
        if (!req.collect || !policy->allows(s.source_exe)) return false;
        r.capture_allowed=1;
        if (s.format_names.names.size()>max_format_units) return false;
        r.format_units=static_cast<unsigned>(s.format_names.names.size());
        r.incomplete=s.format_names.incomplete;
        std::copy_n(s.format_names.names.data(),r.format_units,wire.formats);
        r.no_text=!s.text_present;
        r.dedicated=s.dedicated;
        r.skipped=unsigned(s.skipped);
    }
    r.seq=s.snapshot_seq;
    r.owner=s.owner;
    r.format_mask=s.format_mask;
    r.flags=unsigned(s.history_requested)+2u*s.cloud_requested+(unsigned(s.risk)<<2);
    r.text_units=static_cast<unsigned>(s.original.size());
    r.html_bytes=static_cast<unsigned>(s.html_backup.size());
    std::memcpy(r.source,s.source_exe.c_str(),(s.source_exe.size()+1)*sizeof(wchar_t));
    std::memcpy(wire.payload,s.original.data(),bytes);
    if (r.html_bytes) std::memcpy(wire.payload+bytes,s.html_backup.data(),r.html_bytes);
    return true;
}
}
int run(bool require_isolation,Read injected) noexcept try {
    int argc{};
    auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!args) return 2;
    auto cleanup=wil::scope_exit([&]{LocalFree(args);});
    if (argc!=6 || args[1]!=option) return 2;
    HANDLE handles[4]{};
    for (int i=0;i<4;++i) {
        wchar_t* end{};
        handles[i]=reinterpret_cast<HANDLE>(wcstoull(args[i+2],&end,10));
        DWORD flags{};
        if (!handles[i] || *end || !GetHandleInformation(handles[i],&flags) ||
            !(flags&HANDLE_FLAG_INHERIT)) return 2;
    }
    if (!parent_matches(handles[3])) return 3;
    wil::unique_mapview_ptr<Channel> wire(static_cast<Channel*>(
        MapViewOfFile(handles[0],FILE_MAP_ALL_ACCESS,0,0,sizeof(Channel))));
    if (!wire || wire->protocol!=version || !wire->generation || wire->desktop[511] ||
        wire->parent_pid!=GetProcessId(handles[3]) || wire->desktop!=desktop_name()) return 4;
    if (require_isolation) {
        USEROBJECTFLAGS flags{};
        DWORD bytes{};
        if (!GetUserObjectInformationW(GetProcessWindowStation(),UOI_FLAGS,&flags,sizeof(flags),&bytes) ||
            (flags.dwFlags&WSF_VISIBLE) || !desktop_name().ends_with(L"\\TeXHopTest")) return 5;
    }
    const auto generation=wire->generation;
    wil::unique_hwnd window(CreateWindowExW(0,L"STATIC",L"TeXHop.Reader",0,0,0,0,0,
        HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr));
    if (!window) return 6;
    std::unique_ptr<WinClipboard> source;
    if (!injected) source=std::make_unique<WinClipboard>(window.get());
    HANDLE events[]{handles[3],handles[1]};
    for (;;) {
        const auto code=MsgWaitForMultipleObjectsEx(2,events,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (code==WAIT_OBJECT_0) return 0;
        if (code==WAIT_OBJECT_0+2) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        } else if (code!=WAIT_OBJECT_0+1 || !serve(source.get(),injected,*wire,generation) ||
                   !SetEvent(handles[2])) return 7;
    }
} catch (...) {return 8;}
} // namespace texhop::reader
