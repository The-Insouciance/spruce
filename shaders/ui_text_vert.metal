// Spruce - text vertex shader (Metal port of shaders/ui_text.vert).
// Same y-flip note as ui_shape_vert.metal: Metal clip space is y-up while
// the UI coordinate space is y-down, so the transform inverts y. Text quads
// therefore land on the same pixels as the Vulkan renderer.
#include <metal_stdlib>
using namespace metal;

struct TextPushConstants {
    float2 logical_size;
    float pixel_scale;
    float pad;
};

struct TextIn {
    float2 a_pos   [[attribute(0)]];
    float2 a_uv    [[attribute(1)]];
    float4 a_color [[attribute(2)]];
};

struct TextOut {
    float4 position [[position]];
    float2 v_uv     [[user(locn0)]];
    float4 v_color  [[user(locn1)]];
};

vertex TextOut ui_text_vert(TextIn in [[stage_in]],
                            constant TextPushConstants &pc [[buffer(1)]]) {
    TextOut o;
    float2 ndc = float2(in.a_pos.x / pc.logical_size.x * 2.0 - 1.0,
                        1.0 - in.a_pos.y / pc.logical_size.y * 2.0);
    o.position = float4(ndc, 0.0, 1.0);
    o.v_uv = in.a_uv;
    o.v_color = in.a_color;
    return o;
}
