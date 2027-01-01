#include "core/rich/dom.hpp"

namespace texhop::rich {
namespace {
constexpr wchar_t lowercase(wchar_t c) {
    return c>=L'A' && c<=L'Z'?static_cast<wchar_t>(c+(L'a'-L'A')):c;
}
bool prefix(Text input,Text value) {
    return input.size()>=value.size() &&
        std::ranges::equal(input.substr(0,value.size()),value,{},lowercase);
}
bool cuts(const std::optional<Utf16Range>& tag,Utf16Range sel) {
    if (!tag) return false;
    return (tag->begin<sel.begin && sel.begin<tag->end) || (tag->begin<sel.end && sel.end<tag->end);
}
} // namespace

std::wstring folded(Text value) {
    std::wstring out;
    out.reserve(value.size());
    for (auto c:value) if (!blank(c)) out+=c;
    return out;
}
std::wstring normalized(Text value) { return text::normalize_lines(text::trim(value)); }

bool valid_text(Text value) {
    for (std::size_t i=0;i<value.size();++i) {
        const auto c=value[i];
        if ((c<32 && c!='\t' && c!='\r' && c!='\n') || c>=0xfffe) return false;
        if (c>=0xd800 && c<=0xdfff) {
            if (c>=0xdc00 || ++i==value.size() || value[i]<0xdc00 || value[i]>0xdfff) return false;
        }
    }
    return true;
}
std::wstring lower(Text value) {
    std::wstring result(value);
    std::ranges::transform(result,result.begin(),lowercase);
    return result;
}
bool has_url(Text css) {
    for (auto i=css.find_first_of(L"uU");i!=Text::npos;i=css.find_first_of(L"uU",i+1)) {
        if (!prefix(css.substr(i),L"url")) continue;
        auto pos=i+3;
        while (pos<css.size() && text::space(css[pos])) ++pos;
        if (pos<css.size() && css[pos]==L'(') return true;
    }
    return false;
}
bool whole_page(Text html) {
    for (auto i=html.find(L'<');i!=Text::npos;i=html.find(L'<',i+1)) {
        const auto tail=html.substr(i+1);
        for (Text name:{L"html",L"body",L"!doctype"}) {
            if (tail.size()<=name.size() || !prefix(tail,name)) continue;
            if (auto c=tail[name.size()];c==L'>' || text::space(c)) return true;
        }
    }
    return false;
}

const std::wstring* Node::find(View key) const {
    for (const auto& attr:attributes)
        if (attr.uri.empty() && attr.name==key) return &attr.value;
    return nullptr;
}
Text Node::attr(View key) const {
    if (const auto* p=find(key)) return *p;
    return {};
}
bool Node::classes(Text wanted) const {
    const auto all=attr("class");
    for (std::size_t i=0;i<all.size();) {
        while (i<all.size() && text::space(all[i])) ++i;
        const auto begin=i;
        while (i<all.size() && !text::space(all[i])) ++i;
        if (all.substr(begin,i-begin)==wanted) return true;
    }
    return false;
}
bool Node::marked() const {
    return has("data-math-source") || (attr("role")==L"math" && (has("data-latex") || has("data-tex")));
}
bool Node::math() const {
    if (one_of(name,"code","pre")) return false;
    return name=="math" || marked() || classes(L"katex") || classes(L"katex-display");
}

std::vector<const Node*> meaningful(const Node& node) {
    std::vector<const Node*> keep;
    for (const auto* child:node.children) if (child->meaningful()) keep.push_back(child);
    return keep;
}
bool blocked(View tag) {
    return one_of(tag,"iframe","object","embed","video","audio","canvas","svg","picture","input",
                  "button","select","textarea","option","foreignobject","noscript","frame","frameset",
                  "applet","map","area");
}

Features inspect(const Tree& tree,Utf16Range selection,const RenderControl& control) {
    Features features;
    // Check all nodes, even where a hidden element would stop the style walk.
    // The adapter has already checked source lengths and bounded tree depth.
    std::size_t n{};
    for (const auto& node:tree.nodes) {
        if (n++%256==0) control.check();
        if (!node.location) continue;
        const auto& loc=*node.location;
        if (loc.overlaps(selection)) {
            if (node.name.contains(':') && node.name!="o:p") fail();
            if (node.name=="table") features.table=true;
            if (one_of(node.name,"img","object","embed") || has_url(node.attr("style"))) features.objects=true;
            const bool partial=!loc.inside(selection);
            if (partial && node.math()) fail();
            if (node.name=="#comment" && (partial || prefix(text::trim(node.value),L"[if"))) fail();
        }
        if (cuts(loc.open,selection) || cuts(loc.close,selection)) fail();
    }
    return features;
}
} // namespace texhop::rich
