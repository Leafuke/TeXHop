#include "app/capture.hpp"
#include "core/unicode.hpp"
#include <format>

namespace texhop::diagnostics {
namespace {
std::string inventory(const FormatNames& list) {
    std::string json=R"({"names":[)";
    bool first=true;
    for (std::size_t i=0;i<list.names.size();) {
        const auto end=list.names.find(L'\0',i);
        if (end==std::wstring::npos) break;
        if (!first) json+=',';
        first=false;
        json+='"';
        for (wchar_t c:std::wstring_view(list.names).substr(i,end-i)) {
            if (c==L'"' || c==L'\\' || c<32 || c>126)
                json+=std::format("\\u{:04x}",static_cast<unsigned>(c));
            else json+=static_cast<char>(c);
        }
        json+='"';
        i=end+1;
    }
    return json+R"(],"incomplete":)"+(list.incomplete?"true}":"false}");
}
}
void Original::input(const Snapshot& s) {
    if (s.text_present) (*this)[Part::Text]=to_utf8(s.original).value();
    if (s.has_html()) {
        const auto& b=s.html_backup;
        const auto bytes=b.size()-static_cast<std::size_t>(b.back()==std::byte{});
        (*this)[Part::Web]=std::string(reinterpret_cast<const char*>(b.data()),bytes);
        if (const auto decoded=decode_cf_html(b)) {
            const auto start=static_cast<std::size_t>(decoded->selection.data()-reinterpret_cast<const char*>(b.data()));
            selection=std::pair{start,start+decoded->selection.size()};
        }
    }
    (*this)[Part::Formats]=inventory(s.format_names);
    input_skip=s.skipped;
    dedicated_math=s.dedicated;
}

void Original::output(const RenderedFragment& result) {
    (*this)[Part::Html]=result.html();
    if (!result.wps().empty()) (*this)[Part::Writer]=result.wps();
    if (!result.wpp().empty()) (*this)[Part::Slides]=result.wpp();
}
}

namespace texhop {
void CaptureTicket::finish(const Report& report,std::stop_token stop) noexcept {
    // A source refusal ends the capability even while a manual command
    // awaits a separate confirmation. Never mutate a delivered ticket.
    if (complete.load(std::memory_order_relaxed)) return;
    data.event=diagnostics::summarize(report);
    const auto code=report.commit.error;
    if (report.commit.state==CommitState::Unchanged && (stop.stop_requested() ||
        (report.conversion_error && report.conversion_error->code==ConvertCode::Cancelled))) {
        failed=true;
        if (code==ClipboardError::None || code==ClipboardError::NeedsConfirmation)
            data.event.clipboard=ClipboardError::Cancelled;
    }
    if (failed || report.failure==FailureStage::Recheck || !data[diagnostics::Part::Formats] ||
        code==ClipboardError::Cancelled ||
        code==ClipboardError::Superseded || code==ClipboardError::Stale ||
        code==ClipboardError::ConfirmationExpired || code==ClipboardError::Declined || code==ClipboardError::Protected ||
        code==ClipboardError::SourceDenied || code==ClipboardError::OwnWrite) {
        data.files={};
        failed=true;
    }
    data.finished=Clock::now();
    complete.store(true,std::memory_order_release);
}
}

namespace texhop::diagnostics {
void CaptureSession::discard(State state) noexcept {
    ticket_.reset();
    version_=0;
    until_={};
    state_=state;
    rejected_="cancelled";
}
void CaptureSession::cancel_pending() noexcept {
    poll(Clock::now());
    if (watching() || state_==State::Running) discard(State::Rejected);
}
bool CaptureSession::arm(std::uint32_t baseline,Clock::time_point now) noexcept {
    poll(now);
    if (!baseline || active()) return false;
    version_=baseline;
    until_=now+wait;
    state_=State::Waiting;
    return true;
}
void CaptureSession::observe(std::uint32_t seq,bool own,Clock::time_point now) noexcept {
    poll(now);
    if (!watching() || seq==version_) return;
    if (!seq || state_==State::Selected) {discard(State::Rejected);return;}
    version_=seq;
    if (!own) state_=State::Selected;
}
std::weak_ptr<CaptureTicket> CaptureSession::bind(Mode mode,std::uint32_t seq,Clock::time_point now) {
    poll(now);
    if (mode==Mode::Restore || state_!=State::Selected) return {};
    if (seq!=version_) {discard(State::Rejected);return {};}
    try {ticket_=std::make_shared<CaptureTicket>();}
    catch (...) {
        discard(State::Rejected);
        rejected_="capture-failed";
        return {};
    }
    state_=State::Running;
    return ticket_;
}
void CaptureSession::poll(Clock::time_point now) noexcept {
    if (state_==State::Running && ticket_->complete.load(std::memory_order_acquire)) {
        if (ticket_->failed) {
            const auto code=ticket_->source_denied ? ClipboardError::SourceDenied : ticket_->data.event.clipboard;
            discard(State::Rejected);
            rejected_=code==ClipboardError::None ? "capture-failed" : reason(code);
            return;
        }
        until_=ticket_->data.finished+keep;
        state_=State::Ready;
    }
    if ((watching() || state_==State::Ready) && now>=until_) discard(State::Expired);
}
std::shared_ptr<const Original> CaptureSession::original(Clock::time_point now) noexcept {
    poll(now);
    if (state_!=State::Ready) return {};
    return {ticket_,&ticket_->data};
}
}
