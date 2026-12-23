#include "assets/AssetDatabase.h"

#include "core/Json.h"
#include "core/Utf8Path.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <fstream>
#include <random>
#include <mutex>
#include <charconv>
#include <limits>
#include <set>
#include <system_error>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <cstdio>
#endif

namespace irrcry::assets {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t kMaxRegistryBytes = 32u * 1024u * 1024u;

void fail(AssetDatabaseDiagnostic* diagnostic, std::string message) {
    if (diagnostic) diagnostic->message = std::move(message);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool isInside(const fs::path& root, const fs::path& candidate) {
    auto r = root.begin();
    auto c = candidate.begin();
    for (; r != root.end(); ++r, ++c) if (c == candidate.end() || *r != *c) return false;
    return true;
}

bool excludedDirectory(const fs::path& relative) {
    static const std::set<std::string, std::less<>> excluded{
        ".git", ".vs", ".idea", ".irrcry", ".shadercache", ".autosave",
        "build", "build-debug", "build-release", "out", "export", "exports",
        "node_modules", "__pycache__", "CMakeFiles", "Testing"
    };
    for (const auto& part : relative) {
        const auto name = lower(core::pathToUtf8(part));
        if (excluded.contains(name) || name.starts_with("build-") || name.starts_with("build_")) return true;
    }
    return false;
}

bool writeAtomic(const fs::path& path, std::string_view contents, std::string* error) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) { if (error) *error = "cannot create registry directory: " + ec.message(); return false; }
    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) { if (error) *error = "cannot create temporary asset registry"; return false; }
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.flush();
        if (!output.good()) { if (error) *error = "failed writing temporary asset registry"; output.close(); fs::remove(temporary, ec); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (error) *error = "cannot atomically replace asset registry (Win32 error " + std::to_string(GetLastError()) + ")";
        fs::remove(temporary, ec);
        return false;
    }
#else
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        if (error) *error = "cannot atomically replace asset registry";
        fs::remove(temporary, ec);
        return false;
    }
#endif
    return true;
}

assetfmt::Guid embeddedGuid(const fs::path& file, std::string_view extension, std::string* error) {
    if (extension == ".easset") {
        assetfmt::Asset asset;
        if (!assetfmt::readEAsset(file, asset, error)) return {};
        return asset.guid;
    }
    if (extension == ".eprefab") {
        try {
            std::ifstream input(file, std::ios::binary);
            if (!input) { if (error) *error = "cannot open prefab while reading embedded GUID"; return {}; }
            const std::string source((std::istreambuf_iterator<char>(input)), {});
            const auto json = core::json::Parser(source).parse();
            std::string guidText;
            if (!json.isObject() || !core::json::asString(json.get("guid"), guidText)) {
                if (error) *error = "prefab has no embedded GUID";
                return {};
            }
            assetfmt::Guid guid;
            if (!assetfmt::Guid::parseUuid(guidText, guid) || guid.isZero()) {
                if (error) *error = "prefab embedded GUID is invalid";
                return {};
            }
            return guid;
        } catch (const std::exception& exception) {
            if (error) *error = std::string("cannot parse prefab GUID: ") + exception.what();
            return {};
        }
    }
    return {};
}

} // namespace

AssetDatabase::AssetDatabase(fs::path projectRoot) : projectRoot_(std::move(projectRoot)) {}

bool AssetDatabase::open(AssetDatabaseDiagnostic* diagnostic) {
    if (diagnostic) diagnostic->message.clear();
    std::error_code ec;
    if (projectRoot_.empty()) { fail(diagnostic, "asset database requires a project root"); return false; }
    projectRoot_ = fs::weakly_canonical(fs::absolute(projectRoot_), ec);
    if (ec || !fs::is_directory(projectRoot_, ec)) {
        fail(diagnostic, "asset database project root is not an accessible directory: " + core::pathToUtf8(projectRoot_));
        return false;
    }
    registryPath_ = projectRoot_ / ".irrcry" / "AssetRegistry.json";
    byPath_.clear();
    pathByGuid_.clear();
    opened_ = true;
    if (!fs::exists(registryPath_, ec)) {
        if (ec) { fail(diagnostic, "cannot inspect asset registry: " + ec.message()); return false; }
        return true;
    }
    std::ifstream input(registryPath_, std::ios::binary);
    if (!input) { fail(diagnostic, "cannot open asset registry: " + core::pathToUtf8(registryPath_)); return false; }
    input.seekg(0, std::ios::end);
    const auto length = input.tellg();
    if (length <= 0 || static_cast<std::uintmax_t>(length) > kMaxRegistryBytes) {
        fail(diagnostic, "asset registry is empty or exceeds 32 MiB");
        return false;
    }
    input.seekg(0, std::ios::beg);
    const std::string text((std::istreambuf_iterator<char>(input)), {});
    try {
        const auto root = core::json::Parser(text).parse();
        std::uint32_t schema{};
        if (!root.isObject() || !core::json::asUInt(root.get("schemaVersion"), schema) || schema != 1)
            throw std::runtime_error("unsupported or missing AssetRegistry schemaVersion");
        const auto* records = root.get("assets");
        if (!records || !records->isArray() || records->array().size() > 2'000'000)
            throw std::runtime_error("AssetRegistry assets must be an array of at most 2,000,000 records");
        for (const auto& item : records->array()) {
            std::string guidText, pathText;
            std::uint32_t type{};
            if (!item.isObject() || !core::json::asString(item.get("guid"), guidText) ||
                !core::json::asString(item.get("path"), pathText) || !core::json::asUInt(item.get("type"), type))
                throw std::runtime_error("AssetRegistry record is missing guid, path or type");
            assetfmt::Guid guid;
            if (!assetfmt::Guid::parseUuid(guidText, guid) || guid.isZero())
                throw std::runtime_error("AssetRegistry contains an invalid GUID: " + guidText);
            std::string normalized;
            if (!normalizeRelative(pathText, normalized, diagnostic))
                throw std::runtime_error("AssetRegistry contains an invalid path: " + pathText);
            AssetRecord record;
            record.guid = guid;
            record.relativePath = normalized;
            record.type = static_cast<assetfmt::AssetType>(type);
            if (const auto* size = item.get("sizeBytes"); size && size->isNumber() && size->number() >= 0.0)
                record.sizeBytes = static_cast<std::uint64_t>(size->number());
            if (const auto* modified = item.get("modifiedTimeTicks"); modified && modified->isString()) {
                const auto& ticksText = modified->string();
                const auto parsed = std::from_chars(ticksText.data(), ticksText.data() + ticksText.size(), record.modifiedTimeTicks);
                if (parsed.ec != std::errc{} || parsed.ptr != ticksText.data() + ticksText.size())
                    throw std::runtime_error("AssetRegistry modifiedTimeTicks is not a valid signed 64-bit integer");
            } else if (modified && modified->isNumber()) {
                // Backward compatibility with early development registries.
                const double value = modified->number();
                if (value < static_cast<double>(std::numeric_limits<std::int64_t>::min()) ||
                    value > static_cast<double>(std::numeric_limits<std::int64_t>::max()))
                    throw std::runtime_error("AssetRegistry modifiedTimeTicks is out of range");
                record.modifiedTimeTicks = static_cast<std::int64_t>(value);
            }
            if (!byPath_.emplace(normalized, std::move(record)).second)
                throw std::runtime_error("AssetRegistry contains duplicate paths: " + normalized);
        }
        if (!rebuildGuidIndex(diagnostic)) return false;
    } catch (const std::exception& exception) {
        fail(diagnostic, std::string("asset registry is invalid: ") + exception.what());
        byPath_.clear(); pathByGuid_.clear(); opened_ = false;
        return false;
    }
    return true;
}

bool AssetDatabase::normalizeRelative(std::string_view input, std::string& output,
                                      AssetDatabaseDiagnostic* diagnostic) const {
    if (input.empty() || input.size() > 4096) { fail(diagnostic, "asset path must contain 1–4096 UTF-8 bytes"); return false; }
    const fs::path unnormalized = core::pathFromUtf8(input);
    if (unnormalized.empty() || unnormalized.is_absolute() || unnormalized.has_root_name() || unnormalized.has_root_directory()) {
        fail(diagnostic, "asset path must be project-relative: " + std::string(input));
        return false;
    }
    for (const auto& part : unnormalized) {
        if (part == "..") { fail(diagnostic, "asset path traversal is not allowed: " + std::string(input)); return false; }
    }
    const fs::path path = unnormalized.lexically_normal();
    for (const auto& part : path) {
        if (part == ".." || part == ".") { fail(diagnostic, "asset path traversal is not allowed: " + std::string(input)); return false; }
    }
    output = core::genericPathToUtf8(path);
    if (output.empty() || output.starts_with("../")) { fail(diagnostic, "invalid normalized asset path"); return false; }
    return true;
}

assetfmt::Guid AssetDatabase::makeGuid() const {
    static std::mt19937_64 generator([] {
        std::random_device device;
        std::seed_seq seed{device(), device(), device(), device(),
            static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count())};
        return std::mt19937_64(seed);
    }());
    static std::mutex mutex;
    assetfmt::Guid guid;
    std::lock_guard lock(mutex);
    for (std::size_t i = 0; i < 16; i += 8) {
        const auto value = generator();
        for (std::size_t j = 0; j < 8; ++j) guid.bytes[i + j] = static_cast<std::uint8_t>(value >> (j * 8));
    }
    guid.bytes[6] = static_cast<std::uint8_t>((guid.bytes[6] & 0x0fu) | 0x40u);
    guid.bytes[8] = static_cast<std::uint8_t>((guid.bytes[8] & 0x3fu) | 0x80u);
    return guid;
}

bool AssetDatabase::rebuildGuidIndex(AssetDatabaseDiagnostic* diagnostic) {
    pathByGuid_.clear();
    for (const auto& [path, record] : byPath_) {
        const auto guid = record.guid.toString();
        const auto [it, inserted] = pathByGuid_.emplace(guid, path);
        if (!inserted && it->second != path) {
            fail(diagnostic, "duplicate asset GUID " + guid + " is assigned to both '" + it->second + "' and '" + path + "'");
            return false;
        }
    }
    return true;
}

bool AssetDatabase::registerAsset(std::string_view relativePath, assetfmt::AssetType type,
                                  const assetfmt::Guid& guid, AssetDatabaseDiagnostic* diagnostic) {
    if (diagnostic) diagnostic->message.clear();
    if (!opened_) { fail(diagnostic, "asset database is not open"); return false; }
    if (guid.isZero()) { fail(diagnostic, "asset GUID must not be zero"); return false; }
    std::string normalized;
    if (!normalizeRelative(relativePath, normalized, diagnostic)) return false;
    std::error_code ec;
    const auto candidate = fs::weakly_canonical(projectRoot_ / core::pathFromUtf8(normalized), ec);
    if (ec || !isInside(projectRoot_, candidate) || !fs::is_regular_file(candidate, ec)) {
        fail(diagnostic, "asset path is missing or resolves outside project root: " + normalized);
        return false;
    }
    const auto existingGuid = pathByGuid_.find(guid.toString());
    if (existingGuid != pathByGuid_.end() && existingGuid->second != normalized) {
        fail(diagnostic, "asset GUID already belongs to '" + existingGuid->second + "'");
        return false;
    }
    const auto size = fs::file_size(candidate, ec);
    if (ec) { fail(diagnostic, "cannot read asset size: " + ec.message()); return false; }
    const auto modified = fs::last_write_time(candidate, ec);
    if (ec) { fail(diagnostic, "cannot read asset modification time: " + ec.message()); return false; }
    AssetRecord record;
    record.guid = guid;
    record.relativePath = normalized;
    record.type = type;
    record.sizeBytes = size;
    record.modifiedTimeTicks = static_cast<std::int64_t>(modified.time_since_epoch().count());
    if (const auto previous = byPath_.find(normalized); previous != byPath_.end())
        pathByGuid_.erase(previous->second.guid.toString());
    byPath_.insert_or_assign(normalized, std::move(record));
    pathByGuid_.insert_or_assign(guid.toString(), normalized);
    return true;
}

bool AssetDatabase::renameAsset(std::string_view oldRelativePath, std::string_view newRelativePath,
                                AssetDatabaseDiagnostic* diagnostic) {
    if (diagnostic) diagnostic->message.clear();
    if (!opened_) { fail(diagnostic, "asset database is not open"); return false; }
    std::string oldPath, newPath;
    if (!normalizeRelative(oldRelativePath, oldPath, diagnostic) || !normalizeRelative(newRelativePath, newPath, diagnostic)) return false;
    const auto found = byPath_.find(oldPath);
    if (found == byPath_.end()) { fail(diagnostic, "asset path is not registered: " + oldPath); return false; }
    if (byPath_.contains(newPath)) { fail(diagnostic, "destination asset path is already registered: " + newPath); return false; }
    std::error_code ec;
    const auto candidate = fs::weakly_canonical(projectRoot_ / core::pathFromUtf8(newPath), ec);
    if (ec || !isInside(projectRoot_, candidate) || !fs::is_regular_file(candidate, ec)) {
        fail(diagnostic, "renamed asset file is missing or outside project root: " + newPath);
        return false;
    }
    auto record = found->second;
    const auto newSize = fs::file_size(candidate, ec);
    if (ec) { fail(diagnostic, "cannot read renamed asset size: " + ec.message()); return false; }
    const auto modified = fs::last_write_time(candidate, ec);
    if (ec) { fail(diagnostic, "cannot read renamed asset modification time: " + ec.message()); return false; }
    record.relativePath = newPath;
    record.sizeBytes = newSize;
    record.modifiedTimeTicks = static_cast<std::int64_t>(modified.time_since_epoch().count());
    byPath_.erase(found);
    byPath_.emplace(newPath, std::move(record));
    return rebuildGuidIndex(diagnostic);
}

bool AssetDatabase::removeAsset(std::string_view relativePath, AssetDatabaseDiagnostic* diagnostic) {
    if (diagnostic) diagnostic->message.clear();
    std::string normalized;
    if (!normalizeRelative(relativePath, normalized, diagnostic)) return false;
    const auto found = byPath_.find(normalized);
    if (found == byPath_.end()) return false;
    pathByGuid_.erase(found->second.guid.toString());
    byPath_.erase(found);
    return true;
}

std::optional<assetfmt::AssetType> AssetDatabase::inferAssetType(std::string_view path) noexcept {
    try {
        const auto ext = lower(core::pathFromUtf8(path).extension().string());
        // Geometry and animation source formats (CRYENGINE/DCC interchange).
        if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".3ds" || ext == ".x" || ext == ".b3d" || ext == ".irrmesh" || ext == ".cgf" || ext == ".abc" || ext == ".cbc" || ext == ".cax" || ext == ".dae" || ext == ".ma" || ext == ".atom") return assetfmt::AssetType::Mesh;
        if (ext == ".chr" || ext == ".skin") return assetfmt::AssetType::SkeletalMesh;
        if (ext == ".anm") return assetfmt::AssetType::Animation;
        if (ext == ".adb") return assetfmt::AssetType::AnimationLibrary;
        if (ext == ".blendspace" || ext == ".eblend") return assetfmt::AssetType::BlendSpace;
        if (ext == ".cdf") return assetfmt::AssetType::SkeletalMesh;
        if (ext == ".fxl" || ext == ".fsq" || ext == ".fpj" || ext == ".joy") return assetfmt::AssetType::FacialAnimation;
        if (ext == ".grp" || ext == ".etrack") return assetfmt::AssetType::CinematicSequence;
        // Texture, sprite and render-target families.
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds" || ext == ".tga" || ext == ".bmp" || ext == ".tif" || ext == ".tiff" || ext == ".ktx2" || ext == ".exr" || ext == ".hdr" || ext == ".psd" || ext == ".svg") return assetfmt::AssetType::Texture;
        if (ext == ".sprite") return assetfmt::AssetType::Sprite;
        if (ext == ".spriteatlas" || ext == ".atlas") return assetfmt::AssetType::SpriteAtlas;
        if (ext == ".flipbook" || ext == ".eflip") return assetfmt::AssetType::Flipbook;
        if (ext == ".tileset") return assetfmt::AssetType::TileSet;
        if (ext == ".tilemap" || ext == ".tilelayer") return assetfmt::AssetType::TileMapLayer;
        if (ext == ".canvastex") return assetfmt::AssetType::CanvasTexture2D;
        if (ext == ".rendertex") return assetfmt::AssetType::RenderTexture;
        if (ext == ".eshaderinc" || ext == ".glslinc" || ext == ".gdshaderinc") return assetfmt::AssetType::ShaderInclude;
        if (ext == ".eshaderwarmup") return assetfmt::AssetType::ShaderWarmupCollection;
        if (ext == ".shadowmesh") return assetfmt::AssetType::ShadowMesh;
        if (ext == ".spline") return assetfmt::AssetType::Spline;
        if (ext == ".navmesh") return assetfmt::AssetType::NavigationMesh;
        if (ext == ".navpoly") return assetfmt::AssetType::NavigationPolygon;
        if (ext == ".physmat2d") return assetfmt::AssetType::PhysicsMaterial2D;
        if (ext == ".physmat" || ext == ".physmat3d") return assetfmt::AssetType::PhysicsMaterial3D;
        if (ext == ".emat" || ext == ".mtl") return assetfmt::AssetType::Material;
        if (ext == ".ematinst") return assetfmt::AssetType::MaterialInstance;
        if (ext == ".eshader" || ext == ".gdshader") return assetfmt::AssetType::Shader;
        if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac" || ext == ".aif" || ext == ".aiff" || ext == ".opus" || ext == ".mp2" || ext == ".fdp" || ext == ".fev" || ext == ".fsb") return assetfmt::AssetType::Audio;
        if (ext == ".audiorandomizer") return assetfmt::AssetType::AudioRandomizer;
        if (ext == ".audiointeractive") return assetfmt::AssetType::AudioInteractive;
        if (ext == ".elevel" || ext == ".elbin" || ext == ".scene" || ext == ".crylevel" || ext == ".tscn" || ext == ".packedscene") return assetfmt::AssetType::Scene;
        if (ext == ".eprefab" || ext == ".prefab") return assetfmt::AssetType::Prefab;
        if (ext == ".egraph" || ext == ".xml" || ext == ".graph") return assetfmt::AssetType::Graph;
        if (ext == ".eclass" || ext == ".lua" || ext == ".elua") return assetfmt::AssetType::RawFile;
        if (ext == ".ttf" || ext == ".otf") return assetfmt::AssetType::Font;
        if (ext == ".dataasset" || ext == ".assetdata") return assetfmt::AssetType::DataAsset;
        if (ext == ".datatable") return assetfmt::AssetType::DataTable;
        if (ext == ".curvetable") return assetfmt::AssetType::CurveTable;
        if (ext == ".inputaction" || ext == ".inputactions") return assetfmt::AssetType::InputAction;
        if (ext == ".locres" || ext == ".translation" || ext == ".po") return assetfmt::AssetType::LocalizationTable;
        if (ext == ".uitheme") return assetfmt::AssetType::UITheme;
        if (ext == ".uielement" || ext == ".uixml" || ext == ".uxml" || ext == ".fla" || ext == ".swf" || ext == ".gfx") return assetfmt::AssetType::UIElement;
        if (ext == ".vehicle") return assetfmt::AssetType::VehicleDefinition;
        if (ext == ".equip" || ext == ".equipset") return assetfmt::AssetType::EquipmentPack;
        if (ext == ".particle" || ext == ".vfx") return assetfmt::AssetType::ParticleEffect;
        if (ext == ".lensflare") return assetfmt::AssetType::LensFlare;
        if (ext == ".env") return assetfmt::AssetType::EnvironmentPreset;
        if (ext == ".terrain") return assetfmt::AssetType::TerrainTile;
        if (ext == ".vegetation") return assetfmt::AssetType::VegetationSet;
        if (ext == ".epak" || ext == ".easset") return assetfmt::AssetType::RawFile;
        if (ext.empty()) return std::nullopt;
        return assetfmt::AssetType::RawFile;
    } catch (...) { return std::nullopt; }
}

bool AssetDatabase::refresh(AssetDatabaseDiagnostic* diagnostic) {
    if (diagnostic) diagnostic->message.clear();
    if (!opened_) { fail(diagnostic, "asset database is not open"); return false; }
    std::error_code ec;
    std::vector<std::pair<std::string, fs::path>> files;
    fs::recursive_directory_iterator it(projectRoot_, fs::directory_options::skip_permission_denied, ec), end;
    for (; it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        const auto relative = fs::relative(it->path(), projectRoot_, ec);
        if (ec) { ec.clear(); continue; }
        if (it->is_directory(ec)) {
            if (excludedDirectory(relative)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || excludedDirectory(relative)) continue;
        const auto normalized = core::genericPathToUtf8(relative);
        const auto lowerName = lower(normalized);
        if (lowerName.ends_with(".tmp") || lowerName.ends_with(".bak") || lowerName.ends_with(".lock") ||
            lowerName.ends_with(".import.json") || lowerName == "latest-crash.txt" ||
            lowerName.ends_with(".autosave") || lowerName.ends_with(".eproj") ||
            lowerName.ends_with(".eproj.journal") || lowerName.ends_with(".eproj.snapshot")) continue;
        files.emplace_back(normalized, it->path());
    }
    if (ec) { fail(diagnostic, "asset scan failed: " + ec.message()); return false; }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

    bool changed = false;
    std::set<std::string, std::less<>> seenPaths;
    for (const auto& [relative, file] : files) {
        seenPaths.insert(relative);
        std::error_code metaError;
        const auto canonical = fs::weakly_canonical(file, metaError);
        if (metaError || !isInside(projectRoot_, canonical)) continue; // Reject symlinks escaping the project.
        const auto typeValue = inferAssetType(relative);
        if (!typeValue) continue;
        const auto size = fs::file_size(canonical, metaError);
        if (metaError) continue;
        const auto modified = fs::last_write_time(canonical, metaError);
        if (metaError) continue;

        assetfmt::Guid authoritativeGuid;
        const auto extension = lower(file.extension().string());
        if (extension == ".easset" || extension == ".eprefab") {
            std::string embeddedError;
            authoritativeGuid = embeddedGuid(canonical, extension, &embeddedError);
            if (authoritativeGuid.isZero()) {
                fail(diagnostic, "cannot index " + relative + ": " + embeddedError);
                return false;
            }
        }
        auto existing = byPath_.find(relative);
        assetfmt::Guid guid = authoritativeGuid;
        if (guid.isZero() && existing != byPath_.end()) guid = existing->second.guid;
        if (guid.isZero()) {
            for (int attempt = 0; attempt < 32; ++attempt) {
                guid = makeGuid();
                if (!pathByGuid_.contains(guid.toString())) break;
            }
            if (guid.isZero() || pathByGuid_.contains(guid.toString())) {
                fail(diagnostic, "could not generate a unique asset GUID for " + relative);
                return false;
            }
        }
        const auto guidOwner = pathByGuid_.find(guid.toString());
        if (guidOwner != pathByGuid_.end() && guidOwner->second != relative) {
            fail(diagnostic, "duplicate embedded GUID " + guid.toString() + " in '" + guidOwner->second + "' and '" + relative + "'");
            return false;
        }

        AssetRecord record;
        record.guid = guid;
        record.relativePath = relative;
        record.type = *typeValue;
        record.sizeBytes = size;
        record.modifiedTimeTicks = static_cast<std::int64_t>(modified.time_since_epoch().count());
        if (existing == byPath_.end() || existing->second.guid != record.guid || existing->second.type != record.type ||
            existing->second.sizeBytes != record.sizeBytes || existing->second.modifiedTimeTicks != record.modifiedTimeTicks) changed = true;
        if (existing != byPath_.end() && existing->second.guid != record.guid)
            pathByGuid_.erase(existing->second.guid.toString());
        byPath_.insert_or_assign(relative, std::move(record));
        pathByGuid_.insert_or_assign(guid.toString(), relative);
    }

    // Remove records only when the corresponding path is definitely gone. An
    // inaccessible path is retained so a transient permission issue cannot
    // silently discard its stable identity.
    for (auto record = byPath_.begin(); record != byPath_.end();) {
        if (seenPaths.contains(record->first)) { ++record; continue; }
        std::error_code existenceError;
        const bool exists = fs::exists(projectRoot_ / core::pathFromUtf8(record->first), existenceError);
        if (!existenceError && !exists) {
            pathByGuid_.erase(record->second.guid.toString());
            record = byPath_.erase(record);
            changed = true;
        } else {
            ++record;
        }
    }
    if (changed) return save(diagnostic);
    return true;
}

bool AssetDatabase::save(AssetDatabaseDiagnostic* diagnostic) const {
    if (diagnostic) diagnostic->message.clear();
    if (!opened_) { fail(diagnostic, "asset database is not open"); return false; }
    core::json::Value root(core::json::Value::Object{});
    root["schemaVersion"] = 1;
    root["assetsRoot"] = ".";
    core::json::Value::Array records;
    records.reserve(byPath_.size());
    for (const auto& [path, record] : byPath_) {
        core::json::Value item(core::json::Value::Object{});
        item["guid"] = record.guid.toString();
        item["path"] = path;
        item["type"] = static_cast<double>(record.type);
        item["sizeBytes"] = static_cast<double>(record.sizeBytes);
        // Preserve the full signed 64-bit timestamp; JSON doubles lose low bits.
        item["modifiedTimeTicks"] = std::to_string(record.modifiedTimeTicks);
        records.push_back(std::move(item));
    }
    root["assets"] = std::move(records);
    std::string error;
    if (!writeAtomic(registryPath_, core::json::dump(root, 2), &error)) {
        fail(diagnostic, std::move(error));
        return false;
    }
    return true;
}

const AssetRecord* AssetDatabase::findByPath(std::string_view relativePath) const noexcept {
    try {
        std::string normalized;
        if (!normalizeRelative(relativePath, normalized, nullptr)) return nullptr;
        const auto found = byPath_.find(normalized);
        return found == byPath_.end() ? nullptr : &found->second;
    } catch (...) { return nullptr; }
}

const AssetRecord* AssetDatabase::findByGuid(const assetfmt::Guid& guid) const noexcept {
    const auto found = pathByGuid_.find(guid.toString());
    if (found == pathByGuid_.end()) return nullptr;
    const auto record = byPath_.find(found->second);
    return record == byPath_.end() ? nullptr : &record->second;
}

std::optional<std::string> AssetDatabase::pathForGuid(const assetfmt::Guid& guid) const {
    const auto found = pathByGuid_.find(guid.toString());
    if (found == pathByGuid_.end()) return std::nullopt;
    return found->second;
}

std::vector<AssetRecord> AssetDatabase::records() const {
    std::vector<AssetRecord> result;
    result.reserve(byPath_.size());
    for (const auto& [path, record] : byPath_) { (void)path; result.push_back(record); }
    return result;
}

} // namespace irrcry::assets
