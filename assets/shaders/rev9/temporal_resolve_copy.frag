#version 330 core
in vec2 vUv;
out vec4 outColor;
uniform sampler2D uCurrentColor;
void main() { outColor = texture(uCurrentColor, clamp(vUv, vec2(0.0), vec2(1.0))); }
