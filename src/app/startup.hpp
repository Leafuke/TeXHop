#pragma once
#include "app/preferences.hpp"
#include <atomic>
#include <chrono>
#include <utility>

namespace texhop {
// No pointers in posted messages. Reopening a dialog or moving on to a new
// request invalidates old callbacks even if Windows reuses the same HWND.
class StartupRequest {
    using Clock=std::chrono::steady_clock;
    struct Signal {
        HWND window{};
        UINT_PTR generation{};
        std::atomic_bool ready{};
        void notify() noexcept {
            if (!ready.exchange(true)) PostMessageW(window,completed,generation,0);
        }
    };
public:
    static constexpr UINT completed=WM_APP+11;
    static constexpr auto timeout=std::chrono::seconds(3);
    bool pending() const noexcept { return operation_!=nullptr; }
    bool start(HWND window,std::shared_ptr<LoginOperation> operation) noexcept {
        if (!operation || pending()) return false;
        static thread_local UINT_PTR next=0x4100;
        const auto id=++next;
        if (!SetTimer(window,id,static_cast<UINT>(std::chrono::milliseconds(timeout).count()),nullptr))
            return false;
        window_=window;
        generation_=id;
        until_=Clock::now()+timeout;
        operation_=std::move(operation);
        // Defer even the initial lookup until after dialog creation.
        if (PostMessageW(window,completed,id,0)) return true;
        cancel();
        return false;
    }
    bool handles(UINT message,WPARAM id) const noexcept {
        return pending() && id==generation_ && (message==completed || message==WM_TIMER);
    }
    std::optional<Login> receive(UINT message,WPARAM id,Clock::time_point now=Clock::now()) noexcept try {
        if (!handles(message,id)) return {};
        if (advancing_) {
            deferred_=true;
            expired_|=now>=until_;
            return {};
        }
        if (now>=until_) {
            cancel();
            return Login::Unavailable;
        }
        if (message!=completed || (signal_ && !signal_->ready.load())) return {};
        auto current=operation_;
        signal_=std::make_shared<Signal>();
        signal_->window=window_;
        signal_->generation=generation_;
        const LoginOperation::Wake wake=[weak=std::weak_ptr{signal_}]() noexcept {
            if (auto signal=weak.lock()) signal->notify();
        };
        advancing_=true;
        deferred_=false;
        expired_=false;
        const auto state=current->advance(wake,until_);
        advancing_=false;
        if (!handles(message,id)) return {};
        if (expired_ || Clock::now()>=until_) {
            cancel();
            return Login::Unavailable;
        }
        if (state) clear();
        else if (deferred_ && signal_->ready.load()) PostMessageW(window_,completed,id,0);
        return state;
    } catch (...) {
        cancel();
        return Login::Unavailable;
    }
    void cancel() noexcept {
        if (auto retired=clear()) retired->cancel();
    }
private:
    std::shared_ptr<LoginOperation> clear() noexcept {
        if (window_) KillTimer(window_,generation_);
        signal_.reset();
        window_=nullptr;
        return std::exchange(operation_,{});
    }
    HWND window_{};
    UINT_PTR generation_{};
    Clock::time_point until_{};
    bool advancing_{}, deferred_{}, expired_{};
    std::shared_ptr<Signal> signal_;
    std::shared_ptr<LoginOperation> operation_;
};
}
