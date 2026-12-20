/* Minimal dependency-free test framework for the SM30 port's host tests. */
#ifndef NR_SM30_TEST_MAIN_H
#define NR_SM30_TEST_MAIN_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace nrtest {

struct Reporter {
  const char* suite = "?";
  size_t checks = 0, failures = 0, printed = 0;
  void fail(const char* file, int line, const std::string& message) {
    ++failures;
    if (printed++ < 8) {
      std::fprintf(stderr, "  FAIL %s:%d  %s\n", file, line, message.c_str());
    } else if (printed == 9) {
      std::fprintf(stderr, "  ... further failures suppressed ...\n");
    }
  }
  bool finish() {
    std::printf("%-28s checks=%zu failures=%zu -> %s\n", suite, checks, failures,
                failures ? "FAILED" : "passed");
    return failures == 0;
  }
};

extern Reporter* g_reporter;

inline void checkImpl(bool condition, const char* file, int line, const std::string& message) {
  ++g_reporter->checks;
  if (!condition) g_reporter->fail(file, line, message);
}

inline void checkBitsImpl(uint32_t actual, uint32_t expected, const char* file, int line,
                          const std::string& what) {
  ++g_reporter->checks;
  if (actual != expected) {
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%s: got 0x%08x expected 0x%08x", what.c_str(), actual,
                  expected);
    g_reporter->fail(file, line, buffer);
  }
}

}  // namespace nrtest

#define NR_CHECK(condition) nrtest::checkImpl((condition), __FILE__, __LINE__, #condition)
#define NR_CHECK_MSG(condition, message) nrtest::checkImpl((condition), __FILE__, __LINE__, (message))
#define NR_CHECK_BITS(actual, expected, what) \
  nrtest::checkBitsImpl((uint32_t)(actual), (uint32_t)(expected), __FILE__, __LINE__, (what))

#endif /* NR_SM30_TEST_MAIN_H */
