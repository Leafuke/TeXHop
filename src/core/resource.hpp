#pragma once
#include <string_view>

namespace texhop {
// Borrowed, byte-exact view into the process image. No trailing NUL is assumed.
std::string_view resource(unsigned int id) noexcept;
}
