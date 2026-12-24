// Spruce - shape fragment shader (Metal port of shaders/ui_shape.frag).
// Straight transcription of the GLSL: rounded-box SDF, vertical fill
// gradient, blurred shadows (softness > 0) and border coverage, producing
// straight-alpha output blended with srcAlpha / oneMinusSrcAlpha.
#include <metal_stdlib>
using namespace metal;

struct ShapeFragIn {
    float2 v_local        [[user(locn0)]];
    float2 v_half         [[user(locn1)]];
    float4 v_color        [[user(locn2)]];
    float4 v_color2       [[user(locn3)]];
    float4 v_border_color [[user(locn4)]];
    float  v_radius       [[user(locn5)]];
    float  v_softness     [[user(locn6)]];
    float  v_border       [[user(locn7)]];
    float  v_pixel_scale  [[user(locn8)]];
};

static float sd_round_box(float2 p, float2 half_size, float r) {
    r = clamp(r, 0.0, min(half_size.x, half_size.y));
    float2 q = abs(p) - half_size + float2(r);
    return length(max(q, float2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

fragment float4 ui_shape_frag(ShapeFragIn in [[stage_in]]) {
    float d = sd_round_box(in.v_local, in.v_half, in.v_radius);
    float t = clamp(in.v_local.y / (2.0 * in.v_half.y) + 0.5, 0.0, 1.0);
    float4 fill = mix(in.v_color, in.v_color2, t);

    if (in.v_softness > 0.0) {
        float cov = 1.0 - smoothstep(-in.v_softness, in.v_softness, d);
        return float4(fill.rgb, fill.a * cov);
    }

    /* Evaluate edge coverage in device pixels so the anti-aliased band stays
     * one physical pixel wide at any display scale. */
    float ps = max(in.v_pixel_scale, 1e-4);
    float dp = d * ps;
    float outer = clamp(0.5 - dp, 0.0, 1.0);
    float inner = clamp(0.5 - (dp + in.v_border * ps), 0.0, 1.0);
    float4 f = float4(fill.rgb, fill.a * inner);
    float4 b = float4(in.v_border_color.rgb,
                      in.v_border_color.a * clamp(outer - inner, 0.0, 1.0));

    float oa = f.a + b.a * (1.0 - f.a);
    float3 rgb = (f.rgb * f.a + b.rgb * b.a * (1.0 - f.a)) / max(oa, 1e-6);
    return float4(rgb, oa);
}
