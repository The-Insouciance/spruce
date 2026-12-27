/* Spruce - Spinner widget: continuously animated loading indicator
 *
 * A thick hollow ring (theme track) is overlapped by a rounded-end accent arc
 * of the same thickness. The leading end starts at the top and sweeps
 * clockwise; once it reaches 225 degrees the trailing end also starts moving
 * and accelerates around the ring, so both rounded ends meet back at the top
 * exactly as the leading end completes one revolution. The accent then
 * disappears and the cycle repeats from the top. */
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

    float diameter = sp__min(r.w, r.h);
    float outer = diameter * 0.5f;
    float thickness = sp__min(sp__max(2.0f, diameter * 0.16f), outer * 0.75f);
    if (outer <= 0.0f || thickness <= 0.0f) return;

    float cx = r.x + r.w * 0.5f;
    float cy = r.y + r.h * 0.5f;
    SpRect ring = { cx - outer, cy - outer, diameter, diameter };
    float fade = enabled ? 1.0f : 0.4f;

    SpColor track = th->track;
    track.a *= fade;
    sp_painter_outline(p, ring, outer, track, thickness);

    double phase = fmod((double)ui->time / (double)SP_SPINNER_PERIOD, 1.0);
    if (phase < 0.0) phase += 1.0;
    float t = (float)phase;
    const float tail_start = SP_SPINNER_TAIL_START;
    float head = 2.0f * SP_PI * t;
    float tail = 0.0f;
    if (t > tail_start)
        tail = 2.0f * SP_PI * (t - tail_start) / (1.0f - tail_start);
    float sweep = head - tail;
    float start = -SP_PI * 0.5f + tail;

    SpColor accent = th->accent;
    accent.a *= fade;
    sp__shape_arc(p, ring, start, sweep, thickness, accent);
}
