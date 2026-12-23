#pragma once
#include "material/MaterialGraph.h"
#include "runtime/ParticleSystem.h"
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace irrcry::authoring::material {
struct TextureSlot final { std::string name; std::filesystem::path path; bool required{false}; bool srgb{true}; };
struct Parameter final { std::string name; std::vector<float> value; bool locked{false}; };
struct MaterialDocument final {
    std::string name;
    std::filesystem::path sourcePath;
    irrcry::material::Graph graph;
    std::vector<TextureSlot> textures;
    std::vector<Parameter> parameters;
    std::vector<std::string> subMaterials;
    bool shaderGenerationEnabled{true};
    [[nodiscard]] std::vector<std::string> validate(const std::filesystem::path& projectRoot)const;
    bool setParameter(std::string_view name,std::vector<float> value);
    bool assignSubMaterial(std::size_t slot,std::string path);
    [[nodiscard]] irrcry::material::CompiledMaterial compile(irrcry::shader::Target target)const;
    bool compileToCache(irrcry::shader::Target target,const std::filesystem::path& cacheFile,irrcry::material::CompiledMaterial* result=nullptr,std::string* error=nullptr)const;
    [[nodiscard]] std::string toJson()const;
    static bool fromJson(std::string_view json,MaterialDocument& out,std::string* error=nullptr);
};
}

namespace irrcry::authoring::particle {
enum class Shape : std::uint8_t { Point, Sphere, Cone, Box, MeshSurface };
enum class Modifier : std::uint8_t { Gravity, Drag, RadialForce, Turbulence, CollisionPlane, ColorOverLife, SizeOverLife, RotationOverLife };
struct CurveKey final { float time{}; float value{}; };
struct Curve final { std::vector<CurveKey> keys; [[nodiscard]] float sample(float t,float fallback=0)const noexcept; [[nodiscard]] bool valid()const noexcept; };
struct Effect final {
    std::string name;
    Shape shape{Shape::Point};
    runtime::ParticleEmitterConfig emitter{};
    std::vector<Modifier> modifiers{Modifier::Gravity,Modifier::ColorOverLife,Modifier::SizeOverLife};
    Curve sizeCurve{{{0,1},{1,0}}};
    Curve alphaCurve{{{0,1},{1,0}}};
    Curve speedCurve{{{0,1},{1,1}}};
    core::Vec3 shapeExtents{1.0f,1.0f,1.0f};
    std::vector<core::Vec3> meshSurfaceSamples;
    float dragCoefficient{0.25f};
    float radialForceStrength{0.0f};
    float turbulenceStrength{0.0f};
    float collisionPlaneY{0.0f};
    float rotationSpeedRadians{0.0f};
    core::Vec3 radialOrigin{};
    bool loop{true};
    [[nodiscard]] std::vector<std::string> validate()const;
    [[nodiscard]] std::string toJson()const;
    static bool fromJson(std::string_view json,Effect& out,std::string* error=nullptr);
};
class Preview final {
public: bool setEffect(const Effect& effect,std::string* error=nullptr); void play()noexcept; void stop()noexcept; void update(float dt); void setOrigin(core::Vec3 origin)noexcept; [[nodiscard]] const runtime::ParticleEmitter* emitter()const noexcept{return emitter_?&*emitter_:nullptr;}
private: std::optional<runtime::ParticleEmitter> emitter_; Effect effect_{}; core::Vec3 origin_{}; std::uint32_t randomState_{1}; bool playing_{false};
};
}
