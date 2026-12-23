#include "assets/AssetDatabase.h"
#include "assets_format/EAsset.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

static void writeFile(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << value;
    assert(out.good());
}

int main() {
    using irrcry::assetfmt::AssetType;
    // The project registry recognizes the cross-engine 2D/3D asset families
    // without collapsing them into RawFile. These are source-format routing
    // contracts; actual importers are registered separately by the cooker.
    const std::pair<const char*, AssetType> typeCases[] = {
        {"Models/hero.chr", AssetType::SkeletalMesh}, {"Materials/legacy.mtl", AssetType::Material},
        {"Audio/middleware.fdp", AssetType::Audio}, {"UI/legacy.swf", AssetType::UIElement}, {"Models/hero.skin", AssetType::SkeletalMesh},
        {"Animations/walk.anm", AssetType::Animation}, {"Animations/humanoid.adb", AssetType::AnimationLibrary},
        {"Animations/run.blendspace", AssetType::BlendSpace}, {"Sprites/player.sprite", AssetType::Sprite},
        {"Sprites/world.spriteatlas", AssetType::SpriteAtlas}, {"Sprites/run.flipbook", AssetType::Flipbook},
        {"Tiles/world.tileset", AssetType::TileSet}, {"Tiles/ground.tilemap", AssetType::TileMapLayer},
        {"Textures/player.canvastex", AssetType::CanvasTexture2D}, {"Render/scene.rendertex", AssetType::RenderTexture},
        {"Shaders/common.eshaderinc", AssetType::ShaderInclude}, {"Shaders/startup.eshaderwarmup", AssetType::ShaderWarmupCollection},
        {"Models/hero.shadowmesh", AssetType::ShadowMesh}, {"World/road.spline", AssetType::Spline},
        {"Navigation/world.navmesh", AssetType::NavigationMesh}, {"Navigation/interior.navpoly", AssetType::NavigationPolygon},
        {"Physics/ice.physmat2d", AssetType::PhysicsMaterial2D}, {"Physics/stone.physmat3d", AssetType::PhysicsMaterial3D},
        {"Data/player.dataasset", AssetType::DataAsset}, {"Data/items.datatable", AssetType::DataTable},
        {"Data/weather.curvetable", AssetType::CurveTable}, {"Input/gameplay.inputaction", AssetType::InputAction},
        {"Audio/steps.audiorandomizer", AssetType::AudioRandomizer}, {"Audio/music.audiointeractive", AssetType::AudioInteractive},
        {"Localization/en.po", AssetType::LocalizationTable}, {"UI/dark.uitheme", AssetType::UITheme},
        {"UI/hud.uielement", AssetType::UIElement}, {"Characters/face.fxl", AssetType::FacialAnimation},
        {"Cinematics/intro.grp", AssetType::CinematicSequence}, {"Vehicles/buggy.vehicle", AssetType::VehicleDefinition},
        {"Equipment/default.equipset", AssetType::EquipmentPack}, {"VFX/sparks.vfx", AssetType::ParticleEffect},
        {"LensFlares/sun.lensflare", AssetType::LensFlare}, {"Environment/dawn.env", AssetType::EnvironmentPreset},
        {"Terrain/tile.terrain", AssetType::TerrainTile}, {"Vegetation/forest.vegetation", AssetType::VegetationSet},
        {"Scenes/Main.elevel", AssetType::Scene}, {"Scenes/Main.elbin", AssetType::Scene}
    };
    for (const auto& [path, expected] : typeCases) {
        const auto actual = irrcry::assets::AssetDatabase::inferAssetType(path);
        assert(actual.has_value() && *actual == expected);
    }

    const fs::path root = fs::temp_directory_path() / "irrcry-asset-database-regression";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    writeFile(root / "assets" / "mesh.obj", "o test\nv 0 0 0\n");
    writeFile(root / "assets" / "texture.png", "fake-png");
    irrcry::assetfmt::Asset embedded;
    embedded.guid = irrcry::assetfmt::Guid("7a49f3af-62d3-4f3e-bab4-7e6cb5347a01");
    embedded.type = irrcry::assetfmt::AssetType::Mesh;
    irrcry::assetfmt::Chunk data;
    data.id = irrcry::assetfmt::ChunkData;
    data.bytes = {std::byte{'M'}, std::byte{'S'}, std::byte{'H'}, std::byte{'1'}};
    embedded.chunks.push_back(std::move(data));
    std::string embeddedError;
    assert(irrcry::assetfmt::writeEAsset(root / "assets" / "embedded.easset", embedded, &embeddedError));

    irrcry::assets::AssetDatabase database(root);
    irrcry::assets::AssetDatabaseDiagnostic diagnostic;
    assert(database.open(&diagnostic) && diagnostic.message.empty());
    assert(database.refresh(&diagnostic) && diagnostic.message.empty());
    const auto* mesh = database.findByPath("assets/mesh.obj");
    assert(mesh != nullptr && !mesh->guid.isZero());
    const auto originalGuid = mesh->guid;
    assert(database.findByGuid(originalGuid) != nullptr);
    assert(database.pathForGuid(originalGuid).value() == "assets/mesh.obj");
    assert(database.records().size() == 3);
    const auto* embeddedRecord = database.findByPath("assets/embedded.easset");
    assert(embeddedRecord && embeddedRecord->guid == embedded.guid);
    assert(database.findByGuid(embedded.guid) != nullptr);

    // Re-opening must not regenerate stable GUIDs.
    irrcry::assets::AssetDatabase reopened(root);
    assert(reopened.open(&diagnostic));
    assert(reopened.refresh(&diagnostic));
    const auto* persisted = reopened.findByPath("assets/mesh.obj");
    assert(persisted && persisted->guid == originalGuid);

    // A rename keeps the same GUID after the actual source file has been moved.
    fs::rename(root / "assets" / "mesh.obj", root / "assets" / "renamed.obj");
    assert(reopened.renameAsset("assets/mesh.obj", "assets/renamed.obj", &diagnostic));
    assert(reopened.findByPath("assets/renamed.obj"));
    assert(reopened.findByPath("assets/renamed.obj")->guid == originalGuid);
    assert(reopened.save(&diagnostic));
    irrcry::assets::AssetDatabase afterRename(root);
    assert(afterRename.open(&diagnostic));
    assert(afterRename.findByGuid(originalGuid));
    assert(afterRename.pathForGuid(originalGuid).value() == "assets/renamed.obj");

    assert(afterRename.findByPath("assets/../outside.bin") == nullptr);
    assert(!afterRename.registerAsset("../../outside.bin", irrcry::assetfmt::AssetType::Mesh,
                                      originalGuid, &diagnostic));

    // A GUID cannot be assigned to two paths.
    writeFile(root / "assets" / "duplicate.obj", "o duplicate\n");
    assert(!afterRename.registerAsset("assets/duplicate.obj", irrcry::assetfmt::AssetType::Mesh,
                                      originalGuid, &diagnostic));

    // Refresh removes vanished files from both indexes instead of keeping dangling GUIDs.
    const auto textureGuid = afterRename.findByPath("assets/texture.png")->guid;
    fs::remove(root / "assets" / "texture.png");
    assert(afterRename.refresh(&diagnostic));
    assert(afterRename.findByPath("assets/texture.png") == nullptr);
    assert(afterRename.findByGuid(textureGuid) == nullptr);
    assert(!afterRename.pathForGuid(textureGuid).has_value());

    fs::remove_all(root, ec);
    std::cout << "AssetDatabaseTests: PASS\n";
    return 0;
}
