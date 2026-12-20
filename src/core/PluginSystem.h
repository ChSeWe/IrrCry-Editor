#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::core {

/** Stable native plugin contract. Implementations must not retain editor-owned
 * pointers beyond onShutdown() and should make both lifecycle calls idempotent. */
class IEditorPlugin {
public:
    virtual ~IEditorPlugin() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::string version() const = 0;
    virtual void onInitialize() = 0;
    virtual void onShutdown() = 0;
};

enum class PluginState : unsigned char { Registered, Active, Disabled, Failed };
struct PluginStatus final {
    std::string name;
    std::string version;
    PluginState state{PluginState::Registered};
    std::string error;
    std::vector<std::string> dependencies;
};

/** Dependency-aware, exception-isolated native plugin lifecycle manager.
 * This manager does not sandbox native code: access violations and process
 * termination require out-of-process worker isolation. */
class PluginManager final {
public:
    static PluginManager& instance();

    bool registerPlugin(std::shared_ptr<IEditorPlugin> plugin,
                        std::vector<std::string> dependencies = {});
    bool unregisterPlugin(const std::string& name);
    bool setPluginEnabled(const std::string& name, bool enabled);
    [[nodiscard]] bool isPluginEnabled(const std::string& name) const;
    [[nodiscard]] bool isPluginActive(const std::string& name) const;
    [[nodiscard]] std::vector<PluginStatus> statuses() const;

    void initializeAll();
    void shutdownAll();
    [[nodiscard]] const std::vector<std::shared_ptr<IEditorPlugin>>& plugins() const noexcept {
        return m_plugins;
    }

private:
    PluginManager() = default;
    bool initializePlugin(const std::string& name, std::unordered_set<std::string>& visiting);
    void shutdownPlugin(const std::string& name) noexcept;
    std::shared_ptr<IEditorPlugin> findPlugin(const std::string& name) const;
    bool hasActiveDependents(const std::string& name) const;

    std::vector<std::shared_ptr<IEditorPlugin>> m_plugins;
    std::vector<std::shared_ptr<IEditorPlugin>> m_activePlugins;
    std::unordered_map<std::string, std::vector<std::string>> m_dependencies;
    std::unordered_map<std::string, PluginState> m_states;
    std::unordered_map<std::string, std::string> m_errors;
    bool m_initialized{false};
};

} // namespace irrcry::core

/** Static FlowNode registration convenience macro. */
#define IRCRY_FLOWNODE_REGISTER(RegistrarFn) \
    namespace { \
    struct AutoFlowNodeRegistrar_##RegistrarFn { \
        AutoFlowNodeRegistrar_##RegistrarFn() { RegistrarFn(); } \
    } s_autoFlowNodeRegistrar_##RegistrarFn; \
    }
