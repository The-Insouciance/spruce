/* Spruce - Spinner widget: continuously animated loading indicator */
#include "internal.h"

SpNode *sp_spinner_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_SPINNER, parent);
    if (!n) return NULL;
    sp__finalize_type_defaults(n);
    return n;
}

void sp__spinner_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = n->rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;

    float cx = r.x + r.w * 0.5f;
    float cy = r.y + r.h * 0.5f;
    float radius = sp__min(r.w, r.h) * 0.5f;
    float dot_r = sp__max(1.5f, radius * 0.20f);
    float orbit = sp__max(0.0f, radius - dot_r);
    const int dots = 8;
    double phase = fmod((double)ui->time * 0.9, 1.0);
    if (phase < 0.0) phase += 1.0;
    float fade = enabled ? 1.0f : 0.4f;

    for (int i = 0; i < dots; i++) {
        float a = (float)i / (float)dots * 2.0f * SP_PI - SP_PI * 0.5f;
        float x = cx + cosf(a) * orbit;
        float y = cy + sinf(a) * orbit;
        float rel = (float)((i / (double)dots - phase));
        rel -= floorf(rel);
        float alpha = 0.15f + 0.85f * rel;
        SpColor c = sp_color_alpha(th->accent, th->accent.a * alpha * fade);
        SpRect dr = { x - dot_r, y - dot_r, dot_r * 2.0f, dot_r * 2.0f };
        sp_painter_fill(p, dr, dot_r, c);
    }
}
