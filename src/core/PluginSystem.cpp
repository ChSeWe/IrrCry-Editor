#include "core/PluginSystem.h"
#include "core/Logger.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace irrcry::core {

PluginManager& PluginManager::instance() {
    static PluginManager manager;
    return manager;
}

std::shared_ptr<IEditorPlugin> PluginManager::findPlugin(const std::string& name) const {
    const auto it = std::find_if(m_plugins.begin(), m_plugins.end(), [&](const auto& plugin) {
        return plugin && plugin->name() == name;
    });
    return it == m_plugins.end() ? nullptr : *it;
}

bool PluginManager::registerPlugin(std::shared_ptr<IEditorPlugin> plugin,
                                   std::vector<std::string> dependencies) {
    if (!plugin) return false;
    const auto name = plugin->name();
    if (name.empty() || name.size() > 128 || findPlugin(name)) {
        Logger::instance().warn("Ignoring editor plugin with an empty or duplicate name.");
        return false;
    }
    std::sort(dependencies.begin(), dependencies.end());
    dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
    if (std::find(dependencies.begin(), dependencies.end(), name) != dependencies.end()) return false;
    m_plugins.push_back(plugin);
    m_dependencies.emplace(name, std::move(dependencies));
    m_states.insert_or_assign(name, PluginState::Registered);
    m_errors.erase(name);
    if (m_initialized) {
        std::unordered_set<std::string> visiting;
        return initializePlugin(name, visiting);
    }
    return true;
}

bool PluginManager::initializePlugin(const std::string& name, std::unordered_set<std::string>& visiting) {
    const auto plugin = findPlugin(name);
    if (!plugin) { m_errors.insert_or_assign(name, "Required plugin is not registered: " + name); return false; }
    auto state = m_states.find(name);
    if (state != m_states.end() && state->second == PluginState::Disabled) return false;
    if (state != m_states.end() && state->second == PluginState::Active) return true;
    if (!visiting.insert(name).second) {
        m_states.insert_or_assign(name, PluginState::Failed);
        m_errors.insert_or_assign(name, "Plugin dependency cycle detected at: " + name);
        return false;
    }
    const auto dependencyIt = m_dependencies.find(name);
    if (dependencyIt != m_dependencies.end()) {
        for (const auto& dependency : dependencyIt->second) {
            if (!initializePlugin(dependency, visiting)) {
                m_states.insert_or_assign(name, PluginState::Failed);
                m_errors.insert_or_assign(name, "Dependency is unavailable: " + dependency);
                visiting.erase(name);
                return false;
            }
        }
    }
    visiting.erase(name);
    try {
        plugin->onInitialize();
        m_activePlugins.push_back(plugin);
        m_states.insert_or_assign(name, PluginState::Active);
        m_errors.erase(name);
        Logger::instance().info("Plugin loaded: " + plugin->name() + " v" + plugin->version());
        return true;
    } catch (const std::exception& exception) {
        m_states.insert_or_assign(name, PluginState::Failed);
        m_errors.insert_or_assign(name, exception.what());
        Logger::instance().error("Plugin initialization failed (" + name + "): " + exception.what());
    } catch (...) {
        m_states.insert_or_assign(name, PluginState::Failed);
        m_errors.insert_or_assign(name, "Unknown exception during initialization");
        Logger::instance().error("Plugin initialization failed with an unknown exception: " + name);
    }
    return false;
}

bool PluginManager::hasActiveDependents(const std::string& name) const {
    for (const auto& [candidate, dependencies] : m_dependencies) {
        if (m_states.contains(candidate) && m_states.at(candidate) == PluginState::Active &&
            std::find(dependencies.begin(), dependencies.end(), name) != dependencies.end()) return true;
    }
    return false;
}

void PluginManager::shutdownPlugin(const std::string& name) noexcept {
    auto plugin = findPlugin(name);
    if (!plugin || !m_states.contains(name) || m_states.at(name) != PluginState::Active) return;
    try {
        plugin->onShutdown();
    } catch (const std::exception& exception) {
        m_errors.insert_or_assign(name, std::string("Shutdown failed: ") + exception.what());
        Logger::instance().error("Plugin shutdown failed (" + name + "): " + exception.what());
    } catch (...) {
        m_errors.insert_or_assign(name, "Shutdown failed with an unknown exception");
        Logger::instance().error("Plugin shutdown failed with an unknown exception: " + name);
    }
    m_activePlugins.erase(std::remove(m_activePlugins.begin(), m_activePlugins.end(), plugin), m_activePlugins.end());
    m_states.insert_or_assign(name, PluginState::Registered);
}

bool PluginManager::unregisterPlugin(const std::string& name) {
    if (hasActiveDependents(name)) return false;
    for (const auto& [candidate, dependencies] : m_dependencies) {
        if (candidate != name && std::find(dependencies.begin(), dependencies.end(), name) != dependencies.end()) {
            Logger::instance().warn("Cannot unregister plugin still referenced by dependency: " + candidate);
            return false;
        }
    }
    shutdownPlugin(name);
    const auto oldSize = m_plugins.size();
    m_plugins.erase(std::remove_if(m_plugins.begin(), m_plugins.end(), [&](const auto& plugin) {
        return plugin && plugin->name() == name;
    }), m_plugins.end());
    if (m_plugins.size() == oldSize) return false;
    m_dependencies.erase(name); m_states.erase(name); m_errors.erase(name);
    return true;
}

bool PluginManager::setPluginEnabled(const std::string& name, bool enabled) {
    if (!findPlugin(name)) return false;
    const auto current = m_states.find(name);
    if (!enabled) {
        if (hasActiveDependents(name)) return false;
        shutdownPlugin(name);
        m_states.insert_or_assign(name, PluginState::Disabled);
        return true;
    }
    if (current != m_states.end() && current->second == PluginState::Active) return true;
    m_states.insert_or_assign(name, PluginState::Registered);
    m_errors.erase(name);
    if (m_initialized) {
        std::unordered_set<std::string> visiting;
        return initializePlugin(name, visiting);
    }
    return true;
}

bool PluginManager::isPluginEnabled(const std::string& name) const {
    const auto it = m_states.find(name);
    return it != m_states.end() && it->second != PluginState::Disabled;
}
bool PluginManager::isPluginActive(const std::string& name) const {
    const auto it = m_states.find(name);
    return it != m_states.end() && it->second == PluginState::Active;
}
std::vector<PluginStatus> PluginManager::statuses() const {
    std::vector<PluginStatus> result; result.reserve(m_plugins.size());
    for (const auto& plugin : m_plugins) {
        if (!plugin) continue;
        const auto name = plugin->name();
        PluginStatus status; status.name = name; status.version = plugin->version();
        if (const auto it = m_states.find(name); it != m_states.end()) status.state = it->second;
        if (const auto it = m_errors.find(name); it != m_errors.end()) status.error = it->second;
        if (const auto it = m_dependencies.find(name); it != m_dependencies.end()) status.dependencies = it->second;
        result.push_back(std::move(status));
    }
    return result;
}

void PluginManager::initializeAll() {
    if (m_initialized) return;
    m_initialized = true;
    m_activePlugins.clear();
    for (const auto& plugin : m_plugins) {
        if (!plugin) continue;
        std::unordered_set<std::string> visiting;
        initializePlugin(plugin->name(), visiting);
    }
}

void PluginManager::shutdownAll() {
    if (!m_initialized) return;
    const auto active = m_activePlugins;
    m_activePlugins.clear();
    for (auto it = active.rbegin(); it != active.rend(); ++it) {
        if (!*it) continue;
        const auto name = (*it)->name();
        try { (*it)->onShutdown(); }
        catch (const std::exception& exception) {
            m_errors.insert_or_assign(name, std::string("Shutdown failed: ") + exception.what());
            Logger::instance().error("Plugin shutdown failed (" + name + "): " + exception.what());
        } catch (...) {
            m_errors.insert_or_assign(name, "Shutdown failed with an unknown exception");
            Logger::instance().error("Plugin shutdown failed with an unknown exception: " + name);
        }
        if (m_states.contains(name)) m_states.insert_or_assign(name, PluginState::Registered);
    }
    m_initialized = false;
}

} // namespace irrcry::core
