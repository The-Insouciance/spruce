/* Spruce - Scroll container: clips children and scrolls via wheel / scrollbar */
#include "internal.h"

#define SCROLLBAR_THICK 5.0f
#define SCROLLBAR_GUTTER 8.0f
#define SCROLLBAR_MIN_THUMB 24.0f

typedef struct ScrollGeom {
    bool has_y, has_x;
    SpRect track_y, thumb_y;
    SpRect track_x, thumb_x;
} ScrollGeom;

static SpRect scroll_axis_thumb(SpRect track, float view, float content, float offset,
                                bool vertical, SpRect *thumb_out) {
    float len = vertical ? track.h : track.w;
    float thumb_len = len * (view / content);
    if (thumb_len < SCROLLBAR_MIN_THUMB) thumb_len = SCROLLBAR_MIN_THUMB;
    if (thumb_len > len) thumb_len = len;
    float travel = len - thumb_len;
    float t = (content - view) > 0.0001f ? offset / (content - view) : 0.0f;
    t = sp__clamp(t, 0.0f, 1.0f);
    SpRect th;
    if (vertical) {
        th.x = track.x; th.y = track.y + t * travel; th.w = track.w; th.h = thumb_len;
    } else {
        th.x = track.x + t * travel; th.y = track.y; th.w = thumb_len; th.h = track.h;
    }
    *thumb_out = th;
    return th;
}

static void scroll_geom(const SpNode *n, ScrollGeom *g) {
    memset(g, 0, sizeof(*g));
    SpRect c = sp__node_content_rect(n);
    float view_w = c.w, view_h = c.h;
    float content_w = n->data.scroll.content_w;
    float content_h = n->data.scroll.content_h;
    if (content_h > view_h + 0.5f && view_h > 2.0f * SCROLLBAR_MIN_THUMB) {
        g->has_y = true;
        g->track_y.x = c.x + c.w - SCROLLBAR_THICK - 2.0f;
        g->track_y.y = c.y + 2.0f;
        g->track_y.w = SCROLLBAR_THICK;
        g->track_y.h = sp__max(1.0f, c.h - 4.0f);
        scroll_axis_thumb(g->track_y, view_h, content_h, n->data.scroll.offset_y, true, &g->thumb_y);
    }
    if (content_w > view_w + 0.5f && view_w > 2.0f * SCROLLBAR_MIN_THUMB) {
        g->has_x = true;
        g->track_x.x = c.x + 2.0f;
        g->track_x.y = c.y + c.h - SCROLLBAR_THICK - 2.0f;
        g->track_x.w = sp__max(1.0f, c.w - 4.0f);
        g->track_x.h = SCROLLBAR_THICK;
        scroll_axis_thumb(g->track_x, view_w, content_w, n->data.scroll.offset_x, false, &g->thumb_x);
    }
}

SpNode *sp_scroll_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_SCROLL, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_COLUMN;
    sp__finalize_type_defaults(n);
    return n;
}

static void scroll_emit(SpNode *n) {
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.vec2 = sp_vec2(n->data.scroll.target_x, n->data.scroll.target_y);
    sp__signal_emit(n, SP_SIGNAL_SCROLLED, d);
}

void sp_scroll_set_offset(SpNode *scroll, float x, float y) {
    if (!scroll || scroll->type != SP_NODE_SCROLL) return;
    scroll->data.scroll.target_x = x < 0.0f ? 0.0f : x;
    scroll->data.scroll.target_y = y < 0.0f ? 0.0f : y;
    sp__node_mark_dirty(scroll->ui);
}

void sp_scroll_set_offset_immediate(SpNode *scroll, float x, float y) {
    if (!scroll || scroll->type != SP_NODE_SCROLL) return;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    scroll->data.scroll.target_x = scroll->data.scroll.offset_x = x;
    scroll->data.scroll.target_y = scroll->data.scroll.offset_y = y;
    sp__node_mark_dirty(scroll->ui);
}

SpVec2 sp_scroll_get_offset(const SpNode *scroll) {
    if (!scroll || scroll->type != SP_NODE_SCROLL) return sp_vec2(0, 0);
    return sp_vec2(scroll->data.scroll.offset_x, scroll->data.scroll.offset_y);
}

void sp__scroll_on_press(SpNode *n, SpUi *ui, float px, float py) {
    (void)ui;
    ScrollGeom g;
    scroll_geom(n, &g);
    if (g.has_y) {
        SpRect hit = { g.track_y.x - 3.0f, g.track_y.y, g.track_y.w + 6.0f, g.track_y.h };
        if (sp_rect_contains(hit, px, py)) {
            float scroll_range = n->data.scroll.content_h - n->data.scroll.view_h;
            n->data.scroll.dragging_y = true;
            n->data.scroll.drag_start_pointer = py;
            sp_ui_request_redraw(n->ui);
            if (!sp_rect_contains(g.thumb_y, px, py)) {
                float travel = g.track_y.h - g.thumb_y.h;
                float t = travel > 0.5f ? (py - g.track_y.y - g.thumb_y.h * 0.5f) / travel : 0.0f;
                n->data.scroll.target_y = sp__clamp(t, 0.0f, 1.0f) * scroll_range;
                sp__node_mark_dirty(n->ui);
                scroll_emit(n);
            }
            n->data.scroll.drag_start_offset = n->data.scroll.target_y;
            return;
        }
    }
}

bool sp__scroll_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    (void)inside;
    if (button != SP_MOUSE_LEFT) return false;
    bool was_dragging = n->data.scroll.dragging_y || n->data.scroll.dragging_x;
    n->data.scroll.dragging_y = false;
    n->data.scroll.dragging_x = false;
    if (was_dragging) sp_ui_request_redraw(n->ui);
    return false;
}

void sp__scroll_on_drag(SpNode *n, SpUi *ui, float py) {
    (void)ui;
    if (!n->data.scroll.dragging_y) return;
    ScrollGeom g;
    scroll_geom(n, &g);
    if (!g.has_y) return;
    float travel = g.track_y.h - g.thumb_y.h;
    float scroll_range = n->data.scroll.content_h - n->data.scroll.view_h;
    if (travel < 0.5f || scroll_range <= 0.0f) return;
    float ny = n->data.scroll.drag_start_offset + (py - n->data.scroll.drag_start_pointer) * (scroll_range / travel);
    ny = sp__clamp(ny, 0.0f, scroll_range);
    if (ny != n->data.scroll.target_y) {
        n->data.scroll.target_y = ny;
        sp__node_mark_dirty(n->ui);
        scroll_emit(n);
    }
}

void sp__scroll_on_wheel(SpNode *n, SpUi *ui, float dx, float dy) {
    (void)ui;
    float max_x = sp__max(0.0f, n->data.scroll.content_w - n->data.scroll.view_w);
    float max_y = sp__max(0.0f, n->data.scroll.content_h - n->data.scroll.view_h);
    float tx = sp__clamp(n->data.scroll.target_x - dx * SP_SCROLL_STEP, 0.0f, max_x);
    float ty = sp__clamp(n->data.scroll.target_y - dy * SP_SCROLL_STEP, 0.0f, max_y);
    if (tx != n->data.scroll.target_x || ty != n->data.scroll.target_y) {
        n->data.scroll.target_x = tx;
        n->data.scroll.target_y = ty;
        sp__node_mark_dirty(n->ui);
        scroll_emit(n);
    }
}

bool sp__scroll_hit_scrollbar(const SpNode *n, float x, float y) {
    if (!n || n->type != SP_NODE_SCROLL) return false;
    ScrollGeom g;
    scroll_geom(n, &g);
    if (g.has_y) {
        SpRect hit = { g.track_y.x - 3.0f, g.track_y.y, g.track_y.w + 6.0f, g.track_y.h };
        if (sp_rect_contains(hit, x, y)) return true;
    }
    if (g.has_x) {
        SpRect hit = { g.track_x.x, g.track_x.y - 3.0f, g.track_x.w, g.track_x.h + 6.0f };
        if (sp_rect_contains(hit, x, y)) return true;
    }
    return false;
}

void sp__scroll_paint_bg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    sp__paint_styled_rect(n, p, n->rect, 0.0f, false, th->surface, th->surface,
                          false, th->border, 0.0f);
}

void sp__scroll_paint_fg(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    if (!sp__node_effective_enabled(n)) return;
    ScrollGeom g;
    scroll_geom(n, &g);
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    SpColor col = sp_color_mix(th->border_strong, th->text_muted, 0.45f);
    col = sp_color_mix(col, th->text_muted, sp__max(hov * 0.5f, n->data.scroll.dragging_y ? 0.8f : 0.0f));
    col.a = sp__clamp(0.65f + 0.35f * hov, 0.0f, 1.0f);
    if (g.has_y)
        sp_painter_fill(p, g.thumb_y, SCROLLBAR_THICK * 0.5f, col);
    if (g.has_x)
        sp_painter_fill(p, g.thumb_x, SCROLLBAR_THICK * 0.5f, col);
}
