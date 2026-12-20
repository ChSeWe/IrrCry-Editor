#include "graph/NodeRegistry.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace irrcry::graph {
namespace {
constexpr float kEpsilon = 1.0e-6f;

float safeDivide(float a, float b) noexcept { return std::abs(b) > kEpsilon ? a / b : 0.0f; }
float clamp01(float value) noexcept { return std::clamp(value, 0.0f, 1.0f); }
float smoothStep(float edge0, float edge1, float value) noexcept {
    if (std::abs(edge1 - edge0) <= kEpsilon) return value < edge0 ? 0.0f : 1.0f;
    const float t = clamp01((value - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}
float vecLength(const core::Vec3& v) noexcept { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
float dot(const core::Vec3& a, const core::Vec3& b) noexcept { return a.x*b.x + a.y*b.y + a.z*b.z; }
core::Vec3 cross(const core::Vec3& a, const core::Vec3& b) noexcept {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
core::Vec3 hadamard(const core::Vec3& a, const core::Vec3& b) noexcept {
    return {a.x*b.x, a.y*b.y, a.z*b.z};
}
core::Vec3 normalize(const core::Vec3& v) noexcept {
    const float len = vecLength(v);
    return len > kEpsilon ? v * (1.0f / len) : core::Vec3{};
}
core::Vec3 rotateEuler(const core::Vec3& v, const core::Vec3& degrees) noexcept {
    constexpr float degToRad = 0.01745329251994329577f;
    const float sx = std::sin(degrees.x * degToRad), cx = std::cos(degrees.x * degToRad);
    const float sy = std::sin(degrees.y * degToRad), cy = std::cos(degrees.y * degToRad);
    const float sz = std::sin(degrees.z * degToRad), cz = std::cos(degrees.z * degToRad);
    const core::Vec3 rx{v.x, v.y*cx-v.z*sx, v.y*sx+v.z*cx};
    const core::Vec3 ry{rx.x*cy+rx.z*sy, rx.y, -rx.x*sy+rx.z*cy};
    return {ry.x*cz-ry.y*sz, ry.x*sz+ry.y*cz, ry.z};
}

NodeDescriptor descriptor(std::string id, std::string title, std::string category,
                          std::string description, std::vector<PortSpec> inputs,
                          std::vector<PortSpec> outputs, NodeExecuteCallback callback) {
    NodeDescriptor result;
    result.typeId = std::move(id);
    result.title = std::move(title);
    result.category = std::move(category);
    result.description = std::move(description);
    result.isPureDataNode = true;
    result.inputs = std::move(inputs);
    result.outputs = std::move(outputs);
    result.execute = std::move(callback);
    return result;
}

void addUnaryFloat(NodeRegistry& registry, const char* id, const char* title,
                   const char* description, const std::function<float(float)>& fn) {
    registry.registerNode(descriptor(id, title, "Math", description,
        {PortSpec::floating("Value", 0.0f)}, {PortSpec::floating("Result", 0.0f)},
        [fn](NodeExecutionContext& c) {
            const float result = fn(c.getInput("Value").asFloat());
            c.setOutput("Result", PortValue::makeFloat(std::isfinite(result) ? result : 0.0f));
        }));
}

std::vector<PortSpec> vectorPairInputs() {
    return {PortSpec::vec3("A", {}), PortSpec::vec3("B", {})};
}
} // namespace

void registerAdvancedMathNodes(NodeRegistry& registry) {
    addUnaryFloat(registry, "Math:Absolute", "Absolute", "Absolute value of a scalar.", [](float v) { return std::abs(v); });
    addUnaryFloat(registry, "Math:Floor", "Floor", "Round toward negative infinity.", [](float v) { return std::floor(v); });
    addUnaryFloat(registry, "Math:Ceil", "Ceil", "Round toward positive infinity.", [](float v) { return std::ceil(v); });
    addUnaryFloat(registry, "Math:Round", "Round", "Round to the nearest integer.", [](float v) { return std::round(v); });
    addUnaryFloat(registry, "Math:SquareRoot", "Square Root", "Square root; negative inputs return zero.", [](float v) { return std::sqrt(std::max(0.0f, v)); });
    addUnaryFloat(registry, "Math:Fraction", "Fraction", "Fractional part in the range [0, 1).", [](float v) { return v - std::floor(v); });
    addUnaryFloat(registry, "Math:Sign", "Sign", "Returns -1, 0 or 1.", [](float v) { return static_cast<float>((v > 0.0f) - (v < 0.0f)); });
    addUnaryFloat(registry, "Math:Sine", "Sine", "Sine of an angle in radians.", [](float v) { return std::sin(v); });
    addUnaryFloat(registry, "Math:Cosine", "Cosine", "Cosine of an angle in radians.", [](float v) { return std::cos(v); });
    addUnaryFloat(registry, "Math:Tangent", "Tangent", "Tangent of an angle in radians.", [](float v) { return std::tan(v); });

    registry.registerNode(descriptor("Math:Power", "Power", "Math", "Raises A to the power B.",
        {PortSpec::floating("A", 1.0f), PortSpec::floating("B", 1.0f)}, {PortSpec::floating("Result", 1.0f)},
        [](NodeExecutionContext& c) { const float r=std::pow(c.getInput("A").asFloat(),c.getInput("B").asFloat()); c.setOutput("Result",PortValue::makeFloat(std::isfinite(r)?r:0.0f)); }));
    registry.registerNode(descriptor("Math:Modulo", "Modulo", "Math", "Floating-point remainder; zero divisor returns zero.",
        {PortSpec::floating("A",0.0f),PortSpec::floating("B",1.0f)},{PortSpec::floating("Result",0.0f)},
        [](NodeExecutionContext& c){const float a=c.getInput("A").asFloat(),b=c.getInput("B").asFloat();c.setOutput("Result",PortValue::makeFloat(std::abs(b)>kEpsilon?std::fmod(a,b):0.0f));}));
    registry.registerNode(descriptor("Math:Minimum", "Minimum", "Math", "Smaller of A and B.",
        {PortSpec::floating("A",0.0f),PortSpec::floating("B",0.0f)},{PortSpec::floating("Result",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeFloat(std::min(c.getInput("A").asFloat(),c.getInput("B").asFloat())));}));
    registry.registerNode(descriptor("Math:Maximum", "Maximum", "Math", "Larger of A and B.",
        {PortSpec::floating("A",0.0f),PortSpec::floating("B",0.0f)},{PortSpec::floating("Result",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeFloat(std::max(c.getInput("A").asFloat(),c.getInput("B").asFloat())));}));
    registry.registerNode(descriptor("Math:Clamp", "Clamp", "Math", "Clamp a value between Minimum and Maximum.",
        {PortSpec::floating("Value",0.0f),PortSpec::floating("Minimum",0.0f),PortSpec::floating("Maximum",1.0f)},{PortSpec::floating("Result",0.0f)},
        [](NodeExecutionContext& c){const float lo=c.getInput("Minimum").asFloat(),hi=c.getInput("Maximum").asFloat();c.setOutput("Result",PortValue::makeFloat(std::clamp(c.getInput("Value").asFloat(),std::min(lo,hi),std::max(lo,hi))));}));
    registry.registerNode(descriptor("Math:Lerp", "Linear Interpolate", "Math", "Linear interpolation between A and B using factor T.",
        {PortSpec::floating("A",0.0f),PortSpec::floating("B",1.0f),PortSpec::floating("T",0.5f)},{PortSpec::floating("Result",0.5f)},
        [](NodeExecutionContext& c){const float a=c.getInput("A").asFloat(),b=c.getInput("B").asFloat(),t=c.getInput("T").asFloat();c.setOutput("Result",PortValue::makeFloat(a+(b-a)*t));}));
    registry.registerNode(descriptor("Math:SmoothStep", "Smooth Step", "Math", "Cubic Hermite interpolation between Edge0 and Edge1.",
        {PortSpec::floating("Edge0",0.0f),PortSpec::floating("Edge1",1.0f),PortSpec::floating("Value",0.5f)},{PortSpec::floating("Result",0.5f)},
        [](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeFloat(smoothStep(c.getInput("Edge0").asFloat(),c.getInput("Edge1").asFloat(),c.getInput("Value").asFloat())));}));
    registry.registerNode(descriptor("Math:MapRange", "Map Range", "Math", "Map a value from one interval into another.",
        {PortSpec::floating("Value",0.5f),PortSpec::floating("From Min",0.0f),PortSpec::floating("From Max",1.0f),PortSpec::floating("To Min",0.0f),PortSpec::floating("To Max",1.0f)},{PortSpec::floating("Result",0.5f)},
        [](NodeExecutionContext& c){const float v=c.getInput("Value").asFloat(),a=c.getInput("From Min").asFloat(),b=c.getInput("From Max").asFloat(),t=safeDivide(v-a,b-a);c.setOutput("Result",PortValue::makeFloat(c.getInput("To Min").asFloat()+(c.getInput("To Max").asFloat()-c.getInput("To Min").asFloat())*t));}));
    registry.registerNode(descriptor("Math:Atan2", "Arctangent 2", "Math", "Four-quadrant arctangent in radians.",
        {PortSpec::floating("Y",0.0f),PortSpec::floating("X",1.0f)},{PortSpec::floating("Angle",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Angle",PortValue::makeFloat(std::atan2(c.getInput("Y").asFloat(),c.getInput("X").asFloat())));}));

    registry.registerNode(descriptor("Vector:Add", "Vector Add", "Vector", "Component-wise vector addition.", vectorPairInputs(), {PortSpec::vec3("Vector",{})},
        [](NodeExecutionContext& c){c.setOutput("Vector",PortValue::makeVec3(c.getInput("A").asVec3()+c.getInput("B").asVec3()));}));
    registry.registerNode(descriptor("Vector:Subtract", "Vector Subtract", "Vector", "Component-wise vector subtraction.", vectorPairInputs(), {PortSpec::vec3("Vector",{})},
        [](NodeExecutionContext& c){c.setOutput("Vector",PortValue::makeVec3(c.getInput("A").asVec3()-c.getInput("B").asVec3()));}));
    registry.registerNode(descriptor("Vector:Multiply", "Vector Multiply", "Vector", "Component-wise vector multiplication.", vectorPairInputs(), {PortSpec::vec3("Vector",{})},
        [](NodeExecutionContext& c){const auto a=c.getInput("A").asVec3(),b=c.getInput("B").asVec3();c.setOutput("Vector",PortValue::makeVec3(hadamard(a,b)));}));
    registry.registerNode(descriptor("Vector:Scale", "Vector Scale", "Vector", "Multiply a vector by a scalar.",
        {PortSpec::vec3("Vector",{1,1,1}),PortSpec::floating("Scale",1.0f)},{PortSpec::vec3("Result",{1,1,1})},
        [](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeVec3(c.getInput("Vector").asVec3()*c.getInput("Scale").asFloat()));}));
    registry.registerNode(descriptor("Vector:Dot", "Dot Product", "Vector", "Dot product of two vectors.", vectorPairInputs(), {PortSpec::floating("Value",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Value",PortValue::makeFloat(dot(c.getInput("A").asVec3(),c.getInput("B").asVec3())));}));
    registry.registerNode(descriptor("Vector:Cross", "Cross Product", "Vector", "Cross product of two vectors.", vectorPairInputs(), {PortSpec::vec3("Vector",{})},
        [](NodeExecutionContext& c){c.setOutput("Vector",PortValue::makeVec3(cross(c.getInput("A").asVec3(),c.getInput("B").asVec3())));}));
    registry.registerNode(descriptor("Vector:Normalize", "Normalize", "Vector", "Return a unit vector; zero vector stays zero.",
        {PortSpec::vec3("Vector",{})},{PortSpec::vec3("Normalized",{})},
        [](NodeExecutionContext& c){c.setOutput("Normalized",PortValue::makeVec3(normalize(c.getInput("Vector").asVec3())));}));
    registry.registerNode(descriptor("Vector:Length", "Vector Length", "Vector", "Euclidean length of a vector.",
        {PortSpec::vec3("Vector",{})},{PortSpec::floating("Length",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Length",PortValue::makeFloat(vecLength(c.getInput("Vector").asVec3())));}));
    registry.registerNode(descriptor("Vector:Distance", "Vector Distance", "Vector", "Distance between two points.", vectorPairInputs(), {PortSpec::floating("Distance",0.0f)},
        [](NodeExecutionContext& c){c.setOutput("Distance",PortValue::makeFloat(vecLength(c.getInput("A").asVec3()-c.getInput("B").asVec3())));}));
    registry.registerNode(descriptor("Vector:Reflect", "Reflect", "Vector", "Reflect an incident vector around a normalized normal.",
        {PortSpec::vec3("Incident",{0,-1,0}),PortSpec::vec3("Normal",{0,1,0})},{PortSpec::vec3("Reflected",{0,1,0})},
        [](NodeExecutionContext& c){const auto i=c.getInput("Incident").asVec3(),n=normalize(c.getInput("Normal").asVec3());c.setOutput("Reflected",PortValue::makeVec3(i-n*(2.0f*dot(i,n))));}));
    registry.registerNode(descriptor("Vector:Project", "Project", "Vector", "Project vector A onto vector B.", vectorPairInputs(), {PortSpec::vec3("Projected",{})},
        [](NodeExecutionContext& c){const auto a=c.getInput("A").asVec3(),b=c.getInput("B").asVec3();c.setOutput("Projected",PortValue::makeVec3(b*safeDivide(dot(a,b),dot(b,b))));}));
    registry.registerNode(descriptor("Vector:Divide", "Vector Divide", "Vector", "Safe component-wise division; near-zero divisors produce zero components.", vectorPairInputs(), {PortSpec::vec3("Result",{})},
        [](NodeExecutionContext& c){const auto a=c.getInput("A").asVec3(),b=c.getInput("B").asVec3();c.setOutput("Result",PortValue::makeVec3({safeDivide(a.x,b.x),safeDivide(a.y,b.y),safeDivide(a.z,b.z)}));}));
    registry.registerNode(descriptor("Vector:Angle", "Vector Angle", "Vector", "Unsigned angle between vectors in radians; zero-length input returns zero.", vectorPairInputs(), {PortSpec::floating("Radians",0)},
        [](NodeExecutionContext& c){const auto a=c.getInput("A").asVec3(),b=c.getInput("B").asVec3();const float d=vecLength(a)*vecLength(b);c.setOutput("Radians",PortValue::makeFloat(d>kEpsilon?std::acos(std::clamp(dot(a,b)/d,-1.0f,1.0f)):0.0f));}));
    registry.registerNode(descriptor("Vector:ClampLength", "Clamp Vector Length", "Vector", "Clamp vector magnitude to a non-negative maximum.", {PortSpec::vec3("Vector",{}),PortSpec::floating("Maximum",1.0f)}, {PortSpec::vec3("Result",{})},
        [](NodeExecutionContext& c){const auto v=c.getInput("Vector").asVec3();const float len=vecLength(v),limit=std::max(0.0f,c.getInput("Maximum").asFloat());c.setOutput("Result",PortValue::makeVec3(len>limit&&len>kEpsilon?v*(limit/len):v));}));

    auto addVec2Binary = [&](const char* id,const char* title,const std::function<core::Vec2(core::Vec2,core::Vec2)>& fn){registry.registerNode(descriptor(id,title,"Vector2","Component-wise Vector2 operation.",{PortSpec::vec2("A",{}),PortSpec::vec2("B",{})},{PortSpec::vec2("Result",{})},[fn](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeVec2(fn(c.getInput("A").asVec2(),c.getInput("B").asVec2())));}));};
    addVec2Binary("Vector2:Add","Vector2 Add",[](auto a,auto b){return a+b;});
    addVec2Binary("Vector2:Subtract","Vector2 Subtract",[](auto a,auto b){return a-b;});
    addVec2Binary("Vector2:Multiply","Vector2 Multiply",[](auto a,auto b){return core::Vec2{a.x*b.x,a.y*b.y};});
    addVec2Binary("Vector2:Divide","Vector2 Divide",[](auto a,auto b){return core::Vec2{safeDivide(a.x,b.x),safeDivide(a.y,b.y)};});
    registry.registerNode(descriptor("Vector2:Dot","Vector2 Dot","Vector2","Dot product of two 2D vectors.",{PortSpec::vec2("A",{}),PortSpec::vec2("B",{})},{PortSpec::floating("Value",0)},[](NodeExecutionContext& c){auto a=c.getInput("A").asVec2(),b=c.getInput("B").asVec2();c.setOutput("Value",PortValue::makeFloat(a.x*b.x+a.y*b.y));}));
    registry.registerNode(descriptor("Vector2:Length","Vector2 Length","Vector2","Euclidean length.",{PortSpec::vec2("Vector",{})},{PortSpec::floating("Length",0)},[](NodeExecutionContext& c){auto v=c.getInput("Vector").asVec2();c.setOutput("Length",PortValue::makeFloat(std::sqrt(v.x*v.x+v.y*v.y)));}));
    registry.registerNode(descriptor("Vector2:Normalize","Vector2 Normalize","Vector2","Normalize a 2D vector; zero remains zero.",{PortSpec::vec2("Vector",{})},{PortSpec::vec2("Result",{})},[](NodeExecutionContext& c){auto v=c.getInput("Vector").asVec2();const float n=std::sqrt(v.x*v.x+v.y*v.y);c.setOutput("Result",PortValue::makeVec2(n>kEpsilon?v*(1.0f/n):core::Vec2{}));}));
    registry.registerNode(descriptor("Vector2:Rotate","Vector2 Rotate","Vector2","Rotate a 2D vector by an angle in radians.",{PortSpec::vec2("Vector",{1,0}),PortSpec::floating("Angle",0)},{PortSpec::vec2("Result",{1,0})},[](NodeExecutionContext& c){auto v=c.getInput("Vector").asVec2();const float a=c.getInput("Angle").asFloat(),co=std::cos(a),si=std::sin(a);c.setOutput("Result",PortValue::makeVec2({v.x*co-v.y*si,v.x*si+v.y*co}));}));

    auto addVec4Binary = [&](const char* id,const char* title,const std::function<core::Vec4(core::Vec4,core::Vec4)>& fn){registry.registerNode(descriptor(id,title,"Vector4","Component-wise Vector4 operation.",{PortSpec::vec4("A",{}),PortSpec::vec4("B",{})},{PortSpec::vec4("Result",{})},[fn](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeVec4(fn(c.getInput("A").asVec4(),c.getInput("B").asVec4())));}));};
    addVec4Binary("Vector4:Add","Vector4 Add",[](auto a,auto b){return core::Vec4{a.x+b.x,a.y+b.y,a.z+b.z,a.w+b.w};});
    addVec4Binary("Vector4:Subtract","Vector4 Subtract",[](auto a,auto b){return core::Vec4{a.x-b.x,a.y-b.y,a.z-b.z,a.w-b.w};});
    addVec4Binary("Vector4:Multiply","Vector4 Multiply",[](auto a,auto b){return core::Vec4{a.x*b.x,a.y*b.y,a.z*b.z,a.w*b.w};});
    addVec4Binary("Vector4:Divide","Vector4 Divide",[](auto a,auto b){return core::Vec4{safeDivide(a.x,b.x),safeDivide(a.y,b.y),safeDivide(a.z,b.z),safeDivide(a.w,b.w)};});
    registry.registerNode(descriptor("Vector4:Dot","Vector4 Dot","Vector4","Dot product of two four-component vectors.",{PortSpec::vec4("A",{}),PortSpec::vec4("B",{})},{PortSpec::floating("Value",0)},[](NodeExecutionContext& c){auto a=c.getInput("A").asVec4(),b=c.getInput("B").asVec4();c.setOutput("Value",PortValue::makeFloat(a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w));}));
    registry.registerNode(descriptor("Vector4:Lerp","Vector4 Lerp","Vector4","Interpolate between two four-component vectors.",{PortSpec::vec4("A",{}),PortSpec::vec4("B",{}),PortSpec::floating("Factor",0.5f)},{PortSpec::vec4("Result",{})},[](NodeExecutionContext& c){auto a=c.getInput("A").asVec4(),b=c.getInput("B").asVec4();const float t=std::clamp(c.getInput("Factor").asFloat(),0.0f,1.0f);c.setOutput("Result",PortValue::makeVec4({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t}));}));

    registry.registerNode(descriptor("Geometry:TranslatePosition", "Translate Position", "Geometry", "Offset a geometry point or position by a translation vector.",
        {PortSpec::vec3("Position",{}),PortSpec::vec3("Translation",{})},{PortSpec::vec3("Position",{})},
        [](NodeExecutionContext& c){c.setOutput("Position",PortValue::makeVec3(c.getInput("Position").asVec3()+c.getInput("Translation").asVec3()));}));
    registry.registerNode(descriptor("Geometry:ScalePosition", "Scale Position", "Geometry", "Scale a position around the origin, component by component.",
        {PortSpec::vec3("Position",{}),PortSpec::vec3("Scale",{1,1,1})},{PortSpec::vec3("Position",{})},
        [](NodeExecutionContext& c){c.setOutput("Position",PortValue::makeVec3(hadamard(c.getInput("Position").asVec3(),c.getInput("Scale").asVec3())));}));
    registry.registerNode(descriptor("Geometry:RotatePosition", "Rotate Position (Euler)", "Geometry", "Rotate a point using XYZ Euler angles in degrees.",
        {PortSpec::vec3("Position",{}),PortSpec::vec3("Rotation",{})},{PortSpec::vec3("Position",{})},
        [](NodeExecutionContext& c){c.setOutput("Position",PortValue::makeVec3(rotateEuler(c.getInput("Position").asVec3(),c.getInput("Rotation").asVec3())));}));
    registry.registerNode(descriptor("Geometry:PointInRadius", "Point In Radius", "Geometry", "Tests whether a point is within a radius of an origin.",
        {PortSpec::vec3("Point",{}),PortSpec::vec3("Center",{}),PortSpec::floating("Radius",1.0f)},{PortSpec::boolean("Inside",false),PortSpec::floating("Distance",0.0f)},
        [](NodeExecutionContext& c){const float d=vecLength(c.getInput("Point").asVec3()-c.getInput("Center").asVec3());c.setOutput("Distance",PortValue::makeFloat(d));c.setOutput("Inside",PortValue::makeBool(d<=std::max(0.0f,c.getInput("Radius").asFloat())));}));

    // Extended scalar library, implemented as finite-safe pure data nodes.
    addUnaryFloat(registry, "Math:ArcSine", "Arc Sine", "Inverse sine in radians; input is clamped to [-1, 1].", [](float v){return std::asin(std::clamp(v,-1.0f,1.0f));});
    addUnaryFloat(registry, "Math:ArcCosine", "Arc Cosine", "Inverse cosine in radians; input is clamped to [-1, 1].", [](float v){return std::acos(std::clamp(v,-1.0f,1.0f));});
    addUnaryFloat(registry, "Math:ArcTangent", "Arc Tangent", "Inverse tangent in radians.", [](float v){return std::atan(v);});
    addUnaryFloat(registry, "Math:Exponential", "Exponential", "Natural exponential, clamped to a finite float range.", [](float v){return std::exp(std::clamp(v,-80.0f,80.0f));});
    addUnaryFloat(registry, "Math:Logarithm", "Natural Logarithm", "Natural logarithm; non-positive values return zero.", [](float v){return v>0.0f?std::log(v):0.0f;});
    addUnaryFloat(registry, "Math:Log2", "Log Base 2", "Base-2 logarithm; non-positive values return zero.", [](float v){return v>0.0f?std::log2(v):0.0f;});
    addUnaryFloat(registry, "Math:InverseSquareRoot", "Inverse Square Root", "One divided by square root; non-positive values return zero.", [](float v){return v>0.0f?1.0f/std::sqrt(v):0.0f;});
    addUnaryFloat(registry, "Math:Truncate", "Truncate", "Discard the fractional part toward zero.", [](float v){return std::trunc(v);});
    addUnaryFloat(registry, "Math:RadiansToDegrees", "Radians to Degrees", "Convert radians to degrees.", [](float v){return v*57.29577951308232f;});
    addUnaryFloat(registry, "Math:DegreesToRadians", "Degrees to Radians", "Convert degrees to radians.", [](float v){return v*0.01745329251994329577f;});
    auto binary = [&](const char* id,const char* title,const char* desc,const std::function<float(float,float)>& fn) {
        registry.registerNode(descriptor(id,title,"Math",desc,{PortSpec::floating("A",0),PortSpec::floating("B",0)},{PortSpec::floating("Result",0)},
            [fn](NodeExecutionContext& c){const float v=fn(c.getInput("A").asFloat(),c.getInput("B").asFloat());c.setOutput("Result",PortValue::makeFloat(std::isfinite(v)?v:0.0f));}));
    };
    binary("Math:Add","Add","Add two scalar values.",[](float a,float b){return a+b;});
    binary("Math:Subtract","Subtract","Subtract B from A.",[](float a,float b){return a-b;});
    binary("Math:Multiply","Multiply","Multiply two scalar values.",[](float a,float b){return a*b;});
    binary("Math:Divide","Divide","Divide A by B; a zero divisor returns zero.",[](float a,float b){return safeDivide(a,b);});
    binary("Math:Arctan2","Arctan2","Four-quadrant arctangent using Y and X.",[](float y,float x){return std::atan2(y,x);});
    registry.registerNode(descriptor("Math:MultiplyAdd","Multiply Add","Math","Compute A times B plus C.",
        {PortSpec::floating("A",0),PortSpec::floating("B",1),PortSpec::floating("C",0)},{PortSpec::floating("Result",0)},
        [](NodeExecutionContext& c){c.setOutput("Result",PortValue::makeFloat(c.getInput("A").asFloat()*c.getInput("B").asFloat()+c.getInput("C").asFloat()));}));
    registry.registerNode(descriptor("Math:PingPong","Ping Pong","Math","Repeat a value in a triangular wave with the given positive length.",
        {PortSpec::floating("Value",0),PortSpec::floating("Length",1)},{PortSpec::floating("Result",0)},
        [](NodeExecutionContext& c){const float len=std::abs(c.getInput("Length").asFloat());if(len<=kEpsilon){c.setOutput("Result",PortValue::makeFloat(0));return;}const float t=std::fmod(std::abs(c.getInput("Value").asFloat()),2.0f*len);c.setOutput("Result",PortValue::makeFloat(len-std::abs(t-len)));}));
    registry.registerNode(descriptor("Math:Wrap","Wrap","Math","Wrap a value into the interval [Minimum, Maximum).",
        {PortSpec::floating("Value",0),PortSpec::floating("Minimum",0),PortSpec::floating("Maximum",1)},{PortSpec::floating("Result",0)},
        [](NodeExecutionContext& c){const float a=c.getInput("Minimum").asFloat(),b=c.getInput("Maximum").asFloat(),range=b-a;if(std::abs(range)<=kEpsilon){c.setOutput("Result",PortValue::makeFloat(a));return;}float x=std::fmod(c.getInput("Value").asFloat()-a,range);if(x<0)x+=std::abs(range);c.setOutput("Result",PortValue::makeFloat(a+x));}));
    registry.registerNode(descriptor("Math:Snap","Snap","Math","Snap a scalar to the nearest positive increment.",
        {PortSpec::floating("Value",0),PortSpec::floating("Increment",1)},{PortSpec::floating("Result",0)},
        [](NodeExecutionContext& c){const float step=std::abs(c.getInput("Increment").asFloat());const float v=c.getInput("Value").asFloat();c.setOutput("Result",PortValue::makeFloat(step>kEpsilon?std::round(v/step)*step:v));}));
    registry.registerNode(descriptor("Math:Compare","Compare","Math","Compare two values within an absolute epsilon.",
        {PortSpec::floating("A",0),PortSpec::floating("B",0),PortSpec::floating("Epsilon",0.0001f)},{PortSpec::boolean("Equal",true)},
        [](NodeExecutionContext& c){c.setOutput("Equal",PortValue::makeBool(std::abs(c.getInput("A").asFloat()-c.getInput("B").asFloat())<=std::abs(c.getInput("Epsilon").asFloat())));}));
    registry.registerNode(descriptor("Vector:Refract","Refract","Vector","Compute refraction using an incident vector, normal and relative IOR.",
        {PortSpec::vec3("Incident",{0,-1,0}),PortSpec::vec3("Normal",{0,1,0}),PortSpec::floating("IOR",1.0f)},{PortSpec::vec3("Refracted",{})},
        [](NodeExecutionContext& c){const auto i=c.getInput("Incident").asVec3(),n=normalize(c.getInput("Normal").asVec3());const float eta=c.getInput("IOR").asFloat(),d=dot(n,i),k=1.0f-eta*eta*(1.0f-d*d);c.setOutput("Refracted",PortValue::makeVec3(k<0?core::Vec3{}:(i-n*d)*eta-n*std::sqrt(k)));}));
    registry.registerNode(descriptor("Vector:FaceForward","Face Forward","Vector","Orient a normal to oppose the incident direction.",
        {PortSpec::vec3("Normal",{0,1,0}),PortSpec::vec3("Incident",{0,-1,0}),PortSpec::vec3("Reference",{0,1,0})},{PortSpec::vec3("Result",{0,1,0})},
        [](NodeExecutionContext& c){const auto n=c.getInput("Normal").asVec3(),i=c.getInput("Incident").asVec3(),r=c.getInput("Reference").asVec3();c.setOutput("Result",PortValue::makeVec3(dot(r,i)<0?n:n*-1.0f));}));
    registry.registerNode(descriptor("Quaternion:Normalize","Normalize Quaternion","Quaternion","Normalize a quaternion; invalid zero length becomes identity.",
        {PortSpec::quaternion("Quaternion",{})},{PortSpec::quaternion("Normalized",{})},
        [](NodeExecutionContext& c){auto q=c.getInput("Quaternion").asQuaternion();const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);if(n>kEpsilon)q={q.x/n,q.y/n,q.z/n,q.w/n};else q={};c.setOutput("Normalized",PortValue::makeQuaternion(q));}));
    registry.registerNode(descriptor("Quaternion:Multiply","Multiply Quaternions","Quaternion","Compose two quaternion rotations.",
        {PortSpec::quaternion("A",{}),PortSpec::quaternion("B",{})},{PortSpec::quaternion("Result",{})},
        [](NodeExecutionContext& c){auto a=c.getInput("A").asQuaternion(),b=c.getInput("B").asQuaternion();core::Quat q{a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);if(n>kEpsilon)q={q.x/n,q.y/n,q.z/n,q.w/n};c.setOutput("Result",PortValue::makeQuaternion(q));}));
    registry.registerNode(descriptor("Quaternion:Slerp","Spherical Quaternion Interpolation","Quaternion","Interpolate rotations along the shortest quaternion arc.",
        {PortSpec::quaternion("A",{}),PortSpec::quaternion("B",{}),PortSpec::floating("Factor",0.5f)},{PortSpec::quaternion("Result",{})},
        [](NodeExecutionContext& c){auto a=c.getInput("A").asQuaternion(),b=c.getInput("B").asQuaternion();float t=std::clamp(c.getInput("Factor").asFloat(),0.0f,1.0f);float d=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;if(d<0){b={-b.x,-b.y,-b.z,-b.w};d=-d;}core::Quat q;if(d>0.9995f){q={a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t};}else{const float theta=std::acos(std::clamp(d,-1.0f,1.0f)),sn=std::sin(theta),wa=std::sin((1-t)*theta)/sn,wb=std::sin(t*theta)/sn;q={a.x*wa+b.x*wb,a.y*wa+b.y*wb,a.z*wa+b.z*wb,a.w*wa+b.w*wb};}const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);if(n>kEpsilon)q={q.x/n,q.y/n,q.z/n,q.w/n};c.setOutput("Result",PortValue::makeQuaternion(q));}));
    registry.registerNode(descriptor("Quaternion:RotateVector","Rotate Vector","Quaternion","Rotate a vector by a quaternion.",
        {PortSpec::quaternion("Rotation",{}),PortSpec::vec3("Vector",{1,0,0})},{PortSpec::vec3("Result",{1,0,0})},
        [](NodeExecutionContext& c){auto q=c.getInput("Rotation").asQuaternion();auto v=c.getInput("Vector").asVec3();core::Vec3 u{q.x,q.y,q.z};const float s=q.w;const auto crossUV=core::Vec3{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const auto crossUUV=core::Vec3{u.y*crossUV.z-u.z*crossUV.y,u.z*crossUV.x-u.x*crossUV.z,u.x*crossUV.y-u.y*crossUV.x};c.setOutput("Result",PortValue::makeVec3(v+crossUV*(2*s)+crossUUV*2.0f));}));
}

} // namespace irrcry::graph
