/* Spruce - layout engine: measure (bottom-up) and arrange (top-down) */
#include "internal.h"

static float resolve_dim(SpDim d, float pref, float avail) {
    switch (d.kind) {
    case SP_DIM_PX: return d.value;
    case SP_DIM_PERCENT:
        if (avail >= SP_INF * 0.5f) return 0.0f;
        return d.value * 0.01f * sp__max(avail, 0.0f);
    case SP_DIM_AUTO:
    default: return pref;
    }
}

static float clamp_size(float v, float min_v, float max_v) {
    if (v < min_v) v = min_v;
    if (v > max_v) v = max_v;
    if (v < 0.0f) v = 0.0f;
    return v;
}

static bool is_container(const SpNode *n) {
    return n->type == SP_NODE_BOX || n->type == SP_NODE_BUTTON ||
           n->type == SP_NODE_CHECKBOX || n->type == SP_NODE_RADIO ||
           n->type == SP_NODE_RADIO_GROUP || n->type == SP_NODE_SEARCH_BAR ||
           n->type == SP_NODE_SCROLL || n->type == SP_NODE_HEADER;
}

/* ---- grid ---------------------------------------------------------------- */

static void measure_node(SpUi *ui, SpNode *n, float avail_w, float avail_h);

static uint32_t grid_span_of(const SpNode *c, uint32_t cols) {
    uint32_t span = c->layout.grid_span ? c->layout.grid_span : 1;
    return span > cols ? cols : span;
}

/* Bottom-up measure for an SP_NODE_GRID: children flow into `columns`
 * equal-width tracks (wrapping after the last column), row heights follow
 * the tallest child in each row. Columns contribute their resolved width
 * split across the cells they span; the sums plus the gaps form the grid's
 * preferred size. */
static void measure_grid(SpUi *ui, SpNode *n, float avail_w, float avail_h,
                         float *out_w, float *out_h) {
    uint32_t cols = n->data.grid.columns > 0 ? n->data.grid.columns : 1;
    float col_gap = n->data.grid.col_gap;
    float row_gap = n->data.grid.row_gap;

    float track_avail = avail_w >= SP_INF * 0.5f
        ? SP_INF
        : sp__max(0.0f, (avail_w - col_gap * (float)(cols - 1)) / (float)cols);

    uint32_t max_rows = n->child_count ? n->child_count : 1;
    float *col_max = (float *)calloc(cols, sizeof(float));
    float *row_max = (float *)calloc(max_rows, sizeof(float));
    if (!col_max || !row_max) {
        free(col_max);
        free(row_max);
        *out_w = 0.0f;
        *out_h = 0.0f;
        return;
    }

    uint32_t col = 0, cur_row = 0;
    for (uint32_t i = 0; i < n->child_count; i++) {
        SpNode *c = n->children[i];
        if (!sp__node_alive(c) || !c->visible) continue;
        uint32_t span = grid_span_of(c, cols);
        if (col + span > cols) {
            col = 0;
            cur_row++;
        }

        float ml = c->layout.margin[0], mt = c->layout.margin[1];
        float mr = c->layout.margin[2], mb = c->layout.margin[3];
        float cell_w = track_avail >= SP_INF * 0.5f
            ? SP_INF
            : track_avail * (float)span + col_gap * (float)(span - 1);
        float ca_w = cell_w >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, cell_w - ml - mr);
        float ca_h = avail_h >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, avail_h - mt - mb);
        measure_node(ui, c, ca_w, ca_h);

        float cw = resolve_dim(c->layout.width, c->pref_w, cell_w);
        float ch = resolve_dim(c->layout.height, c->pref_h, avail_h);
        cw = clamp_size(cw, c->layout.min_w, c->layout.max_w);
        ch = clamp_size(ch, c->layout.min_h, c->layout.max_h);

        float per_col = (cw + ml + mr) / (float)span;
        for (uint32_t s = 0; s < span; s++)
            if (per_col > col_max[col + s]) col_max[col + s] = per_col;
        float need_h = ch + mt + mb;
        if (cur_row < max_rows && need_h > row_max[cur_row]) row_max[cur_row] = need_h;

        col += span;
        if (col >= cols) {
            col = 0;
            cur_row++;
        }
    }

    float w = 0.0f, h = 0.0f;
    for (uint32_t cidx = 0; cidx < cols; cidx++) w += col_max[cidx];
    uint32_t rows = cur_row + (col > 0 ? 1u : 0u);
    for (uint32_t r = 0; r < rows && r < max_rows; r++) h += row_max[r];
    if (cols > 1) w += col_gap * (float)(cols - 1);
    if (rows > 1) h += row_gap * (float)(rows - 1);
    free(col_max);
    free(row_max);
    *out_w = w;
    *out_h = h;
}

/* ---- measure --------------------------------------------------------------- */

static void measure_node(SpUi *ui, SpNode *n, float avail_w, float avail_h) {
    if (!sp__node_alive(n) || !n->visible) {
        n->pref_w = 0.0f;
        n->pref_h = 0.0f;
        n->laid_out = false;
        return;
    }
    SpTheme *th = &ui->theme;
    SpLayoutProps *L = &n->layout;

    float pad_l = L->pad[0] + sp__node_inset_left(n);
    float pad_t = L->pad[1];
    float pad_r = L->pad[2];
    float pad_b = L->pad[3];
    float content_avail_w, content_avail_h;
    if (L->width.kind != SP_DIM_AUTO) {
        float own_w = clamp_size(resolve_dim(L->width, 0.0f, avail_w), L->min_w, L->max_w);
        content_avail_w = sp__max(0.0f, own_w - pad_l - pad_r);
    } else {
        content_avail_w = avail_w >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, avail_w - pad_l - pad_r);
    }
    if (L->height.kind != SP_DIM_AUTO) {
        float own_h = clamp_size(resolve_dim(L->height, 0.0f, avail_h), L->min_h, L->max_h);
        content_avail_h = sp__max(0.0f, own_h - pad_t - pad_b);
    } else {
        content_avail_h = avail_h >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, avail_h - pad_t - pad_b);
    }

    float content_w = 0.0f, content_h = 0.0f;

    if (n->type == SP_NODE_GRID) {
        measure_grid(ui, n, content_avail_w, content_avail_h, &content_w, &content_h);
    } else if (is_container(n)) {
        bool row = L->direction == SP_DIR_ROW;
        float main_total = 0.0f, cross_max = 0.0f;
        uint32_t count = 0;

        for (uint32_t i = 0; i < n->child_count; i++) {
            SpNode *c = n->children[i];
            if (!sp__node_alive(c) || !c->visible) continue;
            float ml = c->layout.margin[0], mt = c->layout.margin[1];
            float mr = c->layout.margin[2], mb = c->layout.margin[3];
            float ca_w = content_avail_w >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, content_avail_w - ml - mr);
            float ca_h = content_avail_h >= SP_INF * 0.5f ? SP_INF : sp__max(0.0f, content_avail_h - mt - mb);
            measure_node(ui, c, ca_w, ca_h);

            float cw = resolve_dim(c->layout.width, c->pref_w, content_avail_w);
            float ch = resolve_dim(c->layout.height, c->pref_h, content_avail_h);
            if (c->layout.basis.kind != SP_DIM_AUTO) {
                /* flex-basis replaces the main-axis contribution */
                float b = resolve_dim(c->layout.basis, row ? c->pref_w : c->pref_h,
                                      row ? content_avail_w : content_avail_h);
                if (row) cw = b; else ch = b;
            }
            cw = clamp_size(cw, c->layout.min_w, c->layout.max_w);
            ch = clamp_size(ch, c->layout.min_h, c->layout.max_h);

            float main_c = (row ? cw : ch) + (row ? ml + mr : mt + mb);
            float cross_c = (row ? ch : cw) + (row ? mt + mb : ml + mr);
            main_total += main_c;
            if (cross_c > cross_max) cross_max = cross_c;
            count++;
        }
        if (count > 1) main_total += L->gap * (float)(count - 1);
        content_w = row ? main_total : cross_max;
        content_h = row ? cross_max : main_total;
        if (n->type == SP_NODE_HEADER) {
            /* a bar never shrinks below the theme's header height, even when
             * empty; the width comes from its 100% width override */
            float hh = sp__header_height(th);
            if (content_h < hh) content_h = hh;
        }
    } else {
        switch (n->type) {
        case SP_NODE_LABEL: {
            SpFont *font = sp__node_font(n);
            const char *text = n->data.label.text ? n->data.label.text : "";
            float wrap_w = 0.0f;
            if (n->data.label.wrap && content_avail_w < SP_INF * 0.5f)
                wrap_w = content_avail_w;
            float tw = 0.0f, tht = 0.0f;
            sp__text_measure_block(font, text, wrap_w, n->data.label.wrap && wrap_w > 0.5f, &tw, &tht);
            content_w = tw;
            content_h = tht;
            break;
        }
        case SP_NODE_SLIDER:
            content_w = 180.0f;
            content_h = 18.0f;
            break;
        case SP_NODE_TEXT_INPUT: {
            SpFont *font = sp__node_font(n);
            content_w = 180.0f;
            content_h = font ? sp__font_line_height(font) : 18.0f;
            break;
        }
        case SP_NODE_PROGRESS:
            content_w = 180.0f;
            content_h = 8.0f;
            break;
        case SP_NODE_COLOR_PICKER:
            content_w = 180.0f;
            content_h = 180.0f;
            break;
        case SP_NODE_SWITCH:
            content_w = 44.0f;
            content_h = 24.0f;
            break;
        case SP_NODE_SPINNER:
            content_w = 24.0f;
            content_h = 24.0f;
            break;
        default:
            break;
        }
    }

    float pref_w = content_w + pad_l + pad_r;
    float pref_h = content_h + pad_t + pad_b;
    switch (n->type) {
    case SP_NODE_BUTTON:
    case SP_NODE_CHECKBOX:
    case SP_NODE_RADIO:
    case SP_NODE_SEARCH_BAR:
    case SP_NODE_SLIDER:
    case SP_NODE_TEXT_INPUT:
        if (pref_h < th->control_height) pref_h = th->control_height;
        break;
    default:
        break;
    }

    pref_w = resolve_dim(L->width, pref_w, avail_w);
    pref_h = resolve_dim(L->height, pref_h, avail_h);
    pref_w = clamp_size(pref_w, L->min_w, L->max_w);
    pref_h = clamp_size(pref_h, L->min_h, L->max_h);

    n->pref_w = pref_w;
    n->pref_h = pref_h;
    n->laid_out = true;
}

/* ---- arrange ---------------------------------------------------------------- */

static void arrange_node(SpUi *ui, SpNode *n, float x, float y, float w, float h);

typedef struct ArrangeItem {
    SpNode *c;
    float w, h;
    float ml, mt, mr, mb;
} ArrangeItem;

static void arrange_container(SpUi *ui, SpNode *n, SpRect content) {
    SpLayoutProps *L = &n->layout;
    bool row = L->direction == SP_DIR_ROW;
    float main_size = row ? content.w : content.h;
    float cross_size = row ? content.h : content.w;

    uint32_t cap = 0;
    for (uint32_t i = 0; i < n->child_count; i++)
        if (sp__node_alive(n->children[i]) && n->children[i]->visible) cap++;
    if (cap == 0) return;
    ArrangeItem *items = (ArrangeItem *)malloc((size_t)cap * sizeof(ArrangeItem));
    if (!items) return;

    uint32_t count = 0;
    float total_grow = 0.0f;
    float used_main = 0.0f;
    for (uint32_t i = 0; i < n->child_count; i++) {
        SpNode *c = n->children[i];
        if (!sp__node_alive(c) || !c->visible) continue;
        ArrangeItem *it = &items[count++];
        it->c = c;
        it->ml = c->layout.margin[0]; it->mt = c->layout.margin[1];
        it->mr = c->layout.margin[2]; it->mb = c->layout.margin[3];

        float base_w = resolve_dim(c->layout.width, c->pref_w, content.w);
        float base_h = resolve_dim(c->layout.height, c->pref_h, content.h);
        if (c->layout.basis.kind != SP_DIM_AUTO) {
            /* flex-basis replaces the main-axis base size before grow */
            float b = resolve_dim(c->layout.basis, row ? c->pref_w : c->pref_h,
                                  row ? content.w : content.h);
            if (row) base_w = b; else base_h = b;
        }
        if (row) {
            if (base_h == c->pref_h && c->layout.height.kind == SP_DIM_AUTO && L->align == SP_ALIGN_STRETCH)
                base_h = content.h - it->mt - it->mb;
        } else {
            if (base_w == c->pref_w && c->layout.width.kind == SP_DIM_AUTO && L->align == SP_ALIGN_STRETCH)
                base_w = content.w - it->ml - it->mr;
        }
        it->w = clamp_size(base_w, c->layout.min_w, c->layout.max_w);
        it->h = clamp_size(base_h, c->layout.min_h, c->layout.max_h);
        float main_c = row ? it->w : it->h;
        used_main += main_c + (row ? it->ml + it->mr : it->mt + it->mb);
        if (c->layout.grow > 0.0f) total_grow += c->layout.grow;
    }
    if (count > 1) used_main += L->gap * (float)(count - 1);

    float free_main = main_size - used_main;
    if (free_main > 0.0f && total_grow > 0.0f) {
        for (uint32_t i = 0; i < count; i++) {
            SpNode *c = items[i].c;
            if (c->layout.grow <= 0.0f) continue;
            float add = free_main * (c->layout.grow / total_grow);
            if (row) items[i].w = clamp_size(items[i].w + add, c->layout.min_w, c->layout.max_w);
            else items[i].h = clamp_size(items[i].h + add, c->layout.min_h, c->layout.max_h);
        }
        free_main = 0.0f;
    }

    float offset = 0.0f, extra = 0.0f;
    switch (L->justify) {
    case SP_JUSTIFY_CENTER: offset = free_main * 0.5f; break;
    case SP_JUSTIFY_END: offset = free_main; break;
    case SP_JUSTIFY_SPACE_BETWEEN:
        if (count > 1 && free_main > 0.0f) extra = free_main / (float)(count - 1);
        break;
    case SP_JUSTIFY_START:
    default: break;
    }

    float cursor = offset;
    for (uint32_t i = 0; i < count; i++) {
        ArrangeItem *it = &items[i];
        SpNode *c = it->c;
        float m_start = row ? it->ml : it->mt;
        float m_end = row ? it->mr : it->mb;
        float main_len = row ? it->w : it->h;
        float cross_len = row ? it->h : it->w;
        float c_start = row ? it->mt : it->ml;
        float c_end = row ? it->mb : it->mr;

        float main_pos = cursor + m_start;
        float cross_pos = 0.0f;
        switch (L->align) {
        case SP_ALIGN_CENTER: cross_pos = (cross_size - cross_len) * 0.5f; break;
        case SP_ALIGN_END: cross_pos = cross_size - c_end - cross_len; break;
        case SP_ALIGN_START:
        case SP_ALIGN_STRETCH:
        default: cross_pos = c_start; break;
        }

        if (row)
            arrange_node(ui, c, content.x + main_pos, content.y + cross_pos, it->w, it->h);
        else
            arrange_node(ui, c, content.x + cross_pos, content.y + main_pos, it->w, it->h);

        cursor += m_start + main_len + m_end + L->gap + extra;
    }
    free(items);
}

static void arrange_grid(SpUi *ui, SpNode *n, SpRect content) {
    SpLayoutProps *L = &n->layout;
    uint32_t cols = n->data.grid.columns > 0 ? n->data.grid.columns : 1;
    float col_gap = n->data.grid.col_gap;
    float row_gap = n->data.grid.row_gap;

    uint32_t cap = 0;
    for (uint32_t i = 0; i < n->child_count; i++)
        if (sp__node_alive(n->children[i]) && n->children[i]->visible) cap++;
    if (cap == 0) return;

    typedef struct GridCell {
        SpNode *c;
        uint32_t col, row, span;
    } GridCell;
    GridCell *cells = (GridCell *)malloc((size_t)cap * sizeof(GridCell));
    float *row_h = (float *)calloc(cap, sizeof(float));
    float *row_grow = (float *)calloc(cap, sizeof(float));
    if (!cells || !row_h || !row_grow) {
        free(cells);
        free(row_h);
        free(row_grow);
        return;
    }

    /* equal tracks: every column gets the same share of the content width */
    float track_w = sp__max(0.0f, (content.w - col_gap * (float)(cols - 1)) / (float)cols);

    uint32_t count = 0, col = 0, cur_row = 0;
    for (uint32_t i = 0; i < n->child_count; i++) {
        SpNode *c = n->children[i];
        if (!sp__node_alive(c) || !c->visible) continue;
        uint32_t span = grid_span_of(c, cols);
        if (col + span > cols) {
            col = 0;
            cur_row++;
        }
        cells[count].c = c;
        cells[count].col = col;
        cells[count].row = cur_row;
        cells[count].span = span;
        count++;

        float mt = c->layout.margin[1], mb = c->layout.margin[3];
        float need = c->pref_h + mt + mb;
        if (cur_row < cap && need > row_h[cur_row]) row_h[cur_row] = need;
        if (cur_row < cap && c->layout.grow > row_grow[cur_row]) row_grow[cur_row] = c->layout.grow;

        col += span;
        if (col >= cols) {
            col = 0;
            cur_row++;
        }
    }
    uint32_t rows = cur_row + (col > 0 ? 1u : 0u);
    if (rows > cap) rows = cap;

    float total_h = 0.0f, total_grow = 0.0f;
    for (uint32_t r = 0; r < rows; r++) {
        total_h += row_h[r];
        total_grow += row_grow[r];
    }
    if (rows > 1) total_h += row_gap * (float)(rows - 1);

    /* rows with growing children share the extra height; what remains is
     * positioned by the grid's justify (its main axis stacks the rows) */
    float free_h = content.h - total_h;
    if (free_h > 0.0f && total_grow > 0.0f) {
        for (uint32_t r = 0; r < rows; r++) {
            if (row_grow[r] <= 0.0f) continue;
            row_h[r] += free_h * (row_grow[r] / total_grow);
        }
        free_h = 0.0f;
    }

    float offset = 0.0f, extra = 0.0f;
    switch (L->justify) {
    case SP_JUSTIFY_CENTER: offset = free_h * 0.5f; break;
    case SP_JUSTIFY_END: offset = free_h; break;
    case SP_JUSTIFY_SPACE_BETWEEN:
        if (rows > 1 && free_h > 0.0f) extra = free_h / (float)(rows - 1);
        break;
    case SP_JUSTIFY_START:
    default: break;
    }

    float y = content.y + offset;
    for (uint32_t r = 0; r < rows; r++) {
        float cell_y = y;
        float cell_h = row_h[r];
        for (uint32_t i = 0; i < count; i++) {
            if (cells[i].row != r) continue;
            SpNode *c = cells[i].c;
            float ml = c->layout.margin[0], mt = c->layout.margin[1];
            float mr = c->layout.margin[2], mb = c->layout.margin[3];
            float cell_x = content.x + (float)cells[i].col * (track_w + col_gap);
            float cell_w = (float)cells[i].span * track_w + (float)(cells[i].span - 1) * col_gap;

            float w, h, x, cy;
            if (c->layout.width.kind != SP_DIM_AUTO) {
                /* explicit width: placed inside the cell per align */
                w = clamp_size(resolve_dim(c->layout.width, c->pref_w, content.w),
                               c->layout.min_w, c->layout.max_w);
                float span_avail = sp__max(0.0f, cell_w - ml - mr);
                switch (L->align) {
                case SP_ALIGN_CENTER: x = cell_x + ml + (span_avail - w) * 0.5f; break;
                case SP_ALIGN_END: x = cell_x + cell_w - mr - w; break;
                case SP_ALIGN_START:
                case SP_ALIGN_STRETCH:
                default: x = cell_x + ml; break;
                }
            } else {
                w = clamp_size(cell_w - ml - mr, c->layout.min_w, c->layout.max_w);
                x = cell_x + ml;
            }
            if (c->layout.height.kind != SP_DIM_AUTO) {
                h = clamp_size(resolve_dim(c->layout.height, c->pref_h, content.h),
                               c->layout.min_h, c->layout.max_h);
                float span_avail = sp__max(0.0f, cell_h - mt - mb);
                switch (L->justify) {
                case SP_JUSTIFY_CENTER: cy = cell_y + mt + (span_avail - h) * 0.5f; break;
                case SP_JUSTIFY_END: cy = cell_y + cell_h - mb - h; break;
                default: cy = cell_y + mt; break;
                }
            } else {
                h = clamp_size(cell_h - mt - mb, c->layout.min_h, c->layout.max_h);
                cy = cell_y + mt;
            }
            arrange_node(ui, c, x, cy, w, h);
        }
        y += cell_h + row_gap + extra;
    }
    free(cells);
    free(row_h);
    free(row_grow);
}

static void arrange_scroll(SpUi *ui, SpNode *n, SpRect content) {
    SpLayoutProps *L = &n->layout;
    bool row = L->direction == SP_DIR_ROW;

    /* pass 1: resolve child sizes (grow ignored on the scrolling axis) */
    uint32_t cap = 0;
    for (uint32_t i = 0; i < n->child_count; i++)
        if (sp__node_alive(n->children[i]) && n->children[i]->visible) cap++;
    ArrangeItem *items = cap ? (ArrangeItem *)malloc((size_t)cap * sizeof(ArrangeItem)) : NULL;
    uint32_t count = 0;
    float content_main = 0.0f, content_cross = 0.0f;
    if (items) {
        for (uint32_t i = 0; i < n->child_count; i++) {
            SpNode *c = n->children[i];
            if (!sp__node_alive(c) || !c->visible) continue;
            ArrangeItem *it = &items[count++];
            it->c = c;
            it->ml = c->layout.margin[0]; it->mt = c->layout.margin[1];
            it->mr = c->layout.margin[2]; it->mb = c->layout.margin[3];

            float base_w = resolve_dim(c->layout.width, c->pref_w, content.w);
            float base_h = resolve_dim(c->layout.height, c->pref_h, content.h);
            /* cross axis follows align-items */
            if (row) {
                if (c->layout.height.kind == SP_DIM_AUTO && L->align == SP_ALIGN_STRETCH)
                    base_h = content.h - it->mt - it->mb;
            } else {
                if (c->layout.width.kind == SP_DIM_AUTO && L->align == SP_ALIGN_STRETCH)
                    base_w = content.w - it->ml - it->mr;
            }
            it->w = clamp_size(base_w, c->layout.min_w, c->layout.max_w);
            it->h = clamp_size(base_h, c->layout.min_h, c->layout.max_h);

            float main_c = (row ? it->w : it->h) + (row ? it->ml + it->mr : it->mt + it->mb);
            float cross_c = (row ? it->h : it->w) + (row ? it->mt + it->mb : it->ml + it->mr);
            content_main += main_c;
            if (cross_c > content_cross) content_cross = cross_c;
        }
        if (count > 1) content_main += L->gap * (float)(count - 1);
    }

    float content_w = row ? content_main : content_cross;
    float content_h = row ? content_cross : content_main;
    float view_w = content.w, view_h = content.h;

    float max_x = sp__max(0.0f, content_w - view_w);
    float max_y = sp__max(0.0f, content_h - view_h);

    /* ease scrolling offsets toward the target */
    float tx = sp__clamp(n->data.scroll.target_x, 0.0f, max_x);
    float ty = sp__clamp(n->data.scroll.target_y, 0.0f, max_y);
    n->data.scroll.target_x = tx;
    n->data.scroll.target_y = ty;

    float dx = tx - n->data.scroll.offset_x;
    float dy = ty - n->data.scroll.offset_y;
    if (fabsf(dx) < 0.25f) n->data.scroll.offset_x = tx;
    else {
        float k = ui->dt > 0.0f ? 1.0f - expf(-ui->dt / 0.06f) : 0.0f;
        n->data.scroll.offset_x += dx * k;
        if (k < 1.0f) ui->animating = true;
    }
    if (fabsf(dy) < 0.25f) n->data.scroll.offset_y = ty;
    else {
        float k = ui->dt > 0.0f ? 1.0f - expf(-ui->dt / 0.06f) : 0.0f;
        n->data.scroll.offset_y += dy * k;
        if (k < 1.0f) ui->animating = true;
    }
    n->data.scroll.offset_x = sp__clamp(n->data.scroll.offset_x, 0.0f, max_x);
    n->data.scroll.offset_y = sp__clamp(n->data.scroll.offset_y, 0.0f, max_y);
    n->data.scroll.content_w = content_w;
    n->data.scroll.content_h = content_h;
    n->data.scroll.view_w = view_w;
    n->data.scroll.view_h = view_h;

    /* pass 2: position children */
    if (items) {
        float ox = n->data.scroll.offset_x;
        float oy = n->data.scroll.offset_y;
        float main_view = row ? view_w : view_h;
        float free_main = main_view - content_main;
        float offset = 0.0f, extra = 0.0f;
        switch (L->justify) {
        case SP_JUSTIFY_CENTER: offset = free_main * 0.5f; break;
        case SP_JUSTIFY_END: offset = free_main; break;
        case SP_JUSTIFY_SPACE_BETWEEN:
            if (count > 1 && free_main > 0.0f) extra = free_main / (float)(count - 1);
            break;
        default: break;
        }
        float cursor = offset;
        for (uint32_t i = 0; i < count; i++) {
            ArrangeItem *it = &items[i];
            float m_start = row ? it->ml : it->mt;
            float m_end = row ? it->mr : it->mb;
            float main_len = row ? it->w : it->h;
            float cross_len = row ? it->h : it->w;
            float c_start = row ? it->mt : it->ml;
            float c_end = row ? it->mb : it->mr;

            float main_pos = cursor + m_start;
            float cross_pos = c_start;
            if (L->align == SP_ALIGN_CENTER) cross_pos = (content_cross - cross_len) * 0.5f;
            else if (L->align == SP_ALIGN_END) cross_pos = content_cross - c_end - cross_len;

            if (row)
                arrange_node(ui, it->c, content.x - ox + main_pos, content.y - oy + cross_pos, it->w, it->h);
            else
                arrange_node(ui, it->c, content.x - ox + cross_pos, content.y - oy + main_pos, it->w, it->h);
            cursor += m_start + main_len + m_end + L->gap + extra;
        }
        free(items);
    }
}

static void arrange_node(SpUi *ui, SpNode *n, float x, float y, float w, float h) {
    if (!sp__node_alive(n) || !n->visible) {
        n->rect = sp_rect(x, y, 0.0f, 0.0f);
        n->laid_out = false;
        return;
    }
    if (w < 0.0f) w = 0.0f;
    if (h < 0.0f) h = 0.0f;
    n->rect = sp_rect(x, y, w, h);

    if (n->type == SP_NODE_SCROLL) {
        arrange_scroll(ui, n, sp__node_content_rect(n));
    } else if (n->type == SP_NODE_GRID) {
        arrange_grid(ui, n, sp__node_content_rect(n));
    } else if (is_container(n)) {
        arrange_container(ui, n, sp__node_content_rect(n));
    }
}

void sp__layout_run(SpUi *ui, float width, float height) {
    if (!ui->root) return;
    measure_node(ui, ui->root, width, height);
    arrange_node(ui, ui->root, 0.0f, 0.0f, width, height);
}
