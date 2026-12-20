#pragma once

#include "streaming/WorldStreaming.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::streaming {

struct WorldManifest {
    std::uint32_t schemaVersion{1};
    WorldStreamingConfig config{};
    std::vector<WorldCell> cells;
    std::vector<NavMeshTile> navTiles;
};

/** Parses the runtime world-cell manifest without Qt or Irrlicht dependencies. */
[[nodiscard]] bool parseWorldManifest(std::string_view json, WorldManifest& output,
                                      std::string* error = nullptr);
[[nodiscard]] bool loadWorldManifest(const std::filesystem::path& path, WorldManifest& output,
                                     std::string* error = nullptr);

} // namespace irrcry::streaming
