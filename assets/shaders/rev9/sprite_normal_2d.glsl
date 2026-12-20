#version 330 core
uniform sampler2D diffuseMap; uniform sampler2D normalMap; uniform vec2 lightDirection; uniform vec3 lightColor;
in vec2 uv; out vec4 color;
void main(){vec3 n=normalize(texture(normalMap,uv).xyz*2.0-1.0);vec2 l=normalize(lightDirection);float ndl=max(0.0,dot(n.xy,l));vec4 albedo=texture(diffuseMap,uv);color=vec4(albedo.rgb*(0.15+ndl*lightColor),albedo.a);}
