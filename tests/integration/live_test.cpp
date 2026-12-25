// Opt-in live measurement. The operator must copy exactly TeXHop-QA-030.
// Only that disposable marker is replaced. A different external copy stops
// the test; never back up, log, or republish private clipboard data.
#include <windows.h>
#include <ole2.h>
#include "app/worker.hpp"
#include "app/reader_client.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include "test.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace {
using namespace texhop;
using namespace std::chrono_literals;
constexpr wchar_t marker[] = L"TeXHop-QA-030";

struct Payload {
    UINT format;
    wil::unique_hglobal memory;
    Payload(UINT id, const void* p, std::size_t n)
        : format(id), memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, n)) {
        CHECK(memory);
        auto ptr = GlobalLock(memory.get());
        CHECK(ptr);
        std::memcpy(ptr, p, n);
        GlobalUnlock(memory.get());
    }
    explicit Payload(const std::wstring& text)
        : Payload(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t)) {}
    bool put() {
        if (!SetClipboardData(format, memory.get())) return false;
        (void)memory.release();
        return true;
    }
};
bool equal(UINT format, const void* ptr, std::size_t n) {
    auto h = GetClipboardData(format);
    if (!h || GlobalSize(h) < n) return false;
    wil::unique_hglobal_locked mem(h);
    return mem.get() && std::memcmp(mem.get(), ptr, n) == 0;
}

struct Probe {
    HWND hwnd{};
    DWORD bound{};
    HWND owner{};
    DWORD update{};
    Clock::time_point observed{};
    std::mutex mutex;
    std::optional<Report> result;
    AutoGate gate;
    UINT html = RegisterClipboardFormatW(L"HTML Format");
    UINT token = RegisterClipboardFormatW(L"Chromium internal source RFH token");
    UINT url = RegisterClipboardFormatW(L"Chromium internal source URL");
    Worker worker{[this](const Report& report) {
        std::scoped_lock lock(mutex);
        result = report;
        PostMessageW(hwnd, WM_NULL, 0, 0);
    }};
    wil::unique_close_clipboard_call acquire() {
        for (DWORD delay : {0u, 10u, 30u, 80u, 120u}) {
            if (delay) Sleep(delay);
            auto session = wil::open_clipboard(hwnd);
            if (session) return session;
        }
        return wil::unique_close_clipboard_call{false};
    }
    bool check_marker() {
        auto open = acquire();
        CHECK(open);
        for (auto name : {L"ExcludeClipboardContentFromMonitorProcessing", L"CanUploadToCloudClipboard",
                          L"CanIncludeInClipboardHistory"}) {
            if (IsClipboardFormatAvailable(RegisterClipboardFormatW(name))) return false;
        }
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT) ||
            !equal(CF_UNICODETEXT, marker, sizeof(marker))) return false;
        owner = GetClipboardOwner();
        bound = GetClipboardSequenceNumber();
        return gate.start(bound);
    }
    void write(const std::wstring& text, const CfHtmlBytes* rich = nullptr) {
        Payload body(text);
        std::vector<Payload> additional;
        if (rich) {
            additional.emplace_back(html, rich->data(), rich->size());
            additional.emplace_back(token, "test", 5);
            additional.emplace_back(url, "test", 5);
        }
        auto open = acquire();
        CHECK(open && bound && GetClipboardSequenceNumber() == bound && GetClipboardOwner() == owner);
        CHECK(EmptyClipboard());
        CHECK(body.put());
        for (auto& b : additional) CHECK(b.put());
        owner = hwnd;
        bound = GetClipboardSequenceNumber();
        open.release();
        CHECK(CloseClipboard());
        const auto final_sequence = GetClipboardSequenceNumber();
        CHECK(final_sequence && GetClipboardOwner() == owner);
        bound = final_sequence;
    }
    template<class Condition>
    void pump_until(Condition ready) {
        auto until = Clock::now() + 8s;
        do {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.hwnd == hwnd && msg.message == WM_CLIPBOARDUPDATE) {
                    const auto seq = GetClipboardSequenceNumber();
                    if (gate.take(seq, GetClipboardOwner() == worker.window())) {
                        update = seq;
                        observed = Clock::now();
                    }
                }
                DispatchMessageW(&msg);
            }
            if (ready()) return;
            CHECK(Clock::now() < until);
            MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        } while (true);
    }
    Report task(Mode mode, double* ms = nullptr) {
        if (mode == Mode::Auto) {
            update = 0;
            pump_until([&] {return update || GetClipboardSequenceNumber() != bound;});
            CHECK(update == bound && owner == hwnd && GetClipboardOwner() == hwnd);
        }
        const auto job = worker.submit(mode, bound);
        CHECK(job);
        pump_until([&] {std::scoped_lock lock(mutex); return result.has_value();});
        if (ms) *ms = std::chrono::duration<double, std::milli>(Clock::now() - observed).count();
        std::scoped_lock lock(mutex);
        const auto report = *result;
        result.reset();
        CHECK(report.commit.job_id == job);
        if (report.commit.written_seq) {
            bound = report.commit.written_seq;
            owner = worker.window();
        }
        return report;
    }
    void verify(std::wstring_view text, const CfHtmlBytes& expected) {
        auto open = acquire();
        CHECK(open);
        CHECK(GetClipboardSequenceNumber() == bound);
        CHECK(GetClipboardOwner() == owner);
        CHECK(equal(CF_UNICODETEXT, text.data(), (text.size()+1)*sizeof(wchar_t)));
        CHECK(equal(html, expected.data(), expected.size()));
    }
    // Keep a single verified fixture available for an explicit, time-bounded
    // Office paste. A caller signals the process-specific event after paste.
    void office(bool reference, bool complex, bool paired) {
        const auto raw = resource(complex ? IDR_COMPLEX : IDR_LECTURE_TEXT);
        const auto content = to_utf16(raw).value();
        const auto data = resource(paired ? IDR_COMPLEX_KATEX : IDR_LECTURE_HTML);
        const auto source = encode_cf_html(data).value();
        const DecodedHtml decoded{data,data,data};
        const auto converted = Converter{}.convert(raw, {}, {}, {}, complex && !paired ? nullptr : &decoded);
        CHECK(converted && converted->converted()+converted->report().preserved == (complex ? 6u : 3u));
        if (paired) CHECK(converted->report().preserved==6 && !converted->converted());
        const auto expected = encode_cf_html(converted->html()).value();
        const auto name = L"Local\\TeXHop.QA.Done." + std::to_wstring(GetCurrentProcessId());
        wil::unique_handle done(CreateEventW(nullptr, TRUE, FALSE, name.c_str()));
        CHECK(done && GetLastError()!=ERROR_ALREADY_EXISTS);
        write(content, complex && !paired ? nullptr : &source);
        if (!reference) {
            const auto r = task(Mode::Auto);
            CHECK(r.commit.state == CommitState::Published);
            verify(content, expected);
        }
        std::printf("READY pid=%lu seq=%lu\n",GetCurrentProcessId(),bound);
        std::fflush(stdout);
        auto until = Clock::now()+180s;
        while (Clock::now() < until && WaitForSingleObject(done.get(),50)==WAIT_TIMEOUT) {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
            if (GetClipboardSequenceNumber()!=bound) break;
        }
        write(marker);
        CHECK(check_marker());
        std::puts("Marker restored.");
    }
    void run(bool paced, bool rich_bench) {
        auto md = resource(IDR_MAGNETIZATION);
        while (md.ends_with('\r') || md.ends_with('\n')) md.remove_suffix(1);
        const auto three = to_utf16(md).value();
        const auto original = encode_cf_html(resource(IDR_MAGNETIZATION_HTML)).value();
        const auto reference = encode_cf_html(Converter{}.convert(md).value().html()).value();
        auto six_text = std::string(resource(IDR_SAMPLE));
        const auto rich_text = std::string(resource(IDR_LECTURE_TEXT));
        if (rich_bench) six_text = rich_text + "\n" + rich_text;
        const auto page = std::string(resource(IDR_LECTURE_HTML));
        const auto both = page + page;
        const DecodedHtml rich_source{both,both,both};
        const auto input = encode_cf_html(both).value();
        const auto six = to_utf16(six_text).value();
        const auto six_reference = encode_cf_html(Converter{}.convert(six_text, {}, {}, {},
            rich_bench ? &rich_source : nullptr).value().html()).value();
        for (int i = 0; i < 2; ++i) {
            write(three, &original);
            double ms{};
            const auto r = task(Mode::Auto, &ms);
            CHECK(r.commit.state == CommitState::Published && r.formulas == 3 && r.conversion.path == InputPath::Rich);
            verify(three, reference);
            CHECK(worker.recovery_sequence() == bound);
            std::printf("3 formulas, exact text/HTML, %.3f ms\n", ms);
            worker.cancel();
            CHECK(task(Mode::Restore).commit.state == CommitState::Restored);
            verify(three, original);
            CHECK(!worker.recovery_sequence());
        }
        std::vector<double> times, reads, renders, writes, waits;
        unsigned read_busy{}, write_busy{};
        const auto milliseconds = [](Clock::duration d) {
            return std::chrono::duration<double, std::milli>(d).count();
        };
        if (paced) std::puts("Paced copies, 300 ms gap outside measured interval");
        for (int i = 0; i < 100; ++i) {
            if (paced) {
                const auto due = Clock::now() + 300ms;
                pump_until([&]{return Clock::now() >= due;});
            }
            write(six, rich_bench ? &input : nullptr);
            double ms{};
            const auto r = task(Mode::Auto, &ms);
            CHECK(r.commit.state == CommitState::Published && r.formulas == 6);
            verify(six, six_reference);
            times.push_back(ms);
            reads.push_back(milliseconds(r.read_time));
            renders.push_back(milliseconds(r.render_time));
            writes.push_back(milliseconds(r.publish_time));
            waits.push_back(ms - reads.back() - renders.back() - writes.back());
            read_busy += r.read_retries;
            write_busy += r.publish_retries;
        }
        const auto stats = [](const char* name, auto& data) {
            std::ranges::sort(data);
            std::printf("%s median %.3f P95 %.3f ms\n", name, (data[49]+data[50])/2, data[94]);
        };
        stats("capture", reads); stats("render", renders);
        stats("write", writes); stats("handoff", waits);
        std::printf("Retries: reads=%u writes=%u\n", read_busy, write_busy);
        std::ranges::sort(times);
        std::printf("System clipboard 6 formulas x 100 median %.3f ms P95 %.3f ms\n",
                    (times[49]+times[50])/2, times[94]);
        write(marker);
        pump_until([&] {return worker.recovery_sequence() == 0;});
        CHECK(check_marker());
        std::puts("Marker restored, previous backup expired.");
    }
};
}

int main(int argc, char** argv) try {
    if (argc>1 && std::string_view(argv[1])=="--texhop-reader") return texhop::reader::run();
    if ((argc != 2 && argc != 3) || std::string_view(argv[1]) != "--qa-marker") return 2;
    const std::string_view action = argc == 3 ? argv[2] : "";
    if (action != "" && action != "--paced" && action != "--rich" && action != "--rich-paced" &&
        action != "--lecture" && action != "--complex" && action != "--complex-rich" && action != "--reference") return 2;
    wil::unique_hwnd window(CreateWindowExW(0, L"STATIC", L"TeXHop QA", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr));
    CHECK(window && AddClipboardFormatListener(window.get()));
    Probe probe;
    probe.hwnd = window.get();
    if (!probe.check_marker()) {
        std::puts("Copy the exact disposable marker TeXHop-QA-030 first. No write.");
        return 3;
    }
    try {
        if (action == "--lecture" || action == "--complex" || action == "--complex-rich" || action == "--reference")
            probe.office(action == "--reference", action.starts_with("--complex"), action=="--complex-rich");
        else probe.run(action == "--paced" || action == "--rich-paced", action.starts_with("--rich"));
    }
    catch (...) {
        if (probe.owner == probe.hwnd || probe.owner == probe.worker.window()) {
            try { probe.write(marker); } catch (...) { std::puts("No late write: verify clipboard."); }
        }
        throw;
    }
    RemoveClipboardFormatListener(window.get());
    return 0;
} catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
