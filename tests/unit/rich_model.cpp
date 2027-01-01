#include "test.hpp"
#include "engine/html.hpp"
#include "engine/katex.hpp"
#include "core/rich/style.hpp"
#include "core/rich/equation.hpp"
#include "core/rich/match.hpp"
#include <algorithm>

namespace {
using namespace texhop;
using namespace texhop::rich;
using namespace std::literals;

TEST(T261) {
    constexpr auto page=L"<HTML>\r\n<body><p>🧲&amp;<b> $x$</b><img hidden></p></body></HTML>"sv;
    const auto html=text::utf8(page);
    const DecodedHtml full{html,html,html};
    const Limits limits;
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout,nullptr,&full};
    engine::Engine js(limits,control);
    js.load_scripts(control);
    const engine::Html parser(js,control);
    const Utf16Range all{0,page.size()};
    const auto tree=parser.parse(page,all);
    const auto features=inspect(tree,all,control);
    CHECK(features.objects && !features.table);
    CHECK(tree.root().name=="#document" && whole_page(page) && !whole_page(L"<bodyguard>"));
    const auto p=std::ranges::find(tree.nodes,"p",&Node::name);
    CHECK(p!=tree.nodes.end() && p->children.size()==3 && p->children[0]->value==L"🧲&");
    CHECK(p->children[1]->parent==&*p && p->children[1]->location);
    CHECK(p->children[1]->location->range.begin==page.find(L"<b>"));
    CHECK(parser.decode(L"中&amp;&#x1f9f2;\r\n") == L"中&🧲\n");
    const auto partial=Utf16Range{page.find(L"<b>")+2,page.size()};
    bool rejected{};
    try { (void)inspect(tree,partial,control); }
    catch (const ConvertReason& reason) { rejected=reason.code==ConvertCode::UnsupportedRich; }
    CHECK(rejected);
    constexpr auto duplicate=L"<b id='x' id='y'>$x$</b>"sv;
    rejected=false;
    try { (void)parser.parse(duplicate,Utf16Range{0,duplicate.size()}); }
    catch (const ConvertReason& reason) { rejected=reason.code==ConvertCode::UnsupportedRich; }
    CHECK(rejected);
    CHECK(parser.parse(L"<b>$x$</b>",Utf16Range{0,10}).root().name=="#document-fragment");
}

TEST(T261_Style) {
    Node node;
    node.name="a";
    node.attributes={{"href",{},L"https://site.example/a?x=1&y=2"},
                     {"style",{},L"font-weight:900; font-weight:normal !important; font-size:150%; "
                                 L"color:#5FD;background-color:rgba(128, 5, 15, 1.00);vertical-align:super;"
                                 L"margin-top:0; margin-bottom:1rem"}};
    Css css(node);
    CHECK(css.spacing()==" style=\"margin-top:0pt;margin-bottom:8pt\"");
    Style base;
    base.bold=true;
    base.pixels=16;
    const auto style=base.inherit(node,css);
    CHECK(!style.bold && style.script==Script::Sup && style.pixels==24);
    CHECK(style.fg=="#55ffdd" && style.bg=="#80050f");
    const auto wrappers=style.wrappers(base);
    CHECK(wrappers.size()==3 && wrappers.front().tag=="a" && wrappers.front().attrs.contains("&amp;"));
    CHECK(wrappers[1].tag=="sup" && wrappers.back().attrs.contains("font-size:120%"));
    node.attributes[0].value=L"https://u@site.example/";
    node.attributes[1].value=L"color:rgb(7,8,999);background:url (image);visibility:hidden";
    const auto invalid=base.inherit(node,Css(node));
    CHECK(invalid.link.empty() && invalid.bg.empty() && invalid.fg.empty());
    CHECK(has_url(node.attr("style")) && hidden(node,Css(node)));
}

TEST(T261_Evidence) {
    CHECK(visual_shape(L"x²")!=visual_shape(L"x₂"));
    CHECK(visual_shape(L"x2")!=visual_shape(L"x²"));
    CHECK(unicode_projection(visual_shape(L"x²³ + yₖ"))==L"x²³+yₖ");
    const DecodedHtml rich_page{"x","x","x"};
    const Limits limits;
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout,nullptr,&rich_page};
    engine::Engine js(limits,control);
    js.load_scripts(control);
    const engine::Html parser(js,control);
    const auto render=js.function("katex").property("renderToString");
    const auto tex=LR"(\sqrt{x^2})"sv;
    const auto input=engine::Value::from(js.ctx(),tex);
    const auto page=render.call(input.get()).wide(100000);
    const auto tree=parser.parse(page,Utf16Range{0,page.size()});
    CHECK(tree.root().children.size()==1);
    auto item=read_atom(*tree.root().children.front(),limits);
    auto& f=item.formula;
    CHECK(f.tex==tex && !f.native.empty() && f.evidence && f.evidence->visual);
    auto& evidence=*f.evidence;
    CHECK(evidence.has_source && !evidence.visual->drawings.empty());
    evidence.native_shape=markup_shape(f.native,parser);
    const auto expected=engine::equation(js.ctx(),tex,false,true,control);
    CHECK(expected);
    verify_formula(parser,1,f,f.native,&*expected);
    const auto rejects=[&] {
        try { verify_formula(parser,2,f,f.native,&*expected); }
        catch (const ConvertReason& e) { return e.code==ConvertCode::UnsupportedRich && e.formula_number==2; }
        return false;
    };
    evidence.visual->drawings.front().tag="path";
    CHECK(rejects());
    evidence.visual->drawings.clear();
    CHECK(rejects()); // No confirmed Unicode spelling.
    f.confirmed=true;
    verify_formula(parser,1,f,f.native,&*expected);
    evidence.visual->frame.pop_back();
    CHECK(rejects());
}

TEST(T261_Match) {
    const Limits limits;
    const DecodedHtml rich_page{"x","x","x"};
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout,nullptr,&rich_page};
    engine::Engine js(limits,control);
    js.load_scripts(control);
    const engine::Html parser(js,control);
    const auto verify=[&](Text input) {
        Correspondence seen(input,nullptr,limits,parser);
        TableText tabs(seen);
        tabs.boundary("table");
        tabs.boundary("tr");
        tabs.boundary("td",Span{1,2});
        seen.match(L"🧲");
        tabs.boundary("/td");
        tabs.boundary("td");
        Atom atom;
        atom.formula.tex=L"x";
        atom.formula.literal="$x$";
        seen.formula(atom,0);
        tabs.boundary("/td");
        tabs.boundary("/tr");
        tabs.boundary("/table");
        seen.finish();
        CHECK(seen.unverified && atom.formula.confirmed && atom.formula.range==Utf16Range{4,7});
    };
    verify(L"🧲\t\t$x$");
    for (const auto* input:{L"🧲\t$x$",L"🧲\t$x$\t",L"🧲\n\t$x$",L"\t🧲\t$x$"}) {
        bool rejected=false;
        try { verify(input); }
        catch (const ConvertReason& e) { rejected=e.code==ConvertCode::SourceMismatch; }
        CHECK(rejected);
    }
}
} // namespace
