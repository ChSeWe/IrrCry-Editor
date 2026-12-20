/* Readers for the checked-in numeric fixtures.
 *
 * Provenance (see THIRD_PARTY_NOTICES.md): numerics.bin and the browser SiLU
 * table are the pinned reference fixtures of upstream PR #6; the f13 fixture files
 * synthetic files are regenerable with tools/generate_sm30_fixtures.py (the
 * numpy oracle). This loader is format-only; it shares no arithmetic with the
 * code under test.
 */
#ifndef NR_SM30_FIXTURE_LOADER_H
#define NR_SM30_FIXTURE_LOADER_H

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace nrfix {

inline std::vector<uint8_t> readBytes(const std::string& path) {
  std::FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) throw std::runtime_error("cannot read fixture: " + path);
  std::vector<uint8_t> bytes;
  uint8_t buffer[65536];
  size_t got;
  while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) bytes.insert(bytes.end(), buffer, buffer + got);
  std::fclose(file);
  return bytes;
}

inline uint32_t read32(const uint8_t* p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
inline uint16_t read16(const uint8_t* p) { return (uint16_t)((uint32_t)p[0] | (uint32_t)p[1] << 8); }
inline float readF32(const uint8_t* p) {
  uint32_t bits = read32(p);
  float value;
  memcpy(&value, &bits, 4);
  return value;
}

/* numerics.bin container: "NRNUM001" + u32 section count + tagged sections. */
struct NumericsFixture {
  std::unordered_map<std::string, std::vector<uint8_t>> sections;
};

inline NumericsFixture readNumerics(const std::string& path) {
  std::vector<uint8_t> bytes = readBytes(path);
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "NRNUM001", 8))
    throw std::runtime_error("invalid numerics fixture magic");
  const uint32_t count = read32(bytes.data() + 8);
  NumericsFixture result;
  size_t offset = 12;
  for (uint32_t i = 0; i < count; ++i) {
    if (bytes.size() - offset < 8) throw std::runtime_error("short numerics fixture header");
    std::string tag(reinterpret_cast<const char*>(bytes.data() + offset), 4);
    const uint32_t length = read32(bytes.data() + offset + 4);
    offset += 8;
    if (length > bytes.size() - offset) throw std::runtime_error("short numerics section " + tag);
    result.sections.emplace(tag, std::vector<uint8_t>(bytes.begin() + offset, bytes.begin() + offset + length));
    offset += length;
  }
  if (offset != bytes.size()) throw std::runtime_error("trailing numerics fixture data");
  return result;
}

/* f13-integer-groups.bin: 4096 records of {a: f16[16], b: f16[16], incoming
 * f32, expected f32} where a/b are E4M3-decoded values stored as f16 bits. */
struct F13GroupRecord {
  uint16_t a[16];
  uint16_t b[16];
  float incoming;
  float expected;
};

inline std::vector<F13GroupRecord> readF13Groups(const std::string& path) {
  std::vector<uint8_t> bytes = readBytes(path);
  const size_t recordBytes = 72;
  if (bytes.size() % recordBytes) throw std::runtime_error("f13 groups size not a record multiple");
  std::vector<F13GroupRecord> records(bytes.size() / recordBytes);
  for (size_t r = 0; r < records.size(); ++r) {
    const uint8_t* p = bytes.data() + r * recordBytes;
    for (int i = 0; i < 16; ++i) records[r].a[i] = read16(p + i * 2);
    for (int i = 0; i < 16; ++i) records[r].b[i] = read16(p + 32 + i * 2);
    records[r].incoming = readF32(p + 64);
    records[r].expected = readF32(p + 68);
  }
  return records;
}

/* f13-integer-gemm-NN.bin: u32 header M,K,N,partition; then A f16 [M,K]
 * (E4M3-decoded values), W f16 [K,N], residual f16 [M,N], scale f16 [N],
 * expected f32 [M,N] (raw FP32 chain result, browser-v1 seeding), raw RTZ f16
 * [M,N], E4 u8 [M,N]. All row-major little-endian. */
struct F13GemmCase {
  uint32_t m, k, n, partition;
  std::vector<uint16_t> a, w, residual, scale;
  std::vector<float> expected;
  std::vector<uint16_t> rawRtz;
  std::vector<uint8_t> e4;
};

inline F13GemmCase readF13Gemm(const std::string& path) {
  std::vector<uint8_t> bytes = readBytes(path);
  if (bytes.size() < 16) throw std::runtime_error("f13 gemm too small");
  F13GemmCase c;
  c.m = read32(bytes.data());
  c.k = read32(bytes.data() + 4);
  c.n = read32(bytes.data() + 8);
  c.partition = read32(bytes.data() + 12);
  size_t offset = 16;
  auto take = [&](size_t count) {
    size_t byteCount = count == 0 ? 0 : count;
    const uint8_t* p = bytes.data() + offset;
    offset += byteCount;
    return p;
  };
  size_t aCount = (size_t)c.m * c.k, wCount = (size_t)c.k * c.n, outCount = (size_t)c.m * c.n;
  const uint8_t* a = take(aCount * 2);
  const uint8_t* w = take(wCount * 2);
  const uint8_t* residual = take(outCount * 2);
  const uint8_t* scale = take((size_t)c.n * 2);
  const uint8_t* expected = take(outCount * 4);
  const uint8_t* rawRtz = take(outCount * 2);
  const uint8_t* e4 = take(outCount);
  if (offset != bytes.size()) throw std::runtime_error("f13 gemm trailing data");
  c.a.resize(aCount);
  c.w.resize(wCount);
  c.residual.resize(outCount);
  c.scale.resize(c.n);
  c.expected.resize(outCount);
  c.rawRtz.resize(outCount);
  c.e4.resize(outCount);
  for (size_t i = 0; i < aCount; ++i) c.a[i] = read16(a + i * 2);
  for (size_t i = 0; i < wCount; ++i) c.w[i] = read16(w + i * 2);
  for (size_t i = 0; i < outCount; ++i) c.residual[i] = read16(residual + i * 2);
  for (size_t i = 0; i < c.n; ++i) c.scale[i] = read16(scale + i * 2);
  for (size_t i = 0; i < outCount; ++i) c.expected[i] = readF32(expected + i * 4);
  for (size_t i = 0; i < outCount; ++i) c.rawRtz[i] = read16(rawRtz + i * 2);
  for (size_t i = 0; i < outCount; ++i) c.e4[i] = e4[i];
  return c;
}

/* browser-silu-observed.bin: 65536 records; record i = {observed silu half
 * bits LE u16, observed packed E4 u8, reserved u8, reserved u8} for the input
 * half bit pattern i (finite halves only are meaningful; non-finite inputs
 * carry unspecified observations). */
struct BrowserSiluRow {
  uint16_t silu;
  uint8_t e4;
};

inline std::vector<BrowserSiluRow> readBrowserSilu(const std::string& path) {
  std::vector<uint8_t> bytes = readBytes(path);
  if (bytes.size() != 65536 * 4) throw std::runtime_error("browser silu fixture size mismatch");
  std::vector<BrowserSiluRow> rows(65536);
  for (uint32_t i = 0; i < 65536; ++i) {
    rows[i].silu = read16(bytes.data() + i * 4);
    rows[i].e4 = bytes[i * 4 + 2];
  }
  return rows;
}

/* Xorshift generator used by the upstream fixture's f32 input sweep (F16B). */
struct Xorshift {
  uint32_t state;
  uint32_t next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }
};

}  // namespace nrfix

#endif /* NR_SM30_FIXTURE_LOADER_H */
