#include "scripting/ScriptTickScheduler.h"

#include <cstring>

namespace irrcry::scripting {
namespace {
struct PromotePayload final {
    std::uint64_t entityId{};
};
static_assert(std::is_trivially_copyable_v<PromotePayload>);
static_assert(sizeof(PromotePayload) <= events::EventBus::PayloadBytes);

struct ScriptEventPayload final {
    std::uint64_t entityId{};
    std::uint64_t eventNameHash{};
};
static_assert(std::is_trivially_copyable_v<ScriptEventPayload>);
static_assert(sizeof(ScriptEventPayload) <= events::EventBus::PayloadBytes);

std::uint64_t readU64(std::span<const std::byte> payload, std::size_t offset) {
    if (offset + 8 > payload.size()) return 0;
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(payload[offset + i])) << (i * 8);
    return value;
}

} // namespace

ScriptTickScheduler::ScriptTickScheduler(ScriptBindingRegistry& registry,
                                         streaming::cssp::ChronoStrideScheduler& cssp,
                                         events::EventBus* eventBus)
    : registry_(registry), cssp_(cssp), eventBus_(eventBus) {
    baseContext_.registry = &registry_;
    baseContext_.hostUser = this;
    baseContext_.hostEmitEvent = &ScriptTickScheduler::hostEmitTrampoline;
    if (eventBus_ != nullptr) {
        promoteToken_ = eventBus_->subscribe(kPromoteEventId, [this](events::EventView& view) {
            onPromoteEvent(view);
        });
    }
}

ScriptTickScheduler::~ScriptTickScheduler() {
    if (eventBus_ != nullptr && promoteToken_ != 0) (void)eventBus_->unsubscribe(promoteToken_);
    for (auto& [entity, attached] : attached_) {
        auto& dispatchers = backends_[static_cast<std::size_t>(attached.data.backend)];
        if (attached.instance != 0 && dispatchers.destroy) dispatchers.destroy(attached.instance);
    }
}

void ScriptTickScheduler::setBackend(ScriptBackend backend, BackendDispatchers dispatchers) {
    backends_[static_cast<std::size_t>(backend)] = std::move(dispatchers);
}

void ScriptTickScheduler::setCameraPosition(const core::Vec3& camera) noexcept {
    camera_ = camera;
}

bool ScriptTickScheduler::attachEntity(core::EntityId entity, const core::Vec3& position,
                                       ScriptComponentData data, std::string* error) {
    if (!entity.isValid() || data.classGuid.isZero()) {
        if (error) *error = "attachEntity requires a valid entity and a script class GUID";
        return false;
    }
    if (attached_.find(entity) != attached_.end()) {
        if (error) *error = "entity already has an attached script";
        return false;
    }
    if (!applyClassDefaults(registry_, data.classGuid, data, error)) return false;
    auto& dispatchers = backends_[static_cast<std::size_t>(data.backend)];
    if (!dispatchers.create || !dispatchers.lifecycle) {
        if (error) *error = std::string(toString(data.backend)) + " script backend is not wired";
        return false;
    }
    const auto instance = dispatchers.create(data.classGuid, data, entity.value, error);
    if (instance == 0) return false;

    streaming::cssp::EntityDesc desc;
    desc.id = entity.value;
    desc.position = {position.x, position.y, position.z};
    desc.importance = data.strideHint == 1 ? streaming::cssp::Importance::CriticalPhysics
                                           : streaming::cssp::Importance::Ambient;
    desc.visible = true;
    desc.forcedStride = data.strideHint;
    (void)cssp_.upsert(desc, {camera_.x, camera_.y, camera_.z}, frameCounter_);

    Attached attached;
    attached.data = std::move(data);
    attached.instance = instance;
    attached_[entity] = std::move(attached);
    return true;
}

bool ScriptTickScheduler::detachEntity(core::EntityId entity) noexcept {
    const auto it = attached_.find(entity);
    if (it == attached_.end()) return false;
    auto& dispatchers = backends_[static_cast<std::size_t>(it->second.data.backend)];
    if (it->second.instance != 0) {
        if (dispatchers.lifecycle) {
            ScriptContext context = baseContext_;
            context.self = entity;
            dispatchers.lifecycle(it->second.instance, LifecycleHook::OnDestroy, context);
        }
        if (dispatchers.destroy) dispatchers.destroy(it->second.instance);
    }
    attached_.erase(it);
    (void)cssp_.remove(entity.value);
    return true;
}

void ScriptTickScheduler::setEntityPosition(core::EntityId entity, const core::Vec3& position) noexcept {
    (void)cssp_.updatePosition(entity.value, {position.x, position.y, position.z},
                              {camera_.x, camera_.y, camera_.z}, frameCounter_);
}

bool ScriptTickScheduler::isAttached(core::EntityId entity) const noexcept {
    return attached_.find(entity) != attached_.end();
}

std::size_t ScriptTickScheduler::attachedCount() const noexcept {
    return attached_.size();
}

std::uint64_t ScriptTickScheduler::instanceHandle(core::EntityId entity) const noexcept {
    const auto it = attached_.find(entity);
    return it == attached_.end() ? 0 : it->second.instance;
}

void ScriptTickScheduler::dispatchHook(const Attached& attached, LifecycleHook hook,
                                       const ScriptContext& context) {
    auto& dispatchers = backends_[static_cast<std::size_t>(attached.data.backend)];
    if (attached.instance != 0 && dispatchers.lifecycle)
        dispatchers.lifecycle(attached.instance, hook, context);
}

ScriptTickScheduler::FrameResult ScriptTickScheduler::tickFrame(std::uint64_t frame, double deltaSeconds) {
    FrameResult result;
    result.frame = frame;
    frameCounter_ = frame;
    dueScratch_.clear();
    cssp_.collectDue(frame, dueScratch_);
    for (const auto due : dueScratch_) {
        const auto it = attached_.find(core::EntityId{due});
        if (it == attached_.end()) continue;
        ScriptContext context = baseContext_;
        context.self = core::EntityId{due};
        context.deltaSeconds = deltaSeconds;
        if (!it->second.initialized) {
            dispatchHook(it->second, LifecycleHook::OnInit, context);
            it->second.initialized = true;
        }
        dispatchHook(it->second, LifecycleHook::OnTick, context);
        ++result.ticked;
        // Fixed-rate scripts run every frame on stride-1 entities.
        const auto* schedule = cssp_.find(due);
        if (schedule != nullptr && schedule->stride == 1) {
            dispatchHook(it->second, LifecycleHook::OnFixedTick, context);
            ++result.fixedTicked;
        }
    }
    return result;
}

void ScriptTickScheduler::notifyCollision(core::EntityId a, core::EntityId b) {
    ScriptContext context = baseContext_;
    context.other = b;
    if (const auto it = attached_.find(a); it != attached_.end()) {
        context.self = a;
        dispatchHook(it->second, LifecycleHook::OnCollisionEnter, context);
    }
    context.other = a;
    if (const auto it = attached_.find(b); it != attached_.end()) {
        context.self = b;
        dispatchHook(it->second, LifecycleHook::OnCollisionEnter, context);
    }
    (void)cssp_.promote(a.value, frameCounter_, "collision contact");
    (void)cssp_.promote(b.value, frameCounter_, "collision contact");
}

bool ScriptTickScheduler::promoteEntity(core::EntityId entity, std::string_view reason) {
    if (!entity.isValid()) return false;
    return cssp_.promote(entity.value, frameCounter_, std::string(reason));
}

void ScriptTickScheduler::onPromoteEvent(events::EventView& view) {
    const auto entityId = readU64(view.payload, 0);
    if (entityId == 0) return;
    (void)promoteEntity(core::EntityId{entityId}, "eventbus trigger");
}

void ScriptTickScheduler::hostEmitTrampoline(void* user, const char* eventName, std::uint64_t entityValue) {
    if (user == nullptr) return;
    auto* self = static_cast<ScriptTickScheduler*>(user);
    if (self->eventBus_ == nullptr) return;
    // Script events surface on the bus with the event-name hash plus origin entity.
    if (std::strcmp(eventName, "lua.print") == 0) return; // sandbox routing, not a game event
    ScriptEventPayload payload{entityValue, events::hashEvent(eventName)};
    self->eventBus_->publishImmediate(kScriptEventId, payload);
}

} // namespace irrcry::scripting
