#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace texhop {
// Explicit lengths. No substitution or newline normalisation, including embedded NULs.
// Length queries validate the input without allocating the converted string.
std::optional<int> utf16_length(std::string_view input) noexcept;
std::optional<int> utf8_length(std::wstring_view input) noexcept;
std::optional<std::wstring> to_utf16(std::string_view input) noexcept;
std::optional<std::string> to_utf8(std::wstring_view input) noexcept;
bool valid_utf8(std::string_view input) noexcept;
}
