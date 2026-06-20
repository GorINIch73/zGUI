#version 450

layout(location = 0) in vec2 in_position;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_local;
layout(location = 4) in vec2 in_rect_size;
layout(location = 5) in float in_radius;
layout(location = 6) in float in_mode;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;
layout(location = 2) out vec2 out_local;
layout(location = 3) out vec2 out_rect_size;
layout(location = 4) out float out_radius;
layout(location = 5) out float out_mode;

void main() {
    out_color = in_color;
    out_uv = in_uv;
    out_local = in_local;
    out_rect_size = in_rect_size;
    out_radius = in_radius;
    out_mode = in_mode;
    gl_Position = vec4(in_position, 0.0, 1.0);
}
