/* Spruce - Search bar widget: magnifier icon, text input and clear button */
#include "internal.h"

#define SP_SEARCH_ICON_W 34.0f
#define SP_SEARCH_CLEAR_W 30.0f

static bool search_has_clear(const SpNode *n) {
    if (!n || n->type != SP_NODE_SEARCH_BAR || !n->data.search.clearable) return false;
    if (!n->data.search.input) return false;
    const char *t = sp_text_input_get_text(n->data.search.input);
    return t && t[0];
}

static bool search_clear_hit(const SpNode *n, float x, float y) {
    if (!search_has_clear(n)) return false;
    SpRect r = n->rect;
    SpRect clear = { r.x + r.w - SP_SEARCH_CLEAR_W, r.y, SP_SEARCH_CLEAR_W, r.h };
    return sp_rect_contains(clear, x, y);
}

static void on_search_input_changed(const SpSignal *sig, void *ud) {
    (void)sig;
    SpNode *n = (SpNode *)ud;
    if (!sp__node_alive(n)) return;
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.str = n->data.search.input ? sp_text_input_get_text(n->data.search.input) : "";
    sp__signal_emit(n, SP_SIGNAL_TEXT_CHANGED, d);
}

static void on_search_input_submitted(const SpSignal *sig, void *ud) {
    (void)sig;
    SpNode *n = (SpNode *)ud;
    if (!sp__node_alive(n)) return;
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.str = n->data.search.input ? sp_text_input_get_text(n->data.search.input) : "";
    sp__signal_emit(n, SP_SIGNAL_SEARCH_SUBMITTED, d);
}

SpNode *sp_search_bar_create(SpNode *parent, const char *placeholder) {
    if (!parent) return NULL;
    SpUi *ui = parent->ui;
    SpNode *n = sp__node_alloc(ui, SP_NODE_SEARCH_BAR, parent);
    if (!n) return NULL;
    n->layout.direction = SP_DIR_ROW;
    n->layout.align = SP_ALIGN_CENTER;
    n->layout.gap = 0.0f;
    n->layout.pad[0] = SP_SEARCH_ICON_W;
    n->layout.pad[1] = 0.0f;
    n->layout.pad[2] = SP_SEARCH_CLEAR_W;
    n->layout.pad[3] = 0.0f;
    n->data.search.clearable = true;
    sp__finalize_type_defaults(n);

    SpNode *input = sp_text_input_create(n, placeholder);
    if (!input) return n;
    input->layout.pad[0] = 4.0f;
    input->layout.pad[1] = 0.0f;
    input->layout.pad[2] = 4.0f;
    input->layout.pad[3] = 0.0f;
    input->layout.grow = 1.0f;
    n->data.search.input = input;

    sp_signal_connect(input, SP_SIGNAL_TEXT_CHANGED, on_search_input_changed, n, NULL);
    sp_signal_connect(input, SP_SIGNAL_TEXT_SUBMITTED, on_search_input_submitted, n, NULL);
    return n;
}

void sp_search_bar_set_text_no_signal(SpNode *search, const char *text) {
    if (!search || search->type != SP_NODE_SEARCH_BAR) return;
    if (search->data.search.input)
        sp_text_input_set_text_no_signal(search->data.search.input, text);
}

void sp_search_bar_set_text(SpNode *search, const char *text) {
    if (!search || search->type != SP_NODE_SEARCH_BAR) return;
    if (search->data.search.input)
        sp_text_input_set_text(search->data.search.input, text);
}

const char *sp_search_bar_get_text(const SpNode *search) {
    if (!search || search->type != SP_NODE_SEARCH_BAR || !search->data.search.input)
        return "";
    return sp_text_input_get_text(search->data.search.input);
}

void sp_search_bar_set_placeholder(SpNode *search, const char *placeholder) {
    if (!search || search->type != SP_NODE_SEARCH_BAR || !search->data.search.input)
        return;
    sp_text_input_set_placeholder(search->data.search.input, placeholder);
}

void sp_search_bar_set_max_length(SpNode *search, uint32_t max_length) {
    if (!search || search->type != SP_NODE_SEARCH_BAR || !search->data.search.input)
        return;
    sp_text_input_set_max_length(search->data.search.input, max_length);
}

void sp_search_bar_set_clearable(SpNode *search, bool clearable) {
    if (!search || search->type != SP_NODE_SEARCH_BAR) return;
    if (search->data.search.clearable == clearable) return;
    search->data.search.clearable = clearable;
    search->layout.pad[2] = clearable ? SP_SEARCH_CLEAR_W : 10.0f;
    sp__node_mark_dirty(search->ui);
}

bool sp_search_bar_get_clearable(const SpNode *search) {
    return (search && search->type == SP_NODE_SEARCH_BAR)
        ? search->data.search.clearable : false;
}

SpNode *sp_search_bar_get_input(SpNode *search) {
    if (!search || search->type != SP_NODE_SEARCH_BAR) return NULL;
    return search->data.search.input;
}

void sp__searchbar_on_press(SpNode *n, SpUi *ui, float px) {
    (void)px;
    if (n->data.search.input && sp__node_alive(n->data.search.input))
        sp__ui_request_focus(ui, n->data.search.input);
    n->data.search.clear_pressed =
        search_clear_hit(n, ui->pointer.x, ui->pointer.y);
}

bool sp__searchbar_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    if (button != SP_MOUSE_LEFT) return false;
    bool pressed = n->data.search.clear_pressed;
    n->data.search.clear_pressed = false;
    if (pressed && inside && search_clear_hit(n, ui->pointer.x, ui->pointer.y)) {
        SpNode *input = n->data.search.input;
        if (input && sp__node_alive(input)) sp_text_input_set_text(input, "");
        sp__signal_emit(n, SP_SIGNAL_CLEARED, SP_SIGNAL_DATA_NONE);
    }
    return false;
}

void sp__searchbar_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    SpRect r = n->rect;
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    float radius = (n->style.flags & SP_STYLE_RADIUS) ? n->style.radius : r.h * 0.5f;

    SpNode *input = n->data.search.input;
    bool focused = input && input->focused;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    if (input) hov = sp__max(hov, sp__clamp(input->hover_t, 0.0f, 1.0f));
    float press = sp__clamp(n->press_t, 0.0f, 1.0f);

    SpColor fill = sp_color_mix(th->surface, th->surface_hover, hov * 0.6f);
    fill = sp_color_mix(fill, th->surface_active, press * 0.5f);
    SpColor border = focused ? th->accent : sp_color_mix(th->border, th->border_strong, hov);
    if (!enabled) {
        fill.a *= 0.4f;
        border.a *= 0.4f;
    }
    sp__paint_styled_rect(n, p, r, radius, true, fill, fill, true, border,
                          focused ? 1.5f : th->border_width);

    /* Magnifier icon: ring + stepped diagonal handle. */
    SpColor icon = focused ? th->accent : th->text_muted;
    if (hov > 0.0f) icon = sp_color_mix(icon, th->text, hov * 0.5f);
    if (!enabled) icon.a *= 0.45f;
    float cx = r.x + 17.5f;
    float cy = r.y + r.h * 0.5f;
    float ring_r = 5.0f;
    SpRect ring = { cx - ring_r, cy - ring_r, ring_r * 2.0f, ring_r * 2.0f };
    sp_painter_outline(p, ring, ring_r, icon, 1.7f);
    for (int i = 0; i < 4; i++) {
        float t = (float)i / 3.0f;
        float x = cx + 3.4f + t * 3.4f;
        float y = cy + 3.4f + t * 3.4f;
        SpRect hr = { x - 0.9f, y - 0.9f, 1.8f, 1.8f };
        sp_painter_fill(p, hr, 0.9f, icon);
    }

    /* Clear button: custom-painted x in reserved right-hand area. */
    if (search_has_clear(n)) {
        float ccx = r.x + r.w - SP_SEARCH_CLEAR_W * 0.5f;
        float ccy = r.y + r.h * 0.5f;
        SpRect clear_rect = { r.x + r.w - SP_SEARCH_CLEAR_W, r.y, SP_SEARCH_CLEAR_W, r.h };
        bool clear_hovered = n->hovered && sp_rect_contains(clear_rect, ui->pointer.x, ui->pointer.y);
        float hov_t = clear_hovered ? sp__clamp(n->hover_t, 0.0f, 1.0f) : 0.0f;
        if (hov_t > 0.0f) {
            SpColor bg = sp_color_alpha(th->surface_hover, th->surface_hover.a * hov_t);
            if (!enabled) bg.a *= 0.45f;
            SpRect cr = { ccx - 10.0f, ccy - 10.0f, 20.0f, 20.0f };
            sp_painter_fill(p, cr, 10.0f, bg);
        }
        SpFont *font = th->font_small;
        if (font) {
            SpColor xcol = sp_color_mix(th->text_muted, th->text, hov_t);
            if (!enabled) xcol.a *= 0.45f;
            float tw = sp__text_width(font, "x", 1);
            float lh = sp__font_line_height(font);
            sp__text_draw_line(p, font, ccx - tw * 0.5f, ccy - lh * 0.5f, "x", 1, xcol);
        }
    }

    if (focused && ui->focus_visible && enabled) {
        float w = th->focus_ring_width > 0.0f ? th->focus_ring_width : 2.0f;
        SpRect fr = { r.x - w - 1.0f, r.y - w - 1.0f,
                      r.w + 2.0f * (w + 1.0f), r.h + 2.0f * (w + 1.0f) };
        sp_painter_outline(p, fr, radius + w + 1.0f, th->focus_ring, w);
    }
}
