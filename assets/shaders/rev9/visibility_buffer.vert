#version 430 core
layout(location = 0) in vec4 aWorldPosition;
layout(location = 1) in vec4 aWorldNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in uvec4 aIds; // instance, material, triangleBase, reserved.

uniform mat4 uViewProjection;
flat out uvec3 vIds;
out vec2 vUv;
out vec3 vWorldNormal;

void main() {
    gl_Position = uViewProjection * vec4(aWorldPosition.xyz, 1.0);
    vIds = aIds.xyz;
    vUv = aUv;
    vWorldNormal = normalize(aWorldNormal.xyz);
}
