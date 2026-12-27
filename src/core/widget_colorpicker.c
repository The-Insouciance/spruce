/* Spruce - Color picker widget (square saturation/value or circular wheel) */
#include "internal.h"

enum {
    CP_REGION_NONE = 0,
    CP_REGION_AREA,
    CP_REGION_BAR
};

typedef struct CpLayout {
    SpRect area; /* square SV area or bounding square of the wheel */
    SpRect bar;  /* hue bar (square) or value bar (circle) */
    float cx, cy, r;
    bool circle;
} CpLayout;

static SpColor cp_hsv_color(float h, float s, float v, float a) {
    h = fmodf(h, 360.0f);
    if (h < 0.0f) h += 360.0f;
    s = sp__clamp(s, 0.0f, 1.0f);
    v = sp__clamp(v, 0.0f, 1.0f);
    float c = v * s;
    float hp = h / 60.0f;
    float x = c * (1.0f - fabsf(fmodf(hp, 2.0f) - 1.0f));
    float r = 0.0f, g = 0.0f, b = 0.0f;
    switch ((int)hp) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    float m = v - c;
    SpColor out = { r + m, g + m, b + m, a };
    return out;
}

static void cp_rgb_to_hsv(SpColor c, float *h, float *s, float *v) {
    float r = sp__clamp(c.r, 0.0f, 1.0f);
    float g = sp__clamp(c.g, 0.0f, 1.0f);
    float b = sp__clamp(c.b, 0.0f, 1.0f);
    float mx = sp__max(r, sp__max(g, b));
    float mn = sp__min(r, sp__min(g, b));
    float d = mx - mn;
    *v = mx;
    *s = mx > 1e-6f ? d / mx : 0.0f;
    if (d < 1e-6f) {
        *h = 0.0f;
    } else if (mx == r) {
        *h = 60.0f * fmodf((g - b) / d, 6.0f);
    } else if (mx == g) {
        *h = 60.0f * ((b - r) / d + 2.0f);
    } else {
        *h = 60.0f * ((r - g) / d + 4.0f);
    }
    if (*h < 0.0f) *h += 360.0f;
}

static SpColor cp_clamp_color(SpColor c) {
    SpColor out = {
        sp__clamp(c.r, 0.0f, 1.0f),
        sp__clamp(c.g, 0.0f, 1.0f),
        sp__clamp(c.b, 0.0f, 1.0f),
        sp__clamp(c.a, 0.0f, 1.0f)
    };
    return out;
}

static CpLayout cp_layout(const SpNode *n) {
    CpLayout l;
    memset(&l, 0, sizeof(l));
    SpRect c = sp__node_content_rect(n);
    const float bar_h = 12.0f;
    const float gap = 10.0f;
    float avail_h = c.h - bar_h - gap;
    float size = sp__min(c.w, avail_h);
    if (size < 0.0f) size = 0.0f;
    l.area.x = c.x + (c.w - size) * 0.5f;
    l.area.y = c.y + sp__max(0.0f, (avail_h - size) * 0.5f);
    l.area.w = l.area.h = size;
    l.bar.x = l.area.x;
    l.bar.y = l.area.y + size + gap;
    l.bar.w = size;
    l.bar.h = bar_h;
    l.cx = l.area.x + size * 0.5f;
    l.cy = l.area.y + size * 0.5f;
    l.r = size * 0.5f;
    l.circle = n->data.colorpicker.shape == SP_COLOR_PICKER_CIRCLE;
    return l;
}

static bool cp_update_color(SpNode *n, bool emit) {
    SpColor next = cp_hsv_color(n->data.colorpicker.hue, n->data.colorpicker.sat,
                                n->data.colorpicker.val, n->data.colorpicker.alpha);
    bool changed = sp_color_pack(next) != sp_color_pack(n->data.colorpicker.color);
    n->data.colorpicker.color = next;
    sp_ui_request_redraw(n->ui);
    if (changed && emit) {
        SpSignalData d;
        memset(&d, 0, sizeof(d));
        d.color = next;
        sp__signal_emit(n, SP_SIGNAL_COLOR_CHANGED, d);
    }
    return changed;
}

SpNode *sp_color_picker_create(SpNode *parent, SpColorPickerShape shape, SpColor initial) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_COLOR_PICKER, parent);
    if (!n) return NULL;
    n->cursor = SP_CURSOR_CROSSHAIR;
    n->focusable = true;
    sp__finalize_type_defaults(n);
    SpColor c = cp_clamp_color(initial);
    n->data.colorpicker.shape = shape == SP_COLOR_PICKER_CIRCLE
        ? SP_COLOR_PICKER_CIRCLE : SP_COLOR_PICKER_SQUARE;
    n->data.colorpicker.alpha = c.a;
    n->data.colorpicker.color = c;
    cp_rgb_to_hsv(c, &n->data.colorpicker.hue, &n->data.colorpicker.sat,
                  &n->data.colorpicker.val);
    n->data.colorpicker.drag_region = CP_REGION_NONE;
    return n;
}

void sp_color_picker_set_shape(SpNode *picker, SpColorPickerShape shape) {
    if (!picker || picker->type != SP_NODE_COLOR_PICKER) return;
    picker->data.colorpicker.shape = shape == SP_COLOR_PICKER_CIRCLE
        ? SP_COLOR_PICKER_CIRCLE : SP_COLOR_PICKER_SQUARE;
    sp_ui_request_redraw(picker->ui);
}

SpColorPickerShape sp_color_picker_get_shape(const SpNode *picker) {
    if (!picker || picker->type != SP_NODE_COLOR_PICKER) return SP_COLOR_PICKER_SQUARE;
    return picker->data.colorpicker.shape;
}

void sp_color_picker_set_color_no_signal(SpNode *picker, SpColor color) {
    if (!picker || picker->type != SP_NODE_COLOR_PICKER) return;
    SpColor c = cp_clamp_color(color);
    picker->data.colorpicker.alpha = c.a;
    picker->data.colorpicker.color = c;
    cp_rgb_to_hsv(c, &picker->data.colorpicker.hue, &picker->data.colorpicker.sat,
                  &picker->data.colorpicker.val);
    sp_ui_request_redraw(picker->ui);
}

void sp_color_picker_set_color(SpNode *picker, SpColor color) {
    if (!picker || picker->type != SP_NODE_COLOR_PICKER) return;
    SpColor c = cp_clamp_color(color);
    bool changed = sp_color_pack(c) != sp_color_pack(picker->data.colorpicker.color);
    picker->data.colorpicker.alpha = c.a;
    picker->data.colorpicker.color = c;
    cp_rgb_to_hsv(c, &picker->data.colorpicker.hue, &picker->data.colorpicker.sat,
                  &picker->data.colorpicker.val);
    sp_ui_request_redraw(picker->ui);
    if (changed) {
        SpSignalData d;
        memset(&d, 0, sizeof(d));
        d.color = c;
        sp__signal_emit(picker, SP_SIGNAL_COLOR_CHANGED, d);
    }
}

SpColor sp_color_picker_get_color(const SpNode *picker) {
    if (!picker || picker->type != SP_NODE_COLOR_PICKER) {
        SpColor none = { 0, 0, 0, 1 };
        return none;
    }
    return picker->data.colorpicker.color;
}

static int cp_hit_region(const SpNode *n, float x, float y) {
    CpLayout l = cp_layout(n);
    if (l.area.w <= 1.0f || l.bar.w <= 1.0f) return CP_REGION_NONE;
    if (l.circle) {
        float dx = x - l.cx, dy = y - l.cy;
        if (dx * dx + dy * dy <= l.r * l.r) return CP_REGION_AREA;
    } else if (sp_rect_contains(l.area, x, y)) {
        return CP_REGION_AREA;
    }
    SpRect bar_hit = { l.bar.x, l.bar.y - 6.0f, l.bar.w, l.bar.h + 12.0f };
    if (sp_rect_contains(bar_hit, x, y)) return CP_REGION_BAR;
    return CP_REGION_NONE;
}

static void cp_apply_pointer(SpNode *n, float x, float y) {
    CpLayout l = cp_layout(n);
    if (l.area.w <= 0.0f || l.bar.w <= 0.0f) return;
    if (n->data.colorpicker.drag_region == CP_REGION_AREA) {
        if (l.circle) {
            float dx = x - l.cx, dy = y - l.cy;
            float dist = sqrtf(dx * dx + dy * dy);
            n->data.colorpicker.sat = sp__clamp(dist / l.r, 0.0f, 1.0f);
            float h = atan2f(dy, dx) * (180.0f / SP_PI);
            if (h < 0.0f) h += 360.0f;
            n->data.colorpicker.hue = h;
        } else {
            n->data.colorpicker.sat = sp__clamp((x - l.area.x) / l.area.w, 0.0f, 1.0f);
            n->data.colorpicker.val =
                sp__clamp(1.0f - (y - l.area.y) / l.area.h, 0.0f, 1.0f);
        }
    } else if (n->data.colorpicker.drag_region == CP_REGION_BAR) {
        float f = sp__clamp((x - l.bar.x) / l.bar.w, 0.0f, 1.0f);
        if (l.circle) {
            n->data.colorpicker.val = f;
        } else {
            n->data.colorpicker.hue = f >= 1.0f ? 359.999f : f * 360.0f;
        }
    } else {
        return;
    }
    cp_update_color(n, true);
}

void sp__colorpicker_on_press(SpNode *n, SpUi *ui, float px, float py) {
    (void)ui;
    int region = cp_hit_region(n, px, py);
    if (region == CP_REGION_NONE) {
        n->data.colorpicker.dragging = false;
        n->data.colorpicker.drag_region = CP_REGION_NONE;
        return;
    }
    n->data.colorpicker.dragging = true;
    n->data.colorpicker.drag_region = region;
    sp__signal_emit(n, SP_SIGNAL_DRAG_STARTED, SP_SIGNAL_DATA_NONE);
    cp_apply_pointer(n, px, py);
}

void sp__colorpicker_on_drag(SpNode *n, SpUi *ui, float px, float py) {
    (void)ui;
    if (!n->data.colorpicker.dragging) return;
    cp_apply_pointer(n, px, py);
}

bool sp__colorpicker_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    (void)inside;
    if (button != SP_MOUSE_LEFT) return false;
    if (n->data.colorpicker.dragging) {
        n->data.colorpicker.dragging = false;
        n->data.colorpicker.drag_region = CP_REGION_NONE;
        sp__signal_emit(n, SP_SIGNAL_DRAG_ENDED, SP_SIGNAL_DATA_NONE);
    }
    return false;
}

bool sp__colorpicker_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    (void)ui;
    float mult = (mods & SP_MOD_SHIFT) ? 5.0f : 1.0f;
    bool handled = true;
    switch (key) {
    case SP_KEY_LEFT:
        n->data.colorpicker.hue -= 2.0f * mult;
        if (n->data.colorpicker.hue < 0.0f) n->data.colorpicker.hue += 360.0f;
        break;
    case SP_KEY_RIGHT:
        n->data.colorpicker.hue += 2.0f * mult;
        if (n->data.colorpicker.hue >= 360.0f) n->data.colorpicker.hue -= 360.0f;
        break;
    case SP_KEY_UP:
        n->data.colorpicker.val = sp__clamp(n->data.colorpicker.val + 0.02f * mult, 0.0f, 1.0f);
        break;
    case SP_KEY_DOWN:
        n->data.colorpicker.val = sp__clamp(n->data.colorpicker.val - 0.02f * mult, 0.0f, 1.0f);
        break;
    default:
        handled = false;
        break;
    }
    if (handled) cp_update_color(n, true);
    return handled;
}

static SpColor cp_fade(SpColor c, float fade) {
    c.a *= fade;
    return c;
}

static void cp_paint_marker(SpPainter *p, float x, float y, float fade) {
    SpColor outer = { 0.0f, 0.0f, 0.0f, 0.55f * fade };
    SpColor inner = { 1.0f, 1.0f, 1.0f, 0.95f * fade };
    SpRect o = { x - 6.5f, y - 6.5f, 13.0f, 13.0f };
    sp_painter_outline(p, o, 6.5f, outer, 2.5f);
    SpRect i = { x - 5.0f, y - 5.0f, 10.0f, 10.0f };
    sp_painter_outline(p, i, 5.0f, inner, 1.8f);
}

static void cp_paint_bar_marker(SpPainter *p, SpRect bar, float frac, float fade) {
    float x = bar.x + sp__clamp(frac, 0.0f, 1.0f) * bar.w;
    float cy = bar.y + bar.h * 0.5f;
    float h = bar.h + 4.0f;
    SpColor outer = { 0.0f, 0.0f, 0.0f, 0.55f * fade };
    SpColor inner = { 1.0f, 1.0f, 1.0f, 0.95f * fade };
    SpRect o = { x - 3.0f, cy - h * 0.5f - 1.0f, 6.0f, h + 2.0f };
    sp_painter_fill(p, o, 3.0f, outer);
    SpRect i = { x - 1.5f, cy - h * 0.5f, 3.0f, h };
    sp_painter_fill(p, i, 1.5f, inner);
}

static void cp_paint_pill_bar(SpPainter *p, SpRect bar, bool hue_bar,
                              float hue, float sat, float fade, SpColor border) {
    if (bar.w <= 1.0f || bar.h <= 1.0f) return;
    float r = bar.h * 0.5f;
    float cx = bar.x + bar.w * 0.5f;
    float cy = bar.y + bar.h * 0.5f;
    float cap_start = bar.w * 0.5f - r;
    const int slices = 96;
    for (int i = 0; i < slices; i++) {
        float x0 = bar.x + bar.w * (float)i / (float)slices;
        float sw = bar.w / (float)slices;
        float xc = x0 + sw * 0.5f;
        float dx = fabsf(xc - cx);
        float half = r;
        if (dx > cap_start) {
            float t = dx - cap_start;
            if (t >= r) continue;
            half = sqrtf(sp__max(0.0f, r * r - t * t));
        }
        float frac = (xc - bar.x) / bar.w;
        SpColor c = hue_bar
            ? cp_hsv_color(frac * 360.0f, 1.0f, 1.0f, 1.0f)
            : cp_hsv_color(hue, sat, sp__clamp(frac, 0.0f, 1.0f), 1.0f);
        c = cp_fade(c, fade);
        SpRect sr = { x0 - 0.2f, cy - half, sw + 0.5f, half * 2.0f };
        sp_painter_fill(p, sr, 0.0f, c);
    }
    border.a *= fade;
    sp_painter_outline(p, bar, r, border, 1.0f);
}

static void cp_paint_wheel(SpPainter *p, CpLayout l, float val, float fade,
                           SpColor border) {
    if (l.area.w <= 1.0f || l.r <= 0.5f) return;
    /* Triangle fan: radial RGB interpolation from white*val (center) to a
     * fully saturated hue rim at the current brightness value. Keeping the
     * rim slightly inside the radius leaves the anti-aliased outline as the
     * only edge, so no cells can spill past the circular border. */
    const int segments = 128;
    float rim = sp__max(0.0f, l.r - 0.75f);
    SpVec2 center = { l.cx, l.cy };
    SpColor center_c = cp_fade(cp_hsv_color(0.0f, 0.0f, val, 1.0f), fade);
    SpVec2 prev = { l.cx + rim, l.cy };
    SpColor prev_c = cp_fade(cp_hsv_color(0.0f, 1.0f, val, 1.0f), fade);
    for (int i = 1; i <= segments; i++) {
        float frac = (float)i / (float)segments;
        float angle = frac * 2.0f * SP_PI;
        SpVec2 cur = { l.cx + cosf(angle) * rim, l.cy + sinf(angle) * rim };
        SpColor cur_c = cp_fade(cp_hsv_color(frac * 360.0f, 1.0f, val, 1.0f), fade);
        sp__shape_triangle(p, center, center_c, prev, prev_c, cur, cur_c);
        prev = cur;
        prev_c = cur_c;
    }
    border.a *= fade;
    sp_painter_outline(p, l.area, l.r, border, 1.5f);
}

void sp__colorpicker_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = n->rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    float fade = enabled ? 1.0f : 0.45f;

    /* Optional user background/border/radius overrides. */
    sp__paint_styled_rect(n, p, r, th->radius, false, th->surface, th->surface,
                          false, th->border, 0.0f);

    CpLayout l = cp_layout(n);
    if (l.area.w <= 1.0f || l.bar.w <= 1.0f) return;

    SpColor border = sp_color_mix(th->border, th->border_strong, 0.5f);
    float hue = n->data.colorpicker.hue;
    float sat = n->data.colorpicker.sat;
    float val = n->data.colorpicker.val;

    if (!l.circle) {
        /* Saturation (x) x value (y) field: vertical gradient strips are
         * exact because HSV value scales RGB linearly toward black. */
        sp_painter_push_clip(p, l.area);
        const int strips = 64;
        for (int i = 0; i < strips; i++) {
            float f0 = (float)i / (float)strips;
            float f1 = (float)(i + 1) / (float)strips;
            float sm = (f0 + f1) * 0.5f;
            SpColor top = cp_fade(cp_hsv_color(hue, sm, 1.0f, 1.0f), fade);
            SpColor bot = cp_fade(cp_hsv_color(hue, sm, 0.0f, 1.0f), fade);
            SpRect sr = { l.area.x + f0 * l.area.w, l.area.y,
                          l.area.w / (float)strips + 0.7f, l.area.h };
            sp_painter_fill_gradient(p, sr, 0.0f, top, bot);
        }
        sp_painter_pop_clip(p);
        SpColor outline_border = border;
        outline_border.a *= fade;
        sp_painter_outline(p, l.area, 0.0f, outline_border, 1.0f);
        cp_paint_marker(p, l.area.x + sat * l.area.w,
                        l.area.y + (1.0f - val) * l.area.h, fade);

        cp_paint_pill_bar(p, l.bar, true, hue, sat, fade, border);
        cp_paint_bar_marker(p, l.bar, hue / 360.0f, fade);
    } else {
        /* Hue (angle) x saturation (radius) wheel, darkened by the current
         * value; the separate bar controls brightness. */
        cp_paint_wheel(p, l, val, fade, border);

        float angle = hue * (SP_PI / 180.0f);
        float rad = sat * l.r;
        cp_paint_marker(p, l.cx + cosf(angle) * rad,
                        l.cy + sinf(angle) * rad, fade);

        cp_paint_pill_bar(p, l.bar, false, hue, sat, fade, border);
        cp_paint_bar_marker(p, l.bar, val, fade);
    }

    if (enabled) sp__paint_focus_ring(n, p, th->radius);
}
