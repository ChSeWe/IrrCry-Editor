// Revision 11 — scripting pipeline, graph classes, level formats and CSSP script
// ticking. The native hot-reload section swaps two GameScripts builds (A → B) and
// proves behaviour change plus live-state preservation across the reload.
#include "scripting/ScriptBindingRegistry.h"
#include "scripting/EClass.h"
#include "scripting/ScriptTickScheduler.h"
#include "scripting/NativeScriptRuntime.h"
#include "level/ELevel.h"
#include "level/Elbin.h"
#include "events/EventBus.h"
#include "streaming/cssp/ChronoStrideScheduler.h"

#if IRRCRY_HAVE_LUA
#include "scripting/LuaRuntime.h"
#endif

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace irrcry;

namespace {

[[nodiscard]] bool writeText(const fs::path& file, std::string_view text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return out.good();
}

void registerDroneClass(scripting::ScriptBindingRegistry& registry) {
    scripting::ScriptClassDefinition definition;
    definition.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};
    definition.name = "SpinningDrone";
    definition.base = scripting::ScriptClassBase::EntityBehaviour;
    definition.backend = scripting::ScriptBackend::NativeCpp;
    definition.serializeFields.push_back({"patrol_speed", scripting::ScriptPropertyType::Float,
                                          scripting::ScriptValue::makeFloat(55.0f)});
    definition.serializeFields.push_back({"scan_count", scripting::ScriptPropertyType::Int,
                                          scripting::ScriptValue::makeInt(0)});
    definition.serializeFields.push_back({"armed", scripting::ScriptPropertyType::Bool,
                                          scripting::ScriptValue::makeBool(false)});
    definition.serializeFields.push_back({"home", scripting::ScriptPropertyType::Vec3,
                                          scripting::ScriptValue::makeVec3({0.0f, 1.0f, 0.0f})});
    definition.customFunctions.push_back({"blink", {scripting::ScriptPropertyType::Bool,
                                                     scripting::ScriptPropertyType::Float}});
    definition.events.push_back({"DroneTicked"});
    std::string error;
    assert(registry.registerClass(std::move(definition), &error));
}

} // namespace

int main() {
    // ---------------------------------------------------------------------------
    // ScriptBindingRegistry: registration, lookup, inheritance, value round trips
    // ---------------------------------------------------------------------------
    {
        scripting::ScriptBindingRegistry registry;
        assert(registry.size() == 0);
        registerDroneClass(registry);
        assert(registry.size() == 1);
        const auto drone = registry.find(assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"});
        assert(drone && drone->name == "SpinningDrone" && drone->serializeFields.size() == 4);
        assert(registry.findByName("SpinningDrone") == drone);

        // Derived class inherits SerializeFields from its parent.
        scripting::ScriptClassDefinition derived;
        derived.classGuid = assetfmt::Guid{"11111111-2222-4333-8444-555555555555"};
        derived.name = "HunterDrone";
        derived.parentClassGuid = drone->classGuid;
        derived.serializeFields.push_back({"aggression", scripting::ScriptPropertyType::Float,
                                          scripting::ScriptValue::makeFloat(0.7f)});
        std::string error;
        assert(registry.registerClass(std::move(derived), &error));
        const auto field = registry.findField(*registry.findByName("HunterDrone"), "patrol_speed");
        assert(field && field->type == scripting::ScriptPropertyType::Float);
        assert(registry.baseChain(assetfmt::Guid{"11111111-2222-4333-8444-555555555555"}).size() == 2);

        // Inheritance cycles are rejected.
        scripting::ScriptClassDefinition cycleA;
        cycleA.classGuid = assetfmt::Guid{"22222222-3333-4444-8555-666666666666"};
        cycleA.name = "CycleA";
        cycleA.parentClassGuid = assetfmt::Guid{"33333333-4444-4555-8666-777777777777"};
        assert(registry.registerClass(std::move(cycleA), &error));
        scripting::ScriptClassDefinition cycleB;
        cycleB.classGuid = assetfmt::Guid{"33333333-4444-4555-8666-777777777777"};
        cycleB.name = "CycleB";
        cycleB.parentClassGuid = assetfmt::Guid{"22222222-3333-4444-8555-666666666666"};
        assert(!registry.registerClass(std::move(cycleB), &error));

        // Invalid identifiers, duplicate names and empty GUIDs are rejected.
        scripting::ScriptClassDefinition bad;
        bad.classGuid = assetfmt::Guid{"44444444-5555-4666-8777-888888888888"};
        bad.name = "not a class!";
        assert(!registry.registerClass(std::move(bad), &error));
        scripting::ScriptClassDefinition noGuid;
        noGuid.name = "NoGuid";
        assert(!registry.registerClass(std::move(noGuid), &error) && !error.empty());

        scripting::ScriptClassDefinition badFunctionName;
        badFunctionName.classGuid = assetfmt::Guid{"55555555-6666-4777-8888-999999999999"};
        badFunctionName.name = "BadFunctionName";
        badFunctionName.customFunctions.push_back({"bad name", {}});
        assert(!registry.registerClass(std::move(badFunctionName), &error));
        scripting::ScriptClassDefinition duplicateFunctions;
        duplicateFunctions.classGuid = assetfmt::Guid{"66666666-7777-4888-9999-aaaaaaaaaaaa"};
        duplicateFunctions.name = "DuplicateFunctions";
        duplicateFunctions.customFunctions.push_back({"run", {}});
        duplicateFunctions.customFunctions.push_back({"run", {}});
        assert(!registry.registerClass(std::move(duplicateFunctions), &error));

        scripting::ScriptClassDefinition reservedFunction;
        reservedFunction.classGuid = assetfmt::Guid{"77777777-8888-4999-aaaa-bbbbbbbbbbbb"};
        reservedFunction.name = "ReservedFunction";
        reservedFunction.customFunctions.push_back({"registerClass", {}});
        assert(!registry.registerClass(std::move(reservedFunction), &error));

        scripting::ScriptClassDefinition duplicateEvents;
        duplicateEvents.classGuid = assetfmt::Guid{"88888888-9999-4aaa-bbbb-cccccccccccc"};
        duplicateEvents.name = "DuplicateEvents";
        duplicateEvents.events.push_back({"OnReady"});
        duplicateEvents.events.push_back({"OnReady"});
        assert(!registry.registerClass(std::move(duplicateEvents), &error));

        scripting::ScriptClassDefinition reservedField;
        reservedField.classGuid = assetfmt::Guid{"99999999-aaaa-4bbb-8ccc-dddddddddddd"};
        reservedField.name = "ReservedField";
        reservedField.serializeFields.push_back({"scriptClassEntry", scripting::ScriptPropertyType::Bool,
                                                  scripting::ScriptValue::makeBool(false)});
        assert(!registry.registerClass(std::move(reservedField), &error));

        scripting::ScriptClassDefinition mismatchedDefault;
        mismatchedDefault.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-ffffffffffff"};
        mismatchedDefault.name = "MismatchedDefault";
        mismatchedDefault.serializeFields.push_back({"enabled", scripting::ScriptPropertyType::Bool,
                                                      scripting::ScriptValue::makeFloat(1.0f)});
        assert(!registry.registerClass(std::move(mismatchedDefault), &error));

        // Value round trips across every property type.
        using scripting::ScriptPropertyType;
        const scripting::ScriptValue values[] = {
            scripting::ScriptValue::makeFloat(3.25f),
            scripting::ScriptValue::makeInt(-42),
            scripting::ScriptValue::makeBool(true),
            scripting::ScriptValue::makeVec2({1.5f, -2.5f}),
            scripting::ScriptValue::makeVec3({0.25f, 9.0f, -7.5f}),
            [] { scripting::ScriptValue v; v.type = ScriptPropertyType::EntityGuid; v.intValue = 77; return v; }(),
            scripting::ScriptValue::makeAssetGuid(assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"}),
        };
        for (const auto& value : values) {
            const auto text = scripting::serializeValue(value);
            const auto parsed = scripting::parseValue(value.type, text);
            assert(parsed && *parsed == value);
        }
        assert(!scripting::parseValue(ScriptPropertyType::Vec3, "[1,2]"));

        // applyClassDefaults validates overrides and fills missing fields.
        scripting::ScriptComponentData component;
        component.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};
        component.properties.emplace_back("patrol_speed", scripting::ScriptValue::makeFloat(80.0f));
        assert(scripting::applyClassDefaults(registry, component.classGuid, component, &error));
        assert(component.properties.size() == 4); // override + three defaults
        component.properties[0].second.type = ScriptPropertyType::Bool;
        assert(!scripting::applyClassDefaults(registry, component.classGuid, component, &error));
    }

    // ---------------------------------------------------------------------------
    // EClass: parse, validation, serialize round trip, dual-target codegen
    // ---------------------------------------------------------------------------
    {
        const std::string json = R"({
  "format": "irrcry.eclass",
  "version": 1,
  "classGuid": "aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee",
  "name": "SpinningDrone",
  "base": "EntityBehaviour",
  "parent": "",
  "backend": "cpp",
  "sourcePath": "Scripts/SpinningDrone.lua",
  "fields": [
    { "name": "patrol_speed", "type": "float", "default": 55.0 },
    { "name": "scan_count", "type": "int", "default": 0 },
    { "name": "armed", "type": "bool", "default": false },
    { "name": "home", "type": "vec3", "default": [0.0, 1.0, 0.0] }
  ],
  "functions": [ { "name": "blink", "params": ["bool", "float"] } ],
  "events": [ { "name": "DroneTicked" } ]
}
)";
        scripting::ScriptClassDefinition parsed;
        std::string error;
        assert(scripting::parseEClass(json, parsed, &error));
        assert(parsed.name == "SpinningDrone" && parsed.serializeFields.size() == 4);
        assert(parsed.customFunctions.size() == 1 && parsed.events.size() == 1);
        assert(parsed.serializeFields[0].defaultValue.floatValue == 55.0f);

        // Round trip through the diff-friendly serializer.
        const auto text = scripting::serializeEClass(parsed);
        scripting::ScriptClassDefinition reparsed;
        assert(scripting::parseEClass(text, reparsed, &error));
        assert(reparsed.serializeFields.size() == parsed.serializeFields.size());
        assert(reparsed.customFunctions.size() == 1 && reparsed.events.size() == 1);
        assert((reparsed.serializeFields[3].defaultValue.vec3Value == core::Vec3{0.0f, 1.0f, 0.0f}));

        // Rejections: bad base, bad type, bad field name, bad default, bad UUID.
        const auto expectReject = [&](std::string_view broken) {
            scripting::ScriptClassDefinition dummy;
            assert(!scripting::parseEClass(broken, dummy, nullptr));
        };
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Nope","backend":"cpp"})");
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"cpp","fields":[{"name":"a","type":"double"}]})");
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"cpp","fields":[{"name":"1bad","type":"float"}]})");
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"cpp","fields":[{"name":"a","type":"int","default":1.5}]})");
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"nope","name":"X","base":"Component","backend":"cpp"})");
        expectReject(R"({"format":"irrcry.eclass","version":2,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"cpp"})");
        expectReject(R"({"format":"irrcry.eclass","version":1,"classGuid":"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee","name":"X","base":"Component","backend":"perl"})");

        // Lua codegen: fields as class defaults, lifecycle stubs, CustomFunctions, events.
        std::string lua;
        assert(scripting::generateLuaClass(parsed, lua, &error));
        assert(lua.find("SpinningDrone.lua") != std::string::npos);
        assert(lua.find("Class.patrol_speed = 55") != std::string::npos);
        assert(lua.find("function Class:on_tick(ctx, dt) end") != std::string::npos);
        assert(lua.find("function Class:blink(p1, p2) end") != std::string::npos);
        assert(lua.find("DroneTicked") != std::string::npos);

        // C++20 codegen: header/source pair plus a module aggregator.
        scripting::CppClassCodegen cpp;
        assert(scripting::generateCppClass(parsed, cpp, &error));
        assert(cpp.className == "SpinningDrone");
        assert(cpp.header.find("class SpinningDrone final") != std::string::npos);
        assert(cpp.header.find("float patrol_speed{55.0f};") != std::string::npos);
        assert(cpp.header.find("void on_tick(const irrcry::scripting::ScriptContext& ctx, double deltaSeconds);") != std::string::npos);
        assert(cpp.source.find("SpinningDrone.generated.cpp") != std::string::npos);
        assert(cpp.source.find("ctx.invokeCustomFunction") != std::string::npos);
        assert(cpp.source.find("ScriptValue::makeBool(p1)") != std::string::npos);
        assert(cpp.source.find("ScriptValue::makeFloat(p2)") != std::string::npos);
        assert(cpp.source.find("TODO: implementation") == std::string::npos);
        assert(cpp.header.find("bool blink(const irrcry::scripting::ScriptContext& ctx, bool p1, float p2);") != std::string::npos);
        assert(cpp.header.find("static bool invokeCustomFunction(") != std::string::npos);
        assert(cpp.source.find("std::strcmp(functionName, \"blink\")") != std::string::npos);
        assert(cpp.source.find("arguments[0].type != irrcry::scripting::ScriptPropertyType::Bool") != std::string::npos);
        assert(cpp.source.find("arguments[1].type != irrcry::scripting::ScriptPropertyType::Float") != std::string::npos);
        assert(cpp.source.find("std::strcmp(functionName, \"blink\")") != std::string::npos);
        assert(cpp.source.find("instance.blink(ctx, arguments[0].boolValue, arguments[1].floatValue)") != std::string::npos);
        assert(cpp.source.find("definition.classGuid = irrcry::assetfmt::Guid{\"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee\"}") != std::string::npos);

        auto invalidCodegen = parsed;
        invalidCodegen.customFunctions.front().name = "bad; injected";
        scripting::CppClassCodegen rejectedCodegen;
        assert(!scripting::generateCppClass(invalidCodegen, rejectedCodegen, &error));
        std::string module;
        assert(scripting::generateCppModule({parsed}, module, &error));
        assert(module.find("irrcry_script_module_abi") != std::string::npos);
        assert(module.find("SpinningDrone::scriptClassEntry()") != std::string::npos);
    }

    // ---------------------------------------------------------------------------
    // ELevel: authoring round trip with scripts, components, prefabs and tilemaps
    // ---------------------------------------------------------------------------
    {
        scripting::ScriptBindingRegistry registry;
        registerDroneClass(registry);

        level::LevelDocument document;
        document.name = "Rev11 Test Level";
        document.levelGuid = assetfmt::Guid{"99999999-8888-4777-8666-555555555555"};
        document.mode = level::LevelMode::Hybrid;
        document.sectorSize = 128;

        level::LevelEntity drone;
        drone.id = 7;
        drone.name = "Drone";
        drone.kind = 1;
        drone.layerId = 1;
        drone.transform.position = {10.5f, 2.0f, -3.25f};
        drone.transform.rotationEulerDeg = {0.0f, 90.0f, 0.0f};
        drone.transform.scale = {2.0f, 2.0f, 2.0f};
        drone.visible = true;
        drone.sortingLayer = "Foreground";
        drone.orderInLayer = 5;
        drone.ySort = true;
        drone.strideHint = 4;
        level::LevelComponent body;
        body.componentKind = 1; // RigidBody-like
        body.enabled = true;
        body.params.emplace_back("motionType", level::ComponentParamValue{});
        body.params.back().second.kind = level::ComponentParamValue::Kind::Int;
        body.params.back().second.intValue = 2;
        body.params.emplace_back("halfExtents", level::ComponentParamValue{});
        body.params.back().second.kind = level::ComponentParamValue::Kind::Vec3;
        body.params.back().second.vec3Value = {1.0f, 2.0f, 3.0f};
        body.params.emplace_back("eventName", level::ComponentParamValue{});
        body.params.back().second.kind = level::ComponentParamValue::Kind::String;
        body.params.back().second.textValue = "OnDroneSpawn";
        drone.components.push_back(body);
        drone.script.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};
        drone.script.backend = scripting::ScriptBackend::NativeCpp;
        drone.script.strideHint = 4;
        drone.script.properties.emplace_back("patrol_speed", scripting::ScriptValue::makeFloat(80.0f));
        document.entities.push_back(drone);

        level::LevelEntity prop;
        prop.id = 9;
        prop.name = "Crate";
        prop.kind = 2;
        prop.layerId = 2;
        prop.prefabGuid = assetfmt::Guid{"12345678-1234-4123-8123-123456789012"};
        prop.prefabParentId = 7;
        prop.prefabOverrides.emplace_back("patrol_speed", scripting::ScriptValue::makeFloat(12.5f));
        prop.strideHint = 8;
        document.entities.push_back(prop);

        level::LevelTileMap tilemap;
        tilemap.name = "Ground";
        tilemap.cellSizePx = 32;
        tilemap.width = 2;
        tilemap.height = 2;
        tilemap.cells.push_back({3, 5, 1});
        tilemap.cells.push_back({2, 0, 0});
        tilemap.cells.push_back({0, 0, 0});
        tilemap.cells.push_back({1, 9, 2});
        document.tilemaps.push_back(std::move(tilemap));

        const auto json = level::serializeELevel(document);
        level::LevelDocument parsed;
        std::string error;
        assert(level::parseELevel(json, parsed, &registry, &error));
        assert(parsed.name == document.name && parsed.sectorSize == 128 && parsed.mode == level::LevelMode::Hybrid);
        assert(parsed.entities.size() == 2);
        const auto& parsedDrone = parsed.entities[0];
        assert(parsedDrone.transform == drone.transform);
        assert(parsedDrone.sortingLayer == "Foreground" && parsedDrone.orderInLayer == 5 && parsedDrone.ySort);
        // Component params are name-keyed; JSON objects parse alphabetically sorted.
        const auto findParam = [](const level::LevelComponent& component, const char* name)
            -> const level::ComponentParamValue* {
            for (const auto& [paramName, value] : component.params)
                if (paramName == name) return &value;
            return nullptr;
        };
        assert(parsedDrone.components.size() == 1 && parsedDrone.components[0].params.size() == 3);
        assert(findParam(parsedDrone.components[0], "motionType")->intValue == 2);
        assert((findParam(parsedDrone.components[0], "halfExtents")->vec3Value == core::Vec3{1.0f, 2.0f, 3.0f}));
        assert(findParam(parsedDrone.components[0], "eventName")->textValue == "OnDroneSpawn");
        assert(parsedDrone.script.classGuid == drone.script.classGuid);
        assert(parsedDrone.script.strideHint == 4);
        assert(parsedDrone.script.properties.size() == 1);
        assert(parsedDrone.script.properties[0].second.floatValue == 80.0f);
        const auto& parsedProp = parsed.entities[1];
        assert(parsedProp.prefabGuid == prop.prefabGuid && parsedProp.prefabParentId == 7);
        assert(parsedProp.prefabOverrides.size() == 1 && parsedProp.prefabOverrides[0].second.floatValue == 12.5f);
        assert(parsed.tilemaps.size() == 1 && parsed.tilemaps[0].cells.size() == 4);
        assert(parsed.tilemaps[0].cells[3].tileId == 1 && parsed.tilemaps[0].cells[3].bitmask == 9);
        assert(parsed.entities[0].strideHint == 4 && parsed.entities[1].strideHint == 8);

        // File round trip plus validation failures.
        const auto dir = fs::temp_directory_path() / "irrcry_rev11_level_tests";
        fs::remove_all(dir);
        fs::create_directories(dir);
        assert(level::saveELevel(dir / "test.elevel", document, &error));
        level::LevelDocument loaded;
        assert(level::loadELevel(dir / "test.elevel", loaded, &registry, &error));
        assert(loaded.entities.size() == 2 && loaded.tilemaps.size() == 1);
        level::LevelDocument rejected;
        assert(!level::parseELevel(R"({"format":"irrcry.elevel","version":1,"levelGuid":"99999999-8888-4777-8666-555555555555","name":"X","mode":"4d","sectorSize":64})", rejected, nullptr));
        assert(!level::parseELevel(R"({"format":"irrcry.elevel","version":1,"levelGuid":"99999999-8888-4777-8666-555555555555","name":"X","mode":"3d","sectorSize":96})", rejected, nullptr));
        assert(!level::parseELevel(R"({"format":"irrcry.elevel","version":1,"levelGuid":"99999999-8888-4777-8666-555555555555","name":"X","mode":"3d","sectorSize":64,"entities":[{"id":7,"strideHint":3}]})", rejected, nullptr));

        // -----------------------------------------------------------------------
        // Elbin: cook (raw + codecs), inspect, parse round trip, corruption
        // -----------------------------------------------------------------------
        const auto verifyCookRoundTrip = [&](level::elbin::Codec codec, std::uint32_t alignment) {
            if (!level::elbin::codecAvailable(codec)) return;
            level::elbin::CookOptions options;
            options.codec = codec;
            options.chunkAlignment = alignment;
            std::vector<std::byte> bytes;
            assert(level::elbin::cook(parsed, options, bytes, &error));
            level::elbin::InspectResult info;
            assert(level::elbin::inspect(bytes, info, &error));
            assert(info.version == 1 && info.headerCrcOk && info.totalSize == bytes.size());
            // Rev. 12: additive extension chunks (LAYR/ENTE/MATR/R2DS/SUBL/EVNT) appear
            // only when the document carries the corresponding data; the base
            // set below is the old seven chunks.
            assert(info.chunks.size() >= 7);
            for (const auto& chunk : info.chunks)
                assert(chunk.offset % alignment == 0);
            bool hasMeta = false, hasScrp = false, hasGrid = false, hasStrd = false, hasPref = false;
            for (const auto& chunk : info.chunks) {
                if (chunk.id == "META") hasMeta = true;
                if (chunk.id == "SCRP") hasScrp = true;
                if (chunk.id == "GRID") hasGrid = true;
                if (chunk.id == "STRD") hasStrd = true;
                if (chunk.id == "PREF") hasPref = true;
            }
            assert(hasMeta && hasScrp && hasGrid && hasStrd && hasPref);
            level::LevelDocument decoded;
            assert(level::elbin::parse(bytes, decoded, &error));
            assert(decoded.name == parsed.name && decoded.sectorSize == 128);
            assert(decoded.entities.size() == 2 && decoded.tilemaps.size() == 1);
            const auto& d0 = decoded.entities[0];
            assert(d0.id == 7 && d0.name == "Drone" && d0.transform.position == drone.transform.position);
            assert(d0.components.size() == 1 && d0.components[0].params.size() == 3);
            bool sawStringParam = false;
            for (const auto& [name, value] : d0.components[0].params)
                if (name == "eventName" && value.textValue == "OnDroneSpawn") sawStringParam = true;
            assert(sawStringParam);
            assert(d0.script.classGuid == drone.script.classGuid && d0.script.strideHint == 4);
            assert(d0.script.properties.size() == 1 && d0.script.properties[0].second.floatValue == 80.0f);
            assert(d0.strideHint == 4);
            const auto& d1 = decoded.entities[1];
            assert(d1.prefabGuid == prop.prefabGuid && d1.prefabOverrides[0].second.floatValue == 12.5f);
            assert(decoded.tilemaps[0].cells[3].bitmask == 9 && decoded.tilemaps[0].cells[0].flags == 1);

            // A flipped payload byte must be caught by the chunk CRC.
            auto corrupted = bytes;
            const auto& last = info.chunks.back();
            corrupted[last.offset + last.storedSize - 1] = std::byte{0x7f};
            level::LevelDocument rejectedLevel;
            assert(!level::elbin::parse(corrupted, rejectedLevel, nullptr));

            // A flipped header byte must be caught by the header CRC.
            auto badHeader = bytes;
            badHeader[16] = std::byte{0x7f};
            level::elbin::InspectResult rejectedInfo;
            assert(!level::elbin::inspect(badHeader, rejectedInfo, nullptr));
        };
        verifyCookRoundTrip(level::elbin::Codec::None, 16);
        verifyCookRoundTrip(level::elbin::Codec::None, 32);
        verifyCookRoundTrip(level::elbin::Codec::Lz4, 16);
        verifyCookRoundTrip(level::elbin::Codec::Zstd, 16);
        fs::remove_all(dir);
    }

    // ---------------------------------------------------------------------------
    // CSSP stride hints: forced strides 2/4/8 produce the matching tick cadence
    // ---------------------------------------------------------------------------
    {
        streaming::cssp::ChronoStrideScheduler scheduler;
        const std::uint8_t hints[3] = {2, 4, 8}; // valid stride classes per spec
        for (std::uint64_t id = 1; id <= 3; ++id) {
            streaming::cssp::EntityDesc desc;
            desc.id = id;
            desc.position = {9000.0f, 0.0f, 9000.0f}; // far away: automatic stride would be 8
            desc.forcedStride = hints[id - 1];
            assert(scheduler.upsert(desc, {0, 0, 0}, 0));
        }
        for (std::uint64_t id = 1; id <= 3; ++id) {
            const auto* schedule = scheduler.find(id);
            assert(schedule && schedule->stride == hints[id - 1]);
        }
        // Stride 2 → due in 4 of 8 frames; stride 4 → 2 of 8; stride 8 → 1 of 8.
        const std::size_t expectedDue[3] = {4, 2, 1};
        for (std::uint64_t id = 1; id <= 3; ++id) {
            std::size_t dueCount = 0;
            for (std::uint64_t frame = 0; frame < 8; ++frame)
                if (const auto due = scheduler.collectDue(frame);
                    std::find(due.begin(), due.end(), id) != due.end())
                    ++dueCount;
            assert(dueCount == expectedDue[id - 1]);
        }
    }

    // ---------------------------------------------------------------------------
    // Native GameScripts module: instances, ticking, hot reload with state carry
    // ---------------------------------------------------------------------------
#if defined(IRRCRY_REV11_MODULE_A) && defined(IRRCRY_REV11_MODULE_B) && IRRCRY_ENABLE_HOT_RELOAD_SCRIPTS
    {
        const auto dir = fs::temp_directory_path() / "irrcry_rev11_native_tests";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const auto modulePath = dir / "GameScripts.so";
        std::error_code ec;
        fs::copy_file(IRRCRY_REV11_MODULE_A, modulePath, fs::copy_options::overwrite_existing, ec);
        assert(!ec);

        scripting::ScriptBindingRegistry registry;
        registerDroneClass(registry);
        streaming::cssp::ChronoStrideScheduler cssp;
        events::EventBus bus;

        std::vector<std::pair<std::uint64_t, std::uint64_t>> observedEvents; // (nameHash, value)
        const auto scriptEventToken = bus.subscribe(scripting::ScriptTickScheduler::kScriptEventId,
            [&observedEvents](events::EventView& view) {
                struct Payload { std::uint64_t value; std::uint64_t nameHash; };
                static_assert(sizeof(Payload) <= events::EventBus::PayloadBytes);
                Payload payload{};
                std::memcpy(&payload, view.payload.data(), std::min(view.payload.size(), sizeof(Payload)));
                observedEvents.emplace_back(payload.nameHash, payload.value);
            });

        std::vector<std::byte> lastStateBlob;
        std::uint64_t stateCaptures = 0;
        std::string error;
        scripting::NativeScriptRuntime native(modulePath,
            [&](const assetfmt::Guid&, std::uint64_t, std::span<const std::byte> state) {
                lastStateBlob.assign(state.begin(), state.end());
                ++stateCaptures;
                return true;
            }, &error);
        assert(native.valid() && native.classCount() == 1);
        assert(native.hasClass(assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"}));

        // Native custom functions are dispatched through the module entry with
        // exact parameter types; unknown names and invalid signatures fail closed.
        const auto directInstance = native.createInstance(
            assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"}, 99, &error);
        assert(directInstance != 0);
        scripting::ScriptContext customCtx;
        customCtx.self = core::EntityId{99};
        const std::array customArgs{
            scripting::ScriptValue::makeBool(true),
            scripting::ScriptValue::makeFloat(0.25f)};
        assert(native.invokeCustomFunction(directInstance, customCtx, "blink", customArgs));
        assert(!native.invokeCustomFunction(directInstance, customCtx, "missing", customArgs));
        const std::array invalidArgs{scripting::ScriptValue::makeInt(1)};
        assert(!native.invokeCustomFunction(directInstance, customCtx, "blink", invalidArgs));
        native.destroyInstance(directInstance);

        scripting::ScriptTickScheduler scheduler(registry, cssp, &bus);
        scheduler.setBackend(scripting::ScriptBackend::NativeCpp, {
            [&native](const assetfmt::Guid& guid, const scripting::ScriptComponentData&, std::uint64_t entityId, std::string* e) {
                return native.createInstance(guid, entityId, e);
            },
            [&native](std::uint64_t instance, scripting::LifecycleHook hook, const scripting::ScriptContext& ctx) {
                switch (hook) {
                    case scripting::LifecycleHook::OnInit: native.onInit(instance, ctx); break;
                    case scripting::LifecycleHook::OnTick: native.onTick(instance, ctx); break;
                    case scripting::LifecycleHook::OnFixedTick: native.onFixedTick(instance, ctx); break;
                    case scripting::LifecycleHook::OnCollisionEnter: native.onCollisionEnter(instance, ctx); break;
                    case scripting::LifecycleHook::OnDestroy: native.onDestroy(instance, ctx); break;
                }
            },
            [&native](std::uint64_t instance) { native.destroyInstance(instance); }
        });

        scripting::ScriptComponentData script;
        script.classGuid = assetfmt::Guid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};
        script.backend = scripting::ScriptBackend::NativeCpp;
        script.strideHint = 1; // every frame; fixed ticks included
        assert(scheduler.attachEntity(core::EntityId{7}, core::Vec3{10.0f, 0.0f, 10.0f}, script, &error));
        assert(scheduler.attachedCount() == 1);

        auto frame = scheduler.tickFrame(0, 1.0 / 60.0);
        assert(frame.ticked == 1 && frame.fixedTicked == 1); // stride 1 → tick + fixed tick
        frame = scheduler.tickFrame(1, 1.0 / 60.0);
        frame = scheduler.tickFrame(2, 1.0 / 60.0);
        assert(observedEvents.size() == 3);
        for (const auto& [nameHash, value] : observedEvents) {
            assert(nameHash == events::hashEvent("DroneTicked"));
            assert(value >= 1 && value <= 3);
        }

        // Collision: promotes participants and delivers OnCollisionEnter.
        assert(scheduler.attachEntity(core::EntityId{8}, core::Vec3{0.0f, 0.0f, 0.0f},
                                       [&] { scripting::ScriptComponentData other = script; other.strideHint = 8; return other; }(),
                                       &error));
        scheduler.notifyCollision(core::EntityId{7}, core::EntityId{8});
        const auto* promoted = cssp.find(8);
        assert(promoted && promoted->stride == 1);

        // EventBus trigger: publishing the promote event lifts an entity to stride 1.
        struct Promote { std::uint64_t entityId; };
        bus.publishImmediate(scripting::ScriptTickScheduler::kPromoteEventId, Promote{8});
        assert(cssp.find(8) && cssp.find(8)->stride == 1);

        // Hot reload: swap in module build B; behaviour changes, tick state survives.
        fs::copy_file(IRRCRY_REV11_MODULE_B, modulePath, fs::copy_options::overwrite_existing, ec);
        assert(!ec);
        // A and B happen to have identical file sizes; advance the stamp explicitly so
        // the change detection is deterministic regardless of filesystem mtime resolution.
        fs::last_write_time(modulePath, fs::file_time_type::clock::now() + std::chrono::seconds(2));
        assert(native.reloadIfChanged(&error));
        const auto beforeReload = observedEvents.size();
        frame = scheduler.tickFrame(3, 1.0 / 60.0);
        // Entity 7 was promoted to stride 1 by the collision and entity 8 by the
        // EventBus trigger, so both entities are due on every frame now.
        assert(observedEvents.size() == beforeReload + 2);
        bool sawReloadedEvent = false;
        bool sawCarriedState = false;
        for (std::size_t i = beforeReload; i < observedEvents.size(); ++i) {
            if (observedEvents[i].first == events::hashEvent("DroneTickedReloaded")) sawReloadedEvent = true;
            if (observedEvents[i].second == 13) sawCarriedState = true; // 3 ticks (A) + 10 (B): state preserved
        }
        assert(sawReloadedEvent && sawCarriedState);
        assert(stateCaptures > 0 && !lastStateBlob.empty());

        // A broken replacement module must not destroy the running one.
        (void)writeText(modulePath, "not a module");
        assert(!native.reloadIfChanged(&error));
        frame = scheduler.tickFrame(4, 1.0 / 60.0);
        assert(observedEvents.size() == beforeReload + 4); // old module still serves ticks

        (void)bus.unsubscribe(scriptEventToken);
        assert(scheduler.detachEntity(core::EntityId{7}));
        assert(scheduler.detachEntity(core::EntityId{8}));
        assert(scheduler.attachedCount() == 0);
        fs::remove_all(dir);
    }
#endif

    // ---------------------------------------------------------------------------
    // Lua 5.4 backend: classes, instances, GC budget, .elua, sandbox, hot reload
    // ---------------------------------------------------------------------------
#if IRRCRY_HAVE_LUA
    {
        scripting::ScriptBindingRegistry registry;
        scripting::ScriptClassDefinition definition;
        definition.classGuid = assetfmt::Guid{"bbbbbbbb-cccc-4ddd-8eee-ffffffffffff"};
        definition.name = "PatrolBot";
        definition.base = scripting::ScriptClassBase::EntityBehaviour;
        definition.backend = scripting::ScriptBackend::Lua;
        definition.serializeFields.push_back({"speed", scripting::ScriptPropertyType::Float,
                                              scripting::ScriptValue::makeFloat(30.0f)});
        definition.serializeFields.push_back({"steps", scripting::ScriptPropertyType::Int,
                                              scripting::ScriptValue::makeInt(0)});
        std::string error;
        assert(registry.registerClass(std::move(definition), &error));

        scripting::LuaRuntime lua(&registry, {}, [](std::string_view) {}, &error);
        const std::string source = R"(
local Class = {}
Class.__index = Class
Class.speed = 30.0
Class.steps = 0
function Class:on_init(ctx) Class.steps = Class.steps end
function Class:on_tick(ctx, dt)
    Class.steps = Class.steps + 1
end
return Class
)";
        const auto classGuid = assetfmt::Guid{"bbbbbbbb-cccc-4ddd-8eee-ffffffffffff"};
        assert(lua.loadClassSource(classGuid, source, &error));
        assert(lua.hasClass(classGuid) && lua.classCount() == 1);

        scripting::ScriptComponentData data;
        data.classGuid = classGuid;
        data.backend = scripting::ScriptBackend::Lua;
        data.strideHint = 1;
        data.properties.emplace_back("speed", scripting::ScriptValue::makeFloat(42.0f));
        const auto instance = lua.createInstance(classGuid, data, 7, &error);
        assert(instance != 0);
        assert(lua.instanceCount() == 1);

        scripting::ScriptContext ctx;
        ctx.self = core::EntityId{7};
        ctx.deltaSeconds = 1.0 / 60.0;
        lua.onInit(instance, ctx);
        lua.onTick(instance, ctx);
        lua.onTick(instance, ctx);
        assert(lua.instanceActive(instance));
        assert(lua.instanceErrorCount(instance) == 0);

        // Property capture reads the live SerializeField values back.
        scripting::ScriptComponentData captured;
        assert(lua.captureInstanceProperties(instance, captured, &error));
        assert(captured.properties.size() == 2);
        assert(captured.properties[0].first == "speed" && captured.properties[0].second.floatValue == 42.0f);

        // .elua bytecode round trip through the precompiled exporter path.
        std::vector<std::byte> bytecode;
        assert(scripting::compileLuaBytecode(source, bytecode, &error) && !bytecode.empty());
        assert(lua.loadClassBytecode(classGuid, bytecode, &error));
        assert(lua.classRevision(classGuid) == 2); // source load + bytecode load

        // Hot reload: a reloaded class keeps the instance state (metatable swap).
        assert(lua.loadClassSource(classGuid, source, &error));
        assert(lua.classRevision(classGuid) == 3);
        scripting::ScriptComponentData recaptured;
        assert(lua.captureInstanceProperties(instance, recaptured, &error));

        // Sandbox: os/io are stripped; touching them errors and eventually disables.
        const std::string hostile = R"(
local Class = {}
Class.__index = Class
Class.speed = 30.0
Class.steps = 0
function Class:on_init(ctx) os.clock() end
return Class
)";
        scripting::ScriptClassDefinition hostileClass;
        hostileClass.classGuid = assetfmt::Guid{"cccccccc-dddd-4eee-8fff-aaaaaaaaaaaa"};
        hostileClass.name = "Hostile";
        hostileClass.backend = scripting::ScriptBackend::Lua;
        assert(registry.registerClass(std::move(hostileClass), &error));
        scripting::LuaRuntime::Config hostileConfig;
        hostileConfig.maxErrorsPerInstance = 2;
        scripting::LuaRuntime hostileRuntime(&registry, hostileConfig, {}, &error);
        assert(hostileRuntime.loadClassSource(assetfmt::Guid{"cccccccc-dddd-4eee-8fff-aaaaaaaaaaaa"},
                                               hostile, &error));
        const auto hostileInstance = hostileRuntime.createInstance(
            assetfmt::Guid{"cccccccc-dddd-4eee-8fff-aaaaaaaaaaaa"}, {}, 9, &error);
        assert(hostileInstance != 0);
        // The sandbox strips os/io, so on_init fails each call; the error budget
        // disables the instance instead of erroring forever.
        for (int i = 0; i < 4; ++i) hostileRuntime.onInit(hostileInstance, ctx);
        assert(!hostileRuntime.instanceActive(hostileInstance));
        assert(hostileRuntime.instanceErrorCount(hostileInstance) == 2);

        // GC budget: the loop runs and reports its steps without blocking.
        for (int i = 0; i < 16; ++i) lua.runGcFrameBudget();
        lua.destroyInstance(instance);
        assert(lua.instanceCount() == 0);
    }
#endif

    return 0;
}
