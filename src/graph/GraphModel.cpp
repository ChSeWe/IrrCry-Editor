#include "graph/GraphModel.h"

#include <algorithm>

namespace irrcry::graph {

const GraphPort* GraphNode::findInput(const std::string& portName) const {
    for (const auto& port : inputs) {
        if (port.name == portName) {
            return &port;
        }
    }
    return nullptr;
}

const GraphPort* GraphNode::findOutput(const std::string& portName) const {
    for (const auto& port : outputs) {
        if (port.name == portName) {
            return &port;
        }
    }
    return nullptr;
}

GraphPort* GraphNode::findInputMutable(const std::string& portName) {
    for (auto& port : inputs) {
        if (port.name == portName) {
            return &port;
        }
    }
    return nullptr;
}

GraphPort* GraphNode::findOutputMutable(const std::string& portName) {
    for (auto& port : outputs) {
        if (port.name == portName) {
            return &port;
        }
    }
    return nullptr;
}

void Graph::clear() {
    m_nodes.clear();
    m_links.clear();
    m_nodeIndex.clear();
    m_tokens.clear();
    m_modules.clear();
    m_nextNodeId = 1;
    m_nextPortId = 1;
    m_nextLinkId = 1;
    m_nextTokenId = 1;
    m_nextModuleId = 1;
}

core::NodeId Graph::allocateNodeId(core::NodeId forcedId) {
    if (forcedId.isValid()) {
        if (forcedId.value >= m_nextNodeId) {
            m_nextNodeId = forcedId.value + 1;
        }
        return forcedId;
    }
    return core::NodeId{m_nextNodeId++};
}

core::PortId Graph::allocatePortId(core::PortId forcedId) {
    if (forcedId.isValid()) {
        if (forcedId.value >= m_nextPortId) {
            m_nextPortId = forcedId.value + 1;
        }
        return forcedId;
    }
    return core::PortId{m_nextPortId++};
}

core::LinkId Graph::allocateLinkId(core::LinkId forcedId) {
    if (forcedId.isValid()) {
        if (forcedId.value >= m_nextLinkId) {
            m_nextLinkId = forcedId.value + 1;
        }
        return forcedId;
    }
    return core::LinkId{m_nextLinkId++};
}

core::TokenId Graph::allocateTokenId(core::TokenId forcedId) {
    if (forcedId.isValid()) {
        if (forcedId.value >= m_nextTokenId) {
            m_nextTokenId = forcedId.value + 1;
        }
        return forcedId;
    }
    return core::TokenId{m_nextTokenId++};
}

core::ModuleId Graph::allocateModuleId(core::ModuleId forcedId) {
    if (forcedId.isValid()) {
        if (forcedId.value >= m_nextModuleId) {
            m_nextModuleId = forcedId.value + 1;
        }
        return forcedId;
    }
    return core::ModuleId{m_nextModuleId++};
}

core::NodeId Graph::addNode(GraphNode node) {
    node.id = allocateNodeId(node.id);
    if (m_nodeIndex.contains(node.id)) {
        return {};
    }

    for (auto& port : node.inputs) {
        port.id = allocatePortId(port.id);
        port.nodeId = node.id;
        port.direction = core::PortDirection::Input;
    }
    for (auto& port : node.outputs) {
        port.id = allocatePortId(port.id);
        port.nodeId = node.id;
        port.direction = core::PortDirection::Output;
    }

    const std::size_t idx = m_nodes.size();
    m_nodes.push_back(std::move(node));
    m_nodeIndex.emplace(m_nodes.back().id, idx);
    return m_nodes.back().id;
}

bool Graph::removeNode(core::NodeId nodeId) {
    auto it = m_nodeIndex.find(nodeId);
    if (it == m_nodeIndex.end()) {
        return false;
    }

    std::erase_if(m_links, [nodeId](const GraphLink& link) {
        return link.sourceNodeId == nodeId || link.targetNodeId == nodeId;
    });

    const std::size_t removeIdx = it->second;
    m_nodes.erase(m_nodes.begin() + static_cast<std::ptrdiff_t>(removeIdx));
    m_nodeIndex.clear();
    for (std::size_t i = 0; i < m_nodes.size(); ++i) {
        m_nodeIndex.emplace(m_nodes[i].id, i);
    }
    return true;
}

bool Graph::canConnect(
    core::PortId sourcePortId,
    core::PortId targetPortId,
    std::string* outReason
) const {
    const GraphPort* src = findPort(sourcePortId);
    const GraphPort* dst = findPort(targetPortId);

    if (src == nullptr || dst == nullptr) {
        if (outReason) *outReason = "Invalid port reference.";
        return false;
    }

    if (src->direction != core::PortDirection::Output ||
        dst->direction != core::PortDirection::Input) {
        if (outReason) *outReason = "Connections must go from Output to Input.";
        return false;
    }

    if (src->nodeId == dst->nodeId) {
        if (outReason) *outReason = "Self-connections on the same node are disallowed.";
        return false;
    }

    if (!arePortTypesCompatible(src->dataType, dst->dataType)) {
        if (outReason) {
            *outReason = "Incompatible port types: " +
                         core::toString(src->dataType) + " -> " +
                         core::toString(dst->dataType);
        }
        return false;
    }

    for (const auto& link : m_links) {
        if (link.sourcePortId == sourcePortId && link.targetPortId == targetPortId) {
            if (outReason) *outReason = "Link already exists.";
            return false;
        }
    }

    return true;
}

core::LinkId Graph::addLink(
    core::PortId sourcePortId,
    core::PortId targetPortId,
    core::LinkId forcedId
) {
    if (!canConnect(sourcePortId, targetPortId)) {
        return {};
    }

    const GraphPort* src = findPort(sourcePortId);
    const GraphPort* dst = findPort(targetPortId);

    if (dst->dataType != core::PortDataType::Exec) {
        std::erase_if(m_links, [targetPortId](const GraphLink& link) {
            return link.targetPortId == targetPortId;
        });
    } else {
        std::erase_if(m_links, [sourcePortId](const GraphLink& link) {
            return link.sourcePortId == sourcePortId;
        });
    }

    GraphLink link;
    link.id = allocateLinkId(forcedId);
    link.sourceNodeId = src->nodeId;
    link.sourcePortId = sourcePortId;
    link.targetNodeId = dst->nodeId;
    link.targetPortId = targetPortId;

    m_links.push_back(link);
    return link.id;
}

bool Graph::removeLink(core::LinkId linkId) {
    const auto erased = std::erase_if(m_links, [linkId](const GraphLink& l) {
        return l.id == linkId;
    });
    return erased > 0;
}

GraphNode* Graph::findNode(core::NodeId nodeId) {
    auto it = m_nodeIndex.find(nodeId);
    if (it == m_nodeIndex.end()) {
        return nullptr;
    }
    return &m_nodes[it->second];
}

const GraphNode* Graph::findNode(core::NodeId nodeId) const {
    auto it = m_nodeIndex.find(nodeId);
    if (it == m_nodeIndex.end()) {
        return nullptr;
    }
    return &m_nodes[it->second];
}

GraphPort* Graph::findPort(core::PortId portId) {
    for (auto& node : m_nodes) {
        for (auto& p : node.inputs) {
            if (p.id == portId) return &p;
        }
        for (auto& p : node.outputs) {
            if (p.id == portId) return &p;
        }
    }
    return nullptr;
}

const GraphPort* Graph::findPort(core::PortId portId) const {
    for (const auto& node : m_nodes) {
        for (const auto& p : node.inputs) {
            if (p.id == portId) return &p;
        }
        for (const auto& p : node.outputs) {
            if (p.id == portId) return &p;
        }
    }
    return nullptr;
}

const GraphLink* Graph::findLink(core::LinkId linkId) const {
    for (const auto& link : m_links) {
        if (link.id == linkId) {
            return &link;
        }
    }
    return nullptr;
}

std::vector<GraphLink> Graph::linksForPort(core::PortId portId) const {
    std::vector<GraphLink> out;
    for (const auto& link : m_links) {
        if (link.sourcePortId == portId || link.targetPortId == portId) {
            out.push_back(link);
        }
    }
    return out;
}

std::optional<GraphLink> Graph::incomingLinkForPort(core::PortId inputPortId) const {
    for (const auto& link : m_links) {
        if (link.targetPortId == inputPortId) {
            return link;
        }
    }
    return std::nullopt;
}

// =============================================================================
// Graph Tokens
// =============================================================================
core::TokenId Graph::addToken(
    const std::string& name,
    core::PortDataType dataType,
    const PortValue& initialValue,
    core::TokenId forcedId
) {
    if (dataType == core::PortDataType::Exec || name.empty()) {
        return {};
    }
    if (const auto* existing = findTokenByName(name)) {
        return existing->id;
    }

    const core::TokenId id = allocateTokenId(forcedId);
    GraphToken token;
    token.id = id;
    token.name = name;
    token.dataType = dataType;
    token.initialValue = convertPortValue(initialValue, dataType);
    m_tokens.push_back(std::move(token));
    return id;
}

bool Graph::removeToken(core::TokenId tokenId) {
    const auto erased = std::erase_if(m_tokens, [tokenId](const GraphToken& t) {
        return t.id == tokenId;
    });
    return erased > 0;
}

bool Graph::setTokenInitialValue(core::TokenId tokenId, const PortValue& value) {
    if (auto* tok = findToken(tokenId)) {
        tok->initialValue = convertPortValue(value, tok->dataType);
        return true;
    }
    return false;
}

GraphToken* Graph::findToken(core::TokenId tokenId) {
    for (auto& t : m_tokens) {
        if (t.id == tokenId) return &t;
    }
    return nullptr;
}

const GraphToken* Graph::findToken(core::TokenId tokenId) const {
    for (const auto& t : m_tokens) {
        if (t.id == tokenId) return &t;
    }
    return nullptr;
}

const GraphToken* Graph::findTokenByName(const std::string& name) const {
    for (const auto& t : m_tokens) {
        if (t.name == name) return &t;
    }
    return nullptr;
}

// =============================================================================
// Graph Modules
// =============================================================================
core::ModuleId Graph::addModule(GraphModule module) {
    module.id = allocateModuleId(module.id);
    if (!module.subGraph) {
        module.subGraph = std::make_shared<Graph>();
    }
    if (module.name.empty()) {
        module.name = "Module_" + std::to_string(module.id.value);
    }
    m_modules.push_back(std::move(module));
    syncModuleBoundaryNodes(m_modules.back().id);
    return m_modules.back().id;
}

bool Graph::removeModule(core::ModuleId moduleId) {
    const auto erased = std::erase_if(m_modules, [moduleId](const GraphModule& m) {
        return m.id == moduleId;
    });
    return erased > 0;
}

GraphModule* Graph::findModule(core::ModuleId moduleId) {
    for (auto& m : m_modules) {
        if (m.id == moduleId) return &m;
    }
    return nullptr;
}

const GraphModule* Graph::findModule(core::ModuleId moduleId) const {
    for (const auto& m : m_modules) {
        if (m.id == moduleId) return &m;
    }
    return nullptr;
}

void Graph::syncModuleBoundaryNodes(core::ModuleId moduleId) {
    GraphModule* mod = findModule(moduleId);
    if (mod == nullptr || !mod->subGraph) {
        return;
    }

    bool hasInputNode = false;
    bool hasOutputNode = false;
    for (const auto& n : mod->subGraph->nodes()) {
        if (n.typeId == "Module:Input") hasInputNode = true;
        if (n.typeId == "Module:Output") hasOutputNode = true;
    }

    if (!hasInputNode) {
        GraphNode inNode;
        inNode.typeId = "Module:Input";
        inNode.title = "Module Inputs";
        inNode.category = "Module";
        inNode.posX = -260.0f;
        inNode.posY = 0.0f;
        for (const auto& mp : mod->inputs) {
            GraphPort p;
            p.name = mp.name;
            p.dataType = mp.dataType;
            p.direction = core::PortDirection::Output;
            p.defaultValue = mp.defaultValue;
            inNode.outputs.push_back(std::move(p));
        }
        mod->subGraph->addNode(std::move(inNode));
    }

    if (!hasOutputNode) {
        GraphNode outNode;
        outNode.typeId = "Module:Output";
        outNode.title = "Module Outputs";
        outNode.category = "Module";
        outNode.posX = 260.0f;
        outNode.posY = 0.0f;
        for (const auto& mp : mod->outputs) {
            GraphPort p;
            p.name = mp.name;
            p.dataType = mp.dataType;
            p.direction = core::PortDirection::Input;
            p.defaultValue = mp.defaultValue;
            outNode.inputs.push_back(std::move(p));
        }
        mod->subGraph->addNode(std::move(outNode));
    }
}

core::NodeId Graph::instantiateModuleCall(core::ModuleId moduleId, float posX, float posY) {
    const GraphModule* mod = findModule(moduleId);
    if (mod == nullptr) {
        return {};
    }

    GraphNode callNode;
    callNode.typeId = "Module:Call";
    callNode.title = "Module: " + mod->name;
    callNode.category = "Module";
    callNode.moduleId = moduleId;
    callNode.posX = posX;
    callNode.posY = posY;

    for (const auto& mp : mod->inputs) {
        GraphPort p;
        p.name = mp.name;
        p.dataType = mp.dataType;
        p.direction = core::PortDirection::Input;
        p.defaultValue = mp.defaultValue;
        callNode.inputs.push_back(std::move(p));
    }

    for (const auto& mp : mod->outputs) {
        GraphPort p;
        p.name = mp.name;
        p.dataType = mp.dataType;
        p.direction = core::PortDirection::Output;
        p.defaultValue = mp.defaultValue;
        callNode.outputs.push_back(std::move(p));
    }

    return addNode(std::move(callNode));
}

core::NodeId Graph::instantiateTokenNode(core::TokenId tokenId, bool isSetter, float posX, float posY) {
    const GraphToken* tok = findToken(tokenId);
    if (tok == nullptr) {
        return {};
    }

    GraphNode node;
    node.tokenId = tokenId;
    node.category = "Token";
    node.posX = posX;
    node.posY = posY;

    if (isSetter) {
        node.typeId = "Token:Set";
        node.title = "Set " + tok->name;

        GraphPort execIn;
        execIn.name = "In";
        execIn.dataType = core::PortDataType::Exec;
        execIn.direction = core::PortDirection::Input;
        execIn.defaultValue = PortValue::makeDefault(core::PortDataType::Exec);

        GraphPort valIn;
        valIn.name = "Value";
        valIn.dataType = tok->dataType;
        valIn.direction = core::PortDirection::Input;
        valIn.defaultValue = tok->initialValue;

        GraphPort execOut;
        execOut.name = "Out";
        execOut.dataType = core::PortDataType::Exec;
        execOut.direction = core::PortDirection::Output;
        execOut.defaultValue = PortValue::makeDefault(core::PortDataType::Exec);

        GraphPort valOut;
        valOut.name = "Value";
        valOut.dataType = tok->dataType;
        valOut.direction = core::PortDirection::Output;
        valOut.defaultValue = tok->initialValue;

        node.inputs = {std::move(execIn), std::move(valIn)};
        node.outputs = {std::move(execOut), std::move(valOut)};
    } else {
        node.typeId = "Token:Get";
        node.title = "Get " + tok->name;

        GraphPort valOut;
        valOut.name = "Value";
        valOut.dataType = tok->dataType;
        valOut.direction = core::PortDirection::Output;
        valOut.defaultValue = tok->initialValue;

        node.outputs = {std::move(valOut)};
    }

    return addNode(std::move(node));
}

} // namespace irrcry::graph
