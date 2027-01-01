#pragma once
#include "core/rich/match.hpp"

namespace texhop::rich {
// Delimiter locations on a single run of HTML text. The run must never go
// through a Markdown block parser, which would change lists and code.
struct Delimited {
    Utf16Range range;
    unsigned width;
    bool display;
};
struct Scan {
    std::vector<Delimited> items;
    std::optional<ConvertCode> failure;
};
class Markdown {
public:
    virtual Document parse(bool ranges) const=0;
    virtual Scan delimiters(Text run) const=0;
protected:
    ~Markdown()=default;
};

struct Selection {
    Text source,html;
    Utf16Range range;
    const Limits& limits;
    const RenderControl& control;
    const HtmlParser& parser;
    const Markdown& markdown;
};
struct Page {
    const Selection& input;
    const Node& root;
    Features features;
};

bool same_formulas(const Document& expected,const Document& actual);
Document match_selection(const Page& page,Text value,const std::vector<Edge>* grid=nullptr);
Document read_selection(const Selection& input);
} // namespace texhop::rich
