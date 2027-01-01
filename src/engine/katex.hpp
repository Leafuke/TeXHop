#pragma once
#include "core/math/render.hpp"
#include "engine/js_host.hpp"

namespace texhop::engine {
math::Equation equation(JSContext* ctx,std::wstring_view tex,bool display,bool dual,const RenderControl& control);
} // namespace texhop::engine
