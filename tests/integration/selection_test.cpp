// A live, explicit diagnostic for rich text copied from a real Chromium selection.
// Never prints either clipboard representation. Only a byte-exact match for the
// public three-equation fixture may be submitted by --convert-fixture.
#include "app/worker.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include "win32/clipboard.hpp"
#include <cstdio>
#include <condition_variable>
#include <string_view>

int main(int argc, char** argv) try {
    using namespace texhop;
    const std::string_view action = argc == 2 ? argv[1] : "";
    if (action != "--inspect" && action != "--convert-fixture") {
        std::puts("Use --inspect (read only) or --convert-fixture (replaces only the exact sample).");
        return 2;
    }
    const auto seq = GetClipboardSequenceNumber();
    wil::unique_hwnd win(CreateWindowExW(0, L"STATIC", L"TeXHop.SelectionTest",
        0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr));
    if (!win || !seq) return 3;
    WinClipboard source(win.get());
    const auto selection = source.read(Request{1, Mode::Manual, seq, {}, {}});
    if (!selection) {
        std::printf("Read skipped: %s (code %d). No write.\n",
            selection.error() == ClipboardError::Unsupported ? "unsupported formats" : "policy or read error",
            int(selection.error()));
        return 4;
    }
    auto expected = resource(IDR_MAGNETIZATION);
    while (expected.ends_with('\r') || expected.ends_with('\n')) expected.remove_suffix(1);
    const auto text = to_utf8(selection->original);
    if (expected.empty() || !text || *text != expected) {
        std::puts("Not the fixed selection. No write.");
        return 5;
    }
    const auto html = Converter{}.convert(*text);
    if (!html || html->display_count() != 3 || html->inline_count() ||
        !html->html().contains("<mfrac>") || !html->html().contains("我们来检查一下单位。")) {
        std::puts("Unexpected structure. No write.");
        return 6;
    }
    std::printf("Source matched. CF_HTML=%d. 3 display equations, unit fraction retained.\n",
                int(selection->has_html()));
    if (action == "--inspect") return 0;

    std::mutex mutex;
    std::condition_variable cv;
    std::optional<Report> result;
    Worker worker([&](const Report& report) {
        std::scoped_lock lock(mutex);
        result = report;
        cv.notify_one();
    });
    const auto job = worker.submit(Mode::Manual, selection->snapshot_seq);
    std::unique_lock lock(mutex);
    if (!job || !cv.wait_for(lock, std::chrono::seconds(8), [&]{ return result.has_value(); })) return 7;
    const bool published = result->commit.state == CommitState::Published;
    std::printf("Worker published=%d equations=%zu original=%d html=%d marker=%d error=%d\n",
        int(published), result->formulas, int(result->commit.has_text), int(result->commit.has_html),
        int(result->commit.has_marker), int(result->commit.error));
    return published && result->formulas == 3 ? 0 : 8;
} catch (...) { return 1; }
