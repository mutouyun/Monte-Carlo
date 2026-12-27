#pragma once

#include <cstdio>
#include <string>

namespace five_test {

inline int g_checks = 0;
inline int g_failures = 0;

inline void check(bool ok, const std::string& what) {
    ++g_checks;
    if (ok) {
        std::printf("  [PASS] %s\n", what.c_str());
    } else {
        ++g_failures;
        std::printf("  [FAIL] %s\n", what.c_str());
    }
}

inline int summary(const char* suite) {
    std::printf("\n%s: %s (%d checks, %d failures)\n", suite, g_failures == 0 ? "PASS" : "FAIL",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

}  // namespace five_test
