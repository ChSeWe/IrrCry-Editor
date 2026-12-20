#include "core/Utf8Path.h"
#include "streaming/WorldManifest.h"
#include "core/Json.h"

#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace irrcry::streaming {
namespace {
using core::json::Value;

const Value& required(const Value& object, std::string_view key) {
    const auto* value = object.get(key);
    if (!value) throw std::runtime_error("missing field: " + std::string(key));
    return *value;
}

double number(const Value& value, std::string_view field) {
    if (!value.isNumber() || !std::isfinite(value.number()))
        throw std::runtime_error("field must be a finite number: " + std::string(field));
    return value.number();
}

std::string string(const Value& value, std::string_view field) {
    if (!value.isString() || value.string().empty())
        throw std::runtime_error("field must be a non-empty string: " + std::string(field));
    return value.string();
}

std::int32_t coordinate(const Value& object, std::string_view key) {
    const double n = number(required(object, key), key);
    if (std::floor(n) != n || n < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
        n > static_cast<double>(std::numeric_limits<std::int32_t>::max()))
        throw std::runtime_error("cell coordinate must be a signed 32-bit integer: " + std::string(key));
    return static_cast<std::int32_t>(n);
}

float floatNumber(const Value& value, std::string_view field) {
    const double n = number(value, field);
    if (n < -static_cast<double>(std::numeric_limits<float>::max()) ||
        n > static_cast<double>(std::numeric_limits<float>::max()))
        throw std::runtime_error("field is outside the float range: " + std::string(field));
    return static_cast<float>(n);
}

Vec3 vec3(const Value& value, std::string_view field) {
    if (!value.isArray() || value.array().size() != 3)
        throw std::runtime_error("field must be a 3-element array: " + std::string(field));
    return {floatNumber(value.array()[0], field),
            floatNumber(value.array()[1], field),
            floatNumber(value.array()[2], field)};
}

std::uint64_t unsigned64(const Value& value, std::string_view field) {
    const double n = number(value, field);
    if (n < 0.0 || n > 9007199254740991.0 || std::floor(n) != n)
        throw std::runtime_error("field must be a non-negative safe integer: " + std::string(field));
    return static_cast<std::uint64_t>(n);
}

void optionalNumber(const Value& object, std::string_view key, float& target) {
    if (const auto* v = object.get(key)) target = floatNumber(*v, key);
}

} // namespace

bool parseWorldManifest(std::string_view json, WorldManifest& output, std::string* error) {
    try {
        const auto root = core::json::Parser(json).parse();
        if (!root.isObject()) throw std::runtime_error("world manifest root must be an object");
        WorldManifest candidate;
        const auto version = unsigned64(required(root, "schemaVersion"), "schemaVersion");
        if (version != 1) throw std::runtime_error("unsupported world manifest schemaVersion");
        candidate.schemaVersion = static_cast<std::uint32_t>(version);

        optionalNumber(root, "cellSize", candidate.config.cellSize);
        optionalNumber(root, "loadRadius", candidate.config.loadRadius);
        optionalNumber(root, "unloadRadius", candidate.config.unloadRadius);
        optionalNumber(root, "lod0Distance", candidate.config.lod0Distance);
        optionalNumber(root, "lod1Distance", candidate.config.lod1Distance);
        optionalNumber(root, "lod2Distance", candidate.config.lod2Distance);
        if (const auto* distances = root.get("lodDistances")) {
            if (!distances->isArray() || distances->array().size() != 3)
                throw std::runtime_error("lodDistances must contain exactly three distance values");
            candidate.config.lod0Distance = floatNumber(distances->array()[0], "lodDistances[0]");
            candidate.config.lod1Distance = floatNumber(distances->array()[1], "lodDistances[1]");
            candidate.config.lod2Distance = floatNumber(distances->array()[2], "lodDistances[2]");
        }
        optionalNumber(root, "hysteresis", candidate.config.hysteresis);
        if (const auto* v = root.get("cacheLifetimeFrames")) {
            const auto frames = unsigned64(*v, "cacheLifetimeFrames");
            if (frames > std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("cacheLifetimeFrames exceeds uint32 range");
            candidate.config.cacheLifetimeFrames = static_cast<std::uint32_t>(frames);
        }
        if (const auto* v = root.get("maxCachedCells"))
            candidate.config.maxCachedCells = static_cast<std::size_t>(unsigned64(*v, "maxCachedCells"));
        if (const auto* v = root.get("evaluationBudgetPerFrame"))
            candidate.config.evaluationsPerFrame = static_cast<std::size_t>(unsigned64(*v, "evaluationBudgetPerFrame"));

        if (!(candidate.config.cellSize > 0.0f) || !(candidate.config.loadRadius > 0.0f) ||
            candidate.config.unloadRadius < candidate.config.loadRadius ||
            candidate.config.lod0Distance < 0.0f || candidate.config.lod1Distance < candidate.config.lod0Distance ||
            candidate.config.lod2Distance < candidate.config.lod1Distance || candidate.config.hysteresis < 0.0f ||
            candidate.config.evaluationsPerFrame == 0 || candidate.config.maxCachedCells == 0)
            throw std::runtime_error("invalid world streaming configuration values");

        if (const auto* cells = root.get("cells")) {
            if (!cells->isArray()) throw std::runtime_error("cells must be an array");
            candidate.cells.reserve(cells->array().size());
            std::unordered_set<CellCoord, CellCoordHash> seenCells;
            for (const auto& value : cells->array()) {
                if (!value.isObject()) throw std::runtime_error("each cell must be an object");
                WorldCell cell;
                cell.coord = {coordinate(value, "x"), coordinate(value, "z")};
                if (!seenCells.insert(cell.coord).second) throw std::runtime_error("duplicate world cell coordinate");
                cell.center = vec3(required(value, "center"), "center");
                if (const auto* radius = value.get("boundsRadius")) {
                    cell.boundsRadius = floatNumber(*radius, "boundsRadius");
                    if (cell.boundsRadius < 0.0f) throw std::runtime_error("boundsRadius cannot be negative");
                }
                if (const auto* hlod = value.get("hlodProxy")) {
                    if (!hlod->isString()) throw std::runtime_error("hlodProxy must be a string");
                    cell.hlodProxy = hlod->string();
                }
                if (const auto* atlas = value.get("billboardAtlas")) {
                    if (!atlas->isString()) throw std::runtime_error("billboardAtlas must be a string");
                    cell.billboardAtlas = atlas->string();
                }
                const auto& lods = required(value, "lods");
                if (!lods.isArray()) throw std::runtime_error("cell lods must be an array");
                std::unordered_set<std::uint64_t> seenLods;
                for (const auto& lodValue : lods.array()) {
                    if (!lodValue.isObject()) throw std::runtime_error("each LOD must be an object");
                    const auto lod = unsigned64(required(lodValue, "lod"), "lod");
                    if (lod > 3) throw std::runtime_error("LOD index must be in [0,3]");
                    if (!seenLods.insert(lod).second) throw std::runtime_error("duplicate LOD index in world cell");
                    LodResource resource;
                    resource.lod = static_cast<std::uint8_t>(lod);
                    resource.asset = string(required(lodValue, "asset"), "asset");
                    if (const auto* bytes = lodValue.get("estimatedBytes"))
                        resource.estimatedBytes = unsigned64(*bytes, "estimatedBytes");
                    if (const auto* collision = lodValue.get("collision")) {
                        if (!collision->isBool()) throw std::runtime_error("collision must be boolean");
                        resource.hasCollision = collision->boolean();
                    }
                    cell.lods.push_back(std::move(resource));
                }
                if (cell.lods.empty() && cell.hlodProxy.empty() && cell.billboardAtlas.empty())
                    throw std::runtime_error("cell has no LOD, HLOD proxy or billboard atlas");
                candidate.cells.push_back(std::move(cell));
            }
        }

        if (const auto* nav = root.get("navTiles")) {
            if (!nav->isArray()) throw std::runtime_error("navTiles must be an array");
            candidate.navTiles.reserve(nav->array().size());
            std::unordered_set<CellCoord, CellCoordHash> seenTiles;
            for (const auto& value : nav->array()) {
                if (!value.isObject()) throw std::runtime_error("each nav tile must be an object");
                NavMeshTile tile;
                tile.coord = {coordinate(value, "x"), coordinate(value, "z")};
                if (!seenTiles.insert(tile.coord).second) throw std::runtime_error("duplicate navigation tile coordinate");
                tile.asset = string(required(value, "asset"), "asset");
                if (const auto* bytes = value.get("estimatedBytes"))
                    tile.estimatedBytes = unsigned64(*bytes, "estimatedBytes");
                candidate.navTiles.push_back(std::move(tile));
            }
        }
        output = std::move(candidate);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool loadWorldManifest(const std::filesystem::path& path, WorldManifest& output, std::string* error) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open world manifest: " + core::pathToUtf8(path));
        file.seekg(0, std::ios::end);
        const auto length = file.tellg();
        if (length < 0 || length > static_cast<std::streamoff>(64u * 1024u * 1024u))
            throw std::runtime_error("world manifest exceeds 64 MiB limit");
        file.seekg(0, std::ios::beg);
        std::string text(static_cast<std::size_t>(length), '\0');
        if (!text.empty()) file.read(text.data(), static_cast<std::streamsize>(text.size()));
        if (!file && !text.empty()) throw std::runtime_error("short read while loading world manifest");
        return parseWorldManifest(text, output, error);
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

} // namespace irrcry::streaming
