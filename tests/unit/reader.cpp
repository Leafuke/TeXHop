#include "app/reader_client.hpp"
#include "core/selection.hpp"
#include "fake_port.hpp"
#include <thread>
#include <format>

namespace {
using namespace texhop;
using namespace texhop::reader;
using namespace std::chrono_literals;

TEST(T114) {
    RequestHeader h{11,1,12,123,1,0,0,2000};
    CHECK(valid(h));
    Response r{11,1,12,1337,123,0,30,0,0,123};
    CHECK(valid(r,h));
    for (auto field:{&Response::generation,&Response::job,&Response::attempt}) {
        auto other=r;
        ++(other.*field);
        CHECK(!valid(other,h));
    }
    r.text_units=UINT_MAX;
    CHECK(!valid(r,h));
    r.text_units=0;
    r.html_bytes=UINT_MAX;
    CHECK(!valid(r,h));
    r.html_bytes=0;
    r.source[255]=L'z';
    CHECK(!valid(r,h));
    h.names=257;
    CHECK(!valid(h));
}
TEST(T115) {
    Client client;
    auto read=[&](unsigned job) {
        return client.read(Request{job,Mode::Auto,17},Clock::now()+2s);
    };
    auto a=read(1);
    if (!a) std::printf("IPC failed: %d last error=%lu\n",int(a.error()),GetLastError());
    CHECK(a && a->original==testing::input && a->source_exe==L"ChatGPT.exe");
    CHECK(read(9003).error()==ClipboardError::Protected);
    CHECK(read(9004).value().needs_confirmation());
    CHECK(read(9005).value().snapshot_seq==18);
    CHECK(read(9006).value().has_html());
    const auto extra=read(9007);
    const ClipboardFormats formats{.text=true,.html=true,.unknown=true,.metafile=true};
    CHECK(extra && extra->has_html() && extra->risk==FormatRisk::Additional &&
          extra->format_mask==formats.mask());
    CHECK(!client.restarts());
    auto list=std::make_shared<SourcePolicy>();
    list->scope=SourcePolicy::Scope::Include;
    list->names={L"Other.exe"};
    CHECK(client.read(Request{8,Mode::Auto,17,{},{},list},Clock::now()+2s).error()==ClipboardError::SourceDenied);
    CHECK(client.read(Request{9,Mode::Manual,17,{},{},list},Clock::now()+2s).has_value());
    // Exercise a cold reader handshake in both modes, including Debug CRT builds.
    for (auto mode:{Mode::Manual,Mode::Auto}) {
        Client cold;
        auto sample=cold.read(Request{9009,mode,17},Clock::now()+2s);
        CHECK(sample);
        auto input=prepare_selection(*sample);
        CHECK(input);
        auto result=input->convert();
        CHECK(result && result->converted()==2);
    }
}
TEST(T116) {
    Client c;
    auto get=[&](unsigned job,std::chrono::milliseconds time=2s) {
        return c.read(Request{job,Mode::Manual,21},Clock::now()+time);
    };
    CHECK(get(1));
    auto t=Clock::now();
    CHECK(get(9001,150ms).error()==ClipboardError::ReadTimeout);
    CHECK(!c.running() && Clock::now()-t<2s);
    CHECK(get(2) && c.restarts()==1);
    CHECK(get(9002).error()==ClipboardError::ReaderFailed);
    CHECK(get(3) && c.restarts()==2);
    for (int i=0;i<3;++i) CHECK(get(9002).error()==ClipboardError::ReaderFailed);
    CHECK(get(4).error()==ClipboardError::ServicePaused);
}
TEST(T117) {
    Client c;
    CHECK(c.read(Request{1,Mode::Auto,23},Clock::now()+2s));
    std::stop_source stop;
    std::jthread cancel([&]{ Sleep(30); stop.request_stop(); });
    auto r=c.read(Request{9001,Mode::Auto,25,{},stop.get_token()},Clock::now()+2s);
    CHECK(!r && r.error()==ClipboardError::Cancelled);
    CHECK(c.read(Request{2,Mode::Auto,26},Clock::now()+2s));
}
TEST(T118) {
    Scheduler s;
    auto job=s.submit(Mode::Auto,1);
    auto r=s.take();
    CHECK(r && r->deadline==r->submitted+4s);
    CHECK(!s.begin_commit(job,*r->deadline));
    CHECK(s.submit(Mode::Auto,2));
    CHECK(r->stop.stop_requested() && s.superseded(job));
}
}

TEST(T133) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    wil::unique_handle map(CreateFileMappingW(INVALID_HANDLE_VALUE,&inherit,PAGE_READWRITE,0,sizeof(DWORD),nullptr));
    wil::unique_handle event(CreateEventW(&inherit,FALSE,FALSE,nullptr));
    CHECK(map && event);
    wil::unique_mapview_ptr<DWORD> pid(static_cast<DWORD*>(MapViewOfFile(map.get(),FILE_MAP_READ,0,0,sizeof(DWORD))));
    CHECK(pid);
    wchar_t path[32768]{};
    CHECK(GetModuleFileNameW(nullptr,path,32768));
    auto args=std::format(L"\"{}\" --test-reader-parent {} {}",path,
                    reinterpret_cast<UINT_PTR>(map.get()),reinterpret_cast<UINT_PTR>(event.get()));
    PROCESS_INFORMATION created{};
    STARTUPINFOW info{sizeof(info)};
    CHECK(CreateProcessW(path,args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&info,&created));
    wil::unique_handle parent(created.hProcess),thread(created.hThread);
    auto until=Clock::now()+5s;
    while (WaitForSingleObject(parent.get(),10)==WAIT_TIMEOUT && !*pid && Clock::now()<until) {}
    CHECK(*pid);
    wil::unique_handle reader(OpenProcess(SYNCHRONIZE,FALSE,*pid));
    CHECK(reader && WaitForSingleObject(reader.get(),0)==WAIT_TIMEOUT);
    CHECK(SetEvent(event.get()) && WaitForSingleObject(parent.get(),3000)==WAIT_OBJECT_0);
    DWORD code{};
    CHECK(GetExitCodeProcess(parent.get(),&code) && !code);
    CHECK(WaitForSingleObject(reader.get(),3000)==WAIT_OBJECT_0);
}

TEST(T134) {
    using namespace texhop;
    using namespace std::chrono_literals;
    reader::Client client;
    auto before=Clock::now();
    Request request{1,Mode::Manual,21};
    CHECK(client.read(request,before-1ms).error()==ClipboardError::ReadTimeout);
    CHECK(!client.running());
    CHECK(client.read(request,Clock::now()+2s));
    const auto pid=client.pid();
    CHECK(pid);
    wil::unique_handle child(OpenProcess(SYNCHRONIZE,FALSE,pid));
    client.close();
    CHECK(child && WaitForSingleObject(child.get(),2000)==WAIT_OBJECT_0);
    CHECK(!client.running() && client.read(request,Clock::now()+2s));
}

TEST(T225) {
    using namespace texhop;
    using namespace std::chrono_literals;
    reader::Client client;
    Request r{9010,Mode::Auto,42};
    auto run=[&]{return client.read(r,Clock::now()+2s);};
    CHECK(run().error()==ClipboardError::NoMath);
    r.collect=true;
    auto sample=run();
    CHECK(sample && sample->skipped==ClipboardError::NoMath && sample->original==L"plain sample");
    CHECK(sample->capture_allowed && sample->format_names.names.starts_with(L"CF_UNICODETEXT"));
    r.job_id=9008;
    sample=run();
    CHECK(sample && sample->has_html() && sample->skipped==ClipboardError::AlreadyStructured);
    r.job_id=9003;
    CHECK(run().error()==ClipboardError::Protected);
    ReadDetail detail{};
    r.read_detail=&detail;
    r.job_id=9011;
    CHECK(run().error()==ClipboardError::SourceDenied && detail==ReadDetail::SourceUnknown);
    r.mode=Mode::Manual;
    sample=run();
    CHECK(sample && !sample->capture_allowed && sample->format_names.names.empty() && sample->source_exe.empty());
    r.mode=Mode::Auto;
    r.job_id=5;
    auto policy=std::make_shared<SourcePolicy>();
    policy->names={L"ChatGPT.exe"};
    policy->scope=SourcePolicy::Scope::Exclude;
    r.sources=policy;
    CHECK(run().error()==ClipboardError::SourceDenied && detail==ReadDetail::Excluded);
    r.mode=Mode::Manual;
    sample=run();
    CHECK(sample && sample->original==testing::input && !sample->capture_allowed && sample->format_names.names.empty());
    r.job_id=9010;
    CHECK(run().error()==ClipboardError::NoMath && detail==ReadDetail::Excluded);
    r.job_id=5;
    r.mode=Mode::Auto;
    policy->names.clear();
    policy->scope=SourcePolicy::Scope::Include;
    CHECK(run().error()==ClipboardError::SourceDenied && detail==ReadDetail::NotListed);
    r.mode=Mode::Manual;
    sample=run();
    CHECK(sample && !sample->capture_allowed && sample->format_names.names.empty());
    policy->names={L"chatgpt.EXE"};
    sample=run();
    CHECK(sample && sample->capture_allowed && sample->format_names.names.starts_with(L"CF_UNICODETEXT"));
    r.collect=false;
    sample=run();
    CHECK(sample && !sample->capture_allowed && sample->format_names.names.empty());
    r.sources={};
    r.job_id=9002;
    CHECK(run().error()==ClipboardError::ReaderFailed && detail==ReadDetail::Exit);
}
TEST(T226) {
    using namespace texhop;
    reader::RequestHeader h{1,1,1,42,0,0,0,2000};
    reader::Response r{1,1,1,123,42,0,12,0,0,1};
    r.format_units=1;
    CHECK(!reader::valid(r,h));
    h.collect=1;
    CHECK(!reader::valid(r,h));
    r.capture_allowed=1;
    CHECK(!reader::valid(r,h));
    constexpr std::wstring_view app=L"test.exe";
    std::copy_n(app.data(),app.size(),r.source);
    CHECK(reader::valid(r,h));
    h.collect=0;
    CHECK(!reader::valid(r,h));
    h.collect=1;
    r.capture_allowed=2;
    CHECK(!reader::valid(r,h));
    r.capture_allowed=1;
    r.format_units=max_format_units+1;
    CHECK(!reader::valid(r,h));
    r.format_units=1;
    r.skipped=unsigned(ClipboardError::Protected);
    CHECK(!reader::valid(r,h));
    r.skipped=0;
    r.status=unsigned(ClipboardError::ReadFailed);
    CHECK(!reader::valid(r,h));
    r.format_units=r.text_units=0;
    r.source[0]=0;
    CHECK(!reader::valid(r,h));
    r.capture_allowed=0;
    CHECK(reader::valid(r,h));
}
