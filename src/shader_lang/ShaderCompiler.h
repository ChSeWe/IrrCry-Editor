#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <cstdint>
namespace irrcry::shader {
enum class Target { LegacyGL21, KeplerGL33, KeplerGL33Nvidia };
enum class ShaderType { Spatial, CanvasItem, Particles };
struct Diagnostic { std::size_t line{1}, column{1}; std::string message; };
struct Uniform { std::string type,name,hint,defaultValue; bool tierStatic{}; };
struct CompileOptions { bool specializeTierStatic{}; std::unordered_map<std::string,std::string> staticValues; };
struct Result {
    bool success{}; ShaderType type{ShaderType::Spatial}; Target target{Target::KeplerGL33};
    std::string renderModes; std::vector<Uniform> uniforms;
    std::string vertexSource, fragmentSource; Diagnostic diagnostic; std::uint64_t variantHash{};
};
// Compiles the supported Godot-inspired .eshader subset to GLSL 1.20 or 3.30.
[[nodiscard]] const char* targetName(Target target) noexcept;
Result compile(std::string_view source, Target target);
Result compile(std::string_view source, Target target, const CompileOptions& options);
} // namespace irrcry::shader
