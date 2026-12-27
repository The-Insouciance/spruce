/* Spruce - Slider widget */
#include "internal.h"

#define SLIDER_KNOB_R 8.0f

static double slider_clamp(const SpNode *n, double v) {
    if (v < n->data.slider.min) v = n->data.slider.min;
    if (v > n->data.slider.max) v = n->data.slider.max;
    return v;
}

static double slider_snap(const SpNode *n, double v) {
    v = slider_clamp(n, v);
    double step = n->data.slider.step;
    if (step > 0.0) {
        double k = floor((v - n->data.slider.min) / step + 0.5);
        v = n->data.slider.min + k * step;
        v = slider_clamp(n, v);
    }
    return v;
}

static double slider_frac(const SpNode *n) {
    double range = n->data.slider.max - n->data.slider.min;
    if (range <= 0.0) return 0.0;
    double f = (n->data.slider.value - n->data.slider.min) / range;
    return f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
}

static void slider_commit(SpNode *n, double v) {
    if (v == n->data.slider.value) return;
    n->data.slider.value = v;
    sp_ui_request_redraw(n->ui);
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.f = v;
    sp__signal_emit(n, SP_SIGNAL_VALUE_CHANGED, d);
}

/* Track geometry inside the content rect. */
static void slider_track(const SpNode *n, SpRect *track, float *knob_cx) {
    SpRect c = sp__node_content_rect(n);
    float cy = c.y + c.h * 0.5f;
    float span = c.w - 2.0f * SLIDER_KNOB_R;
    float x0 = c.x + SLIDER_KNOB_R;
    if (span < 1.0f) {
        span = 0.0f;
        x0 = c.x + c.w * 0.5f;
    }
    track->x = x0;
    track->y = cy - 3.0f;
    track->w = span;
    track->h = 6.0f;
    *knob_cx = x0 + (float)slider_frac(n) * span;
}

SpNode *sp_slider_create(SpNode *parent, double min, double max, double value) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_SLIDER, parent);
    if (!n) return NULL;
    if (max < min) {
        double t = min;
        min = max;
        max = t;
    }
    n->data.slider.min = min;
    n->data.slider.max = max;
    n->data.slider.value = value < min ? min : (value > max ? max : value);
    n->data.slider.step = 0.0;
    n->cursor = SP_CURSOR_POINTER;
    n->focusable = true;
    sp__finalize_type_defaults(n);
    return n;
}

void sp_slider_set_range(SpNode *slider, double min, double max) {
    if (!slider || slider->type != SP_NODE_SLIDER) return;
    if (max < min) {
        double t = min;
        min = max;
        max = t;
    }
    SpUi *ui = slider->ui;
    slider->data.slider.min = min;
    slider->data.slider.max = max;
    sp_ui_request_redraw(ui);
    double v = slider_clamp(slider, slider->data.slider.value);
    slider_commit(slider, v);
}

void sp_slider_set_value(SpNode *slider, double value) {
    if (!slider || slider->type != SP_NODE_SLIDER) return;
    slider_commit(slider, slider_snap(slider, value));
}

void sp_slider_set_value_no_signal(SpNode *slider, double value) {
    if (!slider || slider->type != SP_NODE_SLIDER) return;
    slider->data.slider.value = slider_snap(slider, value);
    sp_ui_request_redraw(slider->ui);
}

double sp_slider_get_value(const SpNode *slider) {
    return (slider && slider->type == SP_NODE_SLIDER) ? slider->data.slider.value : 0.0;
}

double sp_slider_get_min(const SpNode *slider) {
    return (slider && slider->type == SP_NODE_SLIDER) ? slider->data.slider.min : 0.0;
}

double sp_slider_get_max(const SpNode *slider) {
    return (slider && slider->type == SP_NODE_SLIDER) ? slider->data.slider.max : 0.0;
}

void sp_slider_set_step(SpNode *slider, double step) {
    if (!slider || slider->type != SP_NODE_SLIDER) return;
    slider->data.slider.step = step > 0.0 ? step : 0.0;
    slider->data.slider.value = slider_snap(slider, slider->data.slider.value);
    sp_ui_request_redraw(slider->ui);
}

double sp_slider_get_step(const SpNode *slider) {
    return (slider && slider->type == SP_NODE_SLIDER) ? slider->data.slider.step : 0.0;
}

void sp__slider_set_from_x(SpNode *n, SpUi *ui, float px, bool force) {
    (void)ui;
    (void)force;
    SpRect c = sp__node_content_rect(n);
    float span = c.w - 2.0f * SLIDER_KNOB_R;
    double f = 0.0;
    if (span > 0.5f) {
        f = (double)(px - (c.x + SLIDER_KNOB_R)) / (double)span;
        if (f < 0.0) f = 0.0;
        if (f > 1.0) f = 1.0;
    }
    double v = n->data.slider.min + f * (n->data.slider.max - n->data.slider.min);
    v = slider_snap(n, v);
    slider_commit(n, v);
}

void sp__slider_on_press(SpNode *n, SpUi *ui, float px) {
    n->data.slider.dragging = true;
    sp__signal_emit(n, SP_SIGNAL_DRAG_STARTED, SP_SIGNAL_DATA_NONE);
    sp__slider_set_from_x(n, ui, px, false);
}

void sp__slider_on_drag(SpNode *n, SpUi *ui, float px) {
    if (!n->data.slider.dragging) return;
    sp__slider_set_from_x(n, ui, px, false);
}

bool sp__slider_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)inside;
    (void)ui;
    if (button != SP_MOUSE_LEFT) return false;
    if (n->data.slider.dragging) {
        n->data.slider.dragging = false;
        sp__signal_emit(n, SP_SIGNAL_DRAG_ENDED, SP_SIGNAL_DATA_NONE);
    }
    return false;
}

bool sp__slider_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)ui;
    (void)mods;
    double range = n->data.slider.max - n->data.slider.min;
    if (range <= 0.0) return false;
    double step = n->data.slider.step > 0.0 ? n->data.slider.step : range / 20.0;
    double v = n->data.slider.value;
    switch (key) {
    case SP_KEY_LEFT:
    case SP_KEY_DOWN: v -= step; break;
    case SP_KEY_RIGHT:
    case SP_KEY_UP: v += step; break;
    case SP_KEY_PAGE_DOWN: v -= step * 5.0; break;
    case SP_KEY_PAGE_UP: v += step * 5.0; break;
    case SP_KEY_HOME: v = n->data.slider.min; break;
    case SP_KEY_END: v = n->data.slider.max; break;
    default: return false;
    }
    slider_commit(n, slider_snap(n, v));
    return true;
}

void sp__slider_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect track;
    float knob_cx;
    slider_track(n, &track, &knob_cx);
    if (track.h <= 0.0f) return;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);
    float fade = enabled ? 1.0f : 0.45f;

    SpColor track_col = sp_color_alpha(th->track, th->track.a * fade);
    sp_painter_fill(p, track, track.h * 0.5f, track_col);

    if (knob_cx > track.x + 0.5f && track.w > 0.0f) {
        SpRect fill = { track.x, track.y, knob_cx - track.x, track.h };
        SpColor fc = sp_color_mix(th->accent, th->accent_hover, hov);
        fc = sp_color_alpha(fc, fc.a * fade);
        sp__paint_styled_rect(n, p, fill, track.h * 0.5f, true, fc, fc, false, fc, 0.0f);
    }

    float cy = track.y + track.h * 0.5f;
    float r = SLIDER_KNOB_R + press * 1.0f;
    SpRect knob = { knob_cx - r, cy - r, r * 2.0f, r * 2.0f };
    SpColor knob_fill = sp_color_alpha(th->accent_text, enabled ? 1.0f : 0.5f);
    SpColor knob_border = sp_color_mix(th->accent, th->accent_hover, hov);
    knob_border.a *= fade;
    sp_painter_fill(p, knob, r, knob_fill);
    sp_painter_outline(p, knob, r, knob_border, 2.0f);

    if (n->focused && ui->focus_visible && enabled) {
        float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
        SpRect ring = { knob.x - w - 1.0f, knob.y - w - 1.0f, knob.w + 2.0f * (w + 1.0f), knob.h + 2.0f * (w + 1.0f) };
        sp_painter_outline(p, ring, r + w + 1.0f, th->focus_ring, w);
    }
}
