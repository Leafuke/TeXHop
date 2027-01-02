#include "test.hpp"
#include "core/document.hpp"
#include "core/math/office.hpp"
#include "core/math/render.hpp"
#include "engine/js_host.hpp"

namespace {
using namespace texhop;
using namespace std::literals;

TEST(T259) {
    const Limits limits;
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout};
    const auto aligned=math::prepare(L" \u3000\\begin{align*}x&=1\\end{align*}\r\n",true);
    CHECK(aligned==L"\\begin{aligned}x&=1\\end{aligned}");
    constexpr auto tagged=LR"(\begin{align}a &= b\tag{4}\end{align})"sv;
    CHECK(math::prepare(tagged,true)==tagged && math::prepare(tagged,false)==tagged);
    constexpr auto table=R"(<mtable columnalign="right left"><mtr><mtd>x</mtd><mtd>y</mtd></mtr></mtable>)"sv;
    const auto word=math::for_word(aligned,table,control);
    CHECK(word && word->contains("<mrow>x<maligngroup />y</mrow>"));
    CHECK(!math::for_word(L"x",table,control));
    CHECK(!math::for_word(aligned,std::string{table}+std::string{table},control));
    CHECK(!math::for_word(aligned,"<mtable x><mtr><mtd>x</mtd></mtr></mtable>",control));

    using Kind=math::Diagnostic::Kind;
    constexpr auto raw=R"(<span class="katex"><math xmlns="http://www.w3.org/1998/Math/MathML"><semantics><mrow><msub><mi>x</mi><mtext>入</mtext></msub></mrow><annotation encoding="application/x-tex">x_入</annotation></semantics></math></span>)"sv;
    const std::vector<math::Diagnostic> labels{{Kind::TextInMath,L'入',2}};
    const auto ok=math::validate(L"x_入",false,false,raw,labels,control);
    CHECK(ok && ok->markup.contains("<msub>") && !ok->markup.contains("annotation"));
    const auto upper=math::validate(L"x^入",false,false,raw,labels,control);
    const auto display=math::validate(L"x_入",true,false,raw,labels,control);
    const auto offset=math::validate(L"x_入",false,false,raw,{{Kind::TextInMath,L'入',1}},control);
    CHECK(!upper && upper.error()==ConvertCode::ParseFailed);
    CHECK(!display && display.error()==ConvertCode::InvalidStructure);
    CHECK(!offset && offset.error()==ConvertCode::ParseFailed);
}

TEST(T259_ScriptIsolation) {
    const Limits limits;
    const DecodedHtml page{"x","x","x"};
    for (bool rich : {true,false,true}) {
        RenderControl control{{},RenderClock::now()+limits.conversion_timeout,nullptr,rich?&page:nullptr};
        engine::Engine js(limits,control);
        js.load_scripts(control);
        CHECK(js.function("TeXHopHTML").missing()==!rich);
        const auto katex=js.function("katex");
        CHECK(JS_IsFunction(js.ctx(),katex.property("renderToString").get()));
        // A mutation in this task must not survive in the next runtime.
        katex.set("renderToString",JS_NULL);
        CHECK(katex.property("renderToString").missing());
    }
}

TEST(T259_Allocation) {
    Limits limits;
    limits.max_js_heap_bytes=1u<<20;
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout};
    engine::Engine host(limits,control);
    auto* ctx=host.ctx();
    const engine::Value options(ctx,JS_NewObject(ctx));
    const std::string too_large(2u<<20,'x');
    bool rejected=false;
    try { options.set("html",JS_NewStringLen(ctx,too_large.data(),too_large.size())); }
    catch (const engine::JsFailure& error) { rejected=error.code==ConvertCode::LimitExceeded; }
    CHECK(rejected && JS_IsUndefined(options.property("html").get()));
    options.set("html",JS_NewString(ctx,"ok"));
    CHECK(options.property("html").string(8)=="ok");
}

struct Probe final : FormulaBackend {
    mutable unsigned calls{},checks{},offsets{};
    unsigned conflict{};
    math::Equation typeset(const Formula& f,bool dual) const override {
        ++calls;
        CHECK(!dual);
        if (f.tex==L"bad") return std::unexpected(ConvertCode::ParseFailed);
        return math::FormulaResult{"<math><mrow><mi>x</mi></mrow></math>"};
    }
    void verify(std::size_t number,const Formula&,std::string_view markup,const math::FormulaResult* expected) const override {
        CHECK(!expected && markup.contains("<mi>x</mi>"));
        ++checks;
        if (number==conflict) throw ConvertReason{ConvertCode::SourceMismatch,{},number,Conflict::Value};
    }
    std::optional<std::size_t> input_byte(std::size_t i) const override {
        ++offsets;
        return 4*(i-1);
    }
};

TEST(T260) {
    Limits limits;
    RenderControl control{{},RenderClock::now()+limits.conversion_timeout};
    Document doc;
    doc.path=InputPath::Rich;
    doc.formulas.resize(2);
    for (auto& f:doc.formulas) {
        f.tex=L"x";
        f.literal="$x$";
        f.rich=true;
        f.evidence.emplace();
    }
    for (std::size_t i=1;i<=2;++i) {
        Block b{Block::Kind::RichEquation};
        b.number=i;
        doc.blocks.push_back(b);
    }
    Probe cache;
    cache.conflict=2;
    bool rejected=false;
    try { (void)write_document(doc,limits,control,cache); }
    catch (const ConvertReason& e) {
        rejected=e.code==ConvertCode::SourceMismatch && e.formula_number==2 && e.conflict==Conflict::Value;
    }
    CHECK(rejected && cache.calls==1 && cache.checks==2);
    for (const bool native:{false,true}) {
        auto& f=doc.formulas.front();
        f.rich=native;
        f.tex=L"bad";
        f.literal="unconfirmed";
        f.evidence.reset();
        if (native) f.native="<math><mi>x</mi></math>";
        Probe incomplete;
        rejected=false;
        try { (void)write_document(doc,limits,control,incomplete); }
        catch (const ConvertReason& e) { rejected=e.code==ConvertCode::InvalidStructure; }
        CHECK(rejected && !incomplete.calls);
        f.native.clear();
    }
    doc.path=InputPath::Markdown;
    doc.blocks={{Block::Kind::Open,"p"},{Block::Kind::Line},{Block::Kind::Close,"p"}};
    doc.formulas.emplace_back();
    for (std::size_t i=0;i<3;++i) {
        auto& f=doc.formulas[i];
        f.rich=false;
        f.evidence.reset();
        f.tex=i==2?L"x":L"bad";
        f.literal=i==2?"$x$":"$bad$";
        doc.blocks[1].children.push_back({Inline::Kind::Equation,{},i+1});
    }
    Probe probe;
    const auto out=write_document(doc,limits,control,probe);
    CHECK(out.report.literal==2 && out.report.first_issue && out.report.first_issue->input_byte==0);
    CHECK(out.inline_count==1 && probe.offsets==1 && out.html.starts_with("<p>$bad$$bad$"));
    limits.max_output_bytes=out.html.size()-5;
    rejected=false;
    try { (void)write_document(doc,limits,control,probe); }
    catch (const ConvertReason& e) { rejected=e.code==ConvertCode::LimitExceeded && e.formula_number==3; }
    CHECK(rejected && probe.offsets==3);
    doc.blocks={{Block::Kind::Line}};
    doc.blocks.front().children={{Inline::Kind::Display,{},0}};
    rejected=false;
    try { (void)write_document(doc,limits,control,probe); }
    catch (const ConvertReason& e) { rejected=e.code==ConvertCode::InvalidStructure; }
    CHECK(rejected && probe.offsets==3);
}
} // namespace
