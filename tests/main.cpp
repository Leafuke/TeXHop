#include "test.hpp"
#include <cstdio>

int main(int argc, char** argv) {
    int passed = 0;
    int failed = 0;
    for (const auto& [id, run] : test::cases()) {
        if (argc > 1 && id != argv[1] && !id.starts_with(std::string(argv[1]) + "_")) continue;
        try {
            run();
            std::printf("OK   %s\n", id.data());
            ++passed;
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "FAIL %s %s\n", id.data(), ex.what());
            ++failed;
        } catch (...) {
            std::fprintf(stderr, "FAIL %s unknown exception\n", id.data());
            ++failed;
        }
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed || !passed ? 1 : 0;
}
