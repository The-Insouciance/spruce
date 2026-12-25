/* Spruce - application convenience layer
 *
 * Wraps the platform, UI and renderer APIs into a small SpApp object so an
 * application only contains UI code. Creating and running an SpApp handles,
 * inside the library:
 *
 *   - Windows parent-console attachment (stderr diagnostics from a terminal
 *     launch) and fatal-startup-error message boxes for double-click launches
 *   - monotonic delta-time bookkeeping (no user-visible clock)
 *   - native surface extraction from the window
 *   - renderer selection: native Metal on macOS, Vulkan on Wayland/Win32
 *   - the event-pump / frame / present / idle-and-animation pacing loop
 *     (content scale, minimized handling, ~60 fps cap for continuous
 *     animation, wake-up timers)
 *   - teardown order (renderer, UI context, window)
 *
 * The full low-level API (spruce/platform.h, spruce/ui.h, spruce_vk.h,
 * spruce_metal.h) remains available for custom loops; sp_app_window() and
 * sp_app_ui() expose the owned objects.
 */
#ifndef SPRUCE_APP_H
#define SPRUCE_APP_H

#include "spruce/platform.h"
#include "spruce/ui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpApp SpApp;

/* Application description. Zeroed fields fall back to defaults; `desc` may
 * itself be NULL. */
typedef struct SpAppDesc {
    const char *title;    /* window title; NULL -> "Spruce App"            */
    uint32_t width;       /* logical window width;  0 -> 940               */
    uint32_t height;      /* logical window height; 0 -> 660               */
    const SpTheme *theme; /* UI theme; NULL -> default dark theme          */
    /* Observe raw platform events the moment they arrive, before the next
     * frame consumes them (optional; see sp_ui_set_event_listener()). */
    void (*event_listener)(const SpEvent *ev, void *ud);
    void *event_ud;
} SpAppDesc;

/* Called once per frame, after events were pumped and delta time was
 * updated, before layout/painting. Per-frame app logic (animations, live
 * values) belongs here; the node tree itself is built once up front with
 * the sp_*_create widget APIs. */
typedef void (*SpAppFrameFn)(SpUi *ui, void *ud);

/* Create an application: attach the parent console (Windows), create the
 * window, the UI context and the platform's renderer (Metal on macOS,
 * Vulkan on Wayland/Win32). On failure returns NULL; if `err` is non-NULL
 * a message is written there, and when no console is attached (Windows
 * GUI-subsystem double-click launch) the same message is shown in a
 * message box. */
SP_API SpApp *sp_app_create(const SpAppDesc *desc, char *err, size_t err_size);

/* Destroy the renderer, UI context and window (in that order). */
SP_API void sp_app_destroy(SpApp *app);

/* Run the frame loop until the window closes. `frame` (optional) is invoked
 * once per frame before layout/painting; `ud` is passed through. */
SP_API void sp_app_run(SpApp *app, SpAppFrameFn frame, void *ud);

/* Single frame step: update pixel scale and delta time, invoke `frame`,
 * process queued input, lay out / paint the UI, present it, then pump
 * platform events for the next frame. Returns false once the window should
 * close, after which sp_app_destroy() may be called.
 * sp_app_run() is equivalent to `while (sp_app_frame(app, frame, ud)) {}`
 * with an initial pump; use it when per-frame logic needs to live in the
 * loop itself. */
SP_API bool sp_app_frame(SpApp *app, SpAppFrameFn frame, void *ud);

/* Keep scheduling frames while application-owned animation is active,
 * even if the UI itself is idle. Call on the app thread, before running
 * or from a frame/event callback. Defaults to false. */
SP_API void sp_app_set_animating(SpApp *app, bool animating);

/* Owned objects; the full low-level API remains usable on them. */
SP_API SpWindow *sp_app_window(SpApp *app);
SP_API SpUi *sp_app_ui(SpApp *app);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_APP_H */
