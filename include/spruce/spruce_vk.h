/* Spruce - Vulkan 2D renderer consuming SpFrame draw lists */
#ifndef SPRUCE_SPRUCE_VK_H
#define SPRUCE_SPRUCE_VK_H

#include "spruce/types.h"
#include "spruce/draw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpVkRenderer SpVkRenderer;

typedef enum SpVkSurfaceType {
    SP_VK_SURFACE_WAYLAND = 0, /* display = wl_display*, window = wl_surface* */
    SP_VK_SURFACE_WIN32 = 1,   /* display = HINSTANCE,   window = HWND         */
    SP_VK_SURFACE_MACOS = 2,   /* window = CAMetalLayer* (MoltenVK; macOS)     */
    SP_VK_SURFACE_OFFSCREEN = 3 /* renders to a readback image, no window      */
} SpVkSurfaceType;

typedef struct SpVkSurfaceDesc {
    SpVkSurfaceType type;
    void *display;
    void *window;
    /* SP_VK_SURFACE_OFFSCREEN only. width/height/scale are retained for source
     * compatibility; the target is sized from the rendered SpFrame on each
     * sp_vk_render() (width * scale by height * scale). */
    uint32_t width, height;
    float scale;
} SpVkSurfaceDesc;

/* Create a renderer: owns its VkInstance, VkDevice, swapchain and pipelines.
 * The window surface described by `surface` must outlive the renderer.
 * On failure returns NULL and, if `err` is non-NULL, writes a message. */
SP_API SpVkRenderer *sp_vk_create(const SpVkSurfaceDesc *surface, char *err, size_t err_size);

/* Destroy the renderer and all Vulkan resources (waits for the device). */
SP_API void sp_vk_destroy(SpVkRenderer *r);

/* Render one frame from an SpFrame produced by sp_ui_get_frame().
 * The swapchain is created/recreated automatically when the pixel size
 * (frame width * scale) changes. Presents with FIFO pacing and waits for the
 * previous frame; returns false when the window has zero size or the
 * swapchain could not be presented this call. Blends straight alpha into an
 * opaque UNORM target (keep clear_color.a at 1.0 for correct compositing). */
SP_API bool sp_vk_render(SpVkRenderer *r, const SpFrame *frame);

/* Copy the last offscreen frame to `out_bgra` (BGRA8 bytes, top-left
 * origin, width*height*4 entries). Offscreen renderers only; blocks until
 * the copy completes. */
SP_API bool sp_vk_readback_pixels(SpVkRenderer *r, uint8_t *out_bgra, size_t cap);

/* Block until the GPU has finished all submitted work. */
SP_API void sp_vk_wait_idle(SpVkRenderer *r);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_SPRUCE_VK_H */
