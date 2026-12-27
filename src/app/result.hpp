#pragma once
#include "app/language.hpp"
#include "app/worker.hpp"

namespace texhop {
// Only the tray thread owns this single, version-bound summary.
class RecentConversion {
public:
    const Report* get() const noexcept { return report_ ? &*report_ : nullptr; }
    bool expire(std::uint32_t sequence) noexcept;
    bool accept(const Report& report, std::uint64_t current, std::uint32_t sequence);
private:
    std::optional<Report> report_;
};

std::wstring problem_text(const ConvertReason& error);
std::wstring conversion_line(const Report& report, bool compact);
std::wstring describe(const Report& result);
Msg confirmation_warning(FormatRisk risk) noexcept;
std::wstring pending_copy_text(bool skip,std::chrono::system_clock::time_point deadline);
} // namespace texhop
