/* Host test runner. Usage: nr_sm30_host_tests <suite|all> <fixtureDir>
 * Suites: numerics, f13, layout, oracle, all. Fixture layout:
 *   <fixtureDir>/numerics.bin
 *   <fixtureDir>/browser-silu-observed.bin
 *   <fixtureDir>/f13/ ...six gemm case files
 */
#include <cstdio>
#include <cstring>
#include <string>

#include "test_main.h"

namespace nrtest {
Reporter* g_reporter = nullptr;  /* single definition; suites set it transiently */
bool runNumerics(const std::string& fixtureDir);
bool runF13(const std::string& fixtureDir);
bool runLayout();
bool runOracle(const std::string& fixtureDir);
}  // namespace nrtest

int main(int argc, char** argv) {
  std::string suite = argc > 1 ? argv[1] : "all";
  std::string fixtureDir = argc > 2 ? argv[2] : "tests/fixtures";
  bool ok = true;
  if (suite == "numerics" || suite == "all") ok &= nrtest::runNumerics(fixtureDir);
  if (suite == "f13" || suite == "all") ok &= nrtest::runF13(fixtureDir);
  if (suite == "layout" || suite == "all") ok &= nrtest::runLayout();
  if (suite == "oracle" || suite == "all") ok &= nrtest::runOracle(fixtureDir);
  if (!ok) std::fprintf(stderr, "HOST TESTS FAILED (suite: %s)\n", suite.c_str());
  return ok ? 0 : 1;
}
