#include "core/scheduler.hpp"
#include <utility>

namespace texhop {
AutoGate::Decision AutoGate::observe(std::uint32_t seq, bool own, bool captured,
                                     OnceGate& skip, Clock::time_point now) noexcept {
    if (!seq) {
        skip.reset();
        return Decision::Unavailable;
    }
    // Remember the version even when skipping. Delayed rendering of a snapshot
    // already bound to the current job must not use the next-copy request.
    if (!take(seq,own) || captured) return Decision::Ignore;
    if (skip.observe(seq,false,now)==OnceGate::Decision::Take) return Decision::Skip;
    return Decision::Convert;
}

bool OnceGate::arm(std::uint32_t baseline, Clock::time_point now) noexcept {
    baseline_ = baseline;
    deadline_ = now + timeout;
    return armed();
}

OnceGate::Decision OnceGate::observe(std::uint32_t seq, bool own, Clock::time_point now) noexcept {
    if (!armed()) return Decision::Ignore;
    if (now >= deadline_) { reset(); return Decision::Expired; }
    if (!seq) { reset(); return Decision::Unavailable; }
    if (seq == baseline_ || own) return Decision::Ignore;
    reset();
    return Decision::Take;
}

void Scheduler::invalidate_locked() noexcept {
    queued_.reset();
    warm_pending_ = false;
    if (warming_) warming_->request_stop();
    if (active_ && !active_->committing) active_->source.request_stop();
}

std::uint64_t Scheduler::submit(Mode mode, std::uint32_t sequence,
                                std::optional<Clock::time_point> deadline,
                                std::shared_ptr<const SourcePolicy> sources,bool wps,bool wpp,std::weak_ptr<CaptureTicket> ticket,bool* replaced) {
    if (!sequence) return 0;
    Job next;
    std::scoped_lock guard(lock_);
    if (replaced) *replaced=queued_.has_value();
    invalidate_locked();
    next.request = {++counter_, mode, sequence, deadline, next.source.get_token(), std::move(sources)};
    next.request.wps=wps && mode!=Mode::Restore;
    next.request.wpp=wpp && mode!=Mode::Restore;
    if (mode!=Mode::Restore) next.request.ticket=std::move(ticket);
    next.request.submitted = Clock::now();
    if (mode==Mode::Auto) {
        const auto limit=next.request.submitted+std::chrono::seconds(4);
        if (!deadline || limit<*deadline) next.request.deadline=limit;
    }
    queued_ = std::move(next);
    return counter_;
}

void Scheduler::cancel() noexcept {
    std::scoped_lock guard(lock_);
    invalidate_locked();
}

// Claim only when idle, under the same lock as real requests. The warmup
// never consumes an ID or takes the place of an actual copy.
void Scheduler::request_warmup() noexcept {
    std::scoped_lock guard(lock_);
    if (!warmed_ && !queued_) warm_pending_ = true;
}
std::optional<std::stop_token> Scheduler::take_warmup() {
    std::scoped_lock guard(lock_);
    if (!warm_pending_ || warmed_ || warming_ || queued_ || active_) return {};
    warm_pending_ = false;
    return warming_.emplace().get_token();
}
void Scheduler::finish_warmup(bool completed) noexcept {
    std::scoped_lock guard(lock_);
    warming_.reset();
    if (completed) {
        warmed_ = true;
        warm_pending_ = false;
    }
}
bool Scheduler::warmed() noexcept {
    std::scoped_lock guard(lock_);
    return warmed_;
}

std::optional<Request> Scheduler::take() noexcept {
    std::scoped_lock guard(lock_);
    if (active_ || !queued_) return std::nullopt;
    active_ = std::exchange(queued_, std::nullopt);
    return active_->request;
}

bool Scheduler::begin_commit(std::uint64_t id, Clock::time_point now) noexcept {
    std::scoped_lock guard(lock_);
    if (!active_ || active_->committing) return false;
    const auto& req = active_->request;
    if (id != req.job_id || req.stop.stop_requested() ||
        (req.deadline && now >= *req.deadline)) return false;
    active_->committing = true;
    return true;
}

void Scheduler::captured(std::uint64_t id, std::uint32_t sequence) noexcept {
    std::scoped_lock guard(lock_);
    if (active_ && active_->request.job_id==id) active_->snapshot=sequence;
}

bool Scheduler::captured_version(std::uint64_t id,std::uint32_t sequence) noexcept {
    std::scoped_lock guard(lock_);
    return id && sequence && active_ && active_->request.job_id==id &&
           !active_->request.stop.stop_requested() && active_->snapshot==sequence;
}

bool Scheduler::cancel_stale(std::uint64_t id, std::uint32_t sequence) noexcept {
    std::scoped_lock guard(lock_);
    // During delayed rendering the system can legitimately change the sequence.
    // Only the captured version can be compared with a later notification.
    if (!active_ || active_->request.job_id!=id || active_->committing ||
        !active_->snapshot || active_->snapshot==sequence) return false;
    return active_->source.request_stop();
}

bool Scheduler::superseded(std::uint64_t id) noexcept {
    std::scoped_lock guard(lock_);
    return counter_>id;
}

void Scheduler::finish(std::uint64_t id) noexcept {
    std::scoped_lock guard(lock_);
    if (active_ && active_->request.job_id == id) active_.reset();
}
} // namespace texhop
