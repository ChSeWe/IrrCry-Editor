#pragma once
#include "scripting/ScriptBindingRegistry.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::scripting {

/**
 * Rev. 11 graph-editor user classes (.eclass). The authoring file is readable
 * JSON with a stable key order so class changes stay diff/Git friendly; parse
 * validates GUIDs, names, types and base/parent references, serializeEClass
 * emits the same format.
 */
bool parseEClass(std::string_view json, ScriptClassDefinition& out, std::string* error = nullptr);
[[nodiscard]] std::string serializeEClass(const ScriptClassDefinition& definition);
bool loadEClass(const std::filesystem::path& file, ScriptClassDefinition& out, std::string* error = nullptr);
bool saveEClass(const std::filesystem::path& file, const ScriptClassDefinition& definition, std::string* error = nullptr);

/**
 * Dual-target codegen.
 *
 * - Lua target: fast prototyping and live reload; the emitted script follows the
 *   LuaRuntime class contract (metatable class, SerializeField defaults, lifecycle
 *   hooks on_init/on_tick/on_fixed_tick/on_collision_enter/on_destroy, CustomFunctions).
 * - C++20 target: <ClassName>.generated.h/.cpp for export builds; registers the class
 *   in the ScriptBindingRegistry and exposes a NativeScriptClassEntry factory used by
 *   the GameScripts module aggregator. Gated at build/exposure level by
 *   ENABLE_GRAPH_CLASS_CPP_CODEGEN; the generator itself is always available.
 */
bool generateLuaClass(const ScriptClassDefinition& definition, std::string& out, std::string* error = nullptr);

struct CppClassCodegen final {
    std::string className;
    std::string header; // <ClassName>.generated.h
    std::string source; // <ClassName>.generated.cpp
};
bool generateCppClass(const ScriptClassDefinition& definition, CppClassCodegen& out, std::string* error = nullptr);

/** Emits GameScripts.generated.cpp: the module aggregator listing every class entry. */
bool generateCppModule(const std::vector<ScriptClassDefinition>& definitions, std::string& out, std::string* error = nullptr);

} // namespace irrcry::scripting
