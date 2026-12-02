#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace host_test {

struct Counters {
    int passed = 0;
    int failed = 0;
};

inline Counters& counters() {
    static Counters c;
    return c;
}

inline void record(bool ok, const char* expr, const char* file, int line) {
    if (ok) {
        ++counters().passed;
    } else {
        ++counters().failed;
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
}

template <typename A, typename B>
inline void recordEq(const A& actual, const B& expected,
                     const char* aExpr, const char* eExpr,
                     const char* file, int line) {
    if (actual == expected) {
        ++counters().passed;
    } else {
        ++counters().failed;
        std::fprintf(stderr, "FAIL %s:%d: %s == %s\n", file, line, aExpr, eExpr);
    }
}

inline void recordStrEq(const char* actual, const char* expected,
                        const char* aExpr, const char* file, int line) {
    bool ok = (actual && expected && std::strcmp(actual, expected) == 0);
    if (ok) {
        ++counters().passed;
    } else {
        ++counters().failed;
        std::fprintf(stderr, "FAIL %s:%d: %s == \"%s\" (got \"%s\")\n",
                     file, line, aExpr, expected ? expected : "(null)",
                     actual ? actual : "(null)");
    }
}

inline int finish(const char* suiteName) {
    const Counters& c = counters();
    if (c.failed != 0) {
        std::fprintf(stderr, "[%s] FAILED: %d passed, %d failed\n",
                     suiteName, c.passed, c.failed);
        return 1;
    }
    std::printf("[%s] PASS: %d checks\n", suiteName, c.passed);
    return 0;
}

}  // namespace host_test

#define CHECK(expr) ::host_test::record(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) \
    ::host_test::recordEq((actual), (expected), #actual, #expected, __FILE__, __LINE__)
#define CHECK_STREQ(actual, expected) \
    ::host_test::recordStrEq((actual), (expected), #actual, __FILE__, __LINE__)
