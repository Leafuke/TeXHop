// Development-only benchmark. Uses the same embedded resources and Converter as the tray.
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "ids.h"
#include "app/worker.hpp"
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

void usage() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    DWORD handles{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                             sizeof(memory)) && GetProcessHandleCount(GetCurrentProcess(), &handles)) {
        std::printf(" PrivateBytes=%zu WorkingSet=%zu PeakWS=%zu Handles=%lu\n",
                    memory.PrivateUsage, memory.WorkingSetSize, memory.PeakWorkingSetSize, handles);
    }
}

bool run(const std::string& input, std::size_t count, int repeats) {
    std::string reference;
    std::vector<double> times;
    for (int i = 0; i < repeats; ++i) {
        const auto start = Clock::now();
        const auto output = Converter{}.convert(input);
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
    usage();
    std::fflush(stdout);
    return true;
}

// Isolate the cost of the entire production pipeline except OS clipboard I/O.
// Only the test adapter sees the original and resulting formats.
bool pipeline(const std::string& input, int repeats, bool rich = false) {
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
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (report->worker_stopped || report->commit.job_id != job ||
            report->commit.state != CommitState::Published || report->formulas != 6 ||
            (rich && report->conversion.path != InputPath::Rich) ||
            port.at(sim::F::Text) != sim::unicode(original)) return false;
        report.reset();
        if (i == 0) std::printf("Simulated clipboard: first=%.3f ms\n", ms);
        else times.push_back(ms);
    }
    std::ranges::sort(times);
    std::printf("Simulated clipboard: runs=%d median=%.3f p95=%.3f ms",
        repeats, (times[(repeats-1)/2] + times[repeats/2]) / 2,
        times[static_cast<std::size_t>(std::ceil(0.95 * repeats)) - 1]);
    usage();
    port.audit();
    return true;
}
}

int main(int argc, char** argv) {
    const int runs = argc > 1 && std::string_view(argv[1]) == "--quick" ? 3 : 100;
    const std::string base(texhop::resource(IDR_SAMPLE));
    if (base.empty()) return 1;
    if (argc == 2 && std::string_view(argv[1]) == "--pipeline") return pipeline(base, 100) ? 0 : 1;
    if (argc == 2 && std::string_view(argv[1]) == "--rich") {
        const auto text = std::string(texhop::resource(IDR_LECTURE_TEXT));
        return pipeline(text + "\n" + text, 100, true) ? 0 : 1;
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
    return run(many, 500, 3) ? 0 : 1;
}
