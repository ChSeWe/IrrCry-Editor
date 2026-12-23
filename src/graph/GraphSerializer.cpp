#include "graph/GraphSerializer.h"
#include "graph/NodeRegistry.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace irrcry::graph {

namespace {
std::filesystem::path pathFromUtf8(std::string_view value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const char rawByte : value)
        encoded.push_back(static_cast<char8_t>(static_cast<unsigned char>(rawByte)));
    return std::filesystem::path(encoded);
}

std::string escapeXml(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        switch (ch) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

std::string unescapeXml(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '&') {
            if (input.compare(i, 5, "&amp;") == 0) { out.push_back('&'); i += 4; continue; }
            if (input.compare(i, 4, "&lt;") == 0) { out.push_back('<'); i += 3; continue; }
            if (input.compare(i, 4, "&gt;") == 0) { out.push_back('>'); i += 3; continue; }
            if (input.compare(i, 6, "&quot;") == 0) { out.push_back('"'); i += 5; continue; }
            if (input.compare(i, 6, "&apos;") == 0) { out.push_back('\''); i += 5; continue; }
        }
        out.push_back(input[i]);
    }
    return out;
}

core::PortDataType parsePortDataType(const std::string& s) {
    if (s == "Exec")     return core::PortDataType::Exec;
    if (s == "Bool")     return core::PortDataType::Bool;
    if (s == "Int")      return core::PortDataType::Int;
    if (s == "Float")    return core::PortDataType::Float;
    if (s == "Vec3")     return core::PortDataType::Vec3;
    if (s == "String")   return core::PortDataType::String;
    if (s == "EntityId") return core::PortDataType::EntityReference;
    if (s == "Geometry") return core::PortDataType::Geometry;
    if (s == "Vec2") return core::PortDataType::Vec2;
    if (s == "Vec4") return core::PortDataType::Vec4;
    if (s == "Quaternion") return core::PortDataType::Quaternion;
    return core::PortDataType::Exec;
}

std::uint64_t parseU64(const std::string& s) {
    std::uint64_t v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

float parseFloat(const std::string& s) {
    try {
        return std::stof(s);
    } catch (...) {
        return 0.0f;
    }
}

struct XmlElement {
    std::string tag;
    std::unordered_map<std::string, std::string> attrs;
    std::vector<XmlElement> children;
};

class XmlParser final {
public:
    explicit XmlParser(const std::string& text) : m_text(text) {}

    bool parseRoot(XmlElement& root, std::string* outError) {
        skipWsAndComments();
        if (startsWith("<?xml")) {
            const std::size_t endDecl = m_text.find("?>", m_pos);
            if (endDecl == std::string::npos) {
                if (outError) *outError = "Unterminated XML declaration.";
                return false;
            }
            m_pos = endDecl + 2;
        }
        skipWsAndComments();
        return parseElement(root, outError);
    }

private:
    bool parseElement(XmlElement& out, std::string* outError) {
        skipWsAndComments();
        if (m_pos >= m_text.size() || m_text[m_pos] != '<') {
            if (outError) *outError = "Expected '<' starting XML element.";
            return false;
        }
        ++m_pos;

        out.tag = readIdentifier();
        if (out.tag.empty()) {
            if (outError) *outError = "Empty XML tag name.";
            return false;
        }

        while (m_pos < m_text.size()) {
            skipWs();
            if (startsWith("/>")) {
                m_pos += 2;
                return true;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == '>') {
                ++m_pos;
                break;
            }

            const std::string attrName = readIdentifier();
            if (attrName.empty()) {
                if (outError) *outError = "Invalid XML attribute in <" + out.tag + ">.";
                return false;
            }
            skipWs();
            if (m_pos >= m_text.size() || m_text[m_pos] != '=') {
                if (outError) *outError = "Expected '=' after attribute '" + attrName + "'.";
                return false;
            }
            ++m_pos;
            skipWs();

            std::string attrVal;
            if (!readQuotedString(attrVal)) {
                if (outError) *outError = "Expected quoted value for attribute '" + attrName + "'.";
                return false;
            }
            out.attrs.emplace(attrName, unescapeXml(attrVal));
        }

        while (m_pos < m_text.size()) {
            skipWsAndComments();
            if (startsWith("</")) {
                m_pos += 2;
                const std::string closeTag = readIdentifier();
                skipWs();
                if (m_pos >= m_text.size() || m_text[m_pos] != '>' || closeTag != out.tag) {
                    if (outError) *outError = "Mismatched closing tag for <" + out.tag + ">.";
                    return false;
                }
                ++m_pos;
                return true;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == '<') {
                XmlElement child;
                if (!parseElement(child, outError)) {
                    return false;
                }
                out.children.push_back(std::move(child));
            } else {
                while (m_pos < m_text.size() && m_text[m_pos] != '<') {
                    ++m_pos;
                }
            }
        }

        if (outError) *outError = "Unexpected EOF inside <" + out.tag + ">.";
        return false;
    }

    void skipWs() {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    void skipWsAndComments() {
        while (m_pos < m_text.size()) {
            skipWs();
            if (startsWith("<!--")) {
                const std::size_t endComment = m_text.find("-->", m_pos + 4);
                m_pos = (endComment == std::string::npos) ? m_text.size() : (endComment + 3);
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool startsWith(const char* prefix) const {
        const std::size_t len = std::char_traits<char>::length(prefix);
        return m_text.compare(m_pos, len, prefix) == 0;
    }

    std::string readIdentifier() {
        const std::size_t start = m_pos;
        while (m_pos < m_text.size()) {
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos]);
            if (std::isalnum(c) || c == '_' || c == '-' || c == ':') {
                ++m_pos;
            } else {
                break;
            }
        }
        return m_text.substr(start, m_pos - start);
    }

    bool readQuotedString(std::string& out) {
        if (m_pos >= m_text.size()) return false;
        const char quote = m_text[m_pos];
        if (quote != '"' && quote != '\'') return false;
        ++m_pos;
        const std::size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != quote) {
            ++m_pos;
        }
        if (m_pos >= m_text.size()) return false;
        out = m_text.substr(start, m_pos - start);
        ++m_pos;
        return true;
    }

    const std::string& m_text;
    std::size_t m_pos{0};
};

void writeIndent(std::ostringstream& oss, int indent) {
    for (int i = 0; i < indent; ++i) {
        oss << ' ';
    }
}

void writePortListXml(
    std::ostringstream& oss,
    const char* wrapperTag,
    const std::vector<GraphPort>& ports,
    int indent
) {
    writeIndent(oss, indent);
    oss << "<" << wrapperTag << ">\n";
    for (const auto& port : ports) {
        writeIndent(oss, indent + 2);
        oss << "<Port id=\"" << port.id.value << "\""
            << " name=\"" << escapeXml(port.name) << "\""
            << " dataType=\"" << core::toString(port.dataType) << "\""
            << " value=\"" << escapeXml(port.defaultValue.serializeToString()) << "\" />\n";
    }
    writeIndent(oss, indent);
    oss << "</" << wrapperTag << ">\n";
}

void writeGraphElementBody(
    std::ostringstream& oss,
    const Graph& graph,
    const std::vector<const GraphNode*>& nodes,
    const std::vector<GraphLink>& links,
    int indent
) {
    if (!graph.tokens().empty()) {
        writeIndent(oss, indent);
        oss << "<Tokens>\n";
        for (const auto& tok : graph.tokens()) {
            writeIndent(oss, indent + 2);
            oss << "<Token id=\"" << tok.id.value << "\""
                << " name=\"" << escapeXml(tok.name) << "\""
                << " dataType=\"" << core::toString(tok.dataType) << "\""
                << " value=\"" << escapeXml(tok.initialValue.serializeToString()) << "\" />\n";
        }
        writeIndent(oss, indent);
        oss << "</Tokens>\n";
    }

    if (!graph.modules().empty()) {
        writeIndent(oss, indent);
        oss << "<Modules>\n";
        for (const auto& mod : graph.modules()) {
            writeIndent(oss, indent + 2);
            oss << "<Module id=\"" << mod.id.value << "\""
                << " name=\"" << escapeXml(mod.name) << "\">\n";

            writeIndent(oss, indent + 4);
            oss << "<ModuleInputs>\n";
            for (const auto& mp : mod.inputs) {
                writeIndent(oss, indent + 6);
                oss << "<ModulePort name=\"" << escapeXml(mp.name) << "\""
                    << " dataType=\"" << core::toString(mp.dataType) << "\""
                    << " value=\"" << escapeXml(mp.defaultValue.serializeToString()) << "\" />\n";
            }
            writeIndent(oss, indent + 4);
            oss << "</ModuleInputs>\n";

            writeIndent(oss, indent + 4);
            oss << "<ModuleOutputs>\n";
            for (const auto& mp : mod.outputs) {
                writeIndent(oss, indent + 6);
                oss << "<ModulePort name=\"" << escapeXml(mp.name) << "\""
                    << " dataType=\"" << core::toString(mp.dataType) << "\""
                    << " value=\"" << escapeXml(mp.defaultValue.serializeToString()) << "\" />\n";
            }
            writeIndent(oss, indent + 4);
            oss << "</ModuleOutputs>\n";

            if (mod.subGraph) {
                std::vector<const GraphNode*> subNodes;
                for (const auto& sn : mod.subGraph->nodes()) {
                    subNodes.push_back(&sn);
                }
                writeIndent(oss, indent + 4);
                oss << "<FlowGraph version=\"2\">\n";
                writeGraphElementBody(oss, *mod.subGraph, subNodes, mod.subGraph->links(), indent + 6);
                writeIndent(oss, indent + 4);
                oss << "</FlowGraph>\n";
            }

            writeIndent(oss, indent + 2);
            oss << "</Module>\n";
        }
        writeIndent(oss, indent);
        oss << "</Modules>\n";
    }

    writeIndent(oss, indent);
    oss << "<Nodes>\n";
    for (const GraphNode* node : nodes) {
        if (node == nullptr) continue;
        writeIndent(oss, indent + 2);
        oss << "<Node id=\"" << node->id.value << "\""
            << " type=\"" << escapeXml(node->typeId) << "\""
            << " title=\"" << escapeXml(node->title) << "\""
            << " category=\"" << escapeXml(node->category) << "\""
            << " x=\"" << node->posX << "\""
            << " y=\"" << node->posY << "\""
            << " targetEntityId=\"" << node->targetEntityId.value << "\""
            << " tokenId=\"" << node->tokenId.value << "\""
            << " moduleId=\"" << node->moduleId.value << "\">\n";
        writePortListXml(oss, "Inputs", node->inputs, indent + 4);
        writePortListXml(oss, "Outputs", node->outputs, indent + 4);
        writeIndent(oss, indent + 2);
        oss << "</Node>\n";
    }
    writeIndent(oss, indent);
    oss << "</Nodes>\n";

    writeIndent(oss, indent);
    oss << "<Links>\n";
    for (const auto& link : links) {
        writeIndent(oss, indent + 2);
        oss << "<Link id=\"" << link.id.value << "\""
            << " srcNode=\"" << link.sourceNodeId.value << "\""
            << " srcPort=\"" << link.sourcePortId.value << "\""
            << " dstNode=\"" << link.targetNodeId.value << "\""
            << " dstPort=\"" << link.targetPortId.value << "\" />\n";
    }
    writeIndent(oss, indent);
    oss << "</Links>\n";
}

std::string serializeNodesAndLinks(
    const Graph& graph,
    const std::vector<const GraphNode*>& nodes,
    const std::vector<GraphLink>& links,
    const char* rootTag
) {
    std::ostringstream oss;
    oss << std::setprecision(6);
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<" << rootTag << " version=\"2\">\n";
    writeGraphElementBody(oss, graph, nodes, links, 2);
    oss << "</" << rootTag << ">\n";
    return oss.str();
}

void parsePortList(
    const XmlElement& groupElem,
    core::PortDirection dir,
    std::vector<GraphPort>& outPorts
) {
    for (const auto& child : groupElem.children) {
        if (child.tag != "Port") continue;
        GraphPort port;
        if (auto it = child.attrs.find("id"); it != child.attrs.end()) {
            port.id = core::PortId{parseU64(it->second)};
        }
        if (auto it = child.attrs.find("name"); it != child.attrs.end()) {
            port.name = it->second;
        }
        if (auto it = child.attrs.find("dataType"); it != child.attrs.end()) {
            port.dataType = parsePortDataType(it->second);
        }
        port.direction = dir;
        const std::string valStr = child.attrs.contains("value") ? child.attrs.at("value") : "";
        port.defaultValue = PortValue::deserializeFromString(port.dataType, valStr);
        outPorts.push_back(std::move(port));
    }
}

GraphNode buildNodeFromXmlElement(const XmlElement& nodeElem) {
    GraphNode node;
    if (auto it = nodeElem.attrs.find("id"); it != nodeElem.attrs.end()) {
        node.id = core::NodeId{parseU64(it->second)};
    }
    if (auto it = nodeElem.attrs.find("type"); it != nodeElem.attrs.end()) {
        node.typeId = it->second;
    }
    if (auto it = nodeElem.attrs.find("title"); it != nodeElem.attrs.end()) {
        node.title = it->second;
    }
    if (auto it = nodeElem.attrs.find("category"); it != nodeElem.attrs.end()) {
        node.category = it->second;
    }
    if (auto it = nodeElem.attrs.find("x"); it != nodeElem.attrs.end()) {
        node.posX = parseFloat(it->second);
    }
    if (auto it = nodeElem.attrs.find("y"); it != nodeElem.attrs.end()) {
        node.posY = parseFloat(it->second);
    }
    if (auto it = nodeElem.attrs.find("targetEntityId"); it != nodeElem.attrs.end()) {
        node.targetEntityId = core::EntityId{parseU64(it->second)};
    }
    if (auto it = nodeElem.attrs.find("tokenId"); it != nodeElem.attrs.end()) {
        node.tokenId = core::TokenId{parseU64(it->second)};
    }
    if (auto it = nodeElem.attrs.find("moduleId"); it != nodeElem.attrs.end()) {
        node.moduleId = core::ModuleId{parseU64(it->second)};
    }

    for (const auto& group : nodeElem.children) {
        if (group.tag == "Inputs") {
            parsePortList(group, core::PortDirection::Input, node.inputs);
        } else if (group.tag == "Outputs") {
            parsePortList(group, core::PortDirection::Output, node.outputs);
        }
    }

    if (const auto* desc = NodeRegistry::instance().findDescriptor(node.typeId)) {
        if (node.title.empty()) node.title = desc->title;
        if (node.category.empty()) node.category = desc->category;
    }

    return node;
}

bool populateGraphFromElement(const XmlElement& root, Graph& outGraph, std::string* outError) {
    outGraph.clear();

    const XmlElement* tokensElem = nullptr;
    const XmlElement* modulesElem = nullptr;
    const XmlElement* nodesElem = nullptr;
    const XmlElement* linksElem = nullptr;

    for (const auto& child : root.children) {
        if (child.tag == "Tokens")       tokensElem = &child;
        else if (child.tag == "Modules") modulesElem = &child;
        else if (child.tag == "Nodes")   nodesElem = &child;
        else if (child.tag == "Links")   linksElem = &child;
    }

    if (tokensElem != nullptr) {
        for (const auto& tokElem : tokensElem->children) {
            if (tokElem.tag != "Token") continue;
            const core::TokenId tokId{
                tokElem.attrs.contains("id") ? parseU64(tokElem.attrs.at("id")) : 0
            };
            const std::string name = tokElem.attrs.contains("name") ? tokElem.attrs.at("name") : "";
            const core::PortDataType type = tokElem.attrs.contains("dataType")
                ? parsePortDataType(tokElem.attrs.at("dataType"))
                : core::PortDataType::Float;
            const std::string valStr = tokElem.attrs.contains("value") ? tokElem.attrs.at("value") : "";
            outGraph.addToken(name, type, PortValue::deserializeFromString(type, valStr), tokId);
        }
    }

    if (modulesElem != nullptr) {
        for (const auto& modElem : modulesElem->children) {
            if (modElem.tag != "Module") continue;
            GraphModule mod;
            if (modElem.attrs.contains("id")) {
                mod.id = core::ModuleId{parseU64(modElem.attrs.at("id"))};
            }
            if (modElem.attrs.contains("name")) {
                mod.name = modElem.attrs.at("name");
            }
            mod.subGraph = std::make_shared<Graph>();

            for (const auto& child : modElem.children) {
                if (child.tag == "ModuleInputs" || child.tag == "ModuleOutputs") {
                    auto& targetVec = (child.tag == "ModuleInputs") ? mod.inputs : mod.outputs;
                    for (const auto& mpElem : child.children) {
                        if (mpElem.tag != "ModulePort") continue;
                        GraphModulePort mp;
                        mp.name = mpElem.attrs.contains("name") ? mpElem.attrs.at("name") : "Port";
                        mp.dataType = mpElem.attrs.contains("dataType")
                            ? parsePortDataType(mpElem.attrs.at("dataType"))
                            : core::PortDataType::Exec;
                        const std::string v = mpElem.attrs.contains("value") ? mpElem.attrs.at("value") : "";
                        mp.defaultValue = PortValue::deserializeFromString(mp.dataType, v);
                        targetVec.push_back(std::move(mp));
                    }
                } else if (child.tag == "FlowGraph") {
                    if (!populateGraphFromElement(child, *mod.subGraph, outError)) {
                        return false;
                    }
                }
            }

            outGraph.addModule(std::move(mod));
        }
    }

    if (nodesElem != nullptr) {
        for (const auto& nodeElem : nodesElem->children) {
            if (nodeElem.tag != "Node") continue;
            outGraph.addNode(buildNodeFromXmlElement(nodeElem));
        }
    }

    if (linksElem != nullptr) {
        for (const auto& linkElem : linksElem->children) {
            if (linkElem.tag != "Link") continue;
            const core::PortId srcPort{
                linkElem.attrs.contains("srcPort") ? parseU64(linkElem.attrs.at("srcPort")) : 0
            };
            const core::PortId dstPort{
                linkElem.attrs.contains("dstPort") ? parseU64(linkElem.attrs.at("dstPort")) : 0
            };
            const core::LinkId linkId{
                linkElem.attrs.contains("id") ? parseU64(linkElem.attrs.at("id")) : 0
            };
            outGraph.addLink(srcPort, dstPort, linkId);
        }
    }

    return true;
}

} // namespace

std::string GraphSerializer::toXml(const Graph& graph) {
    std::vector<const GraphNode*> nodePtrs;
    nodePtrs.reserve(graph.nodes().size());
    for (const auto& n : graph.nodes()) {
        nodePtrs.push_back(&n);
    }
    return serializeNodesAndLinks(graph, nodePtrs, graph.links(), "FlowGraph");
}

bool GraphSerializer::fromXml(const std::string& xml, Graph& outGraph, std::string* outError) {
    XmlElement root;
    XmlParser parser(xml);
    if (!parser.parseRoot(root, outError)) {
        return false;
    }

    if (root.tag != "FlowGraph") {
        if (outError) *outError = "Root XML element must be <FlowGraph>.";
        return false;
    }

    return populateGraphFromElement(root, outGraph, outError);
}

bool GraphSerializer::saveToFile(
    const Graph& graph,
    const std::string& filePath,
    std::string* outError
) {
    std::ofstream file(pathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (outError) *outError = "Failed to open file for writing: " + filePath;
        return false;
    }
    const std::string xml = toXml(graph);
    file.write(xml.data(), static_cast<std::streamsize>(xml.size()));
    if (!file.good()) {
        if (outError) *outError = "Error writing FlowGraph XML to: " + filePath;
        return false;
    }
    return true;
}

bool GraphSerializer::loadFromFile(
    const std::string& filePath,
    Graph& outGraph,
    std::string* outError
) {
    std::ifstream file(pathFromUtf8(filePath), std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Failed to open FlowGraph XML file: " + filePath;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return fromXml(buffer.str(), outGraph, outError);
}

std::string GraphSerializer::serializeSelectionToXml(
    const Graph& graph,
    const std::vector<core::NodeId>& selectedNodeIds
) {
    std::unordered_set<core::NodeId> selectedSet(selectedNodeIds.begin(), selectedNodeIds.end());
    std::vector<const GraphNode*> nodes;
    for (const auto& n : graph.nodes()) {
        if (selectedSet.contains(n.id)) {
            nodes.push_back(&n);
        }
    }

    std::vector<GraphLink> internalLinks;
    for (const auto& link : graph.links()) {
        if (selectedSet.contains(link.sourceNodeId) && selectedSet.contains(link.targetNodeId)) {
            internalLinks.push_back(link);
        }
    }

    // Clipboard fragments omit top-level tokens/modules to avoid duplicating them on paste
    Graph emptyMetaGraph;
    return serializeNodesAndLinks(emptyMetaGraph, nodes, internalLinks, "FlowGraphFragment");
}

std::vector<core::NodeId> GraphSerializer::pasteSelectionFromXml(
    const std::string& xml,
    Graph& targetGraph,
    float offsetX,
    float offsetY
) {
    std::vector<core::NodeId> pastedNodes;
    XmlElement root;
    XmlParser parser(xml);
    if (!parser.parseRoot(root, nullptr) || root.tag != "FlowGraphFragment") {
        return pastedNodes;
    }

    const XmlElement* nodesElem = nullptr;
    const XmlElement* linksElem = nullptr;
    for (const auto& child : root.children) {
        if (child.tag == "Nodes") nodesElem = &child;
        else if (child.tag == "Links") linksElem = &child;
    }

    std::unordered_map<core::PortId, core::PortId> portRemap;

    if (nodesElem != nullptr) {
        for (const auto& nodeElem : nodesElem->children) {
            if (nodeElem.tag != "Node") continue;
            GraphNode parsed = buildNodeFromXmlElement(nodeElem);
            std::vector<core::PortId> oldInputIds;
            std::vector<core::PortId> oldOutputIds;
            for (auto& p : parsed.inputs) {
                oldInputIds.push_back(p.id);
                p.id = {};
            }
            for (auto& p : parsed.outputs) {
                oldOutputIds.push_back(p.id);
                p.id = {};
            }
            parsed.id = {};
            parsed.posX += offsetX;
            parsed.posY += offsetY;

            const core::NodeId newNodeId = targetGraph.addNode(std::move(parsed));
            if (!newNodeId.isValid()) continue;
            pastedNodes.push_back(newNodeId);

            if (const GraphNode* added = targetGraph.findNode(newNodeId)) {
                for (std::size_t i = 0; i < oldInputIds.size() && i < added->inputs.size(); ++i) {
                    portRemap.emplace(oldInputIds[i], added->inputs[i].id);
                }
                for (std::size_t i = 0; i < oldOutputIds.size() && i < added->outputs.size(); ++i) {
                    portRemap.emplace(oldOutputIds[i], added->outputs[i].id);
                }
            }
        }
    }

    if (linksElem != nullptr) {
        for (const auto& linkElem : linksElem->children) {
            if (linkElem.tag != "Link") continue;
            const core::PortId oldSrc{
                linkElem.attrs.contains("srcPort") ? parseU64(linkElem.attrs.at("srcPort")) : 0
            };
            const core::PortId oldDst{
                linkElem.attrs.contains("dstPort") ? parseU64(linkElem.attrs.at("dstPort")) : 0
            };
            if (portRemap.contains(oldSrc) && portRemap.contains(oldDst)) {
                targetGraph.addLink(portRemap[oldSrc], portRemap[oldDst]);
            }
        }
    }

    return pastedNodes;
}

std::string GraphSerializer::exportSubstitutionsXml(const std::vector<EntitySubstitution>& substitutions) {
    std::ostringstream oss;
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<Substitutions version=\"1\">\n";
    for (const auto& sub : substitutions) {
        oss << "  <Entity oldId=\"" << sub.oldId.value
            << "\" newId=\"" << sub.newId.value << "\" />\n";
    }
    oss << "</Substitutions>\n";
    return oss.str();
}

bool GraphSerializer::loadSubstitutionsXml(
    const std::string& xml,
    std::unordered_map<core::EntityId, core::EntityId>& outRemap,
    std::string* outError
) {
    outRemap.clear();
    XmlElement root;
    XmlParser parser(xml);
    if (!parser.parseRoot(root, outError)) {
        return false;
    }
    if (root.tag != "Substitutions") {
        if (outError) *outError = "Root XML element must be <Substitutions>.";
        return false;
    }

    for (const auto& child : root.children) {
        if (child.tag != "Entity" && child.tag != "Substitution") continue;
        const auto oldIt = child.attrs.find("oldId");
        const auto newIt = child.attrs.find("newId");
        if (oldIt != child.attrs.end() && newIt != child.attrs.end()) {
            const core::EntityId oldId{parseU64(oldIt->second)};
            const core::EntityId newId{parseU64(newIt->second)};
            if (oldId.isValid() && newId.isValid()) {
                outRemap.insert_or_assign(oldId, newId);
            }
        }
    }
    return true;
}

bool GraphSerializer::loadSubstitutionsFile(
    const std::string& filePath,
    std::unordered_map<core::EntityId, core::EntityId>& outRemap,
    std::string* outError
) {
    std::ifstream file(pathFromUtf8(filePath), std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Failed to open Substitutions XML file: " + filePath;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return loadSubstitutionsXml(buffer.str(), outRemap, outError);
}

std::size_t GraphSerializer::applyEntitySubstitutions(
    Graph& graph,
    const std::unordered_map<core::EntityId, core::EntityId>& remap
) {
    if (remap.empty()) return 0;

    std::size_t replacedCount = 0;

    // Update tokens of type EntityId
    for (const auto& tok : graph.tokens()) {
        if (tok.dataType == core::PortDataType::EntityReference) {
            const core::EntityId cur = tok.initialValue.asEntityId();
            if (auto it = remap.find(cur); it != remap.end()) {
                graph.setTokenInitialValue(tok.id, PortValue::makeEntityId(it->second));
                ++replacedCount;
            }
        }
    }

    // Update all nodes and their EntityId input/output default values
    const auto nodeList = graph.nodes();
    for (const auto& nCopy : nodeList) {
        GraphNode* node = graph.findNode(nCopy.id);
        if (node == nullptr) continue;

        if (auto it = remap.find(node->targetEntityId); it != remap.end()) {
            node->targetEntityId = it->second;
            ++replacedCount;
        }
        for (auto& port : node->inputs) {
            if (port.dataType == core::PortDataType::EntityReference) {
                const core::EntityId cur = port.defaultValue.asEntityId();
                if (auto it = remap.find(cur); it != remap.end()) {
                    port.defaultValue = PortValue::makeEntityId(it->second);
                    ++replacedCount;
                }
            }
        }
        for (auto& port : node->outputs) {
            if (port.dataType == core::PortDataType::EntityReference) {
                const core::EntityId cur = port.defaultValue.asEntityId();
                if (auto it = remap.find(cur); it != remap.end()) {
                    port.defaultValue = PortValue::makeEntityId(it->second);
                    ++replacedCount;
                }
            }
        }
    }

    // Recurse into Graph Modules
    for (const auto& mod : graph.modules()) {
        if (mod.subGraph) {
            replacedCount += applyEntitySubstitutions(*mod.subGraph, remap);
        }
    }

    return replacedCount;
}

} // namespace irrcry::graph
