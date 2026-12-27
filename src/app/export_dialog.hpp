#pragma once
#include "app/report_package.hpp"
#include <future>

namespace texhop {
// A user-initiated selection is frozen for the lifetime of the modal preview.
// No clipboard port or live history reference can reach the saver.
class ExportDialog {
public:
    explicit ExportDialog(std::vector<diagnostics::Event> events,std::optional<diagnostics::Activity> activity={})
        : events_(std::move(events)),activity_(activity) {}
    explicit ExportDialog(diagnostics::CaptureSession& capture) : capture_(&capture) {}
    ~ExportDialog() { stop_.request_stop(); }
    void show(HWND owner);
    static INT_PTR CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM) noexcept;
private:
    void preview(bool change=false);
    void raw_preview(bool reset,bool initialize=false);
    bool raw_clock();
    void raw_controls(bool enabled);
    diagnostics::Choices choices() const;
    diagnostics::RawPackage raw_package(std::shared_ptr<const diagnostics::Original> original) const;
    void save();
    void prepare(bool extended);
    HWND window_{};
    std::vector<diagnostics::Event> events_;
    std::optional<diagnostics::Package> package_;
    std::future<diagnostics::Package> pending_;
    std::future<bool> saving_;
    std::stop_source stop_;
    std::optional<diagnostics::Activity> activity_;
    diagnostics::CaptureSession* capture_{};
    std::size_t page_{};
    bool choosing_{};
};
} // namespace texhop
