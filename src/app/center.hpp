#pragma once
#include "app/diagnostics.hpp"
#include "app/language.hpp"

namespace texhop {
std::wstring technical(const diagnostics::Event& e);
std::wstring advice(const diagnostics::Event& e);
std::wstring timing_text(const diagnostics::Event& e);

class DiagnosticsDialog {
public:
    explicit DiagnosticsDialog(diagnostics::History& history) : history_(history) {}
    bool show(HWND owner);
    void refresh();
    static INT_PTR CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM) noexcept;
private:
    void selection();
    std::vector<diagnostics::Event> selected() const;
    diagnostics::History& history_;
    HWND window_{};
};
} // namespace texhop
