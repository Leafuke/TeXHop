#pragma once
#include <condition_variable>
#include <future>
#include <thread>
#include <utility>

namespace texhop::diagnostics {
// One local export dialog at a time. Replacing a pending preview releases its
// promise without joining on the UI thread. Tasks never capture HWND or this.
class ReportJobs final {
public:
    ReportJobs() : worker_([this] {
        for (;;) {
            std::unique_lock lock(mutex_);
            ready_.wait(lock,[this]{ return closed_ || next_.valid(); });
            if (closed_) return;
            auto job=std::move(next_);
            lock.unlock();
            job();
        }
    }) {}
    ~ReportJobs() {
        {
            std::scoped_lock guard(mutex_);
            closed_=true;
        }
        ready_.notify_one();
    }
    template<class F>
    auto submit(F action) {
        std::packaged_task<std::invoke_result_t<F>()> task(std::move(action));
        auto result=task.get_future();
        {
            std::scoped_lock guard(mutex_);
            next_=std::packaged_task<void()>([work=std::move(task)]() mutable { work(); });
        }
        ready_.notify_one();
        return result;
    }
private:
    std::condition_variable ready_;
    std::mutex mutex_;
    bool closed_{};
    std::packaged_task<void()> next_;
    std::jthread worker_;
};
}
