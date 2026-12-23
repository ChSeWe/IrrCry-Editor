#include "prefab/PrefabSystem.h"

#include <cassert>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <unordered_map>

using namespace irrcry::prefab;

namespace {
struct Sink final : InstantiationSink {
    bool began{false};
    bool committed{false};
    std::size_t nodes{0};
    bool beginPrefab(const ResolvedPrefab&, std::string*) override { began = true; return true; }
    bool createNode(const PrefabNode&, std::string*) override { ++nodes; return true; }
    void endPrefab(bool ok) noexcept override { committed = ok; }
};

struct FailingSink final : InstantiationSink {
    enum class Failure { BeginThrow, CreateReject, CreateThrow } failure;
    std::size_t nodes{};
    bool rollbackCalled{};
    bool committed{};
    explicit FailingSink(Failure mode) : failure(mode) {}
    bool beginPrefab(const ResolvedPrefab&, std::string* error) override {
        if (failure == Failure::BeginThrow) throw std::runtime_error("begin failed");
        if (error) error->clear();
        return true;
    }
    bool createNode(const PrefabNode&, std::string* error) override {
        ++nodes;
        if (nodes == 2 && failure == Failure::CreateThrow) throw std::runtime_error("node failed");
        if (nodes == 2 && failure == Failure::CreateReject) {
            if (error) *error = "node rejected";
            return false;
        }
        return true;
    }
    void endPrefab(bool ok) noexcept override {
        committed = ok;
        rollbackCalled = !ok;
    }
};

PrefabNode makeNode(std::string id, std::string parent, std::string name) {
    PrefabNode node;
    node.localId = std::move(id);
    node.parentLocalId = std::move(parent);
    node.name = std::move(name);
    node.components.push_back(ComponentData{"Transform", {{"x", 0.0}}});
    return node;
}
}

int main() {
    PrefabRegistry registry;
    Diagnostic diagnostic;
    PrefabDefinition base;
    base.guid = "prefab.base";
    base.name = "Base Actor";
    base.nodes.push_back(makeNode("root", {}, "Root"));
    assert(registry.registerPrefab(base));

    PrefabDefinition child;
    child.guid = "prefab.child";
    child.name = "Derived Actor";
    child.basePrefabGuid = base.guid;
    // Intentionally put a child before its parent: resolve() must return a stable
    // parent-before-child order for scene instantiation sinks.
    child.nodes.push_back(makeNode("finger", "hand", "Finger"));
    child.nodes.push_back(makeNode("hand", "root", "Hand"));
    child.overrides.push_back({"root", "Transform", "x", 3.5});
    PrefabDefinition nested;
    nested.guid = "prefab.weapon";
    nested.name = "Weapon";
    nested.nodes.push_back(makeNode("mesh", {}, "Weapon Mesh"));
    assert(registry.registerPrefab(nested));
    child.nestedPrefabs.push_back({"weaponInstance", "prefab.weapon", "root", {}});
    // A mount point introduced by this derived prefab (not by its base) must resolve.
    child.nestedPrefabs.push_back({"gemInstance", "prefab.weapon", "hand", {}});
    if (!registry.registerPrefab(child, &diagnostic)) { std::cerr << "child register failed: " << diagnostic.message << " | " << diagnostic.subject << "\n"; return 2; }

    ResolvedPrefab resolved;
    assert(registry.resolve("prefab.child", resolved, &diagnostic));
    assert(resolved.nodes.size() == 5);
    std::unordered_map<std::string, std::size_t> resolvedIndex;
    for (std::size_t i = 0; i < resolved.nodes.size(); ++i)
        resolvedIndex.emplace(resolved.nodes[i].localId, i);
    for (const auto& node : resolved.nodes) {
        if (!node.parentLocalId.empty())
            assert(resolvedIndex.at(node.parentLocalId) < resolvedIndex.at(node.localId));
    }
    bool foundRootNested = false, foundLocalNested = false;
    for (const auto& node : resolved.nodes) {
        if (node.localId == "weaponInstance/mesh") {
            foundRootNested = true;
            assert(node.parentLocalId == "root");
        }
        if (node.localId == "gemInstance/mesh") {
            foundLocalNested = true;
            assert(node.parentLocalId == "hand");
        }
    }
    assert(foundRootNested && foundLocalNested);

    Sink sink;
    assert(registry.instantiate("prefab.child", sink, &diagnostic));
    assert(sink.began && sink.committed && sink.nodes == 5);

    // Every failed or throwing sink path must receive exactly one rollback callback.
    for (const auto mode : {FailingSink::Failure::BeginThrow,
                            FailingSink::Failure::CreateReject,
                            FailingSink::Failure::CreateThrow}) {
        FailingSink failing(mode);
        assert(!registry.instantiate("prefab.child", failing, &diagnostic));
        assert(failing.rollbackCalled && !failing.committed);
        if (mode == FailingSink::Failure::BeginThrow) assert(failing.nodes == 0);
        else assert(failing.nodes == 2);
        assert(!diagnostic.message.empty());
    }

    const auto json = serialize(child);
    PrefabDefinition roundTrip;
    assert(deserialize(json, roundTrip, &diagnostic));
    assert(roundTrip.guid == child.guid && roundTrip.nodes.size() == child.nodes.size());

    const auto temp = std::filesystem::temp_directory_path() / "irrcry_rev8_prefab_test.eprefab";
    assert(saveAtomic(temp, child, &diagnostic));
    PrefabDefinition loaded;
    assert(load(temp, loaded, &diagnostic));
    assert(loaded.guid == child.guid);
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);

    LivePlaySync sync;
    sync.stage({"root", "Transform", "x", 0.0, 7.0});
    sync.stage({"root", "Transform", "x", 0.0, 9.0});
    assert(sync.pending().size() == 1);
    PrefabDefinition applied = base;
    std::string syncError;
    assert(sync.commitToPrefab(applied, &syncError));
    assert(applied.overrides.size() == 1);
    bool appliedToEditor = false;
    assert(sync.applyToEditor([&](const RuntimePropertyChange& change) {
        appliedToEditor = change.after.number() == 9.0;
        return appliedToEditor;
    }));
    assert(appliedToEditor && sync.empty());

    PrefabDefinition cyclicA;
    cyclicA.guid = "cycle.a"; cyclicA.name = "A";
    PrefabDefinition cyclicB;
    cyclicB.guid = "cycle.b"; cyclicB.name = "B";
    assert(registry.registerPrefab(cyclicA));
    assert(registry.registerPrefab(cyclicB));
    cyclicA.basePrefabGuid = "cycle.b";
    assert(registry.registerPrefab(cyclicA));
    cyclicB.basePrefabGuid = "cycle.a";
    assert(!registry.registerPrefab(cyclicB));

    std::cout << "Prefab inheritance, nested instances, serialization and live sync passed\n";
    return 0;
}
