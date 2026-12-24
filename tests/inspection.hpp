#pragma once
#include "core/selection.hpp"

namespace texhop::qa {
// There is intentionally no path from an input string to the exporter.
// A finite set of categories and bounded counts can construct a new example.
enum class Layout { Plain, Paragraph, Bold, List, Table, Other };
struct Summary {
    bool html{};
    std::size_t begin{}, end{}; // UTF-8 offsets within the HTML context
    bool history{}, cloud{};
    Layout layout{};
    InputPath route{};
    std::size_t inlines{}, displays{}, preserved{}, literal{}, first{};
    std::optional<ConvertCode> issue;
    Conflict conflict{};
    bool published_candidate{};
};
using Review = std::expected<Summary, ClipboardError>;
Review inspect(const Snapshot& snapshot);
Review read_only(Clipboard& clipboard, std::uint32_t sequence);
std::string describe(const Review& result);
std::optional<Snapshot> synthesize(const Summary& summary);
} // namespace texhop::qa
