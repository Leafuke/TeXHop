#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace texhop {
// Task-local observations of a rendered copy, never serialized to HTML,
// diagnostic reports or UI messages. Preorder and child counts retain shape.
struct Drawing {
    std::string tag;
    std::vector<std::tuple<std::string,std::string,std::wstring>> attributes;
    std::size_t children{};
    bool operator==(const Drawing&) const = default;
};
struct Visual {
    enum class Event { Span, Text, End };
    std::wstring text;
    std::optional<std::wstring> script_shape;
    std::vector<std::pair<Event,std::wstring>> frame;
    std::vector<Drawing> drawings;
};
struct FormulaEvidence {
    bool has_source{},scripted{};
    std::wstring flat,annotation,visible_shape;
    std::optional<std::wstring> native_shape;
    std::optional<Visual> visual;
};
} // namespace texhop
