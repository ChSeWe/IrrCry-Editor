#version 430 core
// Attachment 0: RGBA32UI = global triangle id, instance id, material id, valid.
// Attachment 1: RGBA16F = interpolated UV and octahedral world normal.
layout(location = 0) out uvec4 outVisibility;
layout(location = 1) out vec4 outVisibilityAux;

flat in uvec3 vIds;
in vec2 vUv;
in vec3 vWorldNormal;

vec2 octEncode(vec3 n) {
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1e-6);
    vec2 p = n.xy;
    if (n.z < 0.0) p = (1.0 - abs(p.yx)) * sign(p.xy + vec2(1e-8));
    return p * 0.5 + 0.5;
}

void main() {
    outVisibility = uvec4(uint(gl_PrimitiveID) + vIds.z, vIds.x, vIds.y, 1u);
    outVisibilityAux = vec4(vUv, octEncode(normalize(vWorldNormal)));
}
