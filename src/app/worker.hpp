#pragma once
#include "core/converter.hpp"
#include "core/inspection.hpp"
#include "core/scheduler.hpp"
#include <windows.h>
#include <wil/resource.h>
#include <atomic>
#include <thread>

namespace texhop {
namespace reader {class Client;}
constexpr bool processing_failed(ClipboardError error) noexcept {
    using enum ClipboardError;
    switch (error) {
    case Busy: case ReadTimeout: case ReaderFailed: case ServicePaused:
    case ConversionTimeout: case TaskTimeout: case CloseFailed: case ReadFailed:
    case PrepareFailed: case EmptyFailed: case HtmlFailed: case TextFailed:
        return true;
    default: return false;
    }
}
enum class Phase { Idle, Queued, Reading, Converting, Confirming, Publishing, Recovering };
struct StartupTimes {
    long long config_ms{},shell_ms{},ready_ms{};
};
enum class FailureStage { Unset, Read, Preflight, Selection, Render, Validation, Confirmation, Recheck, Publish, Restore, Native };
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
    FormatRisk risk{};
    bool awaiting_confirmation{}, limited_restore{}, reader_restarted{};
    Clock::duration decision_time{};
    std::optional<StartupTimes> startup;
    bool wps_requested{}, wpp_requested{};
    FailureStage failure{};
    ReadDetail read_detail{};
    bool selection_attempted{}, decision_attempted{}, plain_fallback{};
    bool plain_eligible{}, manual_confirmed{};
    Clock::duration fallback_time{};
};

// The observer runs on the worker thread. It may enqueue UI work, not wait for it.
class Worker final {
public:
    using Observer = std::function<void(Report)>;
    using Progress = std::function<void(std::uint64_t)>;
    explicit Worker(Observer observer, HDESK isolated_desktop = nullptr,
                    std::unique_ptr<Clipboard> injected = {}, Progress progress = {},
                    bool use_reader_process=false);
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;
    [[nodiscard]] std::uint64_t submit(Mode mode, std::uint32_t sequence,
        std::optional<Clock::time_point> deadline = {}, std::shared_ptr<const SourcePolicy> sources = {},
        bool wps=false, bool wpp=false,std::weak_ptr<CaptureTicket> ticket={},bool* replaced=nullptr);
    void prewarm() noexcept;
    bool decide(std::uint64_t job,bool accept) noexcept;
    DWORD reader_pid() const noexcept {return reader_pid_.load();}
    Phase phase(std::uint64_t job) const noexcept {
        return current_id_.load()==job ? phase_.load() : Phase::Queued;
    }
    bool limited_restore() const noexcept {return limited_.load();}
    bool warmed() noexcept { return scheduler_.warmed(); }
    [[nodiscard]] std::uint32_t recovery_sequence() const noexcept { return recovery_seq_.load(); }
    void cancel() noexcept;
    bool captured_version(std::uint64_t job,std::uint32_t sequence) noexcept {
        return scheduler_.captured_version(job,sequence);
    }
    void cancel_stale(std::uint64_t job, std::uint32_t sequence) noexcept;
    void shutdown() noexcept;
    [[nodiscard]] HWND window() const noexcept { return owner_.load(); }
private:
    void run(std::stop_token stop, HDESK desktop, std::unique_ptr<Clipboard> clipboard,bool use_reader_process);
    Report process(Clipboard& clipboard, const Request& request,reader::Client* reader);
    struct Pending {
        Request request;
        Snapshot snapshot;
        RenderedFragment fragment;
        Report report;
        Clock::time_point since;
    };
    std::optional<Pending> pending_;
    void resume(Clipboard& clipboard,reader::Client* client);
    ClipboardError recheck(Clipboard& clipboard,reader::Client* client,Pending& pending);
    std::expected<Snapshot,ClipboardError> read(Clipboard& clipboard,reader::Client* client,
                                                const Request& request,Report& report);
    void publish(Clipboard& clipboard,const Request& request,Snapshot& snapshot,
                 const RenderedFragment& fragment,Report& report,bool confirmed);
    std::atomic<std::uint64_t> decision_{},current_id_{};
    std::atomic<Phase> phase_{};
    std::atomic<DWORD> reader_pid_{};
    std::atomic<bool> limited_{};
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
