/* Spruce - draw list construction and the painter implementation */
#include "internal.h"

static bool rect_eq(SpRect a, SpRect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static bool grow_array(void **ptr, uint32_t *cap, uint32_t needed, size_t elem) {
    if (needed <= *cap) return true;
    uint32_t nc = *cap ? *cap : 1024;
    while (nc < needed) nc *= 2;
    void *np = realloc(*ptr, (size_t)nc * elem);
    if (!np) return false;
    *ptr = np;
    *cap = nc;
    return true;
}

void sp__draw_reset(SpDrawList *l) {
    l->shape_vertex_count = 0;
    l->shape_index_count = 0;
    l->text_vertex_count = 0;
    l->text_index_count = 0;
    l->cmd_count = 0;
}

void sp__draw_free(SpDrawList *l) {
    free(l->shape_vertices);
    free(l->shape_indices);
    free(l->text_vertices);
    free(l->text_indices);
    free(l->cmds);
    memset(l, 0, sizeof(*l));
}

SpDrawCmd *sp__draw_cmd(SpDrawList *l, SpPipeline pipe, SpRect clip) {
    if (l->cmd_count > 0) {
        SpDrawCmd *last = &l->cmds[l->cmd_count - 1];
        if (last->pipeline == pipe && rect_eq(last->clip, clip))
            return last;
    }
    if (!grow_array((void **)&l->cmds, &l->cmd_capacity, l->cmd_count + 1, sizeof(SpDrawCmd)))
        return NULL;
    SpDrawCmd *cmd = &l->cmds[l->cmd_count++];
    cmd->pipeline = pipe;
    cmd->clip = clip;
    cmd->index_offset = (pipe == SP_PIPELINE_SHAPE) ? l->shape_index_count : l->text_index_count;
    cmd->index_count = 0;
    return cmd;
}

void sp__painter_begin(SpPainter *p, SpUi *ui, SpDrawList *list, SpRect screen) {
    p->ui = ui;
    p->list = list;
    p->clip_depth = 0;
    p->clip = screen;
}

/* Emit a quad containing a rounded-box SDF.
 * shape_rect: the shape bounds; pad: how far the quad is expanded (AA / shadow).
 * Colors: top and bottom fill (vertical gradient), border color/width. */
void sp__shape_quad(SpPainter *p, SpRect r, float pad, float radius, float softness,
                    SpColor top, SpColor bottom, SpColor border_color, float border_width) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    SpDrawList *l = p->list;
    if (!grow_array((void **)&l->shape_vertices, &l->shape_vertex_capacity, l->shape_vertex_count + 4, sizeof(SpShapeVertex)))
        return;
    if (!grow_array((void **)&l->shape_indices, &l->shape_index_capacity, l->shape_index_count + 6, sizeof(uint32_t)))
        return;
    SpDrawCmd *cmd = sp__draw_cmd(l, SP_PIPELINE_SHAPE, p->clip);
    if (!cmd) return;

    float hx = r.w * 0.5f, hy = r.h * 0.5f;
    float cx = r.x + hx, cy = r.y + hy;
    float qx = hx + pad, qy = hy + pad;
    uint32_t c_top = sp_color_pack(top);
    uint32_t c_bottom = sp_color_pack(bottom);
    uint32_t c_border = sp_color_pack(border_color);

    float offs[4][2] = { { -qx, -qy }, { qx, -qy }, { qx, qy }, { -qx, qy } };
    uint32_t base = l->shape_vertex_count;
    for (int i = 0; i < 4; i++) {
        SpShapeVertex *v = &l->shape_vertices[base + i];
        v->x = cx + offs[i][0];
        v->y = cy + offs[i][1];
        v->lx = offs[i][0];
        v->ly = offs[i][1];
        v->hx = hx;
        v->hy = hy;
        v->color = c_top;
        v->color2 = c_bottom;
        v->border_color = c_border;
        v->radius = radius;
        v->softness = softness;
        v->border = border_width;
        v->kind = 0.0f;
        v->start_angle = 0.0f;
        v->sweep_angle = 0.0f;
    }
    l->shape_vertex_count += 4;
    uint32_t ib = l->shape_index_count;
    uint32_t idx[6] = { base, base + 1, base + 2, base, base + 2, base + 3 };
    memcpy(&l->shape_indices[ib], idx, sizeof(idx));
    l->shape_index_count += 6;
    cmd->index_count += 6;
}

/* Arbitrary flat/Gouraud triangle using the shape pipeline. The shader's SDF
 * is kept strictly inside its solid region with a fixed local/half pair, so
 * only the interpolated vertex color contributes. Used by the circular color
 * wheel, whose wedge fan needs smooth hue/saturation coverage instead of a
 * grid of axis-aligned cells. */
void sp__shape_triangle(SpPainter *p, SpVec2 a, SpColor ca, SpVec2 b, SpColor cb,
                        SpVec2 c, SpColor cc) {
    if (ca.a <= 0.0f && cb.a <= 0.0f && cc.a <= 0.0f) return;
    SpDrawList *l = p->list;
    if (!grow_array((void **)&l->shape_vertices, &l->shape_vertex_capacity,
                    l->shape_vertex_count + 3, sizeof(SpShapeVertex)) ||
        !grow_array((void **)&l->shape_indices, &l->shape_index_capacity,
                    l->shape_index_count + 3, sizeof(uint32_t)))
        return;
    SpDrawCmd *cmd = sp__draw_cmd(l, SP_PIPELINE_SHAPE, p->clip);
    if (!cmd) return;

    SpVec2 pos[3] = { a, b, c };
    SpColor cols[3] = { ca, cb, cc };
    uint32_t base = l->shape_vertex_count;
    for (int i = 0; i < 3; i++) {
        SpShapeVertex *v = &l->shape_vertices[base + (uint32_t)i];
        v->x = pos[i].x;
        v->y = pos[i].y;
        v->lx = 0.0f;
        v->ly = 0.0f;
        v->hx = 1.0f;
        v->hy = 1.0f;
        v->color = sp_color_pack(cols[i]);
        v->color2 = v->color;
        v->border_color = 0;
        v->radius = 0.0f;
        v->softness = 0.0f;
        v->border = 0.0f;
        v->kind = 0.0f;
        v->start_angle = 0.0f;
        v->sweep_angle = 0.0f;
    }
    l->shape_vertex_count += 3;
    uint32_t ib = l->shape_index_count;
    l->shape_indices[ib] = base;
    l->shape_indices[ib + 1] = base + 1;
    l->shape_indices[ib + 2] = base + 2;
    l->shape_index_count += 3;
    cmd->index_count += 3;
}

/* Circular arc band rendered by the shape shader's arc mode. The quad spans
 * the arc's bounding box centered on the circle center; `rect` is normally a
 * square whose half-extent is the outer radius. */
void sp__shape_arc(SpPainter *p, SpRect rect, float start_angle, float sweep_angle,
                   float thickness, SpColor color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || sweep_angle <= 1e-4f ||
        thickness <= 0.0f || color.a <= 0.0f)
        return;
    if (sweep_angle > 2.0f * SP_PI) sweep_angle = 2.0f * SP_PI;
    SpDrawList *l = p->list;
    if (!grow_array((void **)&l->shape_vertices, &l->shape_vertex_capacity,
                    l->shape_vertex_count + 4, sizeof(SpShapeVertex)) ||
        !grow_array((void **)&l->shape_indices, &l->shape_index_capacity,
                    l->shape_index_count + 6, sizeof(uint32_t)))
        return;
    SpDrawCmd *cmd = sp__draw_cmd(l, SP_PIPELINE_SHAPE, p->clip);
    if (!cmd) return;

    float hx = rect.w * 0.5f, hy = rect.h * 0.5f;
    float cx = rect.x + hx, cy = rect.y + hy;
    float outer = sp__min(hx, hy);
    uint32_t packed = sp_color_pack(color);

    float offs[4][2] = { { -hx, -hy }, { hx, -hy }, { hx, hy }, { -hx, hy } };
    uint32_t base = l->shape_vertex_count;
    for (int i = 0; i < 4; i++) {
        SpShapeVertex *v = &l->shape_vertices[base + (uint32_t)i];
        v->x = cx + offs[i][0];
        v->y = cy + offs[i][1];
        v->lx = offs[i][0];
        v->ly = offs[i][1];
        v->hx = outer;
        v->hy = outer;
        v->color = packed;
        v->color2 = packed;
        v->border_color = 0;
        v->radius = 0.0f;
        v->softness = 0.0f;
        v->border = thickness;
        v->kind = 1.0f;
        v->start_angle = start_angle;
        v->sweep_angle = sweep_angle;
    }
    l->shape_vertex_count += 4;
    uint32_t ib = l->shape_index_count;
    uint32_t idx[6] = { base, base + 1, base + 2, base, base + 2, base + 3 };
    memcpy(&l->shape_indices[ib], idx, sizeof(idx));
    l->shape_index_count += 6;
    cmd->index_count += 6;
}

void sp__draw_add_text_quad(SpDrawList *list, SpRect clip, const SpTextVertex verts[4]) {
    if (!grow_array((void **)&list->text_vertices, &list->text_vertex_capacity, list->text_vertex_count + 4, sizeof(SpTextVertex)))
        return;
    if (!grow_array((void **)&list->text_indices, &list->text_index_capacity, list->text_index_count + 6, sizeof(uint32_t)))
        return;
    SpDrawCmd *cmd = sp__draw_cmd(list, SP_PIPELINE_TEXT, clip);
    if (!cmd) return;
    uint32_t base = list->text_vertex_count;
    memcpy(&list->text_vertices[base], verts, 4 * sizeof(SpTextVertex));
    list->text_vertex_count += 4;
    uint32_t idx[6] = { base, base + 1, base + 2, base, base + 2, base + 3 };
    memcpy(&list->text_indices[list->text_index_count], idx, sizeof(idx));
    list->text_index_count += 6;
    cmd->index_count += 6;
}

/* ---- Public painter API -------------------------------------------------- */

void sp_painter_fill(SpPainter *p, SpRect rect, float radius, SpColor fill) {
    if (fill.a <= 0.0f) return;
    sp__shape_quad(p, rect, 1.0f, radius, 0.0f, fill, fill, fill, 0.0f);
}

void sp_painter_fill_gradient(SpPainter *p, SpRect rect, float radius, SpColor top, SpColor bottom) {
    if (top.a <= 0.0f && bottom.a <= 0.0f) return;
    sp__shape_quad(p, rect, 1.0f, radius, 0.0f, top, bottom, top, 0.0f);
}

void sp_painter_outline(SpPainter *p, SpRect rect, float radius, SpColor color, float width) {
    if (color.a <= 0.0f || width <= 0.0f) return;
    SpColor none = { color.r, color.g, color.b, 0.0f };
    sp__shape_quad(p, rect, 1.0f, radius, 0.0f, none, none, color, width);
}

void sp_painter_shadow(SpPainter *p, SpRect rect, float radius, SpColor color, float blur,
                       float offset_x, float offset_y) {
    if (color.a <= 0.0f || rect.w <= 0.0f || rect.h <= 0.0f) return;
    SpRect sr = { rect.x + offset_x, rect.y + offset_y, rect.w, rect.h };
    if (blur <= 0.05f) {
        sp__shape_quad(p, sr, 1.0f, radius, 0.0f, color, color, color, 0.0f);
    } else {
        sp__shape_quad(p, sr, blur + 1.0f, radius, blur, color, color, color, 0.0f);
    }
}

void sp_painter_push_clip(SpPainter *p, SpRect rect) {
    if (p->clip_depth >= SP_MAX_CLIP) return;
    p->clip_stack[p->clip_depth++] = p->clip;
    p->clip = sp_rect_intersect(p->clip, rect);
}

void sp_painter_pop_clip(SpPainter *p) {
    if (p->clip_depth == 0) return;
    p->clip = p->clip_stack[--p->clip_depth];
}
