#pragma once

#include "core/Types.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace irrcry::runtime {

using SaveValue = std::variant<std::int64_t, double, bool, std::string, core::Vec3>;

/** Versioned, checksummed, endian-stable key/value save archive. */
class SaveArchive final {
public:
    static constexpr std::uint16_t CurrentVersion = 1;
    void set(std::string key, SaveValue value);
    [[nodiscard]] const SaveValue* find(const std::string& key) const noexcept;
    [[nodiscard]] bool erase(const std::string& key);
    [[nodiscard]] const std::map<std::string, SaveValue>& values() const noexcept { return m_values; }
    [[nodiscard]] std::vector<std::uint8_t> serialize() const;
    [[nodiscard]] static std::optional<SaveArchive> deserialize(const std::vector<std::uint8_t>& bytes, std::string* error = nullptr);
    [[nodiscard]] bool saveFile(const std::filesystem::path& path, std::string* error = nullptr) const;
    [[nodiscard]] static std::optional<SaveArchive> loadFile(const std::filesystem::path& path, std::string* error = nullptr);

private:
    std::map<std::string, SaveValue> m_values;
};

} // namespace irrcry::runtime
