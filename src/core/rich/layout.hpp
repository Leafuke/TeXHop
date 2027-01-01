#pragma once
#include "core/rich/style.hpp"
#include "core/document.hpp"

namespace texhop::rich {
class Layout {
    enum class Kind { Tag, TextRun, Break, Equation };
    struct Event {
        Kind kind;
        Style style;
        std::string value,attrs;
        std::size_t number{},weight{};
    };
    const Limits& limits;
    const RenderControl& control;
    std::vector<Event> events;
    std::size_t remaining;
    void add(Event event);
    void account(std::size_t bytes);
    Style base_style() const;
public:
    Document document;
    Layout(const Limits& caps,const RenderControl& policy,bool objects)
        :limits(caps),control(policy),remaining(caps.max_input_bytes) {
        document.has_objects=objects;
        document.path=InputPath::Rich;
    }
    bool after_break() const { return !events.empty() && events.back().kind==Kind::Break; }
    void line_break();
    void prose(Text value,const Style& style);
    void equation(Formula formula,const Style& style);
    void boundary(View tag,View attrs);
    Document emit();
};
} // namespace texhop::rich
