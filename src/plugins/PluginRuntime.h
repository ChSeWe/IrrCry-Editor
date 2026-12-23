#pragma once

#include "build/BuildPipeline.h"

#include <cstdint>
#include <cstddef>
#include <string_view>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::plugins {

struct TypeDescriptor final {
    std::string typeId;
    std::string displayName;
    std::uint32_t version{1};
    std::string layoutHash;
};

/** Stable, value-owned reflection metadata. The registry never exposes plugin-owned pointers. */
class TypeRegistry final {
public:
    bool registerType(std::string_view ownerPluginId, TypeDescriptor descriptor,
                      std::string* error = nullptr);
    bool unregisterType(std::string_view typeId, std::string_view ownerPluginId);
    std::size_t unregisterOwner(std::string_view ownerPluginId) noexcept;
    [[nodiscard]] std::optional<TypeDescriptor> find(std::string_view typeId) const;
    [[nodiscard]] std::vector<TypeDescriptor> snapshot() const;

private:
    struct OwnedType final { std::string owner; TypeDescriptor descriptor; };
    std::unordered_map<std::string, OwnedType> types_;
};

struct PluginContext final {
    TypeRegistry& types;
    build::BuildPipeline* buildPipeline{};
};

/** Runtime contract for engine/game plugins. Keep virtual ABI changes versioned by abiHash. */
class EngineGamePlugin {
public:
    virtual ~EngineGamePlugin() = default;
    [[nodiscard]] virtual std::string id() const = 0;
    [[nodiscard]] virtual std::string version() const = 0;
    virtual void onLoad(PluginContext&) {}
    virtual void onRegisterTypes(TypeRegistry&) {}
    virtual void onRegisterBuildSteps(build::BuildPipeline&) {}
    virtual void onInitialize(PluginContext&) {}
    virtual void onHotReloadBegin() {}
    virtual void onHotReloadEnd() {}
    virtual void onShutdown() {}
};

enum class PluginLoadingPhase : std::uint8_t { PreConfig, Core, PostConfig, PostEngine, Editor, OnDemand };

enum class PluginState : unsigned char { Registered, Active, Disabled, Failed };
struct PluginStatus final {
    std::string id;
    std::string version;
    PluginState state{PluginState::Registered};
    std::string error;
};

/** Deterministic game-plugin lifecycle/dependency manager. */
class GamePluginManager final {
public:
    explicit GamePluginManager(TypeRegistry& types, build::BuildPipeline* buildPipeline = nullptr);

    bool registerPlugin(std::shared_ptr<EngineGamePlugin> plugin,
                        std::vector<std::string> dependencies = {},
                        std::string* error = nullptr,
                        PluginLoadingPhase phase = PluginLoadingPhase::Core);
    bool unregisterPlugin(std::string_view id);
    bool setEnabled(std::string_view id, bool enabled);
    bool initializeAll();
    void shutdownAll() noexcept;
    /** Replace an active plugin while preserving rollback on load/registration failure. */
    bool hotReload(std::string_view id, std::shared_ptr<EngineGamePlugin> replacement,
                   std::string* error = nullptr);
    [[nodiscard]] std::vector<PluginStatus> statuses() const;

private:
    bool initializeOne(const std::string& id, std::vector<std::string>& stack);
    bool initializeInstance(const std::shared_ptr<EngineGamePlugin>& plugin, std::string* error);
    void shutdownOne(const std::string& id) noexcept;
    [[nodiscard]] std::shared_ptr<EngineGamePlugin> findPlugin(std::string_view id) const;
    [[nodiscard]] bool hasActiveDependents(std::string_view id) const;

    TypeRegistry& types_;
    build::BuildPipeline* buildPipeline_{};
    std::vector<std::shared_ptr<EngineGamePlugin>> plugins_;
    std::vector<std::string> activeOrder_;
    std::unordered_map<std::string, std::vector<std::string>> dependencies_;
    std::unordered_map<std::string, PluginLoadingPhase> phases_;
    std::unordered_map<std::string, PluginState> states_;
    std::unordered_map<std::string, std::string> errors_;
    bool initialized_{};
};

} // namespace irrcry::plugins
