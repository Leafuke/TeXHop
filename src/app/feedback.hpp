#pragma once
#include "core/scheduler.hpp"
#include <windows.h>
#include <string>
#include <wil/resource.h>

namespace texhop {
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
    void show(std::wstring text, bool complete);
    bool visible() const noexcept { return window_ && IsWindowVisible(window_.get()); }
    void hide() noexcept { if (window_) ShowWindow(window_.get(), SW_HIDE); }
private:
    static LRESULT CALLBACK dispatch(HWND, UINT, WPARAM, LPARAM) noexcept;
    void paint(HWND hwnd) noexcept;
    std::wstring text_;
    bool complete_{};
    int unit_{46};
    wil::unique_hwnd window_;
};
} // namespace texhop
