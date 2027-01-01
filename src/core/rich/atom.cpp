#include "core/rich/equation.hpp"
#include "core/rich/style.hpp"
#include "core/math/mathml.hpp"
#include "core/math/office.hpp"

namespace texhop::rich {
namespace {
void agree(std::optional<bool>& value,std::optional<bool> hint) {
    if (hint && value && *hint!=*value) mismatch();
    if (!value) value=hint;
}

void get_text(const Node& n,std::wstring& value) {
    if (n.is_text()) { value+=n.value; return; }
    if (n.classes(L"katex-html") && n.attr("aria-hidden")==L"true") {
        value+=visual_data(n).text;
        return;
    }
    if (one_of(n.name,"annotation","annotation-xml")) return;
    if (n.name=="br") { value+=L'\n'; return; }
    if (blocked(n.name) || one_of(n.name,"script","style","template")) fail();
    for (const auto* child:n.children) get_text(*child,value);
}

void styled(const Node& n,bool root,bool& scripted,std::wstring& out) {
    if (n.is_text()) { out+=visual_shape(n.value); return; }
    if (n.name=="annotation") return;
    const auto role=root?Script::None:script(n,Css(n));
    const auto before=out.size();
    if (role!=Script::None) { out+=(role==Script::Sup?L'^':L'_'); out+=wchar_t{1}; }
    for (const auto* child:n.children) styled(*child,false,scripted,out);
    if (role==Script::None) return;
    if (out.size()==before+2) out.resize(before);
    else { scripted=true; out+=wchar_t{2}; }
}

// Preserve a validated Presentation MathML tree, never an external XML
// string. The enclosing selection was already bounded by depth and node count.
void serialize(const Node& n,View parent,std::string& out) {
    const auto& tag=n.name;
    if (n.space!=Namespace::Math || (!math::element(tag) && tag!="maligngroup")) fail();
    if ((parent=="mtr")!=(tag=="mtd") || (parent=="mtable")!=(tag=="mtr")) fail();
    if (tag=="maligngroup") {
        if (!n.attributes.empty() || !n.children.empty() || parent!="mrow" ||
            !n.parent || !n.parent->parent || n.parent->parent->name!="mtd") fail();
        out+=math::alignment_marker;
        return;
    }
    out+='<';
    out+=tag;
    for (const auto& a:n.attributes) {
        if (one_of(a.name,"class","id")) continue;
        if (!a.uri.empty() || !math::field(a.name,true) || a.value.empty() || a.value.size()>512 ||
            a.value.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +.#%_-")!=Text::npos)
            fail();
        out+=" "+a.name+"=\""+text::utf8(a.value)+"\"";
    }
    out+='>';
    if (math::token(tag)) {
        for (const auto* child:n.children) {
            if (!child->is_text()) fail();
            if (child->value.size()>budget::formula_bytes) limit();
            out+=text::escape(text::utf8(child->value));
        }
    } else {
        const auto parts=meaningful(n);
        if (const auto arity=math::arity(tag);arity && arity!=parts.size()) fail();
        if (tag=="mspace" && !parts.empty()) fail();
        if (one_of(tag,"mtr","mtable") && parts.empty()) fail();
        for (const auto* child:parts) serialize(*child,tag,out);
    }
    out+="</"+tag+">";
    if (out.size()>budget::formula_bytes) limit();
}

std::string native_tree(const Node& root,std::optional<bool>& mode,std::optional<std::wstring>& annotation) {
    if (root.space!=Namespace::Math) fail();
    for (const auto& a:root.attributes) {
        if (a.name=="xmlns") {
            if (text::utf8(a.value)!=math::ns) fail();
        } else if (!a.uri.empty() || !one_of(a.name,"display","class","id","alttext","aria-label",
                                            "data-math-source","data-math-display")) fail();
    }
    const auto field=root.attr("display");
    if (!field.empty() && field!=L"inline" && field!=L"block") fail();
    if (!field.empty() || !mode) agree(mode,field==L"block");
    auto parts=meaningful(root);
    if (parts.size()==1 && parts.front()->name=="semantics") {
        const auto& semantics=*parts.front();
        const Css css(semantics);
        if (hidden(semantics,css) || script(semantics,css)!=Script::None) fail();
        parts=meaningful(semantics);
        if (parts.empty()) fail();
        for (std::size_t i=1;i<parts.size();++i) {
            const auto& n=*parts[i];
            if (n.name!="annotation" || !std::ranges::all_of(n.children,&Node::is_text)) fail();
            if (lower(n.attr("encoding"))==L"application/x-tex") {
                if (annotation) mismatch();
                auto& source=annotation.emplace();
                for (const auto* child:n.children) source+=child->value;
            }
        }
        parts.resize(1);
    }
    if (parts.empty()) fail();
    std::string out{math::math_start(mode.value())};
    if (parts.size()>1) out+="<mrow>";
    for (const auto* child:parts) serialize(*child,"math",out);
    if (parts.size()>1) out+="</mrow>";
    out+="</math>";
    return out;
}

class Inspector {
    const Node& root;
    std::optional<Text> explicit_source;
    std::optional<std::wstring> annotation;
    std::optional<Visual> visual;
    const Node* native_node{};
    const Node* visual_node{};
    Atom atom;

    void source(const Node& n) {
        for (auto name:{"data-math-source","data-latex","data-tex"}) {
            const auto* input=n.find(name);
            if (!input) continue;
            const auto candidate=unpack(*input);
            if (explicit_source && candidate.tex!=unpack(*explicit_source).tex) mismatch();
            agree(atom.mode,candidate.display);
            explicit_source=*input;
        }
    }
    void inspect(const Node& n) {
        if (&n!=&root && (one_of(n.name,"pre","code") || structural(n.name))) fail();
        const bool copy=n.classes(L"katex-html") && n.attr("aria-hidden")==L"true";
        if (&n!=&root) {
            const Css css(n);
            if (hidden(n,css) && (!copy || n.has("hidden") || css.get(L"display")==L"none" ||
                                  css.get(L"visibility")==L"hidden")) fail();
        }
        if (n.marked()) source(n);
        if (n.name=="math") {
            if (native_node) mismatch();
            native_node=&n;
            atom.formula.native=native_tree(n,atom.mode,annotation);
        } else if (copy) {
            if (visual) mismatch();
            visual_node=&n;
            visual=visual_data(n);
        } else {
            // Only native_tree can interpret MathML metadata. In ordinary
            // HTML, a same-named wrapper can carry visible sibling content.
            if (blocked(n.name) || one_of(n.name,"script","style","template","annotation",
                                          "annotation-xml","img","hr")) fail();
            for (const auto* child:n.children) if (child->element()) inspect(*child);
        }
    }
    void exclusive_path(const Node* child) const {
        // Only the validated math subtree is emitted. Never let an outer
        // source marker consume visible siblings that would be discarded.
        for (auto* n=child;n!=&root;n=n->parent) {
            if (!n->parent || script(*n,Css(*n))!=Script::None) fail();
            for (const auto* item:n->parent->children)
                if (item!=n && item->meaningful()) fail();
        }
    }
    void check_pair() const {
        if (!visual_node) {
            if (native_node) exclusive_path(native_node);
            return;
        }
        const auto* pair=visual_node->parent;
        const auto* left=native_node?native_node->parent:nullptr;
        if (!pair || !left || !pair->classes(L"katex") || !left->classes(L"katex-mathml") ||
            left->parent!=pair || meaningful(*left).size()!=1) fail();
        const auto siblings=meaningful(*pair);
        if (siblings.size()!=2 || siblings.front()!=left || siblings.back()!=visual_node) fail();
        if (!visual->drawings.empty() && (!annotation || annotation->empty())) fail();
        exclusive_path(pair);
    }
public:
    explicit Inspector(const Node& node):root(node) {}
    Atom read(const Limits& limits) {
        if (root.has("data-math-display")) {
            const auto field=lower(root.attr("data-math-display"));
            if (one_of(field,L"block",L"true",L"1",L"display")) atom.mode=true;
            else if (one_of(field,L"inline",L"false",L"0")) atom.mode=false;
            else fail();
        }
        if (root.classes(L"katex-display")) agree(atom.mode,true);
        inspect(root);
        if (!explicit_source && !native_node) fail();
        check_pair();
        auto& f=atom.formula;
        auto literal=explicit_source;
        if (!literal && annotation) literal=*annotation;
        std::optional<Source> src;
        if (literal) {
            f.literal=text::utf8(*literal);
            if (f.literal.size()>limits.max_formula_bytes+4) limit();
            src=unpack(*literal);
            const auto bytes=utf8_length(src->tex);
            if (!bytes || !valid_text(src->tex) || src->tex.empty()) fail();
            if (static_cast<std::size_t>(*bytes)>limits.max_formula_bytes) limit();
            if (annotation && explicit_source && unpack(*annotation).tex!=src->tex) mismatch();
            agree(atom.mode,src->display);
        }
        const auto& visible=atom.visible.emplace(visual?visual->text:visible_text(root));
        const auto printed=unpack(visible);
        if (printed.display && src && src->tex!=printed.tex) mismatch();
        agree(atom.mode,printed.display);
        f.tex=src?src->tex:visible;
        if (f.tex.empty() || (text::trim(visible).empty() &&
            (!explicit_source || explicit_source->empty()))) fail();
        if (printed.display) f.literal=text::utf8(visible);
        bool scripted=false;
        std::wstring shape;
        if (!native_node && !visual) styled(root,true,scripted,shape);
        else shape=visual_shape(visible);
        if (native_node || scripted || (!text::trim(visible).empty() && !printed.display && normalized(visible)!=f.tex)) {
            auto& evidence=f.evidence.emplace();
            evidence.has_source=src.has_value();
            evidence.scripted=scripted;
            if (native_node) evidence.flat=visible_text(*native_node);
            evidence.visible_shape=std::move(shape);
            if (visual && annotation) evidence.annotation=std::move(*annotation);
            evidence.visual=std::move(visual);
        }
        atom.block_element=root.name=="div";
        f.rich=true;
        return std::move(atom);
    }
};
} // namespace

std::wstring visible_text(const Node& n) {
    std::wstring value;
    get_text(n,value);
    return value;
}
bool structural(View name) {
    return heading(name) || one_of(name,"ol","ul","li","blockquote","table","thead","tbody","tfoot","tr","td","th");
}

Source unpack(Text input) {
    struct Delimiter {Text left,right; bool display;};
    auto s=normalized(input);
    for (const auto& d:{Delimiter{L"\\[",L"\\]",true},Delimiter{L"\\(",L"\\)",false},
                        Delimiter{L"$$",L"$$",true},Delimiter{L"$",L"$",false}}) {
        const auto width=d.left.size()+d.right.size();
        if (s.size()>=width && s.starts_with(d.left) && s.ends_with(d.right))
            return {normalized(Text{s}.substr(d.left.size(),s.size()-width)),d.display};
    }
    return {std::move(s),{}};
}
Atom read_atom(const Node& node,const Limits& limits) { return Inspector(node).read(limits); }
} // namespace texhop::rich
