#pragma once
#include "core/render_model.hpp"
#include <utility>

namespace texhop::text {
// Use the same whitespace and line breaks as the JS parsers, independently
// of the current Windows locale. U+200B isn't whitespace in ECMAScript.
constexpr bool space(wchar_t c) noexcept {
    return (c>=9 && c<=13) || c==32 || c==0xa0 || c==0x1680 ||
        (c>=0x2000 && c<=0x200a) || c==0x2028 || c==0x2029 || c==0x202f ||
        c==0x205f || c==0x3000 || c==0xfeff;
}
constexpr std::wstring_view trim(std::wstring_view value) noexcept {
    while (!value.empty() && space(value.front())) value.remove_prefix(1);
    while (!value.empty() && space(value.back())) value.remove_suffix(1);
    return value;
}
constexpr bool alpha(wchar_t c) noexcept {
    return (c>=L'A' && c<=L'Z') || (c>=L'a' && c<=L'z');
}
constexpr bool digit(wchar_t c) noexcept { return c>=L'0' && c<=L'9'; }

[[noreturn]] inline void reject(ConvertCode code) { throw ConvertReason{code,{},{}}; }

inline std::wstring wide(std::string_view value) {
    auto result=to_utf16(value);
    if (!result) reject(ConvertCode::InvalidInput);
    return std::move(*result);
}
inline std::string utf8(std::wstring_view value) {
    auto result=to_utf8(value);
    if (!result) reject(ConvertCode::InvalidInput);
    return std::move(*result);
}
inline std::wstring normalize_lines(std::wstring_view value) {
    std::wstring out;
    out.reserve(value.size());
    for (std::size_t i=0;i<value.size();++i) {
        if (value[i]!=L'\r') out+=value[i];
        else {
            out+=L'\n';
            if (i+1<value.size() && value[i+1]==L'\n') ++i;
        }
    }
    return out;
}

// Only KaTeX annotations encode apostrophes. Text in the document uses
// markdown-it's four escapes, including the double quote.
inline std::string escape(std::string_view text,bool annotation=false) {
    std::string out;
    out.reserve(text.size());
    for (char c:text) {
        switch (c) {
        case '&': out+="&amp;"; break;
        case '<': out+="&lt;"; break;
        case '>': out+="&gt;"; break;
        case '"': out+="&quot;"; break;
        case '\'': if (annotation) out+="&#x27;"; else out+=c; break;
        default: out+=c;
        }
    }
    return out;
}
} // namespace texhop::text
