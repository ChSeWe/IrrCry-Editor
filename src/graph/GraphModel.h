#pragma once

#include "core/Types.h"
#include "graph/GraphValue.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::graph {

class Graph;

struct GraphPort {
    core::PortId id;
    core::NodeId nodeId;
    std::string name;
    core::PortDataType dataType{core::PortDataType::Exec};
    core::PortDirection direction{core::PortDirection::Input};
    PortValue defaultValue;
};

struct GraphNode {
    core::NodeId id;
    std::string typeId;
    std::string title;
    std::string category;
    float posX{0.0f};
    float posY{0.0f};
    core::EntityId targetEntityId;
    core::TokenId tokenId;
    core::ModuleId moduleId;
    std::vector<GraphPort> inputs;
    std::vector<GraphPort> outputs;

    [[nodiscard]] const GraphPort* findInput(const std::string& portName) const;
    [[nodiscard]] const GraphPort* findOutput(const std::string& portName) const;
    [[nodiscard]] GraphPort* findInputMutable(const std::string& portName);
    [[nodiscard]] GraphPort* findOutputMutable(const std::string& portName);
};

struct GraphLink {
    core::LinkId id;
    core::NodeId sourceNodeId;
    core::PortId sourcePortId;
    core::NodeId targetNodeId;
    core::PortId targetPortId;
};

/**
 * @brief Named graph-level variable (CryEngine 5.7.1 Graph Token).
 */
struct GraphToken {
    core::TokenId id;
    std::string name;
    core::PortDataType dataType{core::PortDataType::Float};
    PortValue initialValue;
};

struct GraphModulePort {
    std::string name;
    core::PortDataType dataType{core::PortDataType::Exec};
    PortValue defaultValue;
};

/**
 * @brief Reusable sub-graph definition (CryEngine 5.7.1 Graph Module).
 */
struct GraphModule {
    core::ModuleId id;
    std::string name;
    std::vector<GraphModulePort> inputs;
    std::vector<GraphModulePort> outputs;
    std::shared_ptr<Graph> subGraph;
};

/**
 * @brief Qt-free FlowGraph data model storing nodes, typed ports, links,
 *        Graph Tokens, and Graph Modules.
 */
class Graph final {
public:
    Graph() = default;

    void clear();

    [[nodiscard]] core::NodeId allocateNodeId(core::NodeId forcedId = {});
    [[nodiscard]] core::PortId allocatePortId(core::PortId forcedId = {});
    [[nodiscard]] core::LinkId allocateLinkId(core::LinkId forcedId = {});
    [[nodiscard]] core::TokenId allocateTokenId(core::TokenId forcedId = {});
    [[nodiscard]] core::ModuleId allocateModuleId(core::ModuleId forcedId = {});

    // --- Nodes & Links ---
    core::NodeId addNode(GraphNode node);
    bool removeNode(core::NodeId nodeId);

    [[nodiscard]] bool canConnect(
        core::PortId sourcePortId,
        core::PortId targetPortId,
        std::string* outReason = nullptr
    ) const;

    core::LinkId addLink(
        core::PortId sourcePortId,
        core::PortId targetPortId,
        core::LinkId forcedId = {}
    );
    bool removeLink(core::LinkId linkId);

    [[nodiscard]] GraphNode* findNode(core::NodeId nodeId);
    [[nodiscard]] const GraphNode* findNode(core::NodeId nodeId) const;

    [[nodiscard]] GraphPort* findPort(core::PortId portId);
    [[nodiscard]] const GraphPort* findPort(core::PortId portId) const;

    [[nodiscard]] const GraphLink* findLink(core::LinkId linkId) const;

    [[nodiscard]] const std::vector<GraphNode>& nodes() const noexcept { return m_nodes; }
    [[nodiscard]] const std::vector<GraphLink>& links() const noexcept { return m_links; }

    [[nodiscard]] std::vector<GraphLink> linksForPort(core::PortId portId) const;
    [[nodiscard]] std::optional<GraphLink> incomingLinkForPort(core::PortId inputPortId) const;

    // --- Graph Tokens ---
    core::TokenId addToken(
        const std::string& name,
        core::PortDataType dataType,
        const PortValue& initialValue,
        core::TokenId forcedId = {}
    );
    bool removeToken(core::TokenId tokenId);
    bool setTokenInitialValue(core::TokenId tokenId, const PortValue& value);
    [[nodiscard]] GraphToken* findToken(core::TokenId tokenId);
    [[nodiscard]] const GraphToken* findToken(core::TokenId tokenId) const;
    [[nodiscard]] const GraphToken* findTokenByName(const std::string& name) const;
    [[nodiscard]] const std::vector<GraphToken>& tokens() const noexcept { return m_tokens; }

    // --- Graph Modules ---
    core::ModuleId addModule(GraphModule module);
    bool removeModule(core::ModuleId moduleId);
    [[nodiscard]] GraphModule* findModule(core::ModuleId moduleId);
    [[nodiscard]] const GraphModule* findModule(core::ModuleId moduleId) const;
    [[nodiscard]] const std::vector<GraphModule>& modules() const noexcept { return m_modules; }

    void syncModuleBoundaryNodes(core::ModuleId moduleId);
    core::NodeId instantiateModuleCall(core::ModuleId moduleId, float posX, float posY);
    core::NodeId instantiateTokenNode(core::TokenId tokenId, bool isSetter, float posX, float posY);

private:
    std::uint64_t m_nextNodeId{1};
    std::uint64_t m_nextPortId{1};
    std::uint64_t m_nextLinkId{1};
    std::uint64_t m_nextTokenId{1};
    std::uint64_t m_nextModuleId{1};

    std::vector<GraphNode> m_nodes;
    std::vector<GraphLink> m_links;
    std::unordered_map<core::NodeId, std::size_t> m_nodeIndex;

    std::vector<GraphToken> m_tokens;
    std::vector<GraphModule> m_modules;
};

} // namespace irrcry::graph
