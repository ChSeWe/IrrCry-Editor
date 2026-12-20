#version 330 core

// GL 3.3 temporal reconstruction pass. It deliberately avoids image load/store,
// SSBOs and compute shaders so Kepler / GL 3.3 hardware can use the fallback.
in vec2 vUv;
out vec4 outColor;

uniform sampler2D uCurrentColor;
uniform sampler2D uHistoryColor;
uniform sampler2D uMotionVectors; // XY displacement in output-resolution UV units.
uniform sampler2D uCurrentDepth;
uniform sampler2D uHistoryDepth;
uniform sampler2D uReactiveMask;
uniform vec2 uSourceTexelSize;
uniform vec2 uOutputTexelSize;
uniform vec2 uCurrentJitterUv;
uniform float uHistoryBlend;
uniform float uDepthThreshold;
uniform float uReactiveScale;
uniform int uHasMotion;
uniform int uHasDepth;
uniform int uHasReactive;

vec3 neighborhoodMin(vec2 uv) {
    vec3 result = vec3(1e20);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            result = min(result, texture(uCurrentColor, uv + vec2(x,y) * uSourceTexelSize).rgb);
    return result;
}
vec3 neighborhoodMax(vec2 uv) {
    vec3 result = vec3(-1e20);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            result = max(result, texture(uCurrentColor, uv + vec2(x,y) * uSourceTexelSize).rgb);
    return result;
}

void main() {
    vec2 sourceUv = clamp(vUv + uCurrentJitterUv, vec2(0.0), vec2(1.0));
    vec4 current = texture(uCurrentColor, sourceUv);
    vec2 motion = uHasMotion != 0 ? texture(uMotionVectors, vUv).xy : vec2(0.0);
    vec2 historyUv = vUv - motion;
    float weight = clamp(uHistoryBlend, 0.0, 0.98);
    if (any(lessThan(historyUv, vec2(0.0))) || any(greaterThan(historyUv, vec2(1.0))))
        weight = 0.0;

    if (uHasDepth != 0 && weight > 0.0) {
        float zNow = texture(uCurrentDepth, sourceUv).r;
        float zOld = texture(uHistoryDepth, historyUv).r;
        float threshold = max(uDepthThreshold, abs(zNow) * 0.02);
        if (abs(zNow - zOld) > threshold) weight = 0.0;
    }
    if (uHasReactive != 0 && weight > 0.0) {
        float reactive = clamp(texture(uReactiveMask, vUv).r * uReactiveScale, 0.0, 1.0);
        weight *= (1.0 - reactive);
    }

    vec4 history = texture(uHistoryColor, historyUv);
    history.rgb = clamp(history.rgb, neighborhoodMin(sourceUv), neighborhoodMax(sourceUv));
    outColor = vec4(mix(current.rgb, history.rgb, weight), current.a);
}
