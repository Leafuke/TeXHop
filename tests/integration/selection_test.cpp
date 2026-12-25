// A live, explicit diagnostic for rich text copied from a real Chromium selection.
// Never prints either clipboard representation. Only a byte-exact match for the
// public three-equation fixture may be submitted by --convert-fixture.
#include "app/worker.hpp"
#include "app/reader_client.hpp"
#include "core/inspection.hpp"
#include <filesystem>
#include <fstream>
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "ids.h"
#include "win32/clipboard.hpp"
#include <cstdio>
#include <condition_variable>
#include <string_view>

namespace {
using namespace texhop;
namespace fs=std::filesystem;
int show(const inspection::Review& review, bool save) {
    std::puts(inspection::describe(review).c_str());
    if (!review) return 4;
    if (!save) return 0;
    auto sample=inspection::synthesize(*review);
    if (!sample) { std::puts("Summary only: no equivalent synthetic example."); return 5; }
    const auto dir=fs::path("out/verify")/("case-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    fs::create_directories(dir.parent_path());
    if (!fs::create_directory(dir)) return 6;
    auto write=[&](const char* name, const void* data, std::size_t size) {
        std::ofstream file(dir/name,std::ios::binary);
        file.exceptions(std::ios::failbit|std::ios::badbit);
        file.write(static_cast<const char*>(data),static_cast<std::streamsize>(size));
        file.close();
    };
    const auto text=to_utf8(sample->original).value();
    write("input.txt",text.data(),text.size());
    if (sample->has_html()) write("input.cfhtml",sample->html_backup.data(),sample->html_backup.size());
    std::puts(("Synthetic case: "+dir.generic_string()).c_str());
    return 0;
}

int replay(const fs::path& dir) {
    Snapshot sample{};
    const auto text=dir/"input.txt", html=dir/"input.cfhtml";
    auto read=[](const fs::path& path, auto& buffer, std::size_t max) {
        auto n=fs::file_size(path);
        if (n>max) throw std::length_error("oversized");
        buffer.resize(static_cast<std::size_t>(n));
        std::ifstream file(path,std::ios::binary);
        file.exceptions(std::ios::failbit|std::ios::badbit);
        file.read(reinterpret_cast<char*>(buffer.data()),static_cast<std::streamsize>(n));
    };
    std::string raw;
    read(text,raw,1u<<20);
    sample.original=to_utf16(raw).value();
    if (fs::exists(html)) read(html,sample.html_backup,max_cf_html_bytes);
    const auto replay=inspection::inspect(sample);
    const auto expected=dir/"expected.json";
    if (fs::exists(expected)) {
        std::string wanted;
        read(expected,wanted,4096);
        if (!replay || inspection::expectation(*replay)!=wanted) {
            std::puts("Synthetic result differs from expected.json.");
            return 8;
        }
        std::puts("Synthetic result matches expected.json.");
    }
    return show(replay,false);
}
}

int wmain(int argc, wchar_t** argv) try {
    if (argc>1 && std::wstring_view(argv[1])==texhop::reader::option) return texhop::reader::run();
    using namespace texhop;
    if (argc==3 && std::wstring_view(argv[1])==L"--replay") return replay(argv[2]);
    const std::wstring_view action = argc == 2 ? argv[1] : L"";
    if (action==L"--example") {
        Snapshot sample{};
        sample.original=L"测试 x²";
        sample.html_backup=encode_cf_html("测试 <span data-math-source='x^3'>x²</span>").value();
        return show(inspection::inspect(sample),true);
    }
    if (action != L"--inspect" && action != L"--export" && action != L"--convert-fixture") {
        std::puts("Offline: --example | --replay DIR. Live: --inspect | --export | --convert-fixture (fixed sample only).");
        return 2;
    }
    const auto seq = GetClipboardSequenceNumber();
    wil::unique_hwnd win(CreateWindowExW(0, L"STATIC", L"TeXHop.SelectionTest",
        0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr));
    if (!win || !seq) return 3;
    WinClipboard source(win.get());
    if (action != L"--convert-fixture")
        return show(inspection::read_only(source,seq),action==L"--export");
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
    const auto input=prepare_selection(*selection);
    if (!input) return 6;
    const auto html = input->convert();
    if (!html || html->display_count() != 3 || html->inline_count() ||
        !html->html().contains("<mfrac>") || !html->html().contains("我们来检查一下单位。")) {
        std::puts("Unexpected structure. No write.");
        return 6;
    }
    std::printf("Source matched. CF_HTML=%d. 3 display equations, unit fraction retained.\n",
                int(selection->has_html()));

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
