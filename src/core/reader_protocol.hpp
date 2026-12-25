#pragma once
#include "core/clipboard.hpp"
#include <limits>

namespace texhop::reader {
// Fixed-width fields only. One request in flight, two auto-reset events.
// Pages are anonymous and inherited only by the matching reader process.
constexpr std::uint32_t version=2;
constexpr std::size_t max_text=1u<<20, max_names=256;
constexpr std::size_t capacity=(10u<<20);
struct RequestHeader {
    std::uint64_t job, generation, attempt;
    std::uint32_t seq, mode, scope, names, timeout_ms;
    std::uint32_t wps{};
};
struct Response {
    std::uint64_t job, generation, attempt, owner;
    std::uint32_t seq, status, text_units, html_bytes, flags, format_mask;
    wchar_t source[256];
};
struct Channel {
    std::uint32_t protocol, parent_pid;
    std::uint64_t generation;
    wchar_t desktop[512];
    RequestHeader request;
    wchar_t names[max_names][256];
    Response reply;
    std::byte payload[capacity];
};
static_assert(std::is_trivially_copyable_v<Channel>);
inline bool valid(const RequestHeader& h) {
    return h.seq && h.job && h.generation && h.attempt && h.wps<=1 &&
        h.mode<=unsigned(Mode::Auto) && h.scope<=unsigned(SourcePolicy::Scope::Include) &&
        h.names<=max_names && h.timeout_ms>0 && h.timeout_ms<=2000;
}
inline bool valid(const Response& r,const RequestHeader& h) {
    if (r.job!=h.job || r.generation!=h.generation || r.attempt!=h.attempt ||
        r.status>unsigned(ClipboardError::Superseded) || (r.flags>>2)>unsigned(FormatRisk::Object) || r.source[255]) return false;
    if (r.status) return !r.text_units && !r.html_bytes && !r.flags;
    return r.seq && r.format_mask && r.text_units<=max_text && r.html_bytes<=max_cf_html_bytes &&
        r.text_units*sizeof(wchar_t)+r.html_bytes<=capacity;
}
}
