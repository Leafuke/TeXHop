#pragma once
#include "app/report_package.hpp"
#include <future>

namespace texhop {
// A user-initiated selection is frozen for the lifetime of the modal preview.
// No clipboard port or live history reference can reach the saver.
class ExportDialog {
public:
    explicit ExportDialog(std::vector<diagnostics::Event> events) : events_(std::move(events)) {}
    ~ExportDialog() { stop_.request_stop(); }
    void show(HWND owner);
    static INT_PTR CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM) noexcept;
private:
    void preview();
    void save();
    void prepare(bool extended);
    HWND window_{};
    std::vector<diagnostics::Event> events_;
    std::optional<diagnostics::Package> package_;
    std::future<diagnostics::Package> pending_;
    std::future<bool> saving_;
    std::stop_source stop_;
};
} // namespace texhop
