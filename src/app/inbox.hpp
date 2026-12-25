#pragma once
#include "app/diagnostics.hpp"
#include <array>
#include <utility>

namespace texhop {
// SPSC handoff. Use fixed storage so the completion path cannot allocate
// when announcing a worker failure. Coalesce wakeups, never the stop signal.
class ResultInbox {
public:
    static constexpr auto capacity=diagnostics::History::capacity;
    bool push(Report value) noexcept {
        std::scoped_lock lock(mutex_);
        const bool wake=!count_ && !stopped_ && !warning_;
        if (value.worker_stopped) stopped_.emplace(std::move(value));
        else {
            if (count_==capacity) {
                auto& oldest=reports_[head_];
                if (oldest.commit.state==CommitState::TextOnly || oldest.commit.state==CommitState::Unconfirmed)
                    warning_.emplace(std::move(oldest));
                advance();
            }
            reports_[(head_+count_)%capacity]=std::move(value);
            ++count_;
        }
        return wake;
    }
    std::optional<Report> pop() noexcept {
        std::scoped_lock lock(mutex_);
        if (warning_) return std::exchange(warning_,{});
        if (!count_) return std::exchange(stopped_,{});
        Report value=std::move(reports_[head_]);
        advance();
        return value;
    }
private:
    void advance() noexcept { head_=(head_+1)%capacity; --count_; }
    std::mutex mutex_;
    std::array<Report,capacity> reports_{};
    std::size_t head_{},count_{};
    std::optional<Report> stopped_,warning_;
};
} // namespace texhop
