#version 450

layout(location = 0) in vec2 v_local;
layout(location = 1) in vec2 v_half;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec4 v_color2;
layout(location = 4) in vec4 v_border_color;
layout(location = 5) in float v_radius;
layout(location = 6) in float v_softness;
layout(location = 7) in float v_border;
layout(location = 8) in float v_pixel_scale;
layout(location = 9) in float v_kind;
layout(location = 10) in float v_start_angle;
layout(location = 11) in float v_sweep_angle;

layout(location = 0) out vec4 out_color;

const float SP_TAU = 6.28318530717958647692;

float sd_round_box(vec2 p, vec2 half_size, float r) {
    r = clamp(r, 0.0, min(half_size.x, half_size.y));
    vec2 q = abs(p) - half_size + vec2(r);
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    /* Evaluate edge coverage in device pixels so the anti-aliased band stays
     * one physical pixel wide at any display scale. */
    float ps = max(v_pixel_scale, 1e-4);

    if (v_kind > 0.5) {
        /* Circular arc band with round caps: outer radius v_half.x,
         * thickness v_border. */
        float r = length(v_local);
        float half_t = v_border * 0.5;
        float mid = max(v_half.x - half_t, 0.0);
        float d_band = abs(r - mid) - half_t;
        float sweep = clamp(v_sweep_angle, 0.0, SP_TAU);
        float d_ang = -1.0e30;
        if (sweep < SP_TAU - 1e-4) {
            float angle = r > 1e-5 ? atan(v_local.y, v_local.x) : 0.0;
            float da = angle - v_start_angle;
            da = da - SP_TAU * floor(da / SP_TAU);
            if (da <= sweep)
                d_ang = -min(da, sweep - da) * r;
            else
                d_ang = min(da - sweep, SP_TAU - da) * r;
        }
        float d = max(d_band, d_ang);
        vec2 dir_s = vec2(cos(v_start_angle), sin(v_start_angle));
        vec2 dir_e = vec2(cos(v_start_angle + sweep), sin(v_start_angle + sweep));
        float d_cap = min(length(v_local - dir_s * mid),
                          length(v_local - dir_e * mid)) - half_t;
        d = min(d, d_cap);
        float cov = clamp(0.5 - d * ps, 0.0, 1.0);
        out_color = vec4(v_color.rgb, v_color.a * cov);
        return;
    }

    float d = sd_round_box(v_local, v_half, v_radius);
    float t = clamp(v_local.y / (2.0 * v_half.y) + 0.5, 0.0, 1.0);
    vec4 fill = mix(v_color, v_color2, t);

    if (v_softness > 0.0) {
        float cov = 1.0 - smoothstep(-v_softness, v_softness, d);
        out_color = vec4(fill.rgb, fill.a * cov);
        return;
    }

    float dp = d * ps;
    float outer = clamp(0.5 - dp, 0.0, 1.0);
    float inner = clamp(0.5 - (dp + v_border * ps), 0.0, 1.0);
    vec4 f = vec4(fill.rgb, fill.a * inner);
    vec4 b = vec4(v_border_color.rgb, v_border_color.a * clamp(outer - inner, 0.0, 1.0));

    float oa = f.a + b.a * (1.0 - f.a);
    vec3 rgb = (f.rgb * f.a + b.rgb * b.a * (1.0 - f.a)) / max(oa, 1e-6);
    out_color = vec4(rgb, oa);
}
