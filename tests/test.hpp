#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test {
struct Case {
    std::string_view id;
    void (*run)();
};
inline std::vector<Case>& cases() {
    static std::vector<Case> all;
    return all;
}
struct Register {
    Register(std::string_view id, void (*run)()) { cases().push_back({id, run}); }
};
// Only locations and expressions are printed, never application data.
[[noreturn]] inline void fail(const char* file, int line, const char* expr) {
    throw std::runtime_error(std::string(file) + "(" + std::to_string(line) + "): " + expr);
}
}

#define TEST(name) static void test_##name(); \
    static ::test::Register register_##name(#name, test_##name); \
    static void test_##name()
#define CHECK(...) do { if (!(__VA_ARGS__)) ::test::fail(__FILE__, __LINE__, #__VA_ARGS__); } while(false)
