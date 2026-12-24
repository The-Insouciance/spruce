/* Spruce widgets demo: showcases radio groups, switches, search bars,
 * square/circular color pickers and the spinner. */
#define _POSIX_C_SOURCE 200809L
#include <spruce/platform.h>
#include <spruce/spruce.h>
#include <spruce/spruce_vk.h>
#include <spruce/spruce_metal.h>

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
    if (!g_win_console) MessageBoxA(NULL, msg, "Spruce Widgets Demo", MB_OK | MB_ICONERROR);
}
#else
static void report_error(const char *msg) { (void)msg; }
#endif

static SpWindow *g_window;
static SpUi *g_ui;
static SpNode *g_theme_button;
static SpNode *g_selection_label;
static SpNode *g_search;
static SpNode *g_search_text_label;
static SpNode *g_search_status_label;
static SpNode *g_spinner;
static SpNode *g_spinner_status;
static SpNode *g_square_picker;
static SpNode *g_circle_picker;
static SpNode *g_square_swatch;
static SpNode *g_square_label;
static SpNode *g_circle_swatch;
static SpNode *g_circle_label;
static int g_clears;
static bool g_light_theme;
static bool g_fullscreen;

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

static void on_selection_changed(const SpSignal *sig, void *ud) {
    (void)ud;
    const SpNode *selected = (const SpNode *)sig->data.ptr;
    char buf[128];
    if (selected)
        snprintf(buf, sizeof(buf), "Selected: %s", sp_radio_get_text(selected));
    else
        snprintf(buf, sizeof(buf), "Selected: none");
    sp_label_set_text(g_selection_label, buf);
}

static void on_spinner_toggled(const SpSignal *sig, void *ud) {
    (void)ud;
    bool show = sig->data.b;
    if (g_spinner) sp_node_set_visible(g_spinner, show);
    sp_label_set_text(g_spinner_status,
                      show ? "Visible - animating continuously" : "Hidden");
}

static void on_clearable_toggled(const SpSignal *sig, void *ud) {
    (void)ud;
    if (g_search) sp_search_bar_set_clearable(g_search, sig->data.b);
}

static void on_search_text_changed(const SpSignal *sig, void *ud) {
    (void)ud;
    const char *text = sig->data.str ? sig->data.str : "";
    char buf[256];
    snprintf(buf, sizeof(buf), "Text: %s", text[0] ? text : "(empty)");
    sp_label_set_text(g_search_text_label, buf);
}

static void on_search_submitted(const SpSignal *sig, void *ud) {
    (void)ud;
    const char *text = sig->data.str ? sig->data.str : "";
    char buf[256];
    snprintf(buf, sizeof(buf), "Submitted: %s", text[0] ? text : "(empty)");
    sp_label_set_text(g_search_status_label, buf);
}

static void on_search_cleared(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    g_clears++;
    char buf[96];
    snprintf(buf, sizeof(buf), "Cleared %d time%s", g_clears, g_clears == 1 ? "" : "s");
    sp_label_set_text(g_search_status_label, buf);
}

static void update_color_row(SpColor c, const char *name,
                             SpNode *swatch, SpNode *label) {
    int r = (int)(c.r * 255.0f + 0.5f);
    int g = (int)(c.g * 255.0f + 0.5f);
    int b = (int)(c.b * 255.0f + 0.5f);
    char buf[96];
    snprintf(buf, sizeof(buf), "%s  #%02X%02X%02X  alpha %.2f",
             name, (unsigned)r, (unsigned)g, (unsigned)b, c.a);
    sp_label_set_text(label, buf);
    SpColor opaque = { c.r, c.g, c.b, 1.0f };
    sp_node_set_background(swatch, opaque);
    sp_node_set_radius(swatch, 6);
}

static void on_square_color_changed(const SpSignal *sig, void *ud) {
    (void)ud;
    update_color_row(sig->data.color, "Square", g_square_swatch, g_square_label);
}

static void on_circle_color_changed(const SpSignal *sig, void *ud) {
    (void)ud;
    update_color_row(sig->data.color, "Circle", g_circle_swatch, g_circle_label);
}

static SpNode *section_label(SpNode *parent, const char *text) {
    SpNode *l = sp_label_create(parent, text);
    sp_label_set_font(l, sp_ui_theme(g_ui)->font_bold);
    sp_label_set_color(l, sp_ui_theme(g_ui)->text_muted);
    return l;
}

static SpNode *small_muted_label(SpNode *parent, const char *text) {
    SpNode *l = sp_label_create(parent, text);
    sp_label_set_font(l, sp_ui_theme(g_ui)->font_small);
    sp_label_set_color(l, sp_ui_theme(g_ui)->text_muted);
    return l;
}

static void color_value_row(SpNode *parent, SpNode **swatch_out, SpNode **label_out) {
    SpTheme *th = sp_ui_theme(g_ui);
    SpNode *row = sp_row_create(parent);
    sp_node_set_gap(row, 10);
    sp_node_set_align(row, SP_ALIGN_CENTER);

    SpNode *swatch = sp_node_create(row);
    sp_node_set_size(swatch, sp_px(22), sp_px(22));
    sp_node_set_radius(swatch, 6);

    SpNode *label = sp_label_create(row, "");
    sp_label_set_font(label, th->font_mono);

    *swatch_out = swatch;
    *label_out = label;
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
    SpNode *title = sp_label_create(titles, "Spruce Widget Showcase");
    sp_label_set_font(title, th->font_title);
    SpNode *subtitle = sp_label_create(
        titles, "Radio groups, switches, search bars, color pickers and spinners");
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

    /* ---- left: widget controls ------------------------------------------ */
    SpNode *left = sp_panel_create(main_row);
    sp_node_set_width(left, sp_px(370));
    sp_node_set_padding_all(left, 16);
    sp_node_set_gap(left, 8);
    sp_node_set_align(left, SP_ALIGN_STRETCH);

    section_label(left, "RADIO GROUP");
    SpNode *group = sp_radio_group_create(left);
    sp_node_set_gap(group, 4);
    SpNode *radio_all = sp_radio_create(group, "All updates");
    sp_radio_create(group, "Mentions only");
    sp_radio_create(group, "Muted");
    sp_radio_set_selected_no_signal(radio_all, true);
    sp_signal_connect(group, SP_SIGNAL_SELECTION_CHANGED, on_selection_changed, NULL, NULL);
    g_selection_label = small_muted_label(left, "Selected: All updates");

    section_label(left, "SWITCHES");
    SpNode *spinner_switch_row = sp_row_create(left);
    sp_node_set_gap(spinner_switch_row, 10);
    sp_node_set_align(spinner_switch_row, SP_ALIGN_CENTER);
    SpNode *spinner_switch = sp_switch_create(spinner_switch_row);
    sp_switch_set_checked_no_signal(spinner_switch, true);
    sp_signal_connect(spinner_switch, SP_SIGNAL_TOGGLED, on_spinner_toggled, NULL, NULL);
    SpNode *spinner_switch_label = sp_label_create(spinner_switch_row, "Show spinner");
    sp_label_set_color(spinner_switch_label, th->text_muted);

    SpNode *clearable_row = sp_row_create(left);
    sp_node_set_gap(clearable_row, 10);
    sp_node_set_align(clearable_row, SP_ALIGN_CENTER);
    SpNode *clearable_switch = sp_switch_create(clearable_row);
    sp_switch_set_checked_no_signal(clearable_switch, true);
    sp_signal_connect(clearable_switch, SP_SIGNAL_TOGGLED, on_clearable_toggled, NULL, NULL);
    SpNode *clearable_label = sp_label_create(clearable_row, "Search clear button");
    sp_label_set_color(clearable_label, th->text_muted);

    section_label(left, "SEARCH BAR");
    g_search = sp_search_bar_create(left, "Search widgets...");
    sp_search_bar_set_text_no_signal(g_search, "spruce");
    sp_signal_connect(g_search, SP_SIGNAL_TEXT_CHANGED, on_search_text_changed, NULL, NULL);
    sp_signal_connect(g_search, SP_SIGNAL_SEARCH_SUBMITTED, on_search_submitted, NULL, NULL);
    sp_signal_connect(g_search, SP_SIGNAL_CLEARED, on_search_cleared, NULL, NULL);
    g_search_text_label = small_muted_label(left, "Text: spruce");
    g_search_status_label = small_muted_label(left, "Press Enter to submit");

    section_label(left, "SPINNER");
    SpNode *spinner_row = sp_row_create(left);
    sp_node_set_gap(spinner_row, 10);
    sp_node_set_align(spinner_row, SP_ALIGN_CENTER);
    g_spinner = sp_spinner_create(spinner_row);
    g_spinner_status = small_muted_label(spinner_row, "Visible - animating continuously");

    /* ---- right: color pickers ------------------------------------------- */
    SpNode *right = sp_panel_create(main_row);
    sp_node_set_grow(right, 1.0f);
    sp_node_set_padding_all(right, 16);
    sp_node_set_gap(right, 10);
    sp_node_set_align(right, SP_ALIGN_STRETCH);

    section_label(right, "COLOR PICKERS");
    SpNode *cp_hint = small_muted_label(
        right, "Click or drag inside a picker; arrow keys adjust hue/value when focused.");
    sp_label_set_wrap(cp_hint, true);

    SpNode *pickers = sp_row_create(right);
    sp_node_set_gap(pickers, 24);
    sp_node_set_justify(pickers, SP_JUSTIFY_CENTER);
    sp_node_set_align(pickers, SP_ALIGN_START);

    SpNode *square_col = sp_column_create(pickers);
    sp_node_set_gap(square_col, 6);
    small_muted_label(square_col, "Square - saturation/value + hue bar");
    SpColor square_init = sp_color_rgb(239, 68, 68);
    g_square_picker = sp_color_picker_create(square_col, SP_COLOR_PICKER_SQUARE,
                                             square_init);
    sp_node_set_size(g_square_picker, sp_px(250), sp_px(260));
    sp_signal_connect(g_square_picker, SP_SIGNAL_COLOR_CHANGED,
                      on_square_color_changed, NULL, NULL);

    SpNode *circle_col = sp_column_create(pickers);
    sp_node_set_gap(circle_col, 6);
    small_muted_label(circle_col, "Circle - hue/saturation wheel + value bar");
    SpColor circle_init = sp_color_rgb(56, 189, 248);
    g_circle_picker = sp_color_picker_create(circle_col, SP_COLOR_PICKER_CIRCLE,
                                             circle_init);
    sp_node_set_size(g_circle_picker, sp_px(250), sp_px(260));
    sp_signal_connect(g_circle_picker, SP_SIGNAL_COLOR_CHANGED,
                      on_circle_color_changed, NULL, NULL);

    section_label(right, "LIVE VALUES");
    SpNode *values = sp_column_create(right);
    sp_node_set_gap(values, 8);
    color_value_row(values, &g_square_swatch, &g_square_label);
    color_value_row(values, &g_circle_swatch, &g_circle_label);
    update_color_row(sp_color_picker_get_color(g_square_picker), "Square",
                     g_square_swatch, g_square_label);
    update_color_row(sp_color_picker_get_color(g_circle_picker), "Circle",
                     g_circle_swatch, g_circle_label);

    SpNode *signal_hint = small_muted_label(
        right,
        "Driven by Spruce signals: selection_changed, toggled, text_changed, "
        "search_submitted, cleared and color_changed.");
    sp_label_set_wrap(signal_hint, true);

    /* ---- footer --------------------------------------------------------- */
    SpNode *footer = sp_label_create(
        root, "Tab / Shift+Tab moves focus  |  Enter or Space activates  |  F11 fullscreen");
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
    SpWindow *win = sp_window_create("Spruce Widget Showcase", 1080, 760);
    if (!win) {
        fprintf(stderr, "spruce_widgets_demo: failed to create a window\n");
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
        fprintf(stderr, "spruce_widgets_demo: window has no native surface\n");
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
        fprintf(stderr, "spruce_widgets_demo: renderer init failed: %s\n", err);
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
        /* Continuous animation (spinner) reports 0 ms; pace it at ~60 fps. */
        if (timeout == 0) timeout = 16;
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
