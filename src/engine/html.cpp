#include "engine/html.hpp"
#include "core/math/mathml.hpp"

namespace texhop::engine {
namespace {
using namespace texhop::rich;

struct Errors {
    Utf16Range selection;
    std::optional<ConvertCode> error;
};

// Swapped only during synchronous parse5 calls. Preserve any enclosing
// Markdown client; neither callback can throw across the QuickJS C ABI.
struct ErrorScope {
    JSContext* ctx;
    void* previous;
    ErrorScope(JSContext* c,Errors& state):ctx(c),previous(JS_GetContextOpaque(c)) { JS_SetContextOpaque(c,&state); }
    ~ErrorScope() { JS_SetContextOpaque(ctx,previous); }
};

JSValue parse_error(JSContext* ctx,JSValueConst,int argc,JSValueConst* args) noexcept {
    auto* state=static_cast<Errors*>(JS_GetContextOpaque(ctx));
    if (!state || argc!=1) return JS_ThrowTypeError(ctx,"Invalid parser diagnostic");
    try {
        const auto info=Value::borrow(ctx,args[0]);
        if (info.property("code").string(128)=="missing-doctype" ||
            info.property("startOffset").size()>=state->selection.end ||
            info.property("endOffset").size()<state->selection.begin) return JS_UNDEFINED;
        state->error=ConvertCode::UnsupportedRich;
    } catch (const JsFailure& why) { state->error=why.code; }
      catch (const std::bad_alloc&) { state->error=ConvertCode::LimitExceeded; }
      catch (...) { state->error=ConvertCode::EngineError; }
    return JS_ThrowTypeError(ctx,"Invalid selected HTML");
}

class TreeBuilder {
    const RenderControl& control;
    std::size_t units,depth_limit,remaining=2*max_cf_html_bytes,attributes{};
    Tree tree;

    Utf16Range range(const Value& item) const {
        const auto begin=item.property("startOffset").size(),end=item.property("endOffset").size();
        if (begin>end || end>units) fail();
        return {begin,end};
    }
    void locate(Node& node,const Value& source) const {
        if (source.missing()) return;
        auto& loc=node.location.emplace();
        loc.range=range(source);
        const auto open=source.property("startTag"),close=source.property("endTag");
        if (!open.missing()) loc.open=range(open);
        if (!close.missing()) loc.close=range(close);
    }
    std::wstring value(const Value& input) {
        auto result=input.wide(remaining);
        remaining-=result.size();
        return result;
    }
    void element(Node& node,const Value& input) {
        const auto uri=input.property("namespaceURI").string(256);
        if (uri=="http://www.w3.org/1999/xhtml") node.space=Namespace::Html;
        else if (uri==math::ns) node.space=Namespace::Math;
        else if (uri=="http://www.w3.org/2000/svg") node.space=Namespace::Svg;
        else node.space=Namespace::Other;
        const auto fields=input.property("attrs");
        const auto count=fields.property("length").size();
        if (count>budget::xml_nodes-attributes) limit();
        attributes+=count;
        node.attributes.reserve(count);
        for (std::size_t i=0;i<count;++i) {
            if (i && i%256==0) control.check();
            const auto field=fields.item(i);
            auto& attr=node.attributes.emplace_back();
            attr.name=field.property("name").string(remaining);
            remaining-=attr.name.size();
            attr.value=value(field.property("value"));
            const auto ns=field.property("namespace");
            if (!ns.missing()) attr.uri=ns.string(256);
        }
    }
    void visit(const Value& source,Node* parent,unsigned depth) {
        if (depth>depth_limit || tree.nodes.size()>=budget::html_nodes) limit();
        if (tree.nodes.size()%128==0) control.check();
        auto& node=tree.nodes.emplace_back();
        node.parent=parent;
        if (parent) parent->children.push_back(&node);
        node.name=source.property("nodeName").string(remaining);
        remaining-=node.name.size();
        locate(node,source.property("sourceCodeLocation"));
        if (node.element()) element(node,source);
        else if (node.is_text()) node.value=value(source.property("value"));
        else if (node.name=="#comment") node.value=value(source.property("data"));
        const auto children=source.property("childNodes");
        if (children.missing()) return;
        const auto count=children.property("length").size();
        if (count>budget::html_nodes-tree.nodes.size()) limit();
        node.children.reserve(count);
        for (std::size_t i=0;i<count;++i) visit(children.item(i),&node,depth+1);
    }
public:
    TreeBuilder(const RenderControl& c,std::size_t size,bool selected)
        :control(c),units(size),depth_limit(selected?budget::html_depth:budget::math_depth+1) {}
    Tree build(const Value& root) {
        visit(root,nullptr,0);
        return std::move(tree);
    }
};
} // namespace

rich::Tree Html::parse(Text html,std::optional<Utf16Range> selection) const {
    control.check();
    if (html.size()>max_cf_html_bytes) limit();
    if (selection && (selection->begin>=selection->end || selection->end>html.size() || !valid_text(html))) fail();
    const Value options(ctx,JS_NewObjectProto(ctx,JS_NULL));
    Errors state{selection.value_or(Utf16Range{})};
    ErrorScope scope(ctx,state);
    if (selection) {
        options.set("sourceCodeLocationInfo",JS_TRUE);
        options.set("scriptingEnabled",JS_FALSE);
        options.set("onParseError",JS_NewCFunction(ctx,parse_error,"onParseError",1));
    }
    const auto parse=parser.property(selection && whole_page(html)?"parse":"parseFragment");
    const auto input=Value::from(ctx,html);
    try {
        const auto root=parse.call(input.get(),options.get());
        if (state.error) text::reject(*state.error);
        return TreeBuilder(control,html.size(),selection.has_value()).build(root);
    } catch (const JsFailure&) {
        if (state.error) text::reject(*state.error);
        throw;
    }
}
std::wstring Html::decode(Text encoded) const {
    const auto input=Value::from(ctx,text::normalize_lines(encoded));
    return parser.property("decodeHTML").call(input.get()).wide(max_cf_html_bytes);
}
} // namespace texhop::engine
