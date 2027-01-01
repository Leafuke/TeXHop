#pragma once
#include "app/capture.hpp"
#include "app/language.hpp"
#include <commctrl.h>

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
    std::vector<diagnostics::Event> selected() const;
    static INT_PTR CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM) noexcept;
private:
    void columns();
    void layout();
    void display(NMLVDISPINFOW& item) const noexcept;
    void sync_rows();
    void selection();
    void capture_status(Clock::time_point now,bool recording);
    void trace();
    diagnostics::History& history_;
    diagnostics::CaptureSession* capture_;
    std::function<bool()> arm_;
    HWND window_{};
    HWND list_{};
    std::uint64_t first_{};
    int rows_{},width_{};
    bool expanded_{},syncing_{};
    long long remaining_{-1};
    std::optional<diagnostics::Activity> activity_;
    bool session_{};
    struct CaptureStatus {
        diagnostics::CaptureSession::State state{};
        long long seconds{};
        bool skip{},paused{},recording{},scope_invalid{};
        const char* reason{};
        bool operator==(const CaptureStatus&) const = default;
    };
    std::optional<CaptureStatus> capture_status_;
};
} // namespace texhop
