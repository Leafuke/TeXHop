#pragma once
#include "app/capture.hpp"
#include "app/language.hpp"

namespace texhop {
std::wstring technical(const diagnostics::Event& e);
std::wstring advice(const diagnostics::Event& e);
std::wstring timing_text(const diagnostics::Event& e);

class DiagnosticsDialog {
public:
    explicit DiagnosticsDialog(diagnostics::History& history,diagnostics::CaptureSession* capture=nullptr,
                               std::function<bool()> arm={})
        : history_(history),capture_(capture),arm_(std::move(arm)) {}

    void translate();
    void refresh();
    static INT_PTR CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM) noexcept;
private:
    void selection();
    std::vector<diagnostics::Event> selected() const;
    void capture_status(Clock::time_point now);
    diagnostics::History& history_;
    diagnostics::CaptureSession* capture_;
    std::function<bool()> arm_;
    HWND window_{};
};
} // namespace texhop
