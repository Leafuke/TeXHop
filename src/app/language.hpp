#pragma once
#include <array>
#include <filesystem>
#include <format>
#include <string>
#include <windows.h>

namespace texhop {
enum class Language { System, Chinese, English };
Language load_language(const std::filesystem::path& config) noexcept;
bool save_language(const std::filesystem::path& config, Language choice) noexcept;
constexpr Language resolve_language(Language choice, LANGID windows_language) noexcept {
    if (choice != Language::System) return choice;
    return PRIMARYLANGID(windows_language) == LANG_CHINESE ? Language::Chinese : Language::English;
}

// Only the UI thread selects the active catalog. The engine receives no locale.
inline thread_local Language language = Language::System;
inline thread_local Language active_language = resolve_language(language, GetUserDefaultUILanguage());
inline void select_language(Language choice) noexcept {
    language=choice;
    active_language=resolve_language(choice,GetUserDefaultUILanguage());
}
enum class Msg {
#define TEXHOP_STRING(key, zh, en) key,
#include "messages.inc"
#undef TEXHOP_STRING
};
struct Translation { const wchar_t* zh; const wchar_t* en; };
inline constexpr Translation translations[]{
#define TEXHOP_STRING(key, zh, en) {zh, en},
#include "messages.inc"
#undef TEXHOP_STRING
};
inline const wchar_t* tr(Msg key) noexcept {
    const auto& row=translations[static_cast<std::size_t>(key)];
    return active_language==Language::Chinese ? row.zh : row.en;
}
template<class... Args>
std::wstring message_text(Msg id, const Args&... args) {
    return std::vformat(tr(id),std::make_wformat_args(args...));
}
inline std::wstring quantity(std::size_t count, Msg one, Msg many) {
    return message_text(count==1 ? one : many, count);
}
} // namespace texhop
