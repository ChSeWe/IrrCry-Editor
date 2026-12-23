#include "core/EntityManager.h"
#include "runtime/AnimationStateMachine.h"
#include "runtime/AssetManager.h"
#include "assets/AssetDatabase.h"
#include "assets/AssetRedirects.h"
#include "runtime/InputSystem.h"
#include "runtime/Localization.h"
#include "runtime/NavigationGrid.h"
#include "runtime/ParticleSystem.h"
#include "runtime/Profiler.h"
#include "runtime/RuntimeConsole.h"
#include "runtime/RuntimeUI.h"
#include "runtime/SaveArchive.h"
#include "events/EventBus.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <span>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <utility>

namespace fs = std::filesystem;

static void testEntities() {
    irrcry::core::EntityManager entities;
    const auto first = entities.create();
    assert(first.isValid() && entities.isAlive(first) && entities.aliveCount() == 1u);
    assert(entities.destroy(first) && !entities.isAlive(first));
    const auto second = entities.create();
    assert(second.isValid() && second != first && entities.isAlive(second));
    const irrcry::core::EntityId persisted{9001u};
    assert(entities.adopt(persisted) && entities.isAlive(persisted));
    assert(entities.destroy(persisted) && !entities.isAlive(persisted));
}

static void testInput() {
    irrcry::runtime::InputSystem input;
    input.bind({"Jump", irrcry::runtime::InputDevice::Keyboard, 32, 1.0f, 0.0f, irrcry::runtime::InputComposite::None, {}, {}, irrcry::runtime::InputInteraction::Press, 0.35f, {}});
    input.bind({"MoveX", irrcry::runtime::InputDevice::GamepadAxis, 0, 1.0f, 0.2f, irrcry::runtime::InputComposite::None, {}, {}, irrcry::runtime::InputInteraction::Press, 0.35f, {}});
    input.bind({"Jump", irrcry::runtime::InputDevice::Keyboard, 13, 1.0f, 0.0f, irrcry::runtime::InputComposite::None, {}, {}, irrcry::runtime::InputInteraction::Press, 0.35f, {}});
    input.setButton(irrcry::runtime::InputDevice::Keyboard, 32, true);
    assert(input.down("Jump") && input.pressed("Jump"));
    input.endFrame();
    input.setButton(irrcry::runtime::InputDevice::Keyboard, 13, true);
    assert(input.down("Jump") && !input.pressed("Jump"));
    input.setButton(irrcry::runtime::InputDevice::Keyboard, 32, false);
    assert(!input.released("Jump"));
    input.setButton(irrcry::runtime::InputDevice::Keyboard, 13, false);
    assert(input.released("Jump"));
    input.setAxis(0, 0.7f);
    assert(std::abs(input.axis("MoveX") - 0.7f) < 0.001f);
    input.focusLost();
    assert(input.axis("MoveX") == 0.0f);

    irrcry::runtime::InputSystem advanced;
    irrcry::runtime::InputActionMap map; map.name="Gameplay";
    map.actions.push_back({"Move",irrcry::runtime::InputActionType::Value,0.1f,true});
    irrcry::runtime::InputBinding up; up.action="Move"; up.device=irrcry::runtime::InputDevice::Keyboard; up.code=87; up.composite=irrcry::runtime::InputComposite::Vector2WASD; up.part="up";
    irrcry::runtime::InputBinding right=up; right.code=68; right.part="right";
    assert(advanced.addActionMap(map)); assert(advanced.addMapBinding("Gameplay",up)); assert(advanced.addMapBinding("Gameplay",right));
    advanced.setButton(irrcry::runtime::InputDevice::Keyboard,87,true); advanced.setButton(irrcry::runtime::InputDevice::Keyboard,68,true); advanced.update(1.0f/60.0f);
    auto move=advanced.value("Move"); assert(move.x>0.6f&&move.y< -0.6f);
    auto overrides=advanced.exportOverridesJson(); irrcry::runtime::InputSystem advancedCopy; assert(advancedCopy.addActionMap(map)); std::string inputError; assert(advancedCopy.importOverridesJson(overrides,&inputError));
    const auto fullMap=advanced.serializeActionMapsJson(); irrcry::runtime::InputSystem mapCopy; assert(mapCopy.deserializeActionMapsJson(fullMap,&inputError)); assert(mapCopy.actionMaps().size()==1 && mapCopy.actionMaps().begin()->second.bindings.size()==2);
    assert(!mapCopy.deserializeActionMapsJson("{}",&inputError));

    // Unity-style interactions: multi-tap is a one-frame pulse on the second
    // short press, and action transitions are published to the shared EventBus.
    irrcry::events::EventBus bus;
    int presses = 0, releases = 0;
    const auto pressToken = bus.subscribe(irrcry::events::OnActionPressed, [&](irrcry::events::EventView& v) { assert(v.payload.size()==sizeof(irrcry::events::ActionEvent)); ++presses; });
    const auto releaseToken = bus.subscribe(irrcry::events::OnActionReleased, [&](irrcry::events::EventView& v) { assert(v.payload.size()==sizeof(irrcry::events::ActionEvent)); ++releases; });
    irrcry::runtime::InputSystem interactions;
    irrcry::runtime::InputActionMap interactionMap; interactionMap.name="Test";
    interactionMap.actions.push_back({"DoubleTap",irrcry::runtime::InputActionType::Button,0.5f,true});
    irrcry::runtime::InputBinding doubleTap; doubleTap.action="DoubleTap"; doubleTap.device=irrcry::runtime::InputDevice::Keyboard; doubleTap.code=70; doubleTap.interaction=irrcry::runtime::InputInteraction::MultiTap; doubleTap.interactionTime=0.2f;
    assert(interactions.addActionMap(interactionMap)); assert(interactions.addMapBinding("Test",doubleTap)); assert(interactions.setActiveMap("Test")); interactions.setEventBus(&bus);
    interactions.setButton(irrcry::runtime::InputDevice::Keyboard,70,true); interactions.update(0.05f); assert(!interactions.actionPressed("DoubleTap"));
    interactions.setButton(irrcry::runtime::InputDevice::Keyboard,70,false); interactions.update(0.05f); assert(!interactions.actionPressed("DoubleTap"));
    interactions.setButton(irrcry::runtime::InputDevice::Keyboard,70,true); interactions.update(0.05f); assert(!interactions.actionPressed("DoubleTap"));
    interactions.setButton(irrcry::runtime::InputDevice::Keyboard,70,false); interactions.update(0.05f); assert(interactions.actionPressed("DoubleTap"));
    interactions.update(0.016f); assert(!interactions.actionDown("DoubleTap") && interactions.actionReleased("DoubleTap"));
    assert(bus.dispatchQueued() == 2); assert(presses == 1 && releases == 1);
    assert(bus.unsubscribe(pressToken) && bus.unsubscribe(releaseToken));

    irrcry::events::EventBus axisBus;
    int axisChanges = 0;
    const auto axisToken = axisBus.subscribe(irrcry::events::OnAxisChanged, [&](irrcry::events::EventView& view) {
        assert(view.payload.size() == sizeof(irrcry::events::AxisEvent));
        ++axisChanges;
    });
    irrcry::runtime::InputSystem passThrough;
    irrcry::runtime::InputActionMap passMap; passMap.name = "Look";
    passMap.actions.push_back({"LookX", irrcry::runtime::InputActionType::PassThrough, 0.01f, true});
    irrcry::runtime::InputBinding axisBinding; axisBinding.action = "LookX";
    axisBinding.device = irrcry::runtime::InputDevice::GamepadAxis; axisBinding.code = 3;
    assert(passThrough.addActionMap(passMap)); assert(passThrough.addMapBinding("Look", axisBinding));
    passThrough.setEventBus(&axisBus);
    passThrough.setAxis(3, 0.25f); passThrough.update(1.0f/60.0f);
    assert(passThrough.actionDown("LookX") && passThrough.actionPressed("LookX"));
    passThrough.setAxis(3, 0.75f); passThrough.update(1.0f/60.0f);
    assert(passThrough.actionDown("LookX") && !passThrough.actionPressed("LookX"));
    passThrough.setAxis(3, 0.0f); passThrough.update(1.0f/60.0f);
    assert(passThrough.actionReleased("LookX"));
    assert(axisBus.dispatchQueued() == 5 && axisChanges == 3);
    assert(axisBus.unsubscribe(axisToken));
}

static void testAssets() {
    const auto root = fs::temp_directory_path() / "irrcry_runtime_assets_test";
    fs::create_directories(root);
    { std::ofstream f(root / "hello.txt", std::ios::binary); f << "hello asset"; }
    { std::ofstream f(root / "renamed.txt", std::ios::binary); f << "redirected asset"; }
    irrcry::runtime::AssetManager assets;
    assert(assets.mountDirectory(root));
    const auto blob = assets.load("hello.txt");
    assert(blob && blob->bytes.size() == 11u && blob->contentHash != 0u);
    assert(assets.loadText("hello.txt").value() == "hello asset");

    // Soft path redirects are snapshotted from the project registry and applied
    // before cache lookup, so legacy virtual paths still resolve after a rename.
    irrcry::assets::AssetDatabase database(root);
    irrcry::assets::AssetDatabaseDiagnostic dbError;
    assert(database.open(&dbError));
    const irrcry::assetfmt::Guid currentGuid("12345678-2222-4222-8222-123456789abc");
    assert(database.registerAsset("renamed.txt", irrcry::assetfmt::AssetType::RawFile, currentGuid, &dbError));
    irrcry::assets::AssetRedirectRegistry redirects;
    std::string redirectError;
    assert(redirects.addPathRedirect("legacy.txt", "renamed.txt", &redirectError));
    assets.setPathRedirectResolver(redirects.makePathResolver());
    assert(assets.loadText("legacy.txt").value() == "redirected asset");
    const auto asyncBlob = assets.loadAsync("hello.txt").get();
    assert(asyncBlob && asyncBlob->contentHash == blob->contentHash);
    assert(!assets.load("../outside.txt"));
    assert(!assets.load("..\\outside.txt"));
    assert(assets.evictUnused() == 1u);
    assert(assets.cachedAssetCount() == 1u);
    assets.clearMounts();
    assert(assets.cachedAssetCount() == 0u && !assets.load("hello.txt"));
    irrcry::assetfmt::EpakSource packed; packed.guid=irrcry::assetfmt::Guid("12345678-aaaa-4bbb-8ccc-123456789abc");packed.path="packed/config.txt";
    const std::string packedText="from epak";packed.bytes.resize(packedText.size());std::memcpy(packed.bytes.data(),packedText.data(),packedText.size());
    const auto packPath=root/"runtime.epak";std::string packError;assert(irrcry::assetfmt::writeEpak(packPath,std::span<const irrcry::assetfmt::EpakSource>(&packed,1),&packError));
    assert(assets.mountEpak(packPath,&packError));auto packedBlob=assets.load("packed/config.txt");assert(packedBlob&&std::string(packedBlob->bytes.begin(),packedBlob->bytes.end())==packedText);
    (void)blob;
    fs::remove_all(root);
}

static void testAnimation() {
    irrcry::runtime::AnimationStateMachine machine;
    assert(machine.addClip({"idle", 1.0f, true}));
    assert(machine.addClip({"run", 0.5f, true}));
    irrcry::runtime::AnimationTransition transition{};
    transition.from = "idle";
    transition.to = "run";
    transition.boolParameter = "moving";
    transition.expectedValue = true;
    assert(machine.addTransition(std::move(transition)));
    machine.setBool("moving", true);
    machine.update(0.016f);
    assert(machine.currentState() == "run");
    machine.update(0.25f);
    assert(machine.normalizedTime() > 0.45f);
    assert(machine.play("idle"));
}

static void testNavigation() {
    irrcry::runtime::NavigationGrid grid(8, 8, true);
    for (int y = 0; y < 7; ++y) assert(grid.setWalkable(3, y, false));
    auto path = grid.findPath({1, 1}, {6, 1}, false);
    assert(!path.empty() && path.front() == (irrcry::runtime::GridCell{1,1}) && path.back() == (irrcry::runtime::GridCell{6,1}));
    assert(grid.findPath({0,0}, {3,3}).empty());
}

static void testParticles() {
    irrcry::runtime::ParticleEmitterConfig cfg;
    cfg.particlesPerSecond = 0.0f; cfg.maxParticles = 4; cfg.particleLifetimeSec = 0.1f;
    irrcry::runtime::ParticleEmitter emitter(cfg);
    emitter.burst(10);
    assert(emitter.aliveCount() == 4u);
    auto& profiler = irrcry::runtime::Profiler::global();
    profiler.reset("VFX.ParticleEmitter.Update");
    emitter.update(0.2f);
    assert(emitter.aliveCount() == 0u);
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    assert(profiler.stats("VFX.ParticleEmitter.Update").samples == 1u);
#else
    assert(profiler.stats("VFX.ParticleEmitter.Update").samples == 0u);
#endif
}

static void testSaveArchive() {
    irrcry::runtime::SaveArchive archive;
    archive.set("level", std::string("forest"));
    archive.set("health", std::int64_t{87});
    archive.set("position", irrcry::core::Vec3{1.0f, 2.0f, 3.0f});
    archive.set("has_key", true);
    auto bytes = archive.serialize();
    auto copy = irrcry::runtime::SaveArchive::deserialize(bytes);
    assert(copy.has_value());
    assert(std::get<std::string>(*copy->find("level")) == "forest");
    assert(std::get<std::int64_t>(*copy->find("health")) == 87);
    assert(std::get<bool>(*copy->find("has_key")));
    bytes.back() ^= 0x55u;
    assert(!irrcry::runtime::SaveArchive::deserialize(bytes));
}

static void testLocalization() {
    irrcry::runtime::Localization loc;
    loc.add("en", "greeting", "Hello {name}");
    loc.add("de", "greeting", "Hallo {name}");
    loc.setLocale("de");
    assert(loc.format("greeting", {{"name", "Ada"}}) == "Hallo Ada");
    assert(loc.text("missing.key") == "missing.key");
}

static void testConsole() {
    irrcry::runtime::RuntimeConsole console;
    assert(console.registerCommand("echo", [](const std::vector<std::string>& args) {
        std::string value; for (const auto& a : args) { if (!value.empty()) value += '|'; value += a; }
        return irrcry::runtime::ConsoleResult{true, value};
    }, "Echo arguments"));
    const auto result = console.execute("echo one \"two words\"");
    assert(result.success && result.output == "one|two words");
    assert(!console.execute("missing").success);
    auto& cvars = irrcry::core::CVarSystem::instance();
    cvars.registerInt("runtime_test_value", 7, "runtime console integration test");
    console.bindCVars(cvars);
    assert(console.execute("cvar runtime_test_value 19").success);
    assert(cvars.getInt("runtime_test_value") == 19);
}

static void testProfiler() {
    irrcry::runtime::Profiler profiler;
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    profiler.record("frame", 1.0); profiler.record("frame", 2.0); profiler.record("frame", 3.0);
    const auto stats = profiler.stats("frame");
    assert(stats.samples == 3u && std::abs(stats.averageMs - 2.0) < 0.001);
    assert(stats.p50Ms == 2.0 && stats.p99Ms == 3.0);
#else
    profiler.record("frame", 1.0);
    assert(profiler.stats("frame").samples == 0u);
#endif

    auto& global = irrcry::runtime::Profiler::global();
    global.reset("Input.Update");
    irrcry::runtime::InputSystem profiledInput;
    profiledInput.update(1.0f / 60.0f);
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    assert(global.stats("Input.Update").samples == 1u);
#else
    assert(global.stats("Input.Update").samples == 0u);
#endif
}

static void testRuntimeUI() {
    irrcry::runtime::RuntimeUI ui;
    int clicks = 0;
    ui.setEventCallback([&](const irrcry::runtime::WidgetEvent& e) { if (e.type == irrcry::runtime::WidgetEventType::Click) ++clicks; });
    irrcry::runtime::RuntimeWidget widget; widget.name = "button"; widget.bounds = {10,10,100,30};
    const auto id = ui.addWidget(widget);
    assert(id != 0 && ui.hitTest(20,20) == id);
    ui.pointerDown(20,20); ui.pointerUp(20,20);
    assert(clicks == 1);
    assert(ui.setVisible(id, false) && ui.hitTest(20,20) == 0);

    irrcry::runtime::RuntimeUI wrappedIds;
    irrcry::runtime::RuntimeWidget maxId; maxId.id = std::numeric_limits<irrcry::runtime::WidgetId>::max();
    assert(wrappedIds.addWidget(maxId) == std::numeric_limits<irrcry::runtime::WidgetId>::max());
    irrcry::runtime::RuntimeWidget autoId;
    assert(wrappedIds.addWidget(autoId) == 1u);

    irrcry::runtime::RuntimeUI layoutSource;
    layoutSource.setViewport(1024,768);
    irrcry::runtime::RuntimeWidget canvas; canvas.type=irrcry::runtime::WidgetType::Canvas; canvas.name="Root";
    const auto root=layoutSource.addWidget(canvas);
    irrcry::runtime::RuntimeWidget button; button.parent=root; button.type=irrcry::runtime::WidgetType::Button; button.name="Start"; button.text="Start Game"; button.preferredSize={180,42}; button.focusable=true;
    const auto buttonId=layoutSource.addWidget(button); assert(buttonId!=0); layoutSource.layout();
    const auto serialized=layoutSource.serializeLayout();
    irrcry::runtime::RuntimeUI layoutLoaded; std::string uiError;
    assert(layoutLoaded.deserializeLayout(serialized,&uiError)); assert(layoutLoaded.widgetCount()==2);
    layoutLoaded.setViewport(800,600); layoutLoaded.layout();
    assert(layoutLoaded.find(root)!=nullptr && layoutLoaded.find(buttonId)!=nullptr);
    assert(layoutLoaded.find(root)->bounds.w==800.0f && layoutLoaded.find(root)->bounds.h==600.0f);
    auto corrupt=serialized; corrupt.replace(corrupt.find("schemaVersion"),13,"schemaVersion");
    assert(!layoutLoaded.deserializeLayout("{}",&uiError));

    irrcry::runtime::RuntimeUI nineSliceUi;
    irrcry::runtime::RuntimeWidget image;
    image.type=irrcry::runtime::WidgetType::Image; image.texture="ui/atlas.png";
    image.bounds={0,0,180,90}; image.nineSlice=true; image.slice={0.2f,0.25f,0.2f,0.25f};
    assert(nineSliceUi.addWidget(image)!=0);
    const auto& batches=nineSliceUi.buildBatches();
    assert(batches.size()==1 && batches[0].vertices.size()==36 && batches[0].indices.size()==54);
    irrcry::runtime::UITheme theme; theme.fontSize=21.0f; theme.spacing=9.0f;
    theme.text={12,34,56,255}; nineSliceUi.setTheme(theme);
    const auto themedJson=nineSliceUi.serializeLayout();
    irrcry::runtime::RuntimeUI themedCopy;
    assert(themedCopy.deserializeLayout(themedJson,&uiError));
    assert(themedCopy.theme().fontSize==21.0f && themedCopy.theme().spacing==9.0f);
    assert(themedCopy.theme().text.r==12 && themedCopy.theme().text.g==34);
    const auto& themedBatches=themedCopy.buildBatches();
    assert(themedBatches.size()==1 && themedBatches[0].vertices.size()==36);
}

int main() {
    testEntities(); testInput(); testAssets(); testAnimation(); testNavigation(); testParticles();
    testSaveArchive(); testLocalization(); testConsole(); testProfiler(); testRuntimeUI();
    std::cout << "Runtime systems tests passed.\n";
    return 0;
}
