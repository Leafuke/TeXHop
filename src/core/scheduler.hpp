#pragma once
#include "core/clipboard.hpp"

#include <mutex>

namespace texhop {

using Clock = std::chrono::steady_clock;
class OnceGate;

// WM_CLIPBOARDUPDATE signals a change, not a FIFO entry. Always sample the
// current sequence, including changes that are eventually rejected by policy.
class AutoGate {
    std::uint32_t seen_{};
public:
    enum class Decision { Ignore, Convert, Skip, Unavailable };
    bool start(std::uint32_t baseline) noexcept { seen_ = baseline; return baseline != 0; }
    bool take(std::uint32_t seq, bool own) noexcept {
        if (!seq || seq == seen_) return false;
        seen_ = seq;
        return !own;
    }
    Decision observe(std::uint32_t seq, bool own, bool captured, OnceGate& skip,
                     Clock::time_point now) noexcept;
};

// The UI thread arms this for one conversion in manual mode or one skip
// in automatic mode. Mode changes always disarm it.
class OnceGate {
public:
    static constexpr auto timeout = std::chrono::seconds(30);
    enum class Decision { Ignore, Take, Expired, Unavailable };

    bool arm(std::uint32_t baseline, Clock::time_point now) noexcept;
    void reset() noexcept { baseline_ = 0; }
    [[nodiscard]] bool armed() const noexcept { return baseline_ != 0; }
    [[nodiscard]] Clock::time_point deadline() const noexcept { return deadline_; }
    Decision observe(std::uint32_t seq, bool own, Clock::time_point now) noexcept;
private:
    std::uint32_t baseline_{};
    Clock::time_point deadline_{};
};

// Cross-thread hand-off. No Win32 calls or JS execution run under this lock.
// Every cancellation source is private to the job it was issued for.
struct JobOptions {
    std::optional<Clock::time_point> deadline;
    std::shared_ptr<const SourcePolicy> sources;
    bool wps{}, wpp{};
    std::weak_ptr<CaptureTicket> ticket;
};
class Scheduler {
public:
    [[nodiscard]] std::uint64_t submit(Mode mode, std::uint32_t sequence,
        JobOptions options={},bool* replaced=nullptr);
    void cancel() noexcept;
    void request_warmup() noexcept;
    [[nodiscard]] std::optional<std::stop_token> take_warmup();
    void finish_warmup(bool completed) noexcept;
    [[nodiscard]] bool warmed() noexcept;
    [[nodiscard]] std::optional<Request> take() noexcept;
    [[nodiscard]] bool begin_commit(std::uint64_t id, Clock::time_point now) noexcept;
    void captured(std::uint64_t id, std::uint32_t sequence) noexcept;
    bool captured_version(std::uint64_t id,std::uint32_t sequence) noexcept;
    bool cancel_stale(std::uint64_t id, std::uint32_t sequence) noexcept;
    bool superseded(std::uint64_t id) noexcept;
    void finish(std::uint64_t id) noexcept;
private:
    struct Job {
        Request request;
        std::stop_source source;
        bool committing{};
        std::uint32_t snapshot{};
    };
    void invalidate_locked() noexcept;
    std::mutex lock_;
    std::uint64_t counter_{};
    bool warm_pending_{}, warmed_{};
    std::optional<std::stop_source> warming_;
    std::optional<Job> active_;
    std::optional<Job> queued_;
};
}
