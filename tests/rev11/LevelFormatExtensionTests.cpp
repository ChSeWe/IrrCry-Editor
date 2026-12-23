// Rev. 12 level-format extension tests: full material assignment, parent/asset
// linkage, layer definitions, 2D render settings, sub-levels and event cooking
// (EVNT chunk), plus the DEPS read->write round trip, parameterized .eclass
// codegen and Int->Float property coercion.
#include "level/ELevel.h"
#include "level/Elbin.h"
#include "assets_format/EAsset.h"
#include "scripting/EClass.h"
#include "scripting/ScriptBindingRegistry.h"

#include <cassert>
#include <filesystem>
#include <string>
#include <vector>

using namespace irrcry;

namespace {

[[nodiscard]] level::LevelDocument makeDocument() {
    level::LevelDocument document;
    document.name = "FormatExtension";
    document.levelGuid = assetfmt::Guid{"12345678-1234-4123-8123-123456789abc"};
    document.mode = level::LevelMode::Hybrid;

    level::LevelLayer layer;
    layer.id = 3;
    layer.name = "Props";
    layer.visible = false;
    layer.frozen = true;
    document.layers.push_back(layer);

    document.renderSettings2D.pixelsPerUnit = 64;
    document.renderSettings2D.cameraWidth = 25.5f;
    document.renderSettings2D.cameraHeight = 14.25f;
    document.renderSettings2D.ambientR = 12;
    document.renderSettings2D.ySortGlobal = true;

    level::SubLevelRef sub;
    sub.path = "sub_levels/cave.elevel";
    sub.enabled = false;
    sub.offset = {4.5f, -2.0f, 8.25f};
    document.subLevels.push_back(sub);

    level::LevelEntity entity;
    entity.id = 21;
    entity.name = "Windmill";
    entity.kind = 9;
    entity.layerId = 3;
    entity.parentId = 7;
    entity.assetPath = "assets/models/windmill.easset";
    level::LevelMaterial material;
    material.textureLayers[0] = "textures/windmill_diffuse.png";
    material.textureLayers[1] = "textures/windmill_normal.png";
    material.textureLayers[3] = "textures/windmill_detail.png";
    material.diffuseR = 200; material.diffuseG = 100; material.diffuseB = 50; material.diffuseA = 128;
    material.ambientR = 10; material.ambientG = 11; material.ambientB = 12;
    material.specularR = 250; material.specularG = 240; material.specularB = 230;
    material.emissiveR = 1; material.emissiveG = 2; material.emissiveB = 3;
    material.shininess = 64.5f;
    material.wireframe = true;
    material.lighting = false;
    material.backfaceCulling = false;
    material.transparent = true;
    entity.material = material;
    // Precision sentinel: default ostream precision would write 1.23457e+06.
    entity.transform.position = {1234567.5f, 0.001953125f, -98765.4375f};
    document.entities.push_back(entity);

    events::LevelEvent event;
    event.id = 5;
    event.name = "OpenGate";
    event.trigger = events::EventTrigger::EnterArea;
    event.entityId = 21;
    event.enabled = false;
    events::EventPage page;
    events::EventCondition condition;
    condition.key = "player.gold";
    condition.op = events::ConditionOp::GreaterEqual;
    condition.value = 42.5;
    condition.text = "gold";
    page.conditions.push_back(condition);
    events::EventCommandData command;
    command.type = events::EventCommand::SetTransform;
    command.target = "gate_01";
    command.name = "transform";
    command.x = 1.5;
    command.y = 2.25;
    command.z = 3.125;
    command.value = 10.75;
    command.text = "note";
    page.commands.push_back(command);
    event.pages.push_back(page);
    document.events.push_back(event);
    return document;
}

void verifyDocument(const level::LevelDocument& document) {
    assert(document.layers.size() == 1);
    assert(document.layers[0].id == 3 && document.layers[0].name == "Props");
    assert(!document.layers[0].visible && document.layers[0].frozen);
    assert(document.renderSettings2D.pixelsPerUnit == 64);
    assert(document.renderSettings2D.cameraWidth == 25.5f);
    assert(document.renderSettings2D.cameraHeight == 14.25f);
    assert(document.renderSettings2D.ambientR == 12 && document.renderSettings2D.ySortGlobal);
    assert(document.subLevels.size() == 1);
    assert(document.subLevels[0].path == "sub_levels/cave.elevel");
    assert(!document.subLevels[0].enabled);
    assert(document.subLevels[0].offset.x == 4.5f && document.subLevels[0].offset.z == 8.25f);

    const auto& entity = document.entities[0];
    assert(entity.parentId == 7);
    assert(entity.assetPath == "assets/models/windmill.easset");
    assert(entity.transform.position.x == 1234567.5f);
    assert(entity.transform.position.y == 0.001953125f);
    assert(entity.transform.position.z == -98765.4375f);
    const auto& material = entity.material;
    assert(material);
    assert(material->textureLayers[0] == "textures/windmill_diffuse.png");
    assert(material->textureLayers[1] == "textures/windmill_normal.png");
    assert(material->textureLayers[2].empty());
    assert(material->textureLayers[3] == "textures/windmill_detail.png");
    assert(material->diffuseR == 200 && material->diffuseG == 100 && material->diffuseB == 50 && material->diffuseA == 128);
    assert(material->ambientR == 10 && material->ambientG == 11 && material->ambientB == 12);
    assert(material->specularR == 250 && material->specularG == 240 && material->specularB == 230);
    assert(material->emissiveR == 1 && material->emissiveG == 2 && material->emissiveB == 3);
    assert(material->shininess == 64.5f);
    assert(material->wireframe && !material->lighting && !material->backfaceCulling && material->transparent);

    assert(document.events.size() == 1);
    const auto& event = document.events[0];
    assert(event.id == 5 && event.name == "OpenGate" && event.entityId == 21);
    assert(!event.enabled && event.trigger == events::EventTrigger::EnterArea);
    assert(event.pages.size() == 1);
    const auto& page = event.pages[0];
    assert(page.conditions.size() == 1 && page.commands.size() == 1);
    const auto& condition = page.conditions[0];
    assert(condition.key == "player.gold" && condition.text == "gold");
    assert(condition.op == events::ConditionOp::GreaterEqual && condition.value == 42.5);
    const auto& command = page.commands[0];
    assert(command.type == events::EventCommand::SetTransform);
    assert(command.target == "gate_01" && command.name == "transform" && command.text == "note");
    assert(command.x == 1.5 && command.y == 2.25 && command.z == 3.125 && command.value == 10.75);
}

void testJsonRoundTrip() {
    const auto document = makeDocument();
    const auto json = level::serializeELevel(document);
    level::LevelDocument parsed;
    std::string error;
    assert(level::parseELevel(json, parsed, nullptr, &error));
    verifyDocument(parsed);
}

void testCookRoundTrip() {
    const auto document = makeDocument();
    for (const auto codec : {level::elbin::Codec::None, level::elbin::Codec::Lz4, level::elbin::Codec::Zstd}) {
        if (!level::elbin::codecAvailable(codec)) continue;
        level::elbin::CookOptions options;
        options.codec = codec;
        options.chunkAlignment = 16;
        std::vector<std::byte> bytes;
        std::string error;
        assert(level::elbin::cook(document, options, bytes, &error));
        level::LevelDocument decoded;
        assert(level::elbin::parse(bytes, decoded, &error));
        verifyDocument(decoded);
    }
}

void testOldCookedFileStillParses() {
    // A document cooked before the extension chunks must still decode.
    level::LevelDocument document;
    document.name = "Legacy";
    document.levelGuid = assetfmt::Guid{"99999999-8888-4777-8666-555555555555"};
    document.entities.resize(1);
    document.entities[0].id = 1;
    document.entities[0].name = "Only";
    level::elbin::CookOptions options;
    std::vector<std::byte> bytes;
    std::string error;
    assert(level::elbin::cook(document, options, bytes, &error));
    level::LevelDocument decoded;
    assert(level::elbin::parse(bytes, decoded, &error));
    assert(decoded.events.empty() && decoded.layers.empty() && decoded.subLevels.empty());
    assert(decoded.entities.size() == 1 && decoded.entities[0].name == "Only");
    assert(!decoded.entities[0].material);
}

void testDepsRoundTrip() {
    assetfmt::Asset asset;
    asset.type = assetfmt::AssetType::MaterialInstance;
    asset.guid = assetfmt::Guid{"abcdefab-cdef-4cde-8def-abcdefabcdef"};
    assetfmt::Chunk chunk;
    chunk.id = assetfmt::ChunkData;
    chunk.alignment = 1;
    const std::string payload = "payload-bytes";
    chunk.bytes.assign(reinterpret_cast<const std::byte*>(payload.data()),
                       reinterpret_cast<const std::byte*>(payload.data()) + payload.size());
    asset.chunks.push_back(chunk);
    asset.dependencies.push_back(assetfmt::Guid{"11111111-2222-4333-8444-555555555555"});
    asset.dependencies.push_back(assetfmt::Guid{"66666666-7777-4888-8999-aaaaaaaaaaaa"});

    const auto dir = std::filesystem::temp_directory_path() / "irrcry_format_ext_tests";
    std::filesystem::create_directories(dir);
    const auto file = dir / "deps_roundtrip.easset";
    std::string error;
    assert(assetfmt::writeEAsset(file, asset, &error));
    assetfmt::Asset read;
    assert(assetfmt::readEAsset(file, read, &error));
    // The read must not keep the generated DEPS chunk, so rewriting works.
    assert(read.dependencies == asset.dependencies);
    assert(read.chunks.size() == 1 && read.chunks[0].id == assetfmt::ChunkData);
    const auto rewritten = dir / "deps_roundtrip_2.easset";
    assert(assetfmt::writeEAsset(rewritten, read, &error));
    assetfmt::Asset read2;
    assert(assetfmt::readEAsset(rewritten, read2, &error));
    assert(read2.dependencies == asset.dependencies);
    assert(read2.chunks.size() == 1);
}

void testEClassCodegenSignatures() {
    scripting::ScriptClassDefinition definition;
    definition.classGuid = assetfmt::Guid{"1a2b3c4d-5e6f-4a7b-8c9d-0e1f2a3b4c5d"};
    definition.name = "Turret";
    definition.customFunctions.push_back({"aimAt",
        {scripting::ScriptPropertyType::Float, scripting::ScriptPropertyType::Vec3,
         scripting::ScriptPropertyType::AssetGuid}});
    scripting::CppClassCodegen generated;
    std::string error;
    assert(scripting::generateCppClass(definition, generated, &error));
    (void)error;
    const auto& source = generated.source;
    // Custom functions are executable host-dispatch wrappers, not generated no-op stubs.
    const auto def = source.find("bool Turret::aimAt(const irrcry::scripting::ScriptContext& ctx, float p1, "
                                 "irrcry::core::Vec3 p2, const irrcry::assetfmt::Guid& p3)");
    assert(def != std::string::npos);
    assert(source.find("ScriptValue::makeFloat(p1)") != std::string::npos);
    assert(source.find("ScriptValue::makeVec3(p2)") != std::string::npos);
    assert(source.find("ScriptValue::makeAssetGuid(p3)") != std::string::npos);
    assert(source.find("ctx.invokeCustomFunction") != std::string::npos);
    assert(source.find("TODO: implementation") == std::string::npos);
}

void testIntToFloatCoercion() {
    scripting::ScriptBindingRegistry registry;
    scripting::ScriptClassDefinition definition;
    definition.classGuid = assetfmt::Guid{"2b3c4d5e-6f7a-4b8c-9d0e-1f2a3b4c5d6e"};
    definition.name = "Lamp";
    definition.serializeFields.push_back({"intensity", scripting::ScriptPropertyType::Float,
                                          scripting::ScriptValue::makeFloat(1.5f)});
    registry.registerClass(definition);
    scripting::ScriptComponentData component;
    component.classGuid = definition.classGuid;
    scripting::ScriptValue whole;
    whole.type = scripting::ScriptPropertyType::Int;
    whole.intValue = 8;
    component.properties.emplace_back("intensity", whole);
    std::string error;
    assert(scripting::applyClassDefaults(registry, definition.classGuid, component, &error));
    assert(component.properties.size() == 1);
    assert(component.properties[0].second.type == scripting::ScriptPropertyType::Float);
    assert(component.properties[0].second.floatValue == 8.0f);
}

} // namespace

int main() {
    testJsonRoundTrip();
    testCookRoundTrip();
    testOldCookedFileStillParses();
    testDepsRoundTrip();
    testEClassCodegenSignatures();
    testIntToFloatCoercion();
    return 0;
}
