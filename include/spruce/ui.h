/* Spruce - UI context: owns the node tree, theme, fonts, atlas and draw list */
#ifndef SPRUCE_UI_H
#define SPRUCE_UI_H

#include "spruce/types.h"
#include "spruce/event.h"
#include "spruce/theme.h"
#include "spruce/node.h"
#include "spruce/widgets.h"
#include "spruce/font.h"
#include "spruce/signal.h"
#include "spruce/draw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpWindow SpWindow;

/* Create a UI context. `theme` may be NULL for the default dark theme.
 * Font slots left NULL in the theme are filled with built-in fonts. */
SP_API SpUi *sp_ui_create(const SpTheme *theme);
SP_API void sp_ui_destroy(SpUi *ui);

/* Attach the window the UI is displayed in. Header bars need it: dragging a
 * header (sp_header_create) moves the window and double-click toggles
 * maximize. The app layer sets it automatically. */
SP_API void sp_ui_set_window(SpUi *ui, SpWindow *window);

/* Build and prepend the default header bar into the UI root: centered
 * window title, minimize/maximize/close buttons on the right. The title
 * follows sp_window_set_title(). Normally the app layer calls this
 * automatically on the first frame (SpAppDesc.header); custom loops may call
 * it themselves - pass NULL for a headless title bar (window actions then
 * no-op). Creating your own sp_header_create() bar instead is the way to
 * replace it. */
SP_API void sp_ui_install_default_header(SpUi *ui, SpWindow *window);

/* The root node (fills the window). Add your widgets under it. */
SP_API SpNode *sp_ui_root(SpUi *ui);

/* Mutable theme; takes effect on the next frame. If you modify the theme
 * through sp_ui_theme() directly, call sp_ui_request_redraw() so on-demand
 * apps schedule that frame (sp_ui_set_theme() does this automatically). */
SP_API SpTheme *sp_ui_theme(SpUi *ui);
SP_API void sp_ui_set_theme(SpUi *ui, const SpTheme *theme);

/* Feed one platform/input event. Events are queued and processed in order
 * during the next sp_ui_frame(). */
SP_API void sp_ui_handle_event(SpUi *ui, const SpEvent *event);

/* Observe raw events the moment the platform layer feeds them (before the
 * next frame consumes the queue). Useful for app-level shortcuts and
 * SP_EVENT_SCALE / SP_EVENT_QUIT reactions. May be called with NULL to
 * remove a listener. */
SP_API void sp_ui_set_event_listener(SpUi *ui, void (*fn)(const SpEvent *ev, void *ud),
                                     void *ud);

/* Consumable global shortcut hook. Unlike the observe-only event listener,
 * this runs when the queued event is processed, BEFORE normal focus
 * dispatch: a focused button never sees keys the hook reports as handled,
 * so Enter can globally trigger "=" without fighting the button's own
 * Enter handling. Return true to consume the event (no widget, focus or
 * Tab-navigation processing happens for it), false to pass it on.
 * May be called with NULL to remove the hook. Handlers run inside the
 * frame; node mutations there are safe (destruction is deferred). */
typedef bool (*SpShortcutFn)(const SpEvent *ev, void *ud);
SP_API void sp_ui_set_shortcut_hook(SpUi *ui, SpShortcutFn fn, void *ud);

/* Device pixels per logical unit used to rasterize text glyphs (pass the
 * window's content scale, e.g. sp_window_get_content_scale()). Call it before
 * sp_ui_frame() whenever the scale may have changed: layout stays in logical
 * units, only the glyph atlas is rebuilt, at the new resolution. Defaults to
 * 1.0. Pass the same scale to sp_ui_get_frame(). */
SP_API void sp_ui_set_pixel_scale(SpUi *ui, float pixel_scale);

/* Run one frame: layout, input processing, signal emission, animation and
 * painting into the draw list. `width`/`height` are logical window size,
 * `dt` is seconds since the previous frame. Returns the draw list. */
SP_API const SpDrawList *sp_ui_frame(SpUi *ui, float width, float height, float dt);

/* On-demand rendering: mark that another frame is needed. Any node/widget/
 * theme/scale mutation, focus change or queued event already requests a
 * frame automatically; call this after changing data read by a custom paint
 * callback or the theme obtained via sp_ui_theme(). The request is consumed
 * by the next sp_ui_frame(). */
SP_API void sp_ui_request_redraw(SpUi *ui);

/* True when state changed or a redraw was requested since the last
 * sp_ui_frame(). Queued events and active animations are also covered by
 * sp_ui_next_timeout_ms(). */
SP_API bool sp_ui_needs_redraw(const SpUi *ui);

/* Draw list / atlas produced by the last sp_ui_frame(). */
SP_API const SpDrawList *sp_ui_draw_list(const SpUi *ui);
SP_API const SpAtlas *sp_ui_atlas(const SpUi *ui);

/* Hand-off to a renderer: bundles the last frame's draw list, atlas,
 * logical size, pixel scale and clear color into an SpFrame. */
SP_API SpFrame sp_ui_get_frame(const SpUi *ui, float pixel_scale);

/* Milliseconds until the UI next needs a frame even without input:
 *   0  -> queued input, pending redraw or continuous animation (render soon)
 *  >0  -> e.g. caret blink timer
 *  -1  -> idle, no redraw needed until an event arrives */
SP_API int sp_ui_next_timeout_ms(const SpUi *ui);
SP_API bool sp_ui_is_animating(const SpUi *ui);

/* Cursor requested by the widget currently under the pointer. */
SP_API SpCursor sp_ui_get_cursor(const SpUi *ui);

SP_API float sp_ui_time(const SpUi *ui); /* seconds, sum of dt */

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_UI_H */
