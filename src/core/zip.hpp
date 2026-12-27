#pragma once
#include <span>
#include <stop_token>
#include <string>
#include <string_view>

namespace texhop {
struct ZipPart { std::string name, data; };
// Names are supplied exclusively by internal writers.
struct ZipView { std::string_view name, data; };
std::string zip_views(std::span<const ZipView> parts,std::stop_token stop);
std::string stored_zip(std::span<const ZipPart> parts,std::stop_token stop);
}
