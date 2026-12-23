#pragma once

#include "core/SceneBridge.h"
#include "core/Types.h"
#include "graph/GraphModel.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::graph {

struct PortSpec {
    std::string name;
    core::PortDataType type{core::PortDataType::Exec};
    PortValue defaultValue;

    static PortSpec exec(std::string portName) {
        return {std::move(portName), core::PortDataType::Exec, PortValue::makeDefault(core::PortDataType::Exec)};
    }
    static PortSpec boolean(std::string portName, bool def = false) {
        return {std::move(portName), core::PortDataType::Bool, PortValue::makeBool(def)};
    }
    static PortSpec integer(std::string portName, std::int64_t def = 0) {
        return {std::move(portName), core::PortDataType::Int, PortValue::makeInt(def)};
    }
    static PortSpec floating(std::string portName, float def = 0.0f) {
        return {std::move(portName), core::PortDataType::Float, PortValue::makeFloat(def)};
    }
    static PortSpec vec2(std::string portName, core::Vec2 def = {}) {
        return {std::move(portName), core::PortDataType::Vec2, PortValue::makeVec2(def)};
    }
    static PortSpec vec3(std::string portName, core::Vec3 def = {}) {
        return {std::move(portName), core::PortDataType::Vec3, PortValue::makeVec3(def)};
    }
    static PortSpec vec4(std::string portName, core::Vec4 def = {}) {
        return {std::move(portName), core::PortDataType::Vec4, PortValue::makeVec4(def)};
    }
    static PortSpec quaternion(std::string portName, core::Quat def = {}) {
        return {std::move(portName), core::PortDataType::Quaternion, PortValue::makeQuaternion(def)};
    }
    static PortSpec geometry(std::string portName) {
        return {std::move(portName), core::PortDataType::Geometry, PortValue::makeGeometry(std::make_shared<GeometryData>())};
    }
    static PortSpec str(std::string portName, std::string def = {}) {
        return {std::move(portName), core::PortDataType::String, PortValue::makeString(std::move(def))};
    }
    static PortSpec entityId(std::string portName, core::EntityId def = {}) {
        return {std::move(portName), core::PortDataType::EntityReference, PortValue::makeEntityId(def)};
    }
};

struct NodeExecutionContext {
    const GraphNode& node;
    core::ISceneBridge* sceneBridge{nullptr};
    float deltaTime{0.0f};
    float elapsedTime{0.0f};
    std::string triggeredInputPort;

    std::function<PortValue(const std::string& inputName)> getInput;
    std::function<void(const std::string& outputName, const PortValue& val)> setOutput;
    std::function<void(const std::string& execOutName)> triggerExec;

    std::function<float(const std::string& key, float defaultVal)> getStateFloat;
    std::function<void(const std::string& key, float val)> setStateFloat;
    std::function<bool(const std::string& key, bool defaultVal)> getStateBool;
    std::function<void(const std::string& key, bool val)> setStateBool;

    std::function<PortValue(core::TokenId tokenId, const std::string& fallbackName)> getToken;
    std::function<void(core::TokenId tokenId, const std::string& fallbackName, const PortValue& val)> setToken;

    std::function<void(const std::string& eventName, core::EntityId sourceEntity, const std::string& payload)> emitEvent;
};

using NodeExecuteCallback = std::function<void(NodeExecutionContext&)>;

struct NodeDescriptor {
    std::string typeId;
    std::string title;
    std::string category;
    std::string description;
    bool supportsTargetEntity{false};
    bool isPureDataNode{false};
    std::vector<PortSpec> inputs;
    std::vector<PortSpec> outputs;
    NodeExecuteCallback execute;
    bool showInContextMenu{true};
};

/**
 * @brief Qt-free registry of FlowGraph node schemas and execution handlers.
 */
class NodeRegistry final {
public:
    static NodeRegistry& instance();

    void registerNode(NodeDescriptor descriptor);
    [[nodiscard]] const NodeDescriptor* findDescriptor(const std::string& typeId) const;
    [[nodiscard]] std::vector<const NodeDescriptor*> allDescriptors() const;

    core::NodeId createNodeInstance(
        Graph& graph,
        const std::string& typeId,
        float posX = 0.0f,
        float posY = 0.0f
    ) const;

private:
    NodeRegistry();
    void registerBuiltinNodes();

    std::vector<std::string> m_order;
    std::unordered_map<std::string, NodeDescriptor> m_descriptors;
};

void registerCoreNodes(NodeRegistry& registry);
void registerAdvancedMathNodes(NodeRegistry& registry);
void registerGeometryNodes(NodeRegistry& registry);
void registerColorMathNodes(NodeRegistry& registry);
void registerTimeNodes(NodeRegistry& registry);
void registerSceneNodes(NodeRegistry& registry);
void registerGameplayNodes(NodeRegistry& registry);
void register2DAndUnityNodes(NodeRegistry& registry);
void registerPhysicsNodes(NodeRegistry& registry);

} // namespace irrcry::graph
