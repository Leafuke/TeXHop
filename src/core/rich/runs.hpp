#pragma once
#include "core/rich/layout.hpp"
#include "core/rich/selection.hpp"

namespace texhop::rich {
struct Segment {
    std::wstring value;
    Style style;
    bool br{};
};

// Accumulate a continuous text run across formatting spans. Split it by
// formula boundaries once, then restore the original styles on prose only.
class Runs {
    const Selection& input;
    Correspondence& seen;
    Layout& output;
    TableText* tabs;
    std::vector<Segment> pending;
    std::size_t units{};

public:
    Runs(const Selection& options,Correspondence& match,Layout& layout,TableText* table)
        :input(options),seen(match),output(layout),tabs(table) {}
    void push(std::wstring value,const Style& style,bool br=false);
    void flush(bool joined=false);
    void aligned(std::vector<Segment> segments);
};
} // namespace texhop::rich
