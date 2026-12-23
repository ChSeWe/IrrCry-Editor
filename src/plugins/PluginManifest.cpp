#include "plugins/PluginManifest.h"

#include "core/Json.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>

namespace irrcry::plugins {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t kMaxManifestBytes = 1024u * 1024u;

bool validId(std::string_view value) {
    if (value.empty() || value.size() > 128) return false;
    if (!std::isalnum(static_cast<unsigned char>(value.front()))) return false;
    for (const unsigned char ch : value) {
        if (!(std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_')) return false;
    }
    return value.back() != '.';
}

bool validAbiHash(std::string_view value) {
    if (value.size() != 64) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isxdigit(ch) != 0;
    });
}

fs::path pathFromUtf8(std::string_view value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const unsigned char ch : value) encoded.push_back(static_cast<char8_t>(ch));
    return fs::path(encoded);
}

bool safeModulePath(std::string_view value) {
    if (value.empty() || value.size() > 512) return false;
    const fs::path path = pathFromUtf8(value);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& component : path) {
        if (component == ".." || component == ".") return false;
    }
    return !path.empty();
}

void fail(ManifestDiagnostic* diagnostic, std::string message, std::size_t offset = 0) {
    if (diagnostic) {
        diagnostic->message = std::move(message);
        diagnostic->offset = offset;
    }
}

bool stringArray(const core::json::Value* value, std::vector<std::string>& output,
                 std::string_view field, ManifestDiagnostic* diagnostic,
                 bool idsOnly) {
    if (!value) return true;
    if (!value->isArray()) {
        fail(diagnostic, "manifest field '" + std::string(field) + "' must be an array of strings");
        return false;
    }
    std::set<std::string> unique;
    for (const auto& item : value->array()) {
        if (!item.isString()) {
            fail(diagnostic, "manifest field '" + std::string(field) + "' contains a non-string value");
            return false;
        }
        const auto text = item.string();
        if (text.empty() || text.size() > 256 || (idsOnly && !validId(text))) {
            fail(diagnostic, "manifest field '" + std::string(field) + "' contains an invalid entry");
            return false;
        }
        if (!unique.insert(text).second) {
            fail(diagnostic, "manifest field '" + std::string(field) + "' contains a duplicate entry");
            return false;
        }
        output.push_back(text);
    }
    return true;
}

bool validateModuleFile(const fs::path& root, const std::string& module,
                        bool required, ManifestDiagnostic* diagnostic) {
    if (module.empty()) return true;
    if (!safeModulePath(module)) {
        fail(diagnostic, "module path must be a relative in-package path without '..': " + module);
        return false;
    }
    if (!required) return true;
    std::error_code ec;
    const auto canonicalRoot = fs::weakly_canonical(root, ec);
    if (ec) {
        fail(diagnostic, "cannot resolve plugin package root: " + ec.message());
        return false;
    }
    const auto candidate = fs::weakly_canonical(root / pathFromUtf8(module), ec);
    if (ec || !fs::is_regular_file(candidate)) {
        fail(diagnostic, "declared plugin module does not exist: " + module);
        return false;
    }
    auto ri = canonicalRoot.begin();
    auto pi = candidate.begin();
    for (; ri != canonicalRoot.end(); ++ri, ++pi) {
        if (pi == candidate.end() || *ri != *pi) {
            fail(diagnostic, "declared plugin module resolves outside package directory: " + module);
            return false;
        }
    }
    return true;
}
} // namespace

bool parseManifest(std::string_view json, PluginManifest& output,
                   ManifestDiagnostic* diagnostic, std::string_view expectedAbiHash) {
    if (diagnostic) *diagnostic = {};
    if (json.empty() || json.size() > kMaxManifestBytes) {
        fail(diagnostic, "manifest must be non-empty and no larger than 1 MiB");
        return false;
    }
    try {
        const auto document = core::json::Parser(json).parse();
        if (!document.isObject()) {
            fail(diagnostic, "manifest root must be a JSON object");
            return false;
        }
        PluginManifest parsed;
        std::uint32_t schema = 1;
        if (const auto* schemaValue = document.get("schemaVersion")) {
            if (!core::json::asUInt(schemaValue, schema) || schema != 1) {
                fail(diagnostic, "unsupported .eplugin schemaVersion (expected 1)");
                return false;
            }
        }
        parsed.schemaVersion = schema;
        if (!core::json::asString(document.get("id"), parsed.id) || !validId(parsed.id)) {
            fail(diagnostic, "manifest requires a valid id (1–128 alphanumeric/dot/dash/underscore characters)");
            return false;
        }
        if (!core::json::asString(document.get("version"), parsed.version) ||
            parsed.version.empty() || parsed.version.size() > 64) {
            fail(diagnostic, "manifest requires a version string of 1–64 characters");
            return false;
        }
        if (!core::json::asString(document.get("abiHash"), parsed.abiHash) || !validAbiHash(parsed.abiHash)) {
            fail(diagnostic, "manifest requires abiHash as a 64-character SHA-256 hex string");
            return false;
        }
        if (!expectedAbiHash.empty() && parsed.abiHash != expectedAbiHash) {
            fail(diagnostic, "plugin ABI hash mismatch; rebuild the plugin against this IrrCry SDK");
            return false;
        }
        if (const auto* type = document.get("type")) {
            if (!type->isString()) {
                fail(diagnostic, "manifest field 'type' must be a string");
                return false;
            }
            parsed.type = type->string();
        }
        if (parsed.type != "Runtime" && parsed.type != "Editor" && parsed.type != "EditorRuntime") {
            fail(diagnostic, "manifest field 'type' must be Runtime, Editor or EditorRuntime");
            return false;
        }
        if (const auto* phase = document.get("loadingPhase")) {
            if (!phase->isString()) {
                fail(diagnostic, "manifest field 'loadingPhase' must be a string");
                return false;
            }
            parsed.loadingPhase = phase->string();
        }
        static const std::set<std::string> validPhases{
            "PreConfig", "Core", "PostConfig", "PostEngine", "Editor", "OnDemand"};
        if (!validPhases.contains(parsed.loadingPhase)) {
            fail(diagnostic, "manifest field 'loadingPhase' is not a supported loading phase");
            return false;
        }
        if (!stringArray(document.get("capabilities"), parsed.capabilities, "capabilities", diagnostic, false) ||
            !stringArray(document.get("dependencies"), parsed.dependencies, "dependencies", diagnostic, true)) {
            return false;
        }
        if (std::find(parsed.dependencies.begin(), parsed.dependencies.end(), parsed.id) != parsed.dependencies.end()) {
            fail(diagnostic, "plugin cannot depend on itself");
            return false;
        }
        if (const auto* editor = document.get("editorModule")) {
            if (!editor->isString()) {
                fail(diagnostic, "manifest field 'editorModule' must be a string");
                return false;
            }
            parsed.editorModule = editor->string();
        }
        if (const auto* game = document.get("gameModule")) {
            if (!game->isString()) {
                fail(diagnostic, "manifest field 'gameModule' must be a string");
                return false;
            }
            parsed.gameModule = game->string();
        }
        if (parsed.editorModule.empty() && parsed.gameModule.empty()) {
            fail(diagnostic, "manifest must declare editorModule, gameModule, or both");
            return false;
        }
        if (parsed.type == "Runtime" && parsed.gameModule.empty()) {
            fail(diagnostic, "Runtime plugin manifest must declare gameModule");
            return false;
        }
        if (parsed.type == "Editor" && parsed.editorModule.empty()) {
            fail(diagnostic, "Editor plugin manifest must declare editorModule");
            return false;
        }
        if (parsed.type == "EditorRuntime" && (parsed.editorModule.empty() || parsed.gameModule.empty())) {
            fail(diagnostic, "EditorRuntime plugin manifest must declare both editorModule and gameModule");
            return false;
        }
        if (!parsed.editorModule.empty() && !safeModulePath(parsed.editorModule)) {
            fail(diagnostic, "editorModule must be a safe relative in-package path");
            return false;
        }
        if (!parsed.gameModule.empty() && !safeModulePath(parsed.gameModule)) {
            fail(diagnostic, "gameModule must be a safe relative in-package path");
            return false;
        }
        output = std::move(parsed);
        return true;
    } catch (const core::json::ParseError& exception) {
        fail(diagnostic, std::string("invalid .eplugin JSON: ") + exception.what(), exception.offset);
        return false;
    } catch (const std::exception& exception) {
        fail(diagnostic, std::string("could not parse .eplugin: ") + exception.what());
        return false;
    }
}

bool loadManifest(const fs::path& file, PluginManifest& output,
                  ManifestDiagnostic* diagnostic, std::string_view expectedAbiHash,
                  bool requireModuleFiles) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        fail(diagnostic, "cannot open plugin manifest: " + file.string());
        return false;
    }
    stream.seekg(0, std::ios::end);
    const auto size = stream.tellg();
    if (size <= 0 || static_cast<std::uintmax_t>(size) > kMaxManifestBytes) {
        fail(diagnostic, "plugin manifest must be non-empty and no larger than 1 MiB");
        return false;
    }
    std::string source(static_cast<std::size_t>(size), '\0');
    stream.seekg(0, std::ios::beg);
    stream.read(source.data(), static_cast<std::streamsize>(source.size()));
    if (!stream) {
        fail(diagnostic, "failed to read plugin manifest: " + file.string());
        return false;
    }
    PluginManifest parsed;
    if (!parseManifest(source, parsed, diagnostic, expectedAbiHash)) return false;
    const auto root = file.parent_path();
    if (!validateModuleFile(root, parsed.editorModule, requireModuleFiles, diagnostic) ||
        !validateModuleFile(root, parsed.gameModule, requireModuleFiles, diagnostic)) return false;
    output = std::move(parsed);
    return true;
}

} // namespace irrcry::plugins
