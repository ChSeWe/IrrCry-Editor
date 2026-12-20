#include "core/Utf8Path.h"
#include "project/ProjectFile.h"

#include <cassert>
#include <filesystem>
#include <string>

int main() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / irrcry::core::pathFromUtf8("IrrCry Project & Autosave ü α");
    const auto projectFile = root / irrcry::core::pathFromUtf8("Demo Projekt & Test ü.eproj");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    irrcry::project::Project project;
    project.projectId = irrcry::assetfmt::Guid("b7b7fbd9-41e2-4d3c-9f4f-2e12aa345678");
    project.name = "Unicode Path Regression";
    project.version = "1.0.0";
    project.startScene = "Scenes/Main.scene";

    irrcry::project::ProjectStore store(projectFile, 3);
    std::string error;
    assert(store.save(project, &error));
    assert(fs::is_regular_file(projectFile));

    irrcry::project::Project loaded;
    assert(store.open(loaded, &error));
    assert(loaded.name == project.name);
    assert(loaded.startScene == project.startScene);

    irrcry::project::journal::DeltaRecord delta;
    delta.entityId = 42;
    delta.kind = irrcry::project::journal::DeltaKind::Custom;
    delta.key = "displayName ü";
    delta.payload = {std::byte{0x41}, std::byte{0x42}};
    std::uint64_t sequence = 0;
    assert(store.appendDelta(std::move(delta), &sequence, &error));
    assert(sequence > 0);
    irrcry::project::journal::Snapshot state;
    assert(store.recoverDeltas(state, &error));
    assert(state.records.size() == 1);
    assert(state.records.front().key == "displayName ü");
    assert(store.compactDeltas(state, &error));

    assert(store.autosave(project, &error));
    const auto autosave = store.latestAutosavePath();
    assert(autosave.has_value());
    assert(fs::is_regular_file(*autosave));
    assert(irrcry::core::pathToUtf8(*autosave).find("ü") != std::string::npos);

    assert(store.acquireLock(&error));
    assert(fs::exists(fs::path(irrcry::core::pathFromUtf8(irrcry::core::pathToUtf8(projectFile) + ".lock"))));
    store.releaseLock();

    fs::remove_all(root, ec);
    return 0;
}
