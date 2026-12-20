#version 330 core
out vec2 vUv;
void main() {
    // Full-screen oversized triangle; no vertex buffer is required when the
    // renderer uses gl_VertexID and a VAO.
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p * 0.5;
    // Oversized fullscreen triangle: p spans [0,2], so clip-space spans
    // [-1,3]. This covers the complete viewport without a diagonal seam.
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
