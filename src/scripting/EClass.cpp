#include "core/Utf8Path.h"
#include "scripting/EClass.h"
#include "core/Json.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace irrcry::scripting {
namespace {
using core::json::Value;

std::string readTextFile(const std::filesystem::path& file, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open .eclass file: " + core::pathToUtf8(file);
        return {};
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

bool writeTextFile(const std::filesystem::path& file, std::string_view text, std::string* error) {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (error) *error = "cannot write .eclass file: " + core::pathToUtf8(file);
        return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    return out.good();
}

[[nodiscard]] std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buffer;
                } else {
                    out += c;
                }
        }
    }
    out += '"';
    return out;
}

bool requireString(const Value& root, std::string_view key, std::string& out, std::string* error) {
    if (!core::json::asString(root.get(key), out)) {
        if (error) *error = std::string("missing or invalid string field '") + std::string(key) + "'";
        return false;
    }
    return true;
}

bool isReservedGeneratedMember(std::string_view name) noexcept {
    constexpr std::string_view reserved[] = {
        "on_init", "on_tick", "on_fixed_tick", "on_collision_enter", "on_destroy",
        "registerClass", "scriptClassEntry", "invokeCustomFunction"
    };
    for (const auto candidate : reserved) if (name == candidate) return true;
    return false;
}

bool validateCodegenDefinition(const ScriptClassDefinition& definition, std::string* error) {
    const auto fail = [error](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!ScriptBindingRegistry::isValidClassName(definition.name))
        return fail("class name '" + definition.name + "' is not a valid identifier");
    if (definition.classGuid.isZero()) return fail("class '" + definition.name + "' has no class GUID");
    for (std::size_t i = 0; i < definition.serializeFields.size(); ++i) {
        const auto& field = definition.serializeFields[i];
        if (!ScriptBindingRegistry::isValidFieldName(field.name) || isReservedGeneratedMember(field.name))
            return fail("SerializeField name '" + field.name + "' is not a valid generated member name");
        if (field.defaultValue.type != field.type)
            return fail("SerializeField '" + field.name + "' has a default value type that does not match its declaration");
        for (std::size_t j = i + 1; j < definition.serializeFields.size(); ++j)
            if (field.name == definition.serializeFields[j].name)
                return fail("duplicate SerializeField '" + field.name + "'");
    }
    for (std::size_t i = 0; i < definition.customFunctions.size(); ++i) {
        const auto& function = definition.customFunctions[i];
        if (!ScriptBindingRegistry::isValidFieldName(function.name) || isReservedGeneratedMember(function.name))
            return fail("custom function name '" + function.name + "' is not a valid generated member name");
        if (function.parameterTypes.size() > 32)
            return fail("custom function '" + function.name + "' exceeds the 32-parameter limit");
        for (const auto& field : definition.serializeFields)
            if (field.name == function.name)
                return fail("custom function '" + function.name + "' conflicts with a SerializeField");
        for (std::size_t j = i + 1; j < definition.customFunctions.size(); ++j)
            if (function.name == definition.customFunctions[j].name)
                return fail("duplicate custom function '" + function.name + "'");
    }
    for (std::size_t i = 0; i < definition.events.size(); ++i) {
        if (!ScriptBindingRegistry::isValidFieldName(definition.events[i].name))
            return fail("event name '" + definition.events[i].name + "' is not a valid identifier");
        for (std::size_t j = i + 1; j < definition.events.size(); ++j)
            if (definition.events[i].name == definition.events[j].name)
                return fail("duplicate event name '" + definition.events[i].name + "'");
    }
    return true;
}
} // namespace

bool parseEClass(std::string_view json, ScriptClassDefinition& out, std::string* error) {
    Value root;
    try {
        root = core::json::Parser(json).parse();
    } catch (const std::exception& e) {
        if (error) *error = std::string(".eclass JSON parse failed: ") + e.what();
        return false;
    }
    if (!root.isObject()) {
        if (error) *error = ".eclass root must be a JSON object";
        return false;
    }
    std::string format;
    if (!requireString(root, "format", format, error) || format != "irrcry.eclass") {
        if (error && error->empty()) *error = "unsupported .eclass format header";
        return false;
    }
    const auto* versionNode = root.get("version");
    if (!versionNode || !versionNode->isNumber() || versionNode->number() != 1.0) {
        if (error) *error = "unsupported .eclass version";
        return false;
    }
    ScriptClassDefinition definition;
    std::string guidText;
    if (!requireString(root, "classGuid", guidText, error)) return false;
    if (!assetfmt::Guid::parseUuid(guidText, definition.classGuid)) {
        if (error) *error = "classGuid is not a valid UUID";
        return false;
    }
    if (!requireString(root, "name", definition.name, error)) return false;
    if (!ScriptBindingRegistry::isValidClassName(definition.name)) {
        if (error) *error = "class name '" + definition.name + "' is not a valid identifier";
        return false;
    }
    std::string baseText;
    if (!requireString(root, "base", baseText, error)) return false;
    const auto base = parseClassBase(baseText);
    if (!base) {
        if (error) *error = "unknown .eclass base class: " + baseText;
        return false;
    }
    definition.base = *base;
    if (const auto* parent = root.get("parent"); parent != nullptr && parent->isString() && !parent->string().empty()) {
        if (!assetfmt::Guid::parseUuid(parent->string(), definition.parentClassGuid)) {
            if (error) *error = "parent is not a valid UUID";
            return false;
        }
    }
    std::string backendText;
    if (!requireString(root, "backend", backendText, error)) return false;
    if (backendText == "lua") definition.backend = ScriptBackend::Lua;
    else if (backendText == "cpp") definition.backend = ScriptBackend::NativeCpp;
    else {
        if (error) *error = "unknown script backend: " + backendText;
        return false;
    }
    (void)core::json::asString(root.get("sourcePath"), definition.sourcePath);
    if (const auto* fields = root.get("fields"); fields != nullptr) {
        if (!fields->isArray()) {
            if (error) *error = "'fields' must be an array";
            return false;
        }
        for (const auto& fieldNode : fields->array()) {
            if (!fieldNode.isObject()) {
                if (error) *error = "field entries must be objects";
                return false;
            }
            ScriptField field;
            if (!requireString(fieldNode, "name", field.name, error)) return false;
            if (!ScriptBindingRegistry::isValidFieldName(field.name)) {
                if (error) *error = "SerializeField name '" + field.name + "' is not a valid identifier";
                return false;
            }
            std::string typeText;
            if (!requireString(fieldNode, "type", typeText, error)) return false;
            const auto type = parsePropertyType(typeText);
            if (!type) {
                if (error) *error = "unknown SerializeField type '" + typeText + "' for field " + field.name;
                return false;
            }
            field.type = *type;
            std::string defaultText = "null";
            if (const auto* defaultNode = fieldNode.get("default"); defaultNode != nullptr)
                defaultText = core::json::dump(*defaultNode);
            if (defaultText != "null") {
                const auto value = parseValue(*type, defaultText);
                if (!value) {
                    if (error) *error = "default value for field " + field.name + " does not match type " + typeText;
                    return false;
                }
                field.defaultValue = *value;
            } else {
                field.defaultValue.type = *type;
            }
            definition.serializeFields.push_back(std::move(field));
        }
    }
    if (const auto* functions = root.get("functions"); functions != nullptr) {
        if (!functions->isArray()) {
            if (error) *error = "'functions' must be an array";
            return false;
        }
        for (const auto& functionNode : functions->array()) {
            if (!functionNode.isObject()) {
                if (error) *error = "function entries must be objects";
                return false;
            }
            ScriptFunction function;
            if (!requireString(functionNode, "name", function.name, error)) return false;
            if (!ScriptBindingRegistry::isValidFieldName(function.name)) {
                if (error) *error = "function name '" + function.name + "' is not a valid identifier";
                return false;
            }
            if (const auto* params = functionNode.get("params"); params != nullptr && params->isArray()) {
                for (const auto& param : params->array()) {
                    if (!param.isString()) {
                        if (error) *error = "parameter types must be strings";
                        return false;
                    }
                    const auto type = parsePropertyType(param.string());
                    if (!type) {
                        if (error) *error = "unknown parameter type '" + param.string() + "' in function " + function.name;
                        return false;
                    }
                    function.parameterTypes.push_back(*type);
                    if (function.parameterTypes.size() > 32) {
                        if (error) *error = "custom function '" + function.name + "' exceeds the 32-parameter limit";
                        return false;
                    }
                }
            } else if (params != nullptr) {
                if (error) *error = "'params' must be an array";
                return false;
            }
            for (const auto& existing : definition.customFunctions) {
                if (existing.name == function.name) {
                    if (error) *error = "duplicate custom function '" + function.name + "'";
                    return false;
                }
            }
            definition.customFunctions.push_back(std::move(function));
        }
    }
    if (const auto* events = root.get("events"); events != nullptr) {
        if (!events->isArray()) {
            if (error) *error = "'events' must be an array";
            return false;
        }
        for (const auto& eventNode : events->array()) {
            if (!eventNode.isObject()) {
                if (error) *error = "event entries must be objects";
                return false;
            }
            ScriptEvent event;
            if (!requireString(eventNode, "name", event.name, error)) return false;
            if (!ScriptBindingRegistry::isValidFieldName(event.name)) {
                if (error) *error = "event name '" + event.name + "' is not a valid identifier";
                return false;
            }
            definition.events.push_back(std::move(event));
        }
    }
    out = std::move(definition);
    return true;
}

std::string serializeEClass(const ScriptClassDefinition& definition) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"format\": \"irrcry.eclass\",\n";
    out << "  \"version\": 1,\n";
    out << "  \"classGuid\": " << quoted(definition.classGuid.toString()) << ",\n";
    out << "  \"name\": " << quoted(definition.name) << ",\n";
    out << "  \"base\": " << quoted(toString(definition.base)) << ",\n";
    out << "  \"parent\": " << quoted(definition.parentClassGuid.isZero() ? std::string{} : definition.parentClassGuid.toString()) << ",\n";
    out << "  \"backend\": " << quoted(toString(definition.backend)) << ",\n";
    out << "  \"sourcePath\": " << quoted(definition.sourcePath) << ",\n";
    out << "  \"fields\": [";
    for (std::size_t i = 0; i < definition.serializeFields.size(); ++i) {
        const auto& field = definition.serializeFields[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    { \"name\": " << quoted(field.name) << ", \"type\": " << quoted(toString(field.type))
            << ", \"default\": " << serializeValue(field.defaultValue) << " }";
    }
    out << (definition.serializeFields.empty() ? "]" : "\n  ]") << ",\n";
    out << "  \"functions\": [";
    for (std::size_t i = 0; i < definition.customFunctions.size(); ++i) {
        const auto& function = definition.customFunctions[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    { \"name\": " << quoted(function.name) << ", \"params\": [";
        for (std::size_t j = 0; j < function.parameterTypes.size(); ++j)
            out << (j == 0 ? "" : ", ") << quoted(toString(function.parameterTypes[j]));
        out << "] }";
    }
    out << (definition.customFunctions.empty() ? "]" : "\n  ]") << ",\n";
    out << "  \"events\": [";
    for (std::size_t i = 0; i < definition.events.size(); ++i) {
        out << (i == 0 ? "\n" : ",\n");
        out << "    { \"name\": " << quoted(definition.events[i].name) << " }";
    }
    out << (definition.events.empty() ? "]" : "\n  ]") << "\n";
    out << "}\n";
    return out.str();
}

bool loadEClass(const std::filesystem::path& file, ScriptClassDefinition& out, std::string* error) {
    const auto text = readTextFile(file, error);
    if (text.empty() && error && !error->empty()) return false;
    return parseEClass(text, out, error);
}

bool saveEClass(const std::filesystem::path& file, const ScriptClassDefinition& definition, std::string* error) {
    return writeTextFile(file, serializeEClass(definition), error);
}

namespace {
// Formats a float as a C++/Lua friendly literal that always carries a decimal point
// (so "55.0f" is emitted instead of the ostream default "55").
std::string floatLiteral(float value, const char* suffix) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", static_cast<double>(value));
    std::string text = buffer;
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find("inf") == std::string::npos && text.find("nan") == std::string::npos)
        text += ".0";
    text += suffix;
    return text;
}

const char* cppPropertyTypeName(ScriptPropertyType type) noexcept {
    switch (type) {
        case ScriptPropertyType::Float: return "Float";
        case ScriptPropertyType::Int: return "Int";
        case ScriptPropertyType::Bool: return "Bool";
        case ScriptPropertyType::Vec2: return "Vec2";
        case ScriptPropertyType::Vec3: return "Vec3";
        case ScriptPropertyType::EntityGuid: return "EntityGuid";
        case ScriptPropertyType::AssetGuid: return "AssetGuid";
    }
    return "Float";
}

void emitLuaDefaultValue(std::ostringstream& out, const ScriptValue& value) {
    switch (value.type) {
        case ScriptPropertyType::Float: out << floatLiteral(value.floatValue, ""); break;
        case ScriptPropertyType::Int: out << value.intValue; break;
        case ScriptPropertyType::Bool: out << (value.boolValue ? "true" : "false"); break;
        case ScriptPropertyType::Vec2: out << "{ x = " << value.vec2Value.x << ", y = " << value.vec2Value.y << " }"; break;
        case ScriptPropertyType::Vec3: out << "{ x = " << value.vec3Value.x << ", y = " << value.vec3Value.y << ", z = " << value.vec3Value.z << " }"; break;
        case ScriptPropertyType::EntityGuid: out << static_cast<std::uint64_t>(value.intValue); break;
        case ScriptPropertyType::AssetGuid: out << quoted(value.guidValue.toString()); break;
    }
}
} // namespace

bool generateLuaClass(const ScriptClassDefinition& definition, std::string& out, std::string* error) {
    if (!validateCodegenDefinition(definition, error)) return false;
    std::ostringstream lua;
    lua << "-- " << definition.name << ".lua — generated by IrrCry Rev. 11 class codegen\n";
    lua << "-- Class GUID: " << definition.classGuid.toString() << " | Base: " << toString(definition.base)
        << " | Backend: lua\n";
    lua << "local Class = {}\nClass.__index = Class\n\n";
    lua << "-- SerializeFields (class defaults; overrides live on instances)\n";
    if (definition.serializeFields.empty()) lua << "-- (none)\n";
    for (const auto& field : definition.serializeFields) {
        lua << "Class." << field.name << " = ";
        emitLuaDefaultValue(lua, field.defaultValue);
        lua << "\n";
    }
    lua << "\n-- Lifecycle hooks\n";
    lua << "function Class:on_init(ctx) end\n";
    lua << "function Class:on_tick(ctx, dt) end\n";
    lua << "function Class:on_fixed_tick(ctx, dt) end\n";
    lua << "function Class:on_collision_enter(ctx, other) end\n";
    lua << "function Class:on_destroy(ctx) end\n";
    if (!definition.customFunctions.empty()) {
        lua << "\n-- CustomFunctions\n";
        for (const auto& function : definition.customFunctions) {
            lua << "function Class:" << function.name << "(";
            for (std::size_t i = 0; i < function.parameterTypes.size(); ++i)
                lua << (i == 0 ? "p" : ", p") << (i + 1);
            lua << ") end\n";
        }
    }
    if (!definition.events.empty()) {
        lua << "\n-- Events (emit with ctx:emit_event(\"<name>\"))\n";
        for (const auto& event : definition.events) lua << "--   " << event.name << "\n";
    }
    lua << "\nreturn Class\n";
    out = lua.str();
    return true;
}

bool generateCppClass(const ScriptClassDefinition& definition, CppClassCodegen& out, std::string* error) {
    if (!validateCodegenDefinition(definition, error)) return false;
    const auto guard = [&] {
        std::string g = definition.name;
        std::transform(g.begin(), g.end(), g.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return "IRRCRY_GEN_" + g + "_H";
    }();

    std::ostringstream header;
    header << "// " << definition.name << ".generated.h — generated by IrrCry Rev. 11 class codegen. Do not edit.\n";
    header << "// Class GUID: " << definition.classGuid.toString() << " | Base: " << toString(definition.base)
           << " | Backend: " << toString(definition.backend) << "\n";
    header << "#pragma once\n#ifndef " << guard << "\n#define " << guard << "\n\n";
    header << "#include \"scripting/ScriptBindingRegistry.h\"\n\n";
    header << "namespace irrcry::game::scripts {\n\n";
    header << "class " << definition.name << " final {\npublic:\n";
    header << "    // SerializeFields\n";
    for (const auto& field : definition.serializeFields) {
        header << "    ";
        switch (field.type) {
            case ScriptPropertyType::Float: header << "float " << field.name << "{" << floatLiteral(field.defaultValue.floatValue, "f") << "};"; break;
            case ScriptPropertyType::Int: header << "std::int64_t " << field.name << "{" << field.defaultValue.intValue << "};"; break;
            case ScriptPropertyType::Bool: header << "bool " << field.name << "{" << (field.defaultValue.boolValue ? "true" : "false") << "};"; break;
            case ScriptPropertyType::Vec2: header << "irrcry::core::Vec2 " << field.name << "{" << floatLiteral(field.defaultValue.vec2Value.x, "f") << ", " << floatLiteral(field.defaultValue.vec2Value.y, "f") << "};"; break;
            case ScriptPropertyType::Vec3: header << "irrcry::core::Vec3 " << field.name << "{" << floatLiteral(field.defaultValue.vec3Value.x, "f") << ", " << floatLiteral(field.defaultValue.vec3Value.y, "f") << ", " << floatLiteral(field.defaultValue.vec3Value.z, "f") << "};"; break;
            case ScriptPropertyType::EntityGuid: header << "std::uint64_t " << field.name << "{" << static_cast<std::uint64_t>(field.defaultValue.intValue) << "};"; break;
            case ScriptPropertyType::AssetGuid: header << "irrcry::assetfmt::Guid " << field.name << "{irrcry::assetfmt::Guid{" << quoted(field.defaultValue.guidValue.toString()) << "}};"; break;
        }
        header << "\n";
    }
    header << "\n    // Lifecycle hooks\n";
    header << "    void on_init(const irrcry::scripting::ScriptContext& ctx);\n";
    header << "    void on_tick(const irrcry::scripting::ScriptContext& ctx, double deltaSeconds);\n";
    header << "    void on_fixed_tick(const irrcry::scripting::ScriptContext& ctx, double deltaSeconds);\n";
    header << "    void on_collision_enter(const irrcry::scripting::ScriptContext& ctx, irrcry::core::EntityId other);\n";
    header << "    void on_destroy(const irrcry::scripting::ScriptContext& ctx);\n";
    if (!definition.customFunctions.empty()) {
        header << "\n    // CustomFunctions\n";
        for (const auto& function : definition.customFunctions) {
            header << "    [[nodiscard]] bool " << function.name << "(const irrcry::scripting::ScriptContext& ctx";
            if (!function.parameterTypes.empty()) header << ", ";
            for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
                switch (function.parameterTypes[i]) {
                    case ScriptPropertyType::Float: header << "float p" << (i + 1); break;
                    case ScriptPropertyType::Int: header << "std::int64_t p" << (i + 1); break;
                    case ScriptPropertyType::Bool: header << "bool p" << (i + 1); break;
                    case ScriptPropertyType::Vec2: header << "irrcry::core::Vec2 p" << (i + 1); break;
                    case ScriptPropertyType::Vec3: header << "irrcry::core::Vec3 p" << (i + 1); break;
                    case ScriptPropertyType::EntityGuid: header << "std::uint64_t p" << (i + 1); break;
                    case ScriptPropertyType::AssetGuid: header << "const irrcry::assetfmt::Guid& p" << (i + 1); break;
                }
                if (i + 1 < function.parameterTypes.size()) header << ", ";
            }
            header << ");\n";
        }
        header << "    static bool invokeCustomFunction(" << definition.name
               << "& instance, const irrcry::scripting::ScriptContext& ctx, const char* functionName, "
                  "const irrcry::scripting::ScriptValue* arguments, std::size_t argumentCount) noexcept;\n";
    }
    header << "\n    // Registers this class in the shared binding registry.\n";
    header << "    static void registerClass(irrcry::scripting::ScriptBindingRegistry& registry);\n";
    header << "    // Native script entry used by the GameScripts module aggregator.\n";
    header << "    static irrcry::scripting::NativeScriptClassEntry scriptClassEntry();\n";
    header << "};\n\n} // namespace irrcry::game::scripts\n\n#endif // " << guard << "\n";
    out.header = header.str();

    std::ostringstream source;
    source << "// " << definition.name << ".generated.cpp — generated by IrrCry Rev. 11 class codegen. Do not edit.\n";
    source << "#include \"" << definition.name << ".generated.h\"\n";
    source << "#include \"scripting/NativeScriptRuntime.h\"\n";
    source << "#include <array>\n#include <cstddef>\n#include <cstring>\n\n";
    source << "namespace irrcry::game::scripts {\n\n";
    source << "void " << definition.name << "::on_init(const irrcry::scripting::ScriptContext&) {}\n";
    source << "void " << definition.name << "::on_tick(const irrcry::scripting::ScriptContext&, double) {}\n";
    source << "void " << definition.name << "::on_fixed_tick(const irrcry::scripting::ScriptContext&, double) {}\n";
    source << "void " << definition.name << "::on_collision_enter(const irrcry::scripting::ScriptContext&, irrcry::core::EntityId) {}\n";
    source << "void " << definition.name << "::on_destroy(const irrcry::scripting::ScriptContext&) {}\n";
    for (const auto& function : definition.customFunctions) {
        // The definition must repeat the declared parameter list, otherwise the
        // generated translation unit does not compile.
        source << "bool " << definition.name << "::" << function.name
               << "(const irrcry::scripting::ScriptContext& ctx";
        if (!function.parameterTypes.empty()) source << ", ";
        for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
            switch (function.parameterTypes[i]) {
                case ScriptPropertyType::Float: source << "float p" << (i + 1); break;
                case ScriptPropertyType::Int: source << "std::int64_t p" << (i + 1); break;
                case ScriptPropertyType::Bool: source << "bool p" << (i + 1); break;
                case ScriptPropertyType::Vec2: source << "irrcry::core::Vec2 p" << (i + 1); break;
                case ScriptPropertyType::Vec3: source << "irrcry::core::Vec3 p" << (i + 1); break;
                case ScriptPropertyType::EntityGuid: source << "std::uint64_t p" << (i + 1); break;
                case ScriptPropertyType::AssetGuid: source << "const irrcry::assetfmt::Guid& p" << (i + 1); break;
            }
            if (i + 1 < function.parameterTypes.size()) source << ", ";
        }
        source << ") {\n";
        source << "    const std::array<irrcry::scripting::ScriptValue, " << function.parameterTypes.size() << "> args{{";
        for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
            if (i != 0) source << ", ";
            const auto arg = "p" + std::to_string(i + 1);
            switch (function.parameterTypes[i]) {
                case ScriptPropertyType::Float: source << "irrcry::scripting::ScriptValue::makeFloat(" << arg << ")"; break;
                case ScriptPropertyType::Int: source << "irrcry::scripting::ScriptValue::makeInt(" << arg << ")"; break;
                case ScriptPropertyType::Bool: source << "irrcry::scripting::ScriptValue::makeBool(" << arg << ")"; break;
                case ScriptPropertyType::Vec2: source << "irrcry::scripting::ScriptValue::makeVec2(" << arg << ")"; break;
                case ScriptPropertyType::Vec3: source << "irrcry::scripting::ScriptValue::makeVec3(" << arg << ")"; break;
                case ScriptPropertyType::EntityGuid: source << "irrcry::scripting::ScriptValue::makeEntityGuid(irrcry::core::EntityId{" << arg << "})"; break;
                case ScriptPropertyType::AssetGuid: source << "irrcry::scripting::ScriptValue::makeAssetGuid(" << arg << ")"; break;
            }
        }
        source << "}};\n";
        source << "    return ctx.invokeCustomFunction(irrcry::assetfmt::Guid{" << quoted(definition.classGuid.toString())
               << "}, " << quoted(function.name) << ", args);\n";
        source << "}\n";
    }
    if (!definition.customFunctions.empty()) {
        source << "\nbool " << definition.name << "::invokeCustomFunction(" << definition.name
               << "& instance, const irrcry::scripting::ScriptContext& ctx, const char* functionName, "
                  "const irrcry::scripting::ScriptValue* arguments, std::size_t argumentCount) noexcept {\n";
        source << "    if (functionName == nullptr || (argumentCount != 0 && arguments == nullptr)) return false;\n";
        for (const auto& function : definition.customFunctions) {
            source << "    if (std::strcmp(functionName, " << quoted(function.name) << ") == 0) {\n";
            source << "        if (argumentCount != " << function.parameterTypes.size() << ") return false;\n";
            for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
                source << "        if (arguments[" << i << "].type != irrcry::scripting::ScriptPropertyType::"
                       << cppPropertyTypeName(function.parameterTypes[i]) << ") return false;\n";
            }
            source << "        return instance." << function.name << "(ctx";
            for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
                const auto arg = "arguments[" + std::to_string(i) + "]";
                source << ", ";
                switch (function.parameterTypes[i]) {
                    case ScriptPropertyType::Float: source << arg << ".floatValue"; break;
                    case ScriptPropertyType::Int: source << arg << ".intValue"; break;
                    case ScriptPropertyType::Bool: source << arg << ".boolValue"; break;
                    case ScriptPropertyType::Vec2: source << arg << ".vec2Value"; break;
                    case ScriptPropertyType::Vec3: source << arg << ".vec3Value"; break;
                    case ScriptPropertyType::EntityGuid: source << "static_cast<std::uint64_t>(" << arg << ".intValue)"; break;
                    case ScriptPropertyType::AssetGuid: source << arg << ".guidValue"; break;
                }
            }
            source << ");\n    }\n";
        }
        source << "    return false;\n}\n";
    }
    source << "\nvoid " << definition.name << "::registerClass(irrcry::scripting::ScriptBindingRegistry& registry) {\n";
    source << "    irrcry::scripting::ScriptClassDefinition definition;\n";
    source << "    definition.classGuid = irrcry::assetfmt::Guid{" << quoted(definition.classGuid.toString()) << "};\n";
    source << "    definition.name = " << quoted(definition.name) << ";\n";
    source << "    definition.base = irrcry::scripting::ScriptClassBase::" << toString(definition.base) << ";\n";
    source << "    definition.parentClassGuid = irrcry::assetfmt::Guid{" << quoted(definition.parentClassGuid.isZero() ? std::string{} : definition.parentClassGuid.toString()) << "};\n";
    source << "    definition.backend = irrcry::scripting::ScriptBackend::" << (definition.backend == ScriptBackend::NativeCpp ? "NativeCpp" : "Lua") << ";\n";
    source << "    definition.sourcePath = " << quoted(definition.sourcePath) << ";\n";
    for (const auto& field : definition.serializeFields) {
        source << "    {\n        irrcry::scripting::ScriptField field;\n";
        source << "        field.name = " << quoted(field.name) << ";\n";
        source << "        field.type = irrcry::scripting::ScriptPropertyType::" << toString(field.type) << ";\n";
        source << "        field.defaultValue = irrcry::scripting::parseValue(irrcry::scripting::ScriptPropertyType::"
               << toString(field.type) << ", " << quoted(serializeValue(field.defaultValue)) << ").value();\n";
        source << "        definition.serializeFields.push_back(std::move(field));\n    }\n";
    }
    for (const auto& function : definition.customFunctions) {
        source << "    definition.customFunctions.push_back({" << quoted(function.name) << ", {";
        for (std::size_t i = 0; i < function.parameterTypes.size(); ++i) {
            source << (i == 0 ? "" : ", ") << "irrcry::scripting::ScriptPropertyType::" << toString(function.parameterTypes[i]);
        }
        source << "}});\n";
    }
    for (const auto& event : definition.events)
        source << "    definition.events.push_back({" << quoted(event.name) << "});\n";
    source << "    (void)registry.registerClass(std::move(definition));\n";
    source << "}\n\n";
    source << "irrcry::scripting::NativeScriptClassEntry " << definition.name << "::scriptClassEntry() {\n";
    source << "    return irrcry::scripting::makeNativeScriptClassEntry<" << definition.name << ">(\n";
    source << "        irrcry::assetfmt::Guid{" << quoted(definition.classGuid.toString()) << "}, " << quoted(definition.name) << ");\n";
    source << "}\n\n} // namespace irrcry::game::scripts\n";
    out.source = source.str();
    out.className = definition.name;
    return true;
}

bool generateCppModule(const std::vector<ScriptClassDefinition>& definitions, std::string& out, std::string* error) {
    if (definitions.empty()) {
        if (error) *error = "module codegen requires at least one class";
        return false;
    }
    std::ostringstream source;
    source << "// GameScripts.generated.cpp — generated by IrrCry Rev. 11 class codegen. Do not edit.\n";
    source << "// Aggregates every generated class into the GameScripts module ABI.\n";
    source << "#include \"scripting/NativeScriptRuntime.h\"\n\n";
    for (const auto& definition : definitions) {
        if (!ScriptBindingRegistry::isValidClassName(definition.name)) {
            if (error) *error = "class name '" + definition.name + "' is not a valid identifier";
            return false;
        }
        source << "#include \"" << definition.name << ".generated.h\"\n";
    }
    source << "\nnamespace {\n";
    source << "using namespace irrcry::game::scripts;\n";
    source << "const irrcry::scripting::NativeScriptClassEntry kEntries[] = {\n";
    for (std::size_t i = 0; i < definitions.size(); ++i) {
        source << "    " << definitions[i].name << "::scriptClassEntry()" << (i + 1 < definitions.size() ? "," : "") << "\n";
    }
    source << "};\n}\n\n";
    source << "extern \"C\" std::uint32_t irrcry_script_module_abi() {\n";
    source << "    return irrcry::scripting::kNativeScriptModuleAbi;\n}\n\n";
    source << "extern \"C\" const irrcry::scripting::NativeScriptClassEntry* irrcry_script_module_classes(std::uint32_t* count) {\n";
    source << "    if (count) *count = static_cast<std::uint32_t>(std::size(kEntries));\n";
    source << "    return kEntries;\n}\n";
    out = source.str();
    return true;
}

} // namespace irrcry::scripting
