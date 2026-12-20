#!/usr/bin/env bash
# Build and test the CUDA SM30 compatibility backend on Linux.
#
# Modes:
#   ./scripts/build_sm30.sh            host-only build + host tests + audit
#   ./scripts/build_sm30.sh --cuda     additionally build the SM30 device
#                                      targets (requires the pinned CUDA
#                                      10.1.x toolchain, e.g. inside
#                                      toolchain/)
#   ./scripts/build_sm30.sh --tests-only
#                                      skip configuration when only fixtures
#                                      and the audit should run
#
# The host-only path needs only cmake, ninja/make and a C++14 compiler; it
# never requires CUDA. The device path fails configuration unless the
# toolchain is CUDA 10.1.x (override: DLSS5VK_CUDA_STRICT_TOOLCHAIN=OFF).
set -euo pipefail

PORT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${PORT_DIR}/build"
BUILD_TYPE="${DLSS5VK_BUILD_TYPE:-Release}"
WANT_CUDA=0
if [[ "${1:-}" == "--cuda" ]]; then WANT_CUDA=1; fi

echo "== OpenDLSS-NR cuda-sm30 port =="
echo "port:      ${PORT_DIR}"
echo "build:     ${BUILD_DIR} (${BUILD_TYPE})"

CMAKE_BIN="${CMAKE_BIN:-cmake}"
if ! command -v "${CMAKE_BIN}" >/dev/null 2>&1; then
  echo "error: cmake not found (set CMAKE_BIN or install cmake)" >&2
  exit 2
fi

CONFIGURE_FLAGS=(-S "${PORT_DIR}" -B "${BUILD_DIR}"
                 -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"
                 -DDLSS5VK_BUILD_CUDA_SM30=$([[ ${WANT_CUDA} -eq 1 ]] && echo ON || echo OFF))

echo "== configure =="
"${CMAKE_BIN}" "${CONFIGURE_FLAGS[@]}"

echo "== build =="
"${CMAKE_BIN}" --build "${BUILD_DIR}" --parallel "${DLSS5VK_PARALLEL:-$(nproc)}"

echo "== test (ctest) =="
if [[ ${WANT_CUDA} -eq 1 ]]; then
  # Host suite, static audit, then the device suite (which requires the GPU).
  ctest --test-dir "${BUILD_DIR}" --output-on-failure -L host
  ctest --test-dir "${BUILD_DIR}" --output-on-failure -L audit
  ctest --test-dir "${BUILD_DIR}" --output-on-failure -L device
else
  ctest --test-dir "${BUILD_DIR}" --output-on-failure -L host
  ctest --test-dir "${BUILD_DIR}" --output-on-failure -L audit
fi

echo "== result =="
if [[ ${WANT_CUDA} -eq 1 ]]; then
  echo "host + audit + device suites passed."
else
  echo "host + audit suites passed (device targets were not built; pass --cuda)."
fi
