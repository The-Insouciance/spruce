#version 450

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_local;
layout(location = 2) in vec2 a_half;
layout(location = 3) in vec4 a_color;
layout(location = 4) in vec4 a_color2;
layout(location = 5) in vec4 a_border_color;
layout(location = 6) in float a_radius;
layout(location = 7) in float a_softness;
layout(location = 8) in float a_border;
layout(location = 9) in float a_kind;
layout(location = 10) in float a_start_angle;
layout(location = 11) in float a_sweep_angle;

layout(push_constant) uniform ShapePushConstants {
    vec2 logical_size;
    float pixel_scale;
    float pad;
} pc;

layout(location = 0) out vec2 v_local;
layout(location = 1) out vec2 v_half;
layout(location = 2) out vec4 v_color;
layout(location = 3) out vec4 v_color2;
layout(location = 4) out vec4 v_border_color;
layout(location = 5) out float v_radius;
layout(location = 6) out float v_softness;
layout(location = 7) out float v_border;
layout(location = 8) out float v_pixel_scale;
layout(location = 9) out float v_kind;
layout(location = 10) out float v_start_angle;
layout(location = 11) out float v_sweep_angle;

void main() {
    vec2 ndc = a_pos / pc.logical_size * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_local = a_local;
    v_half = a_half;
    v_color = a_color;
    v_color2 = a_color2;
    v_border_color = a_border_color;
    v_radius = a_radius;
    v_softness = a_softness;
    v_border = a_border;
    v_pixel_scale = pc.pixel_scale;
    v_kind = a_kind;
    v_start_angle = a_start_angle;
    v_sweep_angle = a_sweep_angle;
}
