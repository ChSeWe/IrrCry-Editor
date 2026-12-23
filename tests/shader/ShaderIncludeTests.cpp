#include "shader_lang/ShaderCompiler.h"
#include "shader_lang/ShaderIncludes.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
static void write(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << value;
    assert(out.good());
}

int main() {
    using namespace irrcry;
    const fs::path root = fs::temp_directory_path() / "irrcry-shader-include-tests";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    write(root / "common" / "surface.eshaderinc", "#pragma once\nuniform float roughness = 0.6;\n");
    write(root / "nested" / "light.eshaderinc", "uniform float exposure = 1.0;\n");
    write(root / "main.eshader",
          "#include \"common/surface.eshaderinc\"\n"
          "#include \"common/surface.eshaderinc\"\n"
          "#include \"nested/light.eshaderinc\"\n"
          "shader_type spatial;\n"
          "void fragment() { ALBEDO = vec3(roughness * exposure); }\n");

    shader::IncludeOptions options; options.allowedRoot = root;
    const auto expanded = shader::preprocessFile(root / "main.eshader", options);
    assert(expanded.success);
    assert(expanded.source.find("uniform float roughness") != std::string::npos);
    assert(expanded.source.find("uniform float exposure") != std::string::npos);
    const auto first = expanded.source.find("uniform float roughness");
    assert(first == expanded.source.rfind("uniform float roughness")); // pragma once
    assert(expanded.dependencies.size() == 2);
    write(root / "commented.eshader", "/*\n#include \"missing.eshaderinc\"\n#pragma once\n*/\n// #include \"also_missing.eshaderinc\"\n#include \"nested/light.eshaderinc\"\n");
    const auto comments = shader::preprocessFile(root / "commented.eshader", options);
    assert(comments.success);
    assert(comments.dependencies.size() == 1);
    assert(comments.source.find("#include \"missing.eshaderinc\"") != std::string::npos);
    const auto compiled = shader::compile(expanded.source, shader::Target::KeplerGL33);
    assert(compiled.success && compiled.uniforms.size() == 2);

    write(root / "cycle-a.eshaderinc", "#include \"cycle-b.eshaderinc\"\n");
    write(root / "cycle-b.eshaderinc", "#include \"cycle-a.eshaderinc\"\n");
    write(root / "cycle.eshader", "#include \"cycle-a.eshaderinc\"\nshader_type spatial;\n");
    const auto cycle = shader::preprocessFile(root / "cycle.eshader", options);
    assert(!cycle.success && cycle.diagnostic.message.find("cyclic") != std::string::npos);

    write(root / "escape.eshader", "#include \"../outside.eshaderinc\"\n");
    const auto traversal = shader::preprocessFile(root / "escape.eshader", options);
    assert(!traversal.success && traversal.diagnostic.message.find("safe and relative") != std::string::npos);

    write(root / "bad.eshader", "#include <common/surface.eshaderinc>\n");
    const auto badSyntax = shader::preprocessFile(root / "bad.eshader", options);
    assert(!badSyntax.success);

    options.maximumDepth = 1;
    write(root / "deep-a.eshaderinc", "#include \"deep-b.eshaderinc\"\n");
    write(root / "deep-b.eshaderinc", "uniform float x = 1.0;\n");
    write(root / "deep.eshader", "#include \"deep-a.eshaderinc\"\n");
    const auto tooDeep = shader::preprocessFile(root / "deep.eshader", options);
    assert(!tooDeep.success && tooDeep.diagnostic.message.find("depth") != std::string::npos);

    options.maximumDepth = 8;
    options.maximumExpandedBytes = 32;
    const auto tooLarge = shader::preprocessIncludes(std::string(40, 'x'), root / "large.eshader", options);
    assert(!tooLarge.success && tooLarge.diagnostic.message.find("maximum source size") != std::string::npos);

    fs::remove_all(root, ec);
    std::cout << "Shader include preprocessor tests: PASS\n";
    return 0;
}
