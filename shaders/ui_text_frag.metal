// Spruce - text fragment shader (Metal port of shaders/ui_text.frag).
// Samples the single-channel glyph coverage atlas and tints it with the
// vertex color: straight-alpha output (color.rgb, color.a * coverage).
#include <metal_stdlib>
using namespace metal;

struct TextFragIn {
    float2 v_uv    [[user(locn0)]];
    float4 v_color [[user(locn1)]];
};

fragment float4 ui_text_frag(TextFragIn in [[stage_in]],
                             texture2d<float, access::sample> u_atlas [[texture(0)]],
                             sampler u_atlas_sampler [[sampler(0)]]) {
    float cov = u_atlas.sample(u_atlas_sampler, in.v_uv).r;
    return float4(in.v_color.rgb, in.v_color.a * cov);
}
