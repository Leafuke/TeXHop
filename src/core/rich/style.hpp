#pragma once
#include "core/rich/dom.hpp"
#include <map>

namespace texhop::rich {
class Css {
    std::map<std::wstring,std::wstring,std::less<>> items;
public:
    explicit Css(const Node& node);
    Text get(Text name,Text fallback={}) const;
    std::string spacing() const;
};

enum class Script { None, Sub, Sup };
Script script(const Node& node,const Css& css);
bool hidden(const Node& node,const Css& css);
struct Mark {
    std::string tag,attrs;
    bool operator==(const Mark&) const = default;
};
struct Style {
    Text link; // Borrows the corresponding attribute of the current tree.
    std::string fg,bg;
    double pixels{};
    const Node* cell{};
    std::size_t indent{};
    Script script{};
    bool heading{},code{},bold{},italic{},underline{},strike{},mark{};

    Style inherit(const Node& node,const Css& css) const;
    std::vector<Mark> wrappers(const Style& base) const;
};
} // namespace texhop::rich
