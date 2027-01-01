#pragma once
#include "core/clipboard.hpp"
#include <limits>

namespace texhop::reader {
// Fixed-width fields only. One request in flight, two auto-reset events.
// Pages are anonymous and inherited only by the matching reader process.
constexpr std::uint32_t version=4;
constexpr std::size_t max_text=budget::input_bytes;
constexpr std::size_t capacity=budget::snapshot_bytes;
struct RequestHeader {
    std::uint64_t job, generation, attempt;
    std::uint32_t seq, mode, scope, names, timeout_ms;
    std::uint32_t wps{}, collect{};
};
struct Response {
    std::uint64_t job, generation, attempt, owner;
    std::uint32_t seq, status, text_units, html_bytes, flags, format_mask;
    wchar_t source[max_app_units+1];
    std::uint32_t detail{}, skipped{}, no_text{}, format_units{}, incomplete{}, dedicated{};
    std::uint32_t capture_allowed{};
};
struct Channel {
    std::uint32_t protocol, parent_pid;
    std::uint64_t generation;
    wchar_t desktop[512];
    RequestHeader request;
    wchar_t names[max_source_apps][max_app_units+1];
    Response reply;
    wchar_t formats[max_format_units];
    std::byte payload[capacity];
};
static_assert(std::is_trivially_copyable_v<Channel>);
inline bool valid(const RequestHeader& h) {
    return h.seq && h.job && h.generation && h.attempt && h.wps<=1 && h.collect<=1 &&
        h.mode<=unsigned(Mode::Auto) && h.scope<=unsigned(SourcePolicy::Scope::Include) &&
        h.names<=max_source_apps && h.timeout_ms>0 && h.timeout_ms<=budget::read.count();
}
inline bool valid(const Response& r,const RequestHeader& h) {
    if (r.job!=h.job || r.generation!=h.generation || r.attempt!=h.attempt ||
        r.status>unsigned(ClipboardError::Superseded) || (r.flags>>2)>unsigned(FormatRisk::Object) ||
        r.source[max_app_units]) return false;
    if (r.detail>unsigned(ReadDetail::Internal) || r.no_text>1 || r.incomplete>1 || r.dedicated>1 ||
        r.format_units>max_format_units) return false;
    if (r.capture_allowed>1 || (r.capture_allowed && (r.status || !h.collect || !r.owner || !valid_app(r.source))))
        return false;
    if (!r.capture_allowed) {
        if (r.skipped || r.no_text || r.format_units || r.incomplete || r.dedicated) return false;
    }
    if (r.status) return !r.text_units && !r.html_bytes && !r.flags && !r.source[0];
    if (r.dedicated && r.skipped!=unsigned(ClipboardError::AlreadyStructured)) return false;
    if (r.detail || (r.no_text && (r.text_units || !r.html_bytes || !r.skipped))) return false;
    if (r.skipped && r.skipped!=unsigned(ClipboardError::NoMath) &&
        r.skipped!=unsigned(ClipboardError::AlreadyStructured) && r.skipped!=unsigned(ClipboardError::InvalidHtml) &&
        r.skipped!=unsigned(ClipboardError::MissingText) && r.skipped!=unsigned(ClipboardError::Unsupported)) return false;
    return r.seq && r.format_mask && r.text_units<=max_text && r.html_bytes<=max_cf_html_bytes &&
        r.text_units*sizeof(wchar_t)+r.html_bytes<=capacity;
}
}
