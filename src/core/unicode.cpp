#include "core/unicode.hpp"
#include <windows.h>
#include <climits>

namespace texhop {
std::optional<int> utf16_length(std::string_view input) noexcept {
    if (input.empty()) return 0;
    if (input.size() > INT_MAX) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                                      static_cast<int>(input.size()), nullptr, 0);
    if (!n) return {};
    return n;
}

bool valid_utf8(std::string_view input) noexcept {
    return utf16_length(input).has_value();
}

std::optional<int> utf8_length(std::wstring_view input) noexcept {
    if (input.empty()) return 0;
    if (input.size() > INT_MAX) return {};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
                                     static_cast<int>(input.size()), nullptr, 0, nullptr, nullptr);
    if (!n) return {};
    return n;
}

std::optional<std::wstring> to_utf16(std::string_view input) noexcept try {
    if (input.empty()) return std::wstring{};
    const auto n = utf16_length(input);
    if (!n) return std::nullopt;
    std::wstring result(*n, L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            static_cast<int>(input.size()), result.data(), *n) != *n) return {};
    return result;
} catch (...) { return std::nullopt; }

std::optional<std::string> to_utf8(std::wstring_view input) noexcept try {
    if (input.empty()) return std::string{};
    const auto n = utf8_length(input);
    if (!n) return std::nullopt;
    std::string result(*n, '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
                            static_cast<int>(input.size()), result.data(), *n, nullptr, nullptr) != *n) return {};
    return result;
} catch (...) { return std::nullopt; }
}
