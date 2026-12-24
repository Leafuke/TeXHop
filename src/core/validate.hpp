#pragma once
#include "engine/quickjs_engine.hpp"

namespace texhop {
[[nodiscard]] std::expected<void, ConvertCode> validate_fragment(
    const engine::Output& output, const engine::Context& control);
}
