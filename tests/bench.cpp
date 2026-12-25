// Development-only benchmark. Uses the same embedded resources and Converter as the tray.
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "ids.h"
#include "app/diagnostics.hpp"
#include "fake_port.hpp"
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <condition_variable>

namespace {
using namespace texhop;
using Clock = std::chrono::steady_clock;

double ms(Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); }

void usage() {
    FILETIME start{}, end{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &start, &end, &kernel, &user)) {
        auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
        std::printf(" CPU_ms=%.2f GDI=%lu USER=%lu", (ticks(kernel)+ticks(user))/10000.0,
            GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS),GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS));
    }
    PROCESS_MEMORY_COUNTERS_EX memory{};
    DWORD handles{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                             sizeof(memory)) && GetProcessHandleCount(GetCurrentProcess(), &handles)) {
        std::printf(" PrivateBytes=%zu WorkingSet=%zu PeakWS=%zu Handles=%lu\n",
                    memory.PrivateUsage, memory.WorkingSetSize, memory.PeakWorkingSetSize, handles);
    }
}

bool run(const std::string& input, std::size_t count, int repeats, const DecodedHtml* rich=nullptr) {
    ConversionTimes total{};
    std::string reference;
    std::vector<double> times;
    for (int i = 0; i < repeats; ++i) {
        const auto start = Clock::now();
        ConversionTimes t;
        const auto output = Converter{}.convert(input,{}, {}, {},rich,&t);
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
    }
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
bool pipeline(const std::string& input, int repeats, bool rich = false, bool recording = false, bool warm = false) {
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
    }, nullptr, std::make_unique<Clipboard>(std::move(adapter), SessionId{}));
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
        const auto job = worker.submit(rich ? Mode::Auto : Mode::Manual, port.seq);
        std::unique_lock lock(mutex);
        if (!ready.wait_for(lock, std::chrono::seconds(8), [&] { return report.has_value(); }))
            return false;
        if (recording && !history.record(*report,Clock::now())) return false;
        const auto elapsed = Clock::now()-start;
        const auto& r=*report;
        const std::array stages{r.queued,r.read_time,r.selection,r.times.load,r.times.render,r.times.validation,
            r.commit.preparation,r.publish_time-r.commit.preparation,elapsed-r.elapsed};
        if (i) for (std::size_t j=0;j<sums.size();++j) sums[j]+=ms(stages[j]);
        if (report->worker_stopped || report->commit.job_id != job ||
            report->commit.state != CommitState::Published || report->formulas != 6 ||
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
    port.audit();
    return true;
}
// Mixed traffic through the production worker. The only port is in memory.
bool soak(bool sustained) {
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
    },nullptr,std::make_unique<Clipboard>(std::move(adapter),SessionId{}));
    diagnostics::History history;
    history.start(Clock::now());
    const auto start=Clock::now();
    const auto until=start+(sustained?30min:0min);
    const auto page=encode_cf_html(resource(IDR_LECTURE_HTML)).value();
    const auto text=to_utf16(resource(IDR_LECTURE_TEXT)).value();
    const auto complex=to_utf16(resource(IDR_COMPLEX)).value();
    unsigned i=0, full=0;
    auto sample=[&]{
        std::printf("seconds=%.3f completed=%u entries=%zu",ms(Clock::now()-start)/1000,i,history.entries().size());
        usage();
        std::fflush(stdout);
    };
    do {
        if (!history.active(Clock::now())) history.start(Clock::now());
        const auto type=i%8;
        const auto before=port.empties;
        if (type!=4) port.replace(type==1 ? text : type==2 ? complex :
            type==5 ? L"plain" : type==6 ? L"\\(unfinished" : L"\\(x^2\\)");
        if (type==1) port.at(sim::F::Html)=page;
        if (type==7) port.busy.insert(port.opens+2);
        const auto job=worker.submit(type==4?Mode::Restore:type==1?Mode::Auto:Mode::Manual,port.seq);
        std::unique_lock lock(guard);
        if (!ready.wait_for(lock,8s,[&]{return report.has_value();}) ||
            report->worker_stopped || report->commit.job_id!=job) return false;
        const bool skip=type==5 || type==6;
        const auto expected=skip?CommitState::Unchanged:type==4?CommitState::Restored:CommitState::Published;
        if (report->commit.state!=expected || port.empties!=before+!skip ||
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
        sample();
    }
    return full>0;
}
}

int main(int argc, char** argv) {
    const int runs = argc > 1 && std::string_view(argv[1]) == "--quick" ? 3 : 100;
    const std::string base(texhop::resource(IDR_SAMPLE));
    if (base.empty()) return 1;
    const std::string_view option=argc>1 ? argv[1] : "";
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
        return pipeline(text + "\n" + text, (option=="--cold" || option=="--warm")?1:100, true,option=="--record",option=="--warm") ? 0 : 1;
    }
    std::string ten, many;
    for (int i = 0; i < 83; ++i) {
        many += base + "\n\n";
        if (i < 10) ten += base + "\n\n";
    }
    many += "\\(x\\) 和 \\(y\\)";
    usage();
    if (!run(base, 6, runs) || !run(ten, 60, runs) || !run(many, 500, runs)) return 1;
    std::string filler;
    for (int i = 0; i < 8; ++i) filler += "圆形线圈的磁矩大小和圆心处的外磁场大小分别为，";
    filler += "\n\n";
    while (many.size() + filler.size() <= (1u << 20)) many += filler;
    return run(many, 500, option=="--quick"?3:20) ? 0 : 1;
}
