/* Device test runner. Usage: nr_sm30_device_tests <suite|all> <fixtureDir>
 * Compiled only when a CUDA toolchain is configured; registered with the
 * ctest label `device`.
 */
#include <cstdio>
#include <string>

#include "test_main.h"

namespace nrtest {
bool runDeviceNumerics(const std::string& fixtureDir);
bool runDeviceF13(const std::string& fixtureDir);
bool runDeviceBlock0Parity(const std::string& fixtureDir);
}  // namespace nrtest

int main(int argc, char** argv) {
  std::string suite = argc > 1 ? argv[1] : "all";
  std::string fixtureDir = argc > 2 ? argv[2] : "tests/fixtures";
  bool ok = true;
  if (suite == "numerics" || suite == "all") ok &= nrtest::runDeviceNumerics(fixtureDir);
  if (suite == "f13" || suite == "all") ok &= nrtest::runDeviceF13(fixtureDir);
  if (suite == "block0" || suite == "all") ok &= nrtest::runDeviceBlock0Parity(fixtureDir);
  if (!ok) std::fprintf(stderr, "DEVICE TESTS FAILED (suite: %s)\n", suite.c_str());
  return ok ? 0 : 1;
}
