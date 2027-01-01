#pragma once
#include "app/worker.hpp"
#include <deque>

namespace texhop::diagnostics {
// Only this type may enter ordinary history or sanitized event exports. Do not add user
// strings, original offsets, owners, sequence numbers, handles or paths.
struct Event {
    Mode mode{};
    CommitState state{};
    ClipboardError clipboard{};
    bool close_failed{};
    std::optional<inspection::Profile> profile;
    long long total_ms{}, queue_ms{};
    std::optional<long long> read_ms, convert_ms, write_ms;
    unsigned read_retries{}, write_retries{};
    long long confirmation_ms{};
    std::optional<StartupTimes> startup;
    FormatRisk risk{};
    bool limited_restore{}, reader_restarted{};
    bool wps_requested{}, wps_published{}, wpp_requested{}, wpp_published{};
    std::size_t wps_count{}, wps_literal{}, first_wps_issue{};
    FailureStage failure{};
    ReadDetail read_detail{};
    bool decision_attempted{}, plain_fallback{}, new_html{}, text_written{};
    bool unicode_only{},plain_eligible{},manual_confirmed{};
    std::optional<long long> selection_us,load_us,render_us,validation_us,prepare_us,fallback_us;
    std::optional<long long> relative_ms;
    std::uint64_t ordinal{};
};
static_assert(std::is_trivially_copyable_v<Event>);
Event summarize(const Report& report) noexcept;
const char* stage(const Event& event) noexcept;
const char* detail(ReadDetail code) noexcept;
const char* reason(ClipboardError code) noexcept;
std::string details(const Event& event);

struct Entry {
    std::uint64_t id;
    Clock::time_point recorded;
    SYSTEMTIME local;
    Event event;
};

struct Activity {
    bool listening{},paused{},reader_online{},listener_failed{},skip_pending{},scope_invalid{};
    Mode mode{};
    unsigned notifications{}, ignored{}, submitted{}, replaced{}, completed{}, evicted{};
    unsigned self{}, duplicate{}, inactive{}, unavailable{}, skipped{}, lost{};
    bool operator==(const Activity&) const = default;
    void reset() noexcept {
        notifications=ignored=submitted=replaced=completed=evicted=0;
        self=duplicate=inactive=unavailable=skipped=lost=0;
    }
    bool available() const noexcept { return notifications || submitted || completed || ignored || replaced || lost; }
};

// UI thread only. An entry has no clipboard key and cannot be restored.
class History {
public:
    static constexpr auto lifetime=std::chrono::minutes(15);
    static constexpr std::size_t capacity=200;
    void start(Clock::time_point now) noexcept;
    void stop() noexcept { until_={}; }
    void clear(Clock::time_point now) noexcept;
    void expire(Clock::time_point now) noexcept;
    bool record(const Report&,Clock::time_point now);
    bool active(Clock::time_point now) const noexcept { return now<until_; }
    auto remaining(Clock::time_point now) const noexcept {
        return active(now) ? std::chrono::ceil<std::chrono::seconds>(until_-now) : std::chrono::seconds{};
    }
    Activity activity;
    bool session() const noexcept { return since_!=Clock::time_point{}; }
    const auto& entries() const noexcept { return entries_; }
private:
    std::deque<Entry> entries_;
    Clock::time_point since_{},until_{},origin_{};
    std::uint64_t next_{};
};
} // namespace texhop::diagnostics
