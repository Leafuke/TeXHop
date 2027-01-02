#include "fake_port.hpp"
#include "core/validate.hpp"
#include "core/render_model.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <tuple>

namespace {
using namespace texhop;
using namespace texhop::testing;
using namespace std::literals;

Conversion rich(View text, View html, View selection = {}, const Limits& limits = {}) {
    const auto packet = encode_cf_html(html);
    CHECK(packet);
    auto decoded = decode_cf_html(*packet).value();
    if (!selection.empty()) {
        const auto i = decoded.fragment.find(selection);
        CHECK(i != View::npos);
        decoded.selection = decoded.fragment.substr(i, selection.size());
    }
    return Converter{}.convert(text, limits, {}, {}, &decoded);
}
std::size_t occurrences(View data, View key) {
    std::size_t n = 0;
    for (auto i = data.find(key); i != data.npos; i=data.find(key,i+key.size())) ++n;
    return n;
}
std::string converted(View text, View html) {
    const auto result = rich(text,html);
    if (!result) throw std::runtime_error("rich rejected with reason " +
        std::to_string(static_cast<int>(result.error().code)));
    return std::string(result->html());
}
std::string math(View body) {
    auto result = Converter{}.convert(body);
    CHECK(result && result->converted() == 1 && result->report().literal == 0);
    return std::string(result->html());
}

TEST(T264) {
    constexpr auto text=R"(\(a\) 和 \(b\)
\[
|z|_{\max}=\sqrt{ab}
\]
取 \(z\)。)";
    constexpr auto page=R"(<p>\(a\) 和 \(b\)</p><span data-math-source="|z|_{\max}=\sqrt{ab}" data-math-display="true">\[
|z|_{\max}=\sqrt{ab}
\]</span><p>取 \(z\)。</p>)";
    const auto result=rich(text,page,{},{.wps=true,.wpp=true});
    CHECK(result && result->inline_count()==3 && result->display_count()==1);
    CHECK(result->converted()==4 && result->report().wps_count==4 && !result->report().first_issue);
    CHECK(result->html().contains("<mrow><mi>max</mi><mo>\u2061</mo></mrow></msub>"));
    for (auto package:{result->wps(),result->wpp()}) CHECK(package.contains(">max</m:t>"));
    CHECK(!rich(R"($z_{\max}$)",R"(<math><msub><mi>z</mi><mi>max</mi><mo>&#x2061;</mo></msub></math>)"));
}

TEST(T265) {
    constexpr auto text=R"(\[(p,-q,-r),\quad(-p,q,-r)\])";
    constexpr auto page=R"html(<blockquote><span data-math-source="(p,-q,-r),\quad(-p,q,-r)" data-math-display="true">\[(p,-q,-r),\quad(-p,q,-r)\]</span></blockquote>)html";
    const auto result=rich(text,page,{},{.wps=true,.wpp=true});
    CHECK(result && result->converted()==1 && result->report().wps_count==1);
    CHECK(result->html()=="<blockquote>"+math(text)+"</blockquote>");
    CHECK(occurrences(result->html(),"<mrow><mo>−</mo>")==4);
    const auto mismatch=rich(R"(\[(p,q,-r),\quad(-p,q,-r)\])",page);
    CHECK(!mismatch && mismatch.error().code==ConvertCode::SourceMismatch);
    const auto aligned=math(R"(\[\begin{aligned}u&=(p,-q)\\v&=(-p,r)\end{aligned}\])");
    CHECK(occurrences(aligned,"<maligngroup />")==2 && occurrences(aligned,"<mrow><mo>−</mo>")==2);
}

TEST(T266) {
    constexpr auto text=R"(\[J=\int(\underbrace{r^2+s^2}_{\text{不含 }u})\,\mathrm dt\])";
    const auto result=rich(text,text,{},{.wps=true,.wpp=true});
    CHECK(result && result->html()==math(text) && result->report().wps_count==1);
    CHECK(result->html().contains(R"(<mo>∫</mo><mrow><mo stretchy="false">(</mo><munder><munder>)"));
    CHECK(result->html().contains(R"html(</munder><mo stretchy="false">)</mo></mrow><mtext>)html"));
    CHECK(occurrences(result->html(),"⏟")==1 && occurrences(result->html(),"不含")==1);
    for (auto package:{result->wps(),result->wpp()}) CHECK(package.contains("<m:nary>"));
}

TEST(T238) {
    constexpr auto text=R"($t$ \[\boxed{u\underset{\text{下}}{\overset{\text{上}}{\rightleftharpoons}}v}\])";
    constexpr auto page=R"(<p>$t$ </p><span data-math-display="true"
        data-math-source="\boxed{u\underset{\text{下}}{\overset{\text{上}}{\rightleftharpoons}}v}">\[\boxed{u\underset{\text{下}}{\overset{\text{上}}{\rightleftharpoons}}v}\]</span>)";
    auto result=rich(text,page,{},{.wps=true,.wpp=true});
    CHECK(result && result->converted()==2 && result->report().literal==0);
    CHECK(result->html().contains(R"(<menclose notation="box">)"));
    CHECK(result->html().contains("<munderover><mo>⇌</mo><mtext>下</mtext><mtext>上</mtext></munderover>"));
    CHECK(result->report().wps_count==2 && !result->report().wps_literal);
    for (const auto package:{result->wps(),result->wpp()}) {
        CHECK(package.contains("<m:limUpp><m:e><m:limLow>"));
        CHECK(package.find(">⇌</m:t>")<package.find(">下</m:t>"));
        CHECK(package.find(">下</m:t>")<package.find(">上</m:t>") && package.contains(">上</m:t>"));
    }
    CHECK(math(R"($\stackrel{a}{=}$)").contains("<mover><mo>=</mo><mi>a</mi></mover>"));
    CHECK(!rich("$x$",R"(<math><mo><mover><mo>x</mo><mi>y</mi></mover></mo></math>)"));
}
TEST(T239) {
    constexpr auto text=R"(\[\begin{aligned}v_{a入口}&=v_甲\\&=v_{乙2}^3\end{aligned}\])";
    constexpr auto page=R"(<span data-math-display="true"
        data-math-source="\begin{aligned}v_{a入口}&amp;=v_甲\\&amp;=v_{乙2}^3\end{aligned}">\[\begin{aligned}v_{a入口}&amp;=v_甲\\&amp;=v_{乙2}^3\end{aligned}\]</span>)";
    const auto html=converted(text,page);
    CHECK(html==math(text) && occurrences(html,"<maligngroup />")==2);
    CHECK(html.contains("<msub><mi>v</mi><mrow><mi>a</mi><mtext>入口</mtext></mrow></msub>"));
    CHECK(html.contains("<msub><mi>v</mi><mtext>甲</mtext></msub>"));
    CHECK(html.contains("<msubsup><mi>v</mi><mrow><mtext>乙</mtext><mn>2</mn></mrow><mn>3</mn></msubsup>"));
    const auto conflict=rich("$v_{入口}$",R"(<span data-math-source="v_{出口}">$v_{入口}$</span>)");
    CHECK(!conflict && conflict.error().code==ConvertCode::SourceMismatch);
    const auto split=rich("\\[\nv_甲\n\\]","<p>\\[</p><p>v_甲</p><p>\\]</p>");
    CHECK(!split && split.error().code==ConvertCode::UnclosedDelimiter);
}
TEST(T240) {
    constexpr auto text=R"(\[\begin{cases}a=1\quad\text{①}\\[4pt]b=2\quad\text{②}\end{cases}\] $\text{①}+\text{②}$)";
    const auto r=rich(text,text,{},{.wps=true,.wpp=true});
    CHECK(r && r->converted()==2 && !r->report().literal && !r->report().first_issue);
    CHECK(occurrences(r->html(),"<mtext>①</mtext>")==2 && occurrences(r->html(),"<mtext>②</mtext>")==2);
    CHECK(r->report().wps_count==2 && !r->report().wps_literal);
    CHECK(r->wps().contains(">①</m:t>") && r->wpp().contains(">②</m:t>"));
    const auto partial=Converter{}.convert(R"($v_甲$ $\text{☃}$ $\text{⑳}$)");
    CHECK(partial && partial->converted()==2 && partial->report().literal==1);
    const auto& issue=partial->report().first_issue;
    CHECK(issue && issue->code==ConvertCode::ParseFailed && issue->formula_number==2);
}
TEST(T241) {
    constexpr auto text="\\[\r\n\\begin{aligned}\r\nv_{入口}\r\n&=\\alpha x+1\\\\\r\n"
                        "&=\\beta y+2\\\\\r\n&=\\boxed{z}\r\n\\end{aligned}\r\n\\]"sv;
    constexpr auto body="<p>\\[</p>\r\n\r\n<p>\\begin{aligned}</p><p><span lang='zh'>v_{入口}</span></p>"
                        "<p>&amp;=\\alpha\r\nx+1\\\\</p><p>&amp;=\\beta\r\ny+2\\\\</p>"
                        "<p>&amp;=\\boxed{z}</p><p>\\end{aligned}</p><p>\\]</p>"sv;
    const auto page="<div><p>外🧲 $a$</p>"s+std::string(body)+"<p>尾 $b$</p></div>";
    const auto r=rich(text,page,body,{.wps=true,.wpp=true});
    CHECK(r && r->report().path==InputPath::Rich && r->display_count()==1 && !r->report().literal);
    CHECK(r->html()==math(text) && occurrences(r->html(),"<maligngroup />")==3);
    CHECK(r->html().contains("<mtext>入口</mtext>") && r->html().contains("<menclose"));
    CHECK(r->report().wps_count==1 && !r->report().wps_literal);
    for (const auto xml:{r->wps(),r->wpp()})
        CHECK(occurrences(xml,"<m:oMath>")==1 && xml.contains("入口") && xml.contains("<m:borderBox>"));
    CHECK(!rich(text,page,body.substr(3)));
    CHECK(!rich(text,page,body.substr(0,body.size()-4)));
    const auto capped=rich(text,page,body,{.max_formula_bytes=text.size()-5});
    CHECK(!capped && capped.error().code==ConvertCode::LimitExceeded);
}
TEST(T242) {
    constexpr auto text="\\[\r\n\\alpha x\r\n+ \\beta y\r\n\\]"sv;
    const auto html=converted(text,"<p>\\[<br>\\alpha\r\nx<br>+ \\beta&nbsp;y<br>\\]</p>");
    CHECK(html==math(text));
    for (auto bad:{"<p>\\[<br>\\alpha<br>x<br>+ \\beta y<br>\\]</p>",
                   "<p>\\[<br>\\alphax<br>+ \\beta y<br>\\]</p>",
                   "<p>\\[<br>\\alpha\r\nx<br>- \\beta y<br>\\]</p>"}) {
        const auto r=rich(text,bad);
        CHECK(!r && r.error().code==ConvertCode::SourceMismatch);
    }
}
TEST(T244) {
    constexpr auto md="| 项目 | 甲 | 乙 |\r\n|---|:---:|---:|\r\n| 值 | \\(v\\) | \\(v_k\\) |"sv;
    constexpr auto tsv="项目\t甲\t乙\r\n值\t\\(v\\)\t\\(v_k\\)"sv;
    constexpr auto table="<table><thead><tr><th>项目</th>\t<th>甲</th>\t<th>乙</th></tr></thead>\n"
        "<tbody><tr><td><b>值</b></td>\t<td><span data-math-source='v'>\\(v\\)</span></td>"
        "\t<td><span data-math-source='v_k'>\\(v_k\\)</span></td></tr></tbody></table>"sv;
    const auto page="<div>🧲 $u$"s+std::string(table)+"尾 $w$</div>";
    const auto r=rich(md,page,table,{.wps=true,.wpp=true});
    CHECK(r && r->inline_count()==2 && !r->report().literal && r->report().path==InputPath::Rich);
    CHECK(r->html()==converted(tsv,table) && r->html().contains("<td><strong>值</strong></td>"));
    CHECK(occurrences(r->html(),"<tr>")==2 && r->html().contains("<msub><mi>v</mi><mi>k</mi>"));
    CHECK(occurrences(r->wps(),"<w:tc>")==6 && r->report().wps_count==2 && !r->report().wps_literal);
    CHECK(occurrences(r->wpp(),"<m:oMath>")==2);
    const auto limited=rich(md,table,{},{.max_formulas=1});
    CHECK(!limited && limited.error().code==ConvertCode::LimitExceeded);
    CHECK(!rich(md,page,table.substr(7)) && !rich(md,page,table.substr(0,table.size()-8)));
}
TEST(T245) {
    constexpr auto md="A | B\n---|---\n甲 | $x$"sv;
    const auto start="<table><tr><th>A</th><th>B</th></tr>"s;
    for (const auto row:{"<tr><td>甲$x$</td><td></td></tr>", "<tr><td></td><td>甲$x$</td></tr>",
                         "<tr><td>甲</td></tr><tr><td>$x$</td></tr>", "<tr><td colspan='2'>甲$x$</td></tr>",
                         "<tr><td>甲</td><td>$y$</td></tr>", "<tr><td>甲</td><td>$$x$$</td></tr>"}) {
        const auto r=rich(md,start+row+"</table>");
        CHECK(!r && r.error().code==ConvertCode::SourceMismatch);
    }
    const auto bad=rich("A | B\n---|---\n甲 | $P(A|B)$",start+"<tr><td>甲</td><td>$P(A|B)$</td></tr></table>");
    CHECK(!bad && bad.error().code==ConvertCode::AmbiguousTable);
}
TEST(T246) {
    constexpr auto text=R"(\(0℃\) 与 \(100℃\)，\(A、B\))";
    constexpr auto html=R"(<p><span data-math-source="0℃">\(0℃\)</span> 与 <span data-math-source="100℃">\(100℃\)</span>，<span data-math-source="A、B">\(A、B\)</span></p>)";
    const auto r=rich(text,html,{},{.wps=true,.wpp=true});
    const auto plain=Converter{}.convert(text);
    CHECK(r && plain && r->html()==plain->html() && r->converted()==3 && !r->report().first_issue);
    CHECK(occurrences(r->html(),"<mtext>℃</mtext>")==2 && r->html().contains("<mi>A</mi><mtext>、</mtext><mi>B</mi>"));
    CHECK(r->report().wps_count==3 && !r->report().wps_literal);
    for (const auto xml:{r->wps(),r->wpp()})
        CHECK(occurrences(xml,">℃</m:t>")==2 && xml.contains(">、</m:t>"));
    CHECK(math("$a，b。c；d：e！f？$")==math(R"($a\text{，}b\text{。}c\text{；}d\text{：}e\text{！}f\text{？}$)"));
    const auto partial=Converter{}.convert("$1℃$ $x＋y$ $A、B$");
    CHECK(partial && partial->converted()==2 && partial->report().literal==1);
    CHECK(partial->report().first_issue && partial->report().first_issue->formula_number==2);
}
TEST(T248) {
    constexpr auto text="前 $u$\r\n7. 求\\[\r\n   x=\\alpha y\r\n   +2\r\n   \\]\r\n   的值"sv;
    constexpr auto exact="前 $u$\n7. 求\\[\nx=\\alpha y\n+2\n\\]\n的值"sv;
    constexpr auto body="<p>前 $u$</p><ol start='7'><li><b>求</b>"
        "<span data-math-source='x=\\alpha y\n+2' data-math-display='true'>\\[\nx=\\alpha y\n+2\n\\]</span>"
        "<span>的值</span></li></ol>"sv;
    const auto page="<div>外🧲 $w$"s+std::string(body)+"外 $z$</div>";
    const auto r=rich(text,page,body,{.wps=true,.wpp=true});
    CHECK(r && r->report().path==InputPath::Rich && r->inline_count()==1 && r->display_count()==1);
    CHECK(!r->report().literal && r->html()==converted(exact,body));
    CHECK(r->html().contains("<ol start=\"7\"><li><p><strong>求</strong></p><math "));
    CHECK(r->html().ends_with("</math><p>的值</p></li></ol>"));
    CHECK(r->report().wps_count==2 && !r->report().wps_literal);
    for (const auto xml:{r->wps(),r->wpp()}) CHECK(occurrences(xml,"<m:oMath>")==2 && xml.contains("α"));
    const auto capped=rich(text,body,{},{.max_formula_bytes=16});
    CHECK(!capped && capped.error().code==ConvertCode::LimitExceeded);
    const auto bad=rich("前 $u$\n7. 求\\[\n   x=\\alphay\n   +2\n   \\]\n   的值",body);
    CHECK(!bad && bad.error().code==ConvertCode::SourceMismatch && bad.error().formula_number==2 &&
          bad.error().conflict==Conflict::Value);
}
TEST(T45) {
    const auto raw = resource(IDR_LECTURE_TEXT);
    auto result = rich(raw,resource(IDR_LECTURE_HTML));
    CHECK(result && result->converted() == 3 && result->report().path == InputPath::Rich);
    auto html = result->html();
    CHECK(html.starts_with("<h2>三、介质内部的磁化电流</h2><h3>1."));
    CHECK(occurrences(html, "<li>") == 3 && occurrences(html, "<mi>L</mi>") == 1);
    CHECK(html.contains("</ul><p>因此，<strong>只有与边界 <math "));
    CHECK(html.contains("</math> 存在净连环") && html.contains("贡献。</strong></p><h3>2. 计算"));
    CHECK(!html.contains("style=") && !html.contains("Arial"));
    CHECK(result->inline_count()==2 && result->display_count()==1);
}
TEST(T46) {
    auto bad = rich(resource(IDR_MAGNETIZATION),
        R"(<p>单位检查</p><span data-math-source="x" data-math-display="block">\[x\]</span>)");
    CHECK(!bad && bad.error().code == ConvertCode::SourceMismatch);
    for (auto html : {"<p>$b$ $a$</p>", "<p>$a$</p>", "<p>$a$ $a$ $b$</p>",
                      "<p>$a$ 额外正文 $b$</p>"})
        CHECK(!rich("$a$ $b$",html));
}
TEST(T47) {
    const auto plain = Converter{}.convert(resource(IDR_SAMPLE));
    CHECK(plain && plain->report().path == InputPath::Markdown && plain->converted() == 6);
    auto result = rich("没有公式","<p><strong>没有公式</strong></p>");
    CHECK(!result && result.error().code == ConvertCode::NoMath);
    CHECK(!rich("普通","<p>普通<script>\\(x\\)</script></p>"));
}
TEST(T48) {
    constexpr auto full = R"(<p>🧲<strong>前面&amp;选区 $x$ &amp;lt;后面</strong>末尾</p>)";
    auto result = rich("选区 $x$ &lt;", full,"选区 $x$ &amp;lt;");
    CHECK(result && result->html().starts_with("<p><strong>选区 <math"));
    CHECK(result->html().contains("&amp;lt;") && !result->html().contains("末尾"));
    CHECK(!rich("amp;选区 $x$", full,"amp;选区 $x$"));
    CHECK(!rich("$x$", "<span data-math-source='x'>$x$</span>", "$x$"));
    CHECK(!rich("$x$", "<code>前 $x$ 后</code>", "$x$"));
}
TEST(T49) {
    auto s = converted("前中后 $x$",R"(<b style="font-weight:normal"><span style="font-weight:700">前<i style="font-weight:400">中</i>后</span> $x$</b>)");
    CHECK(s.contains("<strong>前</strong><em>中</em><strong>后</strong>"));
    s = converted("前中后 $x$", R"html(<p style="color: white;background:#141414;font-size:16px"><sub>前</sub><span style="font-size:22px;color:rgb(255, 0, 0)">中</span><mark>后</mark> $x$</p>)html");
    CHECK(s.contains("<sub>前</sub>") && s.contains("color:#ff0000"));
    CHECK(s.contains("font-size:120%") && s.contains("background-color:#fff2a8"));
    CHECK(!s.contains("#141414") && !s.contains("white"));
}
TEST(T50) {
    auto s=converted("2. 标题 $x$", "<h3>2. 标题 $x$</h3>");
    CHECK(s.starts_with("<h3>2. ") && !s.contains("<ol"));
    s=converted("2. 甲\n3. 乙 $x$\n尾","<ol start='2'><li>甲</li><li>乙 $x$</li></ol><p>尾</p>");
    CHECK(s.starts_with("<ol start=\"2\">") && s.ends_with("</ol><p>尾</p>"));
    s=converted("引用 $x$", "<blockquote><p><u>引用</u> $x$</p></blockquote>");
    CHECK(s.starts_with("<blockquote><p><u>引用</u>"));
}
TEST(T51) {
    const auto s = converted("条件 $P(A|B)$ $x$", R"(<table><tr><th>条件</th><td>$P(A|B)$</td></tr><tr><td colspan="2"><code>$x$</code></td></tr></table>)");
    CHECK(s.contains("<tbody>") && occurrences(s,"<math ") == 1);
    CHECK(s.contains("∣") && s.contains("<td colspan=\"2\"><code>$x$</code></td>"));
    CHECK(!rich("x","<table><tr><td rowspan='oops'>x</td></tr></table>"));
}

TEST(T52) {
    const auto result = rich("能量 E=mc²。", R"(<p>能量 <span data-math-source="E=mc^2">E=mc²</span>。</p>)");
    CHECK(result && result->converted()==1 && result->html().contains("<msup>"));
    CHECK(!rich("E=mc²","<p>E=mc²</p>"));
    CHECK(!rich("x","<span data-math-source='x' hidden>x</span>"));
    CHECK(!rich("x","<span data-math-source='x' data-math-source='y'>x</span>"));
}
TEST(T53) {
    constexpr auto dual = R"(<span class="katex"><span class="katex-mathml"><math><semantics><mrow><mi>x</mi></mrow><annotation encoding="application/x-tex">x</annotation></semantics></math></span><span class="katex-html" aria-hidden="true">x</span></span>)"sv;
    auto result=rich("xx $z$",std::string(dual)+std::string(dual)+" $z$");
    CHECK(result && result->converted()==1 && result->report().preserved==2);
    CHECK(occurrences(result->html(),"<mi>x</mi>")==2);
    CHECK(!result->html().contains("annotation") && !result->html().contains("katex"));
    CHECK(!rich("x",dual,"<span class=\"katex-html\" aria-hidden=\"true\">x</span>"));
}
TEST(T54) {
    const auto r = rich("x 和 $y$", "<strong><math><mi>x</mi></math> 和 $y$</strong>");
    CHECK(r && r->converted()==1 && r->report().preserved==1);
    CHECK(r->html().contains("</math> 和 <math") && r->html().ends_with("</strong></p>"));
    auto native = rich("x","<math><mi>x</mi></math>");
    CHECK(!native && native.error().code==ConvertCode::AlreadyStructured);
    CHECK(!rich("x $y$","<math><mfrac><mi>x</mi></mfrac></math> $y$"));
    CHECK(!rich("x $y$","<math><mi href='javascript:bad'>x</mi></math> $y$"));
}
TEST(T55) {
    for (auto h : {R"(<span data-math-source="a">\(b\)</span>)",
                   R"(<span data-math-source="b" data-math-display="block">\(b\)</span>)",
                   R"(<span data-math-source="a"><math><semantics><mi>b</mi><annotation encoding="application/x-tex">b</annotation></semantics></math></span>)"})
        CHECK(!rich("\\(b\\)",h));
    CHECK(!rich("xy", "<span data-math-source='x'>x</span>"));
}
TEST(T56) {
    const auto s=converted("代码 $a$ 和 $b$","<p>代码 <code>$a$</code> 和 <span onclick='bad()'>$b$</span></p>");
    CHECK(occurrences(s,"<math ")==1 && s.contains("<code>$a$</code>") && !s.contains("onclick"));
    CHECK(!rich("a $y$","<svg><text>a</text></svg> $y$"));
    CHECK(!rich("a $y$","<script>a</script> $y$"));
}
TEST(T57) {
    const auto r = Converter{}.convert("前 $x$ $\\badx$ \\(\\badx\\) 后 $y$");
    CHECK(r && r->converted()==2 && r->report().literal==2);
    CHECK(r->html().contains(R"($\badx$ \(\badx\))"));
    auto h = rich("错 $x$", R"(<b><span data-math-source="\unavailable">错</span> $x$</b>)");
    CHECK(!h && h.error().code==ConvertCode::SourceMismatch);
    h=rich(R"($\unavailable$ $x$)", R"(<b><span data-math-source="\unavailable">$\unavailable$</span> $x$</b>)");
    CHECK(h && h->report().literal==1 && h->converted()==1);
    CHECK(h->html().contains(R"(<strong>$\unavailable$ <math)"));
    std::string batch;
    for (int i = 0; i < 19; ++i) batch += "$a$ ";
    auto many = Converter{}.convert(batch + "$\\unavailable$");
    CHECK(many && many->converted()==19 && many->report().literal==1);
}
TEST(T262_ClippedRuns) {
    // Both ends clip text nodes. A growing run must preserve the earlier
    // style boundaries, the entity spelling and the split formula.
    const auto tail=std::string(8192,'z');
    const auto selection="🧲 &amp; <b>前</b><span>$x</span>+1$<i>后</i>"s+tail;
    const auto page="<p>未选"+selection+"未选</p>";
    const auto text="🧲 & 前$x+1$后"s+tail;
    const auto ok=rich(text,page,selection);
    CHECK(ok && ok->inline_count()==1 && ok->report().path==InputPath::Rich);
    CHECK(ok->html().starts_with("<p>🧲 &amp; <strong>前</strong><math"));
    CHECK(ok->html().ends_with("</math><em>后</em>"+tail+"</p>"));
    auto conflict=text;
    conflict.back()='y';
    const auto bad=rich(conflict,page,selection);
    CHECK(!bad && bad.error().code==ConvertCode::SourceMismatch);
}
TEST(T262_EmptyItems) {
    const auto text="A"s+std::string(300000,' ')+"\r\n$z$";
    std::string page="<p>A</p><ul>";
    for (unsigned i=0;i<1200;++i) page+="<li></li>";
    page+="</ul><p>$z$</p>";
    const auto result=rich(text,page);
    CHECK(result && result->converted()==1 && occurrences(result->html(),"<li>")==1200);
}
TEST(T262_EmptyTables) {
    const auto empty="<table><tr><td></td><td></td></tr></table>"s;
    CHECK(rich("\t\n$z$",empty+"<p>$z$</p>"));
    const auto duplicate=rich("\t\n$z$",empty+empty+"<p>$z$</p>");
    CHECK(!duplicate && duplicate.error().code==ConvertCode::SourceMismatch);
}
TEST(T262_Wrappers) {
    for (const auto* extra:{"<annotation>+1</annotation>","<annotation-xml>+1</annotation-xml>","<img alt='x-1'>"}) {
        const auto page="<span data-math-source='x'>$x$"s+extra+"</span> $y$";
        const auto bad=rich("$x$ $y$",page);
        CHECK(!bad && bad.error().code==ConvertCode::UnsupportedRich);
    }
    CHECK(!rich("x2 $z$","x<span data-math-source='2'><sup><math><mn>2</mn></math></sup></span> $z$"));
    CHECK(!rich("x $z$","<math><semantics style='display:none'><mi>x</mi></semantics></math> $z$"));
    const auto wrapped=rich("x2 $z$","x<sup><math><mn>2</mn></math></sup> $z$");
    CHECK(wrapped && wrapped->html().contains("<sup><math"));
    constexpr auto page=R"(<span data-math-source='\text{A B}'>A B</span> $z$)";
    CHECK(!rich(R"(\text{AB} $z$)",page));
    CHECK(rich(R"(\text{A B} $z$)",page));
}
TEST(T262_OriginalSpelling) {
    for (const auto* html:{R"(<p>$\text{AB}$</p>)",
                          R"(<span data-math-source='\text{AB}'>$\text{AB}$</span>)"}) {
        const auto invalid=rich("\u200b$\\text{A B}$",html);
        CHECK(!invalid && invalid.error().code==ConvertCode::SourceMismatch);
    }
    const auto split=rich(R"(\ (x\ ) $z$)",R"(<p>\(x\) $z$</p>)");
    CHECK(!split && split.error().code==ConvertCode::SourceMismatch);
    const auto valid=rich("\u200b$x$","<p>$x$</p>");
    CHECK(valid && valid->converted()==1);
}
TEST(T262_ExternalDepth) {
    for (unsigned levels:{93u,94u}) {
        std::string page="<math><mi>x</mi>";
        for (unsigned i=0;i<levels;++i) page+="<mrow>";
        page+="<mi>y</mi>";
        for (unsigned i=0;i<levels;++i) page+="</mrow>";
        page+="</math> $z$";
        const DecodedHtml selection{page,page,page};
        const auto result=Converter{}.convert("xy $z$",{},{},{},&selection);
        if (levels==93) CHECK(result && result->report().preserved==1);
        else CHECK(!result && result.error().code==ConvertCode::LimitExceeded);
    }
}

TEST(T262_CodeProtection) {
    for (const auto* code:{"<code data-math-source='x'>$x$</code>",
                          "<pre role='heading' aria-level='2'>$x$</pre>",
                          "<code role='math' data-tex='x'>$x$</code>",
                          "<pre data-math-source='x'><i>$x$</i></pre>"}) {
        const auto page=std::string{code}+" $y$";
        const auto valid=rich("$x$ $y$",page);
        CHECK(valid && valid->converted()==1 && valid->html().contains("<code>$x$</code>"));
        const auto alone=rich("$x$",code);
        CHECK(!alone && alone.error().code==ConvertCode::NoMath);
    }
}

TEST(T262_DualScripts) {
    const auto page=[](View style) {
        return "<span class='katex'><span class='katex-mathml'><math><semantics>"s+
            "<msup><mi>x</mi><mn>2</mn></msup><annotation encoding='application/x-tex'>x^2</annotation>"+
            "</semantics></math></span><span class='katex-html' aria-hidden='true'>x<span style='vertical-align:"+
            std::string(style)+"'>2</span></span></span> $y$";
    };
    for (auto style:{"super","baseline","-0.1em"}) {
        const auto valid=rich("$x^2$ $y$",page(style));
        CHECK(valid && valid->report().preserved==1);
    }
    const auto bad=rich("$x^2$ $y$",page("sub"));
    CHECK(!bad && bad.error().code==ConvertCode::SourceMismatch && bad.error().formula_number==1);
    auto visible=page("super");
    visible.replace(visible.find("aria-hidden='true'"),18,"aria-hidden='false'");
    CHECK(!rich("$x^2$ $y$",visible));
}

TEST(T262) {
    for (const auto* extra:{"+1","<span>+1</span>","<br>","<img alt='x'>"}) {
        const auto page="<span data-math-source='x'><span><math><mi>x</mi></math>"s+
                        extra+"</span></span> $y$";
        for (const auto* text:{"x+1 $y$","$x$ $y$"}) {
            const auto rejected=rich(text,page);
            CHECK(!rejected && rejected.error().code==ConvertCode::UnsupportedRich);
        }
    }
    for (const auto* page:{"<span data-math-source='x'><math><mi>x</mi></math></span> $y$",
                           "<span data-math-source='x'> <span><math><mi>x</mi></math> </span></span> $y$"}) {
        const auto preserved=rich("$x$ $y$",page);
        CHECK(preserved && preserved->converted()==1 && preserved->report().preserved==1);
    }
}

TEST(T250) {
    CHECK(!rich("$x-1$ $y$","<span data-math-source='x-1'>$x<span hidden>-</span>1$</span> $y$"));
    CHECK(!rich("$x-1$ $y$","<span data-math-source='x-1'>$x<span style='display:none'>-</span>1$</span> $y$"));
    for (auto flag:{"","hidden","style='display:none'","style='visibility:hidden'"}) {
        const auto fake="<span data-math-source='x+1'>x-1<span class='katex-html' aria-hidden='true' "s+
            flag+">$x+1$</span></span> $y$";
        CHECK(!rich("$x+1$ $y$",fake));
    }
    CHECK(!rich("\x60$x$\x60 $x$","<p>\x60<span data-math-source='x'>$x$</span>\x60 $<a>x</a>$</p><foo></foo>"));
    CHECK(rich("首 $x$ 原文","<p>首 $x$ 原文</p><foo></foo>"));
    constexpr auto attr=R"(<span data-math-source="x+1\oops">x-1</span> $y$)";
    for (auto text:{"x-1 $y$",R"($x+1\oops$ $y$)"}) {
        const auto r=rich(text,attr);
        CHECK(!r && r.error().code==ConvertCode::SourceMismatch && r.error().formula_number==1);
    }
    auto invalid=rich(R"(**题** $x$ &#36;x&#36;)", "<b>题</b> <code>$x$</code> $x$");
    CHECK(!invalid && invalid.error().code==ConvertCode::SourceMismatch);
    auto checked=rich(R"(**题** $x$ &#36;x&#36;)", "<b>题</b> $x$ <code>$x$</code>");
    CHECK(checked && checked->converted()==1);
}
TEST(T251) {
    const auto table="<table><tr><th>A</th><th>B</th></tr><tr><td>$x$</td><td></td></tr></table>"s;
    CHECK(rich("A\tB\r\n$x$\t\r\n",table));
    CHECK(!rich("A\tB\n\t$x$",table));
    CHECK(!rich("A\tB\n\t\n$x$\t",table));
    CHECK(!rich("序 $a$\nA\tB\n\t$x$\n尾 $b$","<p>序 $a$</p>"+table+"<p>尾 $b$</p>"));
    CHECK(!rich("A\t**B**\n\t$x$",table));
    CHECK(rich("A\t**B**\n$x$\t",table));
    CHECK(!rich("12\t3\t$x$","<table><tr><td>1</td><td>23</td><td>$x$</td></tr></table>"));
    CHECK(!rich("12\t3\t$x$","<p>1</p><table><tr><td>2</td><td>3</td><td>$x$</td></tr></table>"));
    CHECK(!rich("A\tB\nC\t$x$","<table><tr><td>A</td><td>B</td></tr><tr><td>C</td><td></td></tr></table><p>$x$</p>"));
    CHECK(rich("A\tB\n$x$\t\n\tP",table+"<table><tr><td></td><td>P</td></tr></table>"));
    CHECK(rich("序\t$x$\nA B\nC D","<p>序 $x$</p><table><tr><td>A</td><td>B</td></tr>"
              "<tr><td>C</td><td>D</td></tr></table>"));
}
TEST(T252) {
    CHECK(!rich("-5 $x$","<ul><li>5 $x$</li></ul>"));
    CHECK(!rich("1.25 $x$","<ol><li>25 $x$</li></ol>"));
    CHECK(rich("- -5 $x$","<ul><li>-5 $x$</li></ul>"));
    CHECK(rich("1. 1.25 $x$","<ol><li>1.25 $x$</li></ol>"));
    CHECK(!rich("9. **甲** $x$","<ol start='4'><li><b>甲</b> $x$</li></ol>"));
    CHECK(!rich("- **甲** $x$","<ol><li><b>甲</b> $x$</li></ol>"));
    constexpr auto list="<ol start='4'><li>甲 $x$</li><li value='7'>乙</li><li>丙</li></ol>";
    CHECK(rich("4.甲 $x$ 7.乙 8.丙",list));
    CHECK(!rich("4.甲 $x$ 7.乙 6.丙",list));
    constexpr auto jump="<ol><li>A</li><li value='3'>B $x$</li></ol>";
    CHECK(converted("1. A\n3. B $x$",jump)==converted("1. A\n3. B $x$",std::string(jump)+"<foo></foo>"));
    CHECK(!rich("1.乙 2.丙 $x$","<ol><li>甲</li><li>乙</li><li>丙 $x$</li></ol>","乙</li><li>丙 $x$"));
}
TEST(T58) {
    for (auto s : {R"(\(\nonsense\))", R"($x$ \(\nonsense\) \[incomplete)",
                   R"($x$ \(\nonsense\) \(\includegraphics{z}\))",
                   R"($x$ \(\nonsense\) \(\gdef\a{\a}\a\))"})
        CHECK(!Converter{}.convert(s));
    CHECK(!rich("x $\\oops$", "<math><mi>x</mi></math> $\\oops$"));
    auto escaped = Converter{}.convert(R"($a$ \(\bad<script>&\))");
    CHECK(escaped && escaped->html().contains("&lt;script&gt;&amp;"));
}
TEST(T59) {
    const auto r = rich("说明 $x$", "<custom-block>说明 $x$</custom-block>");
    CHECK(r && r->report().path==InputPath::Reflow && r->converted()==1);
    CHECK(!rich("说明 $x$", "<custom-block>说明 $y$</custom-block>"));
    CHECK(!rich("x $y$", "<custom-block><math><mi>x</mi></math> $y$</custom-block>"));
    CHECK(!rich("x $y$", "<custom-block><span data-math-source='x'>x</span> $y$</custom-block>"));
    CHECK(!rich("$x$ $y$", "<custom-block><code>$x$</code> $y$</custom-block>"));
}

TEST(T61) {
    for (auto env : {"aligned","align","align*"}) {
        const auto s = math("\\[\\begin{"s + env + "}long&=1\\\\&=\\frac{a}{b}\\\\z&=3\\end{" + env + "}\\]");
        CHECK(occurrences(s,"<math ")==1 && occurrences(s,"<mtr>")==3);
        CHECK(occurrences(s,"<maligngroup />")==3 && occurrences(s,"<mo>=</mo>")==3);
        CHECK(s.contains("<mfrac>") && !s.contains("mtr-glue") && !s.contains("class="));
    }
}
TEST(T62) {
    for (auto env : {"matrix","pmatrix","bmatrix"}) {
        auto s=math("\\[\\begin{"s + env + "}1&&3\\\\&5&6\\\\7&8&\\end{" + env + "}\\]");
        CHECK(occurrences(s, "<mtr>")==3 && occurrences(s,"<mtd>")==9);
        CHECK(!s.contains("maligngroup"));
        const std::array<View,9> values{"1","","3","","5","6","7","8",""};
        auto pos = s.find("<mtd>");
        for (auto value : values) {
            CHECK(pos!=s.npos);
            auto cell=View(s).substr(pos,s.find("</mtd>",pos)-pos);
            if (value.empty()) CHECK(!cell.contains("<mn>"));
            else CHECK(cell.contains("<mn>"s + std::string(value) + "</mn>"));
            pos=s.find("<mtd>",pos+5);
        }
        if (env == "pmatrix"sv) CHECK(s.contains("stretchy=\"true\">("));
    }
}
TEST(T63) {
    const auto s=math(R"(\[\begin{cases}x^2 & x>0\\0&x=0\\-x&\text{否则}\end{cases}\])");
    CHECK(occurrences(s,"<mtr>")==3 && occurrences(s,"<maligngroup />")==3);
    CHECK(s.contains("stretchy=\"true\">{") && !s.contains(">}</mo>"));
    CHECK(s.find("<msup>") < s.find("&gt;") && s.find("&gt;") < s.find("<mo>=</mo>"));
    CHECK(s.find("<mo>=</mo>") < s.find("否则"));
}
TEST(T64) {
    const auto s=math(R"(\[\begin{gathered}a=1\\x=\sqrt{\frac{a}{b}}\end{gathered}\])");
    CHECK(occurrences(s,"<mtr>")==2 && s.contains("<msqrt>") && s.contains("<mfrac>"));
    const auto limits=math(R"(\[\int_0^1\vec{F}\cdot d\boldsymbol S\])");
    CHECK(limits.contains("<msubsup>") && limits.contains("<mover") && limits.contains("bold-italic"));
}
TEST(T65) {
    auto s=math(R"(\[\begin{aligned}A&=\begin{bmatrix}1&2\\3&4\end{bmatrix}\\B&=x\end{aligned}\])");
    CHECK(occurrences(s,"<mtable ")==2 && occurrences(s,"<mtd>")==8);
    CHECK(occurrences(s,"<math ")==1 && !s.contains("maligngroup"));
    auto t=math(R"(\[\begin{aligned}a&=1 & b&=2\\c&=3&d&=4\end{aligned}\])");
    CHECK(occurrences(t,"<mtd>")==8 && !t.contains("maligngroup"));
}
TEST(T66) {
    const RenderControl c{{},RenderClock::time_point::max()};
    const auto m=math("$x$");
    for (auto bad : {"<span style='display:none'>x</span>","<li>lost</li>",
         "<span style='color:#00FF00;background:url(bad)'>x</span>",
         "<span style='font-size:999%'>x</span>","<maligngroup/>",
         "<table><tr><td onclick='x'>y</td></tr></table>"})
        CHECK(!validate_fragment({m+bad,1,0},c));
    CHECK(!validate_fragment({m,2,0},c));
    CHECK(!validate_fragment({m+"<a href='javascript:bad'>label</a>",1,0},c));
    auto url = converted("参考 $x$", R"(<a href="https://example.org/path?a=1&amp;b=2">参考</a> $x$)");
    CHECK(url.contains("https://example.org/path?a=1&amp;b=2"));
    auto neutral = converted("参考 $x$", R"(<a href="file:///private">参考</a> $x$)");
    CHECK(!neutral.contains("href=") && neutral.contains("参考"));
}
TEST(T67) {
    auto over = "<span data-math-source='"s+std::string(30001,'a')+"'>x</span>";
    auto overflow = rich("x",over);
    CHECK(!overflow && overflow.error().code==ConvertCode::LimitExceeded);
    auto one=rich("x y","<span data-math-source='x'>x</span> <math><mi>y</mi></math>",{},
                  {.max_formulas=1});
    CHECK(!one && one.error().code==ConvertCode::LimitExceeded);
    auto many = rich("x","<span data-math-source='x'>x</span>",{}, {.max_output_bytes=20});
    CHECK(!many && many.error().code == ConvertCode::LimitExceeded);
    auto r=rich("x","<span data-math-source='\\includegraphics{bad}'>x</span>");
    CHECK(!r && r.error().code==ConvertCode::ForbiddenCommand);
}

TEST(T69) {
    for (auto [visible, right, wrong, kind] : {
        std::tuple{"E=mc²","E=mc^{2}","E=mc^3",Conflict::Exponent},
        std::tuple{"x₁","x_1","x_2",Conflict::Subscript},
        std::tuple{"−x","-x","x",Conflict::Sign},
        std::tuple{"πr²","\\pi r^2","\\pi r^3",Conflict::Exponent}}) {
        auto make = [&](View source) {
            return rich("$a$ "s+visible,"$a$ <span data-math-source='"s+std::string(source)+"'>"+visible+"</span>");
        };
        auto ok = make(right);
        CHECK(ok && ok->converted()==2);
        auto bad = make(wrong);
        CHECK(!bad && bad.error().code==ConvertCode::SourceMismatch);
        CHECK(bad.error().conflict==kind && bad.error().formula_number==2);
    }
    CHECK(!rich("x2","<span data-math-source='x^2'>x2</span>"));
    CHECK(rich("x2","<span data-math-source='x^2'>x<sup>2</sup></span>"));
    CHECK(!rich("x² x³","<span data-math-source='x^2'>x²</span> <span data-math-source='x^2'>x³</span>"));
}
TEST(T70) {
    auto r = rich("x $y$ $\\bad$ $\\oops$","<math><mi>x</mi></math> $y$ $\\bad$ $\\oops$");
    CHECK(r && r->converted()==1 && r->report().preserved==1 && r->report().literal==2);
    const auto& first = r->report().first_issue;
    CHECK(first && first->code==ConvertCode::ParseFailed && first->formula_number==3);
    CHECK(!rich("x2 $a$", "<math><semantics><msup><mi>x</mi><mn>2</mn></msup>"
        "<annotation encoding='application/x-tex'>x^3</annotation></semantics></math> $a$"));
}


TEST(T79) {
    constexpr auto clip="<li>乙 $b$<ol start='8'><li>小项 $z$</li></ol></li><li>丙</li>";
    const auto html="<ol start='4'><li>甲</li>"s+clip+"</ol>";
    auto r=rich("5.乙 $b$ 8.小项 $z$ 6.丙",html,clip);
    CHECK(r && r->converted()==2 && r->html().starts_with("<ol start=\"5\">"));
    CHECK(r->html().contains("<ol start=\"8\">") && !r->html().contains("甲"));
    auto jump=rich("乙 $a$", "<ol><li value='10'>甲</li><li>乙 $a$</li></ol>","乙 $a$");
    CHECK(jump && jump->html().starts_with("<ol start=\"11\">"));
    CHECK(!rich("x $a$","<ol reversed><li>x $a$</li></ol>"));
}
TEST(T80) {
    const auto s=converted("标题 前 $a$，后。 引用 $b$ C D",
        "<h2 style='margin-top:14px'>标题</h2><p style='margin-bottom:6pt'>前 $a$，后。</p>"
        "<blockquote>引用 $b$</blockquote><hr><table><colgroup><col></colgroup>"
        "<tr><td colspan='2'><p>C</p><p>D</p></td></tr></table>");
    CHECK(s.contains("<h2 style=\"margin-top:8pt\">标题</h2><p style=\"margin-bottom:4pt\">前 <math "));
    CHECK(s.contains("</math>，后。</p><blockquote>") && s.contains("</blockquote><hr /><table>"));
    CHECK(s.contains("<td colspan=\"2\">C<br />D</td>"));
    const auto m=math("$x$");
    const RenderControl c{{},RenderClock::time_point::max()};
    for (auto bad:{"<h1 style='margin-top:100pt'>x</h1>","<p style='margin-top:4pt;background:url(x)'>x</p>",
                  "<ol start='-2'><li>x</li></ol>","<ol><li value='bad'>x</li></ol>"})
        CHECK(!validate_fragment({m+bad,1,0},c));
}

TEST(T84) {
    for (const auto& [tag, css, op, digit, kind] : {
        std::tuple{"sup","super","^","²",Conflict::Exponent},
        std::tuple{"sub","sub","_","₂",Conflict::Subscript}}) {
        for (const auto& part : {"<"s+tag+">2</"+tag+">",
                "<span style='vertical-align:"s+css+"'><b>2</b></span>"}) {
            const auto atom=[&](std::string source) {
                return "<span data-math-source='"+source+"'>x"+part+"</span>";
            };
            auto bad=rich("$x2$ x2","$x2$ "+atom("x2"));
            CHECK(!bad && bad.error().code==ConvertCode::SourceMismatch);
            CHECK(bad.error().conflict==kind && bad.error().formula_number==2);
            auto good=atom("x"s+op+"2");
            CHECK(converted("x2",good).contains("<m"s+tag+">"));
            CHECK(rich("x"s+digit,good));
            CHECK(!rich("x2",atom("x"s+op+"3")));
            CHECK(!rich("$x2$","$x"+part+"$"));
        }
    }
    CHECK(converted("$x2$","<i>$x</i>2$").contains("<mi>x</mi><mn>2</mn>"));
}

TEST(T86) {
    const auto source=resource(IDR_COMPLEX);
    const auto html=resource(IDR_COMPLEX_KATEX);
    auto r=rich(source,html);
    CHECK(r && r->display_count()==6 && r->report().preserved==6);
    CHECK(!r->converted() && !r->html().contains("<svg") && !r->html().contains("annotation"));
    CHECK(occurrences(r->html(),"<maligngroup />")==6);
    CHECK(r->html().contains("<mover") && r->html().contains("<msqrt>"));
    auto stripped=std::string(html);
    for (auto pos=stripped.find("<svg");pos!=std::string::npos;pos=stripped.find("<svg",pos)) {
        const auto end=stripped.find("</svg>",pos);
        CHECK(end!=std::string::npos);
        stripped.erase(pos,end+6-pos);
    }
    CHECK(stripped!=html && converted(source,stripped)==r->html());
    for (auto extra : {"<image href='https://example.invalid'/>","<script>bad</script>","<path d='M0 0'/>"}) {
        auto bad=std::string(html);
        bad.insert(bad.find("</svg>"),extra);
        CHECK(!rich(source,bad));
    }
}

TEST(T93) {
    const auto text=resource(IDR_COMPLEX), page=resource(IDR_COMPLEX_KATEX);
    std::size_t i=0, at=0;
    for (int index=0; index<6; ++index) {
        i=text.find("\\[",i);
        CHECK(i!=View::npos);
        const auto end=text.find("\\]",i);
        CHECK(end!=View::npos);
        const auto formula=std::string(text.substr(i,end+2-i));
        i=end+2;
        at=page.find("<math ",at);
        CHECK(at!=View::npos);
        const auto close=page.find("</math>",at);
        CHECK(close!=View::npos);
        const auto native=std::string(page.substr(at,close+7-at));
        at=close+7;
        std::string escaped;
        for (char ch:formula) {
            if (ch=='&') escaped+="&amp;";
            else if (ch=='<') escaped+="&lt;";
            else if (ch=='>') escaped+="&gt;";
            else escaped+=ch;
        }
        const auto attr="<div data-math-source='"+escaped+"'>"+escaped+"</div>";
        const auto expected=math(formula);
        CHECK(converted(formula,attr)==expected);
        const auto tree=rich(formula+" $z$",native+" $z$");
        CHECK(tree && tree->report().preserved==1 && tree->converted()==1);
        CHECK(tree->html().starts_with(expected));
        const auto existing=rich(formula,native);
        CHECK(!existing && existing.error().code==ConvertCode::AlreadyStructured);
    }
}

TEST(T94) {
    constexpr auto body="<li>含 🧲 <b>磁场 $B$</b>，<span data-math-source='x^2'>x²</span></li>";
    const auto page="<ol><li>之前 $q$</li>"s+body+"<li>之后 $z$</li></ol>";
    const auto clip=rich("2. 含 🧲 磁场 $B$，x²",page,body);
    CHECK(clip && clip->converted()==2 && clip->html().starts_with("<ol start=\"2\">"));
    CHECK(!clip->html().contains("之前") && !clip->html().contains("之后"));
    CHECK(clip->html().contains("<strong>磁场 <math ") && clip->html().contains("<msup>"));
    CHECK(!rich("x²",page,"x²"));
    CHECK(!rich("2. 含 🧲 磁场 $B$，x³",page,body));
}

TEST(T233) {
    constexpr auto clip="$a$ <b>讲义 🧲</b><img hidden> $b$";
    const auto page="<p>前文 $z$</p><p>"s+clip+"</p><p>后文 $z$</p>";
    constexpr auto marked="$a$ **讲义 🧲** $b$";
    const auto retried=rich(marked,page,clip);
    const auto direct=rich("$a$ 讲义 🧲 $b$",page,clip);
    CHECK(retried && direct && retried->html()==direct->html());
    CHECK(retried->report().has_objects && retried->report().path==InputPath::Rich);
    CHECK(retried->converted()==2 && !retried->html().contains("前文") && !retried->html().contains("后文"));
    const auto wrong=rich("$a$ **讲义 🧲** $c$",page,clip);
    CHECK(!wrong && wrong.error().code==ConvertCode::SourceMismatch);
    Limits limits;
    limits.max_formulas=1;
    const auto capped=rich(marked,page,clip,limits);
    CHECK(!capped && capped.error().code==ConvertCode::LimitExceeded);
}

TEST(T234) {
    CHECK(utf16_length("")==0 && utf16_length("中🧲\r\n\0x"sv)==7);
    CHECK(!utf16_length("\xf0\x9f"sv) && !utf16_length("\xc0\x80"sv));
    CHECK(utf8_length(L"")==0 && utf8_length(L"中🧲\r\n\0x"sv)==11);
    CHECK(!utf8_length(std::wstring(1,wchar_t(0xd800))));
    constexpr auto page="<p>前🧲<b>中文 $x$ 𝑩</b>后</p>"sv;
    constexpr auto clip="中文 $x$ 𝑩"sv;
    const DecodedHtml selected{page,page,page.substr(page.find(clip),clip.size())};
    const auto valid=Converter{}.convert(clip,{}, {}, {},&selected);
    CHECK(valid && valid->html().starts_with("<p><strong>中文 ") && valid->html().ends_with(" 𝑩</strong></p>"));
    // Valid context, but either byte boundary may split a character.
    for (auto part:{selected.selection.substr(1),selected.selection.substr(0,clip.size()-1)}) {
        const DecodedHtml broken{page,page,part};
        const auto result=Converter{}.convert(clip,{}, {}, {},&broken);
        CHECK(!result && result.error().code==ConvertCode::InvalidInput);
    }
}

TEST(T235) {
    constexpr auto mixed="a🧲\r\n中文"sv;
    const auto units=html_selection({mixed,mixed,mixed.substr(5)});
    CHECK(units && units->begin==3 && units->end==7);
    const std::string other{mixed};
    CHECK(!html_selection({mixed,mixed,other}));
    CHECK(!html_selection({mixed,mixed,mixed.substr(2)}));
    CHECK(!html_selection({mixed,mixed,mixed.substr(0,4)}));
    const auto source=resource(IDR_COMPLEX),page=resource(IDR_COMPLEX_KATEX);
    const DecodedHtml html{page,page,page};
    std::stop_source stop;
    int calls{};
    const auto interrupted=Converter{}.convert(source,{},stop.get_token(),[&]{
        ++calls;
        stop.request_stop();
    },&html);
    CHECK(calls==1 && !interrupted && interrupted.error().code==ConvertCode::Cancelled);
    const auto next=rich("**新** $z$","<b>新</b> $z$");
    CHECK(next && next->converted()==1 && !next->report().preserved && !next->report().has_objects);
}

} // namespace
