#include "core/Utf8Path.h"
#include "prefab/PrefabSystem.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_set>

namespace irrcry::prefab {
namespace {
using core::json::Value;
void setDiagnostic(Diagnostic* d, std::string message, std::string subject = {}) {
    if (d) { d->message = std::move(message); d->subject = std::move(subject); }
}
std::string getString(const Value* v, std::string fallback = {}) {
    return v && v->isString() ? v->string() : std::move(fallback);
}
Value overrideToJson(const PropertyOverride& o) {
    Value v(Value::Object{}); v["nodeId"] = o.nodeId; v["component"] = o.componentType;
    v["property"] = o.property; v["value"] = o.value; return v;
}
bool parseOverride(const Value& v, PropertyOverride& out) {
    if (!v.isObject()) return false;
    out.nodeId = getString(v.get("nodeId"));
    out.componentType = getString(v.get("component"));
    out.property = getString(v.get("property"));
    const auto* value = v.get("value");
    if (out.nodeId.empty() || out.componentType.empty() || out.property.empty() || !value) return false;
    out.value = *value; return true;
}
void mergeNode(PrefabNode& target, const PrefabNode& patch) {
    if (!patch.name.empty()) target.name = patch.name;
    if (!patch.parentLocalId.empty()) target.parentLocalId = patch.parentLocalId;
    for (const auto& component : patch.components) {
        auto it = std::find_if(target.components.begin(), target.components.end(),
            [&](const ComponentData& c) { return c.type == component.type; });
        if (it == target.components.end()) target.components.push_back(component);
        else for (const auto& [key, value] : component.properties) it->properties.insert_or_assign(key, value);
    }
}
bool applyOverride(std::vector<PrefabNode>& nodes, const PropertyOverride& o) {
    auto node = std::find_if(nodes.begin(), nodes.end(), [&](const PrefabNode& n) { return n.localId == o.nodeId; });
    if (node == nodes.end()) return false;
    auto component = std::find_if(node->components.begin(), node->components.end(),
        [&](const ComponentData& c) { return c.type == o.componentType; });
    if (component == node->components.end()) {
        node->components.push_back({o.componentType, {}});
        component = std::prev(node->components.end());
    }
    component->properties.insert_or_assign(o.property, o.value);
    return true;
}
Value nodeToJson(const PrefabNode& n) {
    Value v(Value::Object{}); v["id"] = n.localId; v["parent"] = n.parentLocalId; v["name"] = n.name;
    Value::Array comps;
    for (const auto& c : n.components) {
        Value cv(Value::Object{}); cv["type"] = c.type; Value props(Value::Object{});
        for (const auto& [key, value] : c.properties) props[key] = value;
        cv["properties"] = std::move(props); comps.push_back(std::move(cv));
    }
    v["components"] = std::move(comps); return v;
}
bool parseNode(const Value& v, PrefabNode& out) {
    if (!v.isObject()) return false;
    out.localId = getString(v.get("id")); out.parentLocalId = getString(v.get("parent"));
    out.name = getString(v.get("name"));
    if (out.localId.empty()) return false;
    const auto* comps = v.get("components");
    if (!comps) return true;
    if (!comps->isArray()) return false;
    for (const auto& cv : comps->array()) {
        if (!cv.isObject()) return false;
        ComponentData c; c.type = getString(cv.get("type"));
        const auto* props = cv.get("properties");
        if (c.type.empty() || (props && !props->isObject())) return false;
        if (props) for (const auto& [key, value] : props->object()) c.properties.emplace(key, value);
        out.components.push_back(std::move(c));
    }
    return true;
}
}

bool PrefabRegistry::registerPrefab(PrefabDefinition definition, Diagnostic* diagnostic) {
    if (definition.schemaVersion != 1 || definition.guid.empty() || definition.name.empty()) {
        setDiagnostic(diagnostic, "Prefab requires schemaVersion 1, a GUID and a name", definition.guid); return false;
    }
    std::unordered_set<std::string> localIds;
    localIds.reserve(definition.nodes.size());
    for (const auto& node : definition.nodes) {
        if (node.localId.empty() || !localIds.insert(node.localId).second) {
            setDiagnostic(diagnostic, "Prefab contains an empty or duplicate local node ID", node.localId);
            return false;
        }
    }
    // Parent IDs may intentionally resolve to nodes inherited from basePrefabGuid;
    // the complete resolved hierarchy is validated below after temporarily registering.
    const auto guid = definition.guid;
    auto previous = definitions_.find(guid);
    std::optional<PrefabDefinition> backup;
    if (previous != definitions_.end()) backup = previous->second;
    definitions_.insert_or_assign(guid, std::move(definition));
    // Reject inheritance/nesting cycles at registration time and restore replacements on failure.
    ResolvedPrefab resolved;
    if (!resolve(guid, resolved, diagnostic)) {
        if (backup) definitions_.insert_or_assign(guid, std::move(*backup));
        else definitions_.erase(guid);
        return false;
    }
    return true;
}

bool PrefabRegistry::removePrefab(std::string_view guid) { return definitions_.erase(std::string(guid)) != 0; }
const PrefabDefinition* PrefabRegistry::find(std::string_view guid) const noexcept {
    const auto it = definitions_.find(std::string(guid)); return it == definitions_.end() ? nullptr : &it->second;
}
bool PrefabRegistry::validate(std::string_view guid, Diagnostic* diagnostic) const {
    ResolvedPrefab resolved; return resolve(guid, resolved, diagnostic);
}
bool PrefabRegistry::resolve(std::string_view guid, ResolvedPrefab& output, Diagnostic* diagnostic) const {
    std::vector<std::string> stack; ResolvedPrefab result;
    if (!resolveRecursive(guid, stack, result, {}, {}, 0, diagnostic)) return false;
    if (!validateNodeTree(result.nodes, diagnostic)) return false;

    // Instantiation sinks are allowed to create real parent scene nodes. Keep the
    // source order stable among siblings, but guarantee that every parent precedes
    // its children even when the JSON document lists nodes in an arbitrary order.
    std::unordered_map<std::string, std::size_t> nodeIndices;
    nodeIndices.reserve(result.nodes.size());
    for (std::size_t i = 0; i < result.nodes.size(); ++i)
        nodeIndices.emplace(result.nodes[i].localId, i);
    std::vector<std::vector<std::size_t>> children(result.nodes.size());
    std::vector<std::size_t> indegree(result.nodes.size(), 0);
    for (std::size_t i = 0; i < result.nodes.size(); ++i) {
        const auto& parentId = result.nodes[i].parentLocalId;
        if (parentId.empty()) continue;
        const auto parent = nodeIndices.find(parentId);
        if (parent == nodeIndices.end()) {
            setDiagnostic(diagnostic, "Prefab hierarchy references an unknown parent", result.nodes[i].localId);
            return false;
        }
        children[parent->second].push_back(i);
        indegree[i] = 1;
    }
    // Kahn's algorithm with source-index priority is deterministic and avoids a
    // recursive call stack for large (up to 100k-node) prefab documents.
    std::vector<std::size_t> ready;
    ready.reserve(result.nodes.size());
    for (std::size_t i = 0; i < indegree.size(); ++i) if (indegree[i] == 0) ready.push_back(i);
    std::make_heap(ready.begin(), ready.end(), std::greater<>{});
    std::vector<PrefabNode> ordered;
    ordered.reserve(result.nodes.size());
    while (!ready.empty()) {
        std::pop_heap(ready.begin(), ready.end(), std::greater<>{});
        const auto index = ready.back();
        ready.pop_back();
        ordered.push_back(std::move(result.nodes[index]));
        for (const auto child : children[index]) {
            if (--indegree[child] == 0) {
                ready.push_back(child);
                std::push_heap(ready.begin(), ready.end(), std::greater<>{});
            }
        }
    }
    if (ordered.size() != result.nodes.size()) {
        setDiagnostic(diagnostic, "Prefab hierarchy could not be topologically ordered", std::string(guid));
        return false;
    }
    result.nodes = std::move(ordered);
    result.guid = std::string(guid);
    if (const auto* root = find(guid)) result.name = root->name;
    output = std::move(result); return true;
}

bool PrefabRegistry::resolveRecursive(std::string_view guid, std::vector<std::string>& stack,
    ResolvedPrefab& output, std::string_view prefix, std::string_view mountParent,
    unsigned depth, Diagnostic* diagnostic) const {
    if (depth > 32) { setDiagnostic(diagnostic, "Prefab nesting depth exceeds 32", std::string(guid)); return false; }
    const std::string key(guid);
    const auto* definition = find(guid);
    if (!definition) { setDiagnostic(diagnostic, "Referenced prefab does not exist", key); return false; }
    if (std::find(stack.begin(), stack.end(), key) != stack.end()) {
        setDiagnostic(diagnostic, "Prefab inheritance/nesting cycle detected", key); return false;
    }
    stack.push_back(key);
    ResolvedPrefab working;
    if (!definition->basePrefabGuid.empty()) {
        if (!resolveRecursive(definition->basePrefabGuid, stack, working, prefix, mountParent, depth + 1, diagnostic)) {
            stack.pop_back(); return false;
        }
    }
    std::unordered_map<std::string, std::size_t> indices;
    for (std::size_t i = 0; i < working.nodes.size(); ++i) indices.emplace(working.nodes[i].localId, i);
    for (const auto& source : definition->nodes) {
        PrefabNode node = source;
        if (!prefix.empty()) {
            node.localId = std::string(prefix) + node.localId;
            if (!node.parentLocalId.empty()) node.parentLocalId = std::string(prefix) + node.parentLocalId;
        }
        if (!mountParent.empty() && node.parentLocalId.empty()) node.parentLocalId = std::string(mountParent);
        const auto it = indices.find(node.localId);
        if (it == indices.end()) {
            const auto newIndex = working.nodes.size();
            indices.emplace(node.localId, newIndex);
            working.nodes.push_back(std::move(node));
        } else {
            mergeNode(working.nodes[it->second], node);
        }
    }
    for (const auto& o : definition->overrides) {
        PropertyOverride actual = o;
        if (!prefix.empty()) actual.nodeId = std::string(prefix) + actual.nodeId;
        if (!applyOverride(working.nodes, actual)) {
            stack.pop_back(); setDiagnostic(diagnostic, "Override references an unknown node", actual.nodeId); return false;
        }
    }
    // Nested prefabs are expanded after local/base nodes so child IDs remain stable and namespaced.
    for (const auto& nested : definition->nestedPrefabs) {
        if (nested.instanceId.empty() || nested.prefabGuid.empty()) {
            stack.pop_back(); setDiagnostic(diagnostic, "Nested prefab requires instanceId and prefabGuid", key); return false;
        }
        const std::string mount = prefix.empty() ? nested.mountNodeId : std::string(prefix) + nested.mountNodeId;
        if (!nested.mountNodeId.empty() && !indices.contains(mount)) {
            stack.pop_back(); setDiagnostic(diagnostic, "Nested prefab mount node does not exist", mount); return false;
        }
        const std::string nestedPrefix = (prefix.empty() ? std::string{} : std::string(prefix)) + nested.instanceId + "/";
        ResolvedPrefab nestedResolved;
        if (!resolveRecursive(nested.prefabGuid, stack, nestedResolved, nestedPrefix, mount, depth + 1, diagnostic)) {
            stack.pop_back(); return false;
        }
        working.nodes.insert(working.nodes.end(),
            std::make_move_iterator(nestedResolved.nodes.begin()),
            std::make_move_iterator(nestedResolved.nodes.end()));
        for (const auto& overrideValue : nested.overrides) {
            PropertyOverride actual = overrideValue; actual.nodeId = nestedPrefix + actual.nodeId;
            if (!applyOverride(working.nodes, actual)) {
                stack.pop_back(); setDiagnostic(diagnostic, "Nested override references an unknown node", actual.nodeId); return false;
            }
        }
    }
    stack.pop_back(); output = std::move(working); return true;
}

bool PrefabRegistry::validateNodeTree(const std::vector<PrefabNode>& nodes, Diagnostic* diagnostic) {
    std::unordered_map<std::string, std::size_t> byId;
    byId.reserve(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].localId.empty() || !byId.emplace(nodes[i].localId, i).second) {
            setDiagnostic(diagnostic, "Prefab contains an empty or duplicate local node ID", nodes[i].localId);
            return false;
        }
    }
    std::vector<std::size_t> parents(nodes.size(), nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].parentLocalId.empty()) continue;
        const auto parent = byId.find(nodes[i].parentLocalId);
        if (parent == byId.end()) {
            setDiagnostic(diagnostic, "Prefab node references a missing parent", nodes[i].localId);
            return false;
        }
        parents[i] = parent->second;
    }

    // Each node has at most one parent. Iterative path marking validates the
    // forest in O(nodes) time without recursion or per-node temporary hash sets.
    std::vector<std::uint8_t> color(nodes.size(), 0);
    std::vector<std::size_t> path;
    for (std::size_t start = 0; start < nodes.size(); ++start) {
        if (color[start] != 0) continue;
        path.clear();
        std::size_t current = start;
        while (current != nodes.size() && color[current] == 0) {
            color[current] = 1;
            path.push_back(current);
            current = parents[current];
        }
        if (current != nodes.size() && color[current] == 1) {
            setDiagnostic(diagnostic, "Prefab node hierarchy contains a cycle", nodes[current].localId);
            return false;
        }
        for (const auto index : path) color[index] = 2;
    }
    return true;
}

bool PrefabRegistry::instantiate(std::string_view guid, InstantiationSink& sink, Diagnostic* diagnostic) const {
    ResolvedPrefab resolved;
    if (!resolve(guid, resolved, diagnostic)) return false;

    std::string error;
    bool completionSent = false;
    try {
        if (!sink.beginPrefab(resolved, &error)) {
            sink.endPrefab(false);
            completionSent = true;
            setDiagnostic(diagnostic, error.empty() ? "Instantiation sink rejected prefab" : error, std::string(guid));
            return false;
        }
        for (const auto& node : resolved.nodes) {
            error.clear();
            if (!sink.createNode(node, &error)) {
                sink.endPrefab(false);
                completionSent = true;
                setDiagnostic(diagnostic, error.empty() ? "Instantiation sink failed to create node" : error, node.localId);
                return false;
            }
        }
        sink.endPrefab(true);
        completionSent = true;
        return true;
    } catch (const std::exception& exception) {
        if (!completionSent) sink.endPrefab(false);
        setDiagnostic(diagnostic, std::string("Prefab instantiation threw and was rolled back: ") + exception.what(), std::string(guid));
        return false;
    } catch (...) {
        if (!completionSent) sink.endPrefab(false);
        setDiagnostic(diagnostic, "Prefab instantiation threw an unknown exception and was rolled back", std::string(guid));
        return false;
    }
}

std::string serialize(const PrefabDefinition& d) {
    Value root(Value::Object{}); root["schemaVersion"] = static_cast<double>(d.schemaVersion);
    root["guid"] = d.guid; root["name"] = d.name; root["basePrefab"] = d.basePrefabGuid;
    Value::Array nodes; for (const auto& n : d.nodes) nodes.push_back(nodeToJson(n)); root["nodes"] = std::move(nodes);
    Value::Array overrides; for (const auto& o : d.overrides) overrides.push_back(overrideToJson(o)); root["overrides"] = std::move(overrides);
    Value::Array nested;
    for (const auto& n : d.nestedPrefabs) {
        Value item(Value::Object{}); item["instanceId"] = n.instanceId; item["prefabGuid"] = n.prefabGuid; item["mountNodeId"] = n.mountNodeId;
        Value::Array ovs; for (const auto& o : n.overrides) ovs.push_back(overrideToJson(o)); item["overrides"] = std::move(ovs); nested.push_back(std::move(item));
    }
    root["nestedPrefabs"] = std::move(nested); return core::json::dump(root, 2);
}

bool deserialize(std::string_view text, PrefabDefinition& output, Diagnostic* diagnostic) {
    try {
        const auto root = core::json::Parser(text).parse();
        if (!root.isObject()) throw std::runtime_error("Prefab root must be a JSON object");
        PrefabDefinition d; std::uint32_t version{};
        if (!core::json::asUInt(root.get("schemaVersion"), version) || version != 1) throw std::runtime_error("Unsupported prefab schemaVersion");
        d.schemaVersion = version; d.guid = getString(root.get("guid")); d.name = getString(root.get("name")); d.basePrefabGuid = getString(root.get("basePrefab"));
        if (d.guid.empty() || d.name.empty()) throw std::runtime_error("Prefab requires guid and name");
        if (const auto* nodes = root.get("nodes")) {
            if (!nodes->isArray() || nodes->array().size() > 100000) throw std::runtime_error("nodes must be an array of at most 100000 elements");
            for (const auto& v : nodes->array()) { PrefabNode n; if (!parseNode(v, n)) throw std::runtime_error("Invalid prefab node"); d.nodes.push_back(std::move(n)); }
        }
        if (const auto* ovs = root.get("overrides")) {
            if (!ovs->isArray() || ovs->array().size() > 100000) throw std::runtime_error("overrides must be an array");
            for (const auto& v : ovs->array()) { PropertyOverride o; if (!parseOverride(v, o)) throw std::runtime_error("Invalid prefab property override"); d.overrides.push_back(std::move(o)); }
        }
        if (const auto* nested = root.get("nestedPrefabs")) {
            if (!nested->isArray() || nested->array().size() > 10000) throw std::runtime_error("nestedPrefabs must be an array");
            for (const auto& v : nested->array()) {
                if (!v.isObject()) throw std::runtime_error("Invalid nested prefab reference");
                NestedPrefab n; n.instanceId = getString(v.get("instanceId")); n.prefabGuid = getString(v.get("prefabGuid")); n.mountNodeId = getString(v.get("mountNodeId"));
                if (const auto* ovs = v.get("overrides")) { if (!ovs->isArray()) throw std::runtime_error("nested overrides must be an array"); for (const auto& ov : ovs->array()) { PropertyOverride o; if (!parseOverride(ov, o)) throw std::runtime_error("Invalid nested override"); n.overrides.push_back(std::move(o)); } }
                d.nestedPrefabs.push_back(std::move(n));
            }
        }
        output = std::move(d); return true;
    } catch (const std::exception& e) { setDiagnostic(diagnostic, e.what()); return false; }
}

bool saveAtomic(const std::filesystem::path& path, const PrefabDefinition& definition, Diagnostic* diagnostic) {
    try {
        const auto parent = path.parent_path(); if (!parent.empty()) std::filesystem::create_directories(parent);
        auto temp = path; temp += ".tmp";
        const auto text = serialize(definition);
        { std::ofstream out(temp, std::ios::binary | std::ios::trunc); if (!out) throw std::runtime_error("Cannot create temporary prefab file"); out.write(text.data(), static_cast<std::streamsize>(text.size())); if (!out.good()) throw std::runtime_error("Failed writing temporary prefab file"); }
        std::error_code ec; std::filesystem::rename(temp, path, ec);
        if (ec) { std::filesystem::remove(path, ec); ec.clear(); std::filesystem::rename(temp, path, ec); }
        if (ec) { std::filesystem::remove(temp); throw std::runtime_error("Cannot commit prefab file: " + ec.message()); }
        return true;
    } catch (const std::exception& e) { setDiagnostic(diagnostic, e.what(), core::pathToUtf8(path)); return false; }
}
bool load(const std::filesystem::path& path, PrefabDefinition& output, Diagnostic* diagnostic) {
    std::ifstream in(path, std::ios::binary); if (!in) { setDiagnostic(diagnostic, "Cannot open prefab asset", core::pathToUtf8(path)); return false; }
    std::ostringstream data; data << in.rdbuf(); return deserialize(data.str(), output, diagnostic);
}

void LivePlaySync::stage(RuntimePropertyChange change) {
    if (change.nodeId.empty() || change.componentType.empty() || change.property.empty()) return;
    const auto it = std::find_if(pending_.begin(), pending_.end(), [&](const RuntimePropertyChange& p) {
        return p.nodeId == change.nodeId && p.componentType == change.componentType && p.property == change.property;
    });
    if (it == pending_.end()) pending_.push_back(std::move(change)); else it->after = std::move(change.after);
}
bool LivePlaySync::applyToEditor(const std::function<bool(const RuntimePropertyChange&)>& apply, std::string* error) {
    if (!apply) { if (error) *error = "No editor apply callback supplied"; return false; }
    std::size_t applied = 0;
    for (const auto& change : pending_) {
        if (!apply(change)) {
            // Best-effort rollback keeps editor state consistent if a later property is rejected.
            while (applied > 0) {
                --applied;
                auto inverse = pending_[applied];
                std::swap(inverse.before, inverse.after);
                (void)apply(inverse);
            }
            if (error) *error = "Editor rejected change for node " + change.nodeId;
            return false;
        }
        ++applied;
    }
    pending_.clear(); return true;
}
void LivePlaySync::revert(const std::function<void(const RuntimePropertyChange&)>& revertFn) {
    if (revertFn) for (auto it = pending_.rbegin(); it != pending_.rend(); ++it) revertFn(*it);
    pending_.clear();
}
bool LivePlaySync::commitToPrefab(PrefabDefinition& definition, std::string* error) const {
    auto candidate = definition;
    for (const auto& change : pending_) {
        auto it = std::find_if(candidate.overrides.begin(), candidate.overrides.end(), [&](const PropertyOverride& o) {
            return o.nodeId == change.nodeId && o.componentType == change.componentType && o.property == change.property;
        });
        if (it == candidate.overrides.end()) candidate.overrides.push_back({change.nodeId, change.componentType, change.property, change.after});
        else it->value = change.after;
    }
    definition = std::move(candidate); (void)error; return true;
}

} // namespace irrcry::prefab
