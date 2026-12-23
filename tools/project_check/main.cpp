#include "project/ProjectFile.h"
#include "assets/AssetDatabase.h"
#include "assets/AssetRedirects.h"
#include "../common/ToolArgs.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#include <system_error>

namespace fs = std::filesystem;

namespace {
struct Issue { std::string severity, code, path, message; };

bool safeRelative(const std::string& value) {
    if (value.empty()) return false;
    const fs::path p = fs::path(value);
    if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
    for (const auto& part : p) if (part == "..") return false;
    return true;
}

void checkReference(const fs::path& root, const std::string& value, const char* kind,
                    std::vector<Issue>& issues, bool required) {
    if (value.empty()) {
        if (required) issues.push_back({"error", "empty_reference", {}, std::string(kind) + " path is empty"});
        return;
    }
    if (!safeRelative(value)) {
        issues.push_back({"error", "unsafe_path", value, std::string(kind) + " path must be project-relative and cannot escape the project"});
        return;
    }
    std::error_code ec;
    const auto candidate = fs::weakly_canonical(root / fs::path(value), ec);
    const auto canonicalRoot = fs::weakly_canonical(root, ec);
    if (ec) {
        issues.push_back({"error", "path_resolution_failed", value, std::string(kind) + " path could not be resolved"});
        return;
    }
    auto r = canonicalRoot.begin(); auto c = candidate.begin();
    for (; r != canonicalRoot.end(); ++r, ++c) {
        if (c == candidate.end() || *r != *c) {
            issues.push_back({"error", "path_escape", value, std::string(kind) + " resolves outside the project root"});
            return;
        }
    }
    if (!fs::is_regular_file(candidate, ec) || ec)
        issues.push_back({required ? "error" : "warning", "missing_file", value, std::string(kind) + " file does not exist"});
}

void usage() {
    std::cout << "IrrCry Project Check\n"
                 "Usage: irrcry-project-check <project.eproj> [--strict]\n"
                 "Validates project metadata, referenced files, path safety and the asset GUID registry.\n";
}
}

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc = utf8Args.argc(); argv = utf8Args.argv();
    if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") { usage(); return argc < 2 ? 2 : 0; }
    const bool strict = argc > 2 && std::string(argv[2]) == "--strict";
    if (argc > 2 && !strict) { usage(); return 2; }

    const fs::path projectFile = irrcry::tools::pathFromUtf8(argv[1]);
    irrcry::project::Project project;
    irrcry::project::Diagnostic parseDiagnostic;
    if (!irrcry::project::load(projectFile, project, &parseDiagnostic)) {
        const std::string message = parseDiagnostic.message;
        const bool unsafeReference = message.find("traversal") != std::string::npos ||
            message.find("outside the project") != std::string::npos ||
            message.find("absolute path") != std::string::npos ||
            message.find("must be project-relative") != std::string::npos;
        std::cout << "ERROR " << (unsafeReference ? "unsafe_path" : "project_parse")
                  << ": " << message << "\n";
        return 1;
    }
    const fs::path root = projectFile.parent_path().empty() ? fs::current_path() : projectFile.parent_path();
    std::vector<Issue> issues;
    // Build Settings includes every configured scene; only enabled entries are
    // required to exist in the packageable project tree. Disabled paths are
    // still checked for traversal and reported as warnings when absent.
    for (const auto& scene : project.scenes)
        checkReference(root, scene.path, "build scene", issues, scene.enabled);
    if (!project.worldManifest.empty()) checkReference(root, project.worldManifest, "world manifest", issues, false);
    for (const auto& path : project.inputMaps) checkReference(root, path, "input map", issues, true);
    for (const auto& path : project.materialFiles) checkReference(root, path, "material", issues, true);
    for (const auto& asset : project.assets) checkReference(root, asset.path, "asset", issues, true);

    irrcry::assets::AssetDatabase database(root);
    irrcry::assets::AssetDatabaseDiagnostic dbDiagnostic;
    const auto registry = root / ".irrcry" / "AssetRegistry.json";
    if (fs::exists(registry)) {
        if (!database.open(&dbDiagnostic)) issues.push_back({"error", "asset_registry_invalid", irrcry::tools::pathToUtf8(registry), dbDiagnostic.message});
        else {
            for (const auto& record : database.records())
                checkReference(root, record.relativePath, "registered asset", issues, false);
        }
    } else {
        issues.push_back({"warning", "asset_registry_missing", ".irrcry/AssetRegistry.json", "Asset GUID registry has not been created yet"});
    }

    // Validate compatibility redirects independently from the authoritative GUID registry.
    const auto redirectsFile = root / ".irrcry" / "AssetRedirects.json";
    if (fs::exists(redirectsFile)) {
        irrcry::assets::AssetRedirectRegistry redirects;
        std::string redirectError;
        if (!redirects.load(redirectsFile, &redirectError))
            issues.push_back({"error", "asset_redirects_invalid", irrcry::tools::pathToUtf8(redirectsFile), redirectError});
    }

    std::size_t errors = 0, warnings = 0;
    for (const auto& issue : issues) {
        if (issue.severity == "error") ++errors; else ++warnings;
        std::cout << (issue.severity == "error" ? "ERROR" : "WARNING") << ' ' << issue.code;
        if (!issue.path.empty()) std::cout << " [" << issue.path << ']';
        std::cout << ": " << issue.message << '\n';
    }
    std::cout << "Project check: " << errors << " error(s), " << warnings << " warning(s)\n";
    if (errors) return 1;
    if (strict && warnings) return 3;
    return 0;
}
