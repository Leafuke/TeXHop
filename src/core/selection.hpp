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

    // Shared by the worker and replay. A code span or a different occurrence
    // of identical TeX must never replace an equation in a plain candidate.
    Conversion plain_candidate(const RenderedFragment& checked,Limits limits,std::stop_token stop={}) const noexcept {
        const auto mismatch=std::unexpected(ConvertReason{ConvertCode::SourceMismatch,{},{}});
        if (!rich || !checked.converted() || checked.report_.preserved || checked.occurrences_.empty())
            return mismatch;
        limits.compare_sources=true;
        auto plain=Converter{}.convert(text,limits,stop);
        if (!plain) return plain;
        if (plain->occurrences_!=checked.occurrences_) return mismatch;
        plain->occurrences_.clear();
        plain->report_.proof=checked.report_.proof;
        plain->report_.path=InputPath::Reflow;
        return plain;
    }
};

// Loss of private formats and confidence in the selected source are separate.
// An exact rich result can cover additional formats only for verified input.
inline FormatRisk publication_risk(const RenderedFragment& fragment,FormatRisk observed) noexcept {
    const auto& report=fragment.report();
    if (report.has_objects) return FormatRisk::Object;
    if (observed==FormatRisk::Additional && report.path==InputPath::Rich &&
        report.proof==SourceProof::Verified && fragment.converted()) return FormatRisk::None;
    return observed;
}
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
