#pragma once
#include "core/document.hpp"
#include "core/rich/dom.hpp"

namespace texhop::rich {
struct Source {
    std::wstring tex;
    std::optional<bool> display; // Present only when explicit delimiters exist.
};
Source unpack(Text value);

struct Atom {
    Formula formula;
    std::optional<bool> mode;
    bool block_element{};
    std::optional<std::wstring> visible;
};
Atom read_atom(const Node& node,const Limits& limits);
bool structural(View tag);
Visual visual_data(const Node& root);
std::wstring visual_shape(Text value);
std::wstring markup_shape(View html,const HtmlParser& parser);
std::wstring unicode_projection(Text shape);
void verify_formula(const HtmlParser& parser,std::size_t number,const Formula& formula,View markup,
                    const math::FormulaResult* expected);
} // namespace texhop::rich
