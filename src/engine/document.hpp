#pragma once
#include "engine/js_host.hpp"

namespace texhop::engine {
RenderOutput process_document(const Engine& js,std::string_view source,const Limits& limits,
                              const RenderControl& control);
} // namespace texhop::engine
