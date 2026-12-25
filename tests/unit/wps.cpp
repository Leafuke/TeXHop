#include "test.hpp"
#include "fake_port.hpp"
#include "app/reader_client.hpp"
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

TEST(T156) {
    auto r=wps(resource(IDR_LECTURE_TEXT),resource(IDR_LECTURE_HTML));
    CHECK(r && r->report().wps_count==3 && r->wps().contains("<w:numPr>"));
    CHECK(r->wps().contains("介质内部的磁化电流") && r->wps().contains("word/numbering.xml"));
}
TEST(T157) {
    auto r=wps("5.甲 $x$ 8.乙 6.丙","<ol start='5'><li>甲 $x$<ol start='8'><li>乙</li></ol></li><li>丙</li></ol>");
    CHECK(r && occurrences(r->wps(),"<w:numPr>")==3 && r->wps().contains("<w:start w:val=\"5\""));
    CHECK(r->wps().contains("<w:start w:val=\"8\""));
}
TEST(T158) {
    auto r=wps("H2O x2 $y$","<p>H<sub>2</sub>O x<sup>2</sup> $y$</p>");
    CHECK(r && r->wps().contains("superscript") && r->wps().contains("subscript"));
}
TEST(T159) {
    auto r=wps("x $a$","<a href='https://example.org/p?a=1&amp;b=2'>x</a> $a$");
    CHECK(r && r->wps().contains("word/_rels/document.xml.rels") && r->wps().contains("w:hyperlink"));
    CHECK(r->wps().contains("https://example.org/p?a=1&amp;b=2"));
}
TEST(T160) {
    auto r=wps("\x60$x$\x60 和 $y$");
    CHECK(r && r->report().wps_count==1 && r->wps().contains("Consolas") && r->wps().contains("$x$"));
}
TEST(T161) {
    auto r=wps("| 项目 | 公式 |\n| --- | --- |\n| 比值 | $\\frac{x}{2}$ |");
    CHECK(r && r->wps().contains("<w:tbl>") && occurrences(r->wps(),"<w:tc>")==4);
    CHECK(r->wps().contains("<m:f>"));
}
TEST(T162) {
    auto r=wps("甲 $x$ 乙","<table><tr><td rowspan='2'>甲</td><td>$x$</td></tr><tr><td>乙</td></tr></table>");
    CHECK(r && r->wps().contains("<w:vMerge w:val=\"restart\"/>") && r->wps().contains("<w:vMerge/>"));
}
TEST(T163) {
    auto r=wps("甲 $x$","<table><tr><td colspan='2'>甲 $x$</td></tr></table>");
    CHECK(r && r->wps().contains("<w:gridSpan w:val=\"2\"/>"));
    CHECK(!wps("甲 $x$","<table><tr><td rowspan='2'>甲 $x$</td></tr></table>"));
}
TEST(T164) {
    auto r=wps("## 题目\n\n**甲** *乙* $z$");
    CHECK(r && r->wps().contains("<w:sz ") && r->wps().contains("<w:i/>") && r->wps().contains("<w:b/>"));
}
TEST(T165) {
    auto r=wps("**甲** $x$ & \x60y\x60\n\n---\n\n> $z$");
    CHECK(r && r->wps().contains("<w:pBdr>") && r->wps().contains("<w:ind ") && r->wps().contains("&amp;"));
}
TEST(T166) {
    auto r=wps("已有 x","<p>已有 <math><mi>x</mi></math></p>");
    CHECK(r && !r->converted() && r->report().wps_count==1 && r->report().preserved==1);
}
TEST(T166_NativeWithLiteral) {
    auto r=wps(R"(已有 x 与 $\bad$)",R"(<p>已有 <math><mi>x</mi></math> 与 $\bad$</p>)");
    CHECK(r && !r->converted() && r->report().wps_count==1 && r->report().literal==1);
    CHECK(r->wps().contains(R"($\bad$)") && !r->report().wps_literal);
    CHECK(!wps(R"($\bad$)"));
}
TEST(T167) {
    auto r=wps("xy 与 $a$","<math><mfrac><mi>x</mi><mi>y</mi></mfrac></math> 与 $a$");
    CHECK(r && r->converted()==1 && r->report().wps_count==2 && r->wps().contains("<m:f>"));
}
TEST(T168) {
    auto r=wps("a $b$","<math><menclose notation='circle'><mi>a</mi></menclose></math> $b$");
    CHECK(!r && r.error().code==ConvertCode::WpsUnsupported && r.error().formula_number==1);
}
TEST(T169) {
    CHECK(!wps("x³","<math><msup><mi>x</mi><mn>2</mn></msup></math>"));
    CHECK(!wps("x²","<math><semantics><msup><mi>x</mi><mn>2</mn></msup>"
              "<annotation encoding='application/x-tex'>x^3</annotation></semantics></math>"));
}
TEST(T170) {
    auto r=wps("x x","<math><mi>x</mi></math> <math><mi>x</mi></math>");
    CHECK(r && r->report().preserved==2 && r->report().wps_count==2);
}
TEST(T171) {
    auto port=std::make_unique<testing::Fake>();
    port->at(testing::F::Text)=testing::unicode(L"x");
    port->at(testing::F::Html)=encode_cf_html("<math><mi>x</mi></math>").value();
    Clipboard cb(std::move(port));
    Request req{1,Mode::Auto,17};
    CHECK(cb.read(req).error()==ClipboardError::AlreadyStructured);
    req.wps=true;
    CHECK(cb.read(req));
}
TEST(T172) {
    auto port=std::make_unique<testing::Fake>();
    auto& p=*port;
    p.extra.dedicated_math=true;
    Clipboard cb(std::move(port));
    Request req{1,Mode::Manual,17};
    req.wps=true;
    CHECK(cb.read(req).error()==ClipboardError::AlreadyStructured && !p.reads);
}
TEST(T173) {
    reader::RequestHeader h{1,1,1,1,0,0,0,1000};
    CHECK(reader::valid(h));
    h.wps=2;
    CHECK(!reader::valid(h));
}
TEST(T174) {
    reader::Client c;
    Request r{9008,Mode::Manual,21};
    CHECK(c.read(r,Clock::now()+2s).error()==ClipboardError::AlreadyStructured);
    r.wps=true;
    CHECK(c.read(r,Clock::now()+2s).value().has_html());
}
TEST(T175) {
    Scheduler s;
    CHECK(s.submit(Mode::Auto,22,{},{},true));
    const auto a=s.take();
    CHECK(a && a->wps);
    CHECK(s.submit(Mode::Manual,23));
    CHECK(a->stop.stop_requested());
    s.finish(a->job_id);
    CHECK(!s.take()->wps);
}
