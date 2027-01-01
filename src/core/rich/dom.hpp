#pragma once
#include "core/text.hpp"
#include <algorithm>
#include <deque>

namespace texhop::rich {
using Text=std::wstring_view;
using View=std::string_view;

[[noreturn]] inline void fail() { text::reject(ConvertCode::UnsupportedRich); }
[[noreturn]] inline void mismatch() { text::reject(ConvertCode::SourceMismatch); }
[[noreturn]] inline void limit() { text::reject(ConvertCode::LimitExceeded); }
[[noreturn]] inline void conflict(std::size_t number,Conflict kind) {
    throw ConvertReason{ConvertCode::SourceMismatch,{},number,kind};
}

template<class T,class... Names>
constexpr bool one_of(const T& name,const Names&... names) { return ((name==names) || ...); }
constexpr bool blank(wchar_t c) { return c==0x200b || text::space(c); }
constexpr bool heading(View tag) { return tag.size()==2 && tag[0]=='h' && tag[1]>='1' && tag[1]<='6'; }

std::wstring folded(Text value);
std::wstring normalized(Text value);
bool valid_text(Text value);
std::wstring lower(Text value);
bool has_url(Text css);
bool whole_page(Text html);

struct Location {
    Utf16Range range;
    std::optional<Utf16Range> open,close;
    bool inside(Utf16Range selection) const {
        return range.begin>=selection.begin && range.end<=selection.end;
    }
    bool overlaps(Utf16Range selection) const {
        return range.end>selection.begin && range.begin<selection.end;
    }
};

enum class Namespace { Html, Math, Svg, Other };
struct Attribute {
    std::string name;
    std::string uri;
    std::wstring value;
    bool operator==(const Attribute&) const = default;
};
struct Node {
    std::string name; // Includes parse5 pseudo-nodes, such as #text.
    Namespace space{};
    std::wstring value;
    std::optional<Location> location;
    std::vector<Attribute> attributes;
    const Node* parent{};
    std::vector<const Node*> children;
    bool element() const { return !name.empty() && name.front()!='#'; }
    bool is_text() const { return name=="#text"; }
    bool meaningful() const { return element() || (is_text() && !text::trim(value).empty()); }
    const std::wstring* find(View key) const;
    Text attr(View key) const;
    bool has(View key) const { return find(key)!=nullptr; }
    bool classes(Text wanted) const;
    bool marked() const;
    bool math() const;
};

// Own all nodes and strings for one parse. Parent and child links borrow
// stable deque addresses and are never copied to the result.
struct Tree {
    std::deque<Node> nodes;
    Tree()=default;
    Tree(const Tree&)=delete;
    Tree& operator=(const Tree&)=delete;
    Tree(Tree&&)=default;
    const Node& root() const { return nodes.front(); }
};

struct Features { bool table{},objects{}; };
std::vector<const Node*> meaningful(const Node& node);
std::wstring visible_text(const Node& node);
bool blocked(View tag);
Features inspect(const Tree& tree,Utf16Range selection,const RenderControl& control);

class HtmlParser {
public:
    // Only original pages request source locations. Generated MathML and
    // visual fragments are parsed separately, without source coordinates.
    virtual Tree parse(Text html,std::optional<Utf16Range> selection={}) const=0;
    virtual std::wstring decode(Text encoded) const=0;
protected:
    ~HtmlParser()=default;
};
} // namespace texhop::rich
