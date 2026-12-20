#pragma once
#include "core/Types.h"
#include "events/EventBus.h"
#include "scripting/ScriptBindingRegistry.h"
#include "streaming/cssp/ChronoStrideScheduler.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::scripting {

/**
 * Rev. 11 CSSP-driven script ticking. Entities with a ScriptComponent are registered
 * in a ChronoStrideScheduler with their stride hint (1/2/4/8; 0 = automatic); each
 * frame only the due entities receive OnTick, stride-1 entities additionally
 * receive OnFixedTick. Collisions and EventBus triggers promote participants to
 * stride 1 immediately.
 *
 * Script execution itself happens through the injected backends (native
 * GameScripts module and/or the Lua runtime); this scheduler owns the pacing only.
 */
class ScriptTickScheduler final {
public:
    /** Backend instance operations; wired to NativeScriptRuntime / LuaRuntime. */
    struct BackendDispatchers final {
        std::function<std::uint64_t(const assetfmt::Guid&, const ScriptComponentData&,
                                    std::uint64_t entityId, std::string*)> create;
        std::function<void(std::uint64_t instance, LifecycleHook, const ScriptContext&)> lifecycle;
        std::function<void(std::uint64_t instance)> destroy;
    };

    /**
     * Publish this event (payload: u64 entityId) on the EventBus to promote a
     * script entity to stride 1 — the "EventBus trigger" promotion path.
     */
    static constexpr events::EventId kPromoteEventId = [] {
        return events::hashEvent("irrcry.script.promote");
    }();

    /** Events emitted by scripts via ctx:emit_event appear on the bus under this id. */
    static constexpr events::EventId kScriptEventId = [] {
        return events::hashEvent("irrcry.script.event");
    }();

    ScriptTickScheduler(ScriptBindingRegistry& registry, streaming::cssp::ChronoStrideScheduler& cssp,
                        events::EventBus* eventBus = nullptr);
    ~ScriptTickScheduler();
    ScriptTickScheduler(const ScriptTickScheduler&) = delete;
    ScriptTickScheduler& operator=(const ScriptTickScheduler&) = delete;

    void setBackend(ScriptBackend backend, BackendDispatchers dispatchers);
    void setCameraPosition(const core::Vec3& camera) noexcept;

    /** Creates the script instance and registers the entity with its stride hint. */
    bool attachEntity(core::EntityId entity, const core::Vec3& position, ScriptComponentData data,
                      std::string* error = nullptr);
    bool detachEntity(core::EntityId entity) noexcept;
    void setEntityPosition(core::EntityId entity, const core::Vec3& position) noexcept;
    [[nodiscard]] bool isAttached(core::EntityId entity) const noexcept;
    [[nodiscard]] std::size_t attachedCount() const noexcept;
    /** The script instance handle of an attached entity (0 when none). */
    [[nodiscard]] std::uint64_t instanceHandle(core::EntityId entity) const noexcept;

    struct FrameResult final {
        std::uint64_t frame{};
        std::size_t ticked{};
        std::size_t fixedTicked{};
        std::size_t promoted{};
        std::size_t collisions{};
    };
    /** Collects due entities from CSSP and dispatches OnTick / OnFixedTick. */
    FrameResult tickFrame(std::uint64_t frame, double deltaSeconds);

    /** Collision notification: promotes both participants and delivers OnCollisionEnter. */
    void notifyCollision(core::EntityId a, core::EntityId b);
    /** Immediate promotion to stride 1 (also used for EventBus triggers). */
    bool promoteEntity(core::EntityId entity, std::string_view reason);

private:
    struct EntityIdHash final {
        std::size_t operator()(core::EntityId id) const noexcept {
            return std::hash<std::uint64_t>{}(id.value);
        }
    };
    struct Attached final {
        ScriptComponentData data;
        std::uint64_t instance{};
        bool initialized{};
    };

    void dispatchHook(const Attached& attached, LifecycleHook hook, const ScriptContext& context);
    void onPromoteEvent(events::EventView& view);
    static void hostEmitTrampoline(void* user, const char* eventName, std::uint64_t entityValue);

    ScriptBindingRegistry& registry_;
    streaming::cssp::ChronoStrideScheduler& cssp_;
    events::EventBus* eventBus_;
    events::EventBus::Token promoteToken_{0};
    std::array<BackendDispatchers, 2> backends_{}; // indexed by ScriptBackend
    std::unordered_map<core::EntityId, Attached, EntityIdHash> attached_;
    std::vector<std::uint64_t> dueScratch_;
    core::Vec3 camera_;
    ScriptContext baseContext_{};
    std::uint64_t frameCounter_{};
};

} // namespace irrcry::scripting
