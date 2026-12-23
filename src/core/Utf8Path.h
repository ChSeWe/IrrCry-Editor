#pragma once

// Convert UTF-8 paths at API boundaries to native filesystem paths.
// Public/editor-facing path strings are UTF-8 on every platform.
#include <filesystem>
#include <string>
#include <string_view>

namespace irrcry::core {

[[nodiscard]] inline std::filesystem::path pathFromUtf8(std::string_view value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const char rawByte : value)
        encoded.push_back(static_cast<char8_t>(static_cast<unsigned char>(rawByte)));
    return std::filesystem::path(encoded);
}

[[nodiscard]] inline std::string pathToUtf8(const std::filesystem::path& value) {
    const auto encoded = value.u8string();
    return {reinterpret_cast<const char*>(encoded.data()), encoded.size()};
}

[[nodiscard]] inline std::string genericPathToUtf8(const std::filesystem::path& value) {
    const auto encoded = value.generic_u8string();
    return {reinterpret_cast<const char*>(encoded.data()), encoded.size()};
}

} // namespace irrcry::core
