#pragma once
#include "core/converter.hpp"
#include "core/unicode.hpp"
#include <cstdint>

namespace texhop {
using RenderClock=std::chrono::steady_clock;

// Borrowed for one conversion. Native work, the script host, validation and
// packaging share the same absolute deadline and cancellation token.
struct RenderControl {
    std::stop_token stop;
    RenderClock::time_point expires;
    const std::function<void()>* on_math{};
    const DecodedHtml* rich{};
    ConversionTimes* times{};
    [[nodiscard]] std::optional<ConvertCode> interruption() const noexcept {
        if (stop.stop_requested()) return ConvertCode::Cancelled;
        if (RenderClock::now()>=expires) return ConvertCode::LimitExceeded;
        return {};
    }
    void check() const {
        if (const auto reason=interruption()) throw ConvertReason{*reason,{},{}};
    }
    void found_math() const noexcept {
        try { if (on_math) (*on_math)(); }
        catch (...) {} // Progress reporting is not part of conversion.
    }
};

// CF_HTML uses UTF-8 bytes. parse5 indexes the original UTF-16 source before
// entity decoding and line ending normalization. Reject slices of a code point.
inline std::optional<Utf16Range> html_selection(const DecodedHtml& rich) noexcept {
    const auto first=reinterpret_cast<std::uintptr_t>(rich.selection.data())-
                     reinterpret_cast<std::uintptr_t>(rich.context.data());
    if (first>rich.context.size() || rich.selection.empty() ||
        rich.selection.size()>rich.context.size()-first) return {};
    const auto before=utf16_length(rich.context.substr(0,first));
    const auto length=utf16_length(rich.selection);
    if (!before || !length) return {};
    const auto begin=static_cast<std::size_t>(*before);
    return Utf16Range{begin,begin+static_cast<std::size_t>(*length)};
}

struct FormulaSource {
    std::size_t number;
    std::string literal;
};

// Data ownership ends at the conversion boundary. No script objects, clipboard
// handles or vendor types cross into the validator and Office writers.
struct RenderOutput {
    std::string html;
    std::size_t inline_count{},display_count{};
    ConversionReport report{};
    std::vector<FormulaSource> sources;
    std::string wps_html;
    std::vector<FormulaOccurrence> occurrences;
};
using RenderResult=std::expected<RenderOutput,ConvertReason>;
} // namespace texhop
