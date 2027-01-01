#pragma once
#include "core/cf_html.hpp"
#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace texhop {
struct Limits {
    bool enable_single_dollar = true;
    std::size_t max_input_bytes = budget::input_bytes;
    std::size_t max_output_bytes = budget::output_bytes;
    std::size_t max_formulas = budget::formula_count;
    std::size_t max_formula_bytes = budget::formula_bytes;
    std::size_t max_js_heap_bytes = 32u << 20;
    std::size_t max_js_stack_bytes = 1u << 20;
    std::chrono::milliseconds conversion_timeout=budget::conversion;
    bool wps{}, wpp{};
    bool compare_sources{}; // Only retain anchors while evaluating a plain candidate.
    bool native_math() const noexcept {return wps || wpp;}
};
enum class ConvertCode {
    NoMath, InvalidInput, AmbiguousTable, UnclosedDelimiter, ParseFailed,
    ForbiddenCommand, InvalidStructure, LimitExceeded, Cancelled, EngineError,
    AlreadyStructured, SourceMismatch, UnsupportedRich, WpsUnsupported
};
enum class Conflict { None, Sign, Exponent, Subscript, Value };
struct ConvertReason {
    ConvertCode code;
    std::optional<std::size_t> input_byte;
    std::optional<std::size_t> formula_number;
    Conflict conflict{};
};

enum class InputPath { Markdown, Rich, Reflow };
// A contradiction is a conversion error. UnicodeOnly is reserved for a
// complete, conflict-free comparison with unresolved layout boundaries.
enum class SourceProof { Verified, UnicodeOnly };
struct ConversionReport {
    std::size_t preserved{}, literal{}; // Existing MathML and unrenderable source, respectively.
    InputPath path{InputPath::Markdown};
    std::optional<ConvertReason> first_issue{};
    bool has_objects{}; // The HTML selection contains non-text content.
    std::size_t wps_count{}, wps_literal{}, first_wps_issue{}; // WPS-only fallback excludes common literals.
    SourceProof proof{};
};
struct Utf16Range {
    std::size_t begin{},end{}; // Half-open, never a UTF-8 byte offset.
    bool operator==(const Utf16Range&) const = default;
};
struct FormulaOccurrence {
    Utf16Range range;
    bool display{},literal{};
    std::string tex;
    bool operator==(const FormulaOccurrence&) const = default;
};
class RenderedFragment {
    friend class Converter;
    friend struct SelectionInput;
    std::string html_;
    std::string wps_, wpp_;
    std::size_t inline_count_;
    std::size_t display_count_;
    ConversionReport report_;
    std::vector<FormulaOccurrence> occurrences_; // Task-local only, never part of a UI report.
    RenderedFragment(std::string, std::size_t, std::size_t, ConversionReport,std::string,std::string,
                     std::vector<FormulaOccurrence>);
public:
    std::string_view html() const noexcept;
    std::string_view wps() const noexcept {return wps_;}
    std::string_view wpp() const noexcept {return wpp_;}
    const ConversionReport& report() const noexcept { return report_; }
    std::size_t converted() const noexcept { return inline_count_ + display_count_ - report_.preserved; }
    std::size_t inline_count() const noexcept;
    std::size_t display_count() const noexcept;
};

using Conversion = std::expected<RenderedFragment, ConvertReason>;
// Durations only. Flags distinguish a skipped phase from a sub-microsecond phase.
struct ConversionTimes {
    std::chrono::steady_clock::duration load{}, render{}, validation{};
    bool loading{}, rendering{}, checking{}, packaging{};
};
class Converter {
public:
    [[nodiscard]] Conversion convert(std::string_view markdown, const Limits& limits = {},
                                      std::stop_token stop = {},
                                      const std::function<void()>& on_math = {},
                                      const DecodedHtml* rich = nullptr, ConversionTimes* times = nullptr) const noexcept;
};
} // namespace texhop
