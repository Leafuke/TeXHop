#include "engine/quickjs_engine.hpp"
#include "test.hpp"
#include "core/converter.hpp"
#include "core/resource.hpp"
#include "core/unicode.hpp"
#include "core/validate.hpp"
#include "ids.h"

#include <windows.h>
#include <array>
#include <chrono>
#include <string>
#include <thread>

using namespace texhop;
using namespace std::literals;

namespace {
std::size_t count(std::string_view text, std::string_view sub) {
    std::size_t n{};
    for (auto pos = text.find(sub); pos != text.npos; pos = text.find(sub, pos + sub.size())) ++n;
    return n;
}

std::string good(std::string_view source, std::size_t inlines, std::size_t displays,
                 const Limits& limits = {}) {
    const auto result = Converter{}.convert(source, limits);
    if (!result) throw std::runtime_error("unexpected conversion error " +
        std::to_string(static_cast<int>(result.error().code)));
    CHECK(result->inline_count() == inlines);
    CHECK(result->display_count() == displays);
    const auto html = result->html();
    CHECK(count(html, "<math xmlns=\"http://www.w3.org/1998/Math/MathML\"") == inlines + displays);
    CHECK(count(html, "display=\"block\"") == displays);
    for (auto bad : {"<img", "<span", "<script", "<annotation", "<semantics", "<merror",
                     " href=", " src=", " style=", " onclick="}) CHECK(!html.contains(bad));
    return std::string(html);
}

ConvertReason reject(std::string_view source, ConvertCode wanted, const Limits& limits = {}) {
    const auto result = Converter{}.convert(source, limits);
    CHECK(!result);
    if (result.error().code != wanted)
        throw std::runtime_error("unexpected rejection code " +
            std::to_string(static_cast<int>(result.error().code)));
    return result.error();
}
}

TEST(B01) {
    CHECK(_MSVC_LANG == 202302L && __cpp_lib_expected >= 202211L);
    CHECK(sizeof(void*) == 8);
    CHECK(std::expected<int, int>{41}.transform([](int v) { return v + 1; }).value() == 42);
}
TEST(B02) {
    constexpr auto sample = "磁场、μ、𝑩、🧲 \" ' \\\\ \r\n );throw 1; //\0x"sv;
    CHECK(!resource(IDR_ECHO).empty() && resource(IDR_ECHO).back() != '\0');
    CHECK(engine::check_bridge(sample));
    CHECK(to_utf8(to_utf16(sample).value()) == sample);
    CHECK(!to_utf16("\xc0\x80"));
    CHECK(!to_utf8(std::wstring{wchar_t(0xd800)}));
}
TEST(B03) {
    const auto* base = reinterpret_cast<const std::byte*>(GetModuleHandleW(nullptr));
    CHECK(base);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    CHECK(headers->OptionalHeader.SizeOfStackReserve == 8u << 20);
    CHECK(headers->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64);
    for (const unsigned id : {IDR_KATEX, IDR_MARKDOWN, IDR_TEX_PLUGIN, IDR_CONVERT, IDR_MATH_RULES,
                             IDR_RICH_INPUT, IDR_KATEX_BRIDGE, IDR_PARSE5})
        CHECK(!resource(id).empty());
#ifdef _DLL
    CHECK(false);
#endif
}
TEST(T01) {
    const auto source = resource(IDR_SAMPLE);
    const auto s = good(source, 3, 3);
    CHECK(count(s, "<mfrac>") == 3);
    CHECK(count(s, "<msqrt>") == 1);
    CHECK(count(s, "<menclose notation=\"box\">") == 1);
    CHECK(count(s, "mathvariant=\"bold-italic\"") == 2);
    CHECK(s.contains("<h3>用磁偶极子近似验证安培力积分</h3>"));
    CHECK(s.contains("<strong>安培力积分给出的精确解</strong>"));
    CHECK(s.contains("<mn>2</mn><mi>π</mi><mi>d</mi>"));
    CHECK(s.contains("<mfrac><mi>d</mi><msqrt>"));
    CHECK(s.contains("</mfrac><mo>−</mo><mn>1</mn>"));
    CHECK(s.contains("<mn>2</mn><msup><mi>d</mi><mn>2</mn>"));
    CHECK(s.contains("<mi>μ</mi>"));
    CHECK(!s.contains("\\frac"));
    CHECK(s.find("先判断") < s.find("安培力积分给出的精确解"));
    std::string batch, expected;
    for (int i = 0; i != 10; ++i) { batch += std::string(source) + "\n\n"; expected += s; }
    CHECK(good(batch, 30, 30) == expected);
    CHECK(good(source, 3, 3) == s);
}
TEST(T02) {
    const auto source = "电流 \\(I_1\\)，电阻 $R$。\n\\[a=b\\]\n$$c=d$$";
    const auto initial = good(source, 2, 2);
    CHECK(good(source, 1, 2, {.enable_single_dollar = false}).contains("$R$"));
    CHECK(good(source, 2, 2) == initial);
}
TEST(T03) {
    const auto s = good("~~~math\n$x$\n~~~\n\n    \\(no\n\n\x60\\[code\\]\x60 和 \\(x\\)", 1, 0);
    CHECK(s.contains("<code>\\[code\\]</code>"));
    CHECK(s.contains("$x$") && s.contains("\\(no"));
}
TEST(T04) {
    CHECK(good(R"(价格 $10 和 $20，US$30，\$，另有 \(x\) 和 $y$。)", 2, 0)
          .contains("价格 $10 和 $20，US$30，$"));
    reject("US$30", ConvertCode::NoMath);
}
TEST(T05) {
    const auto s = good("- 一\n  - 二 $x$\n\n| 甲 | 乙 |\n|---|---|\n| $\\frac12$ | 结论 |", 2, 0);
    CHECK(count(s, "<ul>") == 2 && count(s, "<td>") == 2);
    CHECK(s.contains("<mfrac>") && s.contains("</math></td><td>结论</td>"));
}
TEST(T06) {
    constexpr auto prefix = "正常 $y$ 🧲\r\n\r\n"sv;
    const auto part = Converter{}.convert(std::string(prefix) + "\\(\\nonsense{x}\\)");
    CHECK(part && part->converted() == 1 && part->report().literal == 1);
    CHECK(part->html().contains("\\(\\nonsense{x}\\)"));
    const auto why = reject("🧲 \\(\\nonsense{x}\\)", ConvertCode::ParseFailed);
    CHECK(why.input_byte == 5 && why.formula_number == 1);
    reject(R"($y$ \(\gdef\a{\a}\a\))", ConvertCode::LimitExceeded);
    good("$y$", 1, 0);
}
TEST(T12) {
    const auto s = good("<script>bad()</script> [链接](https://example.invalid) "
                        "![<img>](https://example.invalid/image) [危险](javascript:bad()) $x$", 1, 0);
    CHECK(s.contains("&lt;script&gt;") && s.contains("&lt;img&gt;"));
    CHECK(!s.contains("example.invalid") && !s.contains("javascript:"));
    reject("$x$\0bad"sv, ConvertCode::InvalidInput);
    reject("$x$\xff"sv, ConvertCode::InvalidInput);
}
TEST(T13) {
    const auto s = good(R"(\[
\begin{aligned}
a&=1\\
\frac{x}{2}&=y
\end{aligned}
\]
\[\begin{pmatrix}1&\\3&4\end{pmatrix}\]
\[\begin{cases}1&x>0\\0&x\le 0\end{cases}\]
\(\int_0^1 x\,dx\) 和 $\vec{F}$)", 2, 3);
    CHECK(count(s, "<mtable ") == 3 && count(s, "<mtd>") == 8 && count(s, "<maligngroup />") == 4);
    CHECK(s.contains("<mfrac>") && s.contains("<msubsup><mo>∫</mo>") && s.contains("<mover"));
}
TEST(T15) {
    const std::string table = "测试 $y$\n\n|列1|列2|\n|---|---|\n";
    for (auto cell : {"$|x|$", "$\\|x\\|$", "$P(A|B)$", "$x$ | 多余"}) {
        const auto err = reject(table + "| " + cell + " | 结论 |", ConvertCode::AmbiguousTable);
        CHECK(err.input_byte == table.size());
    }
    const auto s = good(table + "| $\\lvert x\\rvert$ | 结论 |\n| $\\lVert x\\rVert$ | 结论 |", 3, 0);
    CHECK(count(s, "∣") == 2 && count(s, "∥") == 2 && count(s, "<td>结论</td>") == 2);
}
TEST(T16) {
    for (auto broken : {"\\(x", "\\[x", "$$x"}) {
        const auto input = "正常 \\(y\\) 加未闭合 "s + broken;
        reject(input, ConvertCode::UnclosedDelimiter);
        good("~~~\n" + input + "\n~~~\n$x$", 1, 0);
    }
}
TEST(T17) {
    for (auto marker : {"\\[a+b\\]", "$$a+b$$"}) {
        const auto s = good("前 "s + marker + " 后，另有 $y$", 1, 1);
        CHECK(s.starts_with("<p>前 </p><math ") && s.contains("</math><p> 后"));
    }
    CHECK(good("$$a$$ 后文", 0, 1).ends_with("</math><p> 后文</p>"));
    CHECK(good("$$a$$\n$$b$$", 0, 2).contains("</math><math "));
}
TEST(T18) {
    reject(R"([\(a](url)\))", ConvertCode::UnclosedDelimiter);
    CHECK(!good(R"([\(a\)](url))", 1, 0).contains("url"));
}
TEST(T19) {
    reject("\\[\\]", ConvertCode::InvalidStructure);
    reject(R"(\(\gdef\X{x}\))", ConvertCode::InvalidStructure);
    const std::string macro = R"(\(\gdef\X{x}\X\))";
    good(macro, 1, 0);
    CHECK(good(macro + "\\(\\X\\)", 1, 0).contains("\\(\\X\\)"));
    reject("\\(\\X\\)", ConvertCode::ParseFailed);
}
TEST(T20) {
    for (auto tex : {"\\href{https://example.invalid}{x}", "\\includegraphics{a}", "\\htmlClass{c}{x}"})
        reject("$y$ \\("s + tex + "\\)", ConvertCode::ForbiddenCommand);
    reject("\\(x%+y\\)", ConvertCode::ParseFailed);
    const auto s = good(R"(\(\text{中文}\) 和 \(\textcolor{red}{x}\))", 2, 0);
    CHECK(s.contains("中文") && s.contains("mathcolor=\"red\""));
}
TEST(T21) {
    const RenderControl control{{}, RenderClock::time_point::max()};
    const std::string start = "<math xmlns=\"http://www.w3.org/1998/Math/MathML\">";
    const auto math = start + "<mi>x</mi></math>";
    CHECK(validate_fragment({math, 1, 0}, control));
    for (const auto& bad : {math + math, "<math><mi>x</mi></math>"s, math + "<img/>",
             math + "<p onclick=\"x\">text</p>", start + "<mrow/></math>",
             start + "<mfrac><mi>x</mi></mfrac></math>", math + "<p><p>x</p></p>",
             start + "<merror>x</merror></math>", "<!DOCTYPE outer>" + math,
             start + "<mfrac><mrow/><mi>d</mi></mfrac></math>"}) {
        CHECK(!validate_fragment({bad, 1, 0}, control));
    }
}
TEST(T258_LastLine) {
    Limits anchors;
    anchors.compare_sources=true;
    for (const auto& eol:{"\n"s,"\r\n"s,"\r"s}) {
        const auto prefix="$\\bad$"+eol+eol+"🧲 prefix ";
        const auto result=reject(prefix+R"($\href{x}{y}$)",ConvertCode::ForbiddenCommand,anchors);
        CHECK(result.formula_number==2 && result.input_byte==prefix.size());
    }
}
TEST(T258) {
    std::string input(131072,'A');
    input+="\n\n$y$ ";
    const auto first=input.size();
    for (int i=0;i<300;++i) input+="$\\bad$ ";
    const auto answer=Converter{}.convert(input);
    CHECK(answer && answer->converted()==1 && answer->report().literal==300);
    CHECK(answer->report().first_issue && answer->report().first_issue->formula_number==2 &&
          answer->report().first_issue->input_byte==first && count(answer->html(),"$\\bad$")==300);
    for (auto prefix:{"🧲中文\r\n\r\n$y$ "s,"> 中文 $y$ "s,"- 🧲 $y$ "s}) {
        const auto sample=prefix+"$\\bad$ $\\bad$ ";
        const auto mixed=Converter{}.convert(sample);
        CHECK(mixed && mixed->report().literal==2 && mixed->report().first_issue &&
              mixed->report().first_issue->input_byte==prefix.size());
        const auto fatal=reject(sample+R"($\href{x}{y}$)",ConvertCode::ForbiddenCommand);
        CHECK(fatal.input_byte==sample.size() && fatal.formula_number==4);
    }
}
TEST(T22) {
    std::string many;
    for (int n = 0; n < 500; ++n) many += "$x$ ";
    good(many, 500, 0);
    reject(many + "$x$", ConvertCode::LimitExceeded);
    std::string tex = "\\text{";
    for (int i = 0; i < 9997; ++i) tex += "中";
    tex += "ab}";
    CHECK(tex.size() == 30000);
    good("$" + tex + "$", 1, 0);
    reject("$" + tex + "x$", ConvertCode::LimitExceeded);
    const auto input = "中文 $x$"sv;
    Limits l;
    l.max_input_bytes = input.size();
    const auto normal = good(input, 1, 0, l);
    reject(std::string(input) + " ", ConvertCode::LimitExceeded, l);
    l.max_output_bytes = normal.size();
    CHECK(good(input, 1, 0, l) == normal);
    --l.max_output_bytes;
    reject(input, ConvertCode::LimitExceeded, l);
}
TEST(T23) {
    const auto sample = resource(IDR_SAMPLE);
    std::stop_source source;
    source.request_stop();
    auto cancelled = Converter{}.convert(sample, {}, source.get_token());
    CHECK(!cancelled && cancelled.error().code == ConvertCode::Cancelled);
    Limits l;
    l.conversion_timeout = 1ms;
    reject(sample, ConvertCode::LimitExceeded, l);
    l = {};
    l.max_js_heap_bytes = 512u << 10;
    reject(sample, ConvertCode::LimitExceeded, l);
    l = {};
    l.max_js_stack_bytes = 8192;
    reject(sample, ConvertCode::LimitExceeded, l);
    good(sample, 3, 3);
}

TEST(T100) {
    std::string plain;
    for (int i=0;i<512;++i) plain+="🧲中文与 123，";
    const auto source=plain+"\n\n$x$\n\n"+plain;
    const auto html=good(source,1,0);
    CHECK(html.starts_with("<p>"+plain+"</p>"));
    Limits limits;
    limits.max_output_bytes=html.size();
    CHECK(good(source,1,0,limits)==html);
    --limits.max_output_bytes;
    auto rejected=Converter{}.convert(source,limits);
    CHECK(!rejected && rejected.error().code==ConvertCode::LimitExceeded);
}
