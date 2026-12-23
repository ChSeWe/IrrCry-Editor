#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::shader {

struct IncludeOptions final {
    std::filesystem::path allowedRoot; // All source and include files must resolve inside this directory.
    std::size_t maximumDepth{32};
    std::size_t maximumExpandedBytes{8u * 1024u * 1024u};
};

struct IncludeDiagnostic final {
    std::filesystem::path file;
    std::size_t line{1};
    std::string message;
};

struct IncludeResult final {
    bool success{};
    std::string source;
    std::vector<std::filesystem::path> dependencies;
    IncludeDiagnostic diagnostic;
};

/**
 * Expands #include "relative/path.eshaderinc" directives and #pragma once.
 * Includes are relative to the including file, limited to allowedRoot, and
 * checked for cycles, symlink escapes, excessive depth and total source size.
 * This function is filesystem-only and leaves actual shader syntax validation
 * to compile().
 */
[[nodiscard]] IncludeResult preprocessIncludes(std::string_view rootSource,
                                               const std::filesystem::path& sourceFile,
                                               const IncludeOptions& options);
[[nodiscard]] IncludeResult preprocessFile(const std::filesystem::path& sourceFile,
                                            const IncludeOptions& options);

} // namespace irrcry::shader
