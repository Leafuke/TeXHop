#pragma once
#include "core/render_model.hpp"

namespace texhop::markdown {
using Text=std::wstring_view;

// markdown-it strips containers, normalizes CRLF and unescapes cell pipes.
// Record one owner at a time and keep only raw positions after it is consumed.
struct Owner {
    enum class Kind { Inline, Cell, Block };
    Kind kind{};
    std::size_t line{},column{};
    std::wstring content;
};
struct Position {
    std::size_t begin{};
    std::optional<Utf16Range> range;
};
class SourceMap {
    Text source;
    const Limits& limits;
    bool crlf,ranges{},complete{};
    std::vector<std::uint32_t> starts{0};
    Owner owner;
    std::size_t row{},left{},right{},padding{},cell_index{},cell_offset{};
    std::optional<std::size_t> offset;
    std::vector<Position> positions;

    std::size_t line_start(std::size_t line);
    std::size_t locate(std::size_t index);
    std::optional<Utf16Range> span(std::size_t begin,Text literal,bool display) const;
    std::size_t byte(std::size_t index) const;
public:
    SourceMap(Text value,const Limits& caps):source(value),limits(caps),crlf(value.contains(L"\r\n")) {}
    void reset(bool need_ranges);
    void enter(Owner next);
    void record(std::size_t index,std::optional<Text> content,Text literal,bool display);
    [[noreturn]] void ambiguous(std::size_t line);
    void release_owner() { owner={}; }
    std::size_t count() const noexcept { return positions.size(); }
    Position at(std::size_t number) const;
    std::size_t input_byte(std::size_t number) const { return byte(at(number).begin); }
};
} // namespace texhop::markdown
