#include "graph/NodeRegistry.h"

namespace irrcry::graph {

NodeRegistry& NodeRegistry::instance() {
    static NodeRegistry s_registry;
    return s_registry;
}

NodeRegistry::NodeRegistry() {
    registerBuiltinNodes();
}

void NodeRegistry::registerBuiltinNodes() {
    registerCoreNodes(*this);
    registerAdvancedMathNodes(*this);
    registerGeometryNodes(*this);
    registerColorMathNodes(*this);
    registerTimeNodes(*this);
    registerSceneNodes(*this);
    registerGameplayNodes(*this);
    register2DAndUnityNodes(*this);
    registerPhysicsNodes(*this);
}

void NodeRegistry::registerNode(NodeDescriptor descriptor) {
    const std::string key = descriptor.typeId;
    if (!m_descriptors.contains(key)) {
        m_order.push_back(key);
    }
    m_descriptors.insert_or_assign(key, std::move(descriptor));
}

const NodeDescriptor* NodeRegistry::findDescriptor(const std::string& typeId) const {
    auto it = m_descriptors.find(typeId);
    if (it == m_descriptors.end()) {
        return nullptr;
    }
    return &it->second;
}

std::vector<const NodeDescriptor*> NodeRegistry::allDescriptors() const {
    std::vector<const NodeDescriptor*> result;
    result.reserve(m_order.size());
    for (const auto& id : m_order) {
        if (auto it = m_descriptors.find(id); it != m_descriptors.end()) {
            result.push_back(&it->second);
        }
    }
    return result;
}

core::NodeId NodeRegistry::createNodeInstance(
    Graph& graph,
    const std::string& typeId,
    float posX,
    float posY
) const {
    const NodeDescriptor* desc = findDescriptor(typeId);
    if (desc == nullptr) {
        return {};
    }

    GraphNode node;
    node.typeId = desc->typeId;
    node.title = desc->title;
    node.category = desc->category;
    node.posX = posX;
    node.posY = posY;

    for (const auto& spec : desc->inputs) {
        GraphPort port;
        port.name = spec.name;
        port.dataType = spec.type;
        port.direction = core::PortDirection::Input;
        port.defaultValue = spec.defaultValue;
        node.inputs.push_back(std::move(port));
    }

    for (const auto& spec : desc->outputs) {
        GraphPort port;
        port.name = spec.name;
        port.dataType = spec.type;
        port.direction = core::PortDirection::Output;
        port.defaultValue = spec.defaultValue;
        node.outputs.push_back(std::move(port));
    }

    return graph.addNode(std::move(node));
}

} // namespace irrcry::graph
