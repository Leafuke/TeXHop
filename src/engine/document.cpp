#include "engine/document.hpp"
#include "engine/katex.hpp"
#include "engine/html.hpp"
#include "core/rich/selection.hpp"
#include "core/document.hpp"
#include "core/text.hpp"
#include <algorithm>

namespace texhop::engine {
namespace {
using View=std::string_view;
using Line=Inline::Kind;
using Group=Block::Kind;
[[noreturn]] void invalid() { text::reject(ConvertCode::InvalidStructure); }

ConvertCode parse_code(std::string_view name) noexcept {
    if (name == "AlreadyStructured") return ConvertCode::AlreadyStructured;
    if (name == "SourceMismatch") return ConvertCode::SourceMismatch;
    if (name == "UnsupportedRich") return ConvertCode::UnsupportedRich;
    if (name == "NoMath") return ConvertCode::NoMath;
    if (name == "InvalidInput") return ConvertCode::InvalidInput;
    if (name == "AmbiguousTable") return ConvertCode::AmbiguousTable;
    if (name == "UnclosedDelimiter") return ConvertCode::UnclosedDelimiter;
    if (name == "ParseFailed") return ConvertCode::ParseFailed;
    if (name == "ForbiddenCommand") return ConvertCode::ForbiddenCommand;
    if (name == "InvalidStructure") return ConvertCode::InvalidStructure;
    if (name == "LimitExceeded") return ConvertCode::LimitExceeded;
    return ConvertCode::EngineError;
}
ConvertReason reason_from(const Value& result) {
    ConvertReason reason{parse_code(result.property("code").string(64)),
        result.property("inputByte").number(), result.property("formulaNumber").number()};
    return reason;
}

// Never serialize the script graph. Retain just the document's bounded
// content, and check each formula's identity and owning token in order.
class Reader {
    JSContext* ctx;
    const Value& prepared;
    const Limits& limits;
    const RenderControl& control;
    Value formulas;
    std::size_t events{},bytes{};
    std::size_t total{},units{};
    bool anchors{};
    Document doc;

    std::size_t count(const Value& tokens) {
        const auto n=tokens.property("length").size();
        if (n>budget::xml_nodes-events) text::reject(ConvertCode::LimitExceeded);
        events+=n;
        return n;
    }
    std::string content(const Value& token) {
        auto data=token.property("content").string(budget::output_bytes-bytes);
        bytes+=data.size();
        if (!valid_utf8(data)) invalid();
        return data;
    }
    std::size_t record(const Value& owner,const Value& token,bool display) {
        control.check();
        const auto n=doc.formulas.size();
        if (n>=total) invalid();
        const auto entry=formulas.item(n);
        const auto loc=entry.property("location");
        if (!JS_IsStrictEqual(ctx,entry.property("token").get(),token.get()) ||
            !JS_IsStrictEqual(ctx,loc.property("owner").get(),owner.get()) ||
            loc.property("display").boolean()!=display || loc.property("number").size()!=n+1) invalid();
        auto& f=doc.formulas.emplace_back();
        f.tex=token.property("content").wide(limits.max_formula_bytes);
        f.literal=token.property("literal").string(limits.max_input_bytes);
        f.display=display;
        if (anchors) {
            const auto range=prepared.property("range").call(entry.get());
            if (!range.missing()) {
                f.range=Utf16Range{range.property("begin").size(),range.property("end").size()};
                if (f.range->end>units) invalid();
            }
        }
        return n+1;
    }
    Inline part(const Value& owner,const Value& token) {
        const auto type=token.property("type").string(64);
        if (type=="text") return {Line::Text,content(token)};
        if (type=="image") return {Line::Image,content(token)};
        if (type=="code_inline") return {Line::Code,content(token)};
        if (type=="link_open") return {Line::LinkOpen};
        if (type=="link_close") return {Line::LinkClose};
        if (type=="softbreak") return {Line::SoftBreak};
        if (type=="hardbreak") return {Line::HardBreak};
        if (type=="math_inline") return {Line::Equation,{},record(owner,token,false)};
        if (type=="math_display") return {Line::Display,{},record(owner,token,true)};
        if (type.ends_with("_open")) return {Line::MarkOpen,token.property("tag").string(32)};
        if (type.ends_with("_close")) return {Line::MarkClose,token.property("tag").string(32)};
        invalid();
    }
    Block block(const Value& token) {
        const auto type=token.property("type").string(64);
        if (type=="inline") {
            Block b{Group::Line};
            const auto meta=token.property("meta");
            b.cell=!meta.missing() && !meta.property("cell").missing();
            const auto children=token.property("children");
            const auto n=count(children);
            b.children.reserve(n);
            for (std::size_t i=0;i<n;++i) {
                if (i%256==0) control.check();
                b.children.push_back(part(token,children.item(i)));
            }
            return b;
        }
        if (type=="math_block") {
            Block b{Group::Display};
            b.number=record(token,token,true);
            return b;
        }
        if (type=="fence" || type=="code_block") return {Group::Code,content(token)};
        if (type=="hr") return {Group::Rule};
        if (!type.ends_with("_open") && !type.ends_with("_close")) invalid();
        Block b{type.ends_with("_open")?Group::Open:Group::Close,token.property("tag").string(32)};
        if (type=="ordered_list_open") {
            const auto start=prepared.property("listStart").call(token.get());
            if (!start.missing()) {
                if (JS_IsString(start.get())) b.ordinal=start.string(10);
                else b.ordinal=std::to_string(start.size());
            }
        }
        if (type=="list_item_open") {
            b.ordinal=token.property("info").string(10);
            const auto marker=token.property("markup").string(1);
            if (!marker.empty()) b.marker=marker.front();
        }
        return b;
    }
public:
    Reader(JSContext* context,const Value& result,const Limits& caps,const RenderControl& policy)
        :ctx(context),prepared(result),limits(caps),control(policy),formulas(result.property("formulas")) {}
    Document parse(View source,bool ranges) {
        total=formulas.property("length").size();
        if (!total) return {};
        if (total>limits.max_formulas) text::reject(ConvertCode::LimitExceeded);
        anchors=ranges;
        if (anchors) units=static_cast<std::size_t>(utf16_length(source).value_or(0));
        doc.formulas.reserve(total);
        const auto tokens=prepared.property("tokens");
        const auto n=count(tokens);
        doc.blocks.reserve(n);
        for (std::size_t i=0;i<n;++i) {
            if (i%256==0) control.check();
            doc.blocks.push_back(block(tokens.item(i)));
        }
        if (doc.formulas.size()!=total) invalid();
        return std::move(doc);
    }
};

class Backend final : public FormulaBackend,public rich::Markdown {
    JSContext* ctx;
    View source;
    const Limits& limits;
    const RenderControl& control;
    const Html& html;
    const Value& adapter;
    mutable std::optional<Value> prepared;
public:
    Backend(JSContext* context,View input,const Limits& caps,const RenderControl& policy,
            const Html& parser,const Value& bridge)
        :ctx(context),source(input),limits(caps),control(policy),html(parser),adapter(bridge) {}
    math::Equation typeset(const Formula& f,bool dual) const override {
        return equation(ctx,f.tex,f.display,dual,control);
    }
    void verify(std::size_t number,const Formula& f,View markup,const math::FormulaResult* expected) const override {
        rich::verify_formula(html,number,f,markup,expected);
    }
    std::optional<std::size_t> input_byte(std::size_t number) const override {
        if (!prepared) invalid();
        return prepared->property("offset").call(JS_NewUint32(ctx,static_cast<uint32_t>(number))).size();
    }
    Document parse(bool ranges) const override {
        const auto& result=prepared.emplace(adapter.property("parse").call());
        if (!result.property("code").missing()) throw reason_from(result);
        return Reader(ctx,result,limits,control).parse(source,ranges);
    }
    rich::Scan delimiters(rich::Text run) const override {
        rich::Scan scan;
        const auto result=adapter.property("delimiters").call(Value::from(ctx,run).get());
        const auto spans=result.property("spans");
        const auto length=spans.property("length").size();
        if (length%4 || length>4*(limits.max_formulas+1)) invalid();
        scan.items.reserve(length/4);
        for (std::size_t i=0;i<length;i+=4) {
            const auto begin=spans.item(i).size(),end=spans.item(i+1).size(),width=spans.item(i+2).size();
            scan.items.push_back({{begin,end},static_cast<unsigned>(width),spans.item(i+3).boolean()});
        }
        const auto code=result.property("code");
        if (!code.missing()) scan.failure=parse_code(code.string(64));
        return scan;
    }
};
} // namespace

RenderOutput process_document(const Engine& js,View source,const Limits& limits,const RenderControl& control) {
    if (source.contains("\xef\xbf\xbe") || source.contains("\xef\xbf\xbf") ||
        std::ranges::any_of(source,[](unsigned char c) {return c<32 && c!='\t' && c!='\r' && c!='\n';}))
        text::reject(ConvertCode::InvalidInput);
    auto* ctx=js.ctx();
    const Value input(ctx,JS_NewStringLen(ctx,source.data(),source.size()));
    const Value options(ctx,JS_NewObjectProto(ctx,JS_NULL));
    options.set("enableSingleDollar",JS_NewBool(ctx,limits.enable_single_dollar));
    options.set("maxInputBytes",JS_NewUint32(ctx,static_cast<uint32_t>(limits.max_input_bytes)));
    options.set("maxFormulas",JS_NewUint32(ctx,static_cast<uint32_t>(limits.max_formulas)));
    options.set("maxFormulaBytes",JS_NewUint32(ctx,static_cast<uint32_t>(limits.max_formula_bytes)));
    const auto adapter=js.function("markdownAdapter").call(input.get(),options.get());
    const Html html(js,control);
    const Backend backend(ctx,source,limits,control,html,adapter);
    if (control.rich) {
        const auto range=html_selection(*control.rich);
        if (!range) text::reject(ConvertCode::InvalidInput);
        auto document=rich::read_selection({text::wide(source),text::wide(control.rich->context),*range,
                                            limits,control,html,backend});
        return write_document(document,limits,control,backend);
    }
    return write_document(backend.parse(limits.compare_sources),limits,control,backend);
}
} // namespace texhop::engine
