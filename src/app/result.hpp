#pragma once
#include "app/language.hpp"
#include "app/worker.hpp"

namespace texhop {
std::wstring problem_text(const ConvertReason& error);
std::wstring conversion_line(const Report& report, bool compact);
std::wstring describe(const Report& result);
} // namespace texhop
