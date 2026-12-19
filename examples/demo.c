/* Spruce demo: retained-tree UI rendered with Vulkan (Linux) or Metal (macOS) */
#define _POSIX_C_SOURCE 200809L
#include <spruce/platform.h>
#include <spruce/spruce.h>
#include <spruce/spruce_vk.h>
#include <spruce/spruce_metal.h>

#include <math.h>
#include <stdio.h>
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

#if defined(_WIN32)
static bool g_win_console;
/* Surface fatal errors when no console is attached (double-click launch). */
static void report_error(const char *msg) {
    if (!g_win_console) MessageBoxA(NULL, msg, "Spruce Demo", MB_OK | MB_ICONERROR);
}
#else
static void report_error(const char *msg) { (void)msg; }
#endif

static SpWindow *g_window;
static SpUi *g_ui;
static SpNode *g_click_label;
static SpNode *g_toggle_label;
static SpNode *g_progress;
static SpNode *g_progress_label;
static SpNode *g_progress_slider;
static SpNode *g_text_echo;
static SpNode *g_scroll_status;
static int g_clicks;
static bool g_auto_progress = true;
static bool g_light_theme;
static bool g_fullscreen;
static SpNode *g_theme_button;

static void on_raw_event(const SpEvent *ev, void *ud) {
    (void)ud;
    if (ev->type == SP_EVENT_KEY_DOWN && ev->key.code == SP_KEY_F11 && !ev->key.repeat) {
        g_fullscreen = !g_fullscreen;
        sp_window_set_fullscreen(g_window, g_fullscreen);
    }
}

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void on_click(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    g_clicks++;
    char buf[64];
    snprintf(buf, sizeof(buf), "Clicked %d time%s", g_clicks, g_clicks == 1 ? "" : "s");
    sp_label_set_text(g_click_label, buf);
}

static void on_toggle(const SpSignal *sig, void *ud) {
    (void)ud;
    sp_label_set_text(g_toggle_label, sig->data.b ? "Toggle: on" : "Toggle: off");
}

static void on_theme(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    g_light_theme = !g_light_theme;
    SpTheme theme = g_light_theme ? sp_theme_light() : sp_theme_dark();
    sp_ui_set_theme(g_ui, &theme);
    sp_button_set_text(g_theme_button, g_light_theme ? "Dark theme" : "Light theme");
}

static void on_quit(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    sp_window_request_close(g_window);
}

static void on_progress_slider(const SpSignal *sig, void *ud) {
    (void)ud;
    double v = sig->data.f;
    if (v < 0.0) v = 0.0;
    if (v > 1.0) v = 1.0;
    char buf[48];
    snprintf(buf, sizeof(buf), "Progress: %d%%", (int)lround(v * 100.0));
    sp_label_set_text(g_progress_label, buf);
    if (!g_auto_progress && g_progress) sp_progress_set_value(g_progress, v);
}

static void on_auto_progress(const SpSignal *sig, void *ud) {
    (void)ud;
    g_auto_progress = sig->data.b;
    if (!g_auto_progress && g_progress && g_progress_slider)
        sp_progress_set_value(g_progress, sp_slider_get_value(g_progress_slider));
}

static void on_text_changed(const SpSignal *sig, void *ud) {
    (void)ud;
    const char *text = sig->data.str ? sig->data.str : "";
    char buf[256];
    if (text[0])
        snprintf(buf, sizeof(buf), "Text: %s", text);
    else
        snprintf(buf, sizeof(buf), "Text: (empty)");
    sp_label_set_text(g_text_echo, buf);
}

static void on_scrolled(const SpSignal *sig, void *ud) {
    (void)ud;
    char buf[64];
    snprintf(buf, sizeof(buf), "offset %.0f", sig->data.vec2.y);
    sp_label_set_text(g_scroll_status, buf);
}

static SpNode *section_label(SpNode *parent, const char *text) {
    SpNode *l = sp_label_create(parent, text);
    sp_label_set_font(l, sp_ui_theme(g_ui)->font_bold);
    sp_label_set_color(l, sp_ui_theme(g_ui)->text_muted);
    return l;
}

static void build_ui(SpUi *ui) {
    SpTheme *th = sp_ui_theme(ui);
    SpNode *root = sp_ui_root(ui);
    sp_node_set_padding(root, 24, 20, 24, 20);
    sp_node_set_gap(root, 14);
    sp_node_set_align(root, SP_ALIGN_STRETCH);

    /* ---- header ---------------------------------------------------------- */
    SpNode *header = sp_row_create(root);
    sp_node_set_align(header, SP_ALIGN_CENTER);
    sp_node_set_justify(header, SP_JUSTIFY_SPACE_BETWEEN);
    sp_node_set_grow(header, 0.0f);

    SpNode *titles = sp_column_create(header);
    sp_node_set_gap(titles, 2.0f);
    SpNode *title = sp_label_create(titles, "Spruce");
    sp_label_set_font(title, th->font_title);
#if defined(_WIN32)
    const char *subtitle_text = "Vulkan renderer  ·  Win32 backend  ·  retained tree + signals";
#elif defined(__APPLE__)
    const char *subtitle_text = "Metal renderer  ·  macOS backend  ·  retained tree + signals";
#else
    const char *subtitle_text = "Vulkan renderer  ·  Wayland backend  ·  retained tree + signals";
#endif
    SpNode *subtitle = sp_label_create(titles, subtitle_text);
    sp_label_set_font(subtitle, th->font_small);
    sp_label_set_color(subtitle, th->text_muted);

    SpNode *header_buttons = sp_row_create(header);
    sp_node_set_gap(header_buttons, 8.0f);
    sp_node_set_align(header_buttons, SP_ALIGN_CENTER);
    g_theme_button = sp_button_create(header_buttons, "Light theme");
    sp_button_set_variant(g_theme_button, SP_BUTTON_GHOST);
    sp_signal_connect(g_theme_button, SP_SIGNAL_PRESSED, on_theme, NULL, NULL);
    SpNode *quit_btn = sp_button_create(header_buttons, "Quit");
    sp_signal_connect(quit_btn, SP_SIGNAL_PRESSED, on_quit, NULL, NULL);

    /* ---- main row -------------------------------------------------------- */
    SpNode *main_row = sp_row_create(root);
    sp_node_set_grow(main_row, 1.0f);
    sp_node_set_gap(main_row, 16.0f);
    sp_node_set_align(main_row, SP_ALIGN_STRETCH);

    /* ---- left: controls panel ------------------------------------------- */
    SpNode *left = sp_panel_create(main_row);
    sp_node_set_width(left, sp_px(390));
    sp_node_set_padding_all(left, 16);
    sp_node_set_gap(left, 10);
    sp_node_set_align(left, SP_ALIGN_STRETCH);

    section_label(left, "CONTROLS");

    SpNode *click_row = sp_row_create(left);
    sp_node_set_gap(click_row, 10);
    sp_node_set_align(click_row, SP_ALIGN_CENTER);
    SpNode *click_btn = sp_button_create(click_row, "Click me");
    sp_button_set_variant(click_btn, SP_BUTTON_PRIMARY);
    sp_signal_connect(click_btn, SP_SIGNAL_PRESSED, on_click, NULL, NULL);
    g_click_label = sp_label_create(click_row, "Clicked 0 times");
    sp_label_set_color(g_click_label, th->text_muted);

    SpNode *toggle_row = sp_row_create(left);
    sp_node_set_gap(toggle_row, 10);
    sp_node_set_align(toggle_row, SP_ALIGN_CENTER);
    SpNode *toggle_btn = sp_button_create(toggle_row, "Toggle me");
    sp_button_set_variant(toggle_btn, SP_BUTTON_GHOST);
    sp_button_set_toggle_mode(toggle_btn, true);
    sp_signal_connect(toggle_btn, SP_SIGNAL_TOGGLED, on_toggle, NULL, NULL);
    g_toggle_label = sp_label_create(toggle_row, "Toggle: off");
    sp_label_set_color(g_toggle_label, th->text_muted);

    SpNode *checkbox = sp_checkbox_create(left, "Hover / press states");
    sp_checkbox_set_checked_no_signal(checkbox, true);

    section_label(left, "SLIDER + PROGRESS");

    SpNode *prog_head = sp_row_create(left);
    sp_node_set_justify(prog_head, SP_JUSTIFY_SPACE_BETWEEN);
    SpNode *prog_title = sp_label_create(prog_head, "Progress");
    sp_label_set_color(prog_title, th->text_muted);
    g_progress_label = sp_label_create(prog_head, "Progress: 50%");
    sp_label_set_font(g_progress_label, th->font_bold);

    g_progress_slider = sp_slider_create(left, 0.0, 1.0, 0.5);
    sp_node_set_grow(g_progress_slider, 0.0f);
    sp_signal_connect(g_progress_slider, SP_SIGNAL_VALUE_CHANGED, on_progress_slider, NULL, NULL);

    g_progress = sp_progress_create(left, 0.5);
    sp_node_set_height(g_progress, sp_px(10));

    SpNode *auto_check = sp_checkbox_create(left, "Animate progress");
    sp_checkbox_set_checked_no_signal(auto_check, true);
    sp_signal_connect(auto_check, SP_SIGNAL_TOGGLED, on_auto_progress, NULL, NULL);

    section_label(left, "TEXT INPUT");

    SpNode *input = sp_text_input_create(left, "Type something...");
    sp_signal_connect(input, SP_SIGNAL_TEXT_CHANGED, on_text_changed, NULL, NULL);
    g_text_echo = sp_label_create(left, "Text: (empty)");
    sp_label_set_font(g_text_echo, th->font_small);
    sp_label_set_color(g_text_echo, th->text_muted);

    /* ---- right: scrollable list ----------------------------------------- */
    SpNode *right = sp_panel_create(main_row);
    sp_node_set_grow(right, 1.0f);
    sp_node_set_padding_all(right, 16);
    sp_node_set_gap(right, 10);
    sp_node_set_align(right, SP_ALIGN_STRETCH);

    SpNode *list_head = sp_row_create(right);
    sp_node_set_justify(list_head, SP_JUSTIFY_SPACE_BETWEEN);
    sp_node_set_align(list_head, SP_ALIGN_CENTER);
    section_label(list_head, "SCROLLABLE LIST");
    g_scroll_status = sp_label_create(list_head, "offset 0");
    sp_label_set_font(g_scroll_status, th->font_small);
    sp_label_set_color(g_scroll_status, th->text_muted);

    SpNode *scroll = sp_scroll_create(right);
    sp_node_set_align(scroll, SP_ALIGN_STRETCH);
    sp_node_set_height(scroll, sp_px(0));
    sp_node_set_grow(scroll, 1.0f);
    sp_node_set_min_size(scroll, 0.0f, 180.0f);
    sp_signal_connect(scroll, SP_SIGNAL_SCROLLED, on_scrolled, NULL, NULL);

    SpNode *list = sp_column_create(scroll);
    sp_node_set_gap(list, 6);
    sp_node_set_padding(list, 0, 0, 10, 0);
    for (int i = 0; i < 40; i++) {
        SpNode *row = sp_row_create(list);
        sp_node_set_padding(row, 12, 8, 12, 8);
        sp_node_set_justify(row, SP_JUSTIFY_SPACE_BETWEEN);
        sp_node_set_align(row, SP_ALIGN_CENTER);
        sp_node_set_radius(row, 6);
        sp_node_set_background(row, th->track);
        char name[32], desc[48];
        snprintf(name, sizeof(name), "Item %02d", i + 1);
        snprintf(desc, sizeof(desc), "drag the scrollbar or use the wheel");
        SpNode *lbl = sp_label_create(row, name);
        sp_label_set_font(lbl, th->font_mono);
        SpNode *d = sp_label_create(row, desc);
        sp_label_set_font(d, th->font_small);
        sp_label_set_color(d, th->text_muted);
    }

    /* ---- footer --------------------------------------------------------- */
    SpNode *footer = sp_label_create(
        root, "Tab / Shift+Tab moves focus  ·  Enter or Space activates  ·  F11 fullscreen");
    sp_label_set_font(footer, th->font_small);
    sp_label_set_color(footer, th->text_muted);
}

int main(void) {
#if defined(_WIN32)
    /* GUI-subsystem build: attach to a parent terminal for diagnostics when
     * launched from cmd/PowerShell; double-click launches get no console. */
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        g_win_console = true;
    }
#endif
    SpWindow *win = sp_window_create("Spruce Demo", 940, 660);
    if (!win) {
        fprintf(stderr, "spruce_demo: failed to create a window\n");
        report_error("Failed to create a window");
        return 1;
    }
    g_window = win;

    SpUi *ui = sp_ui_create(NULL);
    if (!ui) {
        sp_window_destroy(win);
        return 1;
    }
    g_ui = ui;
    sp_ui_set_event_listener(ui, on_raw_event, NULL);
    build_ui(ui);

    SpNativeSurfaceType stype = SP_NATIVE_WAYLAND;
    void *display = NULL;
    void *surface = NULL;
    if (!sp_window_native_surface(win, &stype, &display, &surface)) {
        fprintf(stderr, "spruce_demo: window has no native surface\n");
        report_error("Window has no native surface");
        sp_ui_destroy(ui);
        sp_window_destroy(win);
        return 1;
    }

    char err[256];
#if defined(__APPLE__)
    /* macOS: native Metal renderer on the window's CAMetalLayer. */
    SpMetalSurfaceDesc rdesc;
    memset(&rdesc, 0, sizeof(rdesc));
    rdesc.type = SP_METAL_SURFACE_MACOS;
    rdesc.window = surface;
    SpMetalRenderer *r = sp_metal_create(&rdesc, err, sizeof(err));
#else
    SpVkSurfaceDesc rdesc;
    memset(&rdesc, 0, sizeof(rdesc));
    rdesc.type = stype == SP_NATIVE_WAYLAND ? SP_VK_SURFACE_WAYLAND : SP_VK_SURFACE_WIN32;
    rdesc.display = display;
    rdesc.window = surface;
    SpVkRenderer *r = sp_vk_create(&rdesc, err, sizeof(err));
#endif
    if (!r) {
        char msg[320];
        snprintf(msg, sizeof(msg), "Renderer init failed: %s", err);
        fprintf(stderr, "spruce_demo: renderer init failed: %s\n", err);
        report_error(msg);
        sp_ui_destroy(ui);
        sp_window_destroy(win);
        return 1;
    }

    sp_window_pump(win, ui, 0);
    double last = now_seconds();
    while (!sp_window_should_close(win)) {
        uint32_t w = 0, h = 0;
        sp_window_get_size(win, &w, &h);
        float content_scale = sp_window_get_content_scale(win);
        sp_ui_set_pixel_scale(ui, content_scale);
        double now = now_seconds();
        float dt = (float)(now - last);
        if (dt < 0.0f) dt = 0.0f;
        last = now;

        if (g_auto_progress && g_progress && g_progress_slider) {
            double v = 0.5 + 0.45 * sin(sp_ui_time(ui) * 2.0);
            sp_progress_set_value(g_progress, v);
            sp_slider_set_value_no_signal(g_progress_slider, v);
            char buf[48];
            snprintf(buf, sizeof(buf), "Progress: %d%%", (int)lround(v * 100.0));
            sp_label_set_text(g_progress_label, buf);
        }

        sp_ui_frame(ui, (float)w, (float)h, dt);
        sp_window_set_cursor(win, sp_ui_get_cursor(ui));

        if (w > 0 && h > 0) {
            SpFrame frame = sp_ui_get_frame(ui, content_scale);
#if defined(__APPLE__)
            sp_metal_render(r, &frame);
#else
            sp_vk_render(r, &frame);
#endif
        } else {
            /* Minimized: wait for events without spinning. */
            sp_window_pump(win, ui, -1);
            continue;
        }

        int timeout = sp_ui_next_timeout_ms(ui);
        if (g_auto_progress) timeout = timeout == 0 ? 0 : 16;
        sp_window_pump(win, ui, timeout);
    }

#if defined(__APPLE__)
    sp_metal_destroy(r);
#else
    sp_vk_destroy(r);
#endif
    sp_ui_destroy(ui);
    sp_window_destroy(win);
    return 0;
}
