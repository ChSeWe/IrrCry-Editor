#include "events/LevelEventRuntime.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace irrcry::events {
namespace {
bool triggerMatches(EventTrigger t, std::string_view name) {
    switch (t) {
    case EventTrigger::Auto: return name == "Auto";
    case EventTrigger::Interact: return name == "Interact";
    case EventTrigger::EnterArea: return name == "EnterArea";
    case EventTrigger::ExitArea: return name == "ExitArea";
    case EventTrigger::Collision: return name == "Collision";
    case EventTrigger::Animation: return name == "Animation";
    case EventTrigger::Signal: return name == "Signal";
    case EventTrigger::Parallel: return name == "Parallel";
    }
    return false;
}
}

LevelEventRuntime::LevelEventRuntime(EventHost host) : m_host(std::move(host)) {}
void LevelEventRuntime::setEvents(const std::vector<LevelEvent>& events) {
    // Instances retain pointers into page vectors. Stop them before replacing the document.
    stopAll();
    m_events = events;
}
const LevelEvent* LevelEventRuntime::findEvent(std::uint64_t id) const noexcept {
    const auto it = std::find_if(m_events.begin(), m_events.end(), [id](const LevelEvent& e) { return e.id == id; });
    return it == m_events.end() ? nullptr : &*it;
}
bool LevelEventRuntime::condition(const EventCommandData& cmd, std::uint64_t) const {
    const std::string key = cmd.name.empty() ? cmd.target : cmd.name;
    const double n = m_host.getNumber ? m_host.getNumber(key) : 0.0;
    const bool b = m_host.getBoolean ? m_host.getBoolean(key) : false;
    // Branch uses text as an optional operator: true/false, !=, >, >=, <, <=.
    if (cmd.text == "false" || cmd.text == "IsFalse") return !b;
    if (cmd.text == "true" || cmd.text == "IsTrue" || cmd.text.empty()) return b;
    if (cmd.text == "!=") return std::abs(n - cmd.value) >= 1e-6;
    if (cmd.text == ">") return n > cmd.value;
    if (cmd.text == ">=") return n >= cmd.value;
    if (cmd.text == "<") return n < cmd.value;
    if (cmd.text == "<=") return n <= cmd.value;
    return std::abs(n - cmd.value) < 1e-6;
}
bool LevelEventRuntime::startEvent(const LevelEvent& event, std::uint64_t entityId,
                                   std::string_view payload, std::vector<std::uint64_t> stack) {
    if (!event.enabled || stack.size() >= 16 ||
        std::find(stack.begin(), stack.end(), event.id) != stack.end()) return false;
    EventContext ctx;
    ctx.entityId = entityId;
    ctx.variableExists = [this](std::string_view k) { return m_host.variableExists && m_host.variableExists(k); };
    ctx.number = [this](std::string_view k) { return m_host.getNumber ? m_host.getNumber(k) : 0.0; };
    ctx.boolean = [this](std::string_view k) { return m_host.getBoolean ? m_host.getBoolean(k) : false; };
    ctx.string = [this](std::string_view k) { return m_host.getString ? m_host.getString(k) : std::string{}; };
    ctx.vector3 = [this](std::string_view k) { return m_host.getVector3 ? m_host.getVector3(k) : std::optional<core::Vec3>{}; };
    ctx.objectExists = [this](std::uint64_t id) { return m_host.objectExists && m_host.objectExists(id); };
    ctx.objectName = [this](std::uint64_t id) { return m_host.objectName ? m_host.objectName(id) : std::string{}; };
    ctx.flowGraphPoint = [this](std::uint64_t id) -> std::optional<bool> {
        if (m_host.flowGraphPoint) return m_host.flowGraphPoint(id);
        bool available = false;
        const bool value = readFlowGraphConditionPoint(id, &available);
        return available ? std::optional<bool>{value} : std::nullopt;
    };
    const auto* page = LevelEventSystem::selectPage(event, ctx);
    if (!page) return false;
    stack.push_back(event.id);
    m_active.push_back({event.id, entityId, page, 0, 0.0, std::string(payload), std::move(stack), page->parallel || page->autorun || event.trigger == EventTrigger::Parallel});
    ++m_stats.started;
    return true;
}
std::size_t LevelEventRuntime::trigger(std::string_view triggerName, std::uint64_t entityId,
                                       std::string_view payload) {
    std::size_t count = 0;
    for (const auto& event : m_events) {
        if (!triggerMatches(event.trigger, triggerName)) continue;
        if (event.entityId != 0 && entityId != 0 && event.entityId != entityId) continue;
        if (startEvent(event, entityId ? entityId : event.entityId, payload)) ++count;
    }
    return count;
}
bool LevelEventRuntime::execute(Instance& instance, const EventCommandData& cmd) {
    switch (cmd.type) {
    case EventCommand::Wait:
        instance.waitRemaining = std::max(0.0, cmd.value);
        return true;
    case EventCommand::SetVariable: {
        const auto key = cmd.name.empty() ? cmd.target : cmd.name;
        if ((cmd.text == "true" || cmd.text == "false") && m_host.setBoolean) {
            m_host.setBoolean(key, cmd.text == "true"); return true;
        }
        if (!cmd.text.empty() && m_host.setString) { m_host.setString(key, cmd.text); return true; }
        if (m_host.setNumber) { m_host.setNumber(key, cmd.value); return true; }
        return false;
    }
    case EventCommand::Branch:
        if (!condition(cmd, instance.entityId)) instance.pc = std::min(instance.pc + 1, instance.page->commands.size());
        return true;
    case EventCommand::EmitSignal:
        if (m_host.emitSignal) { m_host.emitSignal(cmd.text.empty() ? cmd.name : cmd.text, instance.entityId, instance.payload); return true; }
        return false;
    case EventCommand::Message:
        if (m_host.showMessage) { m_host.showMessage(cmd.text); return true; }
        return false;
    case EventCommand::CallEvent: {
        std::uint64_t id = static_cast<std::uint64_t>(std::max(0.0, cmd.value));
        const auto& idText = cmd.target.empty() ? cmd.name : cmd.target;
        if (!idText.empty()) { try { id = std::stoull(idText); } catch (...) { return false; } }
        const auto* target = findEvent(id);
        return target && startEvent(*target, instance.entityId, instance.payload, instance.callStack);
    }
    default:
        return m_host.execute ? m_host.execute(cmd, instance.entityId) : false;
    }
}
void LevelEventRuntime::tick(double deltaSeconds, std::size_t commandBudget) {
    const double dt = std::isfinite(deltaSeconds) ? std::clamp(deltaSeconds, 0.0, 10.0) : 0.0;
    std::size_t budget = commandBudget;
    for (std::size_t i = 0; i < m_active.size() && budget > 0;) {
        auto& instance = m_active[i];
        if (instance.waitRemaining > 0.0) {
            instance.waitRemaining = std::max(0.0, instance.waitRemaining - dt);
            if (instance.waitRemaining > 0.0) { ++i; continue; }
        }
        if (!instance.page || instance.pc >= instance.page->commands.size()) {
            if (instance.parallel && instance.page && !instance.page->commands.empty()) {
                instance.pc = 0;
                ++i;
                continue;
            }
            m_active.erase(m_active.begin() + static_cast<std::ptrdiff_t>(i));
            ++m_stats.completed;
            continue;
        }
        const auto& command = instance.page->commands[instance.pc++];
        --budget;
        ++m_stats.commandsExecuted;
        if (!execute(instance, command)) ++m_stats.commandsFailed;
        if (instance.waitRemaining > 0.0 || instance.parallel) ++i;
        // Parallel events yield after one command per frame; regular events continue
        // until Wait/end/budget, allowing short command lists to execute immediately.
    }
    if (!m_active.empty() && budget == 0) ++m_stats.budgetYielded;
}
void LevelEventRuntime::stopAll() noexcept { m_active.clear(); }
} // namespace irrcry::events
