#pragma once
#include "core/rich/equation.hpp"
#include <span>

namespace texhop::rich {
enum class EdgeKind { None, Math, MathEnd, Table, TableEnd, Row, RowEnd, Cell, CellEnd };
struct Edge { EdgeKind kind; std::size_t pos; };
EdgeKind table_edge(View tag);
using Breaks=std::span<const std::size_t>;

// Advance only at the current position. The folded cursor is for visible
// correspondence, the original cursor for exact slices and diagnostics.
struct Gap {
    std::size_t begin=Text::npos,end{},line=Text::npos,tab=Text::npos;
    bool one_break{};
};
class Correspondence {
    Text source;
    std::wstring input;
    const std::vector<Edge>* grid;
    const Limits& limits;
    const HtmlParser& parser;
    std::size_t edge{},pos{},raw{},mapped{};
    Gap cached;

    enum class Spelling { Delimited, Source, Visible };
    struct Match { std::size_t length{}; Spelling spelling{}; };
    Match longest_match(Atom& atom);
    void confirm(Atom& atom,std::size_t indent,Breaks breaks,bool joined,Utf16Range range,Spelling spelling);
public:
    bool can_reflow=true,unverified{};
    Correspondence(Text value,const std::vector<Edge>* marks,const Limits& caps,const HtmlParser& html)
        :source(value),input(folded(value)),grid(marks),limits(caps),parser(html) {}
    Text original() const { return source; }
    std::size_t position() const { return pos; }
    wchar_t next() const { return pos<input.size()?input[pos]:0; }
    std::size_t offset(std::size_t to);
    const Gap& gap(std::size_t position);
    void match(Text value);
    void boundary(EdgeKind mark);
    void finish() const;
    Text bullet(const Node& item,std::optional<unsigned> number);
    std::size_t list_indent(Text marker,View parent);
    void formula(Atom& atom,std::size_t indent,Breaks breaks={},bool joined=false);
};

struct Span { unsigned rows=1,columns=1; };
class TableText {
    struct Separator { wchar_t value; std::size_t position; };
    Correspondence& seen;
    unsigned depth{},columns{};
    std::optional<std::size_t> last_tab;
    std::size_t start{},initial{};
    bool row{},cell{},complex{},uncertain{};
    std::vector<Separator> edges;
    void check(const Gap& trailing);
public:
    explicit TableText(Correspondence& match):seen(match) {}
    void boundary(View tag,Span span={},std::optional<std::size_t> cursor={});
};
} // namespace texhop::rich
