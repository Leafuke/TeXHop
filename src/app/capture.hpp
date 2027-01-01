#pragma once

#include "app/diagnostics.hpp"
#include <array>
#include <atomic>

namespace texhop::diagnostics {
enum class Part : std::size_t { Text, Web, Formats, Html, Writer, Slides, Count };
constexpr std::size_t part_count=static_cast<std::size_t>(Part::Count);
constexpr std::array part_names{"input.txt","input.cfhtml","formats.json","output.html","output.docx","output.wpp.zip"};
using Choices=std::array<bool,part_count>;

struct Original {
    Event event;
    std::array<std::optional<std::string>,part_count> files;
    std::optional<std::pair<std::size_t,std::size_t>> selection;
    ClipboardError input_skip{};
    bool dedicated_math{};
    Clock::time_point finished{};
    void input(const Snapshot& s);
    void output(const RenderedFragment& result);
    auto& operator[](Part part) { return files[static_cast<std::size_t>(part)]; }
};
}

namespace texhop {
// A fresh ticket is created for one submission. The scheduler and worker
// hold only weak references. Dropping the UI owner revokes the capability.
// The worker is the sole writer until its release store.
struct CaptureTicket {
    diagnostics::Original data;
    std::atomic_bool complete{};
    bool failed{}, source_denied{};
    void deny_source() noexcept {
        if (complete.load(std::memory_order_relaxed)) return;
        failed=source_denied=true;
        data.files={};
        complete.store(true,std::memory_order_release);
    }
    void finish(const Report& report,std::stop_token stop={}) noexcept;
};
}

namespace texhop::diagnostics {
class CaptureSession {
public:
    enum class State { Idle, Waiting, Selected, Running, Ready, Rejected, Expired };
    static constexpr auto wait=std::chrono::seconds(60);
    static constexpr auto keep=std::chrono::minutes(5);
    bool arm(std::uint32_t baseline,Clock::time_point now) noexcept;
    void observe(std::uint32_t seq,bool own,Clock::time_point now) noexcept;
    std::weak_ptr<CaptureTicket> bind(Mode mode,std::uint32_t seq,Clock::time_point now);
    void poll(Clock::time_point now) noexcept;
    void discard(State state=State::Idle) noexcept;
    void cancel_pending() noexcept;
    State state() const noexcept {return state_;}
    bool watching() const noexcept {return state_==State::Waiting || state_==State::Selected;}
    bool active() const noexcept {return watching() || state_==State::Running || state_==State::Ready;}
    const char* rejected() const noexcept {return rejected_;}
    auto deadline() const noexcept {return until_;}
    std::shared_ptr<const Original> original(Clock::time_point now) noexcept;
private:
    std::shared_ptr<CaptureTicket> ticket_;
    Clock::time_point until_{};
    std::uint32_t version_{};
    State state_{};
    const char* rejected_{"cancelled"};
};
}
