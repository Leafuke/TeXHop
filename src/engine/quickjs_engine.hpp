#pragma once
#include "core/render_model.hpp"

namespace texhop::engine {
RenderResult render(std::string_view markdown,const Limits& limits,RenderControl& control);
// B02 calls the native bridge with a small, fixed identity function from RCDATA.
bool check_bridge(std::string_view value) noexcept;
} // namespace texhop::engine
