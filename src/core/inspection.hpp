#pragma once
#include "core/selection.hpp"

namespace texhop::inspection {
// Sanitized profiles never contain user input.
// A finite set of categories and bounded counts can construct a new example.
enum class Layout { Plain, Paragraph, Bold, List, Table, Other };
enum class Structure { Delimiters, Attribute, MathML, KaTeX, Mixed };
struct Profile {
    bool html{};
    Structure structure{};
    Layout layout{};
    InputPath route{};
    std::size_t inlines{}, displays{}, preserved{}, literal{}, first{};
    std::optional<ConvertCode> issue;
    Conflict conflict{};
    bool published_candidate{};
    bool writer{},slides{};
    std::size_t native_count{},native_literal{},first_native{};
};
Profile profile(const SelectionInput& input, const Conversion& result,const Limits& limits={}) noexcept;
const char* stage(ConvertCode code) noexcept;
const char* label(ConvertCode code) noexcept;
std::string expectation(const Profile& profile);
// Additional information for the development-only read-only inspector.
struct Summary : Profile {
    std::size_t begin{}, end{};
    bool history{}, cloud{};
};
using Review = std::expected<Summary, ClipboardError>;
Review inspect(const Snapshot& snapshot,std::stop_token stop={},const Limits& limits={});
Review read_only(Clipboard& clipboard, std::uint32_t sequence);
std::string describe(const Review& result);
std::optional<Snapshot> synthesize(const Profile& summary,std::stop_token stop={});
} // namespace texhop::inspection
