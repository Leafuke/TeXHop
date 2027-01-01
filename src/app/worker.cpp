#include "app/worker.hpp"
#include "app/capture.hpp"
#include "app/reader_client.hpp"
#include "core/selection.hpp"
#include "win32/clipboard.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace texhop {
namespace {
constexpr std::array<DWORD, 3> delays{10, 30, 80};

template<class Action>
void collect(const Request& r,Action action) noexcept {
    // Capture allocation or encoding failure must never change conversion.
    if (auto slot=r.ticket.lock();slot && !slot->failed) {
        try {action(slot->data);} catch (...) {slot->failed=true; slot->data.files={};}
    }
}
void finish_capture(const Request& r,const Report& report) noexcept {
    if (auto slot=r.ticket.lock()) slot->finish(report,r.stop);
}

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

Worker::Worker(Observer observer, HDESK desktop, std::unique_ptr<Clipboard> injected, Progress progress,
               bool use_reader_process)
    : observer_(std::move(observer)), progress_(std::move(progress)), wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!wake_) throw std::runtime_error("Unable to initialize worker");
    thread_ = std::jthread([this, desktop,use_reader_process, backend = std::move(injected)](std::stop_token stop) mutable {
        Report done;
        done.worker_stopped = true;
        try {
            run(stop,desktop,std::move(backend),use_reader_process);
        } catch (...) {
            done.worker_failed = true;
        }
        recovery_seq_.store(0);
        backup_.reset();
        reader_pid_=0;
        owner_.store(nullptr);
        observer_(std::move(done));
    });
}

Worker::~Worker() { shutdown(); }
std::uint64_t Worker::submit(Mode mode, std::uint32_t seq, std::optional<Clock::time_point> until,
                             std::shared_ptr<const SourcePolicy> sources,bool wps,bool wpp,
                             std::weak_ptr<CaptureTicket> ticket,bool* replaced) {
    const auto id = scheduler_.submit(mode, seq, until, std::move(sources),wps,wpp,std::move(ticket),replaced);
    if (id) SetEvent(wake_.get());
    return id;
}
bool Worker::decide(std::uint64_t job,bool accept) noexcept {
    auto key=job<<2;
    if (!job || !decision_.compare_exchange_strong(key,key|(accept ? 1u : 2u))) return false;
    SetEvent(wake_.get());
    return true;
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

void Worker::run(std::stop_token stop, HDESK desktop, std::unique_ptr<Clipboard> clipboard,bool use_reader_process) {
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
    reader::Client client;
    const bool isolated_read=!clipboard || use_reader_process;
    if (!clipboard) clipboard = std::make_unique<WinClipboard>(window.get());
    owner_.store(window.get());
    while (!stop.stop_requested()) {
        pump();
        if (!recovery_seq_.load()) backup_.reset();
        if (pending_) {
            resume(*clipboard,isolated_read?&client:nullptr);
            continue;
        }
        const auto request = scheduler_.take();
        if (!request) {
            if (const auto warm = scheduler_.take_warmup()) {
                if (isolated_read) { client.warm(); reader_pid_=client.pid(); }
                // Only the embedded scripts are cached, never a user's document.
                constexpr std::string_view page = "<p>$x$</p>";
                const DecodedHtml sample{page, page, page};
                scheduler_.finish_warmup(Converter{}.convert("$x$", {}, *warm, {}, &sample).has_value());
                continue;
            }
            if (client.running()) {
                const auto idle=GetTickCount64();
                wait_for_work(wake_.get(),60000);
                if (GetTickCount64()-idle>=60000) { client.close(); reader_pid_=0; }
            } else wait_for_work(wake_.get(),INFINITE);
            continue;
        }
        Report report;
        phase_=request->mode==Mode::Restore ? Phase::Publishing : Phase::Reading;
        current_id_.store(request->job_id);
        const auto began=Clock::now();
        const auto launches=client.restarts();
        const auto recovering=client.recovering();
        try {
            report = process(*clipboard,*request,isolated_read?&client:nullptr);
        } catch (...) {
            report.commit.job_id = request->job_id;
            report.commit.error = ClipboardError::PrepareFailed;
        }
        reader_pid_=client.pid();
        report.reader_restarted=recovering && client.restarts()!=launches && !client.recovering();
        report.started=request->submitted;
        report.queued=began-report.started;
        report.elapsed=Clock::now()-report.started;
        report.mode=request->mode;
        report.wps_requested=request->wps;
        report.wpp_requested=request->wpp;
        if (report.commit.written_seq) report.sequence=report.commit.written_seq;
        if (!report.sequence) report.sequence=request->request_seq;
        if (pending_) {
            pending_->report=report;
            report.awaiting_confirmation=true;
            decision_=request->job_id<<2;
            phase_=Phase::Confirming;
        } else {
            if (report.commit.error==ClipboardError::Expired && request->mode==Mode::Auto)
                report.commit.error=ClipboardError::TaskTimeout;
            if (request->mode==Mode::Auto && request->stop.stop_requested() &&
                report.commit.state==CommitState::Unchanged && scheduler_.superseded(request->job_id))
                report.commit.error=ClipboardError::Superseded;
            phase_=Phase::Idle;
            // Close the scheduler's cancellation window before delivering
            // data. A stop requested by cancel_stale must revoke the ticket.
            scheduler_.finish(request->job_id);
            finish_capture(*request,report);
        }
        observer_(std::move(report));
    }
}

std::expected<Snapshot,ClipboardError> Worker::read(Clipboard& clipboard,reader::Client* client,
                                                     const Request& request,Report& report) {
    phase_=Phase::Reading;
    const auto start = Clock::now();
    report.read_attempted=true;
    auto attempt_request=request;
    attempt_request.read_detail=&report.read_detail;
    const auto until=std::min(start+std::chrono::seconds(2),request.deadline.value_or(Clock::time_point::max()));
    auto attempt=[&]() -> std::expected<Snapshot,ClipboardError> {
        report.read_detail={};
        attempt_request.collect=!report.decision_attempted && !request.ticket.expired();
        if (!client) return clipboard.read(attempt_request);
        if (request.stop.stop_requested()) return std::unexpected(ClipboardError::Cancelled);
        if (request.deadline && Clock::now()>=*request.deadline) return std::unexpected(ClipboardError::Expired);
        if (clipboard.self_write(request)) return std::unexpected(ClipboardError::OwnWrite);
        if (client->recovering()) phase_=Phase::Recovering;
        return client->read(attempt_request,until);
    };
    auto snapshot = attempt();
    for (auto delay : delays) {
        if (snapshot || snapshot.error() != ClipboardError::Busy) break;
        wait_for_work(wake_.get(), delay);
        ++report.read_retries;
        snapshot = attempt();
    }
    const auto captured = Clock::now();
    report.read_time += captured - start;
    if (!snapshot && attempt_request.collect && request.mode==Mode::Manual &&
        (report.read_detail==ReadDetail::SourceUnknown || report.read_detail==ReadDetail::Excluded ||
         report.read_detail==ReadDetail::NotListed)) {
        if (snapshot.error()!=ClipboardError::Cancelled && snapshot.error()!=ClipboardError::Expired)
            if (auto slot=request.ticket.lock()) slot->deny_source();
        report.read_detail={}; // The refusal applies to capture, not the conversion result.
    }
    return snapshot;
}

Report Worker::process(Clipboard& clipboard, const Request& request,reader::Client* client) {
    Report report;
    report.commit.job_id = request.job_id;
    const auto enter = [&] { return scheduler_.begin_commit(request.job_id, Clock::now()); };
    if (request.mode == Mode::Restore) {
        const auto restore_start=Clock::now();
        report.publish_attempted=true;
        report.limited_restore=limited_.load();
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
    auto snapshot=read(clipboard,client,request,report);
    const auto captured=Clock::now();
    if (!snapshot) {
        report.commit.error = snapshot.error();
        switch (snapshot.error()) {
        case ClipboardError::Busy: case ClipboardError::ReadTimeout: case ClipboardError::ReaderFailed:
        case ClipboardError::ReadFailed: case ClipboardError::CloseFailed: case ClipboardError::ServicePaused:
        case ClipboardError::Expired: case ClipboardError::Cancelled: case ClipboardError::Stale:
            report.failure=FailureStage::Read; break;
        case ClipboardError::InvalidHtml: case ClipboardError::InvalidText: case ClipboardError::NoMath:
            report.failure=FailureStage::Selection; break;
        default: report.failure=FailureStage::Preflight;
        }
        return report;
    }
    phase_=Phase::Converting;
    report.sequence=snapshot->snapshot_seq;
    scheduler_.captured(request.job_id,report.sequence);
    if (request.stop.stop_requested()) {
        report.commit.error=ClipboardError::Cancelled;
        return report;
    }
    if (snapshot->capture_allowed)
        collect(request,[&](auto& data){data.input(*snapshot);});
    else if (auto slot=request.ticket.lock())
        slot->deny_source(); // Also prevents collecting generated formats.
    // Format inventory belongs only to the authorized ticket, never to recovery.
    snapshot->format_names={};
    snapshot->capture_allowed=false;
    if (snapshot->skipped!=ClipboardError::None) {
        report.commit.error=snapshot->skipped;
        report.failure=snapshot->dedicated || !snapshot->text_present ? FailureStage::Preflight : FailureStage::Selection;
        return report;
    }
    report.source_exe=std::move(snapshot->source_exe);
    report.rich_input=snapshot->has_html();
    report.risk=snapshot->risk;
    const auto preparing=Clock::now();
    report.selection_attempted=true;
    const auto input = prepare_selection(*snapshot);
    report.selection = Clock::now() - preparing;
    if (!input) { report.failure=FailureStage::Selection; report.commit.error = input.error(); return report; }
    Limits limits;
    limits.wps=request.wps;
    limits.wpp=request.wpp;
    limits.compare_sources=snapshot->has_html() && snapshot->needs_confirmation();
    if (request.deadline) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            *request.deadline - Clock::now());
        if (left.count() <= 0) {
            report.failure=FailureStage::Selection;
            report.commit.error = ClipboardError::Expired;
            return report;
        }
        limits.conversion_timeout = (std::min)(limits.conversion_timeout, left);
    }
    std::function<void()> signal;
    if (request.mode == Mode::Auto && progress_)
        signal = [&] { if (!request.stop.stop_requested()) progress_(request.job_id); };
    report.render_attempted=true;
    const auto render_limit=Clock::now()+limits.conversion_timeout;
    auto fragment = input->convert(limits, request.stop, signal, &report.times);
    if (!request.stop.stop_requested()) report.profile=inspection::profile(*input,fragment,limits);
    report.render_time = Clock::now() - captured;
    if (!fragment) {
        const std::string_view where=inspection::stage(fragment.error().code);
        report.failure=report.times.packaging ? FailureStage::Native :
                       report.times.checking ? FailureStage::Validation :
                       where=="selection" ? FailureStage::Selection :
                       where=="validation" ? FailureStage::Validation : FailureStage::Render;
        if (request.deadline && Clock::now() >= *request.deadline)
            report.commit.error = ClipboardError::Expired;
        else if (fragment.error().code==ConvertCode::LimitExceeded && Clock::now()>=render_limit)
            report.commit.error=ClipboardError::ConversionTimeout;
        else report.conversion_error = fragment.error();
        return report;
    }
    report.risk=publication_risk(*fragment,snapshot->risk);
    report.conversion.proof=fragment->report().proof;
    const bool confirm=report.risk!=FormatRisk::None || report.conversion.proof==SourceProof::UnicodeOnly;
    // Only an accepted direct rich result can waive an additional-format
    // warning. Pending confirmations must recheck the original observed risk.
    if (!confirm) snapshot->risk=FormatRisk::None;
    snapshot->manual_only=confirm;
    if (confirm && snapshot->has_html()) {
        // Validate the rich representation first. Never treat parse failures,
        // conflicts or existing math as permission to discard the rich view.
        if (fragment->report().preserved || !fragment->converted()) {
            report.failure=FailureStage::Selection;
            report.commit.error=ClipboardError::Embedded;
            collect(request,[&](auto& data){data.output(*fragment);});
            return report;
        }
        limits.conversion_timeout=std::chrono::duration_cast<std::chrono::milliseconds>(render_limit-Clock::now());
        if (limits.conversion_timeout.count()<=0) {
            report.failure=FailureStage::Render;
            collect(request,[&](auto& data){data.output(*fragment);});
            report.commit.error=ClipboardError::ConversionTimeout;
            return report;
        }
        const auto fallback_start=Clock::now();
        report.plain_fallback=true;
        auto plain=input->plain_candidate(*fragment,limits,request.stop);
        report.fallback_time=Clock::now()-fallback_start;
        report.render_time=Clock::now()-captured;
        if (!plain) {
            report.failure=FailureStage::Validation;
            if (report.profile) report.profile=inspection::profile(*input,plain,limits);
            if (request.stop.stop_requested()) report.commit.error=ClipboardError::Cancelled;
            else if (Clock::now()>=render_limit) report.commit.error=ClipboardError::ConversionTimeout;
            else report.conversion_error=plain.error();
            return report;
        }
        report.plain_eligible=true;
        fragment=std::move(plain);
        if (report.profile) report.profile=inspection::profile(*input,fragment,limits);
        report.render_time=Clock::now()-captured;
    }
    collect(request,[&](auto& data){data.output(*fragment);});
    report.rendered=true;
    report.formulas = fragment->converted();
    report.conversion = fragment->report();
    if (confirm) {
        report.commit.error=ClipboardError::NeedsConfirmation;
        if (request.mode==Mode::Manual && !request.stop.stop_requested() && report.formulas) {
            pending_.emplace(Pending{request,std::move(*snapshot),std::move(*fragment),{},Clock::now()});
        }
        return report;
    }
    publish(clipboard,request,*snapshot,*fragment,report,false);
    return report;
}

// Recheck privacy and the exact captured version, then release the fresh
// snapshot before allocating the independent publish and recovery blocks.
ClipboardError Worker::recheck(Clipboard& clipboard,reader::Client* client,Pending& pending) {
    const auto& original=pending.snapshot;
    auto check=pending.request;
    check.request_seq=original.snapshot_seq;
    const auto fresh=read(clipboard,client,check,pending.report);
    if (!fresh) return fresh.error();
    if (fresh->source_exe!=pending.report.source_exe) {
        if (auto slot=check.ticket.lock()) slot->deny_source();
    }
    if (fresh->snapshot_seq!=original.snapshot_seq || fresh->owner!=original.owner ||
        fresh->format_mask!=original.format_mask || fresh->risk!=original.risk ||
        fresh->original!=original.original || fresh->html_backup!=original.html_backup ||
        fresh->history_requested!=original.history_requested ||
        fresh->cloud_requested!=original.cloud_requested) return ClipboardError::Stale;
    return ClipboardError::None;
}

// Pending approval is an idle state. There is no open clipboard, IPC wait,
// nested modal loop or retained handle. A new job cancels and wakes us.
void Worker::resume(Clipboard& clipboard,reader::Client* client) {
    using namespace std::chrono_literals;
    auto& p=*pending_;
    auto& report=p.report;
    const auto now=Clock::now();
    const auto action=decision_.load()&3u;
    const auto left=std::chrono::ceil<std::chrono::milliseconds>(p.since+60s-now);
    if (!action && left>0ms && !p.request.stop.stop_requested()) {
        wait_for_work(wake_.get(),static_cast<DWORD>(left.count()));
        return;
    }
    decision_=0;
    report.decision_attempted=true;
    report.decision_time=now-p.since;
    report.failure=FailureStage::Confirmation;
    if (p.request.stop.stop_requested() || left<=0ms) report.commit.error=ClipboardError::ConfirmationExpired;
    else if (action!=1) report.commit.error=ClipboardError::Declined;
    else {
        report.manual_confirmed=true;
        p.request.deadline=std::min(p.request.deadline.value_or(Clock::time_point::max()),now+4s);
        report.failure=FailureStage::Recheck;
        report.commit.error=recheck(clipboard,client,p);
        if (report.commit.error==ClipboardError::None)
            publish(clipboard,p.request,p.snapshot,p.fragment,report,true);
    }
    report.elapsed=Clock::now()-report.started;
    if (report.commit.written_seq) report.sequence=report.commit.written_seq;
    scheduler_.finish(p.request.job_id);
    finish_capture(p.request,report);
    phase_=Phase::Idle;
    observer_(std::move(report));
    pending_.reset();
}

void Worker::publish(Clipboard& clipboard,const Request& request,Snapshot& snapshot,
                     const RenderedFragment& fragment,Report& report,bool confirmed) {
    phase_=Phase::Publishing;
    const auto converted=Clock::now();
    const auto enter=[&]{return scheduler_.begin_commit(request.job_id,Clock::now());};
    report.publish_attempted=true;
    report.limited_restore=confirmed || snapshot.limited_backup();
    const auto retry = [&] {
        if (report.publish_retries == delays.size()) return false;
        wait_for_work(wake_.get(),delays[report.publish_retries++]);
        return true;
    };
    report.commit = clipboard.commit(request,snapshot,fragment.html(),enter,retry,confirmed,
                                     fragment.wps(),fragment.wpp());
    report.failure=report.commit.error!=ClipboardError::None || report.commit.state!=CommitState::Published ?
                   FailureStage::Publish : FailureStage::Unset;
    report.publish_time = Clock::now() - converted;
    if (report.commit.state == CommitState::Published) {
        limited_.store(report.limited_restore);
        backup_.emplace(std::move(snapshot));
        recovery_seq_.store(report.commit.written_seq);
    }
}
} // namespace texhop
