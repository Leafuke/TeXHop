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
