#include "app/report_package.hpp"
#include "app/report_jobs.hpp"
#include "fake_port.hpp"
#include <array>
#include <fstream>
#include <format>

namespace {
using namespace texhop;
using namespace texhop::diagnostics;
namespace fs=std::filesystem;

Event sample() {
    Snapshot snapshot{};
    snapshot.original=L"secretNote $x$ x²";
    snapshot.html_backup=encode_cf_html(
        "<a href='https://example.invalid/private'>secretNote</a> $x$ <span data-math-source='x^3'>x²</span>").value();
    Report result;
    result.source_exe=L"private.exe";
    result.sequence=987654321;
    result.commit.job_id=3456789;
    result.profile=inspection::inspect(snapshot).value();
    result.render_attempted=true;
    result.read_attempted=true;
    return summarize(result);
}
TEST(T90) {
    auto e=sample();
    const std::array events{e,Event{}};
    Package plain(events,false);
    plain.configure(Target::OneNote,Symptom::WrongMath);
    auto view=plain.preview();
    CHECK(plain.cases()==0 && view.contains(L"onenote") && view.contains(L"wrong-math"));
    CHECK(view.contains(L"source-mismatch") && view.contains(L"exponent"));
    CHECK(view.contains(L"\"first\":2") && !view.contains(L"input.txt"));
    Package enhanced(events,true);
    CHECK(enhanced.cases()==1);
    view=enhanced.preview();
    CHECK(view.contains(L"cases/case-001/input.cfhtml") && view.contains(L"expected.json"));
    for (auto denied:{L"secretNote",L"x^3",L"x²",L"example.invalid",L"private",L"987654321",L"3456789"})
        CHECK(!view.contains(denied));
    auto altered=*e.profile;
    altered.structure=inspection::Structure::KaTeX;
    CHECK(!inspection::synthesize(altered));
    CHECK(inspection::expectation(altered)!=inspection::expectation(*e.profile));
}
TEST(T91) {
    // A new task or clipboard version must not alter an open preview.
    std::array list{sample()};
    Package zip(list,true);
    const auto preview=zip.preview();
    list[0]=Event{};
    CHECK(preview==zip.preview());
    const auto dir=fs::temp_directory_path()/std::format(L"TeXHop-export-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    const auto file=dir/"report.zip", blocked=dir/"dir.zip";
    auto cleanup=wil::scope_exit([&]{
        std::error_code ec;
        fs::remove(file,ec);
        fs::remove(blocked,ec);
        fs::remove(dir,ec);
    });
    CHECK(!zip.save({}) && !zip.save(dir/"report.exe"));
    CHECK(fs::create_directory(blocked) && !zip.save(blocked));
    CHECK(fs::is_directory(blocked) && std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==1);
    ReportJobs jobs;
    CHECK(jobs.submit([zip,file]{ return zip.save(file); }).get());
    const auto size=fs::file_size(file);
    std::stop_source cancelled;
    cancelled.request_stop();
    CHECK(!zip.save(file,cancelled.get_token()) && fs::file_size(file)==size);
    {
        std::ifstream in(file,std::ios::binary);
        std::string raw{std::istreambuf_iterator<char>(in),{}};
        CHECK(raw.starts_with("PK\x03\x04") && raw.contains("PK\x05\x06"));
        CHECK(raw.contains("events.json") && !raw.contains("secretNote") && !raw.contains("private"));
    }
    CHECK(zip.save(file));
    CHECK(std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==2);
}
TEST(T92) {
    std::array list{sample(),Event{}};
    list[0].profile=inspection::inspect(Snapshot{.original=L"private $a$ $\\bad$ $\\second$"}).value();
    list[1].clipboard=ClipboardError::Protected;
    Package report(list,true);
    CHECK(!report.cases() && !report.preview().contains(L"cases/"));
    CHECK(report.preview().contains(L"protected") && !report.preview().contains(L"private"));
    std::stop_source cancel;
    cancel.request_stop();
    bool stopped=false;
    try { Package cancelled(list,true,cancel.get_token()); }
    catch(const std::runtime_error&) { stopped=true; }
    CHECK(stopped);
    std::vector<Event> maximum(200,sample());
    Package large(maximum,false);
    CHECK(large.preview().contains(L"\"events\":200"));
}
TEST(T102) {
    std::stop_source source;
    Report timing;
    timing.queued=std::chrono::milliseconds(12);
    CHECK(details(summarize(timing)).contains("\"queue_ms\":12"));
    const auto p=sample().profile.value();
    source.request_stop();
    CHECK(!inspection::synthesize(p,source.get_token()));
    auto review=inspection::inspect(Snapshot{},source.get_token());
    CHECK(!review && review.error()==ClipboardError::Cancelled);
    ReportJobs jobs;
    std::promise<void> busy,release;
    auto go=release.get_future();
    auto first=jobs.submit([&]{busy.set_value(); go.wait_for(std::chrono::seconds(3));});
    busy.get_future().wait();
    auto skipped=jobs.submit([]{return 1;});
    auto latest=jobs.submit([]{return 2;});
    release.set_value();
    first.get();
    CHECK(latest.get()==2);
    bool dropped=false;
    try { (void)skipped.get(); } catch(const std::future_error&) { dropped=true; }
    CHECK(dropped);
}
} // namespace

TEST(T227) {
    using namespace texhop;
    using namespace texhop::diagnostics;
    History h;
    h.start(Clock::now());
    h.activity.notifications=4;
    h.activity.ignored=4;
    h.activity.duplicate=2;
    h.activity.skipped=1;
    h.activity.self=1;
    Package p({},false,{},h.activity);
    CHECK(p.preview().contains(L"\"events\":0") && p.preview().contains(L"\"ignored\":4"));
    CHECK(p.preview().contains(L"\"ignored_duplicate\":2") && p.preview().contains(L"\"ignored_self\":1"));
    CHECK(p.preview().contains(L"\"ignored_skip\":1"));
    Report r;
    r.started=Clock::now();
    r.commit.job_id=8;
    CHECK(h.record(r,r.started+std::chrono::milliseconds(45)));
    const auto& event=h.entries().front().event;
    CHECK(*event.relative_ms>=45 && event.ordinal==1);
    CHECK(details(event).contains("\"confirmation_ms\":null"));
    h.clear(Clock::now());
    CHECK(!h.activity.notifications && !h.activity.skipped && h.entries().empty());
}
TEST(T228) {
    using namespace texhop;
    Snapshot sample{};
    sample.original=L"$x$";
    sample.html_backup=encode_cf_html("<TABLE><TR><TD>$x$</TD></TR></TABLE>").value();
    CHECK(inspection::inspect(sample)->layout==inspection::Layout::Table);
    sample.html_backup=encode_cf_html("<UL><LI>$x$</LI></UL>").value();
    CHECK(inspection::inspect(sample)->layout==inspection::Layout::List);
    diagnostics::Original data;
    data[diagnostics::Part::Text]=std::string(8191,'x')+"🧲tail";
    auto a=diagnostics::preview_part(data,diagnostics::Part::Text,0);
    auto b=diagnostics::preview_part(data,diagnostics::Part::Text,1);
    CHECK(a.pages==2 && b.text.ends_with(L"🧲tail"));
}

TEST(T228_CancelOriginalSave) {
    using namespace texhop;
    using namespace texhop::diagnostics;
    auto data=std::make_shared<Original>();
    data->files[0]="sample";
    Choices selected{};
    selected[0]=true;
    RawPackage package(data,selected,Target::Unspecified,Symptom::Unspecified);
    const auto dir=fs::temp_directory_path()/std::format(L"TeXHop-RawTest-{}-{}",GetCurrentProcessId(),GetTickCount64());
    CHECK(fs::create_directory(dir));
    const auto file=dir/"previous.zip";
    auto cleanup=wil::scope_exit([&]{
        std::error_code ec;
        fs::remove(file,ec);
        fs::remove(dir,ec);
    });
    {std::ofstream previous(file);previous<<"before";}
    std::stop_source cancelled;
    cancelled.request_stop();
    CHECK(!package.save(file,cancelled.get_token()) && fs::file_size(file)==6);
    CHECK(!package.save(dir/"bad.txt"));
    CHECK(std::distance(fs::directory_iterator(dir),fs::directory_iterator{})==1);
}
