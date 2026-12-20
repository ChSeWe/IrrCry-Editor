#include "graphics/vgeom/VisibilityBufferRenderer.h"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <limits>

namespace irrcry::graphics::vgeom {
namespace {
constexpr GlEnum GL_ARRAY_BUFFER = 0x8892;
constexpr GlEnum GL_ELEMENT_ARRAY_BUFFER = 0x8893;
constexpr GlEnum GL_SHADER_STORAGE_BUFFER = 0x90D2;
constexpr GlEnum GL_DRAW_INDIRECT_BUFFER = 0x8F3F;
constexpr GlEnum GL_STATIC_DRAW = 0x88E4;
constexpr GlEnum GL_DYNAMIC_DRAW = 0x88E8;
constexpr GlEnum GL_FLOAT = 0x1406;
constexpr GlEnum GL_UNSIGNED_INT = 0x1405;
constexpr GlEnum GL_TRIANGLES = 0x0004;
constexpr GlEnum GL_TEXTURE_2D = 0x0DE1;
constexpr GlEnum GL_TEXTURE0 = 0x84C0;
constexpr GlEnum GL_FRAMEBUFFER = 0x8D40;
constexpr GlEnum GL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GlEnum GL_COLOR_ATTACHMENT0 = 0x8CE0;
constexpr GlEnum GL_COLOR_ATTACHMENT1 = 0x8CE1;
constexpr GlEnum GL_COLOR = 0x1800;
constexpr GlEnum GL_DEPTH = 0x1801;
constexpr GlEnum GL_DEPTH_BUFFER_BIT = 0x00000100;
constexpr GlEnum GL_DEPTH_TEST = 0x0B71;
constexpr GlEnum GL_LESS = 0x0201;
constexpr GlEnum GL_GREATER = 0x0204;
constexpr GlEnum GL_SHADER_STORAGE_BARRIER_BIT = 0x00002000;
constexpr GlEnum GL_COMMAND_BARRIER_BIT = 0x00000040;
constexpr GlEnum GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT = 0x00000001;
constexpr GlEnum GL_FRAMEBUFFER_BARRIER_BIT = 0x00000400;
constexpr GlEnum GL_TEXTURE_FETCH_BARRIER_BIT = 0x00000008;

bool setUniform1i(const OpenGL43Functions& gl, GlUInt program, const char* name, GlInt value) {
    const GlInt location = gl.GetUniformLocation(program, name);
    if (location < 0) return false;
    gl.Uniform1i(location, value);
    return true;
}
bool setUniform1ui(const OpenGL43Functions& gl, GlUInt program, const char* name, GlUInt value) {
    const GlInt location = gl.GetUniformLocation(program, name);
    if (location < 0) return false;
    gl.Uniform1ui(location, value);
    return true;
}
bool setUniform1f(const OpenGL43Functions& gl, GlUInt program, const char* name, float value) {
    const GlInt location = gl.GetUniformLocation(program, name);
    if (location < 0) return false;
    gl.Uniform1f(location, value);
    return true;
}
bool setUniform2i(const OpenGL43Functions& gl, GlUInt program, const char* name, GlInt x, GlInt y) {
    const GlInt location = gl.GetUniformLocation(program, name);
    if (location < 0) return false;
    gl.Uniform2i(location, x, y);
    return true;
}
void upload(const OpenGL43Functions& gl, GlEnum target, const void* data, std::size_t bytes, GlEnum usage) {
    gl.BufferData(target, static_cast<GlSizePtr>(bytes), data, usage);
}
bool checkedSize(std::size_t count, std::size_t stride) noexcept {
    return stride == 0 || count <= static_cast<std::size_t>(std::numeric_limits<GlSizePtr>::max()) / stride;
}
} // namespace

bool loadOpenGL43Functions(GlProcAddress resolver, OpenGL43Functions& out, std::string* error) {
    out = {};
    if (!resolver) { if (error) *error = "OpenGL procedure resolver is null"; return false; }
#define IRRCRY_GL_LOAD(member, symbol) out.member = reinterpret_cast<decltype(out.member)>(resolver(symbol))
    IRRCRY_GL_LOAD(GenBuffers, "glGenBuffers");
    IRRCRY_GL_LOAD(DeleteBuffers, "glDeleteBuffers");
    IRRCRY_GL_LOAD(BindBuffer, "glBindBuffer");
    IRRCRY_GL_LOAD(BufferData, "glBufferData");
    IRRCRY_GL_LOAD(BindBufferBase, "glBindBufferBase");
    IRRCRY_GL_LOAD(GenVertexArrays, "glGenVertexArrays");
    IRRCRY_GL_LOAD(DeleteVertexArrays, "glDeleteVertexArrays");
    IRRCRY_GL_LOAD(BindVertexArray, "glBindVertexArray");
    IRRCRY_GL_LOAD(EnableVertexAttribArray, "glEnableVertexAttribArray");
    IRRCRY_GL_LOAD(VertexAttribPointer, "glVertexAttribPointer");
    IRRCRY_GL_LOAD(VertexAttribIPointer, "glVertexAttribIPointer");
    IRRCRY_GL_LOAD(UseProgram, "glUseProgram");
    IRRCRY_GL_LOAD(GetUniformLocation, "glGetUniformLocation");
    IRRCRY_GL_LOAD(Uniform1i, "glUniform1i");
    IRRCRY_GL_LOAD(Uniform1ui, "glUniform1ui");
    IRRCRY_GL_LOAD(Uniform1f, "glUniform1f");
    IRRCRY_GL_LOAD(Uniform2i, "glUniform2i");
    IRRCRY_GL_LOAD(Uniform3f, "glUniform3f");
    IRRCRY_GL_LOAD(Uniform4fv, "glUniform4fv");
    IRRCRY_GL_LOAD(UniformMatrix4fv, "glUniformMatrix4fv");
    IRRCRY_GL_LOAD(DispatchCompute, "glDispatchCompute");
    IRRCRY_GL_LOAD(MemoryBarrier, "glMemoryBarrier");
    IRRCRY_GL_LOAD(BindFramebuffer, "glBindFramebuffer");
    IRRCRY_GL_LOAD(DrawBuffers, "glDrawBuffers");
    IRRCRY_GL_LOAD(Viewport, "glViewport");
    IRRCRY_GL_LOAD(ClearBufferuiv, "glClearBufferuiv");
    IRRCRY_GL_LOAD(ClearBufferfv, "glClearBufferfv");
    IRRCRY_GL_LOAD(Clear, "glClear");
    IRRCRY_GL_LOAD(ClearDepth, "glClearDepth");
    IRRCRY_GL_LOAD(DepthFunc, "glDepthFunc");
    IRRCRY_GL_LOAD(Enable, "glEnable");
    IRRCRY_GL_LOAD(Disable, "glDisable");
    IRRCRY_GL_LOAD(DepthMask, "glDepthMask");
    IRRCRY_GL_LOAD(ActiveTexture, "glActiveTexture");
    IRRCRY_GL_LOAD(BindTexture, "glBindTexture");
    IRRCRY_GL_LOAD(MultiDrawElementsIndirect, "glMultiDrawElementsIndirect");
    IRRCRY_GL_LOAD(DrawArrays, "glDrawArrays");
    IRRCRY_GL_LOAD(CheckFramebufferStatus, "glCheckFramebufferStatus");
#undef IRRCRY_GL_LOAD
    if (!out.complete()) {
        out = {};
        if (error) *error = "one or more required OpenGL 4.3 entry points could not be resolved";
        return false;
    }
    return true;
}

bool OpenGL43Functions::complete() const noexcept {
    return GenBuffers && DeleteBuffers && BindBuffer && BufferData && BindBufferBase &&
           GenVertexArrays && DeleteVertexArrays && BindVertexArray && EnableVertexAttribArray &&
           VertexAttribPointer && VertexAttribIPointer && UseProgram && GetUniformLocation &&
           Uniform1i && Uniform1ui && Uniform1f && Uniform2i && Uniform3f && Uniform4fv &&
           UniformMatrix4fv && DispatchCompute && MemoryBarrier && BindFramebuffer && DrawBuffers && Viewport &&
           ClearBufferuiv && ClearBufferfv && Clear && ClearDepth && DepthFunc && Enable && Disable && DepthMask &&
           ActiveTexture && BindTexture && MultiDrawElementsIndirect && DrawArrays && CheckFramebufferStatus;
}

bool OpenGL43VisibilityBufferRenderer::initialize(const OpenGL43Functions& gl, VisibilityPrograms programs,
                                                   VisibilityTargets targets, std::string* error) {
    const auto fail = [&](const char* text) { if (error) *error = text; shutdown(); return false; };
    shutdown();
    if (!gl.complete()) return fail("OpenGL 4.3 dispatch table is incomplete");
    if (!programs.clusterCull || !programs.visibility || !programs.materialResolve)
        return fail("visibility renderer requires cull, visibility and resolve programs");
    if (!targets.visibilityFramebuffer || !targets.outputFramebuffer || !targets.visibilityIdTexture ||
        !targets.visibilityAuxTexture || !targets.albedoAtlasTexture || !targets.materialBuffer ||
        !targets.fullscreenVertexArray || targets.materialCount == 0)
        return fail("visibility renderer target configuration is incomplete");

    m_gl = gl; m_programs = programs; m_targets = targets;
    m_gl.GenBuffers(static_cast<GlSize>(m_buffers.size()), m_buffers.data());
    if (std::any_of(m_buffers.begin(), m_buffers.end(), [](GlUInt id) { return id == 0; }))
        return fail("failed to create visibility renderer buffers");
    m_gl.GenVertexArrays(1, &m_vertexArray);
    if (!m_vertexArray) return fail("failed to create visibility renderer VAO");

    // VAO consumes the GPU-produced vertex stream and the original local meshlet index stream.
    m_gl.BindVertexArray(m_vertexArray);
    m_gl.BindBuffer(GL_ARRAY_BUFFER, m_buffers[4]);
    m_gl.EnableVertexAttribArray(0);
    m_gl.VertexAttribPointer(0, 4, GL_FLOAT, 0, static_cast<GlSize>(sizeof(GpuVisibilityVertex)), reinterpret_cast<const void*>(offsetof(GpuVisibilityVertex, position)));
    m_gl.EnableVertexAttribArray(1);
    m_gl.VertexAttribPointer(1, 4, GL_FLOAT, 0, static_cast<GlSize>(sizeof(GpuVisibilityVertex)), reinterpret_cast<const void*>(offsetof(GpuVisibilityVertex, normal)));
    m_gl.EnableVertexAttribArray(2);
    m_gl.VertexAttribPointer(2, 2, GL_FLOAT, 0, static_cast<GlSize>(sizeof(GpuVisibilityVertex)), reinterpret_cast<const void*>(offsetof(GpuVisibilityVertex, uv)));
    m_gl.EnableVertexAttribArray(3);
    m_gl.VertexAttribIPointer(3, 4, GL_UNSIGNED_INT, static_cast<GlSize>(sizeof(GpuVisibilityVertex)), reinterpret_cast<const void*>(offsetof(GpuVisibilityVertex, ids)));
    m_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_buffers[5]);
    m_gl.BindVertexArray(0);

    m_gl.BindFramebuffer(GL_FRAMEBUFFER, targets.visibilityFramebuffer);
    const GlEnum visibilityDrawBuffers[2]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    m_gl.DrawBuffers(2, visibilityDrawBuffers);
    if (m_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        return fail("visibility framebuffer is incomplete; attach RGBA32UI, RGBA16F and depth targets");
    m_gl.BindFramebuffer(GL_FRAMEBUFFER, targets.outputFramebuffer);
    const GlEnum outputDrawBuffer = GL_COLOR_ATTACHMENT0;
    m_gl.DrawBuffers(1, &outputDrawBuffer);
    if (m_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        return fail("output framebuffer is incomplete");
    m_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    m_initialized = true;
    return true;
}

bool OpenGL43VisibilityBufferRenderer::validateScene(const VisibilityScene& scene, std::string* error) const {
    const auto fail = [&](const char* text) { if (error) *error = text; return false; };
    if (scene.vertices.empty() || scene.indices.empty() || scene.clusters.empty() || scene.instances.empty() || scene.candidates.empty())
        return fail("visibility scene requires vertices, indices, clusters, instances and candidates");
    if (scene.indices.size() > std::numeric_limits<std::uint32_t>::max() || scene.candidates.size() > static_cast<std::size_t>(std::numeric_limits<GlSize>::max()))
        return fail("visibility scene exceeds OpenGL 32-bit draw-count limits");
    for (const auto& cluster : scene.clusters) {
        if (cluster.geometry[1] == 0 || cluster.geometry[1] > m_maxVerticesPerCluster || cluster.geometry[3] == 0 || cluster.geometry[3] % 3 != 0)
            return fail("visibility cluster exceeds meshlet vertex limit or has invalid triangle indices");
        if (cluster.geometry[0] > scene.vertices.size() || cluster.geometry[1] > scene.vertices.size() - cluster.geometry[0] ||
            cluster.geometry[2] > scene.indices.size() || cluster.geometry[3] > scene.indices.size() - cluster.geometry[2])
            return fail("visibility cluster geometry range exceeds uploaded source arrays");
        for (float v : cluster.sphere) if (!std::isfinite(v)) return fail("visibility cluster sphere contains non-finite values");
        for (float v : cluster.cone) if (!std::isfinite(v)) return fail("visibility cluster cone contains non-finite values");
        if (cluster.sphere[3] < 0.0f) return fail("visibility cluster has a negative sphere radius");
        if (cluster.metadata[0] >= m_targets.materialCount) return fail("visibility cluster references a material outside the material buffer");
        if (cluster.cone[3] < -1.0f || cluster.cone[3] > 1.0f) return fail("visibility cluster cone cutoff is outside [-1,1]");
        if (cluster.cone[3] > 0.0f && std::abs(cluster.cone[0])+std::abs(cluster.cone[1])+std::abs(cluster.cone[2]) < 1e-6f)
            return fail("visibility cluster has a degenerate normal-cone axis");
        for (std::uint32_t i = 0; i < cluster.geometry[3]; ++i)
            if (scene.indices[cluster.geometry[2] + i] >= cluster.geometry[1]) return fail("visibility meshlet index is not local to its vertex range");
    }
    for (const auto& instance : scene.instances) {
        for (float v : instance.world) if (!std::isfinite(v)) return fail("visibility instance world matrix contains non-finite values");
        for (float v : instance.normal) if (!std::isfinite(v)) return fail("visibility instance normal matrix contains non-finite values");
    }
    for (const auto& candidate : scene.candidates)
        if (candidate.clusterIndex >= scene.clusters.size() || candidate.instanceIndex >= scene.instances.size())
            return fail("visibility candidate references a missing cluster or instance");
    for (const auto& vertex : scene.vertices) {
        for (float v : vertex.position) if (!std::isfinite(v)) return fail("visibility scene contains non-finite vertex positions");
        for (float v : vertex.normal) if (!std::isfinite(v)) return fail("visibility scene contains non-finite vertex normals");
        for (float v : vertex.uv) if (!std::isfinite(v)) return fail("visibility scene contains non-finite texture coordinates");
    }
    return true;
}

bool OpenGL43VisibilityBufferRenderer::uploadScene(const VisibilityScene& scene, std::string* error) {
    const auto fail = [&](const char* text) { if (error) *error = text; return false; };
    if (!m_initialized) return fail("visibility renderer is not initialized");
    if (!validateScene(scene, error)) return false;
    if (scene.candidates.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) / m_maxVerticesPerCluster)
        return fail("visibility indirect baseVertex exceeds signed 32-bit OpenGL range");
    if (scene.candidates.size() > std::numeric_limits<std::size_t>::max() / m_maxVerticesPerCluster)
        return fail("visibility output vertex count overflow");
    const std::size_t outputCount = scene.candidates.size() * static_cast<std::size_t>(m_maxVerticesPerCluster);
    if (!checkedSize(scene.vertices.size(), sizeof(GpuSourceVertex)) || !checkedSize(scene.clusters.size(), sizeof(GpuClusterRecord)) ||
        !checkedSize(scene.candidates.size(), sizeof(GpuCandidateRecord)) || !checkedSize(scene.instances.size(), sizeof(GpuInstanceRecord)) ||
        !checkedSize(outputCount, sizeof(GpuVisibilityVertex)) || !checkedSize(scene.indices.size(), sizeof(std::uint32_t)) ||
        !checkedSize(scene.candidates.size(), sizeof(DrawElementsIndirectCommand)))
        return fail("visibility scene buffer size overflow");

    const auto& g = m_gl;
    g.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffers[0]); upload(g, GL_SHADER_STORAGE_BUFFER, scene.vertices.data(), scene.vertices.size()*sizeof(GpuSourceVertex), GL_STATIC_DRAW);
    g.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffers[1]); upload(g, GL_SHADER_STORAGE_BUFFER, scene.clusters.data(), scene.clusters.size()*sizeof(GpuClusterRecord), GL_STATIC_DRAW);
    g.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffers[2]); upload(g, GL_SHADER_STORAGE_BUFFER, scene.candidates.data(), scene.candidates.size()*sizeof(GpuCandidateRecord), GL_DYNAMIC_DRAW);
    g.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffers[3]); upload(g, GL_SHADER_STORAGE_BUFFER, scene.instances.data(), scene.instances.size()*sizeof(GpuInstanceRecord), GL_DYNAMIC_DRAW);
    g.BindBuffer(GL_SHADER_STORAGE_BUFFER, m_buffers[4]); upload(g, GL_SHADER_STORAGE_BUFFER, nullptr, outputCount*sizeof(GpuVisibilityVertex), GL_DYNAMIC_DRAW);
    g.BindVertexArray(m_vertexArray);
    g.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_buffers[5]); upload(g, GL_ELEMENT_ARRAY_BUFFER, scene.indices.data(), scene.indices.size()*sizeof(std::uint32_t), GL_STATIC_DRAW);
    g.BindVertexArray(0);
    g.BindBuffer(GL_DRAW_INDIRECT_BUFFER, m_buffers[6]); upload(g, GL_DRAW_INDIRECT_BUFFER, nullptr, scene.candidates.size()*sizeof(DrawElementsIndirectCommand), GL_DYNAMIC_DRAW);
    m_candidateCount = static_cast<std::uint32_t>(scene.candidates.size());
    return true;
}

void OpenGL43VisibilityBufferRenderer::setFrameUniforms(GlUInt program, const VisibilityFrame& frame) {
    const auto& g=m_gl;
    const GlInt planes=g.GetUniformLocation(program,"uFrustumPlanes[0]");if(planes>=0)g.Uniform4fv(planes,6,frame.frustumPlanes.data());
    const GlInt camera=g.GetUniformLocation(program,"uCameraPosition");if(camera>=0)g.Uniform3f(camera,frame.cameraPosition[0],frame.cameraPosition[1],frame.cameraPosition[2]);
    setUniform1f(g,program,"uPixelScale",frame.pixelScale);
    setUniform1f(g,program,"uMinimumFeaturePixels",frame.minimumFeaturePixels);
    const GlInt vp=g.GetUniformLocation(program,"uViewProjection");if(vp>=0)g.UniformMatrix4fv(vp,1,0,frame.viewProjection.data());
    setUniform1ui(g,program,"uCandidateCount",m_candidateCount);
    setUniform1ui(g,program,"uMaxVerticesPerCluster",m_maxVerticesPerCluster);
    setUniform1i(g,program,"uUseHzb",frame.useHzb&&m_targets.hzbPyramidTexture?1:0);
    setUniform1i(g,program,"uReversedZ",frame.reversedZ?1:0);
}

bool OpenGL43VisibilityBufferRenderer::renderFrame(const VisibilityFrame& frame, VisibilityFrameStats* stats, std::string* error) {
    const auto fail=[&](const char* text){if(error)*error=text;return false;};
    if(!m_initialized)return fail("visibility renderer is not initialized");
    if(frame.width<=0||frame.height<=0||m_candidateCount==0)return fail("visibility frame dimensions/candidate count are invalid");
    if (!std::isfinite(frame.pixelScale) || !std::isfinite(frame.minimumFeaturePixels) || frame.pixelScale < 0.0f || frame.minimumFeaturePixels < 0.0f)
        return fail("visibility frame has invalid projected-size parameters");
    for (float v : frame.frustumPlanes) if (!std::isfinite(v)) return fail("visibility frame has non-finite frustum planes");
    for (float v : frame.cameraPosition) if (!std::isfinite(v)) return fail("visibility frame has non-finite camera position");
    for (float v : frame.viewProjection) if (!std::isfinite(v)) return fail("visibility frame has non-finite view-projection matrix");
    const auto& g=m_gl;
    // GPU cluster culling and per-instance expansion. One workgroup handles one candidate;
    // invisible command slots are written with count=0, so no GPU readback is needed.
    g.UseProgram(m_programs.clusterCull);
    // Keep the SSBO binding contract identical to vgeom_cluster_cull.comp:
    // 0=clusters, 1=candidates, 2=instances, 3=source vertices,
    // 4=GPU-expanded output vertices, 5=indirect draw commands.
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,0,m_buffers[1]);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,1,m_buffers[2]);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,2,m_buffers[3]);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,3,m_buffers[0]);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,4,m_buffers[4]);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,5,m_buffers[6]);
    if(frame.useHzb&&m_targets.hzbPyramidTexture){g.ActiveTexture(GL_TEXTURE0+7);g.BindTexture(GL_TEXTURE_2D,m_targets.hzbPyramidTexture);setUniform1i(g,m_programs.clusterCull,"uHzbPyramid",7);}
    setFrameUniforms(m_programs.clusterCull,frame);
    // GL 4.3 guarantees at least 65535 workgroups per dimension. Use a 2D
    // dispatch so large scenes do not exceed the X-axis dispatch limit.
    const GlUInt groupsX = std::min<GlUInt>(m_candidateCount, 65535u);
    const GlUInt groupsY = (m_candidateCount + groupsX - 1u) / groupsX;
    g.DispatchCompute(groupsX,groupsY,1);
    g.MemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT|GL_COMMAND_BARRIER_BIT|GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);

    // Integer visibility pass. The FBO must contain RGBA32UI at color 0, RGBA16F
    // at color 1 and a depth attachment. Each indirect command is zero-count when culled.
    g.BindFramebuffer(GL_FRAMEBUFFER,m_targets.visibilityFramebuffer);
    g.Viewport(0,0,frame.width,frame.height);
    const GlUInt idClear[4]{0,0,0,0};const float auxClear[4]{0,0,0,0};
    g.DepthMask(1);
    g.ClearBufferuiv(GL_COLOR,0,idClear);g.ClearBufferfv(GL_COLOR,1,auxClear);g.ClearDepth(frame.reversedZ ? 0.0 : 1.0);g.Clear(GL_DEPTH_BUFFER_BIT);
    g.Enable(GL_DEPTH_TEST);g.DepthFunc(frame.reversedZ ? GL_GREATER : GL_LESS);
    g.UseProgram(m_programs.visibility);
    const GlInt vp=g.GetUniformLocation(m_programs.visibility,"uViewProjection");if(vp>=0)g.UniformMatrix4fv(vp,1,0,frame.viewProjection.data());
    g.BindVertexArray(m_vertexArray);
    g.BindBuffer(GL_DRAW_INDIRECT_BUFFER,m_buffers[6]);
    g.MultiDrawElementsIndirect(GL_TRIANGLES,GL_UNSIGNED_INT,nullptr,static_cast<GlSize>(m_candidateCount),0);
    g.MemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT|GL_TEXTURE_FETCH_BARRIER_BIT);

    // Deferred material resolve into the caller's output framebuffer.
    g.BindFramebuffer(GL_FRAMEBUFFER,m_targets.outputFramebuffer);g.Viewport(0,0,frame.width,frame.height);
    g.Disable(GL_DEPTH_TEST);g.UseProgram(m_programs.materialResolve);
    g.ActiveTexture(GL_TEXTURE0);g.BindTexture(GL_TEXTURE_2D,m_targets.visibilityIdTexture);setUniform1i(g,m_programs.materialResolve,"uVisibilityTexture",0);
    g.ActiveTexture(GL_TEXTURE0+1);g.BindTexture(GL_TEXTURE_2D,m_targets.visibilityAuxTexture);setUniform1i(g,m_programs.materialResolve,"uVisibilityAux",1);
    g.ActiveTexture(GL_TEXTURE0+2);g.BindTexture(GL_TEXTURE_2D,m_targets.albedoAtlasTexture);setUniform1i(g,m_programs.materialResolve,"uAlbedoAtlas",2);
    g.BindBufferBase(GL_SHADER_STORAGE_BUFFER,4,m_targets.materialBuffer);
    setUniform2i(g,m_programs.materialResolve,"uVisibilitySize",frame.width,frame.height);
    setUniform1ui(g,m_programs.materialResolve,"uMaterialCount",m_targets.materialCount);
    const GlInt light=g.GetUniformLocation(m_programs.materialResolve,"uLightDirection");if(light>=0)g.Uniform3f(light,frame.lightDirection[0],frame.lightDirection[1],frame.lightDirection[2]);
    g.BindVertexArray(m_targets.fullscreenVertexArray);g.DrawArrays(GL_TRIANGLES,0,3);g.BindVertexArray(0);
    g.MemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT);
    if(stats)*stats={m_candidateCount,m_candidateCount,true,true};
    return true;
}

void OpenGL43VisibilityBufferRenderer::shutdown() noexcept {
    if(m_gl.DeleteVertexArrays&&m_vertexArray)m_gl.DeleteVertexArrays(1,&m_vertexArray);
    if(m_gl.DeleteBuffers){std::array<GlUInt,7> live{};std::size_t count=0;for(auto id:m_buffers)if(id)live[count++]=id;if(count)m_gl.DeleteBuffers(static_cast<GlSize>(count),live.data());}
    m_buffers.fill(0);m_vertexArray=0;m_candidateCount=0;m_initialized=false;m_gl={};m_programs={};m_targets={};
}

} // namespace irrcry::graphics::vgeom
