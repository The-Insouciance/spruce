/* Spruce - Checkbox widget: indicator box + internal label */
#include "internal.h"

static SpRect checkbox_indicator_rect(const SpNode *n) {
    SpRect c = sp__node_content_rect(n);
    float size = SP_CHECKBOX_BOX;
    SpRect r = {
        c.x - (SP_CHECKBOX_BOX + SP_CHECKBOX_GAP),
        c.y + (c.h - size) * 0.5f,
        size, size
    };
    return r;
}

SpNode *sp_checkbox_create(SpNode *parent, const char *text) {
    if (!parent) return NULL;
    SpUi *ui = parent->ui;
    SpNode *n = sp__node_alloc(ui, SP_NODE_CHECKBOX, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_ROW;
    n->layout.align = SP_ALIGN_CENTER;
    n->layout.gap = 0.0f;
    n->layout.pad[1] = n->layout.pad[3] = 8.0f;
    n->cursor = SP_CURSOR_POINTER;
    n->focusable = true;
    sp__finalize_type_defaults(n);
    n->data.checkbox.label = sp_label_create(n, text ? text : "");
    return n;
}

void sp_checkbox_set_text(SpNode *checkbox, const char *text) {
    if (!checkbox || checkbox->type != SP_NODE_CHECKBOX) return;
    if (checkbox->data.checkbox.label) sp_label_set_text(checkbox->data.checkbox.label, text);
}

const char *sp_checkbox_get_text(const SpNode *checkbox) {
    if (!checkbox || checkbox->type != SP_NODE_CHECKBOX || !checkbox->data.checkbox.label) return "";
    return sp_label_get_text(checkbox->data.checkbox.label);
}

void sp_checkbox_set_checked(SpNode *checkbox, bool checked) {
    if (!checkbox || checkbox->type != SP_NODE_CHECKBOX) return;
    if (checkbox->data.checkbox.checked == checked) return;
    checkbox->data.checkbox.checked = checked;
    sp_ui_request_redraw(checkbox->ui);
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.b = checked;
    sp__signal_emit(checkbox, SP_SIGNAL_TOGGLED, d);
}

void sp_checkbox_set_checked_no_signal(SpNode *checkbox, bool checked) {
    if (!checkbox || checkbox->type != SP_NODE_CHECKBOX) return;
    checkbox->data.checkbox.checked = checked;
    sp_ui_request_redraw(checkbox->ui);
}

bool sp_checkbox_is_checked(const SpNode *checkbox) {
    return (checkbox && checkbox->type == SP_NODE_CHECKBOX) ? checkbox->data.checkbox.checked : false;
}

static void checkbox_toggle(SpNode *n, SpUi *ui) {
    (void)ui;
    n->data.checkbox.checked = !n->data.checkbox.checked;
    sp_ui_request_redraw(n->ui);
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.b = n->data.checkbox.checked;
    sp__signal_emit(n, SP_SIGNAL_TOGGLED, d);
}

void sp__checkbox_paint_bg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = checkbox_indicator_rect(n);
    float radius = 5.0f;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);

    SpColor fill, border;
    if (n->data.checkbox.checked) {
        fill = sp_color_mix(th->accent, th->accent_hover, hov);
        fill = sp_color_mix(fill, th->accent_active, press);
        border = fill;
    } else {
        fill = sp_color_mix(th->surface, th->surface_hover, hov);
        fill = sp_color_mix(fill, th->surface_active, press);
        border = sp_color_mix(th->border_strong, th->accent, hov);
    }
    if (!enabled) {
        fill.a *= 0.4f;
        border.a *= 0.4f;
    }
    sp__paint_styled_rect(n, p, r, radius, true, fill, fill, true, border, 1.5f);

    if (n->data.checkbox.checked) {
        SpColor dot = sp_color_alpha(th->accent_text, enabled ? 1.0f : 0.45f);
        float s = 8.0f;
        SpRect dr = { r.x + (r.w - s) * 0.5f, r.y + (r.h - s) * 0.5f, s, s };
        sp_painter_fill(p, dr, 2.5f, dot);
    }

    if (n->focused && ui->focus_visible && enabled) {
        float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
        SpRect fr = { r.x - w - 1.0f, r.y - w - 1.0f, r.w + 2.0f * (w + 1.0f), r.h + 2.0f * (w + 1.0f) };
        sp_painter_outline(p, fr, radius + w + 1.0f, th->focus_ring, w);
    }
}

void sp__checkbox_paint_fg(SpNode *n, SpPainter *p, SpUi *ui) {
    (void)n;
    (void)p;
    (void)ui;
}

void sp__checkbox_on_press(SpNode *n, SpUi *ui) {
    (void)n;
    (void)ui;
}

bool sp__checkbox_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    if (button != SP_MOUSE_LEFT || !inside) return false;
    checkbox_toggle(n, ui);
    return true;
}

bool sp__checkbox_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)mods;
    if (key == SP_KEY_SPACE || key == SP_KEY_ENTER) {
        checkbox_toggle(n, ui);
        return true;
    }
    return false;
}
