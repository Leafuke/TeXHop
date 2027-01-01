#pragma once
#include "core/render_model.hpp"

namespace texhop {
namespace omml { struct Node; }
[[nodiscard]] std::expected<void, ConvertCode> validate_fragment(
    const RenderOutput& output, const RenderControl& control, omml::Node* tree=nullptr);
}
