#include "core/rich/equation.hpp"
#include "core/rich/style.hpp"
#include <array>

namespace texhop::rich {
namespace {
// These four internal markers cannot occur in accepted source text.
constexpr wchar_t start=1,stop=2,complex=3,separator=4;
struct Alphabet {
    wchar_t key;
    Text raised,plain;
};
constexpr std::array scripts{
    Alphabet{L'^',L"⁰¹²³⁴⁵⁶⁷⁸⁹⁺⁻⁼⁽⁾ⁿⁱ",L"0123456789+-=()ni"},
    Alphabet{L'_',L"₀₁₂₃₄₅₆₇₈₉₊₋₌₍₎ₐₑₕᵢⱼₖₗₘₙₒₚᵣₛₜᵤᵥₓ",L"0123456789+-=()aehijklmnoprstuvx"}
};
static_assert(scripts[0].raised.size()==scripts[0].plain.size() &&
              scripts[1].raised.size()==scripts[1].plain.size());

std::wstring symbols(Text input) {
    std::wstring out;
    for (const auto c:input) {
        if (blank(c) || c==0x2061 || c==0x2062) continue;
        out+=c==L'−'?L'-':c;
    }
    return out;
}
void emit_shape(std::wstring& out,const Node& n) {
    if (n.is_text()) { out+=symbols(n.value); return; }
    const auto& tag=n.name;
    const auto& children=n.children;
    if (one_of(tag,"msup","msub","msubsup")) {
        if (children.size()!=(tag=="msubsup"?3u:2u)) fail();
        emit_shape(out,*children.front());
        for (std::size_t i=1;i<children.size();++i) {
            out+=(i==1 && tag!="msup")?L'_':L'^';
            out+=start;
            emit_shape(out,*children[i]);
            out+=stop;
        }
        return;
    }
    const bool structured=!one_of(tag,"math","mrow","mstyle","mi","mo","mn","mtext","mspace");
    if (structured) {
        out+=complex;
        out+=text::wide(tag);
        out+=start;
    }
    for (std::size_t i=0;i<children.size();++i) {
        if (structured && i) out+=separator;
        emit_shape(out,*children[i]);
    }
    if (structured) out+=stop;
}

void compare(Text a,Text b,std::size_t number) {
    if (a==b) return;
    std::vector<wchar_t> scope;
    std::size_t i{};
    for (;i<a.size() && i<b.size() && a[i]==b[i];++i) {
        if (a[i]==start && i) scope.push_back(a[i-1]);
        if (a[i]==stop && !scope.empty()) scope.pop_back();
    }
    const wchar_t left=i<a.size()?a[i]:0,right=i<b.size()?b[i]:0;
    if (one_of(left,L'+',L'-') || one_of(right,L'+',L'-')) conflict(number,Conflict::Sign);
    const wchar_t role=scope.empty()?0:scope.back();
    if (one_of(L'_',role,left,right)) conflict(number,Conflict::Subscript);
    if (one_of(L'^',role,left,right)) conflict(number,Conflict::Exponent);
    conflict(number,Conflict::Value);
}

void geometry(Visual& visual,const Node& n) {
    if (n.space!=Namespace::Svg || !one_of(n.name,"svg","path")) fail();
    auto& item=visual.drawings.emplace_back();
    item.tag=n.name;
    for (const auto& attr:n.attributes) item.attributes.emplace_back(attr.uri,attr.name,attr.value);
    std::ranges::sort(item.attributes);
    const auto children=meaningful(n);
    item.children=children.size();
    for (auto child:children) geometry(visual,*child);
}
void visual_copy(Visual& visual,const Node& node,bool root,std::wstring& shape,bool& scripted) {
    using Event=Visual::Event;
    if (node.is_text()) {
        visual.frame.emplace_back(Event::Text,node.value);
        visual.text+=node.value;
        shape+=visual_shape(node.value);
        return;
    }
    if (node.name=="svg") { geometry(visual,node); return; }
    const Css css(node);
    if (!root && hidden(node,css)) fail();
    if (node.name!="span" || node.space!=Namespace::Html) fail();
    for (const auto& a:node.attributes) {
        if (!a.uri.empty() || a.name.starts_with("on") || one_of(a.name,"href","src") ||
            (a.name=="style" && has_url(a.value))) fail();
    }
    visual.frame.emplace_back(Event::Span,node.attr("class"));
    const auto role=script(node,css);
    const auto begin=shape.size();
    if (role!=Script::None) { shape+=(role==Script::Sub?L'_':L'^'); shape+=start; }
    for (const auto* child:node.children) visual_copy(visual,*child,false,shape,scripted);
    if (role!=Script::None) {
        if (shape.size()==begin+2) shape.resize(begin);
        else { shape+=stop; scripted=true; }
    }
    visual.frame.emplace_back(Event::End,L"");
}
const Node& only_child(const Tree& tree) {
    const auto& children=tree.root().children;
    if (children.size()!=1) fail();
    return *children.front();
}
} // namespace

Visual visual_data(const Node& root) {
    Visual result;
    bool scripted=false;
    std::wstring shape;
    visual_copy(result,root,true,shape,scripted);
    if (scripted) result.script_shape=std::move(shape);
    return result;
}
std::wstring visual_shape(Text value) {
    const auto source=symbols(value);
    std::wstring result;
    wchar_t role{};
    for (auto c:source) {
        wchar_t key{};
        for (const auto& mapping:scripts) {
            if (auto i=mapping.raised.find(c);i!=Text::npos) {
                key=mapping.key;
                c=mapping.plain[i];
                break;
            }
        }
        if (key!=role) {
            if (role) result+=stop;
            if (key) { result+=key; result+=start; }
            role=key;
        }
        result+=c;
    }
    if (role) result+=stop;
    return result;
}
std::wstring markup_shape(View html,const HtmlParser& parser) {
    const auto tree=parser.parse(text::wide(html));
    std::wstring shape;
    emit_shape(shape,only_child(tree));
    return shape;
}

// Only project simple non-empty runs whose every symbol has an unambiguous
// Unicode spelling. A fraction, nested script or unmapped glyph must stay opaque.
std::wstring unicode_projection(Text shape) {
    std::wstring result;
    for (std::size_t i=0;i<shape.size();++i) {
        const auto c=shape[i];
        if (c>=start && c<=separator) return {};
        if (!one_of(c,L'^',L'_') || i+1==shape.size() || shape[i+1]!=start) {
            result+=c;
            continue;
        }
        const auto& mapping=scripts[c==L'_'?1:0];
        i+=2;
        if (i==shape.size() || shape[i]==stop) return {};
        while (i<shape.size() && shape[i]!=stop) {
            const auto found=mapping.plain.find(shape[i++]);
            if (found==Text::npos) return {};
            result+=mapping.raised[found];
        }
        if (i==shape.size()) return {};
    }
    return result;
}

void verify_formula(const HtmlParser& parser,std::size_t number,const Formula& formula,View markup,
                    const math::FormulaResult* expected) {
    const auto& evidence=formula.evidence.value();
    const auto shape=evidence.native_shape?*evidence.native_shape:markup_shape(markup,parser);
    const bool structured=shape.contains(complex);
    if (!formula.native.empty()) {
        if (evidence.has_source) {
            if (!expected) fail();
            if (expected->markup!=markup) compare(shape,markup_shape(expected->markup,parser),number);
            if (const auto& v=evidence.visual;v && (!v->drawings.empty() || structured ||
                                                   expected->visual.contains("<svg"))) {
                const auto tree=parser.parse(text::wide(expected->visual));
                const auto generated=visual_data(only_child(tree));
                // A sanitizer can strip all SVG. Accept it only when the TeX,
                // native tree, exact delimited original and remaining spans agree.
                const bool stripped=v->drawings.empty() && formula.confirmed &&
                                    !evidence.annotation.empty() && generated.frame==v->frame;
                if (generated.drawings!=v->drawings && !stripped)
                    throw ConvertReason{ConvertCode::UnsupportedRich,{},number};
                compare(symbols(generated.text),symbols(v->text),number);
            }
        }
        if (!evidence.visual) return;
        // An explicit CSS script is independent evidence, even when the
        // flattened text also equals MathML textContent. Numeric KaTeX
        // positioning does not by itself declare an exponent or subscript.
        if (const auto& scripted=evidence.visual->script_shape) {
            if (structured) throw ConvertReason{ConvertCode::UnsupportedRich,{},number};
            return compare(shape,*scripted,number);
        }
        if (evidence.has_source && (structured || symbols(evidence.visual->text)==symbols(evidence.flat))) return;
    }
    if (structured) throw ConvertReason{ConvertCode::UnsupportedRich,{},number};
    compare(shape,evidence.visible_shape,number);
}
} // namespace texhop::rich
