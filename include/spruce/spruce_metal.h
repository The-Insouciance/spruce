/* Spruce - Metal 2D renderer consuming SpFrame draw lists (macOS)
 *
 * Renders exactly the same SpDrawList as the Vulkan renderer: identical
 * vertex layouts, identical MSL transcription of the GLSL pipelines, the
 * same straight-alpha blending (srcAlpha / oneMinusSrcAlpha) into a
 * BGRA8Unorm target, and the same R8 glyph coverage atlas with linear
 * sampling. tests/test_metal_parity.mm verifies the pixel output against
 * the Vulkan renderer (MoltenVK) or a Linux-generated golden dump.
 */
#ifndef SPRUCE_SPRUCE_METAL_H
#define SPRUCE_SPRUCE_METAL_H

#include "spruce/types.h"
#include "spruce/draw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpMetalRenderer SpMetalRenderer;

typedef enum SpMetalSurfaceType {
    SP_METAL_SURFACE_MACOS = 0,    /* window = CAMetalLayer* (layer-backed NSView) */
    SP_METAL_SURFACE_OFFSCREEN = 1 /* renders into a readback texture, no window */
} SpMetalSurfaceType;

typedef struct SpMetalSurfaceDesc {
    SpMetalSurfaceType type;
    /* SP_METAL_SURFACE_MACOS: window = CAMetalLayer*; display unused. */
    void *window;
    void *display;
    /* SP_METAL_SURFACE_OFFSCREEN only. width/height/scale are retained for
     * source compatibility; the target is sized from the rendered SpFrame on
     * each sp_metal_render() (width * scale by height * scale). */
    uint32_t width, height;
    float scale;
} SpMetalSurfaceDesc;

/* Create a renderer. The CAMetalLayer described by `surface` must outlive
 * the renderer. On failure returns NULL and, if `err` is non-NULL, writes
 * a message. Metal shaders are compiled at runtime from embedded sources and
 * cached for the process (per device). */
SP_API SpMetalRenderer *sp_metal_create(const SpMetalSurfaceDesc *surface, char *err,
                                        size_t err_size);

/* Destroy the renderer and all Metal resources (waits for the GPU). */
SP_API void sp_metal_destroy(SpMetalRenderer *r);

/* Render one frame from an SpFrame produced by sp_ui_get_frame().
 * Targets the CAMetalLayer (resizing layer.drawableSize when the pixel
 * size changes) or the offscreen texture. Returns false when the window
 * has zero size or the drawable could not be acquired. Blends straight alpha
 * into an opaque UNORM target (keep clear_color.a at 1.0 for correct
 * compositing). */
SP_API bool sp_metal_render(SpMetalRenderer *r, const SpFrame *frame);

/* Copy the last offscreen frame to `out_bgra` (BGRA8, width*height*4
 * bytes, origin top-left). Offscreen renderers only. */
SP_API bool sp_metal_readback_pixels(SpMetalRenderer *r, uint8_t *out_bgra, size_t cap);

/* Block until the GPU has finished all submitted work. */
SP_API void sp_metal_wait_idle(SpMetalRenderer *r);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_SPRUCE_METAL_H */
