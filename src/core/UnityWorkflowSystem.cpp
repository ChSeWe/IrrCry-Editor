#include "core/UnityWorkflowSystem.h"

#include <algorithm>

namespace irrcry::core {

std::string AnimatorControllerStateMachine::evaluate(float /*deltaSec*/) {
    auto evalCond = [&](const AnimatorTransition& t) -> bool {
        if (t.isTrigger) {
            auto it = std::find(pendingTriggers.begin(), pendingTriggers.end(), t.paramName);
            if (it != pendingTriggers.end()) {
                pendingTriggers.erase(it);
                return true;
            }
            return false;
        }
        const float v = floatParams.contains(t.paramName) ? floatParams.at(t.paramName) : 0.0f;
        return t.greaterThan ? (v > t.threshold) : (v <= t.threshold);
    };

    // AnyState transitions take priority
    for (const auto& t : transitions) {
        if (t.fromState == "*" && t.toState != currentState && evalCond(t)) {
            currentState = t.toState;
            return currentState;
        }
    }

    for (const auto& t : transitions) {
        if (t.fromState == currentState && evalCond(t)) {
            currentState = t.toState;
            return currentState;
        }
    }

    return currentState;
}

void CoroutineScheduler::startCoroutine(const std::string& name, float delaySec, std::function<void()> callback) {
    m_tasks.push_back(CoroutineTask{name, std::max(0.0f, delaySec), std::move(callback), false});
}

void CoroutineScheduler::step(float deltaSec) {
    for (auto& task : m_tasks) {
        if (task.finished) continue;
        task.remainingWaitSec -= deltaSec;
        if (task.remainingWaitSec <= 0.0f) {
            task.finished = true;
            if (task.onResume) {
                task.onResume();
            }
        }
    }
    std::erase_if(m_tasks, [](const CoroutineTask& t) { return t.finished; });
}

void CoroutineScheduler::clear() {
    m_tasks.clear();
}

UnityWorkflowManager& UnityWorkflowManager::instance() {
    static UnityWorkflowManager s_instance;
    return s_instance;
}

UnityWorkflowManager::UnityWorkflowManager() {
    populateDefaults();
}

void UnityWorkflowManager::populateDefaults() {
    m_packages = {
        {"com.unity.2d.pixel-perfect", "2D Pixel Perfect Camera", "5.0.3", "registry.irrcry.local/2d", UnityPackageSource::BuiltInRegistry, true},
        {"com.unity.2d.animation", "2D Sprite Skinning & IK", "9.1.0", "registry.irrcry.local/2d-anim", UnityPackageSource::ScopedRegistry, true},
        {"com.unity.cinemachine", "Cinemachine Virtual Cameras 2D/3D", "3.1.2", "https://github.com/unity/cinemachine.git", UnityPackageSource::GitUrl, true},
        {"com.unity.addressables", "Addressable Asset System", "1.21.19", "remote://cdn.irrcry.local/bundles", UnityPackageSource::AddressablesBundle, true},
        {"com.unity.burst.jobs", "DOTS / Job System & Burst Profile", "1.8.12", "registry.irrcry.local/dots", UnityPackageSource::BuiltInRegistry, false}
    };

    m_scriptableObjects = {
        {
            "Player2DMovementConfig",
            "PlatformerSettingsSO",
            {
                {"MoveSpeedPx", "float", "240.0"},
                {"JumpVelocityPx", "float", "-440.0"},
                {"PixelPerfectPPU", "int", "32"},
                {"EnableCoyoteTime", "bool", "true"}
            }
        },
        {
            "RenderPipeline2DProfile",
            "URP2DRenderAsset",
            {
                {"PipelineMode", "string", "URP-2D-Renderer"},
                {"AmbientLight2D", "float", "0.35"},
                {"MaxDynamicLights2D", "int", "16"}
            }
        }
    };

    m_prefabVariants = {
        {
            "EnemyGuard_FastVariant",
            "assets/prefabs/EnemyGuard.tscn",
            {{"speed", "320.0"}, {"tint", "255,95,95,255"}}
        }
    };

    AnimatorControllerStateMachine defaultAc;
    defaultAc.controllerName = "Player2D_AC";
    defaultAc.currentState = "Idle";
    defaultAc.states = {"Idle", "Run", "Jump", "SubState_Combat"};
    defaultAc.floatParams["Speed"] = 0.0f;
    defaultAc.transitions = {
        {"Idle", "Run", "Speed", 5.0f, true, false},
        {"Run", "Idle", "Speed", 5.0f, false, false},
        {"*", "Jump", "JumpTrigger", 0.0f, true, true},
        {"Jump", "Idle", "OnGround", 0.5f, true, false}
    };
    m_animators.push_back(std::move(defaultAc));
}

void UnityWorkflowManager::addPackage(UnityPackageEntry pkg) {
    m_packages.push_back(std::move(pkg));
}

bool UnityWorkflowManager::togglePackageInstalled(const std::string& id) {
    for (auto& p : m_packages) {
        if (p.id == id) {
            p.installed = !p.installed;
            return true;
        }
    }
    return false;
}

void UnityWorkflowManager::addScriptableObject(ScriptableObjectAsset so) {
    m_scriptableObjects.push_back(std::move(so));
}

ScriptableObjectAsset* UnityWorkflowManager::findScriptableObject(const std::string& assetName) {
    for (auto& s : m_scriptableObjects) {
        if (s.assetName == assetName) return &s;
    }
    return nullptr;
}

void UnityWorkflowManager::registerPrefabVariant(PrefabVariantOverride variant) {
    m_prefabVariants.push_back(std::move(variant));
}

AnimatorControllerStateMachine* UnityWorkflowManager::findAnimator(const std::string& name) {
    for (auto& ac : m_animators) {
        if (ac.controllerName == name) return &ac;
    }
    return nullptr;
}

} // namespace irrcry::core
