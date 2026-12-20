#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace irrcry::graphics::vgeom {

using GlEnum = std::uint32_t;
using GlUInt = std::uint32_t;
using GlInt = std::int32_t;
using GlSize = std::int32_t;
using GlBitfield = std::uint32_t;
using GlBoolean = std::uint8_t;
using GlSizePtr = std::ptrdiff_t;

// OpenGL 4.3 entry points are injected by the host's GL loader. No GL loader or
// platform header is imposed on the legacy Irrlicht/OpenGL 2.1/3.3 build.
using GlGenericProc = void (*)();
using GlProcAddress = GlGenericProc (*)(const char* name);

struct OpenGL43Functions {
    void (*GenBuffers)(GlSize, GlUInt*){};
    void (*DeleteBuffers)(GlSize, const GlUInt*){};
    void (*BindBuffer)(GlEnum, GlUInt){};
    void (*BufferData)(GlEnum, GlSizePtr, const void*, GlEnum){};
    void (*BindBufferBase)(GlEnum, GlUInt, GlUInt){};
    void (*GenVertexArrays)(GlSize, GlUInt*){};
    void (*DeleteVertexArrays)(GlSize, const GlUInt*){};
    void (*BindVertexArray)(GlUInt){};
    void (*EnableVertexAttribArray)(GlUInt){};
    void (*VertexAttribPointer)(GlUInt, GlInt, GlEnum, GlBoolean, GlSize, const void*){};
    void (*VertexAttribIPointer)(GlUInt, GlInt, GlEnum, GlSize, const void*){};
    void (*UseProgram)(GlUInt){};
    GlInt (*GetUniformLocation)(GlUInt, const char*){};
    void (*Uniform1i)(GlInt, GlInt){};
    void (*Uniform1ui)(GlInt, GlUInt){};
    void (*Uniform1f)(GlInt, float){};
    void (*Uniform2i)(GlInt, GlInt, GlInt){};
    void (*Uniform3f)(GlInt, float, float, float){};
    void (*Uniform4fv)(GlInt, GlSize, const float*){};
    void (*UniformMatrix4fv)(GlInt, GlSize, GlBoolean, const float*){};
    void (*DispatchCompute)(GlUInt, GlUInt, GlUInt){};
    void (*MemoryBarrier)(GlBitfield){};
    void (*BindFramebuffer)(GlEnum, GlUInt){};
    void (*DrawBuffers)(GlSize, const GlEnum*){};
    void (*Viewport)(GlInt, GlInt, GlSize, GlSize){};
    void (*ClearBufferuiv)(GlEnum, GlInt, const GlUInt*){};
    void (*ClearBufferfv)(GlEnum, GlInt, const float*){};
    void (*Clear)(GlBitfield){};
    void (*ClearDepth)(double){};
    void (*DepthFunc)(GlEnum){};
    void (*Enable)(GlEnum){};
    void (*Disable)(GlEnum){};
    void (*DepthMask)(GlBoolean){};
    void (*ActiveTexture)(GlEnum){};
    void (*BindTexture)(GlEnum, GlUInt){};
    void (*MultiDrawElementsIndirect)(GlEnum, GlEnum, const void*, GlSize, GlSize){};
    void (*DrawArrays)(GlEnum, GlInt, GlSize){};
    GlEnum (*CheckFramebufferStatus)(GlEnum){};

    [[nodiscard]] bool complete() const noexcept;
};

// Resolve the core OpenGL 4.3 entry points from the active context. The caller
// must first verify that the current context exposes OpenGL 4.3 or the required
// ARB extensions. Returns false if any mandatory entry point is missing.
bool loadOpenGL43Functions(GlProcAddress resolver, OpenGL43Functions& out,
                           std::string* error = nullptr);

struct alignas(16) GpuSourceVertex {
    float position[4]{};
    float normal[4]{0.0f, 0.0f, 1.0f, 0.0f};
    float uv[4]{};
};
static_assert(sizeof(GpuSourceVertex) == 48);

struct alignas(16) GpuClusterRecord {
    float sphere[4]{};       // xyz center, w radius.
    float cone[4]{0, 0, 1, -1}; // xyz axis, w cutoff; <= -0.99 disables cone culling.
    std::uint32_t geometry[4]{}; // vertexOffset, vertexCount, firstIndex, indexCount.
    std::uint32_t metadata[4]{}; // materialId, triangleBase, flags, reserved.
};
static_assert(sizeof(GpuClusterRecord) == 64);

struct alignas(16) GpuInstanceRecord {
    float world[16]{};  // Column-major matrix.
    float normal[16]{}; // Column-major inverse-transpose matrix.
};
static_assert(sizeof(GpuInstanceRecord) == 128);

struct GpuCandidateRecord {
    std::uint32_t clusterIndex{};
    std::uint32_t instanceIndex{};
    std::uint32_t flags{};
    std::uint32_t reserved{};
};
static_assert(sizeof(GpuCandidateRecord) == 16);

struct alignas(16) GpuVisibilityVertex {
    float position[4]{};
    float normal[4]{};
    float uv[4]{};
    std::uint32_t ids[4]{}; // instanceId, materialId, triangleBase, reserved.
};
static_assert(sizeof(GpuVisibilityVertex) == 64);

struct DrawElementsIndirectCommand {
    std::uint32_t count{};
    std::uint32_t instanceCount{};
    std::uint32_t firstIndex{};
    std::int32_t baseVertex{};
    std::uint32_t baseInstance{};
};
static_assert(sizeof(DrawElementsIndirectCommand) == 20);

struct VisibilityScene {
    std::vector<GpuSourceVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<GpuClusterRecord> clusters;
    std::vector<GpuInstanceRecord> instances;
    std::vector<GpuCandidateRecord> candidates;
};

struct VisibilityPrograms {
    GlUInt clusterCull{};
    GlUInt visibility{};
    GlUInt materialResolve{};
};

struct VisibilityTargets {
    GlUInt visibilityFramebuffer{};
    GlUInt outputFramebuffer{};
    GlUInt visibilityIdTexture{}; // RGBA32UI.
    GlUInt visibilityAuxTexture{}; // RGBA16F: UV, octahedral world normal.
    GlUInt albedoAtlasTexture{};
    GlUInt hzbPyramidTexture{}; // Optional GL_TEXTURE_2D mip pyramid.
    GlUInt materialBuffer{}; // SSBO of MaterialRecord { baseColor, emissiveRoughness, atlasRect }.
    GlUInt fullscreenVertexArray{}; // Empty VAO for gl_VertexID fullscreen triangle.
    std::uint32_t materialCount{};
};

struct VisibilityFrame {
    int width{};
    int height{};
    std::array<float, 24> frustumPlanes{}; // Six vec4 planes in world space.
    std::array<float, 3> cameraPosition{};
    std::array<float, 16> viewProjection{}; // Column-major.
    float pixelScale{900.0f};
    float minimumFeaturePixels{0.5f};
    bool useHzb{};
    bool reversedZ{};
    std::array<float, 3> lightDirection{0.3f, 0.8f, 0.5f};
};

struct VisibilityFrameStats {
    std::uint32_t candidatesDispatched{};
    std::uint32_t indirectCommandSlots{};
    bool usedGpuCulling{};
    bool ranResolve{};
};

class OpenGL43VisibilityBufferRenderer {
public:
    static constexpr std::uint32_t MaxVerticesPerMeshlet = 64;
    OpenGL43VisibilityBufferRenderer() = default;
    OpenGL43VisibilityBufferRenderer(const OpenGL43VisibilityBufferRenderer&) = delete;
    OpenGL43VisibilityBufferRenderer& operator=(const OpenGL43VisibilityBufferRenderer&) = delete;
    ~OpenGL43VisibilityBufferRenderer() = default; // Call shutdown while a compatible GL context is current.

    bool initialize(const OpenGL43Functions& gl, VisibilityPrograms programs,
                    VisibilityTargets targets, std::string* error = nullptr);
    bool uploadScene(const VisibilityScene& scene, std::string* error = nullptr);
    bool renderFrame(const VisibilityFrame& frame, VisibilityFrameStats* stats = nullptr,
                     std::string* error = nullptr);
    void shutdown() noexcept;

    [[nodiscard]] bool initialized() const noexcept { return m_initialized; }
    [[nodiscard]] std::uint32_t candidateCount() const noexcept { return m_candidateCount; }

private:
    bool validateScene(const VisibilityScene& scene, std::string* error) const;
    void setFrameUniforms(GlUInt program, const VisibilityFrame& frame);

    OpenGL43Functions m_gl{};
    VisibilityPrograms m_programs{};
    VisibilityTargets m_targets{};
    std::array<GlUInt, 7> m_buffers{}; // src vertices, clusters, candidates, instances, output vertices, indices, indirect commands.
    GlUInt m_vertexArray{};
    std::uint32_t m_candidateCount{};
    std::uint32_t m_maxVerticesPerCluster{MaxVerticesPerMeshlet};
    bool m_initialized{};
};

} // namespace irrcry::graphics::vgeom
