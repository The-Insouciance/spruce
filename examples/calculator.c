/* Spruce calculator example: a simple four-function calculator built from
 * Spruce widgets. It also doubles as a tour of the layout/input/theme
 * conveniences:
 *   - the keypad is one sp_grid_create() (equal tracks, no per-row boxes and
 *     no width = px(0) + grow trick),
 *   - keyboard input goes through the consumable sp_ui_set_shortcut_hook()
 *     so Enter maps to '=' without fighting a focused button,
 *   - keys use sp_node_set_focus_on_click(false): clickable without stealing
 *     keyboard focus,
 *   - the header is a custom window header bar (sp_header_create): a painted
 *     calculator badge and title on the left, a custom-painted theme toggle
 *     and window controls (minimize / maximize / close) on the right;
 *     dragging it moves the window, double-click maximizes, and building it
 *     replaces the default header bar the app layer would install otherwise,
 *   - muted labels use color roles (sp_label_set_color_role) and follow
 *     theme switches automatically,
 *   - the display keeps the theme's font_display typeface but draws it at an
 *     arbitrary 48px via sp_node_set_font_size, the keypad grid gives every
 *     key label a 20px override by inheritance, and the expression line is an
 *     empty label (empty labels already reserve line height),
 *   - the window declares a minimum size. */
#include <spruce/spruce.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ENTRY 15
#define HEADER_BUTTON 30.0f

static SpWindow *g_window;
static SpUi *g_ui;
static SpNode *g_display_label;
static SpNode *g_expr_label;
static SpNode *g_footer_label;

/* ---- calculator state ---------------------------------------------------- */
static char g_display[32] = "0"; /* text shown on the main display */
static char g_expr[128] = "";    /* expression preview above the display */
static double g_acc;             /* left operand of a pending operation */
static char g_op;                /* pending operator, 0 when none */
static double g_last_rhs;        /* last right operand, for repeated '=' */
static char g_last_op;
static bool g_have_last;
static bool g_fresh = true;      /* next digit replaces the display */
static bool g_error;

static bool g_light_theme;
static bool g_fullscreen;

static void refresh_display(void) {
    if (g_display_label) sp_label_set_text(g_display_label, g_display);
    if (g_expr_label) sp_label_set_text(g_expr_label, g_expr); /* empty labels keep line height */
}

static void format_number(double value, char *buf, size_t size) {
    if (!isfinite(value)) {
        snprintf(buf, size, "Error");
        return;
    }
    if (value == 0.0) value = 0.0; /* normalise -0 */
    snprintf(buf, size, "%.10g", value);
}

static void set_error(const char *message) {
    g_error = true;
    g_op = 0;
    g_acc = 0.0;
    g_have_last = false;
    g_fresh = true;
    strcpy(g_display, "Error");
    snprintf(g_expr, sizeof(g_expr), "%s", message ? message : "");
    refresh_display();
}

static bool set_result(double value) {
    if (!isfinite(value)) {
        set_error("Result is not a finite number");
        return false;
    }
    format_number(value, g_display, sizeof(g_display));
    refresh_display();
    return true;
}

static void reset_state(void) {
    g_display[0] = '0';
    g_display[1] = '\0';
    g_expr[0] = '\0';
    g_acc = 0.0;
    g_op = 0;
    g_last_rhs = 0.0;
    g_last_op = 0;
    g_have_last = false;
    g_fresh = true;
    g_error = false;
    refresh_display();
}

static bool apply_op(double a, double b, char op, double *out) {
    switch (op) {
    case '+': *out = a + b; return true;
    case '-': *out = a - b; return true;
    case '*': *out = a * b; return true;
    case '/':
        if (b == 0.0) return false;
        *out = a / b;
        return true;
    default:
        return false;
    }
}

static void input_digit(char digit) {
    if (g_error) reset_state();
    size_t len = strlen(g_display);
    if (g_fresh) {
        g_display[0] = digit;
        g_display[1] = '\0';
        g_fresh = false;
    } else if (len < MAX_ENTRY) {
        if (strcmp(g_display, "0") == 0) {
            g_display[0] = digit;
            g_display[1] = '\0';
        } else if (strcmp(g_display, "-0") == 0) {
            g_display[1] = digit;
            g_display[2] = '\0';
        } else {
            g_display[len] = digit;
            g_display[len + 1] = '\0';
        }
    }
    g_have_last = false;
    refresh_display();
}

static void input_dot(void) {
    if (g_error) reset_state();
    size_t len = strlen(g_display);
    if (g_fresh) {
        strcpy(g_display, "0.");
        g_fresh = false;
    } else if (!strchr(g_display, '.') && len < MAX_ENTRY) {
        g_display[len] = '.';
        g_display[len + 1] = '\0';
    }
    g_have_last = false;
    refresh_display();
}

static void input_backspace(void) {
    if (g_error) {
        reset_state();
        return;
    }
    if (g_fresh) return;
    size_t len = strlen(g_display);
    if (len > 0) {
        g_display[len - 1] = '\0';
        if (g_display[0] == '\0' || strcmp(g_display, "-") == 0) {
            strcpy(g_display, "0");
            g_fresh = true;
        }
    }
    g_have_last = false;
    refresh_display();
}

static void input_sign(void) {
    if (g_error) return;
    if (g_fresh) {
        if (g_op) {
            /* Waiting for the right operand: start a negative entry. */
            strcpy(g_display, "-0");
            g_fresh = false;
            g_have_last = false;
            refresh_display();
            return;
        }
        if (strcmp(g_display, "0") == 0) return;
        /* Toggle a displayed result but let the next digit replace it. */
    }
    if (strcmp(g_display, "0") == 0) return;
    size_t len = strlen(g_display);
    if (g_display[0] == '-') {
        memmove(g_display, g_display + 1, len); /* includes NUL */
    } else if (len < MAX_ENTRY) {
        memmove(g_display + 1, g_display, len + 1);
        g_display[0] = '-';
    }
    g_have_last = false;
    refresh_display();
}

static void input_percent(void) {
    if (g_error) return;
    if (g_fresh && g_op) return; /* no right operand yet */
    double value = strtod(g_display, NULL) / 100.0;
    g_have_last = false;
    g_fresh = true;
    set_result(value);
}

static void input_operator(char op) {
    if (g_error) return;
    if (g_op && !g_fresh) {
        double rhs = strtod(g_display, NULL);
        double result = 0.0;
        if (!apply_op(g_acc, rhs, g_op, &result)) {
            set_error("Cannot divide by zero");
            return;
        }
        g_acc = result;
        if (!set_result(result)) return;
    } else {
        g_acc = strtod(g_display, NULL);
    }
    g_op = op;
    g_fresh = true;
    g_have_last = false;
    char left[32];
    format_number(g_acc, left, sizeof(left));
    snprintf(g_expr, sizeof(g_expr), "%s %c", left, op);
    refresh_display();
}

static void input_equals(void) {
    if (g_error) return;
    char left[32], right[32];

    if (g_op) {
        double rhs = strtod(g_display, NULL);
        double result = 0.0;
        if (!apply_op(g_acc, rhs, g_op, &result)) {
            set_error("Cannot divide by zero");
            return;
        }
        format_number(g_acc, left, sizeof(left));
        format_number(rhs, right, sizeof(right));
        snprintf(g_expr, sizeof(g_expr), "%s %c %s =", left, g_op, right);
        g_last_rhs = rhs;
        g_last_op = g_op;
        g_have_last = true;
        g_op = 0;
        g_fresh = true;
        if (!set_result(result)) return;
        g_acc = result;
    } else if (g_have_last) {
        double lhs = strtod(g_display, NULL);
        double result = 0.0;
        if (!apply_op(lhs, g_last_rhs, g_last_op, &result)) {
            set_error("Cannot divide by zero");
            return;
        }
        format_number(lhs, left, sizeof(left));
        format_number(g_last_rhs, right, sizeof(right));
        snprintf(g_expr, sizeof(g_expr), "%s %c %s =", left, g_last_op, right);
        g_fresh = true;
        if (!set_result(result)) return;
        g_acc = result;
    }
}

static void calc_action(const char *action) {
    if (!action) return;
    if (action[0] >= '0' && action[0] <= '9' && action[1] == '\0') {
        input_digit(action[0]);
    } else if (strcmp(action, ".") == 0) {
        input_dot();
    } else if (strcmp(action, "C") == 0) {
        reset_state();
    } else if (strcmp(action, "DEL") == 0) {
        input_backspace();
    } else if (strcmp(action, "+/-") == 0) {
        input_sign();
    } else if (strcmp(action, "%") == 0) {
        input_percent();
    } else if (strcmp(action, "+") == 0 || strcmp(action, "-") == 0 ||
               strcmp(action, "*") == 0 || strcmp(action, "/") == 0) {
        input_operator(action[0]);
    } else if (strcmp(action, "=") == 0) {
        input_equals();
    }
}

/* ---- callbacks ----------------------------------------------------------- */
static void on_key_pressed(const SpSignal *sig, void *ud) {
    (void)sig;
    calc_action((const char *)ud);
}

static void on_theme(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    g_light_theme = !g_light_theme;
    SpTheme theme = g_light_theme ? sp_theme_light() : sp_theme_dark();
    sp_ui_set_theme(g_ui, &theme);
    /* muted labels follow the palette through their color role, and the
     * custom-painted header icons read the active theme while painting */
}

static void on_minimize(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    sp_window_iconify(g_window);
}

static void on_maximize(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    if (g_window) sp_window_set_maximized(g_window, !sp_window_is_maximized(g_window));
}

static void on_quit(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    sp_window_request_close(g_window);
}

/* ---- custom-painted header chrome ---------------------------------------- */
static SpColor header_icon_color(SpNode *node) {
    const SpTheme *th = sp_ui_theme(sp_node_get_ui(node));
    SpColor color = th->text;
    if (!sp_node_is_enabled(node)) color = sp_color_alpha(color, color.a * 0.45f);
    return color;
}

static void paint_logo(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    const SpTheme *th = sp_ui_theme(sp_node_get_ui(n));
    SpRect r = sp_node_get_rect(n);
    sp_painter_fill(p, r, 6.0f, th->accent);
    SpFont *font = th->font_bold;
    if (!font) return;
    float tw = sp_font_measure_text(font, "=");
    float lh = sp_font_line_height(font);
    sp_painter_text(p, font,
                    sp_vec2(r.x + (r.w - tw) * 0.5f, r.y + (r.h - lh) * 0.5f),
                    "=", th->accent_text);
}

/* A tiny mode switch icon: the knob sits right in the light theme and left
 * in the dark one. */
static void paint_theme_icon(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    const SpTheme *th = sp_ui_theme(sp_node_get_ui(n));
    SpRect r = sp_node_get_rect(n);
    float cx = r.x + r.w * 0.5f;
    float cy = r.y + r.h * 0.5f;
    SpColor col = header_icon_color(n);
    SpRect track = { cx - 9.0f, cy - 5.0f, 18.0f, 10.0f };
    sp_painter_fill(p, track, 5.0f, sp_color_alpha(col, col.a * 0.35f));
    float kx = g_light_theme ? cx + 4.0f : cx - 4.0f;
    SpRect thumb = { kx - 4.0f, cy - 4.0f, 8.0f, 8.0f };
    sp_painter_fill(p, thumb, 4.0f, g_light_theme ? th->accent : col);
}

static void paint_minimize_icon(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    SpRect r = sp_node_get_rect(n);
    float cx = r.x + r.w * 0.5f;
    float cy = r.y + r.h * 0.5f;
    SpRect bar = { cx - 5.0f, cy + 2.5f, 10.0f, 1.6f };
    sp_painter_fill(p, bar, 0.8f, header_icon_color(n));
}

static void paint_maximize_icon(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    SpRect r = sp_node_get_rect(n);
    SpRect sq = { r.x + r.w * 0.5f - 4.5f, r.y + r.h * 0.5f - 4.5f, 9.0f, 9.0f };
    sp_painter_outline(p, sq, 1.5f, header_icon_color(n), 1.2f);
}

/* Consumable app shortcuts, evaluated before widget/focus dispatch. Return
 * true to swallow an event; keypad digits flow in through SP_EVENT_TEXT on
 * every platform, while the numpad operator keysyms have no text mapping and
 * are matched here as SP_KEY_KP_* codes. */
static bool on_shortcut(const SpEvent *ev, void *ud) {
    (void)ud;
    if (ev->type == SP_EVENT_KEY_DOWN) {
        switch (ev->key.code) {
        case SP_KEY_F11:
            if (!ev->key.repeat) {
                g_fullscreen = !g_fullscreen;
                sp_window_set_fullscreen(g_window, g_fullscreen);
            }
            return true;
        case SP_KEY_ENTER:
        case SP_KEY_KP_ENTER: {
            if (ev->key.repeat) return true;
            /* A Tab-focused button (Quit, a key) handles Enter itself. */
            SpNode *focus = sp_node_get_focus(g_ui);
            if (focus && sp_node_get_type(focus) == SP_NODE_BUTTON) return false;
            calc_action("=");
            return true;
        }
        case SP_KEY_BACKSPACE:
            calc_action("DEL");
            return true;
        case SP_KEY_ESCAPE:
            calc_action("C");
            return true;
        case SP_KEY_DELETE:
            if (ev->key.mods & (SP_MOD_CTRL | SP_MOD_SUPER)) {
                calc_action("C");
                return true;
            }
            return false;
        case SP_KEY_KP_ADD: calc_action("+"); return true;
        case SP_KEY_KP_SUBTRACT: calc_action("-"); return true;
        case SP_KEY_KP_MULTIPLY: calc_action("*"); return true;
        case SP_KEY_KP_DIVIDE: calc_action("/"); return true;
        default:
            return false;
        }
    } else if (ev->type == SP_EVENT_TEXT) {
        bool consumed = false;
        for (const char *p = ev->text.utf8; p && *p; p++) {
            char c = *p;
            char action[2] = { c, '\0' };
            if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' ||
                c == '*' || c == '/' || c == '%' || c == '=') {
                calc_action(action);
                consumed = true;
            } else if (c == 'c' || c == 'C') {
                calc_action("C");
                consumed = true;
            }
        }
        return consumed;
    }
    return false;
}

/* ---- UI construction ----------------------------------------------------- */
/* Compact square icon button for the custom header: ghost until hovered,
 * clickable without stealing keyboard focus. */
static SpNode *header_button(SpNode *parent, const char *name, const char *text,
                             SpPaintFn paint) {
    SpNode *b = sp_button_create(parent, text ? text : "");
    sp_node_set_name(b, name);
    sp_button_set_variant(b, SP_BUTTON_GHOST);
    sp_node_set_size(b, sp_px(HEADER_BUTTON), sp_px(HEADER_BUTTON));
    sp_node_set_padding(b, 0.0f, 0.0f, 0.0f, 0.0f);
    sp_node_set_radius(b, 5.0f);
    sp_node_set_focus_on_click(b, false);
    if (paint) sp_node_set_paint(b, paint, NULL);
    return b;
}

static void add_key(SpNode *grid, const char *label, const char *action,
                    SpButtonVariant variant) {
    SpNode *button = sp_button_create(grid, label);
    sp_button_set_variant(button, variant);
    /* Grid tracks give every key the same width; grow lets its row share
     * extra vertical space. */
    sp_node_set_grow(button, 1.0f);
    /* Keys stay Tab-reachable but clicking must not move keyboard focus
     * away from where it is (Enter belongs to '='). */
    sp_node_set_focus_on_click(button, false);
    sp_signal_connect(button, SP_SIGNAL_PRESSED, on_key_pressed, (void *)action, NULL);
}

static void build_ui(SpUi *ui) {
    SpTheme *th = sp_ui_theme(ui);
    SpNode *root = sp_ui_root(ui);
    sp_node_set_align(root, SP_ALIGN_STRETCH);

    /* ---- header: a real window header bar --------------------------------
     * sp_header_create() is client-drawn chrome: dragging it moves the
     * window, double-click toggles maximize, and because the app builds its
     * own bar the app layer does NOT install the default one
     * (SpAppDesc.header defaults to SP_APP_HEADER_AUTO). */
    SpNode *header = sp_header_create(root);
    sp_node_set_padding(header, 16, 0, 16, 0); /* align with the content padding */
    sp_node_set_align(header, SP_ALIGN_CENTER);
    sp_node_set_justify(header, SP_JUSTIFY_SPACE_BETWEEN);

    /* brand on the left: painted accent badge + title */
    SpNode *brand = sp_row_create(header);
    sp_node_set_gap(brand, 8.0f);
    sp_node_set_align(brand, SP_ALIGN_CENTER);
    SpNode *logo = sp_box_create(brand);
    sp_node_set_name(logo, "header.logo");
    sp_node_set_size(logo, sp_px(22), sp_px(22));
    sp_node_set_paint(logo, paint_logo, NULL);
    SpNode *title = sp_label_create(brand, "Calculator");
    sp_label_set_font(title, th->font_title);

    /* custom window controls on the right: theme switch, minimize,
     * maximize, close */
    SpNode *header_buttons = sp_row_create(header);
    sp_node_set_gap(header_buttons, 4.0f);
    sp_node_set_align(header_buttons, SP_ALIGN_CENTER);

    SpNode *theme_btn = header_button(header_buttons, "header.theme", "",
                                      paint_theme_icon);
    sp_signal_connect(theme_btn, SP_SIGNAL_PRESSED, on_theme, NULL, NULL);
    SpNode *min_btn = header_button(header_buttons, "header.minimize", "",
                                    paint_minimize_icon);
    sp_signal_connect(min_btn, SP_SIGNAL_PRESSED, on_minimize, NULL, NULL);
    SpNode *max_btn = header_button(header_buttons, "header.maximize", "",
                                    paint_maximize_icon);
    sp_signal_connect(max_btn, SP_SIGNAL_PRESSED, on_maximize, NULL, NULL);
    SpNode *close_btn = header_button(header_buttons, "header.close", "\xC3\x97",
                                      NULL);
    SpNode *close_label = sp_node_get_child(close_btn, 0);
    if (close_label) sp_label_set_font(close_label, th->font_title);
    sp_signal_connect(close_btn, SP_SIGNAL_PRESSED, on_quit, NULL, NULL);

    /* ---- content below the header ---------------------------------------- */
    SpNode *content = sp_column_create(root);
    sp_node_set_grow(content, 1.0f);
    sp_node_set_padding(content, 16, 16, 16, 16);
    sp_node_set_gap(content, 12);
    sp_node_set_align(content, SP_ALIGN_STRETCH);

    /* ---- display --------------------------------------------------------- */
    SpNode *display = sp_panel_create(content);
    sp_node_set_padding(display, 18, 14, 18, 14);
    sp_node_set_gap(display, 4);
    sp_node_set_align(display, SP_ALIGN_STRETCH);
    sp_node_set_justify(display, SP_JUSTIFY_CENTER);
    sp_node_set_min_size(display, 0.0f, 104.0f);

    g_expr_label = sp_label_create(display, "");
    sp_label_set_font(g_expr_label, th->font_small);
    sp_label_set_color_role(g_expr_label, SP_COLOR_TEXT_MUTED);
    sp_label_set_align(g_expr_label, SP_TEXT_RIGHT);

    g_display_label = sp_label_create(display, "0");
    sp_label_set_font(g_display_label, th->font_display);
    /* same typeface as font_display, any size: glyphs are re-rasterized from
     * the font's data on demand — no extra font files or theme slots needed */
    sp_node_set_font_size(g_display_label, 48.0f);
    sp_label_set_align(g_display_label, SP_TEXT_RIGHT);

    /* ---- keypad: one grid, four equal tracks ----------------------------- */
    SpNode *keypad = sp_grid_create(content, 4);
    sp_grid_set_gaps(keypad, 8.0f, 8.0f);
    sp_node_set_grow(keypad, 1.0f); /* fill the remaining vertical space */
    /* CSS-style inheritance: every key's internal label picks this up */
    sp_node_set_font_size(keypad, 20.0f);

    add_key(keypad, "C", "C", SP_BUTTON_DANGER);
    add_key(keypad, "DEL", "DEL", SP_BUTTON_DEFAULT);
    add_key(keypad, "%", "%", SP_BUTTON_DEFAULT);
    add_key(keypad, "/", "/", SP_BUTTON_DEFAULT);

    add_key(keypad, "7", "7", SP_BUTTON_DEFAULT);
    add_key(keypad, "8", "8", SP_BUTTON_DEFAULT);
    add_key(keypad, "9", "9", SP_BUTTON_DEFAULT);
    add_key(keypad, "*", "*", SP_BUTTON_DEFAULT);

    add_key(keypad, "4", "4", SP_BUTTON_DEFAULT);
    add_key(keypad, "5", "5", SP_BUTTON_DEFAULT);
    add_key(keypad, "6", "6", SP_BUTTON_DEFAULT);
    add_key(keypad, "-", "-", SP_BUTTON_DEFAULT);

    add_key(keypad, "1", "1", SP_BUTTON_DEFAULT);
    add_key(keypad, "2", "2", SP_BUTTON_DEFAULT);
    add_key(keypad, "3", "3", SP_BUTTON_DEFAULT);
    add_key(keypad, "+", "+", SP_BUTTON_DEFAULT);

    add_key(keypad, "+/-", "+/-", SP_BUTTON_DEFAULT);
    add_key(keypad, "0", "0", SP_BUTTON_DEFAULT);
    add_key(keypad, ".", ".", SP_BUTTON_DEFAULT);
    add_key(keypad, "=", "=", SP_BUTTON_PRIMARY);

    /* ---- footer ---------------------------------------------------------- */
    g_footer_label = sp_label_create(
        content, "Keys: 0-9  .  +  -  *  /  %  =  Enter  Backspace  Esc  F11\n"
              "Numpad: digits  +-*/  Enter;  keypad '.' also works");
    sp_label_set_font(g_footer_label, th->font_small);
    sp_label_set_color_role(g_footer_label, SP_COLOR_TEXT_MUTED);
    sp_label_set_align(g_footer_label, SP_TEXT_CENTER);
    sp_label_set_wrap(g_footer_label, true);
}

int main(void) {
    SpAppDesc desc = {.title = "Calculator", .width = 360, .height = 600};
    char err[256];
    SpApp *app = sp_app_create(&desc, err, sizeof(err));
    if (!app) {
        if (err[0]) fprintf(stderr, "spruce_calculator: %s\n", err);
        return 1;
    }

    g_window = sp_app_window(app);
    g_ui = sp_app_ui(app);

    g_light_theme = !sp_system_prefers_dark();
    SpTheme theme = g_light_theme ? sp_theme_light() : sp_theme_dark();
    sp_ui_set_theme(g_ui, &theme);

    sp_ui_set_shortcut_hook(g_ui, on_shortcut, NULL);
    build_ui(g_ui);
    /* keep the keypad usable on small windows */
    sp_window_set_min_size(g_window, 300, 460);

    sp_app_run(app, NULL, NULL);
    sp_app_destroy(app);
    return 0;
}
