#version 450

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec2 in_local;
layout(location = 3) in vec2 in_rect_size;
layout(location = 4) in float in_radius;
layout(location = 5) in float in_mode;
layout(location = 0) out vec4 out_color;

layout(binding = 0) uniform sampler2D atlas_texture;

float rounded_box_distance(vec2 point, vec2 size, float radius) {
    vec2 half_size = size * 0.5;
    vec2 centered = point - half_size;
    vec2 q = abs(centered) - half_size + vec2(radius);
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
}

void main() {
    vec4 color = in_color * texture(atlas_texture, in_uv);
    if (in_mode > 0.5) {
        float distance = rounded_box_distance(in_local, in_rect_size, in_radius);
        float edge = max(fwidth(distance), 0.75);
        color.a *= 1.0 - smoothstep(-edge, edge, distance);
    }
    out_color = color;
}
