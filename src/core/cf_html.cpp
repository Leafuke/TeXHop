#include "core/cf_html.hpp"
#include "core/unicode.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>

namespace texhop {
namespace {

using View = std::string_view;
constexpr View header =
    "Version:1.0\r\n"
    "StartHTML:0000000000\r\n"
    "EndHTML:0000000000\r\n"
    "StartFragment:0000000000\r\n"
    "EndFragment:0000000000\r\n";
constexpr View prefix = "<html><head><meta charset=\"utf-8\"></head><body><!--StartFragment-->";
constexpr View suffix = "<!--EndFragment--></body></html>";

View trim(View text) noexcept {
    const auto first = text.find_first_not_of(" \t");
    if (first == View::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t") + 1 - first);
}

// The header is a small set of ASCII fields. SourceURL may be UTF-8 and is
// discarded at once. Stop at the declared boundary even for plain fragments
// whose first line looks like another header field.
struct Offsets {
    std::optional<std::size_t> start_html, end_html, start_fragment, end_fragment;
    std::optional<std::size_t> start_selection, end_selection;
    bool version{}, source{};

    bool field(View key, View value) noexcept {
        if (key == "Version" && !version) {
            version = true;
            return value == "0.9" || value == "1.0";
        }
        if (key == "SourceURL" && !source) {
            source = true;
            return true;
        }
        std::optional<std::size_t>* dest{};
        if (key == "StartHTML") dest = &start_html;
        else if (key == "EndHTML") dest = &end_html;
        else if (key == "StartFragment") dest = &start_fragment;
        else if (key == "EndFragment") dest = &end_fragment;
        else if (key == "StartSelection") dest = &start_selection;
        else if (key == "EndSelection") dest = &end_selection;
        if (!dest || dest->has_value() || value.empty()) return false;
        if (value == "-1" && (dest == &start_html || dest == &end_html)) {
            *dest = View::npos;
            return true;
        }
        std::size_t number{};
        const auto last = value.data() + value.size();
        const auto [next, ec] = std::from_chars(value.data(), last, number);
        if (ec != std::errc{} || next != last || number == View::npos) return false;
        *dest = number;
        return true;
    }
};

bool equal_ascii(View lhs, View rhs) noexcept {
    auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; };
    return std::equal(lhs.begin(), lhs.end(), rhs.begin(), rhs.end(),
                      [lower](char a, char b) { return lower(a) == lower(b); });
}

bool math_name(View name) noexcept {
    const auto colon = name.rfind(':');
    if (colon != View::npos) name.remove_prefix(colon + 1);
    return equal_ascii(name, "math") || equal_ascii(name, "omath") || equal_ascii(name, "omathpara");
}

bool void_tag(View name) noexcept {
    constexpr View names[]{"area", "base", "br", "col", "embed", "hr", "img", "input",
                           "link", "meta", "param", "source", "track", "wbr"};
    return std::ranges::any_of(names, [=](View tag) { return equal_ascii(tag, name); });
}

// Only a conservative lexical subset is needed. Respect attribute quotes and
// comment boundaries. Never build a DOM, evaluate markup or resolve URLs.
std::size_t tag_end(View text, std::size_t pos) noexcept {
    char quote{};
    for (; pos < text.size(); ++pos) {
        const char ch = text[pos];
        if (quote) {
            if (ch == quote) quote = 0;
        } else if (ch == '\'' || ch == '"') quote = ch;
        else if (ch == '>') return pos + 1;
        else if (ch == '<') break;
    }
    return View::npos;
}

} // namespace

EncodedHtml encode_cf_html(View fragment) {
    if (fragment.size() > budget::output_bytes) return std::unexpected(CodecError::TooLarge);
    if (fragment.empty() || fragment.contains('\0') || !valid_utf8(fragment))
        return std::unexpected(CodecError::InvalidEncoding);
    constexpr auto start = header.size() + prefix.size();
    const auto end = start + fragment.size();
    const auto total = end + suffix.size();
    CfHtmlBytes result(total + 1);
    std::memcpy(result.data(), header.data(), header.size());
    std::memcpy(result.data() + header.size(), prefix.data(), prefix.size());
    std::memcpy(result.data() + start, fragment.data(), fragment.size());
    std::memcpy(result.data() + end, suffix.data(), suffix.size());
    auto fill = [&](View key, std::size_t value) {
        auto pos = header.find(key) + key.size() + 10;
        while (value) {
            result[--pos] = static_cast<std::byte>('0' + value % 10);
            value /= 10;
        }
    };
    fill("StartHTML:", header.size());
    fill("EndHTML:", total);
    fill("StartFragment:", start);
    fill("EndFragment:", end);
    return result;
}

std::expected<DecodedHtml, CodecError> decode_cf_html(std::span<const std::byte> bytes) noexcept {
    if (bytes.empty()) return std::unexpected(CodecError::InvalidHeader);
    if (bytes.size() > max_cf_html_bytes) return std::unexpected(CodecError::TooLarge);
    View raw{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    // External CF_HTML is length-delimited. Accept an exact buffer and the
    // trailing zero bytes common in movable memory. Never parse past a NUL.
    if (const auto nul = raw.find('\0'); nul != View::npos) {
        if (raw.find_first_not_of('\0', nul) != View::npos)
            return std::unexpected(CodecError::InvalidEncoding);
        raw = raw.substr(0, nul);
    }
    if (!valid_utf8(raw)) return std::unexpected(CodecError::InvalidEncoding);
    Offsets fields;
    std::size_t cursor{};
    const View bounded = raw.substr(0, 64u << 10);
    while (cursor < bounded.size()) {
        const auto limit = std::min(fields.start_html.value_or(View::npos),
                                    fields.start_fragment.value_or(View::npos));
        if (cursor >= limit || raw[cursor] == '<') break;
        const auto eol = bounded.find_first_of("\r\n", cursor);
        if (eol == View::npos) return std::unexpected(CodecError::InvalidHeader);
        const auto line = bounded.substr(cursor, eol - cursor);
        const auto colon = line.find(':');
        if (colon == View::npos || !fields.field(line.substr(0, colon), trim(line.substr(colon + 1))))
            return std::unexpected(CodecError::InvalidHeader);
        cursor = eol + 1;
        if (bounded[eol] == '\r' && cursor < bounded.size() && bounded[cursor] == '\n' &&
            cursor != fields.start_html && cursor != fields.start_fragment) ++cursor;
    }
    if (!fields.version || !fields.start_html || !fields.end_html ||
        !fields.start_fragment || !fields.end_fragment ||
        (fields.start_html == View::npos) != (fields.end_html == View::npos) ||
        fields.start_selection.has_value() != fields.end_selection.has_value())
        return std::unexpected(CodecError::InvalidHeader);

    const auto fs = *fields.start_fragment, fe = *fields.end_fragment;
    const auto ss = fields.start_selection.value_or(fs), se = fields.end_selection.value_or(fe);
    const bool context = *fields.start_html != View::npos;
    const auto hs = context ? *fields.start_html : fs, he = context ? *fields.end_html : fe;
    if (!(cursor <= hs && hs <= fs && fs <= ss && ss <= se && se <= fe && fe <= he && he <= raw.size()))
        return std::unexpected(CodecError::InvalidRange);
    if (context && (cursor != hs || raw.find_first_not_of(" \r\n\t", he) != View::npos))
        return std::unexpected(CodecError::InvalidRange);
    if (!context && (cursor != fs || raw.find_first_not_of(" \r\n\t", fe) != View::npos)) {
        // Some producers keep the fragment comments even without HTML context.
        if (raw.substr(cursor, fs - cursor) != "<!--StartFragment-->" ||
            raw.substr(fe) != "<!--EndFragment-->") return std::unexpected(CodecError::InvalidRange);
    }
    for (auto offset : {hs, fs, ss, se, fe, he}) {
        if (offset < raw.size() && (static_cast<unsigned char>(raw[offset]) & 0xc0) == 0x80)
            return std::unexpected(CodecError::InvalidEncoding);
    }
    return DecodedHtml{raw.substr(hs, he - hs), raw.substr(fs, fe - fs), raw.substr(ss, se - ss)};
}

bool has_math_attribute(std::string_view html) noexcept {
    constexpr View names[]{"data-math-source","data-latex","data-tex"};
    // Each supported spelling starts with data-. Skip runs of non-attributes cheaply.
    for (std::size_t at=0;at+8<html.size();++at) {
        if ((html[at]!='d' && html[at]!='D') || html[at+4]!='-') continue;
        const auto rest=html.substr(at);
        for (auto name:names) {
            if (rest.size()>name.size() &&
                View("= \t\r\n\f").contains(rest[name.size()]) &&
                equal_ascii(rest.substr(0,name.size()),name)) return true;
        }
    }
    return false;
}

MathPresence selected_math(const DecodedHtml& html) noexcept {
    constexpr auto uncertain = MathPresence::Uncertain;
    const View text = html.context;
    const auto start = reinterpret_cast<std::uintptr_t>(html.selection.data()) -
                       reinterpret_cast<std::uintptr_t>(text.data());
    if (html.selection.empty() || start > text.size() || html.selection.size() > text.size() - start)
        return uncertain;
    const auto end = start + html.selection.size();
    struct Element { View name; std::size_t open; };
    std::array<Element, 256> stack{};
    std::size_t depth{};
    bool found{};
    for (std::size_t pos = text.find('<'); pos != View::npos; pos = text.find('<', pos)) {
        const auto tag = pos;
        const auto rest = text.substr(pos);
        const bool comment = rest.starts_with("<!--");
        if (comment) {
            const auto finish = text.find("-->", tag + 4);
            if (finish == View::npos) return uncertain;
            pos = finish + 3;
        } else {
            pos = tag_end(text, tag + 1);
            if (pos == View::npos) return uncertain;
        }
        if ((tag < start && start < pos) || (tag < end && end < pos)) return uncertain;
        if (comment) {
            if (tag < end && start < pos && rest.starts_with("<!--[")) return uncertain;
            continue;
        }
        if (equal_ascii(rest.substr(0, 9), "<!doctype")) continue;
        View body = text.substr(tag + 1, pos - tag - 2);
        const bool ending = body.starts_with('/');
        if (ending) body.remove_prefix(1);
        const auto name = body.substr(0, body.find_first_of("/ \n\r\t\f"));
        if (name.empty() || name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:_-.") != View::npos)
            return uncertain;
        // Raw-text containers require an HTML tokenizer. Never scan their
        // contents as normal tags and accidentally treat a string as MathML.
        if (equal_ascii(name, "script") || equal_ascii(name, "style") ||
            equal_ascii(name, "textarea") || equal_ascii(name, "title") ||
            equal_ascii(name, "xmp") || equal_ascii(name, "plaintext")) return uncertain;
        std::size_t open = tag;
        if (ending) {
            if (depth == 0 || !equal_ascii(stack[depth - 1].name, name) || trim(body) != name)
                return uncertain;
            open = stack[--depth].open;
        } else if (!body.ends_with('/') && !void_tag(name)) {
            if (depth == stack.size()) return uncertain;
            stack[depth++] = {name, tag};
            continue;
        }
        if (math_name(name) && open < end && start < pos) {
            if (start > open || end < pos) return uncertain;
            found = true;
        }
    }
    if (depth) return uncertain;
    return found ? MathPresence::Present : MathPresence::None;
}

} // namespace texhop
