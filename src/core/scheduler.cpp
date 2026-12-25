#include "core/scheduler.hpp"
#include <utility>

namespace texhop {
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
    if (active_ && !active_->committing) active_->source.request_stop();
}

std::uint64_t Scheduler::submit(Mode mode, std::uint32_t sequence,
                                std::optional<Clock::time_point> deadline,
                                std::shared_ptr<const SourcePolicy> sources) {
    if (!sequence) return 0;
    Job next;
    std::scoped_lock guard(lock_);
    invalidate_locked();
    next.request = {++counter_, mode, sequence, deadline, next.source.get_token(), std::move(sources)};
    next.request.submitted = Clock::now();
    queued_ = std::move(next);
    return counter_;
}

void Scheduler::cancel() noexcept {
    std::scoped_lock guard(lock_);
    invalidate_locked();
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

void Scheduler::finish(std::uint64_t id) noexcept {
    std::scoped_lock guard(lock_);
    if (active_ && active_->request.job_id == id) active_.reset();
}
} // namespace texhop
