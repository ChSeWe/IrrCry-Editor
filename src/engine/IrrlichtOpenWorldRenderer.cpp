#include "engine/IrrlichtOpenWorldRenderer.h"

#include "assets_format/EAsset.h"
#include "graphics/sort/RenderSort.h"

#include <irrlicht.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <functional>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace irrcry::engine {
namespace {
using namespace irr;

const assetfmt::Chunk* findChunk(const assetfmt::Asset& asset, std::uint32_t id) {
    const auto it = std::find_if(asset.chunks.begin(), asset.chunks.end(),
        [id](const assetfmt::Chunk& c) { return c.id == id; });
    return it == asset.chunks.end() ? nullptr : &*it;
}

std::string resourceKey(const streaming::StreamRequest& r) {
    return std::to_string(r.cell.x) + ":" + std::to_string(r.cell.z) + ":" +
           std::to_string(static_cast<unsigned>(r.kind)) + ":" + r.asset;
}

std::uint32_t stableObjectId(const std::string& key) {
    auto h = static_cast<std::uint32_t>(2166136261u);
    for (const unsigned char c : key) { h ^= c; h *= 16777619u; }
    return h == 0 ? 1u : h;
}

bool parseFloat3(std::istringstream& stream, core::vector3df& value) {
    return static_cast<bool>(stream >> value.X >> value.Y >> value.Z) &&
           std::isfinite(value.X) && std::isfinite(value.Y) && std::isfinite(value.Z);
}

bool parseIndex(std::string_view token, std::size_t count, std::size_t& result) {
    if (token.empty()) return false;
    int raw{};
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), raw);
    if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() || raw == 0) return false;
    const auto resolved = raw > 0 ? static_cast<long long>(raw - 1)
                                  : static_cast<long long>(count) + raw;
    if (resolved < 0 || static_cast<unsigned long long>(resolved) >= count) return false;
    result = static_cast<std::size_t>(resolved);
    return true;
}

struct ObjCorner { std::size_t position{}; std::size_t uv{}; bool hasUv{}; };
struct IrrlichtDrop {
    template <class T> void operator()(T* object) const noexcept { if (object) object->drop(); }
};

bool parseObjCorner(const std::string& token, std::size_t positionCount,
                    std::size_t uvCount, ObjCorner& out) {
    const auto slash1 = token.find('/');
    const auto slash2 = slash1 == std::string::npos ? std::string::npos : token.find('/', slash1 + 1);
    const auto posPart = std::string_view(token).substr(0, slash1);
    if (!parseIndex(posPart, positionCount, out.position)) return false;
    if (slash1 != std::string::npos) {
        const auto uvPart = std::string_view(token).substr(slash1 + 1,
            (slash2 == std::string::npos ? token.size() : slash2) - slash1 - 1);
        if (!uvPart.empty()) {
            if (!parseIndex(uvPart, uvCount, out.uv)) return false;
            out.hasUv = true;
        }
    }
    return true;
}

bool appendObjText(std::string_view text, scene::SMesh* mesh, video::ITexture* texture,
                   bool alphaClip, std::string& error) {
    std::vector<core::vector3df> positions;
    std::vector<core::vector2df> uvs;
    std::unique_ptr<scene::SMeshBuffer, IrrlichtDrop> buffer(new scene::SMeshBuffer());
    auto flush = [&]() {
        if (buffer->Indices.size() == 0) return;
        buffer->Material.Lighting = false;
        buffer->Material.BackfaceCulling = false;
        buffer->Material.ZWriteEnable = true;
        buffer->Material.setTexture(0, texture);
        if (alphaClip) buffer->Material.MaterialType = video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF;
        buffer->setHardwareMappingHint(scene::EHM_STATIC);
        buffer->recalculateBoundingBox();
        auto* uploaded = buffer.release();
        mesh->addMeshBuffer(uploaded); // SMesh grabs the buffer; release our reference below.
        uploaded->drop();
        buffer.reset(new scene::SMeshBuffer());
    };

    std::istringstream input{std::string(text)};
    std::string line;
    std::size_t lineNo = 0;
    while (std::getline(input, line)) {
        ++lineNo;
        if (line.empty() || line[0] == '#') continue;
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        if (kind == "v") {
            core::vector3df p;
            if (!parseFloat3(row, p)) { error = "invalid OBJ position at line " + std::to_string(lineNo); return false; }
            positions.push_back(p);
        } else if (kind == "vt") {
            core::vector2df uv;
            if (!(row >> uv.X >> uv.Y) || !std::isfinite(uv.X) || !std::isfinite(uv.Y)) {
                error = "invalid OBJ UV at line " + std::to_string(lineNo); return false;
            }
            uvs.push_back(uv);
        } else if (kind == "f") {
            std::vector<ObjCorner> face;
            std::string token;
            while (row >> token) {
                ObjCorner corner;
                if (!parseObjCorner(token, positions.size(), uvs.size(), corner)) {
                    error = "invalid OBJ face index at line " + std::to_string(lineNo); return false;
                }
                face.push_back(corner);
            }
            if (face.size() < 3) { error = "OBJ face has fewer than three corners"; return false; }
            for (std::size_t tri = 1; tri + 1 < face.size(); ++tri) {
                if (buffer->Vertices.size() + 3u > 65532u) flush();
                const ObjCorner corners[3] = {face[0], face[tri], face[tri + 1]};
                const auto& a = positions[corners[0].position];
                const auto& b = positions[corners[1].position];
                const auto& c = positions[corners[2].position];
                core::vector3df normal = (b - a).crossProduct(c - a);
                if (normal.getLengthSQ() > 1e-12f) normal.normalize();
                else normal.set(0.0f, 1.0f, 0.0f);
                const auto base = static_cast<u16>(buffer->Vertices.size());
                for (const auto& corner : corners) {
                    const auto& p = positions[corner.position];
                    core::vector2df uv(0.0f, 0.0f);
                    if (corner.hasUv) { uv = uvs[corner.uv]; uv.Y = 1.0f - uv.Y; }
                    buffer->Vertices.push_back(video::S3DVertex(p, normal,
                        video::SColor(255,255,255,255), uv));
                }
                buffer->Indices.push_back(base);
                buffer->Indices.push_back(static_cast<u16>(base + 1u));
                buffer->Indices.push_back(static_cast<u16>(base + 2u));
            }
        }
    }
    flush(); // unique_ptr releases the final empty buffer (or an error path's buffer)
    if (mesh->getMeshBufferCount() == 0) { error = "OBJ payload contains no triangles"; return false; }
    mesh->recalculateBoundingBox();
    return true;
}

} // namespace

struct IrrlichtOpenWorldRenderer::Impl {
    scene::ISceneManager* smgr{};
    video::IVideoDriver* driver{};
    std::thread::id thread{std::this_thread::get_id()};
    std::unordered_map<std::string, scene::ISceneNode*> nodes;
    struct TextureRecord { video::ITexture* texture{}; std::string guid; std::size_t references{}; };
    std::unordered_map<std::string, TextureRecord> textures;
    std::unordered_map<std::string, video::ITexture*> texturesByGuid;
    std::unordered_map<std::string, std::string> nodeDependencies;
    std::unordered_map<std::string, streaming::CellCoord> nodeCells;
    std::unordered_map<streaming::CellCoord, std::unordered_set<std::string>, streaming::CellCoordHash> nodesByCell;
    std::unordered_map<streaming::CellCoord, std::unordered_set<std::string>, streaming::CellCoordHash> foliageNodesByCell;
    std::unordered_map<streaming::CellCoord, std::string, streaming::CellCoordHash> billboardNodeByCell;
    std::unordered_map<streaming::CellCoord, std::string, streaming::CellCoordHash> billboardAtlasByCell;
    std::unordered_map<streaming::CellCoord, std::uint64_t, streaming::CellCoordHash> billboardSignatureByCell;
    std::unordered_map<streaming::CellCoord, bool, streaming::CellCoordHash> cellVisibility;
    std::unordered_map<streaming::CellCoord, float, streaming::CellCoordHash> cellDistance;
    std::unordered_map<std::uint32_t, scene::ISceneNode*> nodeIds;
    std::unordered_map<std::string, std::uint32_t> objectIdsByKey;
    std::uint32_t nextObjectId{1};
    std::unordered_set<std::string> loading;
    std::unordered_set<streaming::CellCoord, streaming::CellCoordHash> activeFoliageCells;
    std::unordered_set<streaming::CellCoord, streaming::CellCoordHash> previousFoliageCells;
    bool useImposterPayload{};

    Impl(scene::ISceneManager* sceneManager, video::IVideoDriver* videoDriver)
        : smgr(sceneManager), driver(videoDriver) {}

    void requireThread() const {
        if (std::this_thread::get_id() != thread)
            throw std::logic_error("IrrlichtOpenWorldRenderer must be used on its device/render thread");
    }

    void registerNode(const std::string& key, scene::ISceneNode* node) {
        auto idIt = objectIdsByKey.find(key);
        if (idIt == objectIdsByKey.end()) {
            std::uint32_t candidate = nextObjectId++;
            if (candidate == 0) candidate = nextObjectId++;
            while (nodeIds.contains(candidate)) {
                candidate = nextObjectId++;
                if (candidate == 0) candidate = nextObjectId++;
            }
            idIt = objectIdsByKey.emplace(key, candidate).first;
        }
        nodeIds.insert_or_assign(idIt->second, node);
    }

    void eraseNode(const std::string& key, bool removeSceneNode = true) {
        const auto nodeIt = nodes.find(key);
        if (nodeIt != nodes.end()) {
            if (removeSceneNode && nodeIt->second) nodeIt->second->remove();
            nodes.erase(nodeIt);
        }
        if (const auto id = objectIdsByKey.find(key); id != objectIdsByKey.end()) {
            nodeIds.erase(id->second);
            objectIdsByKey.erase(id);
        }
        nodeDependencies.erase(key);
        if (const auto cellIt = nodeCells.find(key); cellIt != nodeCells.end()) {
            const auto cell = cellIt->second;
            if (auto set = nodesByCell.find(cell); set != nodesByCell.end()) {
                set->second.erase(key);
                if (set->second.empty()) nodesByCell.erase(set);
            }
            if (auto set = foliageNodesByCell.find(cell); set != foliageNodesByCell.end()) {
                set->second.erase(key);
                if (set->second.empty()) foliageNodesByCell.erase(set);
            }
            nodeCells.erase(cellIt);
            if (const auto billboard = billboardNodeByCell.find(cell);
                billboard != billboardNodeByCell.end() && billboard->second == key) {
                billboardNodeByCell.erase(billboard);
                billboardAtlasByCell.erase(cell);
                billboardSignatureByCell.erase(cell);
            }
        }
    }

    video::ITexture* createTexture(const std::string& assetPath, const assetfmt::Asset& asset, std::string& error) {
        if (const auto existing = textures.find(assetPath); existing != textures.end()) {
            if (existing->second.guid != asset.guid.toString()) {
                error = "texture path was reused with a different asset GUID: " + assetPath;
                return nullptr;
            }
            ++existing->second.references;
            texturesByGuid.insert_or_assign(asset.guid.toString(), existing->second.texture);
            return existing->second.texture;
        }
        const auto* data = findChunk(asset, assetfmt::ChunkData);
        if (!data || data->bytes.empty()) { error = "texture EAST asset has no DATA chunk"; return nullptr; }
        std::string extension = ".bin";
        if (data->bytes.size() >= 8 && std::to_integer<unsigned char>(data->bytes[0]) == 0x89 &&
            std::to_integer<unsigned char>(data->bytes[1]) == 'P' &&
            std::to_integer<unsigned char>(data->bytes[2]) == 'N' &&
            std::to_integer<unsigned char>(data->bytes[3]) == 'G') extension = ".png";
        else if (data->bytes.size() >= 2 && std::to_integer<unsigned char>(data->bytes[0]) == 'B' &&
                 std::to_integer<unsigned char>(data->bytes[1]) == 'M') extension = ".bmp";
        if (data->bytes.size() > static_cast<std::size_t>(std::numeric_limits<s32>::max())) {
            error = "texture payload exceeds Irrlicht 1.8.5 memory-file size limit";
            return nullptr;
        }
        const std::string memoryFileName = std::string("irrcry_streamed_texture") + extension;
        auto* file = smgr->getFileSystem()->createMemoryReadFile(
            const_cast<std::byte*>(data->bytes.data()), static_cast<s32>(data->bytes.size()),
            memoryFileName.c_str(), false);
        if (!file) { error = "Irrlicht could not create an in-memory texture file"; return nullptr; }
        auto* image = driver->createImageFromFile(file);
        file->drop();
        if (!image) { error = "Irrlicht has no image loader for the streamed texture payload"; return nullptr; }
        const auto name = std::string("irrcry_easset_") + asset.guid.toString();
        auto* texture = driver->addTexture(name.c_str(), image);
        image->drop();
        if (!texture) error = "Irrlicht could not create GPU texture";
        else {
            const auto guid = asset.guid.toString();
            textures.insert_or_assign(assetPath, TextureRecord{texture, guid, 1});
            texturesByGuid.insert_or_assign(guid, texture);
        }
        return texture;
    }

    bool createMeshNode(const streaming::StreamRequest& request, const assetfmt::Asset& asset,
                        std::string& error) {
        const auto key = resourceKey(request);
        const auto* payload = findChunk(asset, useImposterPayload ? irrcry::assetfmt::fourCC('I','M','P','T') : assetfmt::ChunkData);
        if (!payload || payload->bytes.empty()) { error = "mesh EAST asset has no selected OBJ payload"; return false; }
        auto* mesh = new scene::SMesh();
        std::string_view text(reinterpret_cast<const char*>(payload->bytes.data()), payload->bytes.size());
        video::ITexture* texture = nullptr;
        std::string dependency;
        if (!asset.dependencies.empty()) {
            dependency = asset.dependencies.front().toString();
            if (const auto it = texturesByGuid.find(dependency); it != texturesByGuid.end()) texture = it->second;
        }
        const bool ok = appendObjText(text, mesh, texture, false, error);
        if (!ok) { mesh->drop(); return false; }
        if (nodes.contains(key)) eraseNode(key);
        auto* node = smgr->addMeshSceneNode(mesh, nullptr, -1, core::vector3df(0,0,0));
        mesh->drop();
        if (!node) { error = "Irrlicht failed to create the streamed mesh scene node"; return false; }
        node->setName(key.c_str());
        node->setAutomaticCulling(scene::EAC_FRUSTUM_BOX);
        if (request.kind == streaming::StreamResourceKind::HlodProxy) node->setDebugDataVisible(false);
        if (!dependency.empty()) nodeDependencies.insert_or_assign(key, dependency);
        nodes.insert_or_assign(key, node);
        nodeCells.insert_or_assign(key, request.cell);
        nodesByCell[request.cell].insert(key);
        if (const auto visible = cellVisibility.find(request.cell); visible != cellVisibility.end()) node->setVisible(visible->second);
        registerNode(key, node);
        return true;
    }

    static std::uint64_t nextRandom(std::uint64_t& state) noexcept {
        state ^= state >> 12u; state ^= state << 25u; state ^= state >> 27u;
        return state * 2685821657736338717ull;
    }

    bool createFoliageImposters(const graphics::foliage::FoliageBatch& batch) {
        requireThread();
        const auto key = std::string("foliage-imposter:") + std::to_string(batch.cell.x) + ":" + std::to_string(batch.cell.z);
        const std::size_t count = std::min<std::size_t>(batch.instanceCount, 8192u);
        std::uint64_t signature = batch.stableSeed ^ (static_cast<std::uint64_t>(count) << 32u) ^
            static_cast<std::uint64_t>(batch.representation);
        signature ^= std::bit_cast<std::uint32_t>(batch.center.x);
        signature ^= static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(batch.center.y)) << 1u;
        signature ^= static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(batch.center.z)) << 2u;
        signature ^= static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(batch.patchExtent)) << 3u;
        signature ^= static_cast<std::uint64_t>(std::hash<std::string>{}(batch.atlas));
        for (std::size_t i = 0; i < batch.atlasUvRect.size(); ++i)
            signature ^= static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(batch.atlasUvRect[i])) << ((i * 11u) % 32u);
        if (const auto sig = billboardSignatureByCell.find(batch.cell);
            sig != billboardSignatureByCell.end() && sig->second == signature) {
            if (const auto node = nodes.find(key); node != nodes.end() && node->second) {
                node->second->setVisible(true);
                return true;
            }
        }

        if (const auto old = billboardNodeByCell.find(batch.cell); old != billboardNodeByCell.end())
            eraseNode(old->second);
        auto* mesh = new scene::SMesh();
        const auto textureRecord = textures.find(batch.atlas);
        video::ITexture* atlas = textureRecord == textures.end() ? nullptr : textureRecord->second.texture;
        auto* buffer = new scene::SMeshBuffer();
        auto flush = [&]() {
            if (buffer->Indices.size() == 0) return;
            buffer->Material.Lighting = false;
            buffer->Material.BackfaceCulling = false;
            buffer->Material.ZWriteEnable = true;
            buffer->Material.setTexture(0, atlas);
            buffer->Material.MaterialType = video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF;
            buffer->setHardwareMappingHint(scene::EHM_STATIC);
            buffer->recalculateBoundingBox();
            mesh->addMeshBuffer(buffer);
            buffer->drop();
            buffer = new scene::SMeshBuffer();
        };
        auto addQuad = [&](float cx, float cz, float halfWidth, float height, float angle) {
            if (buffer->Vertices.size() + 4u > 65532u) flush();
            const float dx = std::cos(angle) * halfWidth;
            const float dz = std::sin(angle) * halfWidth;
            const auto base = static_cast<u16>(buffer->Vertices.size());
            const video::SColor color(255,255,255,255);
            const auto& rect = batch.atlasUvRect;
            const float u0 = std::clamp(rect[0], 0.0f, 1.0f);
            const float v0 = std::clamp(rect[1], 0.0f, 1.0f);
            const float u1 = std::clamp(rect[2], u0, 1.0f);
            const float v1 = std::clamp(rect[3], v0, 1.0f);
            const video::S3DVertex vertices[4] = {
                {{cx-dx,batch.center.y,cz-dz},{0,0,1},color,{u0,1.0f-v0}},
                {{cx+dx,batch.center.y,cz+dz},{0,0,1},color,{u1,1.0f-v0}},
                {{cx+dx,batch.center.y+height,cz+dz},{0,0,1},color,{u1,1.0f-v1}},
                {{cx-dx,batch.center.y+height,cz-dz},{0,0,1},color,{u0,1.0f-v1}}
            };
            for (const auto& v : vertices) buffer->Vertices.push_back(v);
            for (const u16 idx : {base, static_cast<u16>(base+1u), static_cast<u16>(base+2u),
                                  base, static_cast<u16>(base+2u), static_cast<u16>(base+3u)})
                buffer->Indices.push_back(idx);
        };
        std::uint64_t rng = batch.stableSeed ? batch.stableSeed :
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(batch.cell.x)) << 32u) |
             static_cast<std::uint32_t>(batch.cell.z) | 1u;
        const float extent = std::clamp(batch.patchExtent, 1.0f, 4096.0f);
        for (std::size_t i = 0; i < count; ++i) {
            const auto r0 = nextRandom(rng), r1 = nextRandom(rng), r2 = nextRandom(rng);
            const auto unit = [](std::uint64_t v) { return static_cast<float>((v >> 40u) * (1.0 / 16777216.0)); };
            const float x = batch.center.x + (unit(r0) - 0.5f) * extent;
            const float z = batch.center.z + (unit(r1) - 0.5f) * extent;
            const float height = 3.0f + unit(r2) * 7.0f;
            const float width = height * (0.18f + unit(nextRandom(rng)) * 0.10f);
            const float angle = unit(nextRandom(rng)) * 3.14159265358979323846f;
            addQuad(x,z,width,height,angle);
            if (batch.representation == graphics::foliage::FoliageRepresentation::CrossImposter)
                addQuad(x,z,width,height,angle + 1.57079632679f);
        }
        flush();
        if (buffer) buffer->drop();
        mesh->recalculateBoundingBox();
        auto* node = smgr->addMeshSceneNode(mesh);
        mesh->drop();
        if (!node) return false;
        node->setName(key.c_str());
        node->setAutomaticCulling(scene::EAC_FRUSTUM_BOX);
        if (nodes.contains(key)) eraseNode(key);
        nodes.insert_or_assign(key,node);
        nodeCells.insert_or_assign(key,batch.cell);
        nodesByCell[batch.cell].insert(key);
        foliageNodesByCell[batch.cell].insert(key);
        billboardNodeByCell.insert_or_assign(batch.cell,key);
        billboardAtlasByCell.insert_or_assign(batch.cell,batch.atlas);
        billboardSignatureByCell.insert_or_assign(batch.cell,signature);
        if (const auto visible = cellVisibility.find(batch.cell); visible != cellVisibility.end()) node->setVisible(visible->second);
        registerNode(key, node);
        return true;
    }

    void submitFoliage(std::span<const graphics::foliage::FoliageBatch> batches) {
        requireThread();
        activeFoliageCells.clear();
        for (const auto& batch : batches) activeFoliageCells.insert(batch.cell);
        // Only visit cells that were active in the preceding frame and left the
        // current camera window. Never walk every streamed vegetation cell per frame.
        for (const auto cell : previousFoliageCells) {
            if (activeFoliageCells.contains(cell)) continue;
            const auto found = foliageNodesByCell.find(cell);
            if (found == foliageNodesByCell.end()) continue;
            for (const auto& key : found->second) {
                const auto it = nodes.find(key);
                if (it != nodes.end() && it->second) it->second->setVisible(false);
            }
        }
        for (const auto& batch : batches) {
            auto& keys = foliageNodesByCell[batch.cell];
            if (batch.representation == graphics::foliage::FoliageRepresentation::MeshPatch) {
                for (const auto& key : keys) {
                    if (!key.starts_with("grass:")) continue;
                    if (const auto it = nodes.find(key); it != nodes.end() && it->second) it->second->setVisible(true);
                }
            } else if (batch.representation == graphics::foliage::FoliageRepresentation::Billboard ||
                       batch.representation == graphics::foliage::FoliageRepresentation::CrossImposter) {
                (void)createFoliageImposters(batch);
            }
        }
        previousFoliageCells.swap(activeFoliageCells);
        activeFoliageCells.clear();
    }

    void removeBillboardImposter(streaming::CellCoord cell) {
        requireThread();
        if (const auto node = billboardNodeByCell.find(cell); node != billboardNodeByCell.end())
            eraseNode(node->second);
        billboardNodeByCell.erase(cell);
        billboardAtlasByCell.erase(cell);
        billboardSignatureByCell.erase(cell);
    }

    void removeFoliage(streaming::CellCoord cell) {
        requireThread();
        const auto found = foliageNodesByCell.find(cell);
        if (found != foliageNodesByCell.end()) {
            const std::vector<std::string> keys(found->second.begin(), found->second.end());
            for (const auto& key : keys) eraseNode(key);
        }
        foliageNodesByCell.erase(cell);
        billboardNodeByCell.erase(cell);
        billboardAtlasByCell.erase(cell);
        billboardSignatureByCell.erase(cell);
        activeFoliageCells.erase(cell);
        previousFoliageCells.erase(cell);
    }

    bool finish(const streaming::StreamRequest& request, const assetfmt::Asset& asset, std::string& error) {
        requireThread();
        if (request.kind == streaming::StreamResourceKind::Collision ||
            request.kind == streaming::StreamResourceKind::NavigationTile) return true;
        if (asset.type == assetfmt::AssetType::Texture || request.kind == streaming::StreamResourceKind::BillboardAtlas) {
            auto* texture = createTexture(request.asset, asset, error);
            if (!texture) return false;
            const auto guid = asset.guid.toString();
            for (const auto& [key, dependency] : nodeDependencies) {
                if (dependency != guid) continue;
                const auto nodeIt = nodes.find(key);
                if (nodeIt == nodes.end() || !nodeIt->second) continue;
                for (u32 i = 0; i < nodeIt->second->getMaterialCount(); ++i)
                    nodeIt->second->getMaterial(i).setTexture(0, texture);
            }
            for (const auto& [cell, atlasPath] : billboardAtlasByCell) {
                if (atlasPath != request.asset) continue;
                const auto keyIt = billboardNodeByCell.find(cell);
                if (keyIt == billboardNodeByCell.end()) continue;
                const auto nodeIt = nodes.find(keyIt->second);
                if (nodeIt == nodes.end() || !nodeIt->second) continue;
                for (u32 i = 0; i < nodeIt->second->getMaterialCount(); ++i)
                    nodeIt->second->getMaterial(i).setTexture(0, texture);
            }
            return true;
        }
        if (asset.type == assetfmt::AssetType::Mesh || request.kind == streaming::StreamResourceKind::HlodProxy ||
            request.kind == streaming::StreamResourceKind::WorldLod) return createMeshNode(request, asset, error);
        // Collision and navigation payloads are passed to their dedicated backend hooks by the game.
        return true;
    }

    void unload(const streaming::StreamRequest& request) {
        requireThread();
        const auto key = resourceKey(request);
        eraseNode(key);
        if (request.kind == streaming::StreamResourceKind::HlodProxy) {
            // HLOD cell eviction also releases any generated foliage/imposter scene nodes.
            removeFoliage(request.cell);
        }
        if (request.kind == streaming::StreamResourceKind::BillboardAtlas) {
            std::vector<streaming::CellCoord> dependentFoliage;
            for (const auto& [cell, atlasPath] : billboardAtlasByCell)
                if (atlasPath == request.asset) dependentFoliage.push_back(cell);
            for (const auto cell : dependentFoliage) removeBillboardImposter(cell);

            const auto it = textures.find(request.asset);
            if (it != textures.end() && it->second.references > 0) {
                if (--it->second.references == 0) {
                    auto* texture = it->second.texture;
                    // Irrlicht materials do not own texture references. Detach every material
                    // before removing the texture from the driver cache.
                    for (auto& [nodeKey, node] : nodes) {
                        (void)nodeKey;
                        if (!node) continue;
                        for (u32 material = 0; material < node->getMaterialCount(); ++material) {
                            auto& mat = node->getMaterial(material);
                            if (mat.getTexture(0) == texture) mat.setTexture(0, nullptr);
                        }
                    }
                    driver->removeTexture(texture);
                    const auto guidIt = texturesByGuid.find(it->second.guid);
                    if (guidIt != texturesByGuid.end() && guidIt->second == texture) texturesByGuid.erase(guidIt);
                    textures.erase(it);
                }
            }
        }
    }

    bool uploadGrass(const graphics::foliage::GrassPatchMesh& patch, video::ITexture* texture) {
        requireThread();
        const auto key = std::string("grass:") + std::to_string(patch.patchId);
        auto* mesh = new scene::SMesh();
        auto* buffer = new scene::SMeshBuffer();
        if (patch.vertices.size() > 65535u) { buffer->drop(); mesh->drop(); return false; }
        buffer->Vertices.set_used(static_cast<u32>(patch.vertices.size()));
        for (u32 i = 0; i < buffer->Vertices.size(); ++i) {
            const auto& v = patch.vertices[i];
            buffer->Vertices[i] = video::S3DVertex(v.x,v.y,v.z, 0,1,0,
                video::SColor(v.color.a,v.color.r,v.color.g,v.color.b), v.u,v.v);
        }
        buffer->Indices.set_used(static_cast<u32>(patch.indices.size()));
        for (u32 i=0; i<buffer->Indices.size(); ++i) {
            if (patch.indices[i] >= patch.vertices.size() || patch.indices[i] > 65535u) {
                buffer->drop(); mesh->drop(); return false;
            }
            buffer->Indices[i] = static_cast<u16>(patch.indices[i]);
        }
        buffer->Material.Lighting = false;
        buffer->Material.BackfaceCulling = false;
        buffer->Material.ZWriteEnable = false;
        buffer->Material.setTexture(0, texture);
        if (patch.alphaClip) buffer->Material.MaterialType = video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF;
        buffer->setHardwareMappingHint(scene::EHM_STATIC);
        buffer->recalculateBoundingBox();
        mesh->addMeshBuffer(buffer);
        buffer->drop();
        mesh->recalculateBoundingBox();
        auto* node = smgr->addMeshSceneNode(mesh);
        mesh->drop();
        if (!node) return false;
        node->setName(key.c_str());
        if (nodes.contains(key)) eraseNode(key);
        nodes.emplace(key, node);
        nodeCells.insert_or_assign(key, patch.cell);
        nodesByCell[patch.cell].insert(key);
        foliageNodesByCell[patch.cell].insert(key);
        if (const auto visible = cellVisibility.find(patch.cell); visible != cellVisibility.end()) node->setVisible(visible->second);
        registerNode(key, node);
        return true;
    }
};

IrrlichtOpenWorldRenderer::IrrlichtOpenWorldRenderer(irr::scene::ISceneManager* smgr,
                                                     irr::video::IVideoDriver* driver)
    : impl_(std::make_unique<Impl>(smgr, driver)) {
    if (!smgr || !driver) throw std::invalid_argument("IrrlichtOpenWorldRenderer requires scene manager and video driver");
}
IrrlichtOpenWorldRenderer::~IrrlichtOpenWorldRenderer() { clear(); }

streaming::OpenWorldBackend IrrlichtOpenWorldRenderer::makeBackend() {
    streaming::OpenWorldBackend backend;
    backend.beginAsset = [this](const auto&, const auto&, std::string&) { impl_->requireThread(); return true; };
    backend.uploadAssetChunk = [this](const auto&, const auto&, std::size_t, std::size_t,
                                      std::span<const std::byte>, std::string&) {
        impl_->requireThread(); return true; // bounded staging is enforced by OpenWorldRuntime::UploadBudget
    };
    backend.finishAsset = [this](const auto& request, const auto& asset, std::string& error) {
        return impl_->finish(request, asset, error);
    };
    backend.unloadAsset = [this](const auto& request) { impl_->unload(request); };
    backend.submitFoliageBatches = [this](std::span<const graphics::foliage::FoliageBatch> batches) {
        impl_->submitFoliage(batches);
    };
    backend.updateVisibility = [this](std::span<const streaming::VisibilityResult> results) {
        impl_->requireThread();
        for (const auto& result : results) {
            impl_->cellVisibility.insert_or_assign(result.cell, result.visible);
            impl_->cellDistance.insert_or_assign(result.cell, result.distance);
            if (const auto cellNodes = impl_->nodesByCell.find(result.cell); cellNodes != impl_->nodesByCell.end()) {
                for (const auto& key : cellNodes->second) {
                    const auto it = impl_->nodes.find(key);
                    if (it != impl_->nodes.end() && it->second) it->second->setVisible(result.visible);
                }
            }
        }
    };
    backend.collectRenderItems = [this](std::vector<graphics::DrawItem>& items) {
        impl_->requireThread();
        items.clear();
        items.reserve(std::max(items.capacity(), impl_->nodes.size()));
        for (const auto& [key, node] : impl_->nodes) {
            if (!node) continue;
            if (const auto cell = impl_->nodeCells.find(key); cell != impl_->nodeCells.end()) {
                if (const auto visible = impl_->cellVisibility.find(cell->second);
                    visible != impl_->cellVisibility.end() && !visible->second) {
                    node->setVisible(false);
                    continue;
                }
            }
            // Do not skip currently hidden nodes here: a prior small-feature decision may
            // have hidden them, but camera movement can make them visible again this frame.
            float normalizedDepth = 0.0f;
            bool hasCellDistance = false;
            if (const auto cell = impl_->nodeCells.find(key); cell != impl_->nodeCells.end()) {
                if (const auto d = impl_->cellDistance.find(cell->second); d != impl_->cellDistance.end()) {
                    normalizedDepth = std::clamp(d->second / 10000.0f, 0.0f, 1.0f);
                    hasCellDistance = true;
                }
            }
            // Approximate projected diameter from the node's transformed bounds. Do not
            // cull before the time-sliced visibility pass has supplied a distance sample.
            // The projection scale is a conservative 900px reference and can be overridden
            // by the game using its own camera/projection-aware culling pass.
            if (hasCellDistance) {
                const auto& bounds = node->getTransformedBoundingBox();
                const auto extent = bounds.getExtent();
                const float worldDiameter = std::max({extent.X, extent.Y, extent.Z});
                const float distance = std::max(0.001f, normalizedDepth * 10000.0f);
                const float projectedPixels = worldDiameter * 900.0f / distance;
                if (!graphics::passesSmallFeatureCull(projectedPixels, 1.5f)) {
                    node->setVisible(false);
                    continue;
                }
            }
            u32 count = 0;
            if (auto* meshNode = dynamic_cast<scene::IMeshSceneNode*>(node)) {
                if (auto* mesh = meshNode->getMesh())
                    for (u32 i=0;i<mesh->getMeshBufferCount();++i) count += mesh->getMeshBuffer(i)->getIndexCount();
            }
            const auto objectId = impl_->objectIdsByKey.find(key);
            if (objectId == impl_->objectIdsByKey.end()) continue;
            const auto id = objectId->second;
            auto pass = graphics::RenderPass::Opaque;
            std::uint16_t shaderId = 0;
            std::uint16_t atlasId = 0;
            if (node->getMaterialCount() > 0) {
                const auto& material = node->getMaterial(0);
                const auto type = material.MaterialType;
                shaderId = static_cast<std::uint16_t>(static_cast<unsigned>(type) & 0x0fffu);
                if (type == video::EMT_TRANSPARENT_ALPHA_CHANNEL ||
                    type == video::EMT_TRANSPARENT_ADD_COLOR ||
                    type == video::EMT_TRANSPARENT_VERTEX_ALPHA ||
                    type == video::EMT_TRANSPARENT_REFLECTION_2_LAYER)
                    pass = graphics::RenderPass::Transparent;
                else if (type == video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF)
                    pass = graphics::RenderPass::Masked;
                if (const auto* texture = material.getTexture(0)) {
                    const auto* textureName = texture->getName().getPath().c_str();
                    atlasId = static_cast<std::uint16_t>(stableObjectId(textureName ? std::string(textureName) : std::string{}) & 0x0fffu);
                }
            }
            items.push_back({graphics::makeRenderSortKey({pass,shaderId,0,atlasId,normalizedDepth}), id, count});
        }
    };
    backend.submitSortedRenderItems = [this](std::span<const graphics::DrawItem> sorted) {
        impl_->requireThread();
        // Irrlicht owns its internal material/pass queues; this callback applies the sorted
        // visibility result and provides the stable order to extensions/custom draw passes.
        for (const auto& item : sorted) {
            const auto it = impl_->nodeIds.find(item.objectId);
            if (it != impl_->nodeIds.end() && it->second) it->second->setVisible(true);
        }
    };
    backend.reportError = [](const auto&, std::string_view) {};
    return backend;
}

bool IrrlichtOpenWorldRenderer::uploadGrassPatch(const graphics::foliage::GrassPatchMesh& patch,
                                                 irr::video::ITexture* texture) {
    return impl_->uploadGrass(patch, texture);
}
void IrrlichtOpenWorldRenderer::setUseHlodImposters(bool enabled) noexcept {
    if (impl_) impl_->useImposterPayload = enabled;
}
void IrrlichtOpenWorldRenderer::removeFoliageCell(streaming::CellCoord cell) {
    impl_->removeFoliage(cell);
}
bool IrrlichtOpenWorldRenderer::removeGrassPatch(std::uint64_t id) {
    impl_->requireThread();
    const auto key = std::string("grass:") + std::to_string(id);
    if (!impl_->nodes.contains(key)) return false;
    impl_->eraseNode(key);
    return true;
}

void IrrlichtOpenWorldRenderer::clear() {
    if (!impl_ || std::this_thread::get_id() != impl_->thread) return;
    // Detach material references before removing textures from the driver cache.
    for (auto& [key, node] : impl_->nodes) {
        (void)key;
        if (!node) continue;
        for (u32 material = 0; material < node->getMaterialCount(); ++material)
            node->getMaterial(material).setTexture(0, nullptr);
        node->remove();
    }
    impl_->nodes.clear();
    impl_->nodeIds.clear();
    impl_->objectIdsByKey.clear();
    impl_->nextObjectId = 1;
    impl_->nodeDependencies.clear();
    impl_->nodeCells.clear();
    impl_->nodesByCell.clear();
    impl_->foliageNodesByCell.clear();
    impl_->billboardNodeByCell.clear();
    impl_->billboardAtlasByCell.clear();
    impl_->billboardSignatureByCell.clear();
    impl_->cellVisibility.clear();
    impl_->cellDistance.clear();
    for (auto& [key, record] : impl_->textures) {
        (void)key;
        if (record.texture) impl_->driver->removeTexture(record.texture);
    }
    impl_->textures.clear();
    impl_->texturesByGuid.clear();
}

} // namespace irrcry::engine
