#pragma once
#include "app/worker.hpp"

namespace texhop::diagnostics {
// This is the only input type for retention and export. Do not add user
// strings, original offsets, owners, sequence numbers, handles or paths.
struct Event {
    Mode mode{};
    CommitState state{};
    ClipboardError clipboard{};
    bool close_failed{};
    std::optional<inspection::Profile> profile;
    long long total_ms{};
    std::optional<long long> read_ms, convert_ms, write_ms;
    unsigned read_retries{}, write_retries{};
};
static_assert(std::is_trivially_copyable_v<Event>);
Event summarize(const Report& report) noexcept;
const char* stage(const Event& event) noexcept;
const char* reason(ClipboardError code) noexcept;
std::string details(const Event& event);
} // namespace texhop::diagnostics
