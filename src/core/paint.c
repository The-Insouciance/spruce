/* Spruce - paint pass: walks the tree and emits draw commands via widgets */
#include "internal.h"

void sp__paint_styled_rect(SpNode *n, SpPainter *p, SpRect r, float def_radius,
                           bool def_fill, SpColor fill_top, SpColor fill_bottom,
                           bool def_border, SpColor def_border_color, float def_border_w) {
    float radius = (n->style.flags & SP_STYLE_RADIUS) ? n->style.radius : def_radius;
    bool has_fill = def_fill;
    SpColor top = fill_top, bottom = fill_bottom;
    if (n->style.flags & SP_STYLE_BG) {
        has_fill = true;
        top = n->style.bg_top;
        bottom = (n->style.flags & SP_STYLE_BG_GRADIENT) ? n->style.bg_bottom : top;
    }
    bool has_border = def_border;
    SpColor bc = def_border_color;
    float bw = def_border_w;
    if (n->style.flags & SP_STYLE_BORDER) {
        has_border = true;
        bc = n->style.border_color;
        bw = n->style.border_width;
    }
    if (n->style.flags & SP_STYLE_SHADOW) {
        sp_painter_shadow(p, r, radius, n->style.shadow_color, n->style.shadow_blur,
                          n->style.shadow_dx, n->style.shadow_dy);
    }
    if (has_fill) sp_painter_fill_gradient(p, r, radius, top, bottom);
    if (has_border && bw > 0.0f) sp_painter_outline(p, r, radius, bc, bw);
}

void sp__paint_focus_ring(SpNode *n, SpPainter *p, float radius) {
    if (!n->focused || !p->ui->focus_visible || !sp__node_effective_enabled(n)) return;
    SpTheme *th = &p->ui->theme;
    float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
    SpRect r = { n->rect.x - w - 1.0f, n->rect.y - w - 1.0f, n->rect.w + 2.0f * (w + 1.0f), n->rect.h + 2.0f * (w + 1.0f) };
    sp_painter_outline(p, r, radius + w + 1.0f, th->focus_ring, w);
}

void sp__paint_widget_bg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    switch (n->type) {
    case SP_NODE_BOX:
        if (n->flags & SP_FLAG_PANEL) {
            sp__paint_styled_rect(n, p, n->rect, th->radius_panel, true, th->surface, th->surface,
                                  true, th->border, th->border_width);
        } else {
            sp__paint_styled_rect(n, p, n->rect, 0.0f, false, th->surface, th->surface,
                                  false, th->border, 0.0f);
        }
        break;
    case SP_NODE_LABEL:
        sp__label_paint(n, p, ui);
        break;
    case SP_NODE_BUTTON:
        sp__button_paint_bg(n, p, ui);
        break;
    case SP_NODE_CHECKBOX:
        sp__checkbox_paint_bg(n, p, ui);
        break;
    case SP_NODE_RADIO:
        sp__radio_paint_bg(n, p, ui);
        break;
    case SP_NODE_RADIO_GROUP:
        sp__paint_styled_rect(n, p, n->rect, th->radius, false, th->surface, th->surface,
                              false, th->border, 0.0f);
        break;
    case SP_NODE_SEARCH_BAR:
        sp__searchbar_paint(n, p, ui);
        break;
    case SP_NODE_COLOR_PICKER:
        sp__colorpicker_paint(n, p, ui);
        break;
    case SP_NODE_SWITCH:
        sp__switch_paint(n, p, ui);
        break;
    case SP_NODE_SPINNER:
        sp__spinner_paint(n, p, ui);
        break;
    case SP_NODE_SLIDER:
        sp__slider_paint(n, p, ui);
        break;
    case SP_NODE_TEXT_INPUT:
        sp__textinput_paint(n, p, ui);
        break;
    case SP_NODE_PROGRESS:
        sp__progress_paint(n, p, ui);
        break;
    case SP_NODE_SCROLL:
        sp__scroll_paint_bg(n, p, ui);
        break;
    case SP_NODE_GRID:
        /* like a plain box: paint only style overrides */
        sp__paint_styled_rect(n, p, n->rect, 0.0f, false, th->surface, th->surface,
                              false, th->border, 0.0f);
        break;
    case SP_NODE_HEADER:
        sp__header_paint(n, p, ui);
        break;
    default:
        break;
    }
}

void sp__paint_widget_fg(SpNode *n, SpPainter *p, SpUi *ui) {
    switch (n->type) {
    case SP_NODE_BUTTON:
        sp__button_paint_fg(n, p, ui);
        break;
    case SP_NODE_CHECKBOX:
        sp__checkbox_paint_fg(n, p, ui);
        break;
    case SP_NODE_SCROLL:
        sp__scroll_paint_fg(n, p, ui);
        break;
    default:
        break;
    }
}

static void paint_node(SpUi *ui, SpPainter *p, SpNode *n) {
    if (!sp__node_alive(n) || !n->visible) return;

    sp__paint_widget_bg(n, p, ui);
    if (n->paint_fn) n->paint_fn(n, p, n->paint_ud);

    bool clip_children = n->layout.clip || n->type == SP_NODE_SCROLL;
    if (clip_children) {
        SpRect clip = n->type == SP_NODE_SCROLL ? sp__node_content_rect(n) : n->rect;
        sp_painter_push_clip(p, clip);
    }
    for (uint32_t i = 0; i < n->child_count; i++) {
        if (i >= n->child_count) break;
        paint_node(ui, p, n->children[i]);
    }
    if (clip_children) sp_painter_pop_clip(p);

    sp__paint_widget_fg(n, p, ui);
}

void sp__paint_frame(SpUi *ui) {
    sp__painter_begin(&ui->painter, ui, &ui->draw, ui->screen);
    paint_node(ui, &ui->painter, ui->root);
}
