// Spruce - shape vertex shader (Metal port of shaders/ui_shape.vert).
// The math is a 1:1 transcription of the GLSL with one deliberate change:
// Vulkan's NDC has +y pointing down (framebuffer origin top-left), while
// Metal's clip space has +y pointing up, so the transform flips y to keep
// UI coordinates top-down on both platforms. Fragment-side varyings are
// unchanged, so the rasterized quads land on identical pixels.
#include <metal_stdlib>
using namespace metal;

struct ShapePushConstants {
    float2 logical_size;
    float pixel_scale;
    float pad;
};

struct ShapeIn {
    float2 a_pos          [[attribute(0)]];
    float2 a_local        [[attribute(1)]];
    float2 a_half         [[attribute(2)]];
    float4 a_color        [[attribute(3)]];
    float4 a_color2       [[attribute(4)]];
    float4 a_border_color [[attribute(5)]];
    float  a_radius       [[attribute(6)]];
    float  a_softness     [[attribute(7)]];
    float  a_border       [[attribute(8)]];
    float  a_kind         [[attribute(9)]];
    float  a_start_angle  [[attribute(10)]];
    float  a_sweep_angle  [[attribute(11)]];
};

struct ShapeOut {
    float4 position       [[position]];
    float2 v_local        [[user(locn0)]];
    float2 v_half         [[user(locn1)]];
    float4 v_color        [[user(locn2)]];
    float4 v_color2       [[user(locn3)]];
    float4 v_border_color [[user(locn4)]];
    float  v_radius       [[user(locn5)]];
    float  v_softness     [[user(locn6)]];
    float  v_border       [[user(locn7)]];
    float  v_pixel_scale  [[user(locn8)]];
    float  v_kind         [[user(locn9)]];
    float  v_start_angle  [[user(locn10)]];
    float  v_sweep_angle  [[user(locn11)]];
};

vertex ShapeOut ui_shape_vert(ShapeIn in [[stage_in]],
                              constant ShapePushConstants &pc [[buffer(1)]]) {
    ShapeOut o;
    float2 ndc = float2(in.a_pos.x / pc.logical_size.x * 2.0 - 1.0,
                        1.0 - in.a_pos.y / pc.logical_size.y * 2.0);
    o.position = float4(ndc, 0.0, 1.0);
    o.v_local = in.a_local;
    o.v_half = in.a_half;
    o.v_color = in.a_color;
    o.v_color2 = in.a_color2;
    o.v_border_color = in.a_border_color;
    o.v_radius = in.a_radius;
    o.v_softness = in.a_softness;
    o.v_border = in.a_border;
    o.v_pixel_scale = pc.pixel_scale;
    o.v_kind = in.a_kind;
    o.v_start_angle = in.a_start_angle;
    o.v_sweep_angle = in.a_sweep_angle;
    return o;
}
