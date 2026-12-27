/* Spruce - Button widget: clickable container with an internal label */
#include "internal.h"

static float button_radius(const SpNode *n, const SpUi *ui) {
    return (n->style.flags & SP_STYLE_RADIUS) ? n->style.radius : ui->theme.radius;
}

static bool button_is_primary(const SpNode *n) {
    if (n->data.button.variant == SP_BUTTON_PRIMARY) return true;
    return n->data.button.toggle_mode && n->data.button.active_state;
}

static SpColor danger_text_color(const SpUi *ui) {
    const SpTheme *th = &ui->theme;
    return th->danger_text.a > 0.0f ? th->danger_text : sp_color_rgb(255, 255, 255);
}

static void button_fill_colors(const SpNode *n, const SpUi *ui, SpColor *out_fill,
                               SpColor *out_border, bool *out_has_border) {
    const SpTheme *th = &ui->theme;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);
    SpColor fill, border;
    bool has_border = true;

    if (button_is_primary(n)) {
        fill = sp_color_mix(th->accent, th->accent_hover, hov);
        fill = sp_color_mix(fill, th->accent_active, press);
        border = th->accent;
        has_border = false;
    } else if (n->data.button.variant == SP_BUTTON_DANGER) {
        fill = sp_color_mix(th->danger, th->danger_hover, hov);
        fill = sp_color_mix(fill, sp_color_darken(th->danger, 0.15f), press);
        border = th->danger;
        has_border = false;
    } else if (n->data.button.variant == SP_BUTTON_GHOST) {
        SpColor transparent = sp_color_alpha(th->surface_hover, 0.0f);
        fill = sp_color_mix(transparent, th->surface_hover, hov);
        fill = sp_color_mix(fill, th->surface_active, press);
        border = th->border;
        has_border = false;
    } else {
        fill = sp_color_mix(th->surface, th->surface_hover, hov);
        fill = sp_color_mix(fill, th->surface_active, press);
        border = sp_color_mix(th->border, th->border_strong, hov);
        has_border = true;
    }
    if (!sp__node_effective_enabled(n)) {
        float fade = 0.4f;
        fill.a *= fade;
        border.a *= fade;
    }
    *out_fill = fill;
    *out_border = border;
    *out_has_border = has_border;
}

bool sp__button_label_color(const SpNode *button, const SpUi *ui, SpColor *out) {
    if (!button || button->type != SP_NODE_BUTTON) return false;
    if (button->data.button.variant == SP_BUTTON_DANGER)
        *out = danger_text_color(ui);
    else
        *out = button_is_primary(button) ? ui->theme.accent_text : ui->theme.text;
    return true;
}

static void button_activate(SpNode *n, SpUi *ui) {
    (void)ui;
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    if (n->data.button.toggle_mode) {
        n->data.button.active_state = !n->data.button.active_state;
        sp_ui_request_redraw(n->ui);
        d.b = n->data.button.active_state;
        sp__signal_emit(n, SP_SIGNAL_TOGGLED, d);
    }
    sp__signal_emit(n, SP_SIGNAL_PRESSED, SP_SIGNAL_DATA_NONE);
}

SpNode *sp_button_create(SpNode *parent, const char *text) {
    if (!parent) return NULL;
    SpUi *ui = parent->ui;
    SpNode *n = sp__node_alloc(ui, SP_NODE_BUTTON, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_ROW;
    n->layout.align = SP_ALIGN_CENTER;
    n->layout.justify = SP_JUSTIFY_CENTER;
    n->layout.gap = 6.0f;
    n->layout.pad[0] = n->layout.pad[2] = 14.0f;
    n->layout.pad[1] = n->layout.pad[3] = 8.0f;
    n->cursor = SP_CURSOR_POINTER;
    n->focusable = true;
    n->data.button.variant = SP_BUTTON_DEFAULT;
    sp__finalize_type_defaults(n);
    n->data.button.label = sp_label_create(n, text ? text : "");
    return n;
}

void sp_button_set_text(SpNode *button, const char *text) {
    if (!button || button->type != SP_NODE_BUTTON) return;
    if (button->data.button.label) sp_label_set_text(button->data.button.label, text);
}

const char *sp_button_get_text(const SpNode *button) {
    if (!button || button->type != SP_NODE_BUTTON || !button->data.button.label) return "";
    return sp_label_get_text(button->data.button.label);
}

void sp_button_set_variant(SpNode *button, SpButtonVariant variant) {
    if (!button || button->type != SP_NODE_BUTTON) return;
    button->data.button.variant = variant;
    sp_ui_request_redraw(button->ui);
}

void sp_button_set_toggle_mode(SpNode *button, bool toggle_mode) {
    if (!button || button->type != SP_NODE_BUTTON) return;
    button->data.button.toggle_mode = toggle_mode;
    if (!toggle_mode) button->data.button.active_state = false;
    sp_ui_request_redraw(button->ui);
}

bool sp_button_get_toggle_mode(const SpNode *button) {
    return (button && button->type == SP_NODE_BUTTON) ? button->data.button.toggle_mode : false;
}

void sp_button_set_active(SpNode *button, bool active) {
    if (!button || button->type != SP_NODE_BUTTON) return;
    if (button->data.button.active_state == active) return;
    button->data.button.active_state = active;
    sp_ui_request_redraw(button->ui);
    if (button->data.button.toggle_mode) {
        SpSignalData d;
        memset(&d, 0, sizeof(d));
        d.b = active;
        sp__signal_emit(button, SP_SIGNAL_TOGGLED, d);
    }
}

void sp_button_set_active_no_signal(SpNode *button, bool active) {
    if (!button || button->type != SP_NODE_BUTTON) return;
    button->data.button.active_state = active;
    sp_ui_request_redraw(button->ui);
}

bool sp_button_is_active(const SpNode *button) {
    return (button && button->type == SP_NODE_BUTTON) ? button->data.button.active_state : false;
}

void sp__button_paint_bg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    SpColor fill, border;
    bool has_border;
    button_fill_colors(n, ui, &fill, &border, &has_border);
    sp__paint_styled_rect(n, p, n->rect, th->radius, true, fill, fill, has_border, border, th->border_width);
}

void sp__button_paint_fg(SpNode *n, SpPainter *p, SpUi *ui) {
    sp__paint_focus_ring(n, p, button_radius(n, ui));
}

void sp__button_on_press(SpNode *n, SpUi *ui) {
    (void)n;
    (void)ui;
}

bool sp__button_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    if (button != SP_MOUSE_LEFT || !inside) return false;
    button_activate(n, ui);
    return true;
}

bool sp__button_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)mods;
    if (key == SP_KEY_ENTER || key == SP_KEY_SPACE) {
        button_activate(n, ui);
        return true;
    }
    return false;
}
