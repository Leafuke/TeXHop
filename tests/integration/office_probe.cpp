// Never registered with CTest. Only the explicit --publish action can change
// the desktop clipboard; all inputs are embedded, synthetic test cases.
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "core/zip.hpp"
#include "fake_port.hpp"
#include "win32/clipboard.hpp"
#include "ids.h"
#include <wil/resource.h>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <string_view>
#include <stdexcept>

namespace {
using namespace texhop;
using namespace std::literals;
struct Sample {
    std::string_view name;
    std::string_view input;
    std::size_t count;
    std::string_view rich{};
};

int probe(const Sample& sample, bool publish, bool emit_html = false, bool wps=false, bool packet=false, bool wpp=false) {
    const DecodedHtml source{sample.rich, sample.rich, sample.rich};
    Limits limits;
    limits.wps=wps;
    limits.wpp=wpp;
    const auto converted = Converter{}.convert(sample.input, limits, {}, {}, sample.rich.empty() ? nullptr : &source);
    const auto original = to_utf16(sample.input);
    if (!converted || !original ||
        converted->display_count() + converted->inline_count() != sample.count) return 1;
    const auto payload = encode_cf_html(converted->html());
    if (!payload) return 1;
    const auto decoded = decode_cf_html(*payload);
    if (!decoded || decoded->fragment != converted->html() ||
        selected_math(*decoded) != MathPresence::Present) return 1;
    if (packet) {
        // Exercise the normal commit path with a simulated port. Only synthetic
        // fixtures leave this process. Never open the desktop clipboard here.
        namespace sim=texhop::testing;
        auto backend=std::make_unique<sim::Fake>();
        auto& port=*backend;
        port.replace(*original);
        if (!sample.rich.empty()) port.at(sim::F::Html)=encode_cf_html(sample.rich).value();
        Request request{1,Mode::Manual,port.seq};
        request.wps=wps;
        request.wpp=wpp;
        Clipboard cb(std::move(backend),SessionId{});
        auto snapshot=cb.read(request);
        if (!snapshot) return 1;
        auto result=cb.commit(request,*snapshot,converted->html(),[]{return true;},{},false,converted->wps(),converted->wpp());
        if (result.has_wps!=wps || result.has_wpp!=wpp || !result.has_marker || result.state!=CommitState::Published) return 1;
        std::vector<ZipPart> parts;
        const auto part=[&](sim::F format,const char* name) {
            if (port.order.at(parts.size())!=format) throw std::logic_error("clipboard format order");
            parts.push_back({name,std::string(sim::raw(port.at(format)))});
        };
        part(sim::F::Html,"html.bin");
        part(sim::F::Text,"unicode.bin");
        if (wps) part(sim::F::Wps,"wps.docx");
        if (wpp) part(sim::F::Wpp,"wpp.zip");
        part(sim::F::Marker,"marker.bin");
        port.audit();
        auto bytes=stored_zip(parts,{});
        return _setmode(_fileno(stdout),_O_BINARY)!=-1 &&
            std::fwrite(bytes.data(),1,bytes.size(),stdout)==bytes.size()?0:1;
    }
    if (wps) {
        if (converted->report().wps_count+converted->report().wps_literal!=sample.count || _setmode(_fileno(stdout),_O_BINARY)==-1) return 1;
        const auto docx=converted->wps();
        return !docx.empty() && std::fwrite(docx.data(),1,docx.size(),stdout)==docx.size()?0:1;
    }
    if (emit_html) {
        const auto html = decoded->context;
        return std::fwrite(html.data(), 1, html.size(), stdout) == html.size() ? 0 : 1;
    }
    std::printf("%s: %zu inline, %zu display, %zu CF_HTML bytes\n", sample.name.data(),
        converted->inline_count(), converted->display_count(), payload->size());
    if (!publish) return 0;
    if (MessageBoxW(nullptr, L"仅限隔离测试会话。此操作将覆盖当前剪贴板，无法撤销。\n"
            L"确认已使用可丢弃的测试剪贴板和临时文档？", L"TeXHop · Office 夹具测试",
            MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES) return 2;
    wil::unique_hwnd window(CreateWindowExW(0, L"STATIC", L"TeXHop.Test", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr));
    if (!window) return 1;
    WinClipboard port(window.get());
    const auto result = port.publish_fixture(*original, converted->html());
    if (result.state != CommitState::Published) {
        std::fprintf(stderr, "Write failed; clipboard may have changed. state=%d\n",
                     static_cast<int>(result.state));
        return 1;
    }
    std::puts("Published HTML + original. Paste in a disposable Word/OneNote document and Notepad.");
    return 0;
}
}

int main(int argc, char** argv) try {
    const Sample samples[] = {
        {"base", texhop::resource(IDR_SAMPLE), 6},
        {"lecture", texhop::resource(IDR_LECTURE_TEXT), 3, texhop::resource(IDR_LECTURE_HTML)},
        {"layout", "讲义 5. 题目 $x$ 8. 参考 6. 代码 H2O 条件 公式 甲 $y$ 乙", 2,
            "<h2>讲义</h2><ol start='5'><li>题目 $x$<ol start='8'><li><a href='https://example.org/path'>参考</a></li></ol></li>"
            "<li><code>代码</code> H<sub>2</sub>O</li></ol><table><tr><th>条件</th><th>公式</th></tr>"
            "<tr><td>甲</td><td rowspan='2'>$y$</td></tr><tr><td>乙</td></tr></table>"},
        {"lecture-text", texhop::resource(IDR_LECTURE_TEXT), 3},
        {"complex", texhop::resource(IDR_COMPLEX), 6},
        {"complex-rich", texhop::resource(IDR_COMPLEX), 6, texhop::resource(IDR_COMPLEX_KATEX)},
        {"mixed", "x 与 y，错误 \\(\\bad\\)。", 2,
            R"(<p><math><mi>x</mi></math> 与 <span data-math-source="y">y</span>，错误 \(\bad\)。</p>)"},
        {"fallback", R"(甲 $x$ 乙 $\phantom{x}+a$ 丙 $y$)", 3},
        {"native", "已有 x 与 yz", 2, "<p>已有 <math><mi>x</mi></math> 与 <math><mfrac><mi>y</mi><mi>z</mi></mfrac></math></p>"},
        {"single", R"(\[\frac{1}{2d}\])", 1},
        {"laplace", R"(**变换与矩阵**

取行内分式 \(\frac{1}{2d}\) 作为对照。

原函数的变换为

\[ F(p)=\int_0^\infty f(t)e^{-pt}\,\mathrm dt \]

导函数的变换为

\[ \mathcal L[f'(t)]=\int_0^\infty f'(t)e^{-pt}\,\mathrm dt \]

下方矩阵含有三个空位。

\[\begin{pmatrix}1&&3\\&5&6\\7&8&\end{pmatrix}\]

对照结束。)", 4},
        {"adjacent", "$$a=b$$\n$$c=d$$", 2},
        {"table", "| 项目 | 公式 |\n| --- | --- |\n| 比值 | $\\frac{x}{2}$ |", 1},
        {"matrix", R"(\[\begin{pmatrix}1&\\3&4\end{pmatrix}\])", 1},
        {"aligned", R"(\[\begin{aligned}x&=a\\y&=\frac{1}{2}\end{aligned}\])", 1},
        {"limits", R"(上限 \(\int_0^1 x\,dx\) 与 \(\vec{F}\)
\[\begin{cases}1&x>0\\0&x\le 0\end{cases}\])", 3}
    };
    if (argc == 2 && std::string_view(argv[1]) == "--check") {
        for (const auto& s : samples) if (s.name!="native" && probe(s, false)) return 1;
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--publish") {
        for (const auto& s : samples) if (s.name == argv[2]) return probe(s, true);
    }
    if (argc == 3 && std::string_view(argv[1]) == "--html") {
        for (const auto& s : samples) if (s.name == argv[2]) return probe(s, false, true);
    }
    if (argc==3) {
        const std::string_view cmd=argv[1];
        if (cmd=="--packet" || cmd=="--default-packet" || cmd=="--wpp-packet" || cmd=="--both-packet") {
            for (const auto& s:samples) if (s.name==argv[2])
                return probe(s,false,false,cmd=="--packet" || cmd=="--both-packet",true,
                             cmd=="--wpp-packet" || cmd=="--both-packet");
        }
    }
    if (argc == 3 && std::string_view(argv[1]) == "--wps") {
        for (const auto& s : samples) if (s.name == argv[2]) return probe(s, false, false, true);
    }
    std::puts("texhop_office_probe --check  (offline)\n"
        "texhop_office_probe --html|--wps|--packet|--default-packet|--wpp-packet|--both-packet|--publish base|lecture|lecture-text|layout|complex|complex-rich|mixed|fallback|native|single|laplace|adjacent|table|matrix|aligned|limits");
    return 2;
} catch (...) { return 1; }
