/* Spruce - Switch widget: animated pill-shaped on/off toggle */
#include "internal.h"

static void switch_emit(SpNode *n, bool checked) {
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.b = checked;
    sp__signal_emit(n, SP_SIGNAL_TOGGLED, d);
}

static void switch_toggle(SpNode *n) {
    bool next = !n->data.switch_.checked;
    n->data.switch_.checked = next;
    sp_ui_request_redraw(n->ui);
    switch_emit(n, next);
}

SpNode *sp_switch_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_SWITCH, parent);
    if (!n) return NULL;
    n->cursor = SP_CURSOR_POINTER;
    n->focusable = true;
    sp__finalize_type_defaults(n);
    return n;
}

void sp_switch_set_checked(SpNode *sw, bool checked) {
    if (!sw || sw->type != SP_NODE_SWITCH) return;
    if (sw->data.switch_.checked == checked) return;
    sw->data.switch_.checked = checked;
    sp_ui_request_redraw(sw->ui);
    switch_emit(sw, checked);
}

void sp_switch_set_checked_no_signal(SpNode *sw, bool checked) {
    if (!sw || sw->type != SP_NODE_SWITCH) return;
    sw->data.switch_.checked = checked;
    sp_ui_request_redraw(sw->ui);
}

bool sp_switch_is_checked(const SpNode *sw) {
    return (sw && sw->type == SP_NODE_SWITCH) ? sw->data.switch_.checked : false;
}

void sp__switch_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = n->rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;

    float radius = r.h * 0.5f;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);
    float t = sp__clamp(n->data.switch_.toggle_t, 0.0f, 1.0f);

    SpColor off = sp_color_mix(th->track, th->surface_active, hov * 0.5f);
    SpColor on = sp_color_mix(th->accent, th->accent_hover, hov);
    on = sp_color_mix(on, th->accent_active, press);
    SpColor fill = sp_color_mix(off, on, t);
    SpColor border = sp_color_mix(sp_color_mix(th->border, th->border_strong, hov),
                                  th->accent, t);
    if (!enabled) {
        fill.a *= 0.4f;
        border.a *= 0.4f;
    }
    sp__paint_styled_rect(n, p, r, radius, true, fill, fill, true, border, 1.0f);

    float inset = 3.0f;
    float d = sp__max(0.0f, r.h - inset * 2.0f);
    float travel = sp__max(0.0f, r.w - d - inset * 2.0f);
    SpRect knob = { r.x + inset + travel * t, r.y + (r.h - d) * 0.5f, d, d };
    SpColor knob_color = sp_color_mix(th->text, th->accent_text, t);
    if (!enabled) knob_color.a *= 0.45f;
    sp_painter_shadow(p, knob, d * 0.5f, sp_color_alpha(th->shadow, enabled ? 0.5f : 0.2f),
                      4.0f, 0.0f, 1.0f);
    sp_painter_fill(p, knob, d * 0.5f, knob_color);

    if (n->focused && ui->focus_visible && enabled) {
        float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
        SpRect fr = { r.x - w - 1.0f, r.y - w - 1.0f,
                      r.w + 2.0f * (w + 1.0f), r.h + 2.0f * (w + 1.0f) };
        sp_painter_outline(p, fr, radius + w + 1.0f, th->focus_ring, w);
    }
}

void sp__switch_on_press(SpNode *n, SpUi *ui) {
    (void)n;
    (void)ui;
}

bool sp__switch_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    if (button != SP_MOUSE_LEFT || !inside) return false;
    switch_toggle(n);
    return true;
}

bool sp__switch_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)ui;
    (void)mods;
    if (key == SP_KEY_SPACE || key == SP_KEY_ENTER) {
        switch_toggle(n);
        return true;
    }
    return false;
}
