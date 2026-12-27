/* Spruce - Wayland window/input backend
 *
 * Protocols: xdg-shell (windows), wl_output + wp_fractional_scale_v1
 * (HiDPI reporting), zxdg_decoration_v1 (server-side decorations),
 * wl_seat v8 (pointer frame/value120 wheel, xkbcommon keyboard, wl_cursor).
 *
 * Event semantics:
 *   - sizes and pointer coordinates are logical; device pixels =
 *     logical * sp_window_get_content_scale(). The scale is reported to
 *     the app (SP_EVENT_SCALE) but buffer scaling is left to the GPU
 *     driver's Wayland WSI, which listens to the same scale protocols.
 *   - SP_EVENT_POINTER_WHEEL aggregates one pointer frame into one event:
 *     axis_value120 (exact detents) > axis_discrete > smooth deltas.
 *     Positive dy = scroll up, positive dx = scroll left, one detent
 *     reports 10.0 (matching the macOS backend).
 *   - key repeat is synthesized client-side using the compositor's
 *     repeat_info (rate/delay), with sensible fallbacks when absent.
 */
#define _POSIX_C_SOURCE 200809L
#include "spruce/platform.h"
#include "spruce/ui.h"

/* SpUi layout and the backend-installed SpWindowOps table (sp_ui_set_window). */
#include "../../core/internal.h"

#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"

#ifndef BTN_LEFT
#define BTN_LEFT 0x110
#define BTN_RIGHT 0x111
#define BTN_MIDDLE 0x112
#endif

#define SP_WL_BASE_CURSOR_SIZE 24
#define SP_WL_MAX_OUTPUTS 16

/* One entry per bound wl_output global. */
typedef struct SpWlOutput {
    struct wl_output *obj;
    uint32_t registry_name;
    int32_t scale;
    bool entered;
} SpWlOutput;

struct SpWindow {
    struct wl_display *display;
    struct wl_registry *registry;
    /* registry ids of the singleton globals we bound */
    uint32_t name_compositor, name_shm, name_wm_base, name_seat;
    uint32_t name_deco_mgr, name_frac_mgr;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm_base;
    struct zxdg_decoration_manager_v1 *deco_mgr;
    struct wp_fractional_scale_manager_v1 *frac_mgr;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;

    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *toplevel_deco;
    struct wp_fractional_scale_v1 *fractional;

    SpWlOutput outputs[SP_WL_MAX_OUTPUTS];
    uint32_t output_count;

    uint32_t width, height;      /* current logical size */
    uint32_t pending_w, pending_h; /* size from the latest configure */
    uint32_t restore_w, restore_h; /* last compositor-free (normal) size */
    bool was_max_or_fullscreen;
    bool is_maximized;
    bool custom_decorations;
    bool focused;
    bool should_close;
    bool display_dead;
    bool configured;
    char *title;

    /* content scale (logical -> device pixels) */
    float scale;
    bool has_pref_scale;         /* wl_surface.preferred_buffer_scale seen */
    int32_t pref_scale;
    bool has_frac_pref;          /* wp_fractional_scale_v1.preferred_scale seen */
    uint32_t frac_pref;

    /* pointer */
    bool pointer_inside;
    bool pointer_pressed;
    uint32_t pointer_press_serial; /* serial of the active button press */
    double pointer_x, pointer_y;
    uint32_t pointer_enter_serial;
    struct wl_cursor_theme *cursor_theme;
    int cursor_theme_size;
    struct wl_surface *cursor_surface;
    SpCursor cursor;

    /* wheel accumulation for the current pointer frame (wl_pointer >= 5) */
    bool wheel_v, wheel_h;               /* axis seen in this frame */
    double wheel_smooth_v, wheel_smooth_h;
    int32_t wheel_disc_v, wheel_disc_h;
    int32_t wheel_v120_v, wheel_v120_h;

    /* keyboard */
    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_keymap;
    struct xkb_state *xkb_state;
    uint32_t mods;
    uint32_t repeat_rate; /* keys per second; 0 disables */
    uint32_t repeat_delay; /* ms */
    bool repeating;
    uint32_t repeat_evdev;
    SpKey repeat_code;
    double repeat_next_ms;

    /* set while dispatching events so handlers can feed the UI directly */
    SpUi *pump_ui;
};

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static void feed(SpWindow *w, const SpEvent *ev) {
    if (w->pump_ui) sp_ui_handle_event(w->pump_ui, ev);
}

/* ---- content scale ---------------------------------------------------------- */

static void update_scale(SpWindow *w);

static int cursor_size_for_scale(float scale) {
    int px = (int)lroundf(SP_WL_BASE_CURSOR_SIZE * scale);
    if (px < SP_WL_BASE_CURSOR_SIZE) px = SP_WL_BASE_CURSOR_SIZE;
    if (px > 128) px = 128;
    return px;
}

static void reload_cursor_theme(SpWindow *w) {
    int want = cursor_size_for_scale(w->scale);
    if (w->cursor_theme && w->cursor_theme_size == want) return;
    if (!w->shm) return;
    if (w->cursor_theme) wl_cursor_theme_destroy(w->cursor_theme);
    w->cursor_theme = wl_cursor_theme_load(NULL, (uint32_t)want, w->shm);
    w->cursor_theme_size = w->cursor_theme ? want : 0;
}

static void set_scale(SpWindow *w, float s) {
    if (!(s > 0.0f)) s = 1.0f;
    if (fabsf(s - w->scale) < 0.001f) return;
    w->scale = s;
    reload_cursor_theme(w);
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_SCALE;
    ev.scale.scale = s;
    feed(w, &ev);
}

/* Effective scale priority: fractional-scale preferred_scale (most precise)
 * > wl_surface.preferred_buffer_scale > max integer scale of the outputs the
 * window is currently on. With no surface preference and no entered outputs
 * the last known value is kept (e.g. during output hotplug gaps). */
static void update_scale(SpWindow *w) {
    if (w->has_frac_pref) {
        set_scale(w, (float)w->frac_pref / 120.0f);
        return;
    }
    if (w->has_pref_scale) {
        set_scale(w, w->pref_scale >= 1 ? (float)w->pref_scale : 1.0f);
        return;
    }
    int32_t max_scale = 0;
    for (uint32_t i = 0; i < w->output_count; i++) {
        if (w->outputs[i].entered && w->outputs[i].scale > max_scale)
            max_scale = w->outputs[i].scale;
    }
    if (max_scale > 0) set_scale(w, (float)max_scale);
}

/* ---- xdg_wm_base / xdg_surface / xdg_toplevel ----------------------------- */

static void wm_base_ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

static void xdg_surface_configure(void *data, struct xdg_surface *xs, uint32_t serial) {
    SpWindow *w = (SpWindow *)data;
    xdg_surface_ack_configure(xs, serial);
    if (w->pending_w > 0 && w->pending_h > 0) {
        uint32_t old_w = w->width, old_h = w->height;
        w->width = w->pending_w;
        w->height = w->pending_h;
        if (w->width != old_w || w->height != old_h) {
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_RESIZE;
            ev.resize.width = w->width;
            ev.resize.height = w->height;
            feed(w, &ev);
        }
    }
    w->configured = true;
    wl_surface_commit(w->surface);
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_configure,
};

static bool states_contain(struct wl_array *states, uint32_t value) {
    if (!states || !states->data) return false;
    uint32_t n = states->size / (uint32_t)sizeof(uint32_t);
    const uint32_t *arr = (const uint32_t *)states->data;
    for (uint32_t i = 0; i < n; i++)
        if (arr[i] == value) return true;
    return false;
}

static void toplevel_configure(void *data, struct xdg_toplevel *tl, int32_t width, int32_t height,
                               struct wl_array *states) {
    (void)tl;
    SpWindow *w = (SpWindow *)data;
    bool activated = states_contain(states, XDG_TOPLEVEL_STATE_ACTIVATED);
    bool maximized = states_contain(states, XDG_TOPLEVEL_STATE_MAXIMIZED);
    bool max_or_fs = maximized || states_contain(states, XDG_TOPLEVEL_STATE_FULLSCREEN);

    w->is_maximized = maximized;

    if (activated != w->focused) {
        w->focused = activated;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_FOCUS;
        ev.focus.focused = activated;
        feed(w, &ev);
    }

    if (width > 0 && height > 0) {
        w->pending_w = (uint32_t)width;
        w->pending_h = (uint32_t)height;
        /* Remember the normal (unmanaged) size so we can restore it when the
         * compositor hands control back with a 0x0 configure. */
        if (!max_or_fs) {
            w->restore_w = (uint32_t)width;
            w->restore_h = (uint32_t)height;
        }
    } else if (w->pending_w == 0 || w->pending_h == 0) {
        w->pending_w = w->width;
        w->pending_h = w->height;
    }
    /* Un-maximize / leave fullscreen: compositor says "pick your own size".
     * Restore the last normal size instead of staying at the managed one. */
    if (width == 0 && height == 0 && w->was_max_or_fullscreen && !max_or_fs &&
        w->restore_w > 0 && w->restore_h > 0) {
        w->pending_w = w->restore_w;
        w->pending_h = w->restore_h;
    }
    w->was_max_or_fullscreen = max_or_fs;
}

static void toplevel_close(void *data, struct xdg_toplevel *tl) {
    (void)tl;
    SpWindow *w = (SpWindow *)data;
    w->should_close = true;
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_QUIT;
    feed(w, &ev);
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure,
    .close = toplevel_close,
};

static void deco_configure(void *data, struct zxdg_toplevel_decoration_v1 *deco, uint32_t mode) {
    (void)data;
    (void)deco;
    (void)mode; /* server-side accepted; we do not draw CSD either way */
}

static const struct zxdg_toplevel_decoration_v1_listener deco_listener = {
    .configure = deco_configure,
};

/* ---- pointer / cursor ----------------------------------------------------- */

static SpMouseButton map_button(uint32_t button) {
    switch (button) {
    case BTN_LEFT: return SP_MOUSE_LEFT;
    case BTN_RIGHT: return SP_MOUSE_RIGHT;
    case BTN_MIDDLE: return SP_MOUSE_MIDDLE;
    default: return SP_MOUSE_NONE;
    }
}

static void apply_cursor(SpWindow *w) {
    if (!w->pointer || !w->pointer_inside || !w->shm || !w->compositor) return;
    reload_cursor_theme(w);
    if (!w->cursor_theme) return;

    const char *name = "left_ptr";
    switch (w->cursor) {
    case SP_CURSOR_POINTER: name = "pointer"; break;
    case SP_CURSOR_TEXT: name = "text"; break;
    case SP_CURSOR_CROSSHAIR: name = "crosshair"; break;
    default: name = "left_ptr"; break;
    }
    struct wl_cursor *cursor = wl_cursor_theme_get_cursor(w->cursor_theme, name);
    if (!cursor) cursor = wl_cursor_theme_get_cursor(w->cursor_theme, "left_ptr");
    if (!cursor || cursor->image_count == 0) return;

    if (!w->cursor_surface) w->cursor_surface = wl_compositor_create_surface(w->compositor);
    if (!w->cursor_surface) return;
    struct wl_cursor_image *img = cursor->images[0];
    struct wl_buffer *buf = wl_cursor_image_get_buffer(img);
    if (!buf) return;
    wl_pointer_set_cursor(w->pointer, w->pointer_enter_serial, w->cursor_surface,
                          (int32_t)img->hotspot_x, (int32_t)img->hotspot_y);
    wl_surface_attach(w->cursor_surface, buf, 0, 0);
    wl_surface_damage(w->cursor_surface, 0, 0, (int32_t)img->width, (int32_t)img->height);
    wl_surface_commit(w->cursor_surface);
}

static void emit_wheel(SpWindow *w, float dx, float dy) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_WHEEL;
    ev.wheel.x = (float)w->pointer_x;
    ev.wheel.y = (float)w->pointer_y;
    ev.wheel.dx = dx;
    ev.wheel.dy = dy;
    feed(w, &ev);
}

/* One detent = 10.0, matching the macOS backend's notch scaling. */
#define SP_WL_DETENT 10.0

static void reset_wheel(SpWindow *w) {
    w->wheel_v = false;
    w->wheel_h = false;
    w->wheel_smooth_v = 0.0;
    w->wheel_smooth_h = 0.0;
    w->wheel_disc_v = 0;
    w->wheel_disc_h = 0;
    w->wheel_v120_v = 0;
    w->wheel_v120_h = 0;
}

static void pointer_flush_wheel(SpWindow *w) {
    /* Priority per axis: value120 (exact detents, wl_pointer v8) >
     * axis_discrete (whole detents, v5) > smooth axis deltas. */
    float dx = 0.0f, dy = 0.0f;
    if (w->wheel_v) {
        if (w->wheel_v120_v != 0)
            dy = -(float)w->wheel_v120_v / 12.0f;
        else if (w->wheel_disc_v != 0)
            dy = -(float)w->wheel_disc_v * SP_WL_DETENT;
        else
            dy = -(float)w->wheel_smooth_v;
    }
    if (w->wheel_h) {
        if (w->wheel_v120_h != 0)
            dx = -(float)w->wheel_v120_h / 12.0f;
        else if (w->wheel_disc_h != 0)
            dx = -(float)w->wheel_disc_h * SP_WL_DETENT;
        else
            dx = -(float)w->wheel_smooth_h;
    }
    bool had = w->wheel_v || w->wheel_h;
    reset_wheel(w);
    if (had) emit_wheel(w, dx, dy);
}

static void pointer_enter(void *data, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    (void)p;
    (void)surface;
    SpWindow *w = (SpWindow *)data;
    w->pointer_inside = true;
    w->pointer_enter_serial = serial;
    w->pointer_x = wl_fixed_to_double(sx);
    w->pointer_y = wl_fixed_to_double(sy);
    apply_cursor(w);
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_ENTER;
    ev.pointer.x = (float)w->pointer_x;
    ev.pointer.y = (float)w->pointer_y;
    feed(w, &ev);
}

static void pointer_leave(void *data, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface) {
    (void)p;
    (void)serial;
    (void)surface;
    SpWindow *w = (SpWindow *)data;
    w->pointer_inside = false;
    pointer_flush_wheel(w); /* don't leak a pending frame across focus */
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_LEAVE;
    feed(w, &ev);
}

static void pointer_motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t sx,
                           wl_fixed_t sy) {
    (void)p;
    (void)time;
    SpWindow *w = (SpWindow *)data;
    w->pointer_x = wl_fixed_to_double(sx);
    w->pointer_y = wl_fixed_to_double(sy);
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_MOVE;
    ev.pointer.x = (float)w->pointer_x;
    ev.pointer.y = (float)w->pointer_y;
    feed(w, &ev);
}

static void pointer_button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time,
                           uint32_t button, uint32_t state) {
    (void)p;
    (void)time;
    SpWindow *w = (SpWindow *)data;
    SpMouseButton which = map_button(button);
    if (which == SP_MOUSE_NONE) return;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        /* kept for xdg_toplevel.move (header-bar dragging) */
        w->pointer_press_serial = serial;
        w->pointer_pressed = true;
    } else {
        w->pointer_pressed = false;
    }
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = state == WL_POINTER_BUTTON_STATE_PRESSED ? SP_EVENT_POINTER_DOWN
                                                       : SP_EVENT_POINTER_UP;
    ev.button.which = which;
    ev.button.x = (float)w->pointer_x;
    ev.button.y = (float)w->pointer_y;
    feed(w, &ev);
}

static void pointer_axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis,
                         wl_fixed_t value) {
    (void)p;
    (void)time;
    SpWindow *w = (SpWindow *)data;
    double v = wl_fixed_to_double(value);
    /* Positive axis value = scroll down/right; the sign flip to the UI
     * convention happens once, in pointer_flush_wheel(). */
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        w->wheel_v = true;
        w->wheel_smooth_v += v;
    } else if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
        w->wheel_h = true;
        w->wheel_smooth_h += v;
    }
    /* On wl_pointer < 5 there is no frame event; emit immediately. */
    if (wl_pointer_get_version(w->pointer) < WL_POINTER_AXIS_STOP_SINCE_VERSION) {
        pointer_flush_wheel(w);
    }
}

static void pointer_frame(void *data, struct wl_pointer *p) {
    (void)p;
    pointer_flush_wheel((SpWindow *)data);
}

static void pointer_axis_source(void *data, struct wl_pointer *p, uint32_t axis_source) {
    (void)data;
    (void)p;
    (void)axis_source; /* wheel vs finger both handled by the frame path */
}

static void pointer_axis_stop(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis) {
    (void)data;
    (void)p;
    (void)time;
    (void)axis; /* we emit per frame, not on stop */
}

static void pointer_axis_discrete(void *data, struct wl_pointer *p, uint32_t axis,
                                  int32_t discrete) {
    (void)p;
    SpWindow *w = (SpWindow *)data;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        w->wheel_v = true;
        w->wheel_disc_v += discrete;
    } else if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
        w->wheel_h = true;
        w->wheel_disc_h += discrete;
    }
}

static void pointer_axis_value120(void *data, struct wl_pointer *p, uint32_t axis,
                                  int32_t value120) {
    (void)p;
    SpWindow *w = (SpWindow *)data;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
        w->wheel_v = true;
        w->wheel_v120_v += value120;
    } else if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
        w->wheel_h = true;
        w->wheel_v120_h += value120;
    }
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
    .axis_value120 = pointer_axis_value120,
};

/* ---- keyboard -------------------------------------------------------------- */

static SpKey map_keysym(xkb_keysym_t sym) {
    if (sym >= XKB_KEY_a && sym <= XKB_KEY_z) return (SpKey)(SP_KEY_A + (sym - XKB_KEY_a));
    if (sym >= XKB_KEY_A && sym <= XKB_KEY_Z) return (SpKey)(SP_KEY_A + (sym - XKB_KEY_A));
    if (sym >= XKB_KEY_0 && sym <= XKB_KEY_9) return (SpKey)(SP_KEY_0 + (sym - XKB_KEY_0));
    if (sym >= XKB_KEY_KP_0 && sym <= XKB_KEY_KP_9)
        return (SpKey)(SP_KEY_KP_0 + (sym - XKB_KEY_KP_0));
    switch (sym) {
    case XKB_KEY_Escape: return SP_KEY_ESCAPE;
    case XKB_KEY_Return: return SP_KEY_ENTER;
    case XKB_KEY_KP_Enter: return SP_KEY_KP_ENTER;
    case XKB_KEY_Num_Lock: return SP_KEY_NUM_LOCK;
    case XKB_KEY_KP_Add: return SP_KEY_KP_ADD;
    case XKB_KEY_KP_Subtract: return SP_KEY_KP_SUBTRACT;
    case XKB_KEY_KP_Multiply: return SP_KEY_KP_MULTIPLY;
    case XKB_KEY_KP_Divide: return SP_KEY_KP_DIVIDE;
    case XKB_KEY_KP_Decimal:
    case XKB_KEY_KP_Separator: return SP_KEY_KP_DECIMAL;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab: return SP_KEY_TAB;
    case XKB_KEY_BackSpace: return SP_KEY_BACKSPACE;
    case XKB_KEY_Delete:
    case XKB_KEY_KP_Delete: return SP_KEY_DELETE;
    case XKB_KEY_Insert:
    case XKB_KEY_KP_Insert: return SP_KEY_INSERT;
    case XKB_KEY_space:
    case XKB_KEY_KP_Space: return SP_KEY_SPACE;
    case XKB_KEY_Left:
    case XKB_KEY_KP_Left: return SP_KEY_LEFT;
    case XKB_KEY_Right:
    case XKB_KEY_KP_Right: return SP_KEY_RIGHT;
    case XKB_KEY_Up:
    case XKB_KEY_KP_Up: return SP_KEY_UP;
    case XKB_KEY_Down:
    case XKB_KEY_KP_Down: return SP_KEY_DOWN;
    case XKB_KEY_Home:
    case XKB_KEY_KP_Home: return SP_KEY_HOME;
    case XKB_KEY_End:
    case XKB_KEY_KP_End: return SP_KEY_END;
    case XKB_KEY_Prior:
    case XKB_KEY_KP_Prior: return SP_KEY_PAGE_UP;
    case XKB_KEY_Next:
    case XKB_KEY_KP_Next: return SP_KEY_PAGE_DOWN;
    case XKB_KEY_minus: return SP_KEY_MINUS;
    case XKB_KEY_equal:
    case XKB_KEY_KP_Equal: return SP_KEY_EQUAL;
    case XKB_KEY_bracketleft: return SP_KEY_LEFT_BRACKET;
    case XKB_KEY_bracketright: return SP_KEY_RIGHT_BRACKET;
    case XKB_KEY_backslash: return SP_KEY_BACKSLASH;
    case XKB_KEY_semicolon: return SP_KEY_SEMICOLON;
    case XKB_KEY_apostrophe: return SP_KEY_APOSTROPHE;
    case XKB_KEY_grave: return SP_KEY_GRAVE;
    case XKB_KEY_comma: return SP_KEY_COMMA;
    case XKB_KEY_period: return SP_KEY_PERIOD;
    case XKB_KEY_slash: return SP_KEY_SLASH;
    case XKB_KEY_Shift_L:
    case XKB_KEY_Shift_R: return SP_KEY_SHIFT;
    case XKB_KEY_Control_L:
    case XKB_KEY_Control_R: return SP_KEY_CTRL;
    case XKB_KEY_Alt_L:
    case XKB_KEY_Alt_R:
    case XKB_KEY_ISO_Level3_Shift: return SP_KEY_ALT;
    case XKB_KEY_Super_L:
    case XKB_KEY_Super_R: return SP_KEY_SUPER;
    case XKB_KEY_F1: return SP_KEY_F1;
    case XKB_KEY_F2: return SP_KEY_F2;
    case XKB_KEY_F3: return SP_KEY_F3;
    case XKB_KEY_F4: return SP_KEY_F4;
    case XKB_KEY_F5: return SP_KEY_F5;
    case XKB_KEY_F6: return SP_KEY_F6;
    case XKB_KEY_F7: return SP_KEY_F7;
    case XKB_KEY_F8: return SP_KEY_F8;
    case XKB_KEY_F9: return SP_KEY_F9;
    case XKB_KEY_F10: return SP_KEY_F10;
    case XKB_KEY_F11: return SP_KEY_F11;
    case XKB_KEY_F12: return SP_KEY_F12;
    default: return SP_KEY_UNKNOWN;
    }
}

static uint32_t compute_mods(SpWindow *w) {
    if (!w->xkb_state) return 0;
    uint32_t m = 0;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_SHIFT,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= SP_MOD_SHIFT;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_CTRL,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= SP_MOD_CTRL;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_ALT,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= SP_MOD_ALT;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_LOGO,
                                     XKB_STATE_MODS_EFFECTIVE) > 0)
        m |= SP_MOD_SUPER;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_CAPS,
                                     XKB_STATE_MODS_LOCKED) > 0)
        m |= SP_MOD_CAPS_LOCK;
    if (xkb_state_mod_name_is_active(w->xkb_state, XKB_MOD_NAME_NUM,
                                     XKB_STATE_MODS_LOCKED) > 0)
        m |= SP_MOD_NUM_LOCK;
    return m;
}

static void emit_text_for_key(SpWindow *w, xkb_keycode_t kc, uint32_t mods) {
    if (!w->xkb_state) return;
    if (mods & (SP_MOD_CTRL | SP_MOD_ALT | SP_MOD_SUPER)) return;
    char buf[32];
    int n = xkb_state_key_get_utf8(w->xkb_state, kc, buf, (size_t)sizeof(buf));
    if (n <= 0) return;
    unsigned char c0 = (unsigned char)buf[0];
    if (c0 < 0x20 || c0 == 0x7f) return; /* control keys are handled via SP_KEY_* */
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_TEXT;
    size_t len = (size_t)n;
    if (len >= sizeof(ev.text.utf8)) len = sizeof(ev.text.utf8) - 1;
    memcpy(ev.text.utf8, buf, len);
    ev.text.utf8[len] = '\0';
    feed(w, &ev);
}

static void keyboard_keymap(void *data, struct wl_keyboard *kb, uint32_t format, int32_t fd,
                            uint32_t size) {
    (void)kb;
    SpWindow *w = (SpWindow *)data;
    if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
        close(fd);
        return;
    }
    char *map = (char *)mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;

    struct xkb_keymap *keymap =
        xkb_keymap_new_from_string(w->xkb_ctx, map, XKB_KEYMAP_FORMAT_TEXT_V1,
                                   XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(map, (size_t)size);
    if (!keymap) return;
    struct xkb_state *state = xkb_state_new(keymap);
    if (!state) {
        xkb_keymap_unref(keymap);
        return;
    }
    if (w->xkb_state) xkb_state_unref(w->xkb_state);
    if (w->xkb_keymap) xkb_keymap_unref(w->xkb_keymap);
    w->xkb_keymap = keymap;
    w->xkb_state = state;
    w->mods = compute_mods(w);
}

static void keyboard_enter(void *data, struct wl_keyboard *kb, uint32_t serial,
                           struct wl_surface *surface, struct wl_array *keys) {
    (void)kb;
    (void)serial;
    (void)surface;
    SpWindow *w = (SpWindow *)data;
    /* Focus was gained while keys were held: seed client-side repeat with the
     * most recently pressed one so held keys keep repeating. */
    if (keys && keys->size >= sizeof(uint32_t) && w->repeat_rate > 0) {
        const uint32_t *arr = (const uint32_t *)keys->data;
        uint32_t n = keys->size / (uint32_t)sizeof(uint32_t);
        uint32_t last = arr[n - 1];
        w->repeating = true;
        w->repeat_evdev = last;
        w->repeat_code = map_keysym(w->xkb_state
                                        ? xkb_state_key_get_one_sym(w->xkb_state, last + 8)
                                        : XKB_KEY_NoSymbol);
        w->repeat_next_ms = now_ms() + (double)w->repeat_delay;
    }
}

static void keyboard_leave(void *data, struct wl_keyboard *kb, uint32_t serial,
                           struct wl_surface *surface) {
    (void)kb;
    (void)serial;
    (void)surface;
    SpWindow *w = (SpWindow *)data;
    w->repeating = false;
}

static void keyboard_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time,
                         uint32_t key, uint32_t state) {
    (void)kb;
    (void)serial;
    (void)time;
    SpWindow *w = (SpWindow *)data;
    xkb_keycode_t kc = (xkb_keycode_t)(key + 8);
    xkb_keysym_t sym =
        w->xkb_state ? xkb_state_key_get_one_sym(w->xkb_state, kc) : XKB_KEY_NoSymbol;
    SpKey code = map_keysym(sym);

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_KEY_DOWN;
        ev.key.code = code;
        ev.key.repeat = false;
        ev.key.mods = w->mods;
        feed(w, &ev);
        emit_text_for_key(w, kc, w->mods);
        if (w->repeat_rate > 0) {
            w->repeating = true;
            w->repeat_evdev = key;
            w->repeat_code = code;
            w->repeat_next_ms = now_ms() + (double)w->repeat_delay;
        }
    } else {
        if (w->repeating && w->repeat_evdev == key) w->repeating = false;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_KEY_UP;
        ev.key.code = code;
        ev.key.mods = w->mods;
        feed(w, &ev);
    }
}

static void keyboard_modifiers(void *data, struct wl_keyboard *kb, uint32_t serial,
                               uint32_t depressed, uint32_t latched, uint32_t locked,
                               uint32_t group) {
    (void)kb;
    (void)serial;
    SpWindow *w = (SpWindow *)data;
    if (!w->xkb_state) return;
    xkb_state_update_mask(w->xkb_state, depressed, latched, locked, 0, 0, group);
    uint32_t mods = compute_mods(w);
    if (mods != w->mods) {
        w->mods = mods;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_MODIFIERS;
        ev.modifiers.mods = mods;
        feed(w, &ev);
    }
}

static void keyboard_repeat_info(void *data, struct wl_keyboard *kb, int32_t rate,
                                 int32_t delay) {
    (void)kb;
    SpWindow *w = (SpWindow *)data;
    w->repeat_rate = rate > 0 ? (uint32_t)rate : 0;
    w->repeat_delay = delay > 0 ? (uint32_t)delay : 0;
    if (w->repeat_rate == 0) w->repeating = false;
}

static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keyboard_keymap,
    .enter = keyboard_enter,
    .leave = keyboard_leave,
    .key = keyboard_key,
    .modifiers = keyboard_modifiers,
    .repeat_info = keyboard_repeat_info,
};

static void handle_repeat(SpWindow *w) {
    if (!w->repeating || w->repeat_rate == 0 || !w->xkb_state) return;
    double now = now_ms();
    if (now < w->repeat_next_ms) return;
    w->repeat_next_ms = now + 1000.0 / (double)w->repeat_rate;
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_KEY_DOWN;
    ev.key.code = w->repeat_code;
    ev.key.repeat = true;
    ev.key.mods = w->mods;
    feed(w, &ev);
    emit_text_for_key(w, (xkb_keycode_t)(w->repeat_evdev + 8), w->mods);
}

/* ---- outputs ---------------------------------------------------------------- */

static void output_geometry(void *data, struct wl_output *out, int32_t x, int32_t y,
                            int32_t phys_w, int32_t phys_h, int32_t subpixel, const char *make,
                            const char *model, int32_t transform) {
    (void)data;
    (void)out;
    (void)x;
    (void)y;
    (void)phys_w;
    (void)phys_h;
    (void)subpixel;
    (void)make;
    (void)model;
    (void)transform;
}

static void output_mode(void *data, struct wl_output *out, uint32_t flags, int32_t width,
                        int32_t height, int32_t refresh) {
    (void)data;
    (void)out;
    (void)flags;
    (void)width;
    (void)height;
    (void)refresh;
}

static void output_done(void *data, struct wl_output *out) {
    (void)out;
    update_scale((SpWindow *)data);
}

static void output_scale(void *data, struct wl_output *out, int32_t scale) {
    (void)out;
    SpWindow *w = (SpWindow *)data;
    for (uint32_t i = 0; i < w->output_count; i++) {
        if (w->outputs[i].obj == out) {
            w->outputs[i].scale = scale;
            return;
        }
    }
}

static void output_name(void *data, struct wl_output *out, const char *name) {
    (void)data;
    (void)out;
    (void)name;
}

static void output_description(void *data, struct wl_output *out, const char *description) {
    (void)data;
    (void)out;
    (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static SpWlOutput *find_output(SpWindow *w, struct wl_output *obj) {
    for (uint32_t i = 0; i < w->output_count; i++)
        if (w->outputs[i].obj == obj) return &w->outputs[i];
    return NULL;
}

/* ---- wl_surface (enter/leave outputs, preferred scale) ---------------------- */

static void surface_enter(void *data, struct wl_surface *s, struct wl_output *out) {
    (void)s;
    SpWindow *w = (SpWindow *)data;
    SpWlOutput *o = find_output(w, out);
    if (o && !o->entered) {
        o->entered = true;
        update_scale(w);
    }
}

static void surface_leave(void *data, struct wl_surface *s, struct wl_output *out) {
    (void)s;
    SpWindow *w = (SpWindow *)data;
    SpWlOutput *o = find_output(w, out);
    if (o && o->entered) {
        o->entered = false;
        update_scale(w);
    }
}

static void surface_preferred_buffer_scale(void *data, struct wl_surface *s, int32_t factor) {
    (void)s;
    SpWindow *w = (SpWindow *)data;
    w->has_pref_scale = true;
    w->pref_scale = factor;
    update_scale(w);
}

static void surface_preferred_buffer_transform(void *data, struct wl_surface *s,
                                               uint32_t transform) {
    /* Rotated/flipped panels are out of scope: we always paint upright. */
    (void)data;
    (void)s;
    (void)transform;
}

static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter,
    .leave = surface_leave,
    .preferred_buffer_scale = surface_preferred_buffer_scale,
    .preferred_buffer_transform = surface_preferred_buffer_transform,
};

static void fractional_preferred_scale(void *data, struct wp_fractional_scale_v1 *frac,
                                       uint32_t value120) {
    (void)frac;
    SpWindow *w = (SpWindow *)data;
    w->has_frac_pref = true;
    w->frac_pref = value120;
    update_scale(w);
}

static const struct wp_fractional_scale_v1_listener fractional_listener = {
    .preferred_scale = fractional_preferred_scale,
};

/* ---- seat / registry -------------------------------------------------------- */

static void destroy_pointer(SpWindow *w) {
    if (!w->pointer) return;
    if (wl_pointer_get_version(w->pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
        wl_pointer_release(w->pointer);
    else
        wl_pointer_destroy(w->pointer);
    w->pointer = NULL;
    w->pointer_inside = false;
    w->pointer_enter_serial = 0;
    w->pointer_pressed = false;
    pointer_flush_wheel(w);
}

static void destroy_keyboard(SpWindow *w) {
    if (!w->keyboard) return;
    if (wl_keyboard_get_version(w->keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
        wl_keyboard_release(w->keyboard);
    else
        wl_keyboard_destroy(w->keyboard);
    w->keyboard = NULL;
    w->repeating = false;
}

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    SpWindow *w = (SpWindow *)data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !w->pointer) {
        w->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(w->pointer, &pointer_listener, w);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && w->pointer) {
        destroy_pointer(w);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !w->keyboard) {
        w->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(w->keyboard, &keyboard_listener, w);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && w->keyboard) {
        destroy_keyboard(w);
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

static void bind_output(SpWindow *w, struct wl_registry *reg, uint32_t name, uint32_t version) {
    if (w->output_count >= SP_WL_MAX_OUTPUTS) return;
    uint32_t v = version < 4 ? version : 4;
    struct wl_output *out = wl_registry_bind(reg, name, &wl_output_interface, v);
    if (!out) return;
    SpWlOutput *o = &w->outputs[w->output_count++];
    o->obj = out;
    o->registry_name = name;
    o->scale = 1;
    o->entered = false;
    wl_output_add_listener(out, &output_listener, w);
}

static void remove_output(SpWindow *w, uint32_t name) {
    for (uint32_t i = 0; i < w->output_count; i++) {
        if (w->outputs[i].registry_name != name) continue;
        wl_output_destroy(w->outputs[i].obj);
        memmove(&w->outputs[i], &w->outputs[i + 1],
                (w->output_count - i - 1) * sizeof(SpWlOutput));
        w->output_count--;
        update_scale(w);
        return;
    }
}

static void registry_global(void *data, struct wl_registry *reg, uint32_t name,
                            const char *iface, uint32_t version) {
    SpWindow *w = (SpWindow *)data;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        /* v6 adds preferred_buffer_scale/transform on wl_surface. */
        uint32_t v = version < 6 ? version : 6;
        w->compositor = wl_registry_bind(reg, name, &wl_compositor_interface, v);
        w->name_compositor = name;
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        w->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
        w->name_shm = name;
    } else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
        w->wm_base = wl_registry_bind(reg, name, &xdg_wm_base_interface, 1);
        w->name_wm_base = name;
        xdg_wm_base_add_listener(w->wm_base, &wm_base_listener, w);
    } else if (strcmp(iface, wl_seat_interface.name) == 0 && !w->seat) {
        /* v5 frame/axis_discrete, v8 axis_value120 for wheel events. */
        uint32_t v = version < 8 ? version : 8;
        w->seat = wl_registry_bind(reg, name, &wl_seat_interface, v);
        w->name_seat = name;
        wl_seat_add_listener(w->seat, &seat_listener, w);
    } else if (strcmp(iface, wl_output_interface.name) == 0) {
        bind_output(w, reg, name, version);
    } else if (strcmp(iface, zxdg_decoration_manager_v1_interface.name) == 0 &&
               !w->deco_mgr) {
        w->deco_mgr = wl_registry_bind(reg, name, &zxdg_decoration_manager_v1_interface, 1);
        w->name_deco_mgr = name;
    } else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0 &&
               !w->frac_mgr) {
        w->frac_mgr = wl_registry_bind(reg, name, &wp_fractional_scale_manager_v1_interface, 1);
        w->name_frac_mgr = name;
    }
}

static void registry_global_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)reg;
    SpWindow *w = (SpWindow *)data;
    if (name == w->name_seat) {
        w->name_seat = 0;
        destroy_keyboard(w);
        destroy_pointer(w);
        if (w->seat) {
            if (wl_seat_get_version(w->seat) >= WL_SEAT_RELEASE_SINCE_VERSION)
                wl_seat_release(w->seat);
            else
                wl_seat_destroy(w->seat);
            w->seat = NULL;
        }
        return;
    }
    if (name == w->name_frac_mgr) {
        w->name_frac_mgr = 0;
        if (w->fractional) {
            wp_fractional_scale_v1_destroy(w->fractional);
            w->fractional = NULL;
        }
        if (w->frac_mgr) {
            wp_fractional_scale_manager_v1_destroy(w->frac_mgr);
            w->frac_mgr = NULL;
        }
        /* Keep the last reported scale; the window is still on the same outputs. */
        return;
    }
    if (name == w->name_deco_mgr) {
        w->name_deco_mgr = 0;
        if (w->toplevel_deco) {
            zxdg_toplevel_decoration_v1_destroy(w->toplevel_deco);
            w->toplevel_deco = NULL;
        }
        if (w->deco_mgr) {
            zxdg_decoration_manager_v1_destroy(w->deco_mgr);
            w->deco_mgr = NULL;
        }
        return;
    }
    remove_output(w, name);
    /* Removing compositor/shm/wm_base mid-session would be a compositor bug;
     * the window keeps its proxies (they die with the connection). */
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

/* ---- error reporting ---------------------------------------------------------- */

static void log_display_error(SpWindow *w) {
    if (!w->display) return;
    int err = wl_display_get_error(w->display);
    if (err == EPROTO) {
        const struct wl_interface *iface = NULL;
        uint32_t code = 0;
        wl_display_get_protocol_error(w->display, &iface, &code);
        fprintf(stderr, "[spruce.wayland] protocol error: %s (code %u)\n",
                iface ? iface->name : "unknown", code);
    } else {
        fprintf(stderr, "[spruce.wayland] display connection lost (errno %d: %s)\n", err,
                strerror(err));
    }
}

/* ---- public API ------------------------------------------------------------- */

static char *sp__wl_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

SpWindow *sp_window_create(const char *title, uint32_t width, uint32_t height) {
    if (width == 0) width = 800;
    if (height == 0) height = 600;
    SpWindow *w = (SpWindow *)calloc(1, sizeof(SpWindow));
    if (!w) return NULL;
    w->width = w->pending_w = w->restore_w = width;
    w->height = w->pending_h = w->restore_h = height;
    w->scale = 1.0f;
    w->repeat_rate = 25;
    w->repeat_delay = 400;

    w->display = wl_display_connect(NULL);
    if (!w->display) {
        fprintf(stderr, "[spruce.wayland] failed to connect to Wayland display\n");
        free(w);
        return NULL;
    }
    w->xkb_ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);

    w->registry = wl_display_get_registry(w->display);
    wl_registry_add_listener(w->registry, &registry_listener, w);
    wl_display_roundtrip(w->display);

    if (!w->compositor || !w->wm_base) {
        fprintf(stderr, "[spruce.wayland] missing wl_compositor or xdg_wm_base\n");
        sp_window_destroy(w);
        return NULL;
    }
    w->surface = wl_compositor_create_surface(w->compositor);
    if (!w->surface) {
        sp_window_destroy(w);
        return NULL;
    }
    wl_surface_add_listener(w->surface, &surface_listener, w);
    /* Opt in to fractional scaling events (buffer scaling itself stays with
     * the driver's Wayland WSI; we only report the number to the app). */
    if (w->frac_mgr) {
        w->fractional = wp_fractional_scale_manager_v1_get_fractional_scale(w->frac_mgr,
                                                                            w->surface);
        if (w->fractional)
            wp_fractional_scale_v1_add_listener(w->fractional, &fractional_listener, w);
    }
    w->xdg_surface = xdg_wm_base_get_xdg_surface(w->wm_base, w->surface);
    xdg_surface_add_listener(w->xdg_surface, &xdg_surface_listener, w);
    w->toplevel = xdg_surface_get_toplevel(w->xdg_surface);
    xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
    /* Ask for server-side decorations where the compositor supports it. */
    if (w->deco_mgr && w->toplevel) {
        w->toplevel_deco =
            zxdg_decoration_manager_v1_get_toplevel_decoration(w->deco_mgr, w->toplevel);
        if (w->toplevel_deco) {
            zxdg_toplevel_decoration_v1_set_mode(w->toplevel_deco,
                                                 ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
            zxdg_toplevel_decoration_v1_add_listener(w->toplevel_deco, &deco_listener, w);
        }
    }
    if (title) xdg_toplevel_set_title(w->toplevel, title);
    w->title = sp__wl_strdup(title ? title : "");
    xdg_toplevel_set_app_id(w->toplevel, "spruce");
    wl_surface_commit(w->surface);
    wl_display_roundtrip(w->display); /* initial configure + output enter/scale events */
    update_scale(w);
    wl_display_flush(w->display);
    return w;
}

void sp_window_destroy(SpWindow *w) {
    if (!w) return;
    if (w->keyboard) destroy_keyboard(w);
    if (w->pointer) destroy_pointer(w);
    if (w->cursor_surface) wl_surface_destroy(w->cursor_surface);
    if (w->cursor_theme) wl_cursor_theme_destroy(w->cursor_theme);
    if (w->toplevel_deco) zxdg_toplevel_decoration_v1_destroy(w->toplevel_deco);
    if (w->toplevel) xdg_toplevel_destroy(w->toplevel);
    if (w->xdg_surface) xdg_surface_destroy(w->xdg_surface);
    if (w->surface) wl_surface_destroy(w->surface);
    if (w->fractional) wp_fractional_scale_v1_destroy(w->fractional);
    if (w->frac_mgr) wp_fractional_scale_manager_v1_destroy(w->frac_mgr);
    if (w->deco_mgr) zxdg_decoration_manager_v1_destroy(w->deco_mgr);
    for (uint32_t i = 0; i < w->output_count; i++) wl_output_destroy(w->outputs[i].obj);
    w->output_count = 0;
    if (w->seat) {
        if (wl_seat_get_version(w->seat) >= WL_SEAT_RELEASE_SINCE_VERSION)
            wl_seat_release(w->seat);
        else
            wl_seat_destroy(w->seat);
        w->seat = NULL;
    }
    if (w->wm_base) xdg_wm_base_destroy(w->wm_base);
    if (w->shm) wl_shm_destroy(w->shm);
    if (w->compositor) wl_compositor_destroy(w->compositor);
    if (w->registry) wl_registry_destroy(w->registry);
    if (w->xkb_state) xkb_state_unref(w->xkb_state);
    if (w->xkb_keymap) xkb_keymap_unref(w->xkb_keymap);
    if (w->xkb_ctx) xkb_context_unref(w->xkb_ctx);
    free(w->title);
    if (w->display) {
        wl_display_flush(w->display);
        wl_display_disconnect(w->display);
    }
    free(w);
}

bool sp_window_should_close(const SpWindow *win) {
    if (!win) return true;
    return win->should_close || win->display_dead;
}

void sp_window_request_close(SpWindow *win) {
    if (win) win->should_close = true;
}

void sp_window_get_size(const SpWindow *win, uint32_t *width, uint32_t *height) {
    if (!win) {
        if (width) *width = 0;
        if (height) *height = 0;
        return;
    }
    if (width) *width = win->width;
    if (height) *height = win->height;
}

bool sp_window_native_surface(const SpWindow *win, SpNativeSurfaceType *type, void **display,
                              void **surface) {
    if (!win || !win->display || !win->surface) return false;
    if (type) *type = SP_NATIVE_WAYLAND;
    if (display) *display = win->display;
    if (surface) *surface = win->surface;
    return true;
}

float sp_window_get_content_scale(const SpWindow *win) {
    return win ? win->scale : 1.0f;
}

void sp_window_set_cursor(SpWindow *win, SpCursor cursor) {
    if (!win || win->cursor == cursor) return;
    win->cursor = cursor;
    apply_cursor(win);
    if (win->display) wl_display_flush(win->display);
}

void sp_window_set_title(SpWindow *win, const char *title) {
    if (!win || !win->toplevel || !title) return;
    xdg_toplevel_set_title(win->toplevel, title);
    free(win->title);
    win->title = sp__wl_strdup(title);
    if (win->display) wl_display_flush(win->display);
}

void sp_window_set_min_size(SpWindow *win, uint32_t min_width, uint32_t min_height) {
    if (!win || !win->toplevel) return;
    xdg_toplevel_set_min_size(win->toplevel, (int32_t)min_width, (int32_t)min_height);
    if (win->display) wl_display_flush(win->display);
}

void sp_window_iconify(SpWindow *win) {
    if (!win || !win->toplevel) return;
    xdg_toplevel_set_minimized(win->toplevel);
    if (win->display) wl_display_flush(win->display);
}

void sp_window_set_maximized(SpWindow *win, bool maximized) {
    if (!win || !win->toplevel) return;
    if (maximized)
        xdg_toplevel_set_maximized(win->toplevel);
    else
        xdg_toplevel_unset_maximized(win->toplevel);
    if (win->display) wl_display_flush(win->display);
}

void sp_window_set_fullscreen(SpWindow *win, bool fullscreen) {
    if (!win || !win->toplevel) return;
    if (fullscreen)
        xdg_toplevel_set_fullscreen(win->toplevel, NULL);
    else
        xdg_toplevel_unset_fullscreen(win->toplevel);
    if (win->display) wl_display_flush(win->display);
}

bool sp_window_is_maximized(const SpWindow *win) {
    return win ? win->is_maximized : false;
}

const char *sp_window_get_title(const SpWindow *win) {
    return win ? win->title : NULL;
}

void sp_window_set_custom_decorations(SpWindow *win, bool custom) {
    if (!win || win->custom_decorations == custom) return;
    win->custom_decorations = custom;
    if (!win->toplevel_deco) {
        /* no zxdg_decoration_v1: the compositor draws its own bar and there
         * is no way to ask it to stop; the header still works as a toolbar */
        if (custom)
            fprintf(stderr, "[spruce.wayland] compositor has no xdg-decoration "
                            "protocol; keeping server-side decorations\n");
        return;
    }
    zxdg_toplevel_decoration_v1_set_mode(
        win->toplevel_deco, custom ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE
                                   : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    if (win->display) wl_display_flush(win->display);
}

bool sp_window_get_custom_decorations(const SpWindow *win) {
    return win ? win->custom_decorations : false;
}

void sp_window_begin_move(SpWindow *win) {
    if (!win || !win->toplevel || !win->seat || !win->pointer_pressed) return;
    xdg_toplevel_move(win->toplevel, win->seat, win->pointer_press_serial);
    if (win->display) wl_display_flush(win->display);
}

/* ---- window-op table for header bars (sp_ui_set_window) ---------------------- */

static const SpWindowOps sp__wl_window_ops = {
    .begin_move = sp_window_begin_move,
    .is_maximized = sp_window_is_maximized,
    .set_maximized = sp_window_set_maximized,
    .request_close = sp_window_request_close,
    .iconify = sp_window_iconify,
    .get_title = sp_window_get_title,
};

void sp_ui_set_window(SpUi *ui, SpWindow *window) {
    if (!ui) return;
    ui->window = window;
    ui->win_ops = window ? &sp__wl_window_ops : NULL;
}

void sp_window_pump(SpWindow *w, SpUi *ui, int timeout_ms) {
    if (!w || !w->display) return;
    w->pump_ui = ui;
    if (!w->should_close && !w->display_dead) {
        wl_display_dispatch_pending(w->display);
        wl_display_flush(w->display);

        int wait = timeout_ms;
        if (w->repeating && w->repeat_rate > 0) {
            double due = w->repeat_next_ms - now_ms();
            int ms = due <= 0.0 ? 0 : (int)ceil(due);
            if (wait < 0 || ms < wait) wait = ms;
        }

        if (wl_display_prepare_read(w->display) != 0) {
            /* Events are already queued; drain them without blocking. */
            wl_display_dispatch_pending(w->display);
            wl_display_flush(w->display);
        } else {
            wl_display_flush(w->display);
            struct pollfd pfd;
            pfd.fd = wl_display_get_fd(w->display);
            pfd.events = POLLIN;
            pfd.revents = 0;
            int pr = poll(&pfd, 1, wait);
            if (pr > 0 && (pfd.revents & POLLIN)) {
                if (wl_display_read_events(w->display) < 0) {
                    log_display_error(w);
                    w->display_dead = true;
                }
            } else {
                wl_display_cancel_read(w->display);
                if (pr > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                    log_display_error(w);
                    w->display_dead = true;
                }
            }
            if (!w->display_dead) {
                if (wl_display_dispatch_pending(w->display) < 0) {
                    log_display_error(w);
                    w->display_dead = true;
                }
                wl_display_flush(w->display);
            }
        }
        if (!w->display_dead) handle_repeat(w);
    }
    if (w->display_dead && !w->should_close) {
        w->should_close = true;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_QUIT;
        feed(w, &ev);
    }
    w->pump_ui = NULL;
}
