#include "core/format_policy.hpp"
#include "core/unicode.hpp"

#include <windows.h>
#include <algorithm>
#include <cstring>
#include <utility>

namespace texhop {
namespace {
using enum ClipboardError;
using Format = ClipboardFormat;
using Block = std::unique_ptr<ClipboardBlock>;
using Capture = std::expected<Snapshot, ClipboardError>;

constexpr std::size_t max_input = 1u << 20;
// UTF-16 can require two bytes per ASCII input byte. Leave room for the
// terminator and allocator padding, and bound the combined raw backup.
constexpr std::size_t max_text = 2 * max_input + 32;
constexpr std::size_t max_backup = 10u << 20;
static_assert(sizeof(wchar_t) == 2);

ClipboardError status(const Request& request) noexcept {
    if (request.stop.stop_requested()) return Cancelled;
    if (request.deadline && std::chrono::steady_clock::now() >= *request.deadline) return Expired;
    return request.request_seq ? None : Stale;
}

void filtered_source(const Request& request,std::wstring_view source) noexcept {
    if (!request.read_detail) return;
    *request.read_detail=source.empty() ? ReadDetail::SourceUnknown :
        request.sources && request.sources->scope==SourcePolicy::Scope::Exclude ?
            ReadDetail::Excluded : ReadDetail::NotListed;
}

ClipboardError inspect(const Snapshot& snapshot,bool wps) noexcept {
    if (snapshot.has_html()) {
        auto html = decode_cf_html(snapshot.html_backup);
        if (!html) return InvalidHtml;
        // Avoid an engine startup for ordinary pages. A positive hint only
        // schedules parsing. Selection, pairing and safety are checked there.
        const auto selection = html->selection;
        if (selection.find_first_of("$\\") != selection.npos || selection.contains("&#") ||
            has_math_attribute(selection) || selection.contains("&dollar;") || selection.contains("&bsol;") ||
            selection.contains("application/x-tex")) return None;
        switch (selected_math(*html)) {
        case MathPresence::Uncertain: return InvalidHtml;
        case MathPresence::Present: return wps ? None : AlreadyStructured;
        case MathPresence::None: break;
        }
    }
    const std::wstring_view text = snapshot.original;
    if (!text.contains(L'$') && !text.contains(L"\\[") && !text.contains(L"\\(")) return NoMath;
    return None;
}

bool requested(ClipboardPort& port, Format format) {
    auto bytes = port.copy(format, sizeof(std::uint32_t));
    if (!bytes || bytes->size() != sizeof(std::uint32_t)) return false;
    std::uint32_t value{};
    std::memcpy(&value, bytes->data(), sizeof(value));
    return value == 1;
}

// Delayed rendering can change the sequence within this same open session.
// It must not silently change the set of formats we screened and backed up.
ClipboardError recheck(ClipboardPort& port, const ClipboardFormats& original, Mode mode) noexcept {
    auto current = port.formats();
    if (!current) return current.error();
    if (auto reason = preflight(*current, mode); reason != None) return reason;
    return *current == original ? None : Stale;
}

// Always end the open session, including on allocation failure. Keep analysis
// and UTF-8 conversion out of it: delayed rendering can itself change sequence.
Capture capture(ClipboardPort& port, const Request& request, std::uint32_t last_write) {
    if (port.sequence() != request.request_seq) return std::unexpected(Stale);
    if (request.request_seq == last_write && port.own_window()) return std::unexpected(OwnWrite);
    const auto owner=port.owner_id();
    std::wstring source;
    const auto identify=[&] {
        try { source=port.source_name(); } catch (...) { source.clear(); }
        if (!owner || !valid_app(source)) source.clear();
    };
    const bool filtered=request.mode==Mode::Auto || request.mode==Mode::Once;
    if (filtered || request.collect) identify();
    const bool allowed=!source.empty() && (!request.sources || request.sources->allows(source));
    if (filtered && !allowed) {
        filtered_source(request,source);
        return std::unexpected(SourceDenied);
    }
    // A manual command permits ordinary conversion. It grants no additional
    // inspection or retention rights for an excluded or unknown source.
    const bool collect=request.collect && allowed && request.mode!=Mode::Restore;
    auto formats = port.formats();
    if (!formats) return std::unexpected(formats.error());
    const auto eligibility=preflight(*formats,request.mode);
    const bool diagnostic_only=collect && !formats->marker && !formats->files &&
        (formats->html || formats->text) && (eligibility==AlreadyStructured ||
        (!formats->text && (eligibility==MissingText || eligibility==Unsupported)));
    if (eligibility!=None && !diagnostic_only) {
        if (request.collect && !allowed && eligibility!=Protected) filtered_source(request,source);
        return std::unexpected(eligibility);
    }
    // Even a diagnostic-only read must pass every privacy flag and delayed-format recheck.
    const auto verify=[&] {
        if (!diagnostic_only) return recheck(port,*formats,request.mode);
        const auto f=port.formats();
        return f && *f==*formats ? None : Stale;
    };
    if (auto reason = status(request); reason != None) return std::unexpected(reason);
    if (formats->history && !requested(port, Format::History)) return std::unexpected(Protected);
    if (auto reason = status(request); reason != None) return std::unexpected(reason);
    if (formats->cloud && !requested(port, Format::Cloud)) return std::unexpected(Protected);
    if (auto reason = status(request); reason != None) return std::unexpected(reason);
    if (formats->history || formats->cloud) {
        const auto seq = port.sequence();
        if (!seq) return std::unexpected(Stale);
        if (seq != request.request_seq) {
            if (auto reason = verify(); reason != None)
                return std::unexpected(reason);
        }
    }

    if (auto reason=status(request);reason!=None) return std::unexpected(reason);
    Snapshot snapshot;
    snapshot.dedicated=formats->dedicated_math;
    snapshot.skipped=eligibility;
    snapshot.text_present=formats->text;
    if (collect) {
        if (owner!=port.owner_id()) return std::unexpected(Stale);
        const auto checked=port.formats(&snapshot.format_names);
        if (!checked || *checked!=*formats) return std::unexpected(Stale);
        snapshot.capture_allowed=true;
    }
    snapshot.owner=owner;
    snapshot.format_mask=formats->mask();
    snapshot.job_id = request.job_id;
    snapshot.request_seq = request.request_seq;
    snapshot.history_requested = formats->history;
    snapshot.cloud_requested = formats->cloud;
    std::size_t text_bytes{};
    if (formats->text) {
        auto text = port.copy(Format::Text, max_text);
        if (!text) return std::unexpected(text.error());
        if (auto reason = status(request); reason != None) return std::unexpected(reason);
        if (text->empty() || text->size() % sizeof(wchar_t)) return std::unexpected(InvalidText);
        text_bytes=text->size();
        if (text_bytes > max_text) return std::unexpected(TooLarge);
        snapshot.original.resize(text_bytes / sizeof(wchar_t));
        std::memcpy(snapshot.original.data(), text->data(), text_bytes);
        const auto end = snapshot.original.find(L'\0');
        if (end == std::wstring::npos) return std::unexpected(InvalidText);
        snapshot.original.resize(end);
    }

    if (formats->html) {
        const auto budget = std::min(max_cf_html_bytes, max_backup - text_bytes - 2 * sizeof(std::uint32_t));
        auto bytes = port.copy(Format::Html, budget);
        if (!bytes) return std::unexpected(bytes.error());
        if (bytes->empty()) return std::unexpected(InvalidHtml);
        if (bytes->size() > budget) return std::unexpected(TooLarge);
        snapshot.html_backup = std::move(*bytes);
    }
    // Ordinary text does not need an extra request for a private rich copy.
    if (!diagnostic_only && (formats->html || inspect(snapshot,request.native_math())==None))
        snapshot.risk=assess_formats(port,*formats,snapshot.original);
    if (owner!=port.owner_id()) return std::unexpected(Stale);
    snapshot.snapshot_seq = port.sequence();
    if (!snapshot.snapshot_seq) return std::unexpected(Stale);
    if (snapshot.snapshot_seq != request.request_seq) {
        if (auto reason = verify(); reason != None)
            return std::unexpected(reason);
    }
    if (request.mode==Mode::Manual && !request.collect) identify();
    snapshot.source_exe=std::move(source);
    return snapshot;
}

ClipboardError validate_text(std::wstring_view text) noexcept {
    if (text.size() > max_input) return TooLarge;
    if (text.contains(L'\0')) return InvalidText;
    const auto bytes = utf8_length(text);
    if (!bytes) return InvalidText;
    return static_cast<std::size_t>(*bytes) > max_input ? TooLarge : None;
}

struct PreparedWrite {
    Block html, text, marker, wps, wpp;
    Block old_html, old_text, history, cloud;
};

ClipboardError prepare(ClipboardPort& port, const Snapshot& snapshot, std::string_view html,
                       const std::optional<SessionId>& session, PreparedWrite& out, std::string_view wps={},
                       std::string_view wpp={}) {
    if (auto reason = validate_text(snapshot.original); reason != None) return reason;
    // Drop the temporary CF_HTML packet before allocating the other formats.
    {
        const auto encoded = encode_cf_html(html);
        if (!encoded) return encoded.error() == CodecError::TooLarge ? TooLarge : InvalidHtml;
        const auto decoded = decode_cf_html(*encoded);
        if (!decoded || decoded->fragment != html) return InvalidHtml;
        out.html = port.prepare(Format::Html, *encoded);
    }
    const auto text = std::as_bytes(std::span{snapshot.original.c_str(), snapshot.original.size() + 1});
    out.text = port.prepare(Format::Text, text);
    out.old_text = port.prepare(Format::Text, text);
    if (!out.html || !out.text || !out.old_text) return PrepareFailed;

    // Allocate both binary packages before EmptyClipboard. Preserve embedded
    // zeroes and never add a text terminator.
    const auto binary=[&](Format format,std::string_view bytes,Block& block) {
        if (bytes.empty()) return None;
        if (bytes.size()>(8u<<20)) return TooLarge;
        if (!bytes.starts_with("PK\x03\x04")) return PrepareFailed;
        block=port.prepare(format,std::as_bytes(std::span{bytes.data(),bytes.size()}));
        return block ? None : PrepareFailed;
    };
    if (auto err=binary(Format::Wps,wps,out.wps); err!=None) return err;
    if (auto err=binary(Format::Wpp,wpp,out.wpp); err!=None) return err;
    if (snapshot.has_html()) {
        out.old_html = port.prepare(Format::Html, snapshot.html_backup);
        if (!out.old_html) return PrepareFailed;
    }
    constexpr std::uint32_t allow = 1;
    const auto flag = std::as_bytes(std::span{&allow, 1});
    if (snapshot.history_requested) {
        out.history = port.prepare(Format::History, flag);
        if (!out.history) return PrepareFailed;
    }
    if (snapshot.cloud_requested) {
        out.cloud = port.prepare(Format::Cloud, flag);
        if (!out.cloud) return PrepareFailed;
    }
    if (session) {
        std::array<std::byte, SessionId{}.size() + sizeof(snapshot.job_id)> marker{};
        std::memcpy(marker.data(), session->data(), session->size());
        std::memcpy(marker.data() + session->size(), &snapshot.job_id, sizeof(snapshot.job_id));
        out.marker = port.prepare(Format::Marker, marker);
    }
    return None;
}

// All methods after the transition are nonthrowing. Never cancel between
// formats, empty a second time, or attempt a delayed repair after closing.
void publish(ClipboardPort& port, PreparedWrite& data, CommitResult& result) noexcept {
    if (!port.empty()) {
        result.error = EmptyFailed;
        return;
    }
    result.has_html = result.has_new_html = data.html->publish();
    if (result.has_new_html) {
        result.has_text = data.text->publish();
        if (!result.has_text) {
            result.error = TextFailed;
            result.has_text = data.old_text->publish();
        }
        if (result.has_text) {
            result.state = CommitState::Published;
            // Both formats are optional and independent. One failure must not
            // suppress the other or invalidate the HTML/text recovery path.
            if (data.wps) result.has_wps=data.wps->publish();
            if (data.wpp) result.has_wpp=data.wpp->publish();
            if ((data.wps && !result.has_wps) || (data.wpp && !result.has_wpp)) result.error=WpsFailed;
            result.has_marker = data.marker && data.marker->publish();
        } else {
            // The new HTML remains available. Replacing or clearing it would
            // risk losing the only known copy of the converted content.
            result.state = CommitState::Unconfirmed;
        }
    } else {
        result.error = HtmlFailed;
        // The independent, unused normal block also holds the original Unicode
        // text. Try it once while we still own this open clipboard session.
        result.has_text = data.old_text->publish() || data.text->publish();
        if (data.old_html) result.has_html = data.old_html->publish();
        if (data.history) result.has_history = data.history->publish();
        if (data.cloud) result.has_cloud = data.cloud->publish();
        const bool restored = (!data.old_html || result.has_html) &&
                              (!data.history || result.has_history) && (!data.cloud || result.has_cloud);
        if (!result.has_text) result.state = CommitState::Unconfirmed;
        else result.state = restored ? CommitState::Restored : CommitState::TextOnly;
    }
    result.written_seq = port.sequence();
    if (!result.written_seq) {
        result.state = CommitState::Unconfirmed;
        if (result.error == None) result.error = Stale;
    }
}

void finish(ClipboardPort& port, CommitResult& result) noexcept {
    if (!port.close()) {
        result.close_failed = true;
        if (result.error == None) result.error = CloseFailed;
        result.state = CommitState::Unconfirmed;
    } else if (result.written_seq) {
        result.written_seq = port.published_sequence(result.written_seq);
    }
}

} // namespace

bool valid_app(std::wstring_view app) noexcept {
    return app.size()>4 && app.size()<=max_app_units && app.front()!=L' ' &&
        CompareStringOrdinal(app.data()+app.size()-4,4,L".exe",4,TRUE)==CSTR_EQUAL &&
        app.find_first_of(L"\\/:<>\"|?*")==app.npos &&
        std::ranges::none_of(app,[](wchar_t c) {
            return c<32 || (c>=0x202a && c<=0x202e) || (c>=0x2066 && c<=0x2069);
        }) && utf8_length(app).has_value();
}

bool SourcePolicy::allows(std::wstring_view name) const noexcept {
    if (!valid_app(name)) return false;
    if (scope == Scope::Global) return true;
    const bool found = std::ranges::any_of(names, [&](const std::wstring& app) {
        return app.size() == name.size() &&
            CompareStringOrdinal(app.data(), static_cast<int>(app.size()),
                                 name.data(), static_cast<int>(name.size()), TRUE) == CSTR_EQUAL;
    });
    return scope == Scope::Include ? found : !found;
}

std::span<const std::byte> clipboard_payload(ClipboardFormat format,
                                             std::span<const std::byte> memory) noexcept {
    if (format == ClipboardFormat::Text) {
        for (std::size_t i = 1; i < memory.size(); i += 2) {
            if (memory[i - 1] == std::byte{} && memory[i] == std::byte{}) return memory.first(i + 1);
        }
    } else if (format == ClipboardFormat::Html) {
        auto it = std::ranges::find(memory, std::byte{});
        if (it != memory.end()) return memory.first(static_cast<std::size_t>(it - memory.begin()) + 1);
    }
    return memory;
}

Clipboard::Clipboard(std::unique_ptr<ClipboardPort> port, std::optional<SessionId> session) noexcept
    : port_(std::move(port)), session_(session) {}
Clipboard::~Clipboard() = default;
bool Clipboard::self_write(const Request& request) const noexcept {
    return last_write_ && last_write_==request.request_seq && port_->own_window() &&
           !(restored_ && request.mode==Mode::Manual);
}

Capture Clipboard::read(const Request& request) noexcept {
    if (auto reason = status(request); reason != None) return std::unexpected(reason);
    if (auto reason = port_->open(); reason != None) return std::unexpected(reason);
    Capture result = std::unexpected(ReadFailed);
    try {
        // A fully restored source can be retried deliberately. It still must
        // never consume a one-shot listener's next external change.
        const auto ignore = restored_ && request.mode == Mode::Manual ? 0u : last_write_;
        result = capture(*port_, request, ignore);
    } catch (...) {
        result = std::unexpected(ReadFailed);
    }
    if (!port_->close()) {
        if (request.read_detail) *request.read_detail={};
        return std::unexpected(CloseFailed);
    }
    if (auto reason = status(request); reason != None) return std::unexpected(reason);
    if (!result) return result;
    if (auto reason = validate_text(result->original); reason != None) return std::unexpected(reason);
    if (result->skipped==None) result->skipped=input_status(*result,request.native_math());
    if (result->skipped!=None && !result->capture_allowed) {
        if (request.collect) filtered_source(request,result->source_exe);
        return std::unexpected(result->skipped);
    }
    return result;
}

ClipboardError input_status(const Snapshot& s,bool native_math) noexcept {
    if (!s.text_present) return MissingText;
    return inspect(s,native_math);
}

CommitResult Clipboard::commit(const Request& request, const Snapshot& snapshot,
                               std::string_view html, const std::function<bool()>& enter_commit,
                               const std::function<bool()>& retry_busy,bool confirmed,std::string_view wps,
                               std::string_view wpp) noexcept {
    CommitResult result{request.job_id};
    if (snapshot.skipped!=None) {result.error=snapshot.skipped; return result;}
    if (request.wps != !wps.empty() || request.wpp != !wpp.empty()) {
        result.error=PrepareFailed;
        return result;
    }
    if (snapshot.needs_confirmation() && (!confirmed || request.mode!=Mode::Manual)) {
        result.error=NeedsConfirmation;
        return result;
    }
    if (!snapshot.snapshot_seq || request.job_id != snapshot.job_id ||
        request.request_seq != snapshot.request_seq) {
        result.error = Stale;
        return result;
    }
    if ((result.error = status(request)) != None) return result;
    PreparedWrite data;
    result.prepared=true;
    const auto preparing = std::chrono::steady_clock::now();
    try {
        result.error = prepare(*port_, snapshot, html, session_, data,wps,wpp);
    } catch (...) {
        result.error = PrepareFailed;
    }
    result.preparation = std::chrono::steady_clock::now() - preparing;
    if (result.error != None || (result.error = status(request)) != None) return result;
    // All blocks are still ours on Busy. Reuse them only for this snapshot,
    // never after a successful open, close failure or partial publication.
    while ((result.error = port_->open()) != None) {
        if (result.error != Busy || !retry_busy) return result;
        try {
            if (!retry_busy()) return result;
        } catch (...) { result.error = Cancelled; return result; }
        if ((result.error = status(request)) != None) return result;
    }
    if (port_->sequence()!=snapshot.snapshot_seq || port_->owner_id()!=snapshot.owner) result.error=Stale;
    else if (snapshot.format_mask) {
        auto now=port_->formats();
        if (!now || now->mask()!=snapshot.format_mask || port_->sequence()!=snapshot.snapshot_seq)
            result.error=Stale;
    }
    if (result.error==None && (result.error=status(request))==None) {
        try {
            if (enter_commit()) publish(*port_, data, result);
            else result.error = Cancelled;
        } catch (...) {
            result.error = Cancelled;
        }
    }
    finish(*port_, result);
    if (result.written_seq) {
        last_write_ = result.written_seq;
        last_job_ = result.state == CommitState::Published ? request.job_id : 0;
        restored_ = result.state == CommitState::Restored;
    }
    return result;
}

// A user-initiated restore has its own request and cancellation boundary.
// Prepare a second text block so even a transient SetClipboardData failure
// need not lose the last copy of the original. Never restore private formats.
CommitResult Clipboard::restore(const Request& request, const Snapshot& original,
                                const std::function<bool()>& enter_commit) noexcept {
    CommitResult result{request.job_id};
    if (request.mode != Mode::Restore || !last_job_ || last_job_ != original.job_id ||
        request.request_seq != last_write_) {
        result.error = Stale;
        return result;
    }
    if ((result.error = status(request)) != None) return result;
    const auto bytes = std::as_bytes(std::span{original.original.c_str(), original.original.size() + 1});
    auto text = port_->prepare(Format::Text, bytes);
    auto spare = port_->prepare(Format::Text, bytes);
    auto html = original.has_html() ? port_->prepare(Format::Html, original.html_backup) : Block{};
    constexpr std::uint32_t allow = 1;
    const auto flag = std::as_bytes(std::span{&allow, 1});
    auto history = original.history_requested ? port_->prepare(Format::History, flag) : Block{};
    auto cloud = original.cloud_requested ? port_->prepare(Format::Cloud, flag) : Block{};
    if (!text || !spare || (original.has_html() && !html) ||
        (original.history_requested && !history) || (original.cloud_requested && !cloud)) {
        result.error = PrepareFailed;
        return result;
    }
    if ((result.error = port_->open()) != None) return result;
    bool allowed = false;
    if (port_->sequence() != last_write_ || !port_->own_window()) result.error = Stale;
    else if ((result.error = status(request)) == None) {
        try { allowed = enter_commit(); } catch (...) {}
        if (!allowed) result.error = Cancelled;
    }
    if (allowed) {
        if (!port_->empty()) result.error = EmptyFailed;
        else {
            last_job_ = 0;
            result.has_text = text->publish() || spare->publish();
            result.has_html = html && html->publish();
            result.has_history = history && history->publish();
            result.has_cloud = cloud && cloud->publish();
            result.written_seq = last_write_ = port_->sequence();
            if (!result.has_text || !last_write_) {
                result.state = CommitState::Unconfirmed;
                result.error = result.has_text ? Stale : TextFailed;
            } else if ((html && !result.has_html) || (history && !result.has_history) ||
                       (cloud && !result.has_cloud)) {
                result.state = CommitState::TextOnly;
                result.error = HtmlFailed;
            } else result.state = CommitState::Restored;
        }
    }
    finish(*port_, result);
    if (allowed && result.state != CommitState::Unchanged) {
        last_write_ = result.written_seq;
        restored_ = result.state == CommitState::Restored;
    }
    return result;
}

CommitResult Clipboard::publish_fixture(std::wstring_view original, std::string_view html) noexcept {
    CommitResult result;
    PreparedWrite data;
    try {
        Snapshot fixture;
        fixture.original = original;
        result.error = prepare(*port_, fixture, html, std::nullopt, data);
    } catch (...) {
        result.error = PrepareFailed;
    }
    if (result.error != None || (result.error = port_->open()) != None) return result;
    publish(*port_, data, result);
    // There is no backup for the isolated probe's disposable clipboard.
    if (result.state == CommitState::Restored) result.state = CommitState::TextOnly;
    finish(*port_, result);
    return result;
}

} // namespace texhop
