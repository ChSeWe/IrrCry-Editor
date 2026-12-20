#pragma once
#include "assets_format/EAsset.h"
#include "shader_lang/ShaderCompiler.h"
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
namespace irrcry::material {
enum class NodeKind : std::uint8_t {
    Scalar, Vector3, Vector4, Parameter, TextureSample2D,
    Add, Subtract, Multiply, Lerp, Clamp, Dot, Normalize, Fresnel,
    Time, UV, StaticSwitchParameter, Output,
    // Material math nodes (append-only to preserve existing serialized enum values).
    Absolute, OneMinus, Sine, Cosine, Power, Minimum, Maximum, Saturate,
    SmoothStep, MultiplyAdd, Cross, Length, Distance, Reflect, Refract, Step,
    // Extended scalar/vector utility nodes (append-only graph schema IDs).
    ArcSine, ArcCosine, ArcTangent, Tangent, Atan2, Exponential, Logarithm,
    Log2, SquareRoot, Floor, Ceiling, Fraction, Modulo, Negate, Compare,
    VectorRotate, VectorScale, VectorClamp,
    // Procedural shader textures; append-only so existing serialized IDs stay stable.
    TextureChecker, TextureGradient, TextureWave, TextureCellHash, TextureCellDistance
};
enum class BlendMode : std::uint8_t { Opaque, Masked, Translucent, Additive };
enum class ShadingModel : std::uint8_t { DefaultLit, Unlit, FoliageSubsurface };
struct ValueType { std::string name{"float"}; };
struct Node { std::uint32_t id{};NodeKind kind{NodeKind::Scalar};std::string name;std::string parameterName;ValueType type{};std::vector<float> value{0.0f};std::string texturePath; };
struct Link { std::uint32_t from{},to{};std::string input; };
struct Graph { std::vector<Node> nodes;std::vector<Link> links;std::uint32_t outputNode{};shader::ShaderType shaderType{shader::ShaderType::Spatial};BlendMode blendMode{BlendMode::Opaque};ShadingModel shadingModel{ShadingModel::DefaultLit};bool doubleSided{};bool addNode(Node);bool connect(Link,std::string*error=nullptr);const Node* find(std::uint32_t)const noexcept; };
bool parseGraphJson(std::string_view,Graph&,std::string*error=nullptr);
std::string serializeGraphJson(const Graph&);
bool loadGraphJson(const std::filesystem::path&,Graph&,std::string*error=nullptr);
bool saveGraphJson(const std::filesystem::path&,const Graph&,std::string*error=nullptr);
struct Parameter { std::string name,type;std::vector<float> value;std::string texture; };
struct Instance { assetfmt::Guid parent{};std::map<std::string,Parameter,std::less<>> overrides; };
std::string serializeInstanceJson(const Instance& instance);
bool parseInstanceJson(std::string_view source,Instance& out,std::string* error=nullptr);
bool saveInstanceAsset(const std::filesystem::path& path,assetfmt::Guid guid,const Instance& instance,std::string* error=nullptr);
bool loadInstanceAsset(const std::filesystem::path& path,Instance& out,assetfmt::Guid* assetGuid=nullptr,std::string* error=nullptr);
struct CompiledMaterial { shader::Result shader;std::uint64_t cacheKey{};std::vector<Parameter> parameters;std::vector<std::string> diagnostics; };
class Compiler final {
public: CompiledMaterial compile(const Graph&,shader::Target)const;
    bool compileToCache(const Graph&,shader::Target,const std::filesystem::path&,CompiledMaterial*result=nullptr,std::string*error=nullptr)const;
};
class MaterialBinding final {
public: void setBase(CompiledMaterial value);bool apply(const Instance&,std::string*error=nullptr);[[nodiscard]]const CompiledMaterial& compiled()const noexcept{return active_;}[[nodiscard]]const std::map<std::string,Parameter,std::less<>>& values()const noexcept{return values_;}
private:CompiledMaterial base_,active_;std::map<std::string,Parameter,std::less<>>values_;
};
} // namespace irrcry::material
