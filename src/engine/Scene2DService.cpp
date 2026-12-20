#include "engine/Scene2DService.h"
#include "core/Utf8Path.h"
#include "core/CVarSystem.h"
#include "core/Logger.h"
#include "core/Script2DVM.h"
#include "core/UnityWorkflowSystem.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace irrcry::engine {

namespace {

std::string escapeXml2D(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\n': out += "&#10;"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string unescapeXml2D(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            if (s.compare(i, 5, "&amp;") == 0) { out.push_back('&'); i += 4; continue; }
            if (s.compare(i, 4, "&lt;") == 0) { out.push_back('<'); i += 3; continue; }
            if (s.compare(i, 4, "&gt;") == 0) { out.push_back('>'); i += 3; continue; }
            if (s.compare(i, 6, "&quot;") == 0) { out.push_back('"'); i += 5; continue; }
            if (s.compare(i, 5, "&#10;") == 0) { out.push_back('\n'); i += 4; continue; }
        }
        out.push_back(s[i]);
    }
    return out;
}

float parseFloat2D(const std::string& s, float fallback = 0.0f) {
    try { return std::stof(s); } catch (...) { return fallback; }
}

int parseInt2D(const std::string& s, int fallback = 0) {
    try { return std::stoi(s); } catch (...) { return fallback; }
}

bool parseBool2D(const std::string& s, bool fallback = false) {
    if (s == "1" || s == "true") return true;
    if (s == "0" || s == "false") return false;
    return fallback;
}

Node2DKind parseKind2D(const std::string& s) {
    if (s == "Sprite2D")             return Node2DKind::Sprite2D;
    if (s == "AnimatedSprite2D")     return Node2DKind::AnimatedSprite2D;
    if (s == "TileMapLayer")         return Node2DKind::TileMapLayer;
    if (s == "Parallax2D")           return Node2DKind::Parallax2D;
    if (s == "Polygon2D")            return Node2DKind::Polygon2D;
    if (s == "Line2D")               return Node2DKind::Line2D;
    if (s == "CanvasGroup")          return Node2DKind::CanvasGroup;
    if (s == "CharacterBody2D")      return Node2DKind::CharacterBody2D;
    if (s == "Area2D")               return Node2DKind::Area2D;
    if (s == "PointLight2D")         return Node2DKind::PointLight2D;
    if (s == "DirectionalLight2D")   return Node2DKind::DirectionalLight2D;
    if (s == "LightOccluder2D")      return Node2DKind::LightOccluder2D;
    if (s == "NavigationRegion2D")   return Node2DKind::NavigationRegion2D;
    if (s == "NavigationObstacle2D") return Node2DKind::NavigationObstacle2D;
    if (s == "RemoteTransform2D")    return Node2DKind::RemoteTransform2D;
    if (s == "Camera2D")             return Node2DKind::Camera2D;
    if (s == "UIControlContainer")   return Node2DKind::UIControlContainer;
    if (s == "VFX2DEmitter")         return Node2DKind::VFX2DEmitter;
    return Node2DKind::Node2D;
}

std::string serializePoints(const std::vector<core::Vec2>& pts) {
    std::ostringstream oss;
    oss << std::setprecision(4);
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (i > 0) oss << ';';
        oss << pts[i].x << ',' << pts[i].y;
    }
    return oss.str();
}

std::vector<core::Vec2> deserializePoints(const std::string& str) {
    std::vector<core::Vec2> pts;
    std::size_t start = 0;
    while (start < str.size()) {
        const std::size_t semi = str.find(';', start);
        const std::string tok = (semi == std::string::npos) ? str.substr(start) : str.substr(start, semi - start);
        if (const auto comma = tok.find(','); comma != std::string::npos) {
            pts.push_back({parseFloat2D(tok.substr(0, comma)), parseFloat2D(tok.substr(comma + 1))});
        }
        if (semi == std::string::npos) break;
        start = semi + 1;
    }
    return pts;
}

} // namespace

Scene2DService::Scene2DService() {
    populateDefault2DScene();
}

void Scene2DService::clear() {
    m_nodes.clear();
    m_order.clear();
    m_areaOverlaps.clear();
    m_tileMap.clear();
    m_nextNumericId = 1;
    m_activeCameraId = {};
}

void Scene2DService::populateDefault2DScene() {
    clear();
    m_tileMap.populateDemoPlatformerMap();

    const core::Node2DId rootId = createNode2D(Node2DKind::Node2D, "Level2D_Root", {}, {{0.0f, 0.0f}});

    // Parallax Background Layer
    const core::Node2DId bgId = createNode2D(Node2DKind::Parallax2D, "SkyHills_Parallax2D", rootId, {{0.0f, 0.0f}, 0.0f, {1.0f, 1.0f}, -10, false});
    if (auto* bg = findNode2DMutable(bgId)) {
        bg->parallaxScrollScale = {0.35f, 0.2f};
        bg->sizePx = {1200.0f, 340.0f};
        bg->modulate = {54, 72, 102, 220};
    }

    // TileMapLayer
    createNode2D(Node2DKind::TileMapLayer, "WorldTileMap", rootId, {{0.0f, 0.0f}, 0.0f, {1.0f, 1.0f}, -2, false});

    // CharacterBody2D Player with @export script + AnimatedSprite2D child
    const core::Node2DId playerId = createNode2D(
        Node2DKind::CharacterBody2D,
        "Player2D",
        rootId,
        {{160.0f, 440.0f}, 0.0f, {1.0f, 1.0f}, 2, true}
    );
    if (auto* pl = findNode2DMutable(playerId)) {
        pl->sizePx = {30.0f, 46.0f};
        pl->modulate = {236, 152, 66, 255};
        pl->animatorControllerName = "Player2D_AC";
        pl->scriptSource =
            "@export var patrol_speed: float = 55.0\n"
            "@export var active_clip: String = \"Run\"\n"
            "\n"
            "func _ready():\n"
            "    play_anim(\"Idle\")\n"
            "    print(\"Player2D _ready() executed!\")\n"
            "\n"
            "func _process(dt):\n"
            "    velocity.x = patrol_speed\n"
            "    move_and_slide()\n";
        pl->scriptExportValues["patrol_speed"] = "55.0";
        pl->scriptExportValues["active_clip"] = "Run";
    }

    const core::Node2DId animId = createNode2D(
        Node2DKind::AnimatedSprite2D,
        "PlayerSprite",
        playerId,
        {{0.0f, 0.0f}, 0.0f, {1.0f, 1.0f}, 3, false}
    );
    if (auto* anim = findNode2DMutable(animId)) {
        anim->sizePx = {32.0f, 48.0f};
        anim->animClips = {{"Idle", 4, 6.0f}, {"Run", 6, 12.0f}, {"Jump", 2, 8.0f}};
        anim->skinBones = {{"Spine", {0.0f, -12.0f}, 0.0f}, {"Head", {0.0f, -24.0f}, 0.0f}};
        anim->nineSliceEnabled = true;
    }

    // RemoteTransform2D syncing Camera2D decoupled from CharacterBody2D
    const core::Node2DId camId = createNode2D(Node2DKind::Camera2D, "MainCamera2D", rootId, {{420.0f, 340.0f}});
    if (auto* cam = findNode2DMutable(camId)) {
        cam->pixelPerfectCamera = false;
        cam->cinemachinePriority = 15;
    }
    m_activeCameraId = camId;
    m_blendedCameraCenterPx = {420.0f, 340.0f};

    const core::Node2DId remoteId = createNode2D(Node2DKind::RemoteTransform2D, "CameraFollowRemote", playerId, {{0.0f, -40.0f}});
    if (auto* rt = findNode2DMutable(remoteId)) {
        rt->remoteTargetId = camId;
    }

    // Area2D Low-Gravity Zone
    const core::Node2DId areaId = createNode2D(Node2DKind::Area2D, "LowGravJumpArea2D", rootId, {{380.0f, 430.0f}});
    if (auto* ar = findNode2DMutable(areaId)) {
        ar->sizePx = {110.0f, 96.0f};
        ar->overrideLocalGravity = true;
        ar->localGravityPx = 220.0f;
        ar->areaSignalName = "OnArea2DEntered";
        ar->modulate = {76, 175, 224, 110};
    }

    // PointLight2D + LightOccluder2D
    const core::Node2DId lightId = createNode2D(Node2DKind::PointLight2D, "TorchLight2D", rootId, {{320.0f, 360.0f}});
    if (auto* lt = findNode2DMutable(lightId)) {
        lt->modulate = {255, 200, 110, 255};
        lt->lightRadiusPx = 240.0f;
        lt->lightEnergy = 1.2f;
    }
    const core::Node2DId occId = createNode2D(Node2DKind::LightOccluder2D, "PillarOccluder2D", rootId, {{450.0f, 510.0f}});
    if (auto* occ = findNode2DMutable(occId)) {
        occ->polyPoints = {{-20.0f, -64.0f}, {20.0f, -64.0f}, {20.0f, 64.0f}, {-20.0f, 64.0f}};
        occ->modulate = {42, 46, 56, 255};
    }

    // Polygon2D & Line2D
    const core::Node2DId polyId = createNode2D(Node2DKind::Polygon2D, "CrystalPolygon2D", rootId, {{690.0f, 390.0f}});
    if (auto* po = findNode2DMutable(polyId)) {
        po->polyPoints = {{0.0f, -34.0f}, {30.0f, 0.0f}, {16.0f, 36.0f}, {-16.0f, 36.0f}, {-30.0f, 0.0f}};
        po->modulate = {104, 212, 232, 220};
    }

    const core::Node2DId lineId = createNode2D(Node2DKind::Line2D, "LaserBeamLine2D", rootId, {{540.0f, 290.0f}});
    if (auto* ln = findNode2DMutable(lineId)) {
        ln->polyPoints = {{0.0f, 0.0f}, {70.0f, -24.0f}, {140.0f, 12.0f}};
        ln->lineWidth = 4.0f;
        ln->modulate = {245, 92, 92, 255};
    }

    // Control Container UI Preview
    const core::Node2DId uiId = createNode2D(Node2DKind::UIControlContainer, "HUD_VBoxContainer", rootId, {{20.0f, 20.0f}, 0.0f, {1.0f, 1.0f}, 50, false});
    if (auto* ui = findNode2DMutable(uiId)) {
        ui->sizePx = {210.0f, 48.0f};
        ui->uiLayoutMode = "VBoxContainer";
        ui->uiThemeLabel = "DarkCryTheme.tres";
        ui->uiSampleText = "HP: 100 | Coins: 3";
    }
}

core::Node2DId Scene2DService::createNode2D(
    Node2DKind kind,
    const std::string& name,
    core::Node2DId parentId,
    const core::Transform2D& tf,
    core::Node2DId forcedId
) {
    core::Node2DId id = forcedId;
    if (!id.isValid()) {
        id = core::Node2DId{m_nextNumericId++};
    } else if (id.value >= m_nextNumericId) {
        m_nextNumericId = id.value + 1;
    }
    if (m_nodes.contains(id)) return id;

    Node2DRecord rec;
    rec.id = id;
    rec.parentId = (parentId.isValid() && m_nodes.contains(parentId)) ? parentId : core::Node2DId{};
    rec.kind = kind;
    rec.name = name.empty() ? (toString(kind) + "_" + std::to_string(id.value)) : name;
    rec.transform = tf;

    if (kind == Node2DKind::Polygon2D || kind == Node2DKind::LightOccluder2D) {
        rec.polyPoints = {{-28.0f, -28.0f}, {28.0f, -28.0f}, {28.0f, 28.0f}, {-28.0f, 28.0f}};
    } else if (kind == Node2DKind::Line2D) {
        rec.polyPoints = {{0.0f, 0.0f}, {80.0f, 0.0f}, {130.0f, -32.0f}};
    } else if (kind == Node2DKind::AnimatedSprite2D) {
        rec.animClips = {{"Idle", 4, 6.0f}, {"Run", 6, 12.0f}};
    }

    m_nodes.emplace(id, std::move(rec));
    m_order.push_back(id);
    return id;
}

bool Scene2DService::destroyNode2D(core::Node2DId id) {
    if (!m_nodes.contains(id)) return false;
    // Destroy children recursively first
    std::vector<core::Node2DId> kids;
    for (const auto& r : childrenOf(id)) kids.push_back(r.id);
    for (core::Node2DId kid : kids) destroyNode2D(kid);

    m_areaOverlaps.erase(id);
    std::erase(m_order, id);
    m_nodes.erase(id);
    if (m_activeCameraId == id) m_activeCameraId = {};
    return true;
}

bool Scene2DService::wouldCreateCycle(core::Node2DId id, core::Node2DId candidateParent) const {
    core::Node2DId cur = candidateParent;
    int guard = 0;
    while (cur.isValid() && guard++ < 256) {
        if (cur == id) return true;
        auto it = m_nodes.find(cur);
        if (it == m_nodes.end()) break;
        cur = it->second.parentId;
    }
    return false;
}

bool Scene2DService::reparentNode2D(core::Node2DId id, core::Node2DId newParentId) {
    auto it = m_nodes.find(id);
    if (it == m_nodes.end()) return false;
    if (newParentId.isValid() && (!m_nodes.contains(newParentId) || wouldCreateCycle(id, newParentId))) {
        return false;
    }
    it->second.parentId = newParentId;
    return true;
}

std::optional<Node2DRecord> Scene2DService::getNode2D(core::Node2DId id) const {
    auto it = m_nodes.find(id);
    if (it == m_nodes.end()) return std::nullopt;
    return it->second;
}

Node2DRecord* Scene2DService::findNode2DMutable(core::Node2DId id) {
    auto it = m_nodes.find(id);
    return (it != m_nodes.end()) ? &it->second : nullptr;
}

std::vector<Node2DRecord> Scene2DService::allNodes() const {
    std::vector<Node2DRecord> out;
    out.reserve(m_order.size());
    for (core::Node2DId id : m_order) {
        if (auto it = m_nodes.find(id); it != m_nodes.end()) {
            out.push_back(it->second);
        }
    }
    return out;
}

std::vector<Node2DRecord> Scene2DService::childrenOf(core::Node2DId parentId) const {
    std::vector<Node2DRecord> out;
    for (core::Node2DId id : m_order) {
        if (auto it = m_nodes.find(id); it != m_nodes.end() && it->second.parentId == parentId) {
            out.push_back(it->second);
        }
    }
    return out;
}

WorldTransform2D Scene2DService::computeWorldTransform2D(core::Node2DId id) const {
    WorldTransform2D world{};
    if (!id.isValid()) return world;

    std::vector<const Node2DRecord*> chain;
    chain.reserve(16);
    std::unordered_set<core::Node2DId> visited;
    core::Node2DId current = id;
    while (current.isValid() && chain.size() < 128) {
        if (!visited.insert(current).second) break; // Defensive against corrupted scene files.
        const auto it = m_nodes.find(current);
        if (it == m_nodes.end()) break;
        chain.push_back(&it->second);
        current = it->second.parentId;
    }

    const auto rotate = [](core::Vec2 value, float degrees) {
        const float radians = degrees * 0.01745329251994329577f;
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return core::Vec2{value.x * c - value.y * s, value.x * s + value.y * c};
    };

    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const auto& local = (*it)->transform;
        core::Vec2 scaledOffset{local.positionPx.x * world.scale.x,
                                local.positionPx.y * world.scale.y};
        world.positionPx = world.positionPx + rotate(scaledOffset, world.rotationDeg);
        world.rotationDeg += local.rotationDeg;
        world.scale.x *= local.scale.x;
        world.scale.y *= local.scale.y;
        world.zIndex += local.zIndex;
        world.ySortEnabled = world.ySortEnabled || local.ySortEnabled;
    }
    return world;
}

core::Vec2 Scene2DService::transformPointToWorldPx(core::Node2DId id, core::Vec2 localPointPx) const {
    const auto world = computeWorldTransform2D(id);
    const core::Vec2 scaled{localPointPx.x * world.scale.x, localPointPx.y * world.scale.y};
    const float radians = world.rotationDeg * 0.01745329251994329577f;
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return world.positionPx + core::Vec2{scaled.x * c - scaled.y * s,
                                         scaled.x * s + scaled.y * c};
}

core::Vec2 Scene2DService::computeWorldPositionPx(core::Node2DId id) const {
    return computeWorldTransform2D(id).positionPx;
}

core::Rect2D Scene2DService::computeWorldAabbPx(core::Node2DId id) const {
    const auto found = m_nodes.find(id);
    if (found == m_nodes.end()) return {};
    const auto world = computeWorldTransform2D(id);
    const float radians = world.rotationDeg * 0.01745329251994329577f;
    const float c = std::abs(std::cos(radians));
    const float s = std::abs(std::sin(radians));
    const float halfWidth = std::abs(found->second.sizePx.x * world.scale.x) * 0.5f;
    const float halfHeight = std::abs(found->second.sizePx.y * world.scale.y) * 0.5f;
    const float extentX = c * halfWidth + s * halfHeight;
    const float extentY = s * halfWidth + c * halfHeight;
    return {world.positionPx.x - extentX, world.positionPx.y - extentY,
            extentX * 2.0f, extentY * 2.0f};
}

bool Scene2DService::setWorldPositionPx(core::Node2DId id, core::Vec2 worldPosition) {
    auto* node = findNode2DMutable(id);
    if (!node) return false;
    if (!node->parentId.isValid()) {
        node->transform.positionPx = worldPosition;
        return true;
    }
    const auto parent = computeWorldTransform2D(node->parentId);
    if (std::abs(parent.scale.x) < 1e-8f || std::abs(parent.scale.y) < 1e-8f) return false;
    const core::Vec2 delta = worldPosition - parent.positionPx;
    const float radians = -parent.rotationDeg * 0.01745329251994329577f;
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    const core::Vec2 unrotated{delta.x * c - delta.y * s, delta.x * s + delta.y * c};
    node->transform.positionPx = {unrotated.x / parent.scale.x, unrotated.y / parent.scale.y};
    return true;
}

float Scene2DService::computeEffectiveAlpha(core::Node2DId id) const {
    float alpha = 1.0f;
    core::Node2DId cur = id;
    int guard = 0;
    while (cur.isValid() && guard++ < 128) {
        auto it = m_nodes.find(cur);
        if (it == m_nodes.end()) break;
        if (it->second.kind == Node2DKind::CanvasGroup || cur == id) {
            alpha *= std::clamp(static_cast<float>(it->second.modulate.a) / 255.0f, 0.0f, 1.0f);
        }
        cur = it->second.parentId;
    }
    return alpha;
}

std::vector<core::Node2DId> Scene2DService::drawOrderSorted() const {
    struct SortUnit {
        int layerOrder{};
        std::string layer;
        std::uint64_t group{};
        bool explicitGroup{};
        float depth{};
        int minOrder{};
        std::size_t stableOrder{};
        std::vector<core::Node2DId> members;
    };

    const auto nodeDepth = [&](const Node2DRecord& node) {
        const auto world = computeWorldTransform2D(node.id);
        core::Vec2 point = world.positionPx;
        if (node.spriteSortPoint == SpriteSortPoint::Pivot)
            point = transformPointToWorldPx(node.id, node.spritePivotPx);
        if (m_transparencySortMode == TransparencySortMode::CustomAxis)
            return point.x * m_customSortAxis.x + point.y * m_customSortAxis.y +
                   m_customSortAxis.z * static_cast<float>(world.zIndex);
        if (m_transparencySortMode == TransparencySortMode::Perspective)
            return static_cast<float>(world.zIndex) + point.y * 0.001f;
        return point.y;
    };

    std::vector<SortUnit> units;
    units.reserve(m_order.size());
    std::unordered_map<std::string, std::size_t> unitByKey;
    unitByKey.reserve(m_order.size());

    for (std::size_t insertion = 0; insertion < m_order.size(); ++insertion) {
        const auto id = m_order[insertion];
        const auto found = m_nodes.find(id);
        if (found == m_nodes.end()) continue;
        const auto& node = found->second;
        const auto layerIt = m_sortingLayers.find(node.sortingLayer);
        const int layerOrder = layerIt == m_sortingLayers.end() ? 0 : layerIt->second;
        const bool explicitGroup = node.sortingGroup != 0;
        const std::string key = node.sortingLayer + '\x1f' +
            (explicitGroup ? ("g:" + std::to_string(node.sortingGroup))
                           : ("n:" + std::to_string(node.id.value)));

        auto [unitIt, inserted] = unitByKey.emplace(key, units.size());
        if (inserted) {
            SortUnit unit;
            unit.layerOrder = layerOrder;
            unit.layer = node.sortingLayer;
            unit.group = explicitGroup ? node.sortingGroup : node.id.value;
            unit.explicitGroup = explicitGroup;
            unit.minOrder = node.orderInLayer;
            unit.stableOrder = insertion;
            units.push_back(std::move(unit));
        }
        auto& unit = units[unitIt->second];
        unit.depth += nodeDepth(node);
        unit.minOrder = std::min(unit.minOrder, node.orderInLayer);
        unit.members.push_back(id);
    }

    for (auto& unit : units) {
        if (!unit.members.empty()) unit.depth /= static_cast<float>(unit.members.size());
        std::stable_sort(unit.members.begin(), unit.members.end(), [&](core::Node2DId left, core::Node2DId right) {
            const auto& a = m_nodes.at(left);
            const auto& b = m_nodes.at(right);
            if (a.orderInLayer != b.orderInLayer) return a.orderInLayer < b.orderInLayer;
            const auto wa = computeWorldTransform2D(left);
            const auto wb = computeWorldTransform2D(right);
            if (wa.zIndex != wb.zIndex) return wa.zIndex < wb.zIndex;
            const float da = nodeDepth(a);
            const float db = nodeDepth(b);
            if (da != db) return da < db;
            return false; // stable_sort preserves scene insertion order for exact ties.
        });
    }

    std::stable_sort(units.begin(), units.end(), [](const SortUnit& a, const SortUnit& b) {
        if (a.layerOrder != b.layerOrder) return a.layerOrder < b.layerOrder;
        if (a.layer != b.layer) return a.layer < b.layer;
        if (a.minOrder != b.minOrder) return a.minOrder < b.minOrder;
        if (a.depth != b.depth) return a.depth < b.depth;
        return a.stableOrder < b.stableOrder;
    });

    std::vector<core::Node2DId> sorted;
    sorted.reserve(m_order.size());
    for (const auto& unit : units)
        sorted.insert(sorted.end(), unit.members.begin(), unit.members.end());
    return sorted;
}

bool Scene2DService::setNode2DPosition(core::Node2DId id, const core::Vec2& posPx) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->transform.positionPx = posPx;
    return true;
}

bool Scene2DService::setNode2DVisible(core::Node2DId id, bool visible) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->visible = visible;
    return true;
}

bool Scene2DService::setNode2DTransform(core::Node2DId id, const core::Transform2D& tf) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->transform = tf;
    return true;
}

bool Scene2DService::setNode2DScript(core::Node2DId id, const std::string& scriptSource) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->scriptSource = scriptSource;
    for (const auto& ev : core::Script2DVM::parseExports(scriptSource)) {
        if (!n->scriptExportValues.contains(ev.name)) {
            n->scriptExportValues[ev.name] = ev.defaultValueStr;
        }
    }
    return true;
}

bool Scene2DService::setNode2DScriptExport(core::Node2DId id, const std::string& varName, const std::string& value) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->scriptExportValues[varName] = value;
    return true;
}

bool Scene2DService::playSpriteAnim(core::Node2DId id, const std::string& clipName) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->activeAnimClip = clipName;
    n->currentAnimFrame = 0;
    n->animTimerSec = 0.0f;
    if (n->spriteFrames) {
        const auto* clip = n->spriteFrames->find(clipName);
        if (!clip) return false;
        animation::sprite::play(*clip, n->spritePlayer, true);
    }
    return true;
}

bool Scene2DService::stopSpriteAnim(core::Node2DId id) {
    auto* n = findNode2DMutable(id);
    if (n == nullptr) return false;
    n->activeAnimClip.clear();
    n->animTimerSec = 0.0f;
    return true;
}

bool Scene2DService::assignSpriteFrames(core::Node2DId id, std::shared_ptr<animation::sprite::SpriteFrames> frames, std::string path) {
    auto* n = findNode2DMutable(id);
    if (!n || !frames || !frames->validate()) return false;
    n->spriteFrames = std::move(frames);
    n->spriteFramesPath = std::move(path);
    if (!n->spriteFrames->clips.empty()) return playSpriteAnim(id, n->spriteFrames->clips.front().name);
    return true;
}

bool Scene2DService::loadSpriteFrames(core::Node2DId id, const std::string& path, std::string* error) {
    std::ifstream in(core::pathFromUtf8(path), std::ios::binary);
    if (!in) { if (error) *error = "cannot open SpriteFrames: " + path; return false; }
    std::ostringstream bytes; bytes << in.rdbuf();
    auto frames = std::make_shared<animation::sprite::SpriteFrames>();
    if (!animation::sprite::SpriteFrames::fromJson(bytes.str(), *frames, error)) return false;
    return assignSpriteFrames(id, std::move(frames), path);
}

bool Scene2DService::setNodeSorting(core::Node2DId id, const std::string& layer, int order, SpriteSortPoint point, core::Vec2 pivotPx, std::uint64_t group) {
    auto* n = findNode2DMutable(id); if (!n || layer.empty()) return false;
    if (!m_sortingLayers.contains(layer)) m_sortingLayers[layer] = int(m_sortingLayers.size()) * 10;
    n->sortingLayer=layer; n->orderInLayer=order; n->spriteSortPoint=point; n->spritePivotPx=pivotPx; n->sortingGroup=group; return true;
}
void Scene2DService::setSortingLayerOrder(const std::string& name,int order) { if(!name.empty())m_sortingLayers[name]=order; }
void Scene2DService::setTransparencySortMode(TransparencySortMode mode,core::Vec3 axis) { m_transparencySortMode=mode; m_customSortAxis=axis; }
std::vector<SortingLayer2D> Scene2DService::sortingLayers() const { std::vector<SortingLayer2D> out;for(auto&[n,o]:m_sortingLayers)out.push_back({n,o});std::sort(out.begin(),out.end(),[](auto&a,auto&b){return a.order==b.order?a.name<b.name:a.order<b.order;});return out; }

void Scene2DService::resolveHorizontalTileCollisions(core::Node2DId bodyId, float previousWorldX) {
    auto* body = findNode2DMutable(bodyId);
    if (!body) return;
    const float tileSize = static_cast<float>(m_tileMap.tileSizePx());
    const core::Rect2D bounds = computeWorldAabbPx(bodyId);
    const core::Vec2 worldPosition = computeWorldPositionPx(bodyId);
    const float halfWidth = bounds.w * 0.5f;

    const int minCx = static_cast<int>(std::floor((bounds.x + 1.0f) / tileSize));
    const int maxCx = static_cast<int>(std::floor((bounds.x + bounds.w - 1.0f) / tileSize));
    const int minCy = static_cast<int>(std::floor((bounds.y + 2.0f) / tileSize));
    const int maxCy = static_cast<int>(std::floor((bounds.y + bounds.h - 2.0f) / tileSize));

    for (int cy = minCy; cy <= maxCy; ++cy) {
        for (int cx = minCx; cx <= maxCx; ++cx) {
            const TileCell2D cell = m_tileMap.getTile(cx, cy);
            if (!cell.physicsSolid || cell.oneWayPlatform) continue;
            const float tileLeft = static_cast<float>(cx) * tileSize;
            const float tileRight = tileLeft + tileSize;
            const float correctedX = worldPosition.x >= previousWorldX
                ? tileLeft - halfWidth : tileRight + halfWidth;
            if (setWorldPositionPx(bodyId, {correctedX, worldPosition.y})) body->velocityPx.x = 0.0f;
            return;
        }
    }
}

void Scene2DService::resolveVerticalTileCollisions(core::Node2DId bodyId, float previousWorldY) {
    auto* body = findNode2DMutable(bodyId);
    if (!body) return;
    const float tileSize = static_cast<float>(m_tileMap.tileSizePx());
    const core::Rect2D bounds = computeWorldAabbPx(bodyId);
    const core::Vec2 worldPosition = computeWorldPositionPx(bodyId);
    const float halfHeight = bounds.h * 0.5f;
    const float halfWidth = bounds.w * 0.5f;

    const int minCx = static_cast<int>(std::floor((bounds.x + 2.0f) / tileSize));
    const int maxCx = static_cast<int>(std::floor((bounds.x + bounds.w - 2.0f) / tileSize));
    const int minCy = static_cast<int>(std::floor((bounds.y + 1.0f) / tileSize));
    const int maxCy = static_cast<int>(std::floor((bounds.y + bounds.h - 1.0f) / tileSize));
    (void)halfWidth;
    body->onFloor = false;

    for (int cy = minCy; cy <= maxCy; ++cy) {
        for (int cx = minCx; cx <= maxCx; ++cx) {
            const TileCell2D cell = m_tileMap.getTile(cx, cy);
            if (!cell.physicsSolid) continue;

            const float tileTop = static_cast<float>(cy) * tileSize;
            const float tileBottom = tileTop + tileSize;
            if (cell.oneWayPlatform) {
                // Only block downward motion when feet were above the platform.
                if (body->velocityPx.y >= 0.0f && previousWorldY + halfHeight <= tileTop + 6.0f) {
                    if (setWorldPositionPx(bodyId, {worldPosition.x, tileTop - halfHeight})) {
                        body->velocityPx.y = 0.0f;
                        body->onFloor = true;
                    }
                }
                continue;
            }

            const float correctedY = body->velocityPx.y >= 0.0f
                ? tileTop - halfHeight : tileBottom + halfHeight;
            if (setWorldPositionPx(bodyId, {worldPosition.x, correctedY})) {
                body->velocityPx.y = 0.0f;
                body->onFloor = body->velocityPx.y == 0.0f && correctedY < worldPosition.y;
            }
            return;
        }
    }
}

bool Scene2DService::moveAndSlide2D(core::Node2DId id, const core::Vec2& velocityPxPerSec, float deltaSec) {
    auto* body = findNode2DMutable(id);
    if (body == nullptr) return false;
    const float dt = std::clamp(deltaSec, 0.0f, 0.05f);
    body->velocityPx = velocityPxPerSec;

    const core::Vec2 startWorld = computeWorldPositionPx(id);
    if (!setWorldPositionPx(id, {startWorld.x + body->velocityPx.x * dt, startWorld.y})) return false;
    resolveHorizontalTileCollisions(id, startWorld.x);

    const core::Vec2 afterHorizontal = computeWorldPositionPx(id);
    if (!setWorldPositionPx(id, {afterHorizontal.x, afterHorizontal.y + body->velocityPx.y * dt})) return false;
    resolveVerticalTileCollisions(id, afterHorizontal.y);
    return true;
}

void Scene2DService::trigger2DStartScripts() {
#if defined(IRRCRY_ENABLE_SCRIPTING) && IRRCRY_ENABLE_SCRIPTING
    for (core::Node2DId id : m_order) {
        auto* n = findNode2DMutable(id);
        if (n == nullptr || n->scriptSource.empty()) continue;

        core::ScriptExecutionHost host;
        host.selfId = n->id;
        host.positionPx = n->transform.positionPx;
        host.rotationDeg = n->transform.rotationDeg;
        host.velocityPx = n->velocityPx;
        host.onFloor = n->onFloor;
        host.playAnim = [&](const std::string& clip) { playSpriteAnim(id, clip); };
        host.emitSignal = [&](const std::string& sig, const std::string& payload) {
            if (m_eventCallback) m_eventCallback(sig, id, {}, payload);
        };
        host.logPrint = [](const std::string& msg) {
            core::Logger::instance().info("[Script2D] " + msg);
        };

        core::Script2DVM::executeLifecycleFunction(n->scriptSource, "_ready", 0.0f, n->scriptExportValues, host);
        n->transform.positionPx = host.positionPx;
        n->transform.rotationDeg = host.rotationDeg;
        n->velocityPx = host.velocityPx;
    }
#endif
}

void Scene2DService::advanceSpriteAnimations(float deltaSec) {
    const float dt = std::clamp(deltaSec, 0.0f, 0.05f);
    if (dt <= 0.0f) return;
    for (auto id : m_order) {
        auto& node = m_nodes.at(id);
        if (!node.spriteFrames) continue;
        if (const auto* clip = node.spriteFrames->find(node.activeAnimClip)) {
            animation::sprite::advance(*clip, node.spritePlayer, dt, [&](const std::string& event) {
                if (m_spriteEventCallback) m_spriteEventCallback(id, event);
            });
            node.currentAnimFrame = node.spritePlayer.frame;
            node.animTimerSec = node.spritePlayer.accumulator;
        }
    }
}

void Scene2DService::step2DSimulation(float deltaSec, bool integrateCharacterBodies) {
    const float dt = std::clamp(deltaSec, 0.0f, 0.05f);
    if (dt <= 0.0f) return;
    advanceSpriteAnimations(dt);

    const float globalGravity = core::CVarSystem::instance().getFloat("p_2dGravity", 980.0f);

    // 1. Check Area2D Overlaps & Local Gravity Overrides
    std::unordered_map<core::Node2DId, float> gravityOverrides;
    std::vector<core::Node2DId> areas;
    std::vector<core::Node2DId> bodies;
    for (core::Node2DId id : m_order) {
        const auto& n = m_nodes.at(id);
        if (!n.visible) continue;
        if (n.kind == Node2DKind::Area2D) areas.push_back(id);
        else if (n.kind == Node2DKind::CharacterBody2D) bodies.push_back(id);
    }

    for (core::Node2DId areaId : areas) {
        const auto& area = m_nodes.at(areaId);
        const core::Rect2D aRect = computeWorldAabbPx(areaId);
        std::unordered_set<core::Node2DId> insideNow;

        for (core::Node2DId bodyId : bodies) {
            const core::Rect2D bRect = computeWorldAabbPx(bodyId);
            if (aRect.intersects(bRect)) {
                insideNow.insert(bodyId);
                if (area.overrideLocalGravity) {
                    gravityOverrides[bodyId] = area.localGravityPx;
                }
            }
        }

        auto& prev = m_areaOverlaps[areaId];
        for (core::Node2DId entering : insideNow) {
            if (!prev.contains(entering) && m_eventCallback) {
                m_eventCallback(area.areaSignalName, areaId, entering, "Enter");
            }
        }
        for (core::Node2DId exiting : prev) {
            if (!insideNow.contains(exiting) && m_eventCallback) {
                m_eventCallback(area.areaSignalName, areaId, exiting, "Exit");
            }
        }
        prev = std::move(insideNow);
    }

    // 2. Run Scripts (_process) + Gravity + moveAndSlide2D on CharacterBody2D
    for (core::Node2DId id : m_order) {
        Node2DRecord* n = findNode2DMutable(id);
        if (n == nullptr || !n->visible) continue;

#if defined(IRRCRY_ENABLE_SCRIPTING) && IRRCRY_ENABLE_SCRIPTING
        if (!n->scriptSource.empty()) {
            core::ScriptExecutionHost host;
            host.selfId = n->id;
            host.positionPx = n->transform.positionPx;
            host.rotationDeg = n->transform.rotationDeg;
            host.velocityPx = n->velocityPx;
            host.onFloor = n->onFloor;
            host.playAnim = [&](const std::string& clip) { playSpriteAnim(id, clip); };
            host.emitSignal = [&](const std::string& sig, const std::string& payload) {
                if (m_eventCallback) m_eventCallback(sig, id, {}, payload);
            };
            host.logPrint = [](const std::string& msg) {
                core::Logger::instance().info("[Script2D] " + msg);
            };

            core::Script2DVM::executeLifecycleFunction(n->scriptSource, "_process", dt, n->scriptExportValues, host);
            n->transform.positionPx = host.positionPx;
            n->transform.rotationDeg = host.rotationDeg;
            n->velocityPx = host.velocityPx;
        }
#endif

        if (n->kind == Node2DKind::CharacterBody2D) {
            if (integrateCharacterBodies) {
                const float effG = gravityOverrides.contains(id)
                    ? gravityOverrides[id]
                    : (globalGravity * n->gravityScale);
                n->velocityPx.y += effG * dt;
                moveAndSlide2D(id, n->velocityPx, dt);
            }

            // Sync Animator Controller if bound
            if (!n->animatorControllerName.empty()) {
                if (auto* ac = core::UnityWorkflowManager::instance().findAnimator(n->animatorControllerName)) {
                    ac->setFloat("Speed", std::abs(n->velocityPx.x));
                    ac->setFloat("OnGround", n->onFloor ? 1.0f : 0.0f);
                    const std::string nextClip = ac->evaluate(dt);
                    for (const auto& kid : childrenOf(id)) {
                        if (kid.kind == Node2DKind::AnimatedSprite2D && kid.activeAnimClip != nextClip) {
                            playSpriteAnim(kid.id, nextClip);
                        }
                    }
                }
            }
        }
    }

    // 3. Advance AnimatedSprite2D Frames
    for (core::Node2DId id : m_order) {
        Node2DRecord* n = findNode2DMutable(id);
        if (n == nullptr || n->kind != Node2DKind::AnimatedSprite2D) continue;
        for (const auto& clip : n->animClips) {
            if (clip.clipName == n->activeAnimClip && clip.fps > 0.1f && clip.frameCount > 0) {
                n->animTimerSec += dt;
                const float frameDur = 1.0f / clip.fps;
                if (n->animTimerSec >= frameDur) {
                    n->animTimerSec -= frameDur;
                    n->currentAnimFrame = (n->currentAnimFrame + 1) % clip.frameCount;
                }
                break;
            }
        }
    }

    // 4. RemoteTransform2D Sync (decoupled hierarchy)
    for (core::Node2DId id : m_order) {
        const auto& rt = m_nodes.at(id);
        if (rt.kind == Node2DKind::RemoteTransform2D && rt.remoteTargetId.isValid()) {
            const core::Vec2 worldPos = computeWorldPositionPx(id);
            if (auto* target = findNode2DMutable(rt.remoteTargetId)) {
                target->transform.positionPx = worldPos;
            }
        }
    }

    // 5. Cinemachine-style Virtual Camera Smooth Blending
    if (m_activeCameraId.isValid()) {
        if (auto camOpt = getNode2D(m_activeCameraId)) {
            const core::Vec2 target = computeWorldPositionPx(m_activeCameraId);
            const float alpha = std::clamp(dt * 8.0f, 0.0f, 1.0f);
            m_blendedCameraCenterPx.x += (target.x - m_blendedCameraCenterPx.x) * alpha;
            m_blendedCameraCenterPx.y += (target.y - m_blendedCameraCenterPx.y) * alpha;
            if (camOpt->pixelPerfectCamera || core::CVarSystem::instance().getBool("r_2dPixelPerfect", false)) {
                m_blendedCameraCenterPx.x = std::round(m_blendedCameraCenterPx.x);
                m_blendedCameraCenterPx.y = std::round(m_blendedCameraCenterPx.y);
            }
        }
    }
}

std::vector<core::Rect2D> Scene2DService::collectNavObstaclesPx() const {
    std::vector<core::Rect2D> out;
    for (core::Node2DId id : m_order) {
        const auto& n = m_nodes.at(id);
        if (n.kind == Node2DKind::NavigationObstacle2D && n.visible) {
            out.push_back(computeWorldAabbPx(id));
        }
    }
    return out;
}

void Scene2DService::setActiveCamera2D(core::Node2DId camId, float /*blendSec*/) {
    if (m_nodes.contains(camId)) {
        m_activeCameraId = camId;
    }
}

core::Vec2 Scene2DService::activeCameraCenterPx() const {
    return m_blendedCameraCenterPx;
}

std::pair<std::string, float> Scene2DService::pickRandomizedAudio(const AudioRandomizerSpec& spec) {
    if (spec.triggerPool.empty()) return {"", 1.0f};
    m_rngState ^= (m_rngState << 13);
    m_rngState ^= (m_rngState >> 17);
    m_rngState ^= (m_rngState << 5);

    const std::size_t idx = m_rngState % spec.triggerPool.size();
    const float t = static_cast<float>(m_rngState & 0xFFFFu) / 65535.0f;
    const float pitch = spec.pitchMin + (spec.pitchMax - spec.pitchMin) * t;
    return {spec.triggerPool[idx], pitch};
}

core::Node2DId Scene2DService::pickNode2DAtWorldPx(const core::Vec2& worldPx) const {
    const auto sorted = drawOrderSorted();
    for (auto it = sorted.rbegin(); it != sorted.rend(); ++it) {
        const auto& n = m_nodes.at(*it);
        if (!n.visible || n.kind == Node2DKind::TileMapLayer || n.kind == Node2DKind::Parallax2D) {
            continue;
        }
        const core::Vec2 pos = computeWorldPositionPx(*it);
        const float hw = std::max(18.0f, n.sizePx.x * 0.5f);
        const float hh = std::max(18.0f, n.sizePx.y * 0.5f);
        if (std::abs(worldPx.x - pos.x) <= hw && std::abs(worldPx.y - pos.y) <= hh) {
            return *it;
        }
    }
    return {};
}

bool Scene2DService::saveTscnToFile(const std::string& filePath, core::Node2DId subtreeRoot, std::string* outError) const {
    std::ofstream file(core::pathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open .tscn file for writing: " + filePath;
        return false;
    }

    auto belongsToSubtree = [&](core::Node2DId id) -> bool {
        if (!subtreeRoot.isValid()) return true;
        core::Node2DId cur = id;
        int guard = 0;
        while (cur.isValid() && guard++ < 128) {
            if (cur == subtreeRoot) return true;
            auto it = m_nodes.find(cur);
            if (it == m_nodes.end()) break;
            cur = it->second.parentId;
        }
        return false;
    };

    std::ostringstream oss;
    oss << std::setprecision(4);
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<GodotTscnScene version=\"4\">\n";
    oss << "  <TileMap tiles=\"" << escapeXml2D(m_tileMap.serializeTiles()) << "\" />\n";
    oss << "  <Nodes>\n";
    for (core::Node2DId id : m_order) {
        if (!belongsToSubtree(id)) continue;
        const auto& n = m_nodes.at(id);
        oss << "    <Node2D id=\"" << n.id.value
            << "\" parentId=\"" << n.parentId.value
            << "\" kind=\"" << toString(n.kind)
            << "\" name=\"" << escapeXml2D(n.name)
            << "\" visible=\"" << (n.visible ? 1 : 0)
            << "\" px=\"" << n.transform.positionPx.x
            << "\" py=\"" << n.transform.positionPx.y
            << "\" rot=\"" << n.transform.rotationDeg
            << "\" sx=\"" << n.transform.scale.x
            << "\" sy=\"" << n.transform.scale.y
            << "\" z=\"" << n.transform.zIndex
            << "\" ySort=\"" << (n.transform.ySortEnabled ? 1 : 0)
            << "\" w=\"" << n.sizePx.x
            << "\" h=\"" << n.sizePx.y
            << "\" cr=\"" << n.modulate.r << "\" cg=\"" << n.modulate.g << "\" cb=\"" << n.modulate.b << "\" ca=\"" << n.modulate.a
            << "\" tex=\"" << escapeXml2D(n.texturePath)
            << "\" spriteFrames=\"" << escapeXml2D(n.spriteFramesPath)
            << "\" sortingLayer=\"" << escapeXml2D(n.sortingLayer)
            << "\" orderInLayer=\"" << n.orderInLayer
            << "\" sortPoint=\"" << int(n.spriteSortPoint)
            << "\" pivotX=\"" << n.spritePivotPx.x << "\" pivotY=\"" << n.spritePivotPx.y
            << "\" sortingGroup=\"" << n.sortingGroup
            << "\" norm=\"" << escapeXml2D(n.normalMapPath)
            << "\" points=\"" << escapeXml2D(serializePoints(n.polyPoints))
            << "\" script=\"" << escapeXml2D(n.scriptSource) << "\" />\n";
    }
    oss << "  </Nodes>\n";
    oss << "</GodotTscnScene>\n";

    const std::string data = oss.str();
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return file.good();
}

core::Node2DId Scene2DService::instantiateTscnFromFile(
    const std::string& filePath,
    core::Node2DId targetParent,
    const core::Vec2& offsetPx,
    std::string* outError
) {
    std::ifstream file(core::pathFromUtf8(filePath), std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open .tscn file: " + filePath;
        return {};
    }
    std::ostringstream buf;
    buf << file.rdbuf();
    const std::string content = buf.str();
    if (content.find("<GodotTscnScene") == std::string::npos) {
        if (outError) *outError = "Invalid .tscn scene file.";
        return {};
    }

    auto readAttr = [](const std::string& tag, const std::string& key) -> std::string {
        const std::string pat = key + "=\"";
        const std::size_t pos = tag.find(pat);
        if (pos == std::string::npos) return "";
        const std::size_t start = pos + pat.size();
        const std::size_t end = tag.find('"', start);
        if (end == std::string::npos) return "";
        return unescapeXml2D(tag.substr(start, end - start));
    };

    if (!targetParent.isValid()) {
        // Replace entire tilemap when loading root .tscn scene
        const std::size_t tmPos = content.find("<TileMap ");
        if (tmPos != std::string::npos) {
            const std::size_t tmEnd = content.find("/>", tmPos);
            if (tmEnd != std::string::npos) {
                const std::string tmTag = content.substr(tmPos, tmEnd - tmPos + 2);
                const std::string tiles = readAttr(tmTag, "tiles");
                if (!tiles.empty()) m_tileMap.deserializeTiles(tiles);
            }
        }
    }

    std::unordered_map<std::uint64_t, core::Node2DId> oldToNew;
    core::Node2DId firstSpawned;

    std::size_t cursor = 0;
    while ((cursor = content.find("<Node2D ", cursor)) != std::string::npos) {
        const std::size_t endTag = content.find("/>", cursor);
        if (endTag == std::string::npos) break;
        const std::string tag = content.substr(cursor, endTag - cursor + 2);
        cursor = endTag + 2;

        std::uint64_t oldId = 0;
        std::uint64_t oldParent = 0;
        const std::string oldIdStr = readAttr(tag, "id");
        const std::string oldParStr = readAttr(tag, "parentId");
        std::from_chars(oldIdStr.data(), oldIdStr.data() + oldIdStr.size(), oldId);
        std::from_chars(oldParStr.data(), oldParStr.data() + oldParStr.size(), oldParent);

        core::Node2DId mappedParent = targetParent;
        if (oldParent != 0 && oldToNew.contains(oldParent)) {
            mappedParent = oldToNew[oldParent];
        }

        core::Transform2D tf;
        tf.positionPx = {parseFloat2D(readAttr(tag, "px")), parseFloat2D(readAttr(tag, "py"))};
        if (mappedParent == targetParent) {
            tf.positionPx = tf.positionPx + offsetPx;
        }
        tf.rotationDeg = parseFloat2D(readAttr(tag, "rot"));
        tf.scale = {parseFloat2D(readAttr(tag, "sx"), 1.0f), parseFloat2D(readAttr(tag, "sy"), 1.0f)};
        tf.zIndex = parseInt2D(readAttr(tag, "z"));
        tf.ySortEnabled = parseBool2D(readAttr(tag, "ySort"));

        const core::Node2DId newId = createNode2D(
            parseKind2D(readAttr(tag, "kind")),
            readAttr(tag, "name"),
            mappedParent,
            tf
        );
        if (!firstSpawned.isValid()) firstSpawned = newId;
        oldToNew[oldId] = newId;

        if (auto* rec = findNode2DMutable(newId)) {
            rec->visible = parseBool2D(readAttr(tag, "visible"), true);
            rec->sizePx = {parseFloat2D(readAttr(tag, "w"), 48.0f), parseFloat2D(readAttr(tag, "h"), 48.0f)};
            rec->modulate = {
                parseInt2D(readAttr(tag, "cr"), 255),
                parseInt2D(readAttr(tag, "cg"), 255),
                parseInt2D(readAttr(tag, "cb"), 255),
                parseInt2D(readAttr(tag, "ca"), 255)
            };
            rec->texturePath = readAttr(tag, "tex");
            rec->spriteFramesPath = readAttr(tag, "spriteFrames");
            rec->sortingLayer = readAttr(tag, "sortingLayer").empty() ? "Default" : readAttr(tag, "sortingLayer");
            rec->orderInLayer = parseInt2D(readAttr(tag, "orderInLayer"));
            rec->spriteSortPoint = parseInt2D(readAttr(tag, "sortPoint")) == 1 ? SpriteSortPoint::Pivot : SpriteSortPoint::Center;
            rec->spritePivotPx = {parseFloat2D(readAttr(tag, "pivotX")), parseFloat2D(readAttr(tag, "pivotY"))};
            { std::uint64_t group = 0; const auto gs=readAttr(tag,"sortingGroup"); if(!gs.empty()) std::from_chars(gs.data(),gs.data()+gs.size(),group); rec->sortingGroup=group; }
            if (!rec->spriteFramesPath.empty()) (void)loadSpriteFrames(newId, rec->spriteFramesPath, nullptr);
            rec->normalMapPath = readAttr(tag, "norm");
            rec->polyPoints = deserializePoints(readAttr(tag, "points"));
            setNode2DScript(newId, readAttr(tag, "script"));
            rec->instancedTscnPath = filePath;
        }
    }

    return firstSpawned;
}

} // namespace irrcry::engine
