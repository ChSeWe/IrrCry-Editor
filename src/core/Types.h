#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace irrcry::core {

// -----------------------------------------------------------------------------
// Strongly-Typed Logical Identifiers (Qt-free, Irrlicht-free)
// -----------------------------------------------------------------------------
template <typename Tag>
struct StrongId {
    using ValueType = std::uint64_t;
    static constexpr ValueType InvalidValue = 0;

    ValueType value{InvalidValue};

    constexpr StrongId() noexcept = default;
    constexpr explicit StrongId(ValueType id) noexcept : value(id) {}

    [[nodiscard]] constexpr bool isValid() const noexcept {
        return value != InvalidValue;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return isValid();
    }

    constexpr auto operator<=>(const StrongId&) const noexcept = default;
};

struct EntityTag {};
struct Node2DTag {};
struct LayerTag {};
struct NodeTag {};
struct PortTag {};
struct LinkTag {};
struct ModuleTag {};
struct TokenTag {};

using EntityId = StrongId<EntityTag>;
using Node2DId = StrongId<Node2DTag>;
using LayerId  = StrongId<LayerTag>;
using NodeId   = StrongId<NodeTag>;
using PortId   = StrongId<PortTag>;
using LinkId   = StrongId<LinkTag>;
using ModuleId = StrongId<ModuleTag>;
using TokenId  = StrongId<TokenTag>;

// -----------------------------------------------------------------------------
// Engine-Agnostic Math Types (3D & Native 2D Pixel Space)
// -----------------------------------------------------------------------------
struct Vec2 {
    float x{0.0f};
    float y{0.0f};

    constexpr Vec2() noexcept = default;
    constexpr Vec2(float xVal, float yVal) noexcept
        : x(xVal), y(yVal) {}

    constexpr Vec2 operator+(const Vec2& rhs) const noexcept {
        return {x + rhs.x, y + rhs.y};
    }

    constexpr Vec2 operator-(const Vec2& rhs) const noexcept {
        return {x - rhs.x, y - rhs.y};
    }

    constexpr Vec2 operator*(float scalar) const noexcept {
        return {x * scalar, y * scalar};
    }

    constexpr bool operator==(const Vec2&) const noexcept = default;
};

struct Rect2D {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};

    constexpr bool contains(float px, float py) const noexcept {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }

    constexpr bool intersects(const Rect2D& o) const noexcept {
        return (x < o.x + o.w) && (x + w > o.x) && (y < o.y + o.h) && (y + h > o.y);
    }

    constexpr bool operator==(const Rect2D&) const noexcept = default;
};

struct ColorRGBA {
    int r{255};
    int g{255};
    int b{255};
    int a{255};

    constexpr bool operator==(const ColorRGBA&) const noexcept = default;
};

struct Transform2D {
    Vec2 positionPx{0.0f, 0.0f};
    float rotationDeg{0.0f};
    Vec2 scale{1.0f, 1.0f};
    int zIndex{0};
    bool ySortEnabled{false};

    constexpr bool operator==(const Transform2D&) const noexcept = default;
};

struct Vec3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};

    constexpr Vec3() noexcept = default;
    constexpr Vec3(float xVal, float yVal, float zVal) noexcept
        : x(xVal), y(yVal), z(zVal) {}

    constexpr Vec3 operator+(const Vec3& rhs) const noexcept {
        return {x + rhs.x, y + rhs.y, z + rhs.z};
    }

    constexpr Vec3 operator-(const Vec3& rhs) const noexcept {
        return {x - rhs.x, y - rhs.y, z - rhs.z};
    }

    constexpr Vec3 operator*(float scalar) const noexcept {
        return {x * scalar, y * scalar, z * scalar};
    }

    constexpr bool operator==(const Vec3&) const noexcept = default;
};

struct Vec4 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{0.0f};

    constexpr Vec4() noexcept = default;
    constexpr Vec4(float xVal, float yVal, float zVal, float wVal) noexcept
        : x(xVal), y(yVal), z(zVal), w(wVal) {}
    constexpr bool operator==(const Vec4&) const noexcept = default;
};

struct Quat {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{1.0f};

    constexpr Quat() noexcept = default;
    constexpr Quat(float xVal, float yVal, float zVal, float wVal) noexcept
        : x(xVal), y(yVal), z(zVal), w(wVal) {}

    constexpr bool operator==(const Quat&) const noexcept = default;
};

struct Transform {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 rotationEulerDeg{0.0f, 0.0f, 0.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};

    constexpr bool operator==(const Transform&) const noexcept = default;
};

// -----------------------------------------------------------------------------
// Graph & Editor Domain Enums
// -----------------------------------------------------------------------------
enum class PortDataType : std::uint8_t {
    Exec = 0,
    Bool,
    Int,
    Float,
    Vec3,
    String,
    EntityReference,
    // Appended to preserve the serialized numeric values of legacy graph ports.
    Geometry,
    Vec2,
    Vec4,
    Quaternion
};

enum class PortDirection : std::uint8_t {
    Input = 0,
    Output
};

enum class LogLevel : std::uint8_t {
    Trace = 0,
    Info,
    Warning,
    Error
};

[[nodiscard]] inline std::string toString(PortDataType type) {
    switch (type) {
        case PortDataType::Exec:     return "Exec";
        case PortDataType::Bool:     return "Bool";
        case PortDataType::Int:      return "Int";
        case PortDataType::Float:    return "Float";
        case PortDataType::Vec3:     return "Vec3";
        case PortDataType::String:   return "String";
        case PortDataType::EntityReference: return "EntityId";
        case PortDataType::Geometry: return "Geometry";
        case PortDataType::Vec2: return "Vec2";
        case PortDataType::Vec4: return "Vec4";
        case PortDataType::Quaternion: return "Quaternion";
    }
    return "Unknown";
}

} // namespace irrcry::core

// -----------------------------------------------------------------------------
// std::hash Specializations for StrongId Types
// -----------------------------------------------------------------------------
template <typename Tag>
struct std::hash<irrcry::core::StrongId<Tag>> {
    std::size_t operator()(const irrcry::core::StrongId<Tag>& id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value);
    }
};
