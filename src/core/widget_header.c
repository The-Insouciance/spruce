/* Spruce - window header bar widget (custom title bar chrome)
 *
 * A themed bar whose empty areas drag the window (sp_window_begin_move) and
 * whose double-click toggles maximize, through the window ops the active
 * platform backend installed via sp_ui_set_window(). Children hold the
 * actual chrome (title, buttons); the default bar is built by
 * sp_ui_install_default_header() in ui.c.
 */
#include "internal.h"
#include "spruce/platform.h"

/* Drag threshold before a press turns into a window move (logical px) so a
 * plain click does not start a compositor move grab, and a double click can
 * still be recognized (the second press arrives while no grab is active). */
#define SP_HEADER_DRAG_THRESHOLD 6.0f
#define SP_HEADER_DBLCLICK_TIME 0.40 /* seconds */
#define SP_HEADER_DBLCLICK_DIST 6.0f

float sp__header_height(const SpTheme *th) {
    return th->header_height > 0.0f ? th->header_height : 40.0f;
}

SpNode *sp_header_create(SpNode *parent) {
    if (!parent) return NULL;
    SpUi *ui = parent->ui;
    SpNode *n = sp__node_alloc(ui, SP_NODE_HEADER, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_ROW;
    n->layout.align = SP_ALIGN_STRETCH; /* children fill the bar height */
    n->layout.pad[0] = n->layout.pad[2] = 8.0f;
    /* cross-axis stretch is controlled by the parent's align, so a header
     * bar simply spans the parent's width by default (override with
     * sp_node_set_width when nesting it elsewhere) */
    n->layout.width = sp_percent(100);
    n->data.header.last_press_time = -1e9; /* no previous press */
    sp__finalize_type_defaults(n);
    return n;
}

void sp__header_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    /* slightly distinct from the window bg so the bar reads as chrome */
    SpColor fill = sp_color_mix(th->bg, th->surface, 0.55f);
    sp__paint_styled_rect(n, p, n->rect, 0.0f, true, fill, fill, false, th->border, 0.0f);
    /* hairline separating the bar from the content below */
    SpRect edge = { n->rect.x, n->rect.y + n->rect.h - 1.0f, n->rect.w, 1.0f };
    sp_painter_fill(p, edge, 0.0f, th->border);
}

/* --- window actions through the backend ops (all no-op headless) ---------- */

static void header_begin_move(SpNode *n) {
    const SpWindowOps *ops = n->ui->win_ops;
    if (ops && ops->begin_move && n->ui->window) ops->begin_move(n->ui->window);
}

static void header_toggle_maximize(SpNode *n) {
    const SpWindowOps *ops = n->ui->win_ops;
    if (ops && ops->set_maximized && ops->is_maximized && n->ui->window)
        ops->set_maximized(n->ui->window, !ops->is_maximized(n->ui->window));
}

void sp__header_on_press(SpNode *n, SpUi *ui, float px, float py) {
    double t = ui->time;
    SpHeaderData *h = &n->data.header;
    /* double click: second press shortly after and near the first one */
    if (t - h->last_press_time < SP_HEADER_DBLCLICK_TIME &&
        fabsf(px - h->last_press_x) < SP_HEADER_DBLCLICK_DIST &&
        fabsf(py - h->last_press_y) < SP_HEADER_DBLCLICK_DIST) {
        h->last_press_time = -1e9; /* swallow: no drag until the next press */
        header_toggle_maximize(n);
        return;
    }
    h->last_press_time = t;
    h->last_press_x = px;
    h->last_press_y = py;
}

/* Called from the pointer-move dispatch while this header holds capture. */
void sp__header_on_drag(SpNode *n, SpUi *ui, float px, float py) {
    (void)ui;
    SpHeaderData *h = &n->data.header;
    if (h->last_press_time < 0.0) return; /* consumed by a double click */
    float dx = px - h->last_press_x;
    float dy = py - h->last_press_y;
    if (dx * dx + dy * dy < SP_HEADER_DRAG_THRESHOLD * SP_HEADER_DRAG_THRESHOLD) return;
    h->last_press_time = -1e9; /* one move per press */
    header_begin_move(n);
}
