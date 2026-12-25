#include "app/worker.hpp"
#include "core/selection.hpp"
#include "win32/clipboard.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace texhop {
namespace {
constexpr std::array<DWORD, 3> delays{10, 30, 80};

struct OwnerState {
    std::atomic<std::uint32_t>& recovery;
    HANDLE wake;
};

LRESULT CALLBACK owner_proc(HWND window, UINT msg, WPARAM w, LPARAM l) noexcept {
    if (msg == WM_NCCREATE) {
        auto* data = reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
    } else if (msg == WM_DESTROYCLIPBOARD) {
        // EmptyClipboard may call back synchronously during our own restore.
        // Invalidate only the key here, never free memory on a reentrant stack.
        auto* owner = reinterpret_cast<OwnerState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (owner) {
            owner->recovery.store(0);
            SetEvent(owner->wake);
        }
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

void pump() noexcept {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

// Wait for a new request/cancel signal or a window message, not a polling loop.
void wait_for_work(HANDLE event, DWORD duration) {
    const auto start = GetTickCount64();
    DWORD left = duration;
    for (;;) {
        DWORD result = MsgWaitForMultipleObjectsEx(1, &event, left, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED) throw std::runtime_error("Worker wait failed");
        if (result != WAIT_OBJECT_0 + 1) break;
        pump();
        if (duration == INFINITE) return;
        const auto elapsed = GetTickCount64() - start;
        if (elapsed >= duration) break;
        left = duration - static_cast<DWORD>(elapsed);
    }
}
}

Worker::Worker(Observer observer, HDESK desktop, std::unique_ptr<Clipboard> injected, Progress progress)
    : observer_(std::move(observer)), progress_(std::move(progress)), wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!wake_) throw std::runtime_error("Unable to initialize worker");
    thread_ = std::jthread([this, desktop, backend = std::move(injected)](std::stop_token stop) mutable {
        Report done;
        done.worker_stopped = true;
        try {
            run(stop, desktop, std::move(backend));
        } catch (...) {
            done.worker_failed = true;
        }
        recovery_seq_.store(0);
        backup_.reset();
        owner_.store(nullptr);
        observer_(done);
    });
}

Worker::~Worker() { shutdown(); }
std::uint64_t Worker::submit(Mode mode, std::uint32_t seq, std::optional<Clock::time_point> until,
                             std::shared_ptr<const SourcePolicy> sources) {
    const auto id = scheduler_.submit(mode, seq, until, std::move(sources));
    if (id) SetEvent(wake_.get());
    return id;
}
void Worker::prewarm() noexcept {
    scheduler_.request_warmup();
    SetEvent(wake_.get());
}
void Worker::cancel() noexcept {
    scheduler_.cancel();
    SetEvent(wake_.get());
}
void Worker::cancel_stale(std::uint64_t job, std::uint32_t sequence) noexcept {
    if (scheduler_.cancel_stale(job, sequence)) SetEvent(wake_.get());
}
void Worker::shutdown() noexcept {
    thread_.request_stop();
    cancel();
}

void Worker::run(std::stop_token stop, HDESK desktop, std::unique_ptr<Clipboard> clipboard) {
    if (desktop && !SetThreadDesktop(desktop)) throw std::runtime_error("Private desktop unavailable");
    static const auto registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = owner_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"TeXHop.ClipboardOwner";
        return RegisterClassW(&wc);
    }();
    if (!registered) throw std::runtime_error("Unable to register clipboard window");
    OwnerState state{recovery_seq_, wake_.get()};
    wil::unique_hwnd window(CreateWindowExW(0, MAKEINTATOM(registered), L"TeXHop.Clipboard", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), &state));
    if (!window) throw std::runtime_error("Unable to create clipboard window");
    if (!clipboard) clipboard = std::make_unique<WinClipboard>(window.get());
    owner_.store(window.get());
    while (!stop.stop_requested()) {
        pump();
        if (!recovery_seq_.load()) backup_.reset();
        const auto request = scheduler_.take();
        if (!request) {
            if (const auto warm = scheduler_.take_warmup()) {
                // Only the embedded scripts are cached, never a user's document.
                constexpr std::string_view page = "<p>$x$</p>";
                const DecodedHtml sample{page, page, page};
                scheduler_.finish_warmup(Converter{}.convert("$x$", {}, *warm, {}, &sample).has_value());
                continue;
            }
            wait_for_work(wake_.get(), INFINITE);
            continue;
        }
        Report report;
        const auto began=Clock::now();
        try {
            report = process(*clipboard, *request);
        } catch (...) {
            report.commit.job_id = request->job_id;
            report.commit.error = ClipboardError::PrepareFailed;
        }
        report.started=request->submitted;
        report.queued=began-report.started;
        report.elapsed=Clock::now()-report.started;
        report.mode=request->mode;
        if (report.commit.written_seq) report.sequence=report.commit.written_seq;
        if (!report.sequence) report.sequence=request->request_seq;
        scheduler_.finish(request->job_id);
        observer_(report);
    }
}

Report Worker::process(Clipboard& clipboard, const Request& request) {
    Report report;
    report.commit.job_id = request.job_id;
    const auto enter = [&] { return scheduler_.begin_commit(request.job_id, Clock::now()); };
    if (request.mode == Mode::Restore) {
        const auto restore_start=Clock::now();
        report.publish_attempted=true;
        const auto attempt = [&]() -> CommitResult {
            if (!backup_ || recovery_seq_.load() != request.request_seq)
                return {request.job_id, ClipboardError::Stale};
            return clipboard.restore(request, *backup_, enter);
        };
        report.commit = attempt();
        for (auto delay : delays) {
            if (report.commit.error != ClipboardError::Busy) break;
            wait_for_work(wake_.get(), delay);
            ++report.publish_retries;
            report.commit = attempt();
        }
        report.publish_time=Clock::now()-restore_start;
        if (report.commit.state != CommitState::Unchanged ||
            report.commit.error == ClipboardError::Stale) {
            recovery_seq_.store(0);
            backup_.reset();
        }
        return report;
    }
    const auto start = Clock::now();
    report.read_attempted=true;
    auto snapshot = clipboard.read(request);
    for (auto delay : delays) {
        if (snapshot || snapshot.error() != ClipboardError::Busy) break;
        wait_for_work(wake_.get(), delay);
        ++report.read_retries;
        snapshot = clipboard.read(request);
    }
    const auto captured = Clock::now();
    report.read_time = captured - start;
    if (!snapshot) {
        report.commit.error = snapshot.error();
        return report;
    }
    report.sequence=snapshot->snapshot_seq;
    scheduler_.captured(request.job_id,report.sequence);
    if (request.stop.stop_requested()) {
        report.commit.error=ClipboardError::Cancelled;
        return report;
    }
    report.source_exe=std::move(snapshot->source_exe);
    report.rich_input=snapshot->has_html();
    const auto input = prepare_selection(*snapshot);
    report.selection = Clock::now() - captured;
    if (!input) { report.commit.error = input.error(); return report; }
    Limits limits;
    if (request.deadline) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            *request.deadline - Clock::now());
        if (left.count() <= 0) {
            report.commit.error = ClipboardError::Expired;
            return report;
        }
        limits.conversion_timeout = (std::min)(limits.conversion_timeout, left);
    }
    std::function<void()> signal;
    if (request.mode == Mode::Auto && progress_)
        signal = [&] { if (!request.stop.stop_requested()) progress_(request.job_id); };
    report.render_attempted=true;
    auto fragment = input->convert(limits, request.stop, signal, &report.times);
    if (!request.stop.stop_requested()) report.profile=inspection::profile(*input,fragment);
    report.render_time = Clock::now() - captured;
    if (!fragment) {
        if (request.deadline && Clock::now() >= *request.deadline)
            report.commit.error = ClipboardError::Expired;
        else report.conversion_error = fragment.error();
        return report;
    }
    const auto converted = Clock::now();
    report.rendered=true;
    report.formulas = fragment->converted();
    report.conversion = fragment->report();
    const auto commit = [&] {
        return clipboard.commit(request, *snapshot, fragment->html(), enter);
    };
    report.publish_attempted=true;
    report.commit = commit();
    for (const auto delay : delays) {
        if (report.commit.error != ClipboardError::Busy || report.commit.close_failed) break;
        wait_for_work(wake_.get(), delay);
        ++report.publish_retries;
        report.commit = commit();
    }
    report.publish_time = Clock::now() - converted;
    if (report.commit.state == CommitState::Published) {
        backup_.emplace(std::move(*snapshot));
        recovery_seq_.store(report.commit.written_seq);
    }
    return report;
}
} // namespace texhop
