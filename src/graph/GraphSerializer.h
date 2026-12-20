#pragma once

#include "core/Types.h"
#include "graph/GraphModel.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::graph {

struct EntitySubstitution {
    core::EntityId oldId;
    core::EntityId newId;
};

/**
 * @brief Qt-free XML serializer/deserializer for FlowGraph documents, clipboard fragments,
 *        and CRYENGINE Substitutions.xml entity ID remapping.
 */
class GraphSerializer final {
public:
    [[nodiscard]] static std::string toXml(const Graph& graph);
    static bool fromXml(const std::string& xml, Graph& outGraph, std::string* outError = nullptr);

    static bool saveToFile(const Graph& graph, const std::string& filePath, std::string* outError = nullptr);
    static bool loadFromFile(const std::string& filePath, Graph& outGraph, std::string* outError = nullptr);

    [[nodiscard]] static std::string serializeSelectionToXml(
        const Graph& graph,
        const std::vector<core::NodeId>& selectedNodeIds
    );

    [[nodiscard]] static std::vector<core::NodeId> pasteSelectionFromXml(
        const std::string& xml,
        Graph& targetGraph,
        float offsetX = 28.0f,
        float offsetY = 28.0f
    );

    // --- CRYENGINE Substitutions.xml Support ---
    [[nodiscard]] static std::string exportSubstitutionsXml(const std::vector<EntitySubstitution>& substitutions);
    static bool loadSubstitutionsXml(
        const std::string& xml,
        std::unordered_map<core::EntityId, core::EntityId>& outRemap,
        std::string* outError = nullptr
    );
    static bool loadSubstitutionsFile(
        const std::string& filePath,
        std::unordered_map<core::EntityId, core::EntityId>& outRemap,
        std::string* outError = nullptr
    );
    static std::size_t applyEntitySubstitutions(
        Graph& graph,
        const std::unordered_map<core::EntityId, core::EntityId>& remap
    );
};

} // namespace irrcry::graph
