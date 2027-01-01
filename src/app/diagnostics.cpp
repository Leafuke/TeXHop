#include "app/diagnostics.hpp"
#include <format>

namespace texhop::diagnostics {
Event summarize(const Report& report) noexcept {
    auto ms=[](Clock::duration t) { return std::chrono::round<std::chrono::milliseconds>(t).count(); };
    Event e;
    e.mode=report.mode;
    e.risk=report.risk;
    e.startup=report.startup;
    e.state=report.commit.state;
    e.clipboard=report.commit.error;
    e.close_failed=report.commit.close_failed;
    e.profile=report.profile;
    e.wps_requested=report.wps_requested;
    e.wps_published=report.commit.has_wps;
    e.wpp_requested=report.wpp_requested;
    e.wpp_published=report.commit.has_wpp;
    e.wps_count=report.conversion.wps_count;
    e.wps_literal=report.conversion.wps_literal;
    e.first_wps_issue=report.conversion.first_wps_issue;
    e.read_detail=report.read_detail;
    e.failure=report.failure;
    e.decision_attempted=report.decision_attempted || report.decision_time!=Clock::duration{};
    e.plain_fallback=report.plain_fallback;
    e.unicode_only=report.conversion.proof==SourceProof::UnicodeOnly;
    e.plain_eligible=report.plain_eligible;
    e.manual_confirmed=report.manual_confirmed;
    e.new_html=report.commit.has_new_html;
    e.text_written=report.commit.has_text;
    const auto us=[](Clock::duration t) {return std::chrono::round<std::chrono::microseconds>(t).count();};
    if (report.selection_attempted) e.selection_us=us(report.selection);
    if (report.times.loading) e.load_us=us(report.times.load);
    if (report.times.rendering) e.render_us=us(report.times.render);
    if (report.times.checking) e.validation_us=us(report.times.validation);
    if (report.commit.prepared) e.prepare_us=us(report.commit.preparation);
    if (report.plain_fallback) e.fallback_us=us(report.fallback_time);
    e.total_ms=ms(report.elapsed);
    e.confirmation_ms=ms(report.decision_time);
    e.limited_restore=report.limited_restore;
    e.reader_restarted=report.reader_restarted;
    e.queue_ms=ms(report.queued);
    if (report.read_attempted) e.read_ms=ms(report.read_time);
    if (report.render_attempted) e.convert_ms=ms(report.render_time);
    if (report.publish_attempted) e.write_ms=ms(report.publish_time);
    e.read_retries=report.read_retries;
    e.write_retries=report.publish_retries;
    return e;
}

const char* stage(const Event& e) noexcept {
    if (e.mode==Mode::Restore) return "restore";
    constexpr const char* phases[]{"none","read","preflight","selection","render","validation","confirmation",
                                   "confirmation-recheck","publish","restore","wps-generate"};
    if (e.failure!=FailureStage::Unset) return phases[std::size_t(e.failure)];
    if (e.write_ms && (e.state!=CommitState::Published || e.clipboard!=ClipboardError::None || e.close_failed))
        return "publish";
    if (e.clipboard==ClipboardError::NeedsConfirmation || e.clipboard==ClipboardError::Declined ||
        e.clipboard==ClipboardError::ConfirmationExpired) return "confirmation";
    if (e.clipboard==ClipboardError::ReaderFailed || e.clipboard==ClipboardError::ReadTimeout ||
        e.clipboard==ClipboardError::ServicePaused) return "read";
    if (e.clipboard==ClipboardError::ConversionTimeout) return "render";
    if (e.profile && e.profile->issue) return inspection::stage(*e.profile->issue);
    if (e.state==CommitState::Published) return "published";
    switch (e.clipboard) {
    case ClipboardError::NoMath: case ClipboardError::InvalidHtml:
    case ClipboardError::InvalidText: return "selection";
    case ClipboardError::Busy: case ClipboardError::ReadFailed:
    case ClipboardError::CloseFailed: return "read";
    default: return e.convert_ms ? "render" : "preflight";
    }
}

const char* detail(ReadDetail d) noexcept {
    constexpr const char* labels[]{"none","source-unknown","source-excluded","source-not-listed","invalid-policy",
        "reader-start","reader-signal","reader-exited","reader-wait","reader-protocol","reader-internal"};
    return labels[std::size_t(d)];
}

const char* reason(ClipboardError c) noexcept {
    using enum ClipboardError;
    switch(c) {
    case None: return "none";
    case Busy: return "busy";
    case Stale: return "stale";
    case Cancelled: return "cancelled";
    case Expired: return "expired";
    case OwnWrite: return "own-write";
    case Protected: return "protected";
    case SourceDenied: return "source-denied";
    case Unsupported: return "unsupported";
    case MissingText: return "missing-text";
    case Embedded: return "embedded-content";
    case NeedsConfirmation: return "manual-confirmation-required";
    case ConfirmationExpired: return "confirmation-expired";
    case Declined: return "declined";
    case ReadTimeout: return "read-timeout";
    case ReaderFailed: return "reader-failed";
    case ServicePaused: return "reader-backoff";
    case TaskTimeout: return "task-timeout";
    case ConversionTimeout: return "conversion-timeout";
    case Superseded: return "superseded";
    case AlreadyStructured: return "already-structured";
    case NoMath: return "no-math";
    case InvalidText: return "invalid-text";
    case InvalidHtml: return "invalid-html";
    case TooLarge: return "too-large";
    case ReadFailed: return "read-failed";
    case PrepareFailed: return "prepare-failed";
    case EmptyFailed: return "empty-failed";
    case HtmlFailed: return "html-failed";
    case WpsFailed: return "wps-failed";
    case TextFailed: return "text-failed";
    case CloseFailed: return "close-failed";
    }
    return "unknown";
}

// JSON values are numeric or fixed ASCII identifiers. Missing timings are
// null even when an earlier stage took less than half a millisecond.
std::string details(const Event& e) {
    constexpr const char* modes[]{"manual","once","auto","restore"};
    constexpr const char* states[]{"unchanged","published","restored","text-only","unconfirmed"};
    auto duration=[](std::optional<long long> t){return t ? std::to_string(*t) : "null";};
    auto value=std::format(
        R"({{"mode":"{}","state":"{}","stage":"{}","clipboard":"{}","close_failed":{},)"
        R"("total_ms":{},"queue_ms":{},"read_ms":{},"convert_ms":{},"write_ms":{},"read_retries":{},"write_retries":{},)",
        modes[std::size_t(e.mode)],states[std::size_t(e.state)],stage(e),reason(e.clipboard),e.close_failed,
        e.total_ms,e.queue_ms,duration(e.read_ms),duration(e.convert_ms),duration(e.write_ms),e.read_retries,e.write_retries);
    value+=std::format(R"("confirmation_ms":{},"limited_restore":{},"reader_restarted":{},)",
                       e.decision_attempted?std::to_string(e.confirmation_ms):"null",e.limited_restore,e.reader_restarted);
    value+=std::format(
        R"("read_detail":"{}","selection_us":{},"engine_load_us":{},"script_us":{},"validation_us":{},)"
        R"("prepare_us":{},"fallback_us":{},"new_html":{},"text_written":{},)",
        detail(e.read_detail),duration(e.selection_us),duration(e.load_us),duration(e.render_us),
        duration(e.validation_us),duration(e.prepare_us),duration(e.fallback_us),e.new_html,e.text_written);
    if (e.relative_ms) value+=std::format(R"("relative_ms":{},"ordinal":{},)",*e.relative_ms,e.ordinal);
    if (e.wps_requested || e.wpp_requested)
        value+=std::format(R"("first_wps_issue":{},)",e.first_wps_issue?std::to_string(e.first_wps_issue):"null");
    if (e.wps_requested)
        value+=std::format(R"("wps":{{"written":{},"equations":{},"additional_literal":{}}},)",
                           e.wps_published,e.wps_count,e.wps_literal);
    if (e.wpp_requested)
        value+=std::format(R"("wpp":{{"written":{},"equations":{},"additional_literal":{}}},)",
                           e.wpp_published,e.wps_count,e.wps_literal);
    constexpr const char* risks[]{"none","formatting","chat","additional","object"};
    value+=std::format(R"("format_risk":"{}",)",risks[std::size_t(e.risk)]);
    value+=std::format(R"("unicode_only":{},"plain_eligible":{},"manual_confirmed":{},)",
                       e.unicode_only,e.plain_eligible,e.manual_confirmed);
    if (e.startup)
        value+=std::format(R"("startup":{{"config_ms":{},"shell_ms":{},"ready_ms":{}}},)",
                           e.startup->config_ms,e.startup->shell_ms,e.startup->ready_ms);
    if (!e.profile) return value+R"("input":null})";
    return value+R"("input":)"+inspection::expectation(*e.profile)+"}";
}
void History::start(Clock::time_point now) noexcept {
    expire(now);
    activity.reset();
    if (entries_.empty()) origin_=now;
    since_=now;
    until_=now+lifetime;
}
void History::clear(Clock::time_point now) noexcept {
    entries_.clear();
    origin_=since_=now;
    if (!active(now)) since_={};
    activity.reset();
}
void History::expire(Clock::time_point now) noexcept {
    while (!entries_.empty() && now-entries_.front().recorded>=lifetime) entries_.pop_front();
    if (session() && entries_.empty() && !active(now) && now-since_>=lifetime) {
        activity.reset();
        since_={};
    }
}
bool History::record(const Report& r, Clock::time_point now) {
    expire(now);
    if (r.awaiting_confirmation || !active(now) || r.started<since_ || r.worker_stopped || !r.commit.job_id) return false;
    SYSTEMTIME local{};
    GetLocalTime(&local);
    auto event=summarize(r);
    event.relative_ms=std::chrono::duration_cast<std::chrono::milliseconds>(now-origin_).count();
    event.ordinal=++next_;
    ++activity.completed;
    entries_.push_back({next_,now,local,event});
    if (entries_.size()>capacity) {entries_.pop_front(); ++activity.evicted;}
    return true;
}
} // namespace texhop::diagnostics
