#pragma once

#include "core/Types.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::authoring::designer {

struct Vertex final { core::Vec3 position{}; core::Vec2 uv{}; bool selected{false}; };
struct Face final { std::vector<std::uint32_t> vertices; bool selected{false}; bool hidden{false}; std::string material; };
enum class SelectionMode : std::uint8_t { Object, Vertex, Edge, Face, Pivot };
enum class BooleanOperation : std::uint8_t { Union, Subtract, Intersect };
struct Validation final { bool valid{true}; std::vector<std::string> errors; std::vector<std::uint32_t> nonPlanarQuads; };

/** Renderer-independent polygon modelling document used by the CryDesigner tool. */
class EditableMesh final {
public:
    void clear() noexcept;
    bool makeBox(core::Vec3 minimum, core::Vec3 maximum);
    bool makeDisc(core::Vec3 center, float radius, unsigned segments=24);
    bool makeCylinder(core::Vec3 center, float radius, float height, unsigned segments=24);
    bool makeCone(core::Vec3 center, float radius, float height, unsigned segments=24);
    bool makeSphere(core::Vec3 center, float radius, unsigned rings=12, unsigned segments=24);
    bool makeStairs(core::Vec3 minimum, core::Vec3 maximum, unsigned steps);
    bool makeLathe(const std::vector<core::Vec2>& radiusHeightProfile,core::Vec3 origin,unsigned segments=24,bool capEnds=true);
    bool append(const EditableMesh& other);
    bool booleanWith(const EditableMesh& other, BooleanOperation operation,
                     float epsilon=1.0e-5f, std::string* error=nullptr);
    bool addVertex(core::Vec3 position, std::uint32_t* index=nullptr);
    bool addFace(std::vector<std::uint32_t> indices, std::string material={});
    bool extrudeFace(std::uint32_t faceIndex, float distance);
    bool insetFace(std::uint32_t faceIndex, float amount);
    bool bevelFace(std::uint32_t faceIndex,float insetAmount,float normalOffset);
    bool subdivideCatmullClark(unsigned iterations=1);
    std::size_t removeBackfaces(core::Vec3 directionToCamera);
    std::size_t removeDegenerateFaces(float areaTolerance=1.0e-8f);
    bool moveSelected(core::Vec3 delta);
    bool scaleSelected(core::Vec3 scale, core::Vec3 pivot={});
    bool mirrorSelected(unsigned axis, float pivot=0.0f);
    std::vector<std::uint32_t> cloneSelected(core::Vec3 offset);
    std::size_t removeSelectedFaces();
    bool sliceByPlane(core::Vec3 normal, float distance, bool keepPositive=true);
    std::size_t weldVertices(float tolerance);
    void selectAll(bool selected=true) noexcept;
    void invertSelection() noexcept;
    void clearSelection() noexcept;
    void growFaceSelection();
    void selectConnectedFaces(std::uint32_t seedFace);
    void hideSelectedFaces(bool hidden=true) noexcept;
    void planarUnwrapSelectedFaces();
    void recalculateNormals();
    [[nodiscard]] Validation validate(float planarityTolerance=1.0e-4f) const;
    [[nodiscard]] const std::vector<Vertex>& vertices() const noexcept { return vertices_; }
    [[nodiscard]] std::vector<Vertex>& vertices() noexcept { return vertices_; }
    [[nodiscard]] const std::vector<Face>& faces() const noexcept { return faces_; }
    [[nodiscard]] std::vector<Face>& faces() noexcept { return faces_; }
    [[nodiscard]] SelectionMode selectionMode() const noexcept { return selectionMode_; }
    void setSelectionMode(SelectionMode mode) noexcept { selectionMode_=mode; }
    [[nodiscard]] std::string toJson() const;
    static bool fromJson(std::string_view json, EditableMesh& out, std::string* error=nullptr);
private:
    std::vector<Vertex> vertices_;
    std::vector<Face> faces_;
    SelectionMode selectionMode_{SelectionMode::Object};
};

} // namespace irrcry::authoring::designer
