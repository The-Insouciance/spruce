/* Spruce - application convenience layer implementation (see spruce/spruce.h).
 *
 * Owns the window, UI context and renderer and runs the frame loop so
 * applications only contain UI code. Renderer selection: native Metal on
 * macOS, Vulkan on Wayland/Win32. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L /* clock_gettime(CLOCK_MONOTONIC) */
#endif
#include "spruce/spruce.h"
#include "spruce/spruce_vk.h"
#include "spruce/spruce_metal.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

struct SpApp {
    SpWindow *window;
    SpUi *ui;
#if defined(__APPLE__)
    SpMetalRenderer *renderer;
#else
    SpVkRenderer *renderer;
#endif
    double last_time;
    bool animating;
    bool has_rendered;
    uint32_t last_width, last_height;
    float last_scale;

    /* header bar bookkeeping (SpAppDesc.header) */
    int header_mode;
    bool header_checked;
};

/* Depth-first search for a SP_NODE_HEADER bar (the app's own chrome). */
static SpNode *find_header_node(SpNode *n) {
    if (!n) return NULL;
    if (sp_node_get_type(n) == SP_NODE_HEADER) return n;
    uint32_t count = sp_node_get_child_count(n);
    for (uint32_t i = 0; i < count; i++) {
        SpNode *hit = find_header_node(sp_node_get_child(n, i));
        if (hit) return hit;
    }
    return NULL;
}

/* ------------------------------------------------------------------------- */
/* Platform plumbing the end developer should not have to write              */
/* ------------------------------------------------------------------------- */

#if defined(_WIN32)
static bool sp__win_console;

/* GUI-subsystem builds: attach to a parent terminal for diagnostics when
 * launched from cmd/PowerShell; double-click launches get no console. */
static void sp__attach_parent_console(void) {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        sp__win_console = true;
    }
}

/* Surface fatal errors when no console is attached (double-click launch). */
static void sp__report_error(const char *title, const char *msg) {
    if (!sp__win_console) MessageBoxA(NULL, msg, title, MB_OK | MB_ICONERROR);
}
#else
static void sp__attach_parent_console(void) {}
static void sp__report_error(const char *title, const char *msg) {
    (void)title;
    (void)msg;
}
#endif

static double sp__now_seconds(void) {
#if defined(_WIN32)
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

/* Report a fatal startup error: copy to `err`, log to stderr and, when no
 * console is attached (Windows GUI-subsystem launch, where stderr is
 * invisible), show a message box. */
static void sp__startup_error(char *err, size_t err_size, const char *box_title,
                              const char *fmt, ...) {
    char msg[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (err && err_size > 0)
        snprintf(err, err_size, "%s", msg);
    fprintf(stderr, "[spruce] %s\n", msg);
    sp__report_error(box_title, msg);
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

SpApp *sp_app_create(const SpAppDesc *desc, char *err, size_t err_size) {
    SpAppDesc d;
    if (desc)
        d = *desc;
    else
        memset(&d, 0, sizeof(d));
    const char *title = d.title ? d.title : "Spruce App";
    uint32_t width = d.width ? d.width : 940;
    uint32_t height = d.height ? d.height : 660;

    sp__attach_parent_console();

    SpApp *app = calloc(1, sizeof(*app));
    if (!app) {
        sp__startup_error(err, err_size, title, "out of memory");
        return NULL;
    }
    app->header_mode = d.header ? d.header : SP_APP_HEADER_DEFAULT;

    app->window = sp_window_create(title, width, height);
    if (!app->window) {
        sp__startup_error(err, err_size, title, "failed to create a window");
        free(app);
        return NULL;
    }
    /* client-drawn chrome: the header bar replaces the native title bar
     * (set before the first Wayland configure so there is no native-bar
     * flash; Windows/macOS switch styles live) */
    if (app->header_mode != SP_APP_HEADER_NONE)
        sp_window_set_custom_decorations(app->window, true);

    app->ui = sp_ui_create(d.theme);
    if (!app->ui) {
        sp__startup_error(err, err_size, title, "failed to create the UI context");
        sp_window_destroy(app->window);
        free(app);
        return NULL;
    }
    sp_ui_set_window(app->ui, app->window);
    if (d.event_listener)
        sp_ui_set_event_listener(app->ui, d.event_listener, d.event_ud);

    /* Renderer for the window's native surface: Metal on macOS, Vulkan on
     * Wayland/Win32. */
    SpNativeSurfaceType stype = SP_NATIVE_WAYLAND;
    void *display = NULL;
    void *surface = NULL;
    if (!sp_window_native_surface(app->window, &stype, &display, &surface)) {
        sp__startup_error(err, err_size, title, "window has no native surface");
        sp_ui_destroy(app->ui);
        sp_window_destroy(app->window);
        free(app);
        return NULL;
    }

    char rerr[256];
#if defined(__APPLE__)
    /* macOS: native Metal renderer on the window's CAMetalLayer. */
    SpMetalSurfaceDesc rdesc;
    memset(&rdesc, 0, sizeof(rdesc));
    rdesc.type = SP_METAL_SURFACE_MACOS;
    rdesc.window = surface;
    app->renderer = sp_metal_create(&rdesc, rerr, sizeof(rerr));
#else
    SpVkSurfaceDesc rdesc;
    memset(&rdesc, 0, sizeof(rdesc));
    rdesc.type = stype == SP_NATIVE_WAYLAND ? SP_VK_SURFACE_WAYLAND : SP_VK_SURFACE_WIN32;
    rdesc.display = display;
    rdesc.window = surface;
    app->renderer = sp_vk_create(&rdesc, rerr, sizeof(rerr));
#endif
    if (!app->renderer) {
        sp__startup_error(err, err_size, title, "renderer init failed: %s", rerr);
        sp_ui_destroy(app->ui);
        sp_window_destroy(app->window);
        free(app);
        return NULL;
    }

    return app;
}

void sp_app_destroy(SpApp *app) {
    if (!app)
        return;
    if (app->renderer) {
#if defined(__APPLE__)
        sp_metal_destroy(app->renderer);
#else
        sp_vk_destroy(app->renderer);
#endif
    }
    if (app->ui)
        sp_ui_destroy(app->ui);
    if (app->window)
        sp_window_destroy(app->window);
    free(app);
}

static bool sp__app_needs_frame(const SpApp *app, uint32_t w, uint32_t h,
                                float content_scale) {
    if (!app->has_rendered)
        return true;
    if (w != app->last_width || h != app->last_height)
        return true;
    if (fabsf(content_scale - app->last_scale) > 1e-4f)
        return true;
    if (app->animating || sp_ui_needs_redraw(app->ui))
        return true;
    /* 0 = queued input or animation, >0 = caret/other wake-up timer. */
    return sp_ui_next_timeout_ms(app->ui) >= 0;
}

bool sp_app_frame(SpApp *app, SpAppFrameFn frame, void *ud) {
    if (!app || sp_window_should_close(app->window))
        return false;

    SpWindow *win = app->window;
    SpUi *ui = app->ui;

    uint32_t w = 0, h = 0;
    sp_window_get_size(win, &w, &h);
    float content_scale = sp_window_get_content_scale(win);

    if (w == 0 || h == 0) {
        /* Minimized: wait for events without spinning or processing frames;
         * restoring the window must render a fresh frame even if it returns
         * to the same size. */
        sp_window_pump(win, ui, -1);
        app->last_time = sp__now_seconds();
        app->has_rendered = false;
        return !sp_window_should_close(win);
    }

    if (!sp__app_needs_frame(app, w, h, content_scale)) {
        /* Idle: nothing animating, nothing changed and no queued input or
         * timer. Block until the platform delivers an event. Ignore the idle
         * wall time for the next frame's delta so animations that start from
         * the event (e.g. hover) do not jump ahead by the whole idle span. */
        sp_window_pump(win, ui, -1);
        app->last_time = sp__now_seconds();
        return !sp_window_should_close(win);
    }

    app->has_rendered = true;
    app->last_width = w;
    app->last_height = h;
    app->last_scale = content_scale;
    sp_ui_set_pixel_scale(ui, content_scale);

    double now = sp__now_seconds();
    float dt = app->last_time > 0.0 ? (float)(now - app->last_time) : 0.0f;
    if (dt < 0.0f)
        dt = 0.0f;
    app->last_time = now;

    if (frame)
        frame(ui, ud);

    /* First frame: with SP_APP_HEADER_AUTO install the default header bar
     * unless the app built its own sp_header_create() chrome (the runtime
     * stand-in for compile-time source scanning; SPRUCE_NO_DEFAULT_HEADER
     * compiles AUTO into NONE). Checked once so apps that build their UI
     * over several frames are not double-chromed. */
    if (!app->header_checked) {
        app->header_checked = true;
        if (app->header_mode == SP_APP_HEADER_AUTO && !find_header_node(sp_ui_root(ui)))
            sp_ui_install_default_header(ui, win);
    }

    sp_ui_frame(ui, (float)w, (float)h, dt);
    if (sp_window_should_close(win))
        return false;
    sp_window_set_cursor(win, sp_ui_get_cursor(ui));

    SpFrame fr = sp_ui_get_frame(ui, content_scale);
#if defined(__APPLE__)
    sp_metal_render(app->renderer, &fr);
#else
    sp_vk_render(app->renderer, &fr);
#endif

    int timeout = sp_ui_next_timeout_ms(ui);
    /* Continuous animation reports 0 ms; pace it at ~60 fps. */
    if (timeout == 0 || (app->animating && (timeout < 0 || timeout > 16)))
        timeout = 16;
    sp_window_pump(win, ui, timeout);
    return !sp_window_should_close(win);
}

void sp_app_set_animating(SpApp *app, bool animating) {
    if (app) app->animating = animating;
}

void sp_app_run(SpApp *app, SpAppFrameFn frame, void *ud) {
    if (!app)
        return;
    /* Deliver initial configure/input events before the first frame. */
    sp_window_pump(app->window, app->ui, 0);
    app->last_time = sp__now_seconds();
    while (sp_app_frame(app, frame, ud)) {}
}

SpWindow *sp_app_window(SpApp *app) {
    return app ? app->window : NULL;
}

SpUi *sp_app_ui(SpApp *app) {
    return app ? app->ui : NULL;
}
