#pragma once
#include "core/limits.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace texhop {

inline constexpr std::size_t max_cf_html_bytes = budget::output_bytes + (64u << 10);

enum class CodecError { InvalidHeader, InvalidRange, InvalidEncoding, TooLarge };
using CfHtmlBytes = std::vector<std::byte>;
using EncodedHtml = std::expected<CfHtmlBytes, CodecError>;

// Views borrow the caller's CF_HTML buffer, including when no context was supplied.
struct DecodedHtml {
    std::string_view context;
    std::string_view fragment;
    std::string_view selection;
};

enum class MathPresence { None, Present, Uncertain };

// The caller passes the converter's already validated UTF-8 fragment.
[[nodiscard]] EncodedHtml encode_cf_html(std::string_view fragment);
[[nodiscard]] std::expected<DecodedHtml, CodecError>
decode_cf_html(std::span<const std::byte> bytes) noexcept;
// A cheap hint only. Rich parsing confirms the element and any required math role.
[[nodiscard]] bool has_math_attribute(std::string_view html) noexcept;
[[nodiscard]] MathPresence selected_math(const DecodedHtml& html) noexcept;

} // namespace texhop
