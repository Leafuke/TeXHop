#pragma once
#include "core/clipboard.hpp"
#include "core/converter.hpp"
#include "core/unicode.hpp"

namespace texhop {
// Owns the text, borrows the HTML from a live snapshot. The inspection tool
// and the real worker deliberately share this boundary.
struct SelectionInput {
    std::string text;
    std::optional<DecodedHtml> rich;
    Conversion convert(const Limits& limits = {}, std::stop_token stop = {},
                       const std::function<void()>& on_math = {}, ConversionTimes* times = nullptr) const noexcept {
        return Converter{}.convert(text, limits, stop, on_math, rich ? &*rich : nullptr, times);
    }
};
inline std::expected<SelectionInput, ClipboardError> prepare_selection(const Snapshot& snapshot) {
    SelectionInput input;
    if (snapshot.has_html()) {
        auto html = decode_cf_html(snapshot.html_backup);
        if (!html) return std::unexpected(ClipboardError::InvalidHtml);
        input.rich = *html;
    }
    auto text = to_utf8(snapshot.original);
    if (!text) return std::unexpected(ClipboardError::InvalidText);
    input.text = std::move(*text);
    return input;
}
} // namespace texhop
