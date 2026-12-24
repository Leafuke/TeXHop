#include "core/resource.hpp"
#include <windows.h>

namespace texhop {
std::string_view resource(unsigned int id) noexcept {
    auto instance = GetModuleHandleW(nullptr);
    auto info = FindResourceW(instance, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!info) return {};
    auto handle = LoadResource(instance, info);
    if (!handle) return {};
    auto ptr = static_cast<const char*>(LockResource(handle));
    if (!ptr) return {};
    return {ptr, SizeofResource(instance, info)};
}
}
