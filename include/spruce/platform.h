/* Spruce - platform window and input backends (Wayland, macOS) */
#ifndef SPRUCE_PLATFORM_H
#define SPRUCE_PLATFORM_H

#include "spruce/types.h"
#include "spruce/event.h"
#include "spruce/node.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpUi SpUi;
typedef struct SpWindow SpWindow;

typedef enum SpNativeSurfaceType {
    SP_NATIVE_WAYLAND = 0, /* display = wl_display*, surface = wl_surface* */
    SP_NATIVE_WIN32 = 1,
    SP_NATIVE_MACOS = 2 /* display = NSApplication*, surface = CAMetalLayer* */
} SpNativeSurfaceType;

/* Create a top-level window of logical size `width` x `height`.
 * On Wayland, connects to the display in WAYLAND_DISPLAY. Returns NULL on
 * failure (e.g. no display). */
SP_API SpWindow *sp_window_create(const char *title, uint32_t width, uint32_t height);
SP_API void sp_window_destroy(SpWindow *win);

/* True once the compositor/user asked to close the window (or the connection
 * was lost). */
SP_API bool sp_window_should_close(const SpWindow *win);
SP_API void sp_window_request_close(SpWindow *win);

/* Current logical window size. */
SP_API void sp_window_get_size(const SpWindow *win, uint32_t *width, uint32_t *height);

/* Pixel scale of the current display (logical units -> device pixels).
 * Pass it to sp_ui_set_pixel_scale() before sp_ui_frame() (text glyphs are
 * rasterized at that resolution) and to sp_ui_get_frame() for sharp HiDPI
 * output. macOS reports backingScaleFactor; Wayland reports the
 * fractional-scale (or integer output scale) of the outputs the window is
 * on; Windows reports the window DPI / 96. A SP_EVENT_SCALE fires when the
 * value changes (window moved between displays, display settings changed);
 * the demo-style main loop can also just re-query every frame. */
SP_API float sp_window_get_content_scale(const SpWindow *win);

/* Wait for platform events for at most `timeout_ms` (0 = poll, -1 = block
 * indefinitely) and feed translated SpEvents into `ui` via
 * sp_ui_handle_event(). Handles key repeat internally. */
SP_API void sp_window_pump(SpWindow *win, SpUi *ui, int timeout_ms);

/* Native window handles for creating a Vulkan surface (see spruce_vk.h). */
SP_API bool sp_window_native_surface(const SpWindow *win, SpNativeSurfaceType *type,
                                     void **display, void **surface);

/* Update the pointer cursor (Wayland). Call after sp_ui_frame() with
 * sp_ui_get_cursor(); no-op when the pointer is not over the window. */
SP_API void sp_window_set_cursor(SpWindow *win, SpCursor cursor);

SP_API void sp_window_set_title(SpWindow *win, const char *title);

/* Request a minimum content size in logical units (0, 0 = unconstrained).
 * Wayland: an xdg-toplevel request the compositor applies asynchronously
 * (and may clamp); macOS: NSWindow.contentMinSize; Windows: WM_GETMINMAXINFO
 * enforces it while the user resizes, and the setter also clamps the current
 * size immediately. Small fixed-ish tools (calculators) use this to keep
 * their layout intact when resized. */
SP_API void sp_window_set_min_size(SpWindow *win, uint32_t min_width, uint32_t min_height);

/* Window state requests. On Wayland these are xdg_toplevel requests: the
 * compositor applies them asynchronously (and may refuse); on macOS they
 * map to miniaturize/zoom/toggleFullScreen. */
SP_API void sp_window_iconify(SpWindow *win);
SP_API void sp_window_set_maximized(SpWindow *win, bool maximized);
SP_API void sp_window_set_fullscreen(SpWindow *win, bool fullscreen);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_PLATFORM_H */
