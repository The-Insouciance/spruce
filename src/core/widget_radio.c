/* Spruce - Radio button and radio group widgets */
#include "internal.h"

static SpRect radio_indicator_rect(const SpNode *n) {
    SpRect c = sp__node_content_rect(n);
    float size = SP_RADIO_SIZE;
    SpRect r = {
        c.x - (SP_RADIO_SIZE + SP_RADIO_GAP),
        c.y + (c.h - size) * 0.5f,
        size, size
    };
    return r;
}

static void radio_emit_toggled(SpNode *radio, bool selected) {
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.b = selected;
    sp__signal_emit(radio, SP_SIGNAL_TOGGLED, d);
}

static void radio_emit_group(SpNode *group, SpNode *selected) {
    if (!group || group->type != SP_NODE_RADIO_GROUP) return;
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.ptr = selected;
    sp__signal_emit(group, SP_SIGNAL_SELECTION_CHANGED, d);
}

static bool radio_is_descendant(const SpNode *radio, const SpNode *group) {
    for (const SpNode *p = radio ? radio->parent : NULL; p; p = p->parent)
        if (p == group) return true;
    return false;
}

/* Nearest explicit radio group, or the direct parent as an implicit group. */
static SpNode *radio_scope(SpNode *radio) {
    for (SpNode *p = radio->parent; p; p = p->parent)
        if (p->type == SP_NODE_RADIO_GROUP) return p;
    return radio->parent;
}

static void radio_deselect_scope(SpNode *scope, SpNode *except, bool recursive, bool emit) {
    if (!scope) return;
    for (uint32_t i = 0; i < scope->child_count; i++) {
        SpNode *c = scope->children[i];
        if (!sp__node_alive(c)) continue;
        if (c->type == SP_NODE_RADIO) {
            if (c != except && c->data.radio.selected) {
                c->data.radio.selected = false;
                sp_ui_request_redraw(c->ui);
                if (emit) radio_emit_toggled(c, false);
            }
            /* Radios only contain their internal label, nothing to recurse. */
            continue;
        }
        if (recursive) radio_deselect_scope(c, except, true, emit);
    }
}

static void radio_select_impl(SpNode *radio, bool emit) {
    if (!sp__node_alive(radio) || radio->type != SP_NODE_RADIO) return;
    if (radio->data.radio.selected) return;
    SpUi *ui = radio->ui;
    sp_ui_request_redraw(ui);
    bool drain = emit && sp__begin_deferred_destroy(ui);
    SpNode *scope = radio_scope(radio);
    if (scope)
        radio_deselect_scope(scope, radio, scope->type == SP_NODE_RADIO_GROUP, emit);
    if (sp__node_alive(radio)) {
        radio->data.radio.selected = true;
        if (emit) radio_emit_toggled(radio, true);
    }
    if (emit && sp__node_alive(scope) && scope->type == SP_NODE_RADIO_GROUP)
        radio_emit_group(scope, sp__node_alive(radio) ? radio : NULL);
    if (drain) sp__end_deferred_destroy(ui);
}

static void radio_deselect_impl(SpNode *radio, bool emit) {
    if (!sp__node_alive(radio) || radio->type != SP_NODE_RADIO) return;
    if (!radio->data.radio.selected) return;
    SpUi *ui = radio->ui;
    sp_ui_request_redraw(ui);
    bool drain = emit && sp__begin_deferred_destroy(ui);
    SpNode *scope = radio_scope(radio);
    radio->data.radio.selected = false;
    if (emit) {
        radio_emit_toggled(radio, false);
        if (sp__node_alive(scope) && scope->type == SP_NODE_RADIO_GROUP)
            radio_emit_group(scope, NULL);
    }
    if (drain) sp__end_deferred_destroy(ui);
}

SpNode *sp_radio_group_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_RADIO_GROUP, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_COLUMN;
    n->layout.gap = 4.0f;
    sp__finalize_type_defaults(n);
    return n;
}

SpNode *sp_radio_create(SpNode *parent, const char *text) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_RADIO, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_ROW;
    n->layout.align = SP_ALIGN_CENTER;
    n->layout.gap = 0.0f;
    n->layout.pad[1] = n->layout.pad[3] = 8.0f;
    n->cursor = SP_CURSOR_POINTER;
    n->focusable = true;
    sp__finalize_type_defaults(n);
    n->data.radio.label = sp_label_create(n, text ? text : "");
    return n;
}

void sp_radio_set_text(SpNode *radio, const char *text) {
    if (!radio || radio->type != SP_NODE_RADIO) return;
    if (radio->data.radio.label) sp_label_set_text(radio->data.radio.label, text);
}

const char *sp_radio_get_text(const SpNode *radio) {
    if (!radio || radio->type != SP_NODE_RADIO || !radio->data.radio.label) return "";
    return sp_label_get_text(radio->data.radio.label);
}

void sp_radio_set_selected(SpNode *radio, bool selected) {
    if (!radio || radio->type != SP_NODE_RADIO) return;
    if (selected) radio_select_impl(radio, true);
    else radio_deselect_impl(radio, true);
}

void sp_radio_set_selected_no_signal(SpNode *radio, bool selected) {
    if (!radio || radio->type != SP_NODE_RADIO) return;
    if (selected) radio_select_impl(radio, false);
    else {
        radio->data.radio.selected = false;
        sp_ui_request_redraw(radio->ui);
    }
}

bool sp_radio_is_selected(const SpNode *radio) {
    return (radio && radio->type == SP_NODE_RADIO) ? radio->data.radio.selected : false;
}

static SpNode *radio_find_selected(SpNode *node) {
    if (!node) return NULL;
    for (uint32_t i = 0; i < node->child_count; i++) {
        SpNode *c = node->children[i];
        if (!sp__node_alive(c)) continue;
        if (c->type == SP_NODE_RADIO && c->data.radio.selected) return c;
        SpNode *found = radio_find_selected(c);
        if (found) return found;
    }
    return NULL;
}

SpNode *sp_radio_group_get_selected(const SpNode *group) {
    if (!group || group->type != SP_NODE_RADIO_GROUP) return NULL;
    return radio_find_selected((SpNode *)group);
}

void sp_radio_group_set_selected(SpNode *group, SpNode *radio) {
    if (!group || group->type != SP_NODE_RADIO_GROUP) return;
    if (!radio) {
        sp_radio_group_clear_selection(group);
        return;
    }
    if (radio->type != SP_NODE_RADIO || !radio_is_descendant(radio, group)) return;
    radio_select_impl(radio, true);
}

void sp_radio_group_clear_selection(SpNode *group) {
    if (!sp__node_alive(group) || group->type != SP_NODE_RADIO_GROUP) return;
    SpUi *ui = group->ui;
    bool drain = sp__begin_deferred_destroy(ui);
    SpNode *selected = radio_find_selected(group);
    bool changed = selected != NULL;
    if (changed) sp_ui_request_redraw(ui);
    for (int guard = 0; selected && guard < (int)group->child_count + 1; guard++) {
        selected->data.radio.selected = false;
        radio_emit_toggled(selected, false);
        if (!sp__node_alive(group)) break;
        selected = radio_find_selected(group);
    }
    if (changed && sp__node_alive(group)) radio_emit_group(group, NULL);
    if (drain) sp__end_deferred_destroy(ui);
}

static void radio_activate(SpNode *n, SpUi *ui) {
    (void)ui;
    radio_select_impl(n, true);
}

void sp__radio_paint_bg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = radio_indicator_rect(n);
    float radius = r.w * 0.5f;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);

    SpColor fill, border;
    if (n->data.radio.selected) {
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

    if (n->data.radio.selected) {
        SpColor dot = sp_color_alpha(th->accent_text, enabled ? 1.0f : 0.45f);
        float s = 8.0f;
        SpRect dr = { r.x + (r.w - s) * 0.5f, r.y + (r.h - s) * 0.5f, s, s };
        sp_painter_fill(p, dr, s * 0.5f, dot);
    }

    if (n->focused && ui->focus_visible && enabled) {
        float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
        SpRect fr = { r.x - w - 1.0f, r.y - w - 1.0f,
                      r.w + 2.0f * (w + 1.0f), r.h + 2.0f * (w + 1.0f) };
        sp_painter_outline(p, fr, radius + w + 1.0f, th->focus_ring, w);
    }
}

void sp__radio_on_press(SpNode *n, SpUi *ui) {
    (void)n;
    (void)ui;
}

bool sp__radio_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    if (button != SP_MOUSE_LEFT || !inside) return false;
    radio_activate(n, ui);
    return true;
}

bool sp__radio_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)mods;
    if (key == SP_KEY_SPACE || key == SP_KEY_ENTER) {
        radio_activate(n, ui);
        return true;
    }
    return false;
}
