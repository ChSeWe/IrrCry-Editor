#pragma once

#include "core/Types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace irrcry::graph {

/** A renderer-independent triangle mesh value used by procedural geometry nodes. */
struct GeometryData {
    std::vector<core::Vec3> positions;
    std::vector<std::uint32_t> indices; // triangle list
    std::vector<core::Vec3> normals;    // optional per-vertex normals

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::size_t triangleCount() const noexcept { return indices.size() / 3u; }
};

using GeometryPtr = std::shared_ptr<GeometryData>;
using PortVariant = std::variant<
    std::monostate, // Exec
    bool,           // Bool
    std::int64_t,   // Int
    float,          // Float
    core::Vec3,     // Vec3
    std::string,    // String
    core::EntityId, // EntityId
    GeometryPtr,    // Geometry
    core::Vec2,     // Vec2
    core::Vec4,     // Vec4
    core::Quat      // Quaternion
>;

struct PortValue {
    core::PortDataType type{core::PortDataType::Exec};
    PortVariant data{std::monostate{}};

    [[nodiscard]] static PortValue makeDefault(core::PortDataType type);
    [[nodiscard]] static PortValue makeBool(bool v) { return {core::PortDataType::Bool, v}; }
    [[nodiscard]] static PortValue makeInt(std::int64_t v) { return {core::PortDataType::Int, v}; }
    [[nodiscard]] static PortValue makeFloat(float v) { return {core::PortDataType::Float, v}; }
    [[nodiscard]] static PortValue makeVec2(const core::Vec2& v) { return {core::PortDataType::Vec2, v}; }
    [[nodiscard]] static PortValue makeVec3(const core::Vec3& v) { return {core::PortDataType::Vec3, v}; }
    [[nodiscard]] static PortValue makeVec4(const core::Vec4& v) { return {core::PortDataType::Vec4, v}; }
    [[nodiscard]] static PortValue makeQuaternion(const core::Quat& v) { return {core::PortDataType::Quaternion, v}; }
    [[nodiscard]] static PortValue makeGeometry(GeometryPtr v) { return {core::PortDataType::Geometry, std::move(v)}; }
    [[nodiscard]] static PortValue makeString(std::string v) { return {core::PortDataType::String, std::move(v)}; }
    [[nodiscard]] static PortValue makeEntityId(core::EntityId v) { return {core::PortDataType::EntityReference, v}; }

    [[nodiscard]] bool asBool() const;
    [[nodiscard]] std::int64_t asInt() const;
    [[nodiscard]] float asFloat() const;
    [[nodiscard]] core::Vec2 asVec2() const;
    [[nodiscard]] core::Vec3 asVec3() const;
    [[nodiscard]] core::Vec4 asVec4() const;
    [[nodiscard]] core::Quat asQuaternion() const;
    [[nodiscard]] GeometryPtr asGeometry() const;
    [[nodiscard]] std::string asString() const;
    [[nodiscard]] core::EntityId asEntityId() const;

    [[nodiscard]] std::string serializeToString() const;
    [[nodiscard]] static PortValue deserializeFromString(core::PortDataType type, const std::string& text);
};

[[nodiscard]] bool arePortTypesCompatible(core::PortDataType sourceType, core::PortDataType targetType) noexcept;
[[nodiscard]] PortValue convertPortValue(const PortValue& value, core::PortDataType targetType);

} // namespace irrcry::graph
