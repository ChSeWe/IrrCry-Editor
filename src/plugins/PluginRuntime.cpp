#include "plugins/PluginRuntime.h"

#include <algorithm>
#include <exception>
#include <set>

namespace irrcry::plugins {

bool TypeRegistry::registerType(std::string_view ownerPluginId, TypeDescriptor descriptor,
                                std::string* error) {
    if (ownerPluginId.empty() || descriptor.typeId.empty() || descriptor.typeId.size() > 192 ||
        descriptor.displayName.empty() || descriptor.displayName.size() > 256 || descriptor.version == 0) {
        if (error) *error = "type descriptor requires an owner, stable typeId, displayName and non-zero version";
        return false;
    }
    if (types_.contains(descriptor.typeId)) {
        if (error) *error = "type id is already registered: " + descriptor.typeId;
        return false;
    }
    const std::string key = descriptor.typeId;
    types_.emplace(key, OwnedType{std::string(ownerPluginId), std::move(descriptor)});
    return true;
}

bool TypeRegistry::unregisterType(std::string_view typeId, std::string_view ownerPluginId) {
    const auto found = types_.find(std::string(typeId));
    if (found == types_.end() || found->second.owner != ownerPluginId) return false;
    types_.erase(found);
    return true;
}

std::size_t TypeRegistry::unregisterOwner(std::string_view ownerPluginId) noexcept {
    std::size_t removed = 0;
    for (auto it = types_.begin(); it != types_.end();) {
        if (it->second.owner == ownerPluginId) {
            it = types_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

std::optional<TypeDescriptor> TypeRegistry::find(std::string_view typeId) const {
    const auto found = types_.find(std::string(typeId));
    if (found == types_.end()) return std::nullopt;
    return found->second.descriptor;
}

std::vector<TypeDescriptor> TypeRegistry::snapshot() const {
    std::vector<TypeDescriptor> result;
    result.reserve(types_.size());
    for (const auto& [id, owned] : types_) {
        (void)id;
        result.push_back(owned.descriptor);
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.typeId < b.typeId;
    });
    return result;
}

GamePluginManager::GamePluginManager(TypeRegistry& types, build::BuildPipeline* buildPipeline)
    : types_(types), buildPipeline_(buildPipeline) {}

std::shared_ptr<EngineGamePlugin> GamePluginManager::findPlugin(std::string_view id) const {
    const auto found = std::find_if(plugins_.begin(), plugins_.end(), [&](const auto& plugin) {
        return plugin && plugin->id() == id;
    });
    return found == plugins_.end() ? nullptr : *found;
}

bool GamePluginManager::registerPlugin(std::shared_ptr<EngineGamePlugin> plugin,
                                       std::vector<std::string> dependencies,
                                       std::string* error,
                                       PluginLoadingPhase phase) {
    if (!plugin || plugin->id().empty() || plugin->id().size() > 128 || findPlugin(plugin->id())) {
        if (error) *error = "game plugin must have a unique non-empty id";
        return false;
    }
    const auto id = plugin->id();
    if (std::find(dependencies.begin(), dependencies.end(), id) != dependencies.end()) {
        if (error) *error = "game plugin cannot depend on itself";
        return false;
    }
    std::sort(dependencies.begin(), dependencies.end());
    dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
    plugins_.push_back(std::move(plugin));
    dependencies_.emplace(id, std::move(dependencies));
    phases_.insert_or_assign(id, phase);
    states_.insert_or_assign(id, PluginState::Registered);
    errors_.erase(id);
    if (initialized_ && phase != PluginLoadingPhase::OnDemand) {
        std::vector<std::string> stack;
        if (!initializeOne(id, stack)) {
            const auto failure = errors_.contains(id) ? errors_.at(id) : "game plugin initialization failed";
            // Registration is transactional: a plugin added to an already-running
            // manager must not remain discoverable after its activation failed.
            types_.unregisterOwner(id);
            if (buildPipeline_) buildPipeline_->removeStepsByOwner(id);
            dependencies_.erase(id);
            phases_.erase(id);
            states_.erase(id);
            errors_.erase(id);
            plugins_.erase(std::remove_if(plugins_.begin(), plugins_.end(), [&](const auto& entry) {
                return entry && entry->id() == id;
            }), plugins_.end());
            if (error) *error = failure;
            return false;
        }
    }
    return true;
}

bool GamePluginManager::initializeInstance(const std::shared_ptr<EngineGamePlugin>& plugin,
                                           std::string* error) {
    try {
        PluginContext context{types_, buildPipeline_};
        plugin->onLoad(context);
        plugin->onRegisterTypes(types_);
        if (buildPipeline_) plugin->onRegisterBuildSteps(*buildPipeline_);
        plugin->onInitialize(context);
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
    } catch (...) {
        if (error) *error = "unknown exception during game-plugin initialization";
    }
    types_.unregisterOwner(plugin->id());
    if (buildPipeline_) buildPipeline_->removeStepsByOwner(plugin->id());
    try { plugin->onShutdown(); } catch (...) {}
    return false;
}

bool GamePluginManager::initializeOne(const std::string& id, std::vector<std::string>& stack) {
    const auto plugin = findPlugin(id);
    if (!plugin) {
        errors_.insert_or_assign(id, "required game plugin is not registered: " + id);
        return false;
    }
    const auto state = states_.find(id);
    if (state != states_.end() && state->second == PluginState::Disabled) return false;
    if (state != states_.end() && state->second == PluginState::Active) return true;
    if (std::find(stack.begin(), stack.end(), id) != stack.end()) {
        states_.insert_or_assign(id, PluginState::Failed);
        errors_.insert_or_assign(id, "game-plugin dependency cycle detected at: " + id);
        return false;
    }
    stack.push_back(id);
    const auto dependency = dependencies_.find(id);
    if (dependency != dependencies_.end()) {
        for (const auto& required : dependency->second) {
            if (!initializeOne(required, stack)) {
                stack.pop_back();
                states_.insert_or_assign(id, PluginState::Failed);
                errors_.insert_or_assign(id, "dependency is unavailable: " + required);
                return false;
            }
        }
    }
    stack.pop_back();
    std::string error;
    if (!initializeInstance(plugin, &error)) {
        states_.insert_or_assign(id, PluginState::Failed);
        errors_.insert_or_assign(id, error);
        return false;
    }
    states_.insert_or_assign(id, PluginState::Active);
    errors_.erase(id);
    activeOrder_.push_back(id);
    return true;
}

bool GamePluginManager::initializeAll() {
    initialized_ = true;
    std::vector<std::shared_ptr<EngineGamePlugin>> ordered = plugins_;
    const auto phaseOf = [this](const std::shared_ptr<EngineGamePlugin>& plugin) {
        const auto it = phases_.find(plugin->id());
        return it == phases_.end() ? PluginLoadingPhase::Core : it->second;
    };
    std::stable_sort(ordered.begin(), ordered.end(), [&](const auto& a, const auto& b) {
        const auto pa = phaseOf(a), pb = phaseOf(b);
        return pa != pb ? pa < pb : a->id() < b->id();
    });
    bool success = true;
    for (const auto& plugin : ordered) {
        if (phaseOf(plugin) == PluginLoadingPhase::OnDemand) continue;
        std::vector<std::string> stack;
        success = initializeOne(plugin->id(), stack) && success;
    }
    return success;
}

bool GamePluginManager::hasActiveDependents(std::string_view id) const {
    for (const auto& [candidate, dependencies] : dependencies_) {
        const auto state = states_.find(candidate);
        if (state != states_.end() && state->second == PluginState::Active &&
            std::find(dependencies.begin(), dependencies.end(), id) != dependencies.end()) return true;
    }
    return false;
}

void GamePluginManager::shutdownOne(const std::string& id) noexcept {
    const auto plugin = findPlugin(id);
    const auto state = states_.find(id);
    if (!plugin || state == states_.end() || state->second != PluginState::Active) return;
    try { plugin->onShutdown(); } catch (...) {}
    types_.unregisterOwner(id);
    if (buildPipeline_) buildPipeline_->removeStepsByOwner(id);
    states_.insert_or_assign(id, PluginState::Registered);
    activeOrder_.erase(std::remove(activeOrder_.begin(), activeOrder_.end(), id), activeOrder_.end());
}

void GamePluginManager::shutdownAll() noexcept {
    const auto shutdownOrder = activeOrder_;
    for (auto it = shutdownOrder.rbegin(); it != shutdownOrder.rend(); ++it) shutdownOne(*it);
    activeOrder_.clear();
    initialized_ = false;
}

bool GamePluginManager::unregisterPlugin(std::string_view id) {
    if (hasActiveDependents(id)) return false;
    for (const auto& [candidate, dependencies] : dependencies_) {
        if (candidate != id && std::find(dependencies.begin(), dependencies.end(), id) != dependencies.end()) return false;
    }
    const auto oldSize = plugins_.size();
    shutdownOne(std::string(id));
    plugins_.erase(std::remove_if(plugins_.begin(), plugins_.end(), [&](const auto& plugin) {
        return plugin && plugin->id() == id;
    }), plugins_.end());
    dependencies_.erase(std::string(id));
    phases_.erase(std::string(id));
    states_.erase(std::string(id));
    errors_.erase(std::string(id));
    return plugins_.size() != oldSize;
}

bool GamePluginManager::setEnabled(std::string_view id, bool enabled) {
    if (!findPlugin(id)) return false;
    if (!enabled) {
        if (hasActiveDependents(id)) return false;
        shutdownOne(std::string(id));
        states_.insert_or_assign(std::string(id), PluginState::Disabled);
        return true;
    }
    states_.insert_or_assign(std::string(id), PluginState::Registered);
    errors_.erase(std::string(id));
    if (initialized_) {
        std::vector<std::string> stack;
        return initializeOne(std::string(id), stack);
    }
    return true;
}

bool GamePluginManager::hotReload(std::string_view id,
                                  std::shared_ptr<EngineGamePlugin> replacement,
                                  std::string* error) {
    const auto current = findPlugin(id);
    if (!current || !replacement || replacement->id() != id ||
        !states_.contains(std::string(id)) || states_.at(std::string(id)) != PluginState::Active) {
        if (error) *error = "hot reload requires an active plugin and a replacement with the same id";
        return false;
    }
    try {
        current->onHotReloadBegin();
    } catch (const std::exception& exception) {
        if (error) *error = std::string("onHotReloadBegin failed: ") + exception.what();
        return false;
    } catch (...) {
        if (error) *error = "onHotReloadBegin failed with an unknown exception";
        return false;
    }

    // Keep the old shared object alive until replacement initialization has succeeded.
    try { current->onShutdown(); } catch (...) {}
    types_.unregisterOwner(id);
    if (buildPipeline_) buildPipeline_->removeStepsByOwner(id);
    const auto index = static_cast<std::size_t>(std::distance(plugins_.begin(),
        std::find_if(plugins_.begin(), plugins_.end(), [&](const auto& plugin) { return plugin->id() == id; })));
    plugins_[index] = replacement;
    std::string replacementError;
    if (initializeInstance(replacement, &replacementError)) {
        try { replacement->onHotReloadEnd(); } catch (...) {}
        errors_.erase(std::string(id));
        return true;
    }

    // Roll back to the old plugin. Its type metadata, build steps and lifecycle are rebuilt
    // before returning failure, so dependents never observe descriptors owned by a dead module.
    if (buildPipeline_) buildPipeline_->removeStepsByOwner(id);
    plugins_[index] = current;
    std::string rollbackError;
    if (!initializeInstance(current, &rollbackError)) {
        states_.insert_or_assign(std::string(id), PluginState::Failed);
        errors_.insert_or_assign(std::string(id), "replacement failed: " + replacementError +
            "; rollback of previous plugin also failed: " + rollbackError);
        if (error) *error = errors_.at(std::string(id));
        activeOrder_.erase(std::remove(activeOrder_.begin(), activeOrder_.end(), id), activeOrder_.end());
        return false;
    }
    try { current->onHotReloadEnd(); } catch (...) {}
    states_.insert_or_assign(std::string(id), PluginState::Active);
    errors_.insert_or_assign(std::string(id), "replacement failed; previous plugin restored: " + replacementError);
    if (error) *error = errors_.at(std::string(id));
    return false;
}

std::vector<PluginStatus> GamePluginManager::statuses() const {
    std::vector<PluginStatus> result;
    result.reserve(plugins_.size());
    for (const auto& plugin : plugins_) {
        if (!plugin) continue;
        PluginStatus status;
        status.id = plugin->id();
        status.version = plugin->version();
        if (const auto state = states_.find(status.id); state != states_.end()) status.state = state->second;
        if (const auto error = errors_.find(status.id); error != errors_.end()) status.error = error->second;
        result.push_back(std::move(status));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    return result;
}

} // namespace irrcry::plugins
