// Development-only benchmark. Uses the same embedded resources and Converter as the tray.
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "ids.h"
#include "app/diagnostics.hpp"
#include "app/report_package.hpp"
#include "app/reader_client.hpp"
#include "fake_port.hpp"
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <cstdio>
#include <condition_variable>

namespace {
using namespace texhop;
using Clock = std::chrono::steady_clock;

double ms(Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); }

void usage(HANDLE process=GetCurrentProcess()) {
    FILETIME start{}, end{}, kernel{}, user{};
    if (GetProcessTimes(process, &start, &end, &kernel, &user)) {
        auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
        std::printf(" CPU_ms=%.2f GDI=%lu USER=%lu", (ticks(kernel)+ticks(user))/10000.0,
            GetGuiResources(process,GR_GDIOBJECTS),GetGuiResources(process,GR_USEROBJECTS));
    }
    PROCESS_MEMORY_COUNTERS_EX memory{};
    DWORD handles{};
    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                             sizeof(memory)) && GetProcessHandleCount(process, &handles)) {
        std::printf(" PrivateBytes=%zu WorkingSet=%zu PeakWS=%zu Handles=%lu\n",
                    memory.PrivateUsage, memory.WorkingSetSize, memory.PeakWorkingSetSize, handles);
    }
}

bool run(const std::string& input, std::size_t count, int repeats, const DecodedHtml* rich=nullptr,
         const Limits& limits={}) {
    ConversionTimes total{};
    std::string reference,docx,slides;
    std::vector<double> times;
    for (int i = 0; i < repeats; ++i) {
        const auto start = Clock::now();
        ConversionTimes t;
        const auto output = Converter{}.convert(input,limits, {}, {},rich,&t);
        total.load+=t.load;
        total.render+=t.render;
        total.validation+=t.validation;
        times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        if (!output) {
            std::fprintf(stderr, "Failed: n=%zu iteration=%d code=%d\n", count, i,
                         static_cast<int>(output.error().code));
            return false;
        }
        if (output->inline_count() + output->display_count() != count) return false;
        if (!i) reference = output->html();
        if (reference != output->html()) return false;
        if (output->wps().empty()==limits.wps || output->wpp().empty()==limits.wpp) return false;
        if (limits.native_math() && output->report().wps_count!=count) return false;
        if (!i) { docx=output->wps(); slides=output->wpp(); }
        if (docx!=output->wps() || slides!=output->wpp()) return false;
    }
    if (limits.wps) std::printf("wps_bytes=%zu ",docx.size());
    if (limits.wpp) std::printf("wpp_bytes=%zu ",slides.size());
    const auto first = times.front();
    std::ranges::sort(times);
    std::printf("formulas=%zu input_bytes=%zu output_bytes=%zu runs=%d first=%.3f median=%.3f p95=%.3f",
        count, input.size(), reference.size(), repeats, first,
        (times[(repeats-1)/2] + times[repeats/2]) / 2,
        times[static_cast<std::size_t>(std::ceil(0.95 * repeats)) - 1]);
    std::printf(" avg_load=%.3f avg_render=%.3f avg_validate=%.3f",ms(total.load)/repeats,
        ms(total.render)/repeats,ms(total.validation)/repeats);
    usage();
    std::fflush(stdout);
    return true;
}

// Isolate the cost of the entire production pipeline except OS clipboard I/O.
// Only the test adapter sees the original and resulting formats.
void reader_usage(const Worker& worker) {
    wil::unique_handle reader(OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,worker.reader_pid()));
    if (!reader) throw std::runtime_error("reader metrics unavailable");
    std::printf("Reader:");
    usage(reader.get());
}

// Same IPC as the product, but the child exclusively uses embedded samples.
// Both sides construct the same deterministic input for each task.
void traffic(testing::Fake& port,unsigned type) {
    if (type==4) return;
    auto text=resource(type==1?IDR_LECTURE_TEXT:IDR_COMPLEX);
    port.replace(type==1 || type==2 ? to_utf16(text).value() :
        type==5 ? L"plain" : type==6 ? L"\\(unfinished" : L"\\(x^2\\)");
    // Exercise the same extra-format flags on both sides of the IPC boundary.
    port.extra={};
    if (type==1) {
        port.extra={.unknown=true,.metafile=true};
        port.at(testing::F::Html)=encode_cf_html(resource(IDR_LECTURE_HTML)).value();
    }
}
std::expected<Snapshot,ClipboardError> sample_read(const Request& r) {
    auto fake=std::make_unique<testing::Fake>();
    if (r.sources && r.sources->names.size()==1) traffic(*fake,static_cast<unsigned>((r.job_id-1)%8));
    else if (r.mode==Mode::Auto) {
        const std::string html(resource(IDR_LECTURE_HTML)),text(resource(IDR_LECTURE_TEXT));
        fake->replace(to_utf16(text+text).value());
        fake->at(testing::F::Html)=encode_cf_html(html+html).value();
    } else fake->replace(to_utf16(resource(IDR_SAMPLE)).value());
    fake->seq=r.request_seq;
    Clipboard source(std::move(fake));
    return source.read(r);
}

struct PipelineOptions {
    bool rich{}, recording{}, warm{}, ipc{}, wps{}, capture{};
};
bool pipeline(const std::string& input,int repeats,PipelineOptions options={}) {
    const auto [rich,recording,warm,ipc,wps,capture]=options;
    namespace sim = texhop::testing;
    auto adapter = std::make_unique<sim::Fake>();
    auto& port = *adapter;
    std::mutex mutex;
    std::condition_variable ready;
    std::optional<Report> report;
    Worker worker([&](const Report& r) {
        std::scoped_lock lock(mutex);
        report = r;
        ready.notify_one();
    }, nullptr, std::make_unique<Clipboard>(std::move(adapter), SessionId{}),{},ipc);
    std::vector<double> times;
    if (warm) {
        const auto start=Clock::now();
        worker.prewarm();
        while (!worker.warmed() && Clock::now()-start<std::chrono::seconds(5)) Sleep(1);
        if (!worker.warmed() || port.opens) return false;
        std::printf("warmup_ms=%.3f", ms(Clock::now()-start));
        usage();
    }
    diagnostics::History history;
    if (recording) history.start(Clock::now());
    std::array<double,9> sums{};
    const auto original = to_utf16(input).value();
    const auto page = std::string(resource(IDR_LECTURE_HTML));
    const auto paired = encode_cf_html(page + page).value();
    for (int i = 0; i <= repeats; ++i) {
        port.replace(original);
        if (rich) port.at(sim::F::Html) = paired;
        const auto start = Clock::now();
        auto ticket=capture?std::make_shared<CaptureTicket>():nullptr;
        const auto job = worker.submit(rich ? Mode::Auto : Mode::Manual, port.seq,{.wps=wps,.ticket=ticket});
        std::unique_lock lock(mutex);
        if (!ready.wait_for(lock, std::chrono::seconds(8), [&] { return report.has_value(); }))
            return false;
        if (recording && !history.record(*report,Clock::now())) return false;
        const auto elapsed = Clock::now()-start;
        if (capture && (!ticket->complete.load() || ticket->failed || !ticket->data.files[1] ||
                        !ticket->data.files[3] || port.body_reads!=2*(i+1))) return false;
        const auto& r=*report;
        const std::array stages{r.queued,r.read_time,r.selection,r.times.load,r.times.render,r.times.validation,
            r.commit.preparation,r.publish_time-r.commit.preparation,elapsed-r.elapsed};
        if (i) for (std::size_t j=0;j<sums.size();++j) sums[j]+=ms(stages[j]);
        if (report->worker_stopped || report->commit.job_id != job ||
            report->commit.state != CommitState::Published || report->formulas != 6 ||
            report->commit.has_wps!=wps || (wps && report->conversion.wps_count!=6) ||
            (rich && report->conversion.path != InputPath::Rich) ||
            port.at(sim::F::Text) != sim::unicode(original)) return false;
        report.reset();
        if (i == 0) std::printf("Simulated clipboard: first=%.3f ms\n", ms(elapsed));
        else times.push_back(ms(elapsed));
    }
    std::ranges::sort(times);
    std::printf("Simulated clipboard: runs=%d median=%.3f p95=%.3f ms",
        repeats, (times[(repeats-1)/2] + times[repeats/2]) / 2,
        times[static_cast<std::size_t>(std::ceil(0.95 * repeats)) - 1]);
    constexpr std::array labels{"queue","read","selection","load","render","validate","prepare","write","delivery"};
    for (std::size_t j=0;j<sums.size();++j) std::printf(" avg_%s=%.4f",labels[j],sums[j]/repeats);
    usage();
    if (ipc) reader_usage(worker);
    port.audit();
    return true;
}
// Exercise outer ZIP storage with synthetic large buffers only.
bool capture_size() {
    using namespace diagnostics;
    auto data=std::make_shared<Original>();
    std::printf("before capture");
    usage();
    for (std::size_t i=0;i<part_count;++i)
        data->files[i].emplace(i==0 ? 1u<<20 : i==2 ? 100u : 8u<<20,'x');
    Choices all;
    all.fill(true);
    std::printf("with attachments");
    usage();
    const auto dir=std::filesystem::temp_directory_path()/std::format(L"TeXHop-size-{}-{}",GetCurrentProcessId(),GetTickCount64());
    if (!std::filesystem::create_directory(dir)) return false;
    const auto file=dir/"test.zip";
    auto cleanup=wil::scope_exit([&] {
        std::error_code ec;
        std::filesystem::remove(file,ec);
        std::filesystem::remove(dir,ec);
    });
    const auto start=Clock::now();
    if (!RawPackage(data,all,Target::Unspecified,Symptom::Unspecified).save(file)) return false;
    std::printf("zip_bytes=%llu elapsed_ms=%.3f",std::filesystem::file_size(file),ms(Clock::now()-start));
    usage();
    return true;
}

bool idle_reader() {
    using namespace std::chrono_literals;
    auto fake=std::make_unique<testing::Fake>();
    auto& port=*fake;
    std::mutex lock;
    std::condition_variable cv;
    std::optional<Report> report;
    Worker worker([&](const Report& r) {
        std::scoped_lock guard(lock);
        report=r;
        cv.notify_one();
    },nullptr,std::make_unique<Clipboard>(std::move(fake)),{},true);
    const auto convert=[&]() {
        port.replace(to_utf16(resource(IDR_SAMPLE)).value());
        const auto id=worker.submit(Mode::Manual,port.seq);
        std::unique_lock guard(lock);
        if (!cv.wait_for(guard,5s,[&]{return report.has_value();}) ||
            report->commit.job_id!=id || report->commit.state!=CommitState::Published) return false;
        report.reset();
        return true;
    };
    if (!convert()) return false;
    wil::unique_handle child(OpenProcess(SYNCHRONIZE,FALSE,worker.reader_pid()));
    if (!child) return false;
    usage();
    reader_usage(worker);
    const auto start=Clock::now();
    if (WaitForSingleObject(child.get(),65000)!=WAIT_OBJECT_0) return false;
    std::printf("Reader retired after %.1f s\n",ms(Clock::now()-start)/1000);
    usage();
    if (!convert()) return false;
    reader_usage(worker);
    std::puts("Idle recovery and second conversion OK");
    return true;
}

// Mixed traffic through the production worker. The only port is in memory.
bool soak(bool sustained,bool ipc=false,bool wps=false) {
    using namespace std::chrono_literals;
    namespace sim=texhop::testing;
    auto adapter=std::make_unique<sim::Fake>();
    auto& port=*adapter;
    std::mutex guard;
    std::condition_variable ready;
    std::optional<Report> report;
    Worker worker([&](const Report& r){
        std::scoped_lock lock(guard);
        report=r;
        ready.notify_one();
    },nullptr,std::make_unique<Clipboard>(std::move(adapter),SessionId{}),{},ipc);
    diagnostics::History history;
    history.start(Clock::now());
    const auto start=Clock::now();
    const auto until=start+(sustained?30min:0min);
    auto traffic_policy=std::make_shared<SourcePolicy>();
    traffic_policy->names.emplace_back(L"traffic.exe");
    unsigned i=0, full=0;
    auto sample=[&](bool idle=false){
        std::printf("seconds=%.3f completed=%u entries=%zu",ms(Clock::now()-start)/1000,i,history.entries().size());
        usage();
        if (ipc && !idle) reader_usage(worker);
        std::fflush(stdout);
    };
    do {
        if (!history.active(Clock::now())) history.start(Clock::now());
        const auto type=i%8;
        const auto before=port.empties;
        traffic(port,type);
        if (type==7) port.busy.insert(port.opens+(ipc?1:2));
        const auto job=worker.submit(type==4?Mode::Restore:type==1?Mode::Auto:Mode::Manual,
                                     port.seq,{.sources=traffic_policy,.wps=wps});
        std::unique_lock lock(guard);
        if (!ready.wait_for(lock,8s,[&]{return report.has_value();}) ||
            report->worker_stopped || report->commit.job_id!=job) return false;
        const bool skip=type==5 || type==6;
        const auto expected=skip?CommitState::Unchanged:type==4?CommitState::Restored:CommitState::Published;
        if (report->commit.state!=expected || port.empties!=before+!skip ||
            report->commit.has_wps!=(wps && expected==CommitState::Published) ||
            (type==1 && !report->limited_restore) ||
            (!history.record(*report,Clock::now()) && history.active(Clock::now()))) return false;
        if (history.entries().size()==diagnostics::History::capacity) ++full;
        report.reset();
        lock.unlock();
        port.audit();
        ++i;
        if (i%100==0) sample();
        if (sustained && i>250 && Clock::now()<until) Sleep(1000);
    } while (i<1000 || Clock::now()<until);
    sample();
    if (sustained) {
        Sleep(60000);
        sample(true);
        if (ipc && worker.reader_pid()) {
            // A stale wake from the final job may have reset the idle timer.
            const auto expiry=Clock::now()+3s;
            while (worker.reader_pid() && Clock::now()<expiry) Sleep(50);
            if (worker.reader_pid()) return false;
        }
    }
    return full>0;
}
}

int main(int argc, char** argv) {
    if (argc>1 && std::string_view(argv[1])=="--texhop-reader")
        return texhop::reader::run(false,sample_read);
    const int runs = argc > 1 && std::string_view(argv[1]) == "--quick" ? 3 : 100;
    const std::string base(texhop::resource(IDR_SAMPLE));
    if (base.empty()) return 1;
    const std::string_view option=argc>1 ? argv[1] : "";
    if (option=="--capture-size") return capture_size()?0:1;
    if (option=="--capture") {
        const auto text=std::string(texhop::resource(IDR_LECTURE_TEXT));
        return pipeline(text+"\n"+text,100,{.rich=true,.capture=true})?0:1;
    }
    if (option=="--rich-long") {
        // Identical visible text, once contiguous and once split across styles.
        const auto prefix=std::string(1016,'a');
        const auto plain=prefix+" A & B  ",escaped=prefix+" A &amp; B  ";
        std::string text,single="<p>",spans;
        for (int i=0;i<512;++i) {
            text+=plain;
            single+=escaped;
            spans+=(i%2?"<b>":"<span>")+escaped+(i%2?"</b>":"</span>");
        }
        text+="$x$";
        single+="$x$</p>";
        spans+="<b>$</b>x$";
        for (const auto* html:{&single,&spans}) {
            const DecodedHtml rich{*html,*html,*html};
            if (!run(text,1,12,&rich)) return 1;
        }
        return 0;
    }
    if (option=="--formats") {
        const std::string text(resource(IDR_LECTURE_TEXT)),page(resource(IDR_LECTURE_HTML));
        const auto source=text+"\n"+text;
        const auto paired=page+page;
        const DecodedHtml rich{paired,paired,paired};
        for (const auto& limits:{Limits{},Limits{.wps=true},Limits{.wpp=true},Limits{.wps=true,.wpp=true}}) {
            std::printf("format=%s ",limits.wps?(limits.wpp?"both":"writer"):(limits.wpp?"slides":"html"));
            if (!run(source,6,100,&rich,limits)) return 1;
        }
        return 0;
    }
    if (option=="--wps-stress") return soak(false,true,true)?0:1;
    if (option=="--wps-rich" || option=="--wps-ipc") {
        const auto text=std::string(texhop::resource(IDR_LECTURE_TEXT));
        const bool ipc=option=="--wps-ipc";
        return pipeline(text+(ipc?"":"\n")+text,100,{.rich=true,.ipc=ipc,.wps=true})?0:1;
    }
    if (option=="--ipc-idle") return idle_reader()?0:1;
    if (option=="--ipc-stress" || option=="--ipc-soak") return soak(option=="--ipc-soak",true)?0:1;
    if (option=="--ipc") return pipeline(base,100,{.ipc=true})?0:1;
    if (option=="--ipc-rich" || option=="--ipc-warm" || option=="--ipc-cold") {
        const auto text=std::string(texhop::resource(IDR_LECTURE_TEXT));
        return pipeline(text+text,option=="--ipc-rich"?100:1,{.rich=true,.warm=option=="--ipc-warm",.ipc=true})?0:1;
    }
    if (option=="--soak" || option=="--stress") return soak(option=="--soak")?0:1;
    if (option=="--cases") {
        const auto page=resource(IDR_COMPLEX_KATEX);
        const DecodedHtml html{page,page,page};
        if (!run(std::string(resource(IDR_COMPLEX)),6,20,&html)) return 1;
        std::string distinct;
        for (int i=0;i<500;++i) distinct+="\\(x_{"+std::to_string(i)+"}\\) ";
        if (!run(distinct,500,20)) return 1;
        const auto start=Clock::now();
        const std::string text(64000,'a');
        for(int i=0;i<100;++i){
            auto r=Converter{}.convert(text);
            if (r || r.error().code!=ConvertCode::NoMath) return 1;
        }
        std::printf("no_math_runs=100 total_ms=%.3f\n",ms(Clock::now()-start));
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--pipeline") return pipeline(base, 100) ? 0 : 1;
    if (option=="--rich" || option=="--record" || option=="--cold" || option=="--warm") {
        const auto text = std::string(texhop::resource(IDR_LECTURE_TEXT));
        return pipeline(text + "\n" + text, (option=="--cold" || option=="--warm")?1:100,
            {.rich=true,.recording=option=="--record",.warm=option=="--warm"}) ? 0 : 1;
    }
    std::string ten, many;
    for (int i = 0; i < 83; ++i) {
        many += base + "\n\n";
        if (i < 10) ten += base + "\n\n";
    }
    many += "\\(x\\) 和 \\(y\\)";
    usage();
    const bool wps=option=="--wps-limits";
    const int repeats=wps?3:runs;
    const Limits limits{.wps=wps};
    if (!run(base,6,repeats,nullptr,limits) || !run(ten,60,repeats,nullptr,limits) ||
        !run(many,500,repeats,nullptr,limits)) return 1;
    std::string filler;
    for (int i = 0; i < 8; ++i) filler += "圆形线圈的磁矩大小和圆心处的外磁场大小分别为，";
    filler += "\n\n";
    while (many.size() + filler.size() <= (1u << 20)) many += filler;
    return run(many,500,wps || option=="--quick"?3:20,nullptr,limits) ? 0 : 1;
}
