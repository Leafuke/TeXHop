#pragma once
#include "core/render_model.hpp"

namespace texhop::math {
// Only the facts required to evaluate vendor diagnostics. No JS exception,
// source pointer or mutable macro state escapes the individual call.
struct Diagnostic {
    enum class Kind { TextInMath, UnknownSymbol };
    Kind kind;
    wchar_t value;
    std::size_t offset; // UTF-16, in the prepared expression
};
struct FormulaResult {
    std::string markup;
    std::string visual; // Transient, only to check an existing dual representation
};
using Equation=std::expected<FormulaResult,ConvertCode>;
Equation validate(std::wstring_view prepared,bool display,bool dual,std::string_view raw,
                  const std::vector<Diagnostic>& diagnostics,const RenderControl& control);
} // namespace texhop::math
