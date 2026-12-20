#pragma once

#include "core/Json.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace irrcry::prefab {

using Properties = std::map<std::string, core::json::Value, std::less<>>;

struct ComponentData final {
    std::string type;
    Properties properties;
};

struct PrefabNode final {
    std::string localId;
    std::string parentLocalId;
    std::string name;
    std::vector<ComponentData> components;
};

struct PropertyOverride final {
    std::string nodeId;
    std::string componentType;
    std::string property;
    core::json::Value value;
};

struct NestedPrefab final {
    std::string instanceId;
    std::string prefabGuid;
    std::string mountNodeId;
    std::vector<PropertyOverride> overrides;
};

struct PrefabDefinition final {
    std::uint32_t schemaVersion{1};
    std::string guid;
    std::string name;
    std::string basePrefabGuid;
    std::vector<PrefabNode> nodes;
    std::vector<PropertyOverride> overrides;
    std::vector<NestedPrefab> nestedPrefabs;
};

struct ResolvedPrefab final {
    std::string guid;
    std::string name;
    std::vector<PrefabNode> nodes;
};

struct Diagnostic final {
    std::string message;
    std::string subject;
};

class InstantiationSink {
public:
    virtual ~InstantiationSink() = default;
    virtual bool beginPrefab(const ResolvedPrefab&, std::string* error) = 0;
    virtual bool createNode(const PrefabNode&, std::string* error) = 0;
    virtual void endPrefab(bool committed) noexcept = 0;
};

class PrefabRegistry final {
public:
    bool registerPrefab(PrefabDefinition definition, Diagnostic* diagnostic = nullptr);
    bool removePrefab(std::string_view guid);
    [[nodiscard]] const PrefabDefinition* find(std::string_view guid) const noexcept;
    [[nodiscard]] bool validate(std::string_view guid, Diagnostic* diagnostic = nullptr) const;
    [[nodiscard]] bool resolve(std::string_view guid, ResolvedPrefab& output,
                               Diagnostic* diagnostic = nullptr) const;
    bool instantiate(std::string_view guid, InstantiationSink& sink,
                     Diagnostic* diagnostic = nullptr) const;
    [[nodiscard]] std::size_t size() const noexcept { return definitions_.size(); }

private:
    bool resolveRecursive(std::string_view guid, std::vector<std::string>& stack,
                          ResolvedPrefab& output, std::string_view prefix,
                          std::string_view mountParent, unsigned depth,
                          Diagnostic* diagnostic) const;
    static bool validateNodeTree(const std::vector<PrefabNode>& nodes, Diagnostic* diagnostic);
    std::unordered_map<std::string, PrefabDefinition> definitions_;
};

[[nodiscard]] std::string serialize(const PrefabDefinition& definition);
[[nodiscard]] bool deserialize(std::string_view json, PrefabDefinition& output,
                               Diagnostic* diagnostic = nullptr);
[[nodiscard]] bool saveAtomic(const std::filesystem::path& path,
                              const PrefabDefinition& definition,
                              Diagnostic* diagnostic = nullptr);
[[nodiscard]] bool load(const std::filesystem::path& path, PrefabDefinition& output,
                        Diagnostic* diagnostic = nullptr);

struct RuntimePropertyChange final {
    std::string nodeId;
    std::string componentType;
    std::string property;
    core::json::Value before;
    core::json::Value after;
};

/** Explicit edit/play synchronization: changes are staged until applied or reverted. */
class LivePlaySync final {
public:
    void stage(RuntimePropertyChange change);
    [[nodiscard]] const std::vector<RuntimePropertyChange>& pending() const noexcept { return pending_; }
    [[nodiscard]] bool empty() const noexcept { return pending_.empty(); }
    bool applyToEditor(const std::function<bool(const RuntimePropertyChange&)>& apply,
                       std::string* error = nullptr);
    void revert(const std::function<void(const RuntimePropertyChange&)>& revert = {});
    bool commitToPrefab(PrefabDefinition& definition, std::string* error = nullptr) const;
private:
    std::vector<RuntimePropertyChange> pending_;
};

} // namespace irrcry::prefab
