/* Spruce - Progress bar widget (display only, value 0..1) */
#include "internal.h"

SpNode *sp_progress_create(SpNode *parent, double value) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_PROGRESS, parent);
    if (!n) return NULL;
    n->data.progress.value = value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
    sp__finalize_type_defaults(n);
    return n;
}

void sp_progress_set_value(SpNode *progress, double value) {
    if (!progress || progress->type != SP_NODE_PROGRESS) return;
    if (value < 0.0) value = 0.0;
    if (value > 1.0) value = 1.0;
    progress->data.progress.value = value;
    sp_ui_request_redraw(progress->ui);
}

double sp_progress_get_value(const SpNode *progress) {
    return (progress && progress->type == SP_NODE_PROGRESS) ? progress->data.progress.value : 0.0;
}

void sp__progress_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    SpRect r = n->rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    float radius = r.h * 0.5f;

    sp_painter_fill(p, r, radius, th->track);

    double v = n->data.progress.value;
    if (v <= 0.0) return;
    if (v > 1.0) v = 1.0;
    SpRect fill_rect = { r.x, r.y, (float)(r.w * v), r.h };
    if (fill_rect.w < 0.5f) return;
    sp__paint_styled_rect(n, p, fill_rect, radius, true, th->accent, th->accent,
                          false, th->accent, 0.0f);
}
