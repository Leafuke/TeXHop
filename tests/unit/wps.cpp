#include "test.hpp"
#include "core/omml/tree.hpp"
#include "core/resource.hpp"
#include "core/validate.hpp"
#include "ids.h"
#include <algorithm>

using namespace texhop;
using namespace std::literals;
namespace {
const engine::Context unlimited{{},engine::Clock::time_point::max()};
std::string math(std::string_view source) {
    auto control=unlimited;
    Limits limits;
    limits.wps=true;
    auto out=engine::render(source,limits,control);
    CHECK(out && out->sources.size()==1 && out->sources[0].number==1);
    CHECK(out->sources[0].literal==source);
    if (!out->wps_html.empty()) out->html.swap(out->wps_html);
    omml::Node tree;
    CHECK(validate_fragment(*out,control,&tree));
    auto& root=tree.children.at(0);
    const auto& a=root.children.at(0);
    return omml::equation(a.tag=="math"?a:a.children.at(0),control);
}
}
TEST(T136) {
    auto s=math(R"(\(\frac{1}{2d}\))");
    CHECK(s.starts_with("<m:oMath><m:f>") && s.contains("<m:num>") && s.contains("<m:den>") && s.contains(">d</m:t>"));
}
TEST(T137) {
    auto s=math(R"(\[\sqrt[3]{\sqrt{x}}\])");
    CHECK(s.starts_with("<m:oMathPara>") && s.contains("<m:deg><m:r>") && s.contains("<m:deg/><m:e>"));
}
TEST(T138) {
    auto s=math(R"($x_i^2+y_j+e^{-pt}$)");
    CHECK(s.contains("<m:sSubSup>") && s.contains("<m:sSub>") && s.contains("<m:sSup>") && s.contains(">−</m:t>"));
}
TEST(T139) {
    auto s=math(R"(\[\int_0^\infty f(t)e^{-pt}\,\mathrm dt\])");
    CHECK(s.contains("m:val=\"∫\"") && s.contains("<m:sub>") && s.contains(">∞</m:t>") && s.contains("<m:sSup>"));
}
TEST(T140) {
    auto s=math(R"(\[\sum_{i=1}^n x_i+\prod_{k=1}^n y_k+\lim_{x\to 0}x\])");
    CHECK(s.contains("m:val=\"∑\"") && s.contains("m:val=\"∏\"") && s.contains("<m:limLow>"));
}
TEST(T141) {
    auto s=math(R"(\[\vec F\cdot\boldsymbol S+\hat u+\overline v\])");
    CHECK(s.contains("m:val=\"⃗\"") && s.contains("m:val=\"bi\"") && s.contains("m:val=\"̂\"") && s.contains("<m:bar>"));
}
TEST(T142) {
    auto s=math(R"($\mathbb R<\mathcal L>\mathrm d$)");
    CHECK(s.contains("double-struck") && s.contains("script") && s.contains("&lt;") && s.contains("&gt;"));
}
TEST(T143) {
    auto s=math(R"(\[\begin{pmatrix}1&&3\\&5&6\\7&8&\end{pmatrix}\])");
    CHECK(s.contains("<m:d>") && s.contains("<m:e></m:e>") && s.contains("<m:m>"));
}
TEST(T144) {
    auto s=math(R"(\[\begin{aligned}a&=\frac{x}{y}\\&=1\end{aligned}\])");
    CHECK(s.contains("m:val=\"right\"") && s.contains("m:val=\"left\"") && s.contains("<m:e></m:e>"));
}
TEST(T145) {
    auto s=math(R"(\[\begin{cases}x&x>0\\0&\text{否则}\end{cases}\])");
    CHECK(s.contains("<m:begChr m:val=\"{\"") && s.contains("<m:endChr m:val=\"\"") && s.contains("否则"));
}

namespace {
Conversion wps(std::string_view src,std::string_view rich={}) {
    const DecodedHtml doc{rich,rich,rich};
    Limits limits;
    limits.wps=true;
    return Converter{}.convert(src,limits,{},{},rich.empty()?nullptr:&doc);
}
std::size_t occurrences(std::string_view s,std::string_view needle) {
    std::size_t count{};
    while (auto at=s.find(needle)+1) {
        ++count;
        s.remove_prefix(at-1+needle.size());
    }
    return count;
}
}
TEST(T146) {
    auto r=wps(resource(IDR_COMPLEX));
    CHECK(r && r->report().wps_count==6 && !r->report().wps_literal);
    CHECK(occurrences(r->wps(),"<m:oMath>")==6 && r->wps().contains("<m:accPr>"));
    CHECK(r->wps().contains("否则") && r->wps().contains("<m:rad>"));
}
TEST(T147) {
    const auto src=resource(IDR_COMPLEX);
    auto plain=wps(src),rich=wps(src,resource(IDR_COMPLEX_KATEX));
    CHECK(rich && plain && rich->report().wps_count==6);
    CHECK(occurrences(rich->wps(),"<m:mr>")==occurrences(plain->wps(),"<m:mr>"));
}
TEST(T148) {
    const auto src=resource(IDR_SAMPLE);
    auto r=wps(src),base=Converter{}.convert(src);
    CHECK(r && base && base->wps().empty() && base->html()==r->html());
    CHECK(occurrences(r->wps(),"<m:f>")==3 && r->wps().contains("<m:borderBox>"));
}
TEST(T149) {
    auto r=wps("正文 $x$ 与 $x$。");
    CHECK(r && occurrences(r->wps(),"<m:oMath>")==2 && r->wps().contains("正文 "));
    CHECK(!r->wps().contains("<m:oMathPara>"));
}
TEST(T150) {
    auto r=wps(R"(\[\int_0^\infty f(t)e^{-pt}\,\mathrm dt\])");
    CHECK(r && r->wps().contains("<m:nary>") && r->wps().contains("<m:sSup>"));
}
TEST(T151) {
    auto r=wps("$a$");
    CHECK(r && r->wps().starts_with("PK\x03\x04") && r->wps().substr(r->wps().size()-22,4)=="PK\x05\x06");
    for (auto n:{"[Content_Types].xml","_rels/.rels","word/document.xml"}) CHECK(occurrences(r->wps(),n)>=2);
    CHECK(!r->wps().contains("docProps") && !r->wps().contains("vbaProject"));
}
TEST(T152) {
    auto r=wps("**标题**\n\n正文 $x$。");
    CHECK(r && r->wps().contains("<w:b/>") && occurrences(r->wps(),"<w:p>")==2);
    CHECK(occurrences(r->wps(),"doNotImportParagraphEnd")==1);
}
TEST(T153) {
    auto r=wps(R"(甲 & 乙 < 1 \(x < y\))");
    CHECK(r && r->wps().contains("甲 &amp; 乙 &lt; 1") && r->wps().contains("&lt;</m:t>"));
}
TEST(T154) {
    auto r=wps(R"($x$ 和 $\phantom{x}+a$)");
    CHECK(r && r->report().wps_count==1 && r->report().wps_literal==1 && r->report().first_wps_issue==2);
    CHECK(r->wps().contains(R"($\phantom{x}+a$)") && r->html().contains("<mphantom>"));
}
TEST(T155) {
    auto r=wps(R"($\phantom{x}+a$)");
    CHECK(!r && r.error().code==ConvertCode::WpsUnsupported && r.error().formula_number==1);
}
