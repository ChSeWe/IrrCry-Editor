#include "engine/TerrainService.h"

#include <irrlicht.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace irrcry::engine {

TerrainService::TerrainService() {
    resetFlat(0.0f);
}

TerrainService::~TerrainService() {
    detachIrrlicht();
}

void TerrainService::attachIrrlicht(irr::scene::ISceneManager* smgr, irr::video::IVideoDriver* driver) {
    m_smgr = smgr;
    m_driver = driver;
    ensureMeshCreated();
    rebuildMesh();
    if (m_terrainNode != nullptr) {
        m_terrainNode->setVisible(m_visible);
    }
}

void TerrainService::detachIrrlicht() {
    if (m_terrainNode != nullptr) {
        m_terrainNode->remove();
        m_terrainNode = nullptr;
    }
    if (m_mesh != nullptr) {
        m_mesh->drop();
        m_mesh = nullptr;
        m_buffer = nullptr;
    }
    m_smgr = nullptr;
    m_driver = nullptr;
}

void TerrainService::resetFlat(float baseHeight) {
    m_heights.assign(static_cast<std::size_t>(kGridSize * kGridSize), baseHeight);
    m_paintLayer.assign(static_cast<std::size_t>(kGridSize * kGridSize), 0.0f);
    rebuildMesh();
}

void TerrainService::generateProceduralHills() {
    m_heights.resize(static_cast<std::size_t>(kGridSize * kGridSize));
    m_paintLayer.resize(static_cast<std::size_t>(kGridSize * kGridSize));

    for (int gz = 0; gz < kGridSize; ++gz) {
        for (int gx = 0; gx < kGridSize; ++gx) {
            const float wx = kOriginXZ + static_cast<float>(gx) * kCellSize;
            const float wz = kOriginXZ + static_cast<float>(gz) * kCellSize;
            const float dist = std::sqrt(wx * wx + wz * wz);

            // Keep central spawn plaza gently flat while raising outer hills
            const float plazaFactor = std::clamp((dist - 10.0f) / 18.0f, 0.0f, 1.0f);
            const float h = plazaFactor * (
                2.8f * std::sin(wx * 0.08f) * std::cos(wz * 0.08f) +
                1.4f * std::sin(wx * 0.17f + wz * 0.13f) +
                1.2f
            );
            const int idx = index(gx, gz);
            m_heights[idx] = h;
            m_paintLayer[idx] = (h > 2.6f) ? 0.85f : (h < -0.3f ? -0.7f : 0.0f);
        }
    }
    rebuildMesh();
}

void TerrainService::setVisible(bool visible) {
    m_visible = visible;
    if (m_terrainNode != nullptr) {
        m_terrainNode->setVisible(m_visible);
    }
}

float TerrainService::heightAt(float worldX, float worldZ) const {
    if (m_heights.empty()) return 0.0f;

    const float fx = (worldX - kOriginXZ) / kCellSize;
    const float fz = (worldZ - kOriginXZ) / kCellSize;
    if (fx < 0.0f || fz < 0.0f || fx >= static_cast<float>(kGridSize - 1) || fz >= static_cast<float>(kGridSize - 1)) {
        return 0.0f;
    }

    const int gx = std::clamp(static_cast<int>(std::floor(fx)), 0, kGridSize - 2);
    const int gz = std::clamp(static_cast<int>(std::floor(fz)), 0, kGridSize - 2);
    const float tx = fx - static_cast<float>(gx);
    const float tz = fz - static_cast<float>(gz);

    const float h00 = m_heights[index(gx, gz)];
    const float h10 = m_heights[index(gx + 1, gz)];
    const float h01 = m_heights[index(gx, gz + 1)];
    const float h11 = m_heights[index(gx + 1, gz + 1)];

    const float hx0 = h00 + (h10 - h00) * tx;
    const float hx1 = h01 + (h11 - h01) * tx;
    return hx0 + (hx1 - hx0) * tz;
}

core::Vec3 TerrainService::normalAt(float worldX, float worldZ) const {
    const float eps = kCellSize * 0.5f;
    const float hL = heightAt(worldX - eps, worldZ);
    const float hR = heightAt(worldX + eps, worldZ);
    const float hD = heightAt(worldX, worldZ - eps);
    const float hU = heightAt(worldX, worldZ + eps);
    core::Vec3 n{hL - hR, 2.0f * eps, hD - hU};
    const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (len > 1e-5f) {
        n.x /= len; n.y /= len; n.z /= len;
    } else {
        n = {0.0f, 1.0f, 0.0f};
    }
    return n;
}

bool TerrainService::raycastHeightfield(
    const core::Vec3& rayOrigin,
    const core::Vec3& rayDir,
    float maxDist,
    core::Vec3& outHit
) const {
    const float step = 0.75f;
    core::Vec3 prevPt = rayOrigin;
    float prevDiff = prevPt.y - heightAt(prevPt.x, prevPt.z);

    for (float t = step; t <= maxDist; t += step) {
        const core::Vec3 pt = rayOrigin + rayDir * t;
        const float h = heightAt(pt.x, pt.z);
        const float diff = pt.y - h;
        if (diff <= 0.0f && prevDiff >= 0.0f) {
            const float denom = std::max(1e-5f, prevDiff - diff);
            const float alpha = prevDiff / denom;
            outHit = prevPt + (pt - prevPt) * alpha;
            outHit.y = heightAt(outHit.x, outHit.z);
            return true;
        }
        prevPt = pt;
        prevDiff = diff;
    }
    return false;
}

bool TerrainService::sculpt(
    const core::Vec3& worldCenter,
    TerrainBrushMode mode,
    float radius,
    float strength,
    float flattenTargetHeight
) {
    if (radius <= 0.1f || m_heights.empty()) return false;

    bool modified = false;
    std::vector<float> smoothCopy;
    if (mode == TerrainBrushMode::Smooth) {
        smoothCopy = m_heights;
    }

    for (int gz = 0; gz < kGridSize; ++gz) {
        for (int gx = 0; gx < kGridSize; ++gx) {
            const float wx = kOriginXZ + static_cast<float>(gx) * kCellSize;
            const float wz = kOriginXZ + static_cast<float>(gz) * kCellSize;
            const float dx = wx - worldCenter.x;
            const float dz = wz - worldCenter.z;
            const float dist = std::sqrt(dx * dx + dz * dz);
            if (dist > radius) continue;

            const float falloff = 0.5f * (1.0f + std::cos(3.14159265f * (dist / radius)));
            const float delta = strength * falloff;
            const int idx = index(gx, gz);
            modified = true;

            switch (mode) {
                case TerrainBrushMode::Raise:
                    m_heights[idx] += delta;
                    break;
                case TerrainBrushMode::Lower:
                    m_heights[idx] -= delta;
                    break;
                case TerrainBrushMode::Flatten:
                    m_heights[idx] += (flattenTargetHeight - m_heights[idx]) * std::clamp(falloff * 0.45f, 0.0f, 1.0f);
                    break;
                case TerrainBrushMode::Smooth: {
                    float sum = 0.0f;
                    int count = 0;
                    for (int oz = -1; oz <= 1; ++oz) {
                        for (int ox = -1; ox <= 1; ++ox) {
                            const int nx = gx + ox;
                            const int nz = gz + oz;
                            if (nx >= 0 && nx < kGridSize && nz >= 0 && nz < kGridSize) {
                                sum += smoothCopy[index(nx, nz)];
                                ++count;
                            }
                        }
                    }
                    const float avg = (count > 0) ? (sum / static_cast<float>(count)) : smoothCopy[idx];
                    m_heights[idx] += (avg - smoothCopy[idx]) * std::clamp(falloff * 0.6f, 0.0f, 1.0f);
                    break;
                }
                case TerrainBrushMode::PaintRock:
                    m_paintLayer[idx] = std::clamp(m_paintLayer[idx] + falloff * 0.35f, -1.0f, 1.0f);
                    break;
                case TerrainBrushMode::PaintSand:
                    m_paintLayer[idx] = std::clamp(m_paintLayer[idx] - falloff * 0.35f, -1.0f, 1.0f);
                    break;
                case TerrainBrushMode::PaintGrass:
                    m_paintLayer[idx] *= (1.0f - std::clamp(falloff * 0.45f, 0.0f, 1.0f));
                    break;
            }
        }
    }

    if (modified) {
        rebuildMesh();
    }
    return modified;
}

void TerrainService::ensureMeshCreated() {
    if (m_smgr == nullptr || m_terrainNode != nullptr) return;

    m_buffer = new irr::scene::SMeshBuffer();
    m_mesh = new irr::scene::SMesh();
    m_mesh->addMeshBuffer(m_buffer);
    m_buffer->drop(); // SMesh now holds the reference

    m_terrainNode = m_smgr->addMeshSceneNode(m_mesh, nullptr, 0);
    if (m_terrainNode != nullptr) {
        m_terrainNode->setName("CryTerrain");
        m_terrainNode->setMaterialFlag(irr::video::EMF_LIGHTING, true);
        m_terrainNode->setMaterialFlag(irr::video::EMF_BACK_FACE_CULLING, true);
        m_terrainNode->setVisible(m_visible);
    }
}

void TerrainService::rebuildMesh() {
    if (m_buffer == nullptr || m_mesh == nullptr) return;

    m_buffer->Vertices.set_used(kGridSize * kGridSize);
    for (int gz = 0; gz < kGridSize; ++gz) {
        for (int gx = 0; gx < kGridSize; ++gx) {
            const int idx = index(gx, gz);
            const float wx = kOriginXZ + static_cast<float>(gx) * kCellSize;
            const float wz = kOriginXZ + static_cast<float>(gz) * kCellSize;
            const float wy = m_heights[idx];
            const core::Vec3 n = normalAt(wx, wz);

            // Blend vertex color: Grass (green-olive), Rock (slate grey), Sand (warm tan)
            const float layer = m_paintLayer[idx];
            irr::u32 r = 74, g = 108, b = 56;
            if (layer > 0.0f) {
                const float t = std::clamp(layer, 0.0f, 1.0f);
                r = static_cast<irr::u32>(74 + (116 - 74) * t);
                g = static_cast<irr::u32>(108 + (116 - 108) * t);
                b = static_cast<irr::u32>(56 + (122 - 56) * t);
            } else if (layer < 0.0f) {
                const float t = std::clamp(-layer, 0.0f, 1.0f);
                r = static_cast<irr::u32>(74 + (176 - 74) * t);
                g = static_cast<irr::u32>(108 + (152 - 108) * t);
                b = static_cast<irr::u32>(56 + (104 - 56) * t);
            }

            m_buffer->Vertices[idx] = irr::video::S3DVertex(
                wx, wy, wz,
                n.x, n.y, n.z,
                irr::video::SColor(255, r, g, b),
                static_cast<float>(gx) / static_cast<float>(kGridSize - 1),
                static_cast<float>(gz) / static_cast<float>(kGridSize - 1)
            );
        }
    }

    if (m_buffer->Indices.empty()) {
        const int quads = (kGridSize - 1) * (kGridSize - 1);
        m_buffer->Indices.reallocate(static_cast<irr::u32>(quads * 6));
        for (int gz = 0; gz < kGridSize - 1; ++gz) {
            for (int gx = 0; gx < kGridSize - 1; ++gx) {
                const irr::u16 i0 = static_cast<irr::u16>(index(gx, gz));
                const irr::u16 i1 = static_cast<irr::u16>(index(gx + 1, gz));
                const irr::u16 i2 = static_cast<irr::u16>(index(gx, gz + 1));
                const irr::u16 i3 = static_cast<irr::u16>(index(gx + 1, gz + 1));
                m_buffer->Indices.push_back(i0);
                m_buffer->Indices.push_back(i2);
                m_buffer->Indices.push_back(i1);
                m_buffer->Indices.push_back(i1);
                m_buffer->Indices.push_back(i2);
                m_buffer->Indices.push_back(i3);
            }
        }
    }

    m_buffer->setDirty();
    m_buffer->recalculateBoundingBox();
    m_mesh->recalculateBoundingBox();
}

std::string TerrainService::serializeHeights() const {
    std::ostringstream oss;
    oss << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (std::size_t i = 0; i < m_heights.size(); ++i) {
        if (i > 0) oss << ',';
        oss << m_heights[i];
    }
    return oss.str();
}

bool TerrainService::deserializeHeights(const std::string& data) {
    if (data.empty()) return false;
    std::vector<float> parsed;
    parsed.reserve(static_cast<std::size_t>(kGridSize * kGridSize));
    std::size_t start = 0;
    while (start < data.size()) {
        const std::size_t comma = data.find(',', start);
        const std::string token = comma == std::string::npos ? data.substr(start) : data.substr(start, comma - start);
        if (token.empty()) return false;
        try {
            std::size_t consumed = 0;
            const float value = std::stof(token, &consumed);
            if (consumed != token.size() || !std::isfinite(value)) return false;
            parsed.push_back(value);
        } catch (...) { return false; }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    if (parsed.size() != static_cast<std::size_t>(kGridSize * kGridSize)) return false;
    m_heights = std::move(parsed);
    rebuildMesh();
    return true;
}

std::string TerrainService::serializePaintLayers() const {
    std::ostringstream stream;
    stream << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (std::size_t i = 0; i < m_paintLayer.size(); ++i) {
        if (i) stream << ',';
        stream << m_paintLayer[i];
    }
    return stream.str();
}

bool TerrainService::deserializePaintLayers(const std::string& data) {
    if (data.empty()) return false;
    std::vector<float> parsed;
    parsed.reserve(static_cast<std::size_t>(kGridSize * kGridSize));
    std::size_t start = 0;
    while (start < data.size()) {
        const std::size_t comma = data.find(',', start);
        const std::string token = comma == std::string::npos ? data.substr(start) : data.substr(start, comma - start);
        if (token.empty()) return false;
        try {
            std::size_t consumed = 0;
            const float value = std::stof(token, &consumed);
            if (consumed != token.size() || !std::isfinite(value) || value < -1.0f || value > 1.0f) return false;
            parsed.push_back(value);
        } catch (...) { return false; }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    if (parsed.size() != static_cast<std::size_t>(kGridSize * kGridSize)) return false;
    m_paintLayer = std::move(parsed);
    rebuildMesh();
    return true;
}

} // namespace irrcry::engine
