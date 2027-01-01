#pragma once
#include <algorithm>
#include <array>
#include <string_view>

namespace texhop::math {
inline constexpr std::string_view ns="http://www.w3.org/1998/Math/MathML";
inline constexpr std::string_view math_start(bool display) {
    return display ? R"(<math xmlns="http://www.w3.org/1998/Math/MathML" display="block">)"
                   : R"(<math xmlns="http://www.w3.org/1998/Math/MathML">)";
}
constexpr bool token(std::string_view name) {
    return name=="mi" || name=="mn" || name=="mo" || name=="mtext";
}
constexpr unsigned arity(std::string_view name) {
    if (name=="mfrac" || name=="mroot" || name=="mover" || name=="munder" ||
        name=="msup" || name=="msub") return 2;
    if (name=="msubsup" || name=="munderover") return 3;
    return 0;
}
constexpr bool element(std::string_view name) {
    constexpr auto containers=std::to_array<std::string_view>({
        "mrow","mstyle","mphantom","mpadded","menclose","msqrt","mtable","mtr","mtd","mspace"
    });
    return token(name) || arity(name) || std::ranges::contains(containers,name);
}

// Clipboard MathML supports a few more attributes than the pinned renderer.
// Both routes are checked independently again by XmlLite after assembly.
constexpr bool field(std::string_view name,bool clipboard) {
    constexpr auto standard=std::to_array<std::string_view>({
        "mathvariant","mathcolor","mathbackground","mathsize","displaystyle","scriptlevel",
        "notation","linethickness","fence","separator","stretchy","largeop","accent",
        "accentunder","lspace","rspace","minsize","maxsize","width","height","depth",
        "voffset","columnalign","columnspacing","columnlines","rowspacing","rowlines","linebreak"
    });
    constexpr auto extra=std::to_array<std::string_view>({
        "rowalign","form","symmetric","movablelimits","align","columnspan","rowspan"
    });
    return std::ranges::contains(standard,name) || (clipboard && std::ranges::contains(extra,name));
}
} // namespace texhop::math
