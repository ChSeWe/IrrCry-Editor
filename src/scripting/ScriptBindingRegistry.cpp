#include "scripting/ScriptBindingRegistry.h"
#include "core/Json.h"

#include <algorithm>
#include <charconv>
#include <mutex>

namespace irrcry::scripting {
namespace {
bool validIdentifier(std::string_view name, std::size_t maxLength) noexcept {
    if (name.empty() || name.size() > maxLength) return false;
    const auto head = static_cast<unsigned char>(name.front());
    const bool headOk = (head >= 'a' && head <= 'z') || (head >= 'A' && head <= 'Z') || head == '_';
    if (!headOk) return false;
    for (char c : name) {
        const auto b = static_cast<unsigned char>(c);
        const bool ok = (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9') || b == '_';
        if (!ok) return false;
    }
    return true;
}

bool isReservedGeneratedMember(std::string_view name) noexcept {
    constexpr std::string_view reserved[] = {
        "on_init", "on_tick", "on_fixed_tick", "on_collision_enter", "on_destroy",
        "registerClass", "scriptClassEntry", "invokeCustomFunction"
    };
    for (const auto candidate : reserved) if (name == candidate) return true;
    return false;
}

std::optional<double> parseNumber(const core::json::Value* node) {
    if (node == nullptr || !node->isNumber()) return std::nullopt;
    return node->number();
}
std::optional<std::vector<float>> parseFloatArray(const core::json::Value* node, std::size_t expected) {
    if (node == nullptr || !node->isArray() || node->array().size() != expected) return std::nullopt;
    std::vector<float> out;
    out.reserve(expected);
    for (const auto& item : node->array()) {
        if (!item.isNumber()) return std::nullopt;
        out.push_back(static_cast<float>(item.number()));
    }
    return out;
}
} // namespace

const char* toString(ScriptPropertyType type) noexcept {
    switch (type) {
        case ScriptPropertyType::Float: return "float";
        case ScriptPropertyType::Int: return "int";
        case ScriptPropertyType::Bool: return "bool";
        case ScriptPropertyType::Vec2: return "vec2";
        case ScriptPropertyType::Vec3: return "vec3";
        case ScriptPropertyType::EntityGuid: return "EntityGuid";
        case ScriptPropertyType::AssetGuid: return "AssetGuid";
    }
    return "float";
}

std::optional<ScriptPropertyType> parsePropertyType(std::string_view text) noexcept {
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(ScriptPropertyType::AssetGuid); ++i) {
        const auto type = static_cast<ScriptPropertyType>(i);
        if (text == toString(type)) return type;
    }
    return std::nullopt;
}

const char* toString(ScriptBackend backend) noexcept {
    return backend == ScriptBackend::NativeCpp ? "cpp" : "lua";
}

const char* toString(ScriptClassBase base) noexcept {
    switch (base) {
        case ScriptClassBase::EntityBehaviour: return "EntityBehaviour";
        case ScriptClassBase::Component: return "Component";
        case ScriptClassBase::StateMachine: return "StateMachine";
        case ScriptClassBase::PureObject: return "PureObject";
    }
    return "EntityBehaviour";
}

std::optional<ScriptClassBase> parseClassBase(std::string_view text) noexcept {
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(ScriptClassBase::PureObject); ++i) {
        const auto base = static_cast<ScriptClassBase>(i);
        if (text == toString(base)) return base;
    }
    return std::nullopt;
}

const char* toString(LifecycleHook hook) noexcept {
    switch (hook) {
        case LifecycleHook::OnInit: return "OnInit";
        case LifecycleHook::OnTick: return "OnTick";
        case LifecycleHook::OnFixedTick: return "OnFixedTick";
        case LifecycleHook::OnCollisionEnter: return "OnCollisionEnter";
        case LifecycleHook::OnDestroy: return "OnDestroy";
    }
    return "OnInit";
}

std::size_t lifecycleHookCount() noexcept {
    return 5;
}

bool ScriptBindingRegistry::isValidClassName(std::string_view name) noexcept {
    return validIdentifier(name, 64);
}

bool ScriptBindingRegistry::isValidFieldName(std::string_view name) noexcept {
    return validIdentifier(name, 64);
}

std::string ScriptBindingRegistry::fieldSignature(const ScriptField& field) {
    return field.name + '\t' + std::to_string(static_cast<unsigned>(field.type));
}

bool ScriptBindingRegistry::registerClass(ScriptClassDefinition definition, std::string* error) {
    if (!isValidClassName(definition.name)) {
        if (error) *error = "script class name is not a valid identifier: '" + definition.name + "'";
        return false;
    }
    if (definition.classGuid.isZero()) {
        if (error) *error = "script class " + definition.name + " has no class GUID";
        return false;
    }
    for (std::size_t i = 0; i < definition.serializeFields.size(); ++i) {
        const auto& field = definition.serializeFields[i];
        if (!isValidFieldName(field.name) || isReservedGeneratedMember(field.name)) {
            if (error) *error = "script field name '" + field.name + "' is not a valid generated member identifier";
            return false;
        }
        if (field.defaultValue.type != field.type) {
            if (error) *error = "script field '" + field.name + "' has a default value type that does not match its declaration";
            return false;
        }
        for (std::size_t j = i + 1; j < definition.serializeFields.size(); ++j) {
            if (field.name == definition.serializeFields[j].name) {
                if (error) *error = "duplicate SerializeField '" + field.name + "' in class " + definition.name;
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < definition.customFunctions.size(); ++i) {
        const auto& function = definition.customFunctions[i];
        if (!isValidFieldName(function.name) || isReservedGeneratedMember(function.name)) {
            if (error) *error = "custom function name '" + function.name + "' is not a valid generated member identifier";
            return false;
        }
        if (function.parameterTypes.size() > 32) {
            if (error) *error = "custom function '" + function.name + "' exceeds the 32-parameter limit";
            return false;
        }
        for (const auto& field : definition.serializeFields) {
            if (field.name == function.name) {
                if (error) *error = "custom function '" + function.name + "' conflicts with SerializeField";
                return false;
            }
        }
        for (std::size_t j = i + 1; j < definition.customFunctions.size(); ++j) {
            if (function.name == definition.customFunctions[j].name) {
                if (error) *error = "duplicate custom function '" + function.name + "' in class " + definition.name;
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < definition.events.size(); ++i) {
        const auto& event = definition.events[i];
        if (!isValidFieldName(event.name)) {
            if (error) *error = "script event name '" + event.name + "' is not a valid identifier";
            return false;
        }
        for (std::size_t j = i + 1; j < definition.events.size(); ++j) {
            if (event.name == definition.events[j].name) {
                if (error) *error = "duplicate script event '" + event.name + "' in class " + definition.name;
                return false;
            }
        }
    }
    auto entry = std::make_shared<ScriptClassDefinition>(std::move(definition));
    std::unique_lock lock(mutex_);
    // The same GUID re-registers (hot reload of a class definition); a different class
    // claiming an existing name, or an existing GUID renamed, is a conflict.
    if (const auto existing = byGuid_.find(entry->classGuid); existing != byGuid_.end()) {
        if (existing->second->name != entry->name) {
            if (error) *error = "class GUID already registered as '" + existing->second->name + "'";
            return false;
        }
    }
    if (const auto existing = byName_.find(entry->name); existing != byName_.end()) {
        if (!(existing->second->classGuid == entry->classGuid)) {
            if (error) *error = "class name '" + entry->name + "' is already registered with a different GUID";
            return false;
        }
    }
    // Cycle check: walking from the declared parent must not reach this class. The
    // class being registered is not in the map yet, so compare by GUID inside the walk.
    if (!entry->parentClassGuid.isZero()) {
        assetfmt::Guid walk = entry->parentClassGuid;
        std::size_t hops = 0;
        const std::size_t maxHops = byGuid_.size() + 1;
        while (!walk.isZero() && hops <= maxHops) {
            if (walk == entry->classGuid) {
                if (error) *error = "script class inheritance cycle involving '" + entry->name + "'";
                return false;
            }
            const auto parent = byGuid_.find(walk);
            if (parent == byGuid_.end()) break; // forward reference to an unregistered class
            walk = parent->second->parentClassGuid;
            ++hops;
        }
    }
    byName_.erase(entry->name);
    byGuid_[entry->classGuid] = entry;
    byName_[entry->name] = entry;
    return true;
}

std::shared_ptr<const ScriptClassDefinition> ScriptBindingRegistry::find(const assetfmt::Guid& classGuid) const noexcept {
    std::shared_lock lock(mutex_);
    const auto it = byGuid_.find(classGuid);
    return it == byGuid_.end() ? nullptr : it->second;
}

std::shared_ptr<const ScriptClassDefinition> ScriptBindingRegistry::findByName(std::string_view name) const noexcept {
    std::shared_lock lock(mutex_);
    const auto it = byName_.find(std::string(name));
    return it == byName_.end() ? nullptr : it->second;
}

std::vector<std::shared_ptr<const ScriptClassDefinition>>
ScriptBindingRegistry::baseChain(const assetfmt::Guid& classGuid) const {
    std::vector<std::shared_ptr<const ScriptClassDefinition>> chain;
    std::shared_lock lock(mutex_);
    assetfmt::Guid walk = classGuid;
    while (!walk.isZero()) {
        const auto it = byGuid_.find(walk);
        if (it == byGuid_.end()) break;
        for (const auto& existing : chain) {
            if (existing->classGuid == walk) return chain; // defensive: corrupt cycle
        }
        chain.push_back(it->second);
        walk = it->second->parentClassGuid;
    }
    return chain;
}

std::optional<ScriptField> ScriptBindingRegistry::findField(const ScriptClassDefinition& definition,
                                                            std::string_view fieldName) const {
    // Walk own fields, then user-class parents; the nearest class shadows outer ones.
    std::vector<std::shared_ptr<const ScriptClassDefinition>> chain;
    {
        std::shared_lock lock(mutex_);
        assetfmt::Guid walk = definition.classGuid;
        while (!walk.isZero()) {
            const auto it = byGuid_.find(walk);
            if (it == byGuid_.end()) break;
            chain.push_back(it->second);
            walk = it->second->parentClassGuid;
        }
    }
    for (const auto& klass : chain) {
        for (const auto& field : klass->serializeFields) {
            if (field.name == fieldName) return field;
        }
    }
    return std::nullopt;
}

std::size_t ScriptBindingRegistry::size() const noexcept {
    std::shared_lock lock(mutex_);
    return byGuid_.size();
}

void ScriptBindingRegistry::clear() noexcept {
    std::unique_lock lock(mutex_);
    byGuid_.clear();
    byName_.clear();
}

std::string serializeValue(const ScriptValue& value) {
    using core::json::Value;
    switch (value.type) {
        case ScriptPropertyType::Float:
            return core::json::dump(Value(static_cast<double>(value.floatValue)));
        case ScriptPropertyType::Int:
            return core::json::dump(Value(static_cast<double>(value.intValue)));
        case ScriptPropertyType::Bool:
            return core::json::dump(Value(value.boolValue));
        case ScriptPropertyType::Vec2: {
            Value::Array array;
            array.emplace_back(static_cast<double>(value.vec2Value.x));
            array.emplace_back(static_cast<double>(value.vec2Value.y));
            return core::json::dump(Value(std::move(array)));
        }
        case ScriptPropertyType::Vec3: {
            Value::Array array;
            array.emplace_back(static_cast<double>(value.vec3Value.x));
            array.emplace_back(static_cast<double>(value.vec3Value.y));
            array.emplace_back(static_cast<double>(value.vec3Value.z));
            return core::json::dump(Value(std::move(array)));
        }
        case ScriptPropertyType::EntityGuid:
            return core::json::dump(Value(static_cast<double>(static_cast<std::uint64_t>(value.intValue))));
        case ScriptPropertyType::AssetGuid:
            return core::json::dump(Value(value.guidValue.toString()));
    }
    return "null";
}

std::optional<ScriptValue> parseValue(ScriptPropertyType type, std::string_view jsonText) {
    core::json::Value root;
    try {
        root = core::json::Parser(jsonText).parse();
    } catch (...) {
        return std::nullopt;
    }
    switch (type) {
        case ScriptPropertyType::Float: {
            const auto number = parseNumber(&root);
            if (!number) return std::nullopt;
            return ScriptValue::makeFloat(static_cast<float>(*number));
        }
        case ScriptPropertyType::Int: {
            const auto number = parseNumber(&root);
            if (!number || *number != std::floor(*number)) return std::nullopt;
            return ScriptValue::makeInt(static_cast<std::int64_t>(*number));
        }
        case ScriptPropertyType::Bool:
            if (!root.isBool()) return std::nullopt;
            return ScriptValue::makeBool(root.boolean());
        case ScriptPropertyType::Vec2: {
            const auto values = parseFloatArray(&root, 2);
            if (!values) return std::nullopt;
            return ScriptValue::makeVec2({(*values)[0], (*values)[1]});
        }
        case ScriptPropertyType::Vec3: {
            const auto values = parseFloatArray(&root, 3);
            if (!values) return std::nullopt;
            return ScriptValue::makeVec3({(*values)[0], (*values)[1], (*values)[2]});
        }
        case ScriptPropertyType::EntityGuid: {
            const auto number = parseNumber(&root);
            if (!number || *number < 0 || *number > 1.0e18) return std::nullopt;
            ScriptValue value;
            value.type = ScriptPropertyType::EntityGuid;
            value.intValue = static_cast<std::int64_t>(*number);
            return value;
        }
        case ScriptPropertyType::AssetGuid: {
            if (!root.isString()) return std::nullopt;
            assetfmt::Guid guid;
            if (!assetfmt::Guid::parseUuid(root.string(), guid)) return std::nullopt;
            return ScriptValue::makeAssetGuid(guid);
        }
    }
    return std::nullopt;
}

bool applyClassDefaults(const ScriptBindingRegistry& registry, const assetfmt::Guid& classGuid,
                        ScriptComponentData& component, std::string* error) {
    component.classGuid = classGuid;
    const auto klass = registry.find(classGuid);
    if (!klass) {
        if (error) *error = "script class " + classGuid.toString() + " is not registered";
        return false;
    }
    // Validate that every override matches a SerializeField of the class (or its
    // parents). Whole-number Int literals are coerced to Float fields: the level
    // cooker runs without a registry, so .elevel integers bake as Int even when
    // the class field is Float.
    for (auto& [name, value] : component.properties) {
        const auto field = registry.findField(*klass, name);
        if (!field) {
            if (error) *error = "class " + klass->name + " has no SerializeField '" + name + "'";
            return false;
        }
        if (field->type == ScriptPropertyType::Float && value.type == ScriptPropertyType::Int) {
            value = ScriptValue::makeFloat(static_cast<float>(value.intValue));
        } else if (field->type != value.type) {
            if (error) *error = "property '" + name + "' expects type " + toString(field->type);
            return false;
        }
    }
    // Fill absent fields with the class defaults (nearest definition wins).
    auto chain = registry.baseChain(classGuid);
    std::reverse(chain.begin(), chain.end()); // root first so nearer classes overwrite defaults
    for (const auto& ancestor : chain) {
        for (const auto& field : ancestor->serializeFields) {
            const auto has = std::any_of(component.properties.begin(), component.properties.end(),
                                         [&](const auto& property) { return property.first == field.name; });
            if (!has) component.properties.emplace_back(field.name, field.defaultValue);
        }
    }
    return true;
}

} // namespace irrcry::scripting
