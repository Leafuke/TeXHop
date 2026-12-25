#pragma once
#include "app/preferences.hpp"
#include "app/worker.hpp"
#include <windows.h>
#include <string>
#include <wil/resource.h>

namespace texhop {
enum class Cue { Silent, Ready, Changed, Failed, Critical };
inline Cue automatic_cue(const Report& r,Notice policy,bool slow,std::uint32_t sequence) noexcept {
    if (r.commit.state==CommitState::TextOnly || r.commit.state==CommitState::Unconfirmed)
        return Cue::Critical;
    if (r.mode!=Mode::Auto || !sequence || r.sequence!=sequence ||
        r.commit.error==ClipboardError::Cancelled || r.commit.error==ClipboardError::Stale ||
        r.commit.error==ClipboardError::Superseded)
        return Cue::Silent;
    if (r.commit.state==CommitState::Published) {
        if (r.commit.written_seq!=sequence) return Cue::Silent;
        if (r.commit.error==ClipboardError::WpsFailed) return Cue::Failed;
        if (r.conversion.literal || r.conversion.wps_literal || r.conversion.path==InputPath::Reflow) return Cue::Changed;
        return policy==Notice::Each || (policy==Notice::Smart && slow) ? Cue::Ready : Cue::Silent;
    }
    switch (r.commit.error) {
    case ClipboardError::NeedsConfirmation: return r.formulas ? Cue::Failed : Cue::Silent;
    case ClipboardError::Busy: case ClipboardError::ReadTimeout: case ClipboardError::ReaderFailed:
    case ClipboardError::ConversionTimeout: case ClipboardError::ServicePaused: case ClipboardError::TaskTimeout:
    case ClipboardError::CloseFailed: case ClipboardError::ReadFailed: return Cue::Failed;
    default: break;
    }
    if (r.conversion_error) {
        switch (r.conversion_error->code) {
        case ConvertCode::Cancelled: case ConvertCode::NoMath: case ConvertCode::AlreadyStructured:
            return Cue::Silent;
        default: return Cue::Failed;
        }
    }
    return r.rendered ? Cue::Failed : Cue::Silent;
}

class Feedback {
public:
    static constexpr auto threshold = std::chrono::milliseconds(200);
    void begin(std::uint64_t id, Clock::time_point now) noexcept {
        current_ = id;
        deadline_ = now + threshold;
        found_ = false;
    }
    void parsed(std::uint64_t id) noexcept { if (current_ == id) found_ = true; }
    bool slow(std::uint64_t id, Clock::time_point now) const noexcept {
        return id && id == current_ && found_ && now >= deadline_;
    }
    Clock::time_point deadline() const noexcept { return deadline_; }
    void reset() noexcept { current_ = 0; found_ = false; }
private:
    std::uint64_t current_{};
    Clock::time_point deadline_{};
    bool found_{};
};

// Nonactivating, click-through feedback lives on the tray thread. Its text
// comes strictly from status and counts, never the clipboard.
class Toast final {
public:
    void show(std::wstring text, bool complete, bool issue=false);
    bool visible() const noexcept { return window_ && IsWindowVisible(window_.get()); }
    void hide() noexcept { if (window_) ShowWindow(window_.get(), SW_HIDE); }
private:
    static LRESULT CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
    void paint(HWND hwnd) noexcept;
    std::wstring text_;
    bool complete_{}, issue_{};
    int unit_{46};
    wil::unique_hwnd window_;
};
} // namespace texhop
