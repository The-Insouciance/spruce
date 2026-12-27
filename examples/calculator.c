/* Spruce calculator example: a simple four-function calculator built from
 * Spruce widgets. Keypad presses arrive through button "pressed" signals;
 * keyboard input is handled by observing raw platform events. */
#include <spruce/app.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ENTRY 15

static SpWindow *g_window;
static SpUi *g_ui;
static SpNode *g_display_label;
static SpNode *g_expr_label;
static SpNode *g_footer_label;
static SpNode *g_theme_button;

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
    if (g_expr_label) sp_label_set_text(g_expr_label, g_expr[0] ? g_expr : " ");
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
    SpTheme *th = sp_ui_theme(g_ui);
    if (g_expr_label) sp_label_set_color(g_expr_label, th->text_muted);
    if (g_footer_label) sp_label_set_color(g_footer_label, th->text_muted);
    if (g_theme_button)
        sp_button_set_text(g_theme_button, g_light_theme ? "Dark theme" : "Light theme");
}

static void on_quit(const SpSignal *sig, void *ud) {
    (void)sig;
    (void)ud;
    sp_window_request_close(g_window);
}

static void on_raw_event(const SpEvent *ev, void *ud) {
    (void)ud;
    if (ev->type == SP_EVENT_KEY_DOWN) {
        switch (ev->key.code) {
        case SP_KEY_F11:
            if (!ev->key.repeat) {
                g_fullscreen = !g_fullscreen;
                sp_window_set_fullscreen(g_window, g_fullscreen);
            }
            break;
        case SP_KEY_ENTER: {
            if (ev->key.repeat) break;
            /* A focused button consumes Enter itself; don't apply '=' too. */
            SpNode *focus = sp_node_get_focus(g_ui);
            if (focus && sp_node_get_type(focus) == SP_NODE_BUTTON) break;
            calc_action("=");
            break;
        }
        case SP_KEY_BACKSPACE:
            calc_action("DEL");
            break;
        case SP_KEY_ESCAPE:
            calc_action("C");
            break;
        case SP_KEY_DELETE:
            if (ev->key.mods & (SP_MOD_CTRL | SP_MOD_SUPER)) calc_action("C");
            break;
        default:
            break;
        }
    } else if (ev->type == SP_EVENT_TEXT) {
        for (const char *p = ev->text.utf8; p && *p; p++) {
            char c = *p;
            char action[2] = { c, '\0' };
            if ((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' ||
                c == '*' || c == '/' || c == '%' || c == '=') {
                calc_action(action);
            } else if (c == 'c' || c == 'C') {
                calc_action("C");
            }
        }
    }
}

/* ---- UI construction ----------------------------------------------------- */
static SpNode *keypad_row(SpNode *keypad) {
    SpNode *row = sp_row_create(keypad);
    sp_node_set_grow(row, 1.0f);
    sp_node_set_gap(row, 8.0f);
    sp_node_set_align(row, SP_ALIGN_STRETCH);
    return row;
}

static void add_key(SpNode *row, const char *label, const char *action,
                    SpButtonVariant variant) {
    SpNode *button = sp_button_create(row, label);
    sp_button_set_variant(button, variant);
    sp_node_set_width(button, sp_px(0.0f));
    sp_node_set_grow(button, 1.0f);
    /* Keys are driven by the calculator's own keyboard shortcuts, so clicking
     * a key must not leave focus on it and steal Enter from '='. */
    sp_node_set_focusable(button, false);
    sp_signal_connect(button, SP_SIGNAL_PRESSED, on_key_pressed, (void *)action, NULL);
}

static void build_ui(SpUi *ui) {
    SpTheme *th = sp_ui_theme(ui);
    SpNode *root = sp_ui_root(ui);
    sp_node_set_padding(root, 16, 16, 16, 16);
    sp_node_set_gap(root, 12);
    sp_node_set_align(root, SP_ALIGN_STRETCH);

    /* ---- header ---------------------------------------------------------- */
    SpNode *header = sp_row_create(root);
    sp_node_set_align(header, SP_ALIGN_CENTER);
    sp_node_set_justify(header, SP_JUSTIFY_SPACE_BETWEEN);
    sp_node_set_grow(header, 0.0f);

    SpNode *title = sp_label_create(header, "Calculator");
    sp_label_set_font(title, th->font_title);

    SpNode *header_buttons = sp_row_create(header);
    sp_node_set_gap(header_buttons, 8.0f);
    sp_node_set_align(header_buttons, SP_ALIGN_CENTER);
    g_theme_button = sp_button_create(header_buttons,
                                      g_light_theme ? "Dark theme" : "Light theme");
    sp_button_set_variant(g_theme_button, SP_BUTTON_GHOST);
    sp_signal_connect(g_theme_button, SP_SIGNAL_PRESSED, on_theme, NULL, NULL);
    SpNode *quit_btn = sp_button_create(header_buttons, "Quit");
    sp_button_set_variant(quit_btn, SP_BUTTON_GHOST);
    sp_signal_connect(quit_btn, SP_SIGNAL_PRESSED, on_quit, NULL, NULL);

    /* ---- display --------------------------------------------------------- */
    SpNode *display = sp_panel_create(root);
    sp_node_set_padding(display, 18, 14, 18, 14);
    sp_node_set_gap(display, 4);
    sp_node_set_align(display, SP_ALIGN_STRETCH);
    sp_node_set_justify(display, SP_JUSTIFY_CENTER);
    sp_node_set_min_size(display, 0.0f, 104.0f);

    g_expr_label = sp_label_create(display, " ");
    sp_label_set_font(g_expr_label, th->font_small);
    sp_label_set_color(g_expr_label, th->text_muted);
    sp_label_set_align(g_expr_label, SP_TEXT_RIGHT);

    g_display_label = sp_label_create(display, "0");
    sp_label_set_font(g_display_label, th->font_title);
    sp_label_set_align(g_display_label, SP_TEXT_RIGHT);

    /* ---- keypad ---------------------------------------------------------- */
    SpNode *keypad = sp_column_create(root);
    sp_node_set_grow(keypad, 1.0f);
    sp_node_set_gap(keypad, 8.0f);
    sp_node_set_align(keypad, SP_ALIGN_STRETCH);

    SpNode *row = keypad_row(keypad);
    add_key(row, "C", "C", SP_BUTTON_DEFAULT);
    add_key(row, "DEL", "DEL", SP_BUTTON_DEFAULT);
    add_key(row, "%", "%", SP_BUTTON_DEFAULT);
    add_key(row, "/", "/", SP_BUTTON_DEFAULT);

    row = keypad_row(keypad);
    add_key(row, "7", "7", SP_BUTTON_DEFAULT);
    add_key(row, "8", "8", SP_BUTTON_DEFAULT);
    add_key(row, "9", "9", SP_BUTTON_DEFAULT);
    add_key(row, "*", "*", SP_BUTTON_DEFAULT);

    row = keypad_row(keypad);
    add_key(row, "4", "4", SP_BUTTON_DEFAULT);
    add_key(row, "5", "5", SP_BUTTON_DEFAULT);
    add_key(row, "6", "6", SP_BUTTON_DEFAULT);
    add_key(row, "-", "-", SP_BUTTON_DEFAULT);

    row = keypad_row(keypad);
    add_key(row, "1", "1", SP_BUTTON_DEFAULT);
    add_key(row, "2", "2", SP_BUTTON_DEFAULT);
    add_key(row, "3", "3", SP_BUTTON_DEFAULT);
    add_key(row, "+", "+", SP_BUTTON_DEFAULT);

    row = keypad_row(keypad);
    add_key(row, "+/-", "+/-", SP_BUTTON_DEFAULT);
    add_key(row, "0", "0", SP_BUTTON_DEFAULT);
    add_key(row, ".", ".", SP_BUTTON_DEFAULT);
    add_key(row, "=", "=", SP_BUTTON_PRIMARY);

    /* ---- footer ---------------------------------------------------------- */
    g_footer_label = sp_label_create(
        root, "Keys: 0-9  .  +  -  *  /  %  =  Enter  Backspace  Esc  F11");
    sp_label_set_font(g_footer_label, th->font_small);
    sp_label_set_color(g_footer_label, th->text_muted);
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

    sp_ui_set_event_listener(g_ui, on_raw_event, NULL);
    build_ui(g_ui);

    sp_app_run(app, NULL, NULL);
    sp_app_destroy(app);
    return 0;
}
