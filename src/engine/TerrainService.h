#pragma once

#include "core/Types.h"

#include <CMeshBuffer.h> /* SMeshBuffer is a CMeshBuffer<S3DVertex> typedef in
                            Irrlicht 1.8.5 - it cannot be forward-declared as a
                            plain class (MSVC C2371 "different basic types") */

#include <cstdint>
#include <string>
#include <vector>

namespace irr {
namespace video {
class IVideoDriver;
}
namespace scene {
class ISceneManager;
class IMeshSceneNode;
class SMesh;
}
} // namespace irr

namespace irrcry::engine {

enum class TerrainBrushMode : std::uint8_t {
    Raise = 0,
    Lower,
    Smooth,
    Flatten,
    PaintRock,
    PaintSand,
    PaintGrass
};

/**
 * @brief Dynamic CryEngine-style Terrain Heightfield (65x65 grid, 128x128m) with
 *        sculpting brushes (Raise, Lower, Smooth, Flatten) and layer blend painting.
 */
class TerrainService final {
public:
    static constexpr int   kGridSize   = 65;
    static constexpr float kCellSize   = 2.0f;
    static constexpr float kOriginXZ   = -64.0f;

    TerrainService();
    ~TerrainService();

    TerrainService(const TerrainService&) = delete;
    TerrainService& operator=(const TerrainService&) = delete;

    void attachIrrlicht(irr::scene::ISceneManager* smgr, irr::video::IVideoDriver* driver);
    void detachIrrlicht();

    void resetFlat(float baseHeight = 0.0f);
    void generateProceduralHills();

    void setVisible(bool visible);
    [[nodiscard]] bool isVisible() const noexcept { return m_visible; }

    [[nodiscard]] float heightAt(float worldX, float worldZ) const;
    [[nodiscard]] core::Vec3 normalAt(float worldX, float worldZ) const;

    bool raycastHeightfield(
        const core::Vec3& rayOrigin,
        const core::Vec3& rayDir,
        float maxDist,
        core::Vec3& outHit
    ) const;

    bool sculpt(
        const core::Vec3& worldCenter,
        TerrainBrushMode mode,
        float radius,
        float strength,
        float flattenTargetHeight = 0.0f
    );

    void rebuildMesh();

    [[nodiscard]] std::string serializeHeights() const;
    bool deserializeHeights(const std::string& data);
    [[nodiscard]] std::string serializePaintLayers() const;
    bool deserializePaintLayers(const std::string& data);

    [[nodiscard]] const std::vector<float>& heights() const noexcept { return m_heights; }
    [[nodiscard]] const std::vector<float>& paintLayers() const noexcept { return m_paintLayer; }

private:
    [[nodiscard]] int index(int gx, int gz) const noexcept { return gz * kGridSize + gx; }
    void ensureMeshCreated();

    irr::scene::ISceneManager*  m_smgr{nullptr};
    irr::video::IVideoDriver*   m_driver{nullptr};
    irr::scene::IMeshSceneNode* m_terrainNode{nullptr};
    irr::scene::SMesh*          m_mesh{nullptr};
    irr::scene::SMeshBuffer*    m_buffer{nullptr};

    bool m_visible{false};
    std::vector<float> m_heights;
    // 0.0 = Grass, 1.0 = Rock, -1.0 = Sand
    std::vector<float> m_paintLayer;
};

} // namespace irrcry::engine
