#include "core/unicode.hpp"
#include <windows.h>
#include <climits>

namespace texhop {
bool valid_utf8(std::string_view input) noexcept {
    return input.empty() || (input.size() <= INT_MAX &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                            static_cast<int>(input.size()), nullptr, 0) > 0);
}

std::optional<std::wstring> to_utf16(std::string_view input) noexcept try {
    if (input.empty()) return std::wstring{};
    if (input.size() > INT_MAX) return std::nullopt;
    const auto convert = [&](wchar_t* dest, int size) {
        return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                                   static_cast<int>(input.size()), dest, size);
    };
    const int n = convert(nullptr, 0);
    if (!n) return std::nullopt;
    std::wstring result(n, L'\0');
    if (convert(result.data(), n) != n) return std::nullopt;
    return result;
} catch (...) { return std::nullopt; }

std::optional<std::string> to_utf8(std::wstring_view input) noexcept try {
    if (input.empty()) return std::string{};
    if (input.size() > INT_MAX) return std::nullopt;
    const auto convert = [&](char* dest, int size) {
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
                                   static_cast<int>(input.size()), dest, size, nullptr, nullptr);
    };
    const int n = convert(nullptr, 0);
    if (!n) return std::nullopt;
    std::string result(n, '\0');
    if (convert(result.data(), n) != n) return std::nullopt;
    return result;
} catch (...) { return std::nullopt; }
}
