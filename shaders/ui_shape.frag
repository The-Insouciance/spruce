#version 450

layout(location = 0) in vec2 v_local;
layout(location = 1) in vec2 v_half;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec4 v_color2;
layout(location = 4) in vec4 v_border_color;
layout(location = 5) in float v_radius;
layout(location = 6) in float v_softness;
layout(location = 7) in float v_border;

layout(location = 0) out vec4 out_color;

float sd_round_box(vec2 p, vec2 half_size, float r) {
    r = clamp(r, 0.0, min(half_size.x, half_size.y));
    vec2 q = abs(p) - half_size + vec2(r);
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    float d = sd_round_box(v_local, v_half, v_radius);
    float t = clamp(v_local.y / (2.0 * v_half.y) + 0.5, 0.0, 1.0);
    vec4 fill = mix(v_color, v_color2, t);

    if (v_softness > 0.0) {
        float cov = 1.0 - smoothstep(-v_softness, v_softness, d);
        out_color = vec4(fill.rgb, fill.a * cov);
        return;
    }

    float outer = clamp(0.5 - d, 0.0, 1.0);
    float inner = clamp(0.5 - (d + v_border), 0.0, 1.0);
    vec4 f = vec4(fill.rgb, fill.a * inner);
    vec4 b = vec4(v_border_color.rgb, v_border_color.a * clamp(outer - inner, 0.0, 1.0));

    float oa = f.a + b.a * (1.0 - f.a);
    vec3 rgb = (f.rgb * f.a + b.rgb * b.a * (1.0 - f.a)) / max(oa, 1e-6);
    out_color = vec4(rgb, oa);
}
