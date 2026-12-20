#version 330 core
uniform float anim_time;
uniform vec2 anim_uv_pan;
uniform float anim_uv_rotation;
uniform float anim_uv_distortion;
uniform vec2 flipbook_grid;
uniform float flipbook_fps;
uniform bool flipbook_loop;
vec2 irrcryAnimatedUV(vec2 uv) {
    float a = radians(anim_uv_rotation) * anim_time;
    mat2 rot = mat2(cos(a), -sin(a), sin(a), cos(a));
    vec2 wobble = vec2(sin((uv.y + anim_time) * 6.28318), cos((uv.x - anim_time) * 6.28318));
    return rot * uv + anim_uv_pan * anim_time + wobble * anim_uv_distortion;
}
vec2 irrcryFlipbookUV(vec2 uv) {
    float count = max(1.0, flipbook_grid.x * flipbook_grid.y);
    float frame = floor(anim_time * max(flipbook_fps, 0.0));
    frame = flipbook_loop ? mod(frame, count) : min(frame, count - 1.0);
    vec2 cell = vec2(mod(frame, flipbook_grid.x), floor(frame / flipbook_grid.x));
    return (uv + cell) / flipbook_grid;
}
