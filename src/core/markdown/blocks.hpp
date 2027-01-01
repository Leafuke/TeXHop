#pragma once
#include "core/markdown/syntax.hpp"

namespace texhop::markdown {
enum class Continuation { Stop, Next, Complete };
Continuation extend(Text row,Text closing,std::size_t& depth,const RenderControl& control);
std::optional<std::size_t> block_end(Text raw,Text closing,const RenderControl& control);
std::optional<std::size_t> columns(Text separator,bool valid);

struct Cell {
    Text raw; // Borrows the original, intact row.
    std::size_t column;
    std::wstring expected;
};
// A null result means that GFM would silently truncate the original row.
std::optional<std::vector<Cell>> cells(Text row,std::size_t column,std::size_t width,const RenderControl& control);
} // namespace texhop::markdown
