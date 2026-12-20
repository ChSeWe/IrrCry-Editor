#pragma once

#include "graph/GraphModel.h"

#include <cstdint>
#include <string>
#include <vector>

namespace irrcry::graph {

/**
 * Versioned binary graph asset compiler/loader.
 *
 * The file format uses a fixed little-endian header (magic, version, flags,
 * payload length, FNV-1a checksum) followed by compact typed graph records.
 * It is intentionally independent of Qt and Irrlicht so editor and runtime
 * targets can share the asset format.
 */
class GraphCompiler final {
public:
    static constexpr std::uint16_t FormatVersion = 1;
    static constexpr std::size_t HeaderSize = 16;

    [[nodiscard]] static bool compile(
        const Graph& graph,
        std::vector<std::uint8_t>& outBytes,
        std::string* outError = nullptr
    );

    [[nodiscard]] static bool load(
        const std::vector<std::uint8_t>& bytes,
        Graph& outGraph,
        std::string* outError = nullptr
    );

    [[nodiscard]] static bool compileToFile(
        const Graph& graph,
        const std::string& filePath,
        std::string* outError = nullptr
    );

    [[nodiscard]] static bool loadFromFile(
        const std::string& filePath,
        Graph& outGraph,
        std::string* outError = nullptr
    );
};

} // namespace irrcry::graph
