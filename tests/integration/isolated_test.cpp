// Opt-in only. Use a *new non-visible window station*, not just a desktop:
// the clipboard belongs to the station. Fail closed before any clipboard API.
#include <windows.h>
#include <ole2.h>
#include "app/worker.hpp"
#include "app/reader_client.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "win32/clipboard.hpp"
#include "ids.h"
#include "test.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace {
using namespace texhop;
using namespace std::chrono_literals;

std::wstring object_name(HANDLE object) {
    wchar_t name[512]{};
    DWORD bytes{};
    CHECK(GetUserObjectInformationW(object, UOI_NAME, name, sizeof(name), &bytes));
    return name;
}

struct Station {
    HWINSTA original = GetProcessWindowStation();
    HDESK previous = GetThreadDesktop(GetCurrentThreadId());
    HWINSTA station{};
    HDESK desktop{};
    bool initialize() {
        if (!original || !previous) return false;
        const auto name = L"TeXHopQA-" + std::to_wstring(GetCurrentProcessId()) +
                          L"-" + std::to_wstring(GetTickCount64());
        constexpr auto rights = WINSTA_ACCESSCLIPBOARD | WINSTA_CREATEDESKTOP |
            WINSTA_READATTRIBUTES | WINSTA_ACCESSGLOBALATOMS | WINSTA_ENUMDESKTOPS;
        // Some standard-user environments permit only a system-assigned name.
        // CWF_CREATE_ONLY prevents attaching to a pre-existing clipboard.
        station = CreateWindowStationW(L"", CWF_CREATE_ONLY, rights, nullptr);
        if (!station) {
            std::printf("Auto-named station could not be created (%lu).\n", GetLastError());
            station = CreateWindowStationW(name.c_str(), CWF_CREATE_ONLY, rights, nullptr);
        }
        if (!station) return false;
        USEROBJECTFLAGS flags{};
        DWORD bytes{};
        if (!GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), &bytes) ||
            (flags.dwFlags & WSF_VISIBLE) || object_name(station) == object_name(original)) return false;
        if (!SetProcessWindowStation(station)) return false;
        desktop = CreateDesktopW(L"TeXHopTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        return desktop && SetThreadDesktop(desktop) &&
            object_name(GetProcessWindowStation()) == object_name(station) &&
            object_name(GetThreadDesktop(GetCurrentThreadId())) == L"TeXHopTest";
    }
    ~Station() {
        if (desktop) { SetThreadDesktop(previous); CloseDesktop(desktop); }
        if (station) { SetProcessWindowStation(original); CloseWindowStation(station); }
    }
};

wil::unique_hglobal make_text(std::wstring_view data) {
    const auto bytes = (data.size() + 1) * sizeof(wchar_t);
    wil::unique_hglobal block(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes));
    CHECK(block);
    void* buffer = GlobalLock(block.get());
    CHECK(buffer);
    std::memcpy(buffer, data.data(), bytes - sizeof(wchar_t));
    GlobalUnlock(block.get());
    return block;
}

void copy(HWND owner, std::wstring_view text) {
    auto block = make_text(text);
    auto session = wil::open_clipboard(owner);
    CHECK(session && EmptyClipboard());
    CHECK(SetClipboardData(CF_UNICODETEXT, block.get()));
    (void)block.release();
}

struct Delay {
    Worker* worker{};
    wil::unique_hglobal block;
    bool rendered{}, timeout{};
};
LRESULT CALLBACK source_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) noexcept {
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    if (msg == WM_RENDERFORMAT && w == CF_UNICODETEXT) {
        auto& delay = *reinterpret_cast<Delay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        // Simulate pressing pause in the controller while GetClipboardData is blocked.
        if (delay.timeout) {
            // Deliberately exceed the reader budget. The producer must not
            // publish after the read-only helper has been retired.
            Sleep(2600);
            return 0;
        }
        delay.worker->cancel();
        Sleep(80);
        if (SetClipboardData(CF_UNICODETEXT, delay.block.get())) {
            (void)delay.block.release();
            delay.rendered = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

template<class Condition>
void wait_ui(Condition ready) {
    const auto until = Clock::now() + 10s;
    while (!ready()) {
        CHECK(Clock::now() < until);
        MsgWaitForMultipleObjectsEx(0, nullptr, 2, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

void check_copy(HWND window, const std::wstring& original, std::string_view expected,
                std::string_view wps={},std::string_view wpp={}) {
    auto session = wil::open_clipboard(window);
    CHECK(session);
    auto text = GetClipboardData(CF_UNICODETEXT);
    CHECK(text);
    wil::unique_hglobal_locked locked(text);
    CHECK(locked.get() && GlobalSize(text) >= (original.size() + 1) * sizeof(wchar_t));
    CHECK(std::memcmp(original.c_str(), locked.get(), (original.size() + 1) * sizeof(wchar_t)) == 0);
    const auto native=RegisterClipboardFormatW(L"Kingsoft WPS 9.0 Format");
    CHECK(native && !!IsClipboardFormatAvailable(native)==!wps.empty());
    if (!wps.empty()) {
        const auto data=GetClipboardData(native);
        CHECK(data && GlobalSize(data)>=wps.size());
        wil::unique_hglobal_locked docx(data);
        CHECK(docx.get() && std::memcmp(docx.get(),wps.data(),wps.size())==0);
    }
    const auto slides=RegisterClipboardFormatW(L"Art::Text ClipFormat");
    CHECK(slides && !!IsClipboardFormatAvailable(slides)==!wpp.empty());
    if (!wpp.empty()) {
        const auto data=GetClipboardData(slides);
        CHECK(data && GlobalSize(data)>=wpp.size());
        wil::unique_hglobal_locked drawing(data);
        CHECK(drawing.get() && std::memcmp(drawing.get(),wpp.data(),wpp.size())==0);
    }
    const UINT format = RegisterClipboardFormatW(L"HTML Format");
    if (expected.empty()) { CHECK(!IsClipboardFormatAvailable(format)); return; }
    auto html = GetClipboardData(format);
    CHECK(html);
    wil::unique_hglobal_locked body(html);
    CHECK(body.get());
    const auto view = decode_cf_html({static_cast<const std::byte*>(body.get()), GlobalSize(html)});
    CHECK(view && view->fragment == expected);
    CHECK(IsClipboardFormatAvailable(RegisterClipboardFormatW(L"TeXHop.Source.v1")));
}

int run(HDESK desktop, bool benchmark) {
    CHECK(CountClipboardFormats() == 0);
    WNDCLASSW wc{};
    wc.lpszClassName = L"TeXHop.Integration";
    wc.lpfnWndProc = source_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    CHECK(RegisterClassW(&wc));
    Delay delay;
    wil::unique_hwnd owner(CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, wc.hInstance, &delay));
    CHECK(owner);
    std::mutex mutex;
    std::optional<Report> result;
    std::atomic_bool stopped{}, failed{};
    Worker worker([&](const Report& r) {
        if (r.worker_stopped) { failed = r.worker_failed; stopped = true; return; }
        std::scoped_lock guard(mutex);
        result = r;
    }, desktop);
    delay.worker = &worker;
    wait_ui([&] { return worker.window() || stopped; });
    CHECK(!failed);
    const auto complete = [&](std::uint64_t id) {
        wait_ui([&] { std::scoped_lock guard(mutex); return result.has_value() || stopped; });
        std::scoped_lock guard(mutex);
        CHECK(result && result->commit.job_id == id);
        const auto r = *result;
        result.reset();
        return r;
    };
    const auto sample = resource(IDR_SAMPLE);
    const auto source = to_utf16(sample).value();
    const auto reference = Converter{}.convert(sample);
    CHECK(reference && !source.empty());
    std::vector<double> elapsed;
    for (int i = 0; i < (benchmark ? 101 : 2); ++i) {
        copy(owner.get(), source);
        const auto start = Clock::now();
        const auto r = complete(worker.submit(i == 1 ? Mode::Once : Mode::Manual,
                                               GetClipboardSequenceNumber(),{.deadline=start+30s}));
        elapsed.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        if (r.commit.state != CommitState::Published)
            std::fprintf(stderr, "capture/commit=%d conversion=%d\n", int(r.commit.error),
                r.conversion_error ? int(r.conversion_error->code) : -1);
        CHECK(r.commit.state == CommitState::Published && r.formulas == 6);
        check_copy(owner.get(), source, reference->html());
    }
    std::printf("Manual + once: exact HTML and UTF-16, six equations. First=%.2f ms\n", elapsed[0]);
    if (benchmark) {
        elapsed.erase(elapsed.begin());
        std::ranges::sort(elapsed);
        std::printf("100 repeated requests including worker handoff: median=%.2f p95=%.2f ms\n",
            (elapsed[49] + elapsed[50]) / 2, elapsed[94]);
    }
    const auto self = complete(worker.submit(Mode::Manual, GetClipboardSequenceNumber()));
    CHECK(self.commit.error == ClipboardError::OwnWrite);
    if (!benchmark) {
        Limits limits;
        limits.wps=limits.wpp=true;
        const auto both=Converter{}.convert(sample,limits);
        CHECK(both && !both->wps().empty() && !both->wpp().empty() && both->html()==reference->html());
        for (auto mode:{Mode::Manual,Mode::Once,Mode::Auto}) {
            copy(owner.get(),source);
            const auto r=complete(worker.submit(mode,GetClipboardSequenceNumber(),{.wps=true,.wpp=true}));
            CHECK(r.commit.has_wps && r.commit.has_wpp && r.conversion.wps_count==6);
            check_copy(owner.get(),source,both->html(),both->wps(),both->wpp());
            CHECK(complete(worker.submit(Mode::Restore,r.commit.written_seq)).commit.state==CommitState::Restored);
            check_copy(owner.get(),source,{});
        }
        std::puts("WPS binary, HTML, Unicode and restore match for all three modes.");
    }
    copy(owner.get(), L"plain");
    auto plain = complete(worker.submit(Mode::Once, GetClipboardSequenceNumber()));
    CHECK(plain.commit.error == ClipboardError::NoMath);
    check_copy(owner.get(), L"plain", {});
    copy(owner.get(), L"\\(y\\) then \\(x");
    auto bad = complete(worker.submit(Mode::Manual, GetClipboardSequenceNumber()));
    CHECK(bad.conversion_error && bad.conversion_error->code == ConvertCode::UnclosedDelimiter);
    check_copy(owner.get(), L"\\(y\\) then \\(x", {});

    copy(owner.get(), source);
    const auto stale = GetClipboardSequenceNumber();
    copy(owner.get(), L"new $x$");
    const auto replaced = complete(worker.submit(Mode::Manual, stale));
    CHECK(replaced.commit.error == ClipboardError::Stale);
    check_copy(owner.get(), L"new $x$", {});
    delay.block = make_text(source);
    {
        auto open = wil::open_clipboard(owner.get());
        CHECK(open && EmptyClipboard());
        SetClipboardData(CF_UNICODETEXT, nullptr);
    }
    const auto late = complete(worker.submit(Mode::Manual, GetClipboardSequenceNumber()));
    CHECK(delay.rendered && late.commit.error == ClipboardError::Cancelled);
    check_copy(owner.get(), source, {});
    std::puts("Own write, plain text, malformed input, stale version, delayed render + cancel: OK");
    delay.timeout=true;
    {
        auto open=wil::open_clipboard(owner.get());
        CHECK(open && EmptyClipboard());
        SetClipboardData(CF_UNICODETEXT,nullptr);
    }
    const auto slow=complete(worker.submit(Mode::Manual,GetClipboardSequenceNumber()));
    CHECK(slow.commit.error==ClipboardError::ReadTimeout && !slow.publish_attempted);
    // A timeout report alone is insufficient. Reopen and populate this same
    // private station, restart the child, then verify both published formats.
    copy(owner.get(),source);
    const auto recovered=complete(worker.submit(Mode::Auto,GetClipboardSequenceNumber()));
    CHECK(recovered.reader_restarted && recovered.commit.state==CommitState::Published);
    check_copy(owner.get(),source,reference->html());
    std::puts("Timeout released private clipboard and the next request succeeded.");
    worker.shutdown();
    wait_ui([&] { return stopped.load(); });
    CHECK(!failed);
    return 0;
}
}

int main(int argc, char** argv) try {
    if (argc>1 && std::string_view(argv[1])=="--texhop-reader") return texhop::reader::run(true);
    if (argc != 2 || (std::string_view(argv[1]) != "--private" && std::string_view(argv[1]) != "--bench")) {
        std::puts("Run explicitly with --private or --bench. Requires a new private window station.");
        return 2;
    }
    Station isolated;
    if (!isolated.initialize()) {
        std::fprintf(stderr, "Could not create isolated station (%lu), no clipboard access.\n",
                     GetLastError());
        return 3;
    }
    std::puts("New, verified non-visible station; no access to the interactive clipboard.");
    return run(isolated.desktop, std::string_view(argv[1]) == "--bench");
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
}
