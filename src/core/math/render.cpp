#include "core/math/render.hpp"
#include "core/math/mathml.hpp"
#include "core/text.hpp"
#include <map>

namespace texhop::math {
namespace {
using View=std::string_view;
using Text=std::wstring_view;
using Labels=std::map<wchar_t,std::size_t>;
constexpr bool han(wchar_t c) { return c>=0x4e00 && c<=0x9fff; }
constexpr bool circled(wchar_t c) { return c>=L'①' && c<=L'⑳'; }
constexpr bool punctuation(wchar_t c) { return Text{L"、，。；：！？"}.contains(c); }

// Only unescaped input in a known syntactic context can explain a diagnostic.
// We don't expand macros or infer label roles from the rendered characters.
std::vector<bool> label_positions(Text tex) {
    enum class Role { None, Lower, TextLabel };
    std::optional<Role> next;
    std::vector<Role> groups;
    std::vector<bool> positions(tex.size());
    for (std::size_t i=0;i<tex.size();) {
        const auto start=i;
        const auto c=tex[i++];
        if (text::space(c)) continue;
        if (c==L'%') {
            while (i<tex.size() && tex[i]!=L'\n' && tex[i]!=L'\r') ++i;
            continue;
        }
        const auto role=next.value_or(groups.empty()?Role::None:groups.back());
        next.reset();
        if (c==L'\\') {
            if (i<tex.size() && !text::alpha(tex[i])) ++i;
            else while (i<tex.size() && text::alpha(tex[i])) ++i;
            if (tex.substr(start,i-start)==L"\\text") next=Role::TextLabel;
        } else if (c==L'{') groups.push_back(role);
        else if (c==L'}') { if (!groups.empty()) groups.pop_back(); }
        else if (c==L'_') next=Role::Lower;
        else if (c==L'^') next=Role::None;
        else if (c==L'$') return {}; // Nested math changes text context.
        else positions[start]=c==L'℃' || punctuation(c) ||
            (role==Role::Lower && han(c)) || (role==Role::TextLabel && circled(c));
    }
    return positions;
}
bool collect(Labels& labels,Text tex,const std::vector<Diagnostic>& diagnostics) {
    if (diagnostics.empty()) return true;
    const auto positions=label_positions(tex);
    for (const auto& [kind,c,offset]:diagnostics) {
        if (offset>=positions.size() || !positions[offset] || tex[offset]!=c) return false;
        if (kind==Diagnostic::Kind::TextInMath ? !han(c) && !punctuation(c) : !circled(c) && c!=L'℃')
            return false;
        ++labels[c];
    }
    return true;
}

struct Node {
    View name;
    unsigned children{};
    bool visible{};
    bool lower() const {
        return children==2 && (name=="msub" || name=="msubsup" || name=="munder" || name=="munderover");
    }
};

bool valid_text(View data) {
    for (auto i=data.find('&');i!=View::npos;i=data.find('&',i+1)) {
        const auto suffix=data.substr(i+1);
        if (!suffix.starts_with("amp;") && !suffix.starts_with("gt;") && !suffix.starts_with("lt;") &&
            !suffix.starts_with("quot;") && !suffix.starts_with("#x27;")) return false;
    }
    if (data=="\\href" || data=="\\url" || data=="\\includegraphics") return false;
    return !(data.starts_with("\\html") && data.size()>5 && data[5]>='A' && data[5]<='Z' &&
             data.find_first_not_of("abcdefghijklmnopqrstuvwxyz",6)==View::npos);
}

bool read_text(View data,std::vector<Node>& stack,Labels& labels) {
    if (stack.empty() || !token(stack.back().name) || !valid_text(data)) return false;
    auto& node=stack.back();
    if (data.size()==1 && static_cast<unsigned char>(data.front())<128) {
        node.visible=data.front()>' ';
        return true;
    }
    const auto chars=to_utf16(data);
    if (!chars) return false;
    const bool check=!labels.empty() && node.name=="mtext";
    const bool lower=check && std::ranges::any_of(stack,&Node::lower);
    for (const auto c:*chars) {
        if (!text::space(c) && !(c>=0x200b && c<=0x200f) && !(c>=0x2061 && c<=0x2064))
            node.visible=true;
        if (check && (lower || !han(c))) {
            const auto it=labels.find(c);
            if (it!=labels.end() && !--it->second) labels.erase(it);
        }
    }
    return true;
}

View word(View& input) {
    std::size_t n{};
    while (n<input.size() && input[n]>='a' && input[n]<='z') ++n;
    const auto result=input.substr(0,n);
    input.remove_prefix(n);
    return result;
}
bool fields(View rest) {
    constexpr View safe="abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +.#%_-";
    while (!rest.empty()) {
        if (rest.front()!=' ') return false;
        rest.remove_prefix(1);
        if (!field(word(rest),false) || !rest.starts_with("=\"")) return false;
        rest.remove_prefix(2);
        const auto end=rest.find('"');
        if (end==View::npos || rest.substr(0,end).find_first_not_of(safe)!=View::npos) return false;
        rest.remove_prefix(end+1);
    }
    return true;
}

// This recognizes only KaTeX's fixed, unformatted serialization. It is not
// used for untrusted clipboard HTML. XmlLite checks the assembled result.
bool valid_tree(View tree,Labels& labels,const RenderControl& control) {
    std::vector<Node> stack;
    std::size_t count{};
    while (!tree.empty()) {
        if (tree.front()!='<') {
            const auto end=tree.find('<');
            if (end==View::npos || !read_text(tree.substr(0,end),stack,labels)) return false;
            tree.remove_prefix(end);
            continue;
        }
        const auto end=tree.find('>');
        if (end==View::npos) return false;
        auto tag=tree.substr(1,end-1);
        tree.remove_prefix(end+1);
        if (tag.starts_with('/')) {
            if (stack.empty() || stack.back().name!=tag.substr(1)) return false;
            const auto node=stack.back();
            if (const auto n=arity(node.name);n && node.children!=n) return false;
            stack.pop_back();
            const bool visible=node.visible && node.name!="mphantom";
            if (stack.empty()) return tree.empty() && visible && labels.empty();
            if (stack.back().name=="mfrac" && !visible) return false;
            stack.back().visible|=visible;
            continue;
        }
        if (++count>budget::xml_nodes) text::reject(ConvertCode::LimitExceeded);
        if (count%256==0) control.check();
        const auto name=word(tag);
        const bool empty=tag.ends_with('/');
        if (empty) tag.remove_suffix(1);
        if (stack.size()>=budget::math_depth || (empty && name!="mspace") || !element(name) || !fields(tag)) return false;
        if (stack.empty()) {
            if (name!="mrow" && name!="mtable") return false;
        } else {
            auto& parent=stack.back();
            if (token(parent.name) || parent.name=="mspace") return false;
            ++parent.children;
        }
        if (!empty) stack.push_back(Node{name});
    }
    return false;
}
} // namespace

Equation validate(Text prepared,bool display,bool dual,View raw,
                  const std::vector<Diagnostic>& diagnostics,const RenderControl& control) {
    control.check();
    Labels labels;
    if (!collect(labels,prepared,diagnostics)) return std::unexpected(ConvertCode::ParseFailed);
    std::string before;
    if (dual && display) before+=R"(<span class="katex-display">)";
    before+=R"(<span class="katex">)";
    if (dual) before+=R"(<span class="katex-mathml">)";
    before+=math_start(display);
    before+="<semantics>";
    const auto after=R"(<annotation encoding="application/x-tex">)"+text::escape(text::utf8(prepared),true)+
                     "</annotation></semantics></math></span>";
    if (!raw.starts_with(before)) return std::unexpected(ConvertCode::InvalidStructure);
    raw.remove_prefix(before.size());
    FormulaResult out;
    if (dual) {
        const View close=display?"</span></span>":"</span>";
        if (!raw.ends_with(close)) return std::unexpected(ConvertCode::InvalidStructure);
        raw.remove_suffix(close.size());
        const auto at=raw.find(after);
        if (at==View::npos) return std::unexpected(ConvertCode::InvalidStructure);
        out.visual=raw.substr(at+after.size());
        raw=raw.substr(0,at);
    } else {
        if (!raw.ends_with(after)) return std::unexpected(ConvertCode::InvalidStructure);
        raw.remove_suffix(after.size());
    }
    if (!valid_tree(raw,labels,control)) return std::unexpected(ConvertCode::InvalidStructure);
    out.markup=math_start(display);
    out.markup+=raw;
    out.markup+="</math>";
    return out;
}
} // namespace texhop::math
