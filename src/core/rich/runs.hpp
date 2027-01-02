#pragma once
#include "core/rich/layout.hpp"
#include "core/rich/selection.hpp"

namespace texhop::rich {
// Accumulate a continuous text run across formatting spans. Split it by
// formula boundaries once, then restore the original styles on prose only.
class Runs {
    struct Segment {
        std::size_t end; // Exclusive UTF-16 offset, stable across buffer growth.
        Style style;
        bool br;
    };
    const Selection& input;
    Correspondence& seen;
    Layout& output;
    TableText* tabs;
    std::vector<Segment> pending;
    std::wstring buffer;

public:
    Runs(const Selection& options,Correspondence& match,Layout& layout,TableText* table)
        :input(options),seen(match),output(layout),tabs(table) {}
    void push(Text value,const Style& style,bool br=false);
    void flush(bool joined=false);
};
} // namespace texhop::rich
