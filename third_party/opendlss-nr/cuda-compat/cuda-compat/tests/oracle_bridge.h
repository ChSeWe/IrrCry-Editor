/* Bridge exposing the vendored upstream oracle (ref::) to the tests. */
#ifndef NR_SM30_ORACLE_BRIDGE_H
#define NR_SM30_ORACLE_BRIDGE_H

#include <cstdint>
#include <vector>

#include "../src/model/model_layout.h"
#include "../src/numeric/upstream_oracle.h"

namespace nrtest {

using nrsm30::ByteSpan;

inline float oracleFp8Domain(float value) { return ref::fp8Domain(value); }
inline float oracleMpCubicSilu(float value) { return ref::mpCubicSilu(value); }
inline float oracleRoundF16(float value) { return ref::roundF16(value); }
inline float oracleAdaFp8Fdpa16(const float* a, const float* b, int count, float acc) {
  return ref::adaFp8Fdpa16(a, b, count, acc);
}
inline float oracleAdaF16Fdpa8(const float* a, const float* b, int count, float acc) {
  return ref::adaF16Fdpa8(a, b, count, acc);
}

/* Upstream GEMM element: reads the PACKED fragment tensor directly. */
inline float oracleGemmFp8Element(const ByteSpan& tensor, uint32_t weightByteOffset, uint32_t K,
                                  uint32_t Nmatrix, const float* inputRow, uint32_t column,
                                  float initial, uint32_t partition) {
  ref::GemmRef gemm;
  gemm.tensor = &tensor;
  gemm.weightByteOffset = weightByteOffset;
  gemm.K = K;
  gemm.Nmatrix = Nmatrix;
  gemm.partition = partition;
  gemm.swizzleInput = true;
  return ref::gemmFp8Element(gemm, inputRow, column, initial);
}

inline float oracleGemmF16Element(const ByteSpan& tensor, uint32_t weightByteOffset, uint32_t K,
                                  uint32_t N, const float* inputRow, uint32_t column) {
  return ref::gemmF16Element(tensor, weightByteOffset, K, N, inputRow, column);
}

inline void oracleWindowAttendRef(const std::vector<float>& normalized, uint32_t width,
                                  uint32_t height, uint32_t channels, uint32_t head, int windowX,
                                  int windowY, const ByteSpan& tensor, uint32_t relativeByteOffset,
                                  float* out) {
  ref::windowAttendRef(normalized, width, height, channels, head, windowX, windowY, tensor,
                       relativeByteOffset, out);
}

inline void oracleWindowNormalizeRef(const float* qkvRow, uint32_t head, float scale, float* out) {
  ref::windowNormalizeRef(qkvRow, head, scale, out);
}

}  // namespace nrtest

#endif /* NR_SM30_ORACLE_BRIDGE_H */
