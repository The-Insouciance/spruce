/* Spruce - retained node tree: allocation, destruction, generic node API */
#include "internal.h"

/* ---- allocation ----------------------------------------------------------- */

SpNode *sp__node_alloc(SpUi *ui, SpNodeType type, SpNode *parent) {
    SpNode *n = (SpNode *)calloc(1, sizeof(SpNode));
    if (!n) return NULL;
    n->type = type;
    n->ui = ui;
    n->uid = ++ui->next_uid;
    n->visible = true;
    n->enabled = true;
    n->mouse_filter = SP_MOUSE_PASS;
    n->focus_on_click = true;
    n->cursor = SP_CURSOR_DEFAULT;

    n->layout.width = sp_auto();
    n->layout.height = sp_auto();
    n->layout.basis = sp_auto();
    n->layout.grid_span = 1;
    n->layout.min_w = 0.0f;
    n->layout.min_h = 0.0f;
    n->layout.max_w = SP_INF;
    n->layout.max_h = SP_INF;
    n->layout.direction = SP_DIR_COLUMN;
    n->layout.align = SP_ALIGN_START;
    n->layout.justify = SP_JUSTIFY_START;

    if (parent) {
        if (parent->child_count == parent->child_cap) {
            uint32_t nc = parent->child_cap ? parent->child_cap * 2 : 4;
            SpNode **nch = (SpNode **)realloc(parent->children, (size_t)nc * sizeof(SpNode *));
            if (!nch) {
                free(n);
                return NULL;
            }
            parent->children = nch;
            parent->child_cap = nc;
        }
        n->parent = parent;
        parent->children[parent->child_count++] = n;
        if (ui->in_frame) ui->tree_dirty = true;
    }
    if (ui) ui->needs_redraw = true;
    return n;
}

void sp__node_mark_dirty(SpUi *ui) {
    if (!ui) return;
    ui->needs_redraw = true;
    if (ui->in_frame) ui->tree_dirty = true;
}

bool sp__node_alive(const SpNode *node) {
    if (!node) return false;
    for (const SpNode *n = node; n; n = n->parent)
        if (n->flags & SP_FLAG_DEAD) return false;
    return true;
}

bool sp__node_effective_enabled(const SpNode *node) {
    for (const SpNode *n = node; n; n = n->parent)
        if (!n->enabled) return false;
    return true;
}

float sp__node_inset_left(const SpNode *node) {
    if (node->type == SP_NODE_CHECKBOX) return SP_CHECKBOX_BOX + SP_CHECKBOX_GAP;
    if (node->type == SP_NODE_RADIO) return SP_RADIO_SIZE + SP_RADIO_GAP;
    return 0.0f;
}

SpRect sp__node_content_rect(const SpNode *node) {
    SpRect r = node->rect;
    float l = node->layout.pad[0] + sp__node_inset_left(node);
    float t = node->layout.pad[1];
    float rr = node->layout.pad[2];
    float b = node->layout.pad[3];
    SpRect c = { r.x + l, r.y + t, r.w - l - rr, r.y + r.h - t - b - r.y };
    if (c.w < 0.0f) c.w = 0.0f;
    if (c.h < 0.0f) c.h = 0.0f;
    return c;
}

/* ---- destruction ---------------------------------------------------------- */

void sp__node_unlink(SpNode *node) {
    SpNode *p = node->parent;
    if (!p) return;
    for (uint32_t i = 0; i < p->child_count; i++) {
        if (p->children[i] == node) {
            memmove(&p->children[i], &p->children[i + 1],
                    (size_t)(p->child_count - i - 1) * sizeof(SpNode *));
            p->child_count--;
            break;
        }
    }
    node->parent = NULL;
}

static void node_free_payload(SpNode *n) {
    switch (n->type) {
    case SP_NODE_LABEL:
        free(n->data.label.text);
        break;
    case SP_NODE_TEXT_INPUT:
        free(n->data.input.text);
        free(n->data.input.placeholder);
        break;
    default:
        break;
    }
    free(n->name);
    free(n->children);
    n->name = NULL;
    n->children = NULL;
}

static void clear_ui_refs(SpUi *ui, SpNode *node) {
    if (!ui) return;
    if (ui->hovered == node) ui->hovered = NULL;
    if (ui->captured == node) ui->captured = NULL;
    if (ui->focus == node) {
        ui->focus = NULL;
        node->focused = false;
    }
    if (ui->has_pending_focus && ui->pending_focus == node) {
        ui->has_pending_focus = false;
        ui->pending_focus = NULL;
    }
}

void sp__node_destroy_tree(SpNode *node) {
    if (!node) return;
    SpUi *ui = node->ui;
    node->flags |= SP_FLAG_DEAD;
    clear_ui_refs(ui, node);

    while (node->child_count > 0) {
        SpNode *c = node->children[node->child_count - 1];
        node->child_count--;
        c->parent = NULL;
        sp__node_destroy_tree(c);
    }

    if (node->signals && node->signals->count > 0) {
        SpSignalData d;
        memset(&d, 0, sizeof(d));
        d.ptr = node;
        sp__signal_emit(node, SP_SIGNAL_DESTROYED, d);
    }
    sp__signal_node_destroy(node);
    node_free_payload(node);
    free(node);
}

static void add_zombie(SpUi *ui, SpNode *node) {
    if (ui->zombie_count == ui->zombie_cap) {
        uint32_t nc = ui->zombie_cap ? ui->zombie_cap * 2 : 8;
        SpNode **nz = (SpNode **)realloc(ui->zombies, (size_t)nc * sizeof(SpNode *));
        if (!nz) return;
        ui->zombies = nz;
        ui->zombie_cap = nc;
    }
    ui->zombies[ui->zombie_count++] = node;
}

/* Free all nodes scheduled for deferred destruction. Loops because
 * "destroyed" handlers may schedule more destroys. */
void sp__process_zombies(SpUi *ui) {
    while (ui->zombie_count > 0) {
        uint32_t count = ui->zombie_count;
        SpNode **roots = (SpNode **)malloc((size_t)count * sizeof(SpNode *));
        if (!roots) return;
        uint32_t rc = 0;
        for (uint32_t i = 0; i < count; i++) {
            SpNode *z = ui->zombies[i];
            bool has_dead_ancestor = false;
            for (SpNode *a = z->parent; a; a = a->parent) {
                if (a->flags & SP_FLAG_DEAD) {
                    has_dead_ancestor = true;
                    break;
                }
            }
            if (!has_dead_ancestor) roots[rc++] = z;
        }
        ui->zombie_count = 0;
        for (uint32_t i = 0; i < rc; i++) {
            SpNode *r = roots[i];
            if (r->parent) sp__node_unlink(r);
            sp__node_destroy_tree(r);
        }
        free(roots);
    }
}

/* Operations that emit signals and then reuse node pointers need the same
 * lifetime protection as a frame. Only the outermost operation drains. */
bool sp__begin_deferred_destroy(SpUi *ui) {
    if (ui->in_frame || ui->defer_destruction) return false;
    ui->defer_destruction = true;
    return true;
}

void sp__end_deferred_destroy(SpUi *ui) {
    sp__process_zombies(ui);
    ui->defer_destruction = false;
}

void sp_node_destroy(SpNode *node) {
    if (!node) return;
    SpUi *ui = node->ui;
    if (!ui) return;
    if (node == ui->root) {
        SP_ERROR("cannot destroy the UI root node");
        return;
    }
    if (node->flags & SP_FLAG_DEAD) return;

    ui->needs_redraw = true;
    if (ui->in_frame || ui->defer_destruction) {
        node->flags |= SP_FLAG_DEAD;
        clear_ui_refs(ui, node);
        add_zombie(ui, node);
        ui->tree_dirty = true;
    } else {
        if (node->parent) sp__node_unlink(node);
        sp__node_destroy_tree(node);
        ui->tree_dirty = true;
    }
}

/* ---- tree queries --------------------------------------------------------- */

SpNode *sp_node_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_BOX, parent);
    if (!n) return NULL;
    sp__finalize_type_defaults(n);
    return n;
}

SpNode *sp_node_get_parent(const SpNode *node) { return node ? node->parent : NULL; }
SpUi *sp_node_get_ui(const SpNode *node) { return node ? node->ui : NULL; }
SpNodeType sp_node_get_type(const SpNode *node) { return node ? node->type : SP_NODE_BOX; }
uint32_t sp_node_get_child_count(const SpNode *node) { return node ? node->child_count : 0; }
SpNode *sp_node_get_child(const SpNode *node, uint32_t index) {
    if (!node || index >= node->child_count) return NULL;
    return node->children[index];
}

void sp_node_set_name(SpNode *node, const char *name) {
    if (!node) return;
    free(node->name);
    node->name = sp__strdup(name ? name : "");
}
const char *sp_node_get_name(const SpNode *node) { return (node && node->name) ? node->name : ""; }
void sp_node_set_userdata(SpNode *node, void *ud) { if (node) node->userdata = ud; }
void *sp_node_get_userdata(const SpNode *node) { return node ? node->userdata : NULL; }

/* ---- flags ---------------------------------------------------------------- */

void sp_node_set_visible(SpNode *node, bool visible) {
    if (!node || node->visible == visible) return;
    node->visible = visible;
    sp__node_mark_dirty(node->ui);
}
bool sp_node_is_visible(const SpNode *node) { return node ? node->visible : false; }

void sp_node_set_enabled(SpNode *node, bool enabled) {
    if (!node || node->enabled == enabled) return;
    node->enabled = enabled;
    sp__node_mark_dirty(node->ui);
}
bool sp_node_is_enabled(const SpNode *node) {
    return node ? sp__node_effective_enabled(node) : false;
}

void sp_node_set_mouse_filter(SpNode *node, SpMouseFilter filter) {
    if (!node) return;
    node->mouse_filter = filter;
    node->mouse_filter_set = true;
    sp_ui_request_redraw(node->ui);
}
SpMouseFilter sp_node_get_mouse_filter(const SpNode *node) {
    return node ? node->mouse_filter : SP_MOUSE_PASS;
}

static void ensure_default_mouse_filter(SpNode *node) {
    if (node->mouse_filter_set) return;
    switch (node->type) {
    case SP_NODE_BOX:
    case SP_NODE_GRID:
    case SP_NODE_LABEL:
    case SP_NODE_PROGRESS:
    case SP_NODE_RADIO_GROUP:
        node->mouse_filter = SP_MOUSE_PASS;
        break;
    case SP_NODE_SPINNER:
        node->mouse_filter = SP_MOUSE_IGNORE;
        break;
    default:
        node->mouse_filter = SP_MOUSE_STOP;
        break;
    }
}

void sp_node_set_focusable(SpNode *node, bool focusable) {
    if (!node) return;
    node->focusable = focusable;
    node->focusable_set = true;
    sp_ui_request_redraw(node->ui);
    if (!focusable && node->ui && node->ui->focus == node)
        sp__ui_request_focus(node->ui, NULL);
}
bool sp_node_is_focusable(const SpNode *node) { return node ? node->focusable : false; }

void sp_node_set_focus_on_click(SpNode *node, bool focus_on_click) {
    if (!node || node->focus_on_click == focus_on_click) return;
    node->focus_on_click = focus_on_click;
    sp_ui_request_redraw(node->ui);
}
bool sp_node_get_focus_on_click(const SpNode *node) {
    return node ? node->focus_on_click : true;
}

void sp_node_set_cursor(SpNode *node, SpCursor cursor) {
    if (!node) return;
    node->cursor = cursor;
    sp_ui_request_redraw(node->ui);
}
SpCursor sp_node_get_cursor(const SpNode *node) { return node ? node->cursor : SP_CURSOR_DEFAULT; }
void sp_node_set_paint(SpNode *node, SpPaintFn fn, void *userdata) {
    if (!node) return;
    node->paint_fn = fn;
    node->paint_ud = userdata;
    sp_ui_request_redraw(node->ui);
}

/* ---- state queries -------------------------------------------------------- */

SpRect sp_node_get_rect(const SpNode *node) {
    return node ? node->rect : sp_rect(0, 0, 0, 0);
}
SpVec2 sp_node_get_size(const SpNode *node) {
    return node ? sp_vec2(node->rect.w, node->rect.h) : sp_vec2(0, 0);
}
bool sp_node_is_hovered(const SpNode *node) { return node && node->hovered; }
bool sp_node_is_active(const SpNode *node) { return node && node->active; }
bool sp_node_has_focus(const SpNode *node) { return node && node->focused; }
SpNode *sp_node_get_focus(const SpUi *ui) { return ui ? ui->focus : NULL; }
SpNode *sp_node_get_hovered(const SpUi *ui) { return ui ? ui->hovered : NULL; }
void sp_node_grab_focus(SpNode *node) {
    if (!node) return;
    sp__ui_request_focus(node->ui, node);
}
void sp_node_release_focus(SpNode *node) {
    if (!node) return;
    if (node->ui && node->ui->focus == node) sp__ui_request_focus(node->ui, NULL);
}

/* ---- layout setters ------------------------------------------------------- */

void sp_node_set_direction(SpNode *node, SpDirection dir) { if (node) { node->layout.direction = dir; sp__node_mark_dirty(node->ui); } }
void sp_node_set_align(SpNode *node, SpAlign align) { if (node) { node->layout.align = align; sp__node_mark_dirty(node->ui); } }
void sp_node_set_justify(SpNode *node, SpJustify justify) { if (node) { node->layout.justify = justify; sp__node_mark_dirty(node->ui); } }
void sp_node_set_gap(SpNode *node, float gap) { if (node) { node->layout.gap = gap; sp__node_mark_dirty(node->ui); } }

void sp_node_set_padding(SpNode *node, float l, float t, float r, float b) {
    if (!node) return;
    node->layout.pad[0] = l; node->layout.pad[1] = t; node->layout.pad[2] = r; node->layout.pad[3] = b;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_padding_all(SpNode *node, float padding) {
    sp_node_set_padding(node, padding, padding, padding, padding);
}
void sp_node_set_margin(SpNode *node, float l, float t, float r, float b) {
    if (!node) return;
    node->layout.margin[0] = l; node->layout.margin[1] = t; node->layout.margin[2] = r; node->layout.margin[3] = b;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_margin_all(SpNode *node, float margin) {
    sp_node_set_margin(node, margin, margin, margin, margin);
}
void sp_node_set_size(SpNode *node, SpDim width, SpDim height) {
    if (!node) return;
    node->layout.width = width;
    node->layout.height = height;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_width(SpNode *node, SpDim width) {
    if (!node) return;
    node->layout.width = width;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_height(SpNode *node, SpDim height) {
    if (!node) return;
    node->layout.height = height;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_min_size(SpNode *node, float min_w, float min_h) {
    if (!node) return;
    node->layout.min_w = min_w;
    node->layout.min_h = min_h;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_max_size(SpNode *node, float max_w, float max_h) {
    if (!node) return;
    node->layout.max_w = max_w;
    node->layout.max_h = max_h;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_grow(SpNode *node, float grow) {
    if (!node) return;
    node->layout.grow = grow;
    sp__node_mark_dirty(node->ui);
}
void sp_node_set_basis(SpNode *node, SpDim basis) {
    if (!node) return;
    node->layout.basis = basis;
    sp__node_mark_dirty(node->ui);
}
SpDim sp_node_get_basis(const SpNode *node) {
    return node ? node->layout.basis : sp_auto();
}
void sp_node_set_grid_span(SpNode *node, uint32_t span) {
    if (!node) return;
    node->layout.grid_span = span < 1 ? 1 : span;
    sp__node_mark_dirty(node->ui);
}
uint32_t sp_node_get_grid_span(const SpNode *node) {
    return node ? node->layout.grid_span : 1;
}
void sp_node_set_clip(SpNode *node, bool clip) {
    if (!node) return;
    node->layout.clip = clip;
    sp__node_mark_dirty(node->ui);
}

/* ---- visual style overrides ----------------------------------------------- */

void sp_node_set_background(SpNode *node, SpColor color) {
    if (!node) return;
    node->style.flags &= ~SP_STYLE_BG_GRADIENT;
    node->style.flags |= SP_STYLE_BG;
    node->style.bg_top = color;
    node->style.bg_bottom = color;
    sp_ui_request_redraw(node->ui);
}
void sp_node_set_background_gradient(SpNode *node, SpColor top, SpColor bottom) {
    if (!node) return;
    node->style.flags |= SP_STYLE_BG | SP_STYLE_BG_GRADIENT;
    node->style.bg_top = top;
    node->style.bg_bottom = bottom;
    sp_ui_request_redraw(node->ui);
}
void sp_node_clear_background(SpNode *node) {
    if (!node) return;
    node->style.flags &= ~(SP_STYLE_BG | SP_STYLE_BG_GRADIENT);
    sp_ui_request_redraw(node->ui);
}
void sp_node_set_border(SpNode *node, SpColor color, float width) {
    if (!node) return;
    node->style.flags |= SP_STYLE_BORDER;
    node->style.border_color = color;
    node->style.border_width = width;
    sp_ui_request_redraw(node->ui);
}
void sp_node_clear_border(SpNode *node) {
    if (!node) return;
    node->style.flags &= ~SP_STYLE_BORDER;
    sp_ui_request_redraw(node->ui);
}
void sp_node_set_radius(SpNode *node, float radius) {
    if (!node) return;
    node->style.flags |= SP_STYLE_RADIUS;
    node->style.radius = radius;
    sp_ui_request_redraw(node->ui);
}
void sp_node_set_shadow(SpNode *node, SpColor color, float blur, float offset_x, float offset_y) {
    if (!node) return;
    node->style.flags |= SP_STYLE_SHADOW;
    node->style.shadow_color = color;
    node->style.shadow_blur = blur;
    node->style.shadow_dx = offset_x;
    node->style.shadow_dy = offset_y;
    sp_ui_request_redraw(node->ui);
}
void sp_node_clear_shadow(SpNode *node) {
    if (!node) return;
    node->style.flags &= ~SP_STYLE_SHADOW;
    sp_ui_request_redraw(node->ui);
}

void sp_node_set_font_size(SpNode *node, float pixel_size) {
    if (!node) return;
    node->font_size = pixel_size > 0.0f ? pixel_size : 0.0f;
    /* text metrics feed preferred sizes up the whole subtree */
    sp__node_mark_dirty(node->ui);
}

float sp_node_get_font_size(const SpNode *node) {
    return node ? node->font_size : 0.0f;
}

/* Exposed for widget code in other translation units */
void sp__finalize_type_defaults(SpNode *node) {
    ensure_default_mouse_filter(node);
}
