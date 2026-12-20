#pragma once

#include "core/Types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::core {

// -----------------------------------------------------------------------------
// Unity ScriptableObjects + Prefab Variants + UPM / Addressables / Build Targets
// -----------------------------------------------------------------------------
struct ScriptableObjectField {
    std::string key;
    std::string typeName{"float"};
    std::string value;
};

struct ScriptableObjectAsset {
    std::string assetName;
    std::string classType{"GameConfigSO"};
    std::vector<ScriptableObjectField> fields;
};

struct PrefabVariantOverride {
    std::string variantName;
    std::string basePrefabPath;
    std::unordered_map<std::string, std::string> propertyOverrides;
};

enum class UnityPackageSource : std::uint8_t {
    BuiltInRegistry = 0,
    GitUrl,
    ScopedRegistry,
    AddressablesBundle
};

struct UnityPackageEntry {
    std::string id;
    std::string displayName;
    std::string version;
    std::string sourceUrl;
    UnityPackageSource source{UnityPackageSource::BuiltInRegistry};
    bool installed{true};
};

// -----------------------------------------------------------------------------
// Unity Animator Controller (Sub-State-Machines & AnyState Transitions)
// -----------------------------------------------------------------------------
struct AnimatorTransition {
    std::string fromState; // "*" for AnyState
    std::string toState;
    std::string paramName;
    float threshold{0.1f};
    bool greaterThan{true};
    bool isTrigger{false};
};

struct AnimatorControllerStateMachine {
    std::string controllerName{"Player2D_AC"};
    std::string currentState{"Idle"};
    std::vector<std::string> states{"Idle", "Run", "Jump", "SubState_Combat"};
    std::unordered_map<std::string, float> floatParams;
    std::vector<std::string> pendingTriggers;
    std::vector<AnimatorTransition> transitions;

    void setFloat(const std::string& param, float val) { floatParams[param] = val; }
    void setTrigger(const std::string& trig) { pendingTriggers.push_back(trig); }
    std::string evaluate(float deltaSec);
};

// -----------------------------------------------------------------------------
// Unity Multi-Frame Coroutines (WaitForSeconds / Frame Yield)
// -----------------------------------------------------------------------------
struct CoroutineTask {
    std::string name;
    float remainingWaitSec{0.0f};
    std::function<void()> onResume;
    bool finished{false};
};

class CoroutineScheduler final {
public:
    void startCoroutine(const std::string& name, float delaySec, std::function<void()> callback);
    void step(float deltaSec);
    void clear();
    [[nodiscard]] std::size_t activeCount() const noexcept { return m_tasks.size(); }

private:
    std::vector<CoroutineTask> m_tasks;
};

/**
 * @brief Qt-free registry managing Unity-workflow features:
 *        UPM Packages (Git URL / Scoped Registry), ScriptableObjects,
 *        Prefab Variants, Animator Controllers, Addressables, & Build Targets.
 */
class UnityWorkflowManager final {
public:
    static UnityWorkflowManager& instance();

    // UPM / Addressables / Assembly Definitions
    void addPackage(UnityPackageEntry pkg);
    bool togglePackageInstalled(const std::string& id);
    [[nodiscard]] const std::vector<UnityPackageEntry>& packages() const noexcept { return m_packages; }

    // ScriptableObjects
    void addScriptableObject(ScriptableObjectAsset so);
    ScriptableObjectAsset* findScriptableObject(const std::string& assetName);
    [[nodiscard]] std::vector<ScriptableObjectAsset>& scriptableObjects() noexcept { return m_scriptableObjects; }

    // Prefab Variants
    void registerPrefabVariant(PrefabVariantOverride variant);
    [[nodiscard]] const std::vector<PrefabVariantOverride>& prefabVariants() const noexcept { return m_prefabVariants; }

    // Animator Controllers
    AnimatorControllerStateMachine* findAnimator(const std::string& name);
    [[nodiscard]] std::vector<AnimatorControllerStateMachine>& animators() noexcept { return m_animators; }

    // Build / Platform / UGS Config
    void setActiveBuildTarget(const std::string& target) { m_activeBuildTarget = target; }
    [[nodiscard]] const std::string& activeBuildTarget() const noexcept { return m_activeBuildTarget; }

    CoroutineScheduler& coroutines() noexcept { return m_coroutines; }

private:
    UnityWorkflowManager();
    void populateDefaults();

    std::vector<UnityPackageEntry> m_packages;
    std::vector<ScriptableObjectAsset> m_scriptableObjects;
    std::vector<PrefabVariantOverride> m_prefabVariants;
    std::vector<AnimatorControllerStateMachine> m_animators;
    std::vector<std::string> m_asmdefModules;
    std::string m_activeBuildTarget{"Windows x64 (Standalone)"};
    CoroutineScheduler m_coroutines;
};

} // namespace irrcry::core
