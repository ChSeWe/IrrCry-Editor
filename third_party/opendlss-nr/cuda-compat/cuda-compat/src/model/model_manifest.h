/* Model manifest and stage-file loading, ported from upstream src/nr_model.cpp
 * (MIT) with the Vulkan buffer layer removed. The loader verifies SHA-256
 * digests, exposes tensors as byte spans into the owning stage, and validates
 * the chained-index permutation's invertibility exactly like upstream. */
#ifndef NR_SM30_MODEL_MANIFEST_H
#define NR_SM30_MODEL_MANIFEST_H

#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "json.h"
#include "model_layout.h"  /* ByteSpan */
#include "sha256.h"

namespace nrsm30 {

struct TensorRecord {
  std::string name;
  int block = 0;
  int layer = 0;
  std::string parameter;
  std::string stage;
  uint32_t stageOffset = 0;
  uint32_t byteLength = 0;
  const uint8_t* bytes = nullptr;  // into the owning stage
};

class HostModel {
 public:
  HostModel(const std::string& directory, bool verifyHashes = true) {
    json::Value manifest = json::parse(readText(directory + "/manifest.json"));
    blockCount_ = (uint32_t)manifest["totals"]["blockCount"].integer();
    for (const json::Value& stage : manifest["stages"].array) {
      Stage loaded;
      loaded.id = stage["id"].str();
      loaded.bytes = readBinary(directory + "/model/" + stage["file"].str());
      if (loaded.bytes.size() != (size_t)stage["packedByteLength"].integer())
        throw std::runtime_error("stage size mismatch: " + loaded.id);
      if (verifyHashes) {
        std::string digest = sha256Hex(loaded.bytes.data(), loaded.bytes.size());
        if (digest != stage["sha256"].str()) throw std::runtime_error("stage SHA-256 mismatch: " + loaded.id);
      }
      stages_.push_back(std::move(loaded));
    }
    for (const json::Value& entry : manifest["tensors"].array) {
      TensorRecord tensor;
      tensor.name = entry["name"].str();
      tensor.block = (int)entry["block"].integer();
      tensor.layer = (int)entry["layer"].integer();
      tensor.parameter = entry["parameter"].str();
      tensor.stage = entry["stage"].str();
      tensor.stageOffset = (uint32_t)entry["stageOffset"].integer();
      tensor.byteLength = (uint32_t)entry["byteLength"].integer();
      const Stage* stage = nullptr;
      for (const Stage& candidate : stages_)
        if (candidate.id == tensor.stage) stage = &candidate;
      if (!stage) throw std::runtime_error("tensor references unknown stage " + tensor.stage);
      if ((size_t)tensor.stageOffset + tensor.byteLength > stage->bytes.size())
        throw std::runtime_error("tensor exceeds stage " + tensor.name);
      tensor.bytes = stage->bytes.data() + tensor.stageOffset;
      tensors_[tensor.name] = std::move(tensor);
    }
    for (uint32_t k = 0; k < 64; ++k) {
      if (inversePackedInputIndex(packedInputIndex(k)) != k)
        throw std::runtime_error("chained index permutation is not invertible");
    }
  }

  uint32_t blockCount() const { return blockCount_; }

  const TensorRecord& tensor(int block, int layer = 0, const std::string& parameter = "layer") const {
    std::string name = "block" + std::to_string(block) + ".layer" + std::to_string(layer) + "." + parameter;
    auto it = tensors_.find(name);
    if (it == tensors_.end()) throw std::runtime_error("missing tensor " + name);
    return it->second;
  }

  ByteSpan span(const TensorRecord& tensor) const { return ByteSpan{tensor.bytes, tensor.byteLength}; }

 private:
  struct Stage {
    std::string id;
    std::vector<uint8_t> bytes;
  };
  static std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path);
    std::stringstream stream;
    stream << file.rdbuf();
    return stream.str();
  }
  static std::vector<uint8_t> readBinary(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("cannot read " + path);
    std::streamsize size = file.tellg();
    file.seekg(0);
    std::vector<uint8_t> bytes((size_t)size);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    return bytes;
  }

  std::vector<Stage> stages_;
  std::map<std::string, TensorRecord> tensors_;
  uint32_t blockCount_ = 0;
};

/* Block-0 (dense 32-channel, pre-fused) layout offsets: upstream
 * FusedLayout::preFusedLayout, hard-coded as upstream hard-codes it. The
 * stage's byteLength check in the graph is reproduced by the caller. */
struct Block0Layout {
  uint32_t expand = 0;             // FFN W1, 32x128 E4
  uint32_t contractWeights = 4096; // FFN W2, 128x32 E4
  uint32_t inputAdapter = 8208;    // 16->32 f16 GEMM weights
  uint32_t ffnCosSkip = 9232;      // f16 per-channel skip scale
  uint32_t qkv = 9312;             // fused Q|K|V, 32x96 E4, head-major
  uint32_t relative = 12384;       // 64x64 f16 attention prior
  uint32_t scale = 20576;          // learned f32 attention scale
  uint32_t projection = 20592;     // 32x32 E4
  uint32_t attnCosSkip = 21616;    // f16 per-channel skip scale
  uint32_t endWithoutPadding = 21680;
};

}  // namespace nrsm30

#endif /* NR_SM30_MODEL_MANIFEST_H */
