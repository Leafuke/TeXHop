#pragma once
#include <span>
#include <stop_token>
#include <string>

namespace texhop {
struct ZipPart { std::string name, data; };
// Names are supplied exclusively by the two internal document writers.
std::string stored_zip(std::span<const ZipPart> parts,std::stop_token stop);
}
