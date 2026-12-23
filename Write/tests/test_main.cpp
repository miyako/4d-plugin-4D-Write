// Minimal self-contained test runner (no third-party test framework).
#include "test.h"

#include <cstdio>

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

int gFailures = 0;

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 1024);              // a crash must not hide what came before
    int failedTests = 0;
    for (const auto& t : registry()) {
        if (argc > 1 && std::string(argv[1]) != t.name) continue;
        int before = gFailures;
        t.fn();
        bool ok = gFailures == before;
        if (!ok) ++failedTests;
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", t.name);
    }
    std::printf("%zu tests, %d failed\n", registry().size(), failedTests);
    return failedTests == 0 ? 0 : 1;
}
