#pragma once
#include <chrono>
#include <cstddef>

namespace texhop::budget {
// Per selection, in UTF-8. Valid UTF-16 cannot contain more code units than
// the corresponding UTF-8 byte count. The IPC array still stores wchar_t.
inline constexpr std::size_t input_bytes=1u<<20;
inline constexpr std::size_t output_bytes=8u<<20; // Each HTML fragment or native package.
inline constexpr std::size_t snapshot_bytes=10u<<20;
inline constexpr std::size_t formula_count=500;
inline constexpr std::size_t formula_bytes=30'000;
inline constexpr std::size_t xml_nodes=150'000;
inline constexpr std::size_t html_nodes=50'000;
inline constexpr std::size_t html_depth=96;
inline constexpr std::size_t math_depth=128;
inline constexpr auto conversion=std::chrono::milliseconds(2000);
inline constexpr auto read=std::chrono::milliseconds(2000);
inline constexpr auto automatic=std::chrono::seconds(4);
inline constexpr auto confirmation=std::chrono::seconds(60);
inline constexpr auto after_confirmation=std::chrono::seconds(4);
} // namespace texhop::budget
