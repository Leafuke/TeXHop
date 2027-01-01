#pragma once
#include "core/converter.hpp"
#include <vector>

namespace texhop::engine {
using Clock = std::chrono::steady_clock;
struct Context {
    std::stop_token stop;
    Clock::time_point expires;
    const std::function<void()>* on_math{};
    const DecodedHtml* rich{};
    ConversionTimes* times{};
    [[nodiscard]] std::optional<ConvertCode> interruption() const noexcept;
};
struct FormulaSource {
    std::size_t number;
    std::string literal;
};
struct Output {
    std::string html;
    std::size_t inline_count;
    std::size_t display_count;
    ConversionReport report{};
    std::vector<FormulaSource> sources{};
    std::string wps_html{};
    std::vector<FormulaOccurrence> occurrences{};
};

std::expected<Output, ConvertReason> render(std::string_view markdown, const Limits& limits,
                                            Context& control);
// B02 calls the native bridge with a small, fixed identity function from RCDATA.
bool check_bridge(std::string_view value) noexcept;
} // namespace texhop::engine
