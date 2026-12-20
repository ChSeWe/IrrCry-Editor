#version 430 core
layout(location = 0) out vec4 outColor;
layout(binding = 0) uniform usampler2D uVisibilityTexture;
layout(binding = 1) uniform sampler2D uVisibilityAux;
layout(binding = 2) uniform sampler2D uAlbedoAtlas;

struct MaterialRecord { vec4 baseColor; vec4 emissiveRoughness; vec4 atlasRect; };
layout(std430, binding = 4) readonly buffer MaterialBuffer { MaterialRecord materials[]; };

uniform ivec2 uVisibilitySize;
uniform uint uMaterialCount;
uniform vec3 uLightDirection;

vec3 octDecode(vec2 e) {
    vec2 f = e * 2.0 - 1.0;
    vec3 n = vec3(f, 1.0 - abs(f.x) - abs(f.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * sign(n.xy + vec2(1e-8));
    return normalize(n);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, uVisibilitySize))) {
        outColor = vec4(0.0);
        return;
    }
    uvec4 id = texelFetch(uVisibilityTexture, pixel, 0);
    if (id.w == 0u || id.z >= uMaterialCount) {
        outColor = vec4(0.035, 0.045, 0.06, 1.0);
        return;
    }
    MaterialRecord material = materials[id.z];
    vec4 aux = texelFetch(uVisibilityAux, pixel, 0);
    vec2 atlasUv = material.atlasRect.xy + aux.rg * material.atlasRect.zw;
    vec4 albedo = texture(uAlbedoAtlas, atlasUv) * material.baseColor;
    vec3 normal = octDecode(aux.ba);
    vec3 lightDir = normalize(uLightDirection);
    float diffuse = max(dot(normal, lightDir), 0.0);
    vec3 lit = albedo.rgb * (0.12 + 0.88 * diffuse) + material.emissiveRoughness.rgb;
    outColor = vec4(lit, albedo.a);
}
