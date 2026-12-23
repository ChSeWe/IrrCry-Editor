#include "graph/GraphCompiler.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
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

constexpr std::uint32_t kMaxRecordCount = 100000u;
constexpr std::uint32_t kMaxStringBytes = 1024u * 1024u;
constexpr std::uint32_t kMaxPayloadBytes = 64u * 1024u * 1024u;
constexpr unsigned int kMaxModuleDepth = 32u;
constexpr std::uint32_t kFnvOffset = 2166136261u;
constexpr std::uint32_t kFnvPrime = 16777619u;

std::uint32_t checksum(const std::uint8_t* data, std::size_t size) noexcept {
    std::uint32_t hash = kFnvOffset;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= kFnvPrime;
    }
    return hash;
}

bool validDataType(std::uint8_t value) noexcept {
    return value <= static_cast<std::uint8_t>(core::PortDataType::Quaternion);
}

class Writer final {
public:
    void u8(std::uint8_t value) { bytes.push_back(value); }
    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value & 0xffu));
        u8(static_cast<std::uint8_t>((value >> 8u) & 0xffu));
    }
    void u32(std::uint32_t value) {
        for (unsigned int i = 0; i < 4; ++i) u8(static_cast<std::uint8_t>((value >> (i * 8u)) & 0xffu));
    }
    void u64(std::uint64_t value) {
        for (unsigned int i = 0; i < 8; ++i) u8(static_cast<std::uint8_t>((value >> (i * 8u)) & 0xffu));
    }
    void f32(float value) { u32(std::bit_cast<std::uint32_t>(value)); }
    void string(const std::string& value) {
        if (value.size() > kMaxStringBytes) throw std::runtime_error("Graph string exceeds the 1 MiB format limit.");
        u32(static_cast<std::uint32_t>(value.size()));
        bytes.insert(bytes.end(), value.begin(), value.end());
    }
    std::vector<std::uint8_t> bytes;
};

class Reader final {
public:
    explicit Reader(const std::vector<std::uint8_t>& source) : data(source.data()), size(source.size()) {}
    Reader(const std::uint8_t* source, std::size_t length) : data(source), size(length) {}

    bool u8(std::uint8_t& value) {
        if (position >= size) return false;
        value = data[position++];
        return true;
    }
    bool u16(std::uint16_t& value) {
        std::uint8_t a{}, b{};
        if (!u8(a) || !u8(b)) return false;
        value = static_cast<std::uint16_t>(a | (static_cast<std::uint16_t>(b) << 8u));
        return true;
    }
    bool u32(std::uint32_t& value) {
        value = 0;
        for (unsigned int i = 0; i < 4; ++i) {
            std::uint8_t b{};
            if (!u8(b)) return false;
            value |= static_cast<std::uint32_t>(b) << (i * 8u);
        }
        return true;
    }
    bool u64(std::uint64_t& value) {
        value = 0;
        for (unsigned int i = 0; i < 8; ++i) {
            std::uint8_t b{};
            if (!u8(b)) return false;
            value |= static_cast<std::uint64_t>(b) << (i * 8u);
        }
        return true;
    }
    bool f32(float& value) {
        std::uint32_t bits{};
        if (!u32(bits)) return false;
        value = std::bit_cast<float>(bits);
        return true;
    }
    bool string(std::string& value) {
        std::uint32_t length{};
        if (!u32(length) || length > kMaxStringBytes || remaining() < length) return false;
        value.assign(reinterpret_cast<const char*>(data + position), length);
        position += length;
        return true;
    }
    [[nodiscard]] std::size_t remaining() const noexcept { return size - position; }
    [[nodiscard]] std::size_t offset() const noexcept { return position; }

private:
    const std::uint8_t* data{};
    std::size_t size{};
    std::size_t position{};
};

void writeValue(Writer& writer, const PortValue& value) {
    writer.u8(static_cast<std::uint8_t>(value.type));
    writer.string(value.serializeToString());
}

bool readValue(Reader& reader, PortValue& value) {
    std::uint8_t type{};
    std::string encoded;
    if (!reader.u8(type) || !validDataType(type) || !reader.string(encoded)) return false;
    value = PortValue::deserializeFromString(static_cast<core::PortDataType>(type), encoded);
    return true;
}

void writePort(Writer& writer, const GraphPort& port) {
    writer.u64(port.id.value);
    writer.u64(port.nodeId.value);
    writer.string(port.name);
    writer.u8(static_cast<std::uint8_t>(port.dataType));
    writer.u8(static_cast<std::uint8_t>(port.direction));
    writeValue(writer, port.defaultValue);
}

bool readPort(Reader& reader, GraphPort& port) {
    std::uint64_t id{}, nodeId{};
    std::uint8_t dataType{}, direction{};
    if (!reader.u64(id) || !reader.u64(nodeId) || !reader.string(port.name) ||
        !reader.u8(dataType) || !validDataType(dataType) || !reader.u8(direction) || direction > 1u ||
        !readValue(reader, port.defaultValue)) {
        return false;
    }
    port.id = core::PortId{id};
    port.nodeId = core::NodeId{nodeId};
    port.dataType = static_cast<core::PortDataType>(dataType);
    port.direction = static_cast<core::PortDirection>(direction);
    if (port.defaultValue.type != port.dataType) return false;
    return true;
}

void writeModulePort(Writer& writer, const GraphModulePort& port) {
    writer.string(port.name);
    writeValue(writer, port.defaultValue);
}

bool readModulePort(Reader& reader, GraphModulePort& port) {
    if (!reader.string(port.name) || !readValue(reader, port.defaultValue)) return false;
    port.dataType = port.defaultValue.type;
    return !port.name.empty() && port.dataType != core::PortDataType::Exec;
}

bool validateGraph(const Graph& graph, unsigned int depth, std::unordered_set<const Graph*>& stack, std::string* error);

void writeGraph(Writer& writer, const Graph& graph, unsigned int depth) {
    if (depth > kMaxModuleDepth) throw std::runtime_error("Graph module nesting exceeds the format limit.");
    if (graph.nodes().size() > kMaxRecordCount || graph.links().size() > kMaxRecordCount ||
        graph.tokens().size() > kMaxRecordCount || graph.modules().size() > kMaxRecordCount) {
        throw std::runtime_error("Graph contains more records than the binary format permits.");
    }

    writer.u32(static_cast<std::uint32_t>(graph.nodes().size()));
    writer.u32(static_cast<std::uint32_t>(graph.links().size()));
    writer.u32(static_cast<std::uint32_t>(graph.tokens().size()));
    writer.u32(static_cast<std::uint32_t>(graph.modules().size()));

    for (const auto& node : graph.nodes()) {
        writer.u64(node.id.value);
        writer.string(node.typeId);
        writer.string(node.title);
        writer.string(node.category);
        writer.f32(node.posX);
        writer.f32(node.posY);
        writer.u64(node.targetEntityId.value);
        writer.u64(node.tokenId.value);
        writer.u64(node.moduleId.value);
        writer.u32(static_cast<std::uint32_t>(node.inputs.size()));
        writer.u32(static_cast<std::uint32_t>(node.outputs.size()));
        for (const auto& port : node.inputs) writePort(writer, port);
        for (const auto& port : node.outputs) writePort(writer, port);
    }

    for (const auto& link : graph.links()) {
        writer.u64(link.id.value);
        writer.u64(link.sourceNodeId.value);
        writer.u64(link.sourcePortId.value);
        writer.u64(link.targetNodeId.value);
        writer.u64(link.targetPortId.value);
    }

    for (const auto& token : graph.tokens()) {
        writer.u64(token.id.value);
        writer.string(token.name);
        writeValue(writer, token.initialValue);
    }

    for (const auto& module : graph.modules()) {
        writer.u64(module.id.value);
        writer.string(module.name);
        writer.u32(static_cast<std::uint32_t>(module.inputs.size()));
        writer.u32(static_cast<std::uint32_t>(module.outputs.size()));
        for (const auto& port : module.inputs) writeModulePort(writer, port);
        for (const auto& port : module.outputs) writeModulePort(writer, port);
        writer.u8(module.subGraph ? 1u : 0u);
        if (module.subGraph) writeGraph(writer, *module.subGraph, depth + 1u);
    }
}

bool readGraph(Reader& reader, Graph& graph, unsigned int depth, std::string* error) {
    if (depth > kMaxModuleDepth) {
        if (error) *error = "Graph module nesting exceeds the format limit.";
        return false;
    }

    std::uint32_t nodeCount{}, linkCount{}, tokenCount{}, moduleCount{};
    if (!reader.u32(nodeCount) || !reader.u32(linkCount) || !reader.u32(tokenCount) || !reader.u32(moduleCount) ||
        nodeCount > kMaxRecordCount || linkCount > kMaxRecordCount || tokenCount > kMaxRecordCount || moduleCount > kMaxRecordCount) {
        if (error) *error = "Invalid graph record counts or truncated binary data.";
        return false;
    }

    std::unordered_set<std::uint64_t> nodeIds;
    std::unordered_set<std::uint64_t> portIds;
    nodeIds.reserve(nodeCount);

    for (std::uint32_t i = 0; i < nodeCount; ++i) {
        GraphNode node;
        std::uint64_t id{}, target{}, token{}, module{};
        std::uint32_t inputCount{}, outputCount{};
        if (!reader.u64(id) || !reader.string(node.typeId) || !reader.string(node.title) ||
            !reader.string(node.category) || !reader.f32(node.posX) || !reader.f32(node.posY) ||
            !reader.u64(target) || !reader.u64(token) || !reader.u64(module) ||
            !reader.u32(inputCount) || !reader.u32(outputCount) ||
            inputCount > kMaxRecordCount || outputCount > kMaxRecordCount ||
            static_cast<std::uint64_t>(inputCount) + outputCount > kMaxRecordCount) {
            if (error) *error = "Invalid or truncated node record.";
            return false;
        }
        node.id = core::NodeId{id};
        node.targetEntityId = core::EntityId{target};
        node.tokenId = core::TokenId{token};
        node.moduleId = core::ModuleId{module};
        if (!node.id.isValid() || node.typeId.empty() || !nodeIds.insert(id).second) {
            if (error) *error = "Invalid or duplicate node ID/type.";
            return false;
        }
        node.inputs.resize(inputCount);
        node.outputs.resize(outputCount);
        for (auto& port : node.inputs) {
            if (!readPort(reader, port) || port.direction != core::PortDirection::Input ||
                port.nodeId != node.id || !port.id.isValid() || !portIds.insert(port.id.value).second) {
                if (error) *error = "Invalid, duplicate or mis-owned input port.";
                return false;
            }
        }
        for (auto& port : node.outputs) {
            if (!readPort(reader, port) || port.direction != core::PortDirection::Output ||
                port.nodeId != node.id || !port.id.isValid() || !portIds.insert(port.id.value).second) {
                if (error) *error = "Invalid, duplicate or mis-owned output port.";
                return false;
            }
        }
        const core::NodeId added = graph.addNode(std::move(node));
        if (added.value != id) {
            if (error) *error = "Could not add node while rebuilding graph.";
            return false;
        }
    }

    std::unordered_set<std::uint64_t> linkIds;
    for (std::uint32_t i = 0; i < linkCount; ++i) {
        std::uint64_t id{}, sourceNode{}, sourcePort{}, targetNode{}, targetPort{};
        if (!reader.u64(id) || !reader.u64(sourceNode) || !reader.u64(sourcePort) ||
            !reader.u64(targetNode) || !reader.u64(targetPort) || id == 0u || !linkIds.insert(id).second) {
            if (error) *error = "Invalid or duplicate link record.";
            return false;
        }
        const auto* src = graph.findPort(core::PortId{sourcePort});
        const auto* dst = graph.findPort(core::PortId{targetPort});
        if (!src || !dst || src->nodeId.value != sourceNode || dst->nodeId.value != targetNode) {
            if (error) *error = "Link references a missing or mismatched endpoint.";
            return false;
        }
        const core::LinkId added = graph.addLink(core::PortId{sourcePort}, core::PortId{targetPort}, core::LinkId{id});
        if (added.value != id) {
            if (error) *error = "Link endpoints are not type/direction compatible or violate graph connection rules.";
            return false;
        }
    }
    if (graph.links().size() != linkCount) {
        if (error) *error = "Graph contains conflicting links that cannot be represented consistently.";
        return false;
    }

    std::unordered_set<std::uint64_t> tokenIds;
    for (std::uint32_t i = 0; i < tokenCount; ++i) {
        std::uint64_t id{};
        std::string name;
        PortValue initial;
        if (!reader.u64(id) || !reader.string(name) || !readValue(reader, initial) || id == 0u ||
            initial.type == core::PortDataType::Exec || !tokenIds.insert(id).second) {
            if (error) *error = "Invalid graph token record.";
            return false;
        }
        const core::TokenId added = graph.addToken(name, initial.type, initial, core::TokenId{id});
        if (added.value != id) {
            if (error) *error = "Duplicate graph token name or invalid token record.";
            return false;
        }
    }

    std::unordered_set<std::uint64_t> moduleIds;
    for (std::uint32_t i = 0; i < moduleCount; ++i) {
        GraphModule module;
        std::uint64_t id{};
        std::uint32_t inputCount{}, outputCount{};
        std::uint8_t hasSubGraph{};
        if (!reader.u64(id) || !reader.string(module.name) || !reader.u32(inputCount) || !reader.u32(outputCount) ||
            inputCount > kMaxRecordCount || outputCount > kMaxRecordCount ||
            static_cast<std::uint64_t>(inputCount) + outputCount > kMaxRecordCount ||
            id == 0u || !moduleIds.insert(id).second) {
            if (error) *error = "Invalid graph module record.";
            return false;
        }
        module.id = core::ModuleId{id};
        module.inputs.resize(inputCount);
        module.outputs.resize(outputCount);
        for (auto& port : module.inputs) {
            if (!readModulePort(reader, port)) {
                if (error) *error = "Invalid graph module input port.";
                return false;
            }
        }
        for (auto& port : module.outputs) {
            if (!readModulePort(reader, port)) {
                if (error) *error = "Invalid graph module output port.";
                return false;
            }
        }
        if (!reader.u8(hasSubGraph) || hasSubGraph > 1u) {
            if (error) *error = "Invalid graph module subgraph flag.";
            return false;
        }
        if (hasSubGraph != 0u) {
            module.subGraph = std::make_shared<Graph>();
            if (!readGraph(reader, *module.subGraph, depth + 1u, error)) return false;
        }
        const core::ModuleId added = graph.addModule(std::move(module));
        if (added.value != id) {
            if (error) *error = "Could not add graph module.";
            return false;
        }
    }

    return true;
}

bool validateGraph(const Graph& graph, unsigned int depth, std::unordered_set<const Graph*>& stack, std::string* error) {
    if (depth > kMaxModuleDepth) {
        if (error) *error = "Graph module nesting exceeds the format limit.";
        return false;
    }
    if (!stack.insert(&graph).second) {
        if (error) *error = "Cyclic graph-module ownership is not supported by the binary asset format.";
        return false;
    }

    std::unordered_set<std::uint64_t> nodeIds;
    std::unordered_set<std::uint64_t> portIds;
    std::unordered_set<std::uint64_t> linkIds;
    std::unordered_set<std::uint64_t> tokenIds;
    std::unordered_set<std::uint64_t> moduleIds;
    for (const auto& node : graph.nodes()) {
        if (!node.id.isValid() || node.typeId.empty() || !nodeIds.insert(node.id.value).second ||
            !std::isfinite(node.posX) || !std::isfinite(node.posY)) {
            if (error) *error = "Graph contains invalid/duplicate node identity or non-finite position.";
            stack.erase(&graph);
            return false;
        }
        auto checkPorts = [&](const std::vector<GraphPort>& ports, core::PortDirection expected) {
            for (const auto& port : ports) {
                if (!port.id.isValid() || !portIds.insert(port.id.value).second || port.nodeId != node.id ||
                    port.direction != expected || port.dataType > core::PortDataType::Quaternion ||
                    port.defaultValue.type != port.dataType) return false;
            }
            return true;
        };
        if (!checkPorts(node.inputs, core::PortDirection::Input) || !checkPorts(node.outputs, core::PortDirection::Output)) {
            if (error) *error = "Graph contains invalid/duplicate port IDs or inconsistent port ownership/types.";
            stack.erase(&graph);
            return false;
        }
    }
    for (const auto& link : graph.links()) {
        if (!link.id.isValid() || !linkIds.insert(link.id.value).second) {
            if (error) *error = "Graph contains invalid or duplicate link IDs.";
            stack.erase(&graph);
            return false;
        }
        const auto* srcNode = graph.findNode(link.sourceNodeId);
        const auto* dstNode = graph.findNode(link.targetNodeId);
        const auto* srcPort = graph.findPort(link.sourcePortId);
        const auto* dstPort = graph.findPort(link.targetPortId);
        if (!srcNode || !dstNode || !srcPort || !dstPort || srcPort->nodeId != link.sourceNodeId ||
            dstPort->nodeId != link.targetNodeId || srcPort->direction != core::PortDirection::Output ||
            dstPort->direction != core::PortDirection::Input ||
            !arePortTypesCompatible(srcPort->dataType, dstPort->dataType)) {
            if (error) *error = "Graph contains an invalid link endpoint, direction or type.";
            stack.erase(&graph);
            return false;
        }
    }
    for (const auto& token : graph.tokens()) {
        if (!token.id.isValid() || !tokenIds.insert(token.id.value).second || token.name.empty() ||
            token.dataType == core::PortDataType::Exec || token.initialValue.type != token.dataType) {
            if (error) *error = "Graph contains an invalid or duplicate token.";
            stack.erase(&graph);
            return false;
        }
    }
    for (const auto& module : graph.modules()) {
        if (!module.id.isValid() || !moduleIds.insert(module.id.value).second || module.name.empty()) {
            if (error) *error = "Graph contains an invalid or duplicate module.";
            stack.erase(&graph);
            return false;
        }
        auto checkModulePorts = [](const std::vector<GraphModulePort>& ports) {
            for (const auto& port : ports) {
                if (port.name.empty() || port.dataType == core::PortDataType::Exec ||
                    port.defaultValue.type != port.dataType) return false;
            }
            return true;
        };
        if (!checkModulePorts(module.inputs) || !checkModulePorts(module.outputs)) {
            if (error) *error = "Graph module contains invalid interface ports.";
            stack.erase(&graph);
            return false;
        }
        if (module.subGraph && !validateGraph(*module.subGraph, depth + 1u, stack, error)) {
            stack.erase(&graph);
            return false;
        }
    }
    stack.erase(&graph);
    return true;
}

} // namespace

bool GraphCompiler::compile(const Graph& graph, std::vector<std::uint8_t>& outBytes, std::string* outError) {
    try {
        std::unordered_set<const Graph*> stack;
        if (!validateGraph(graph, 0u, stack, outError)) return false;

        Writer payload;
        writeGraph(payload, graph, 0u);
        if (payload.bytes.size() > kMaxPayloadBytes) {
            if (outError) *outError = "Compiled graph exceeds the 64 MiB payload limit.";
            return false;
        }

        Writer file;
        file.bytes.reserve(HeaderSize + payload.bytes.size());
        file.bytes.insert(file.bytes.end(), {'I', 'C', 'G', 'R'});
        file.u16(FormatVersion);
        file.u16(0u); // flags, reserved for future format extensions
        file.u32(static_cast<std::uint32_t>(payload.bytes.size()));
        file.u32(checksum(payload.bytes.data(), payload.bytes.size()));
        file.bytes.insert(file.bytes.end(), payload.bytes.begin(), payload.bytes.end());
        outBytes = std::move(file.bytes);
        if (outError) outError->clear();
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool GraphCompiler::load(const std::vector<std::uint8_t>& bytes, Graph& outGraph, std::string* outError) {
    if (bytes.size() < HeaderSize || bytes.size() > HeaderSize + kMaxPayloadBytes) {
        if (outError) *outError = "Invalid compiled graph file size.";
        return false;
    }
    if (std::memcmp(bytes.data(), "ICGR", 4u) != 0) {
        if (outError) *outError = "Compiled graph magic header is not ICGR.";
        return false;
    }

    Reader header(bytes.data() + 4u, HeaderSize - 4u);
    std::uint16_t version{}, flags{};
    std::uint32_t payloadSize{}, expectedChecksum{};
    if (!header.u16(version) || !header.u16(flags) || !header.u32(payloadSize) || !header.u32(expectedChecksum) ||
        version != FormatVersion || flags != 0u || payloadSize != bytes.size() - HeaderSize) {
        if (outError) *outError = "Unsupported compiled graph version, flags or payload length.";
        return false;
    }
    const std::uint8_t* payloadData = bytes.data() + HeaderSize;
    if (checksum(payloadData, payloadSize) != expectedChecksum) {
        if (outError) *outError = "Compiled graph checksum mismatch (file is damaged or modified).";
        return false;
    }

    try {
        Reader payload(payloadData, payloadSize);
        Graph candidate;
        if (!readGraph(payload, candidate, 0u, outError) || payload.remaining() != 0u) {
            if (outError && outError->empty()) *outError = "Trailing or malformed compiled graph data.";
            return false;
        }
        outGraph = std::move(candidate);
        if (outError) outError->clear();
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool GraphCompiler::compileToFile(const Graph& graph, const std::string& filePath, std::string* outError) {
    std::vector<std::uint8_t> bytes;
    if (!compile(graph, bytes, outError)) return false;
    std::ofstream file(pathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
    if (!file) {
        if (outError) *outError = "Could not open compiled graph output file: " + filePath;
        return false;
    }
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        if (outError) *outError = "Failed while writing compiled graph file: " + filePath;
        return false;
    }
    return true;
}

bool GraphCompiler::loadFromFile(const std::string& filePath, Graph& outGraph, std::string* outError) {
    std::ifstream file(pathFromUtf8(filePath), std::ios::binary | std::ios::ate);
    if (!file) {
        if (outError) *outError = "Could not open compiled graph file: " + filePath;
        return false;
    }
    const std::streamoff fileSize = file.tellg();
    if (fileSize < static_cast<std::streamoff>(HeaderSize) ||
        fileSize > static_cast<std::streamoff>(HeaderSize + kMaxPayloadBytes)) {
        if (outError) *outError = "Compiled graph file size is outside the accepted range.";
        return false;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), fileSize);
    if (!file) {
        if (outError) *outError = "Failed while reading compiled graph file: " + filePath;
        return false;
    }
    return load(bytes, outGraph, outError);
}

} // namespace irrcry::graph
