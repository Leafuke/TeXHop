#pragma once
#include "core/converter.hpp"
#include "core/inspection.hpp"
#include "core/scheduler.hpp"
#include <windows.h>
#include <wil/resource.h>
#include <atomic>
#include <thread>

namespace texhop {
struct Report {
    CommitResult commit;
    std::optional<ConvertReason> conversion_error;
    std::size_t formulas{};
    ConversionReport conversion;
    bool worker_stopped{};
    bool worker_failed{};
    std::uint32_t sequence{};
    Mode mode{};
    bool rich_input{}, rendered{};
    std::wstring source_exe;
    Clock::time_point started{};
    Clock::duration elapsed{}, queued{}, selection{};
    ConversionTimes times;
    std::optional<inspection::Profile> profile;
    bool read_attempted{}, render_attempted{}, publish_attempted{};
    // The UI never receives clipboard text, HTML or an executable path.
    Clock::duration read_time{}, render_time{}, publish_time{};
    unsigned read_retries{}, publish_retries{};
};

// The observer runs on the worker thread. It may enqueue UI work, not wait for it.
class Worker final {
public:
    using Observer = std::function<void(const Report&)>;
    using Progress = std::function<void(std::uint64_t)>;
    explicit Worker(Observer observer, HDESK isolated_desktop = nullptr,
                    std::unique_ptr<Clipboard> injected = {}, Progress progress = {});
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    [[nodiscard]] std::uint64_t submit(Mode mode, std::uint32_t sequence,
        std::optional<Clock::time_point> deadline = {}, std::shared_ptr<const SourcePolicy> sources = {});
    void prewarm() noexcept;
    bool warmed() noexcept { return scheduler_.warmed(); }
    [[nodiscard]] std::uint32_t recovery_sequence() const noexcept { return recovery_seq_.load(); }
    void cancel() noexcept;
    void cancel_stale(std::uint64_t job, std::uint32_t sequence) noexcept;
    void shutdown() noexcept;
    [[nodiscard]] HWND window() const noexcept { return owner_.load(); }
private:
    void run(std::stop_token stop, HDESK desktop, std::unique_ptr<Clipboard> clipboard);
    Report process(Clipboard& clipboard, const Request& request);
    Scheduler scheduler_;
    Observer observer_;
    Progress progress_;
    // Only the worker touches the actual snapshot, including during restore.
    std::atomic<std::uint32_t> recovery_seq_{};
    std::optional<Snapshot> backup_;
    std::atomic<HWND> owner_{};
    wil::unique_handle wake_;
    std::jthread thread_;
};
} // namespace texhop
