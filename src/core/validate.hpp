#pragma once
#include "engine/quickjs_engine.hpp"

namespace texhop {
namespace omml { struct Node; }
[[nodiscard]] std::expected<void, ConvertCode> validate_fragment(
    const engine::Output& output, const engine::Context& control, omml::Node* tree=nullptr);
}
