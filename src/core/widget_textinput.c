/* Spruce - single-line text input widget */
#include "internal.h"

static bool input_reserve(SpNode *n, size_t need) {
    if (need <= n->data.input.cap) return true;
    size_t nc = n->data.input.cap ? n->data.input.cap : 16;
    while (nc < need && nc <= SIZE_MAX / 2) nc *= 2;
    if (nc < need) nc = need;
    char *nb = (char *)realloc(n->data.input.text, nc);
    if (!nb) return false;
    if (n->data.input.cap == 0) nb[0] = '\0';
    n->data.input.text = nb;
    n->data.input.cap = nc;
    return true;
}

static size_t count_cp(const char *s, size_t len) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++)
        if ((((unsigned char)s[i]) & 0xC0) != 0x80) n++;
    return n;
}

static void clamp_pos_to_boundary(const char *s, size_t len, size_t *pos) {
    if (*pos > len) *pos = len;
    while (*pos > 0 && *pos < len && (((unsigned char)s[*pos]) & 0xC0) == 0x80) (*pos)--;
}

static void input_changed(SpNode *n) {
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.str = n->data.input.text ? n->data.input.text : "";
    sp__signal_emit(n, SP_SIGNAL_TEXT_CHANGED, d);
}

static bool input_set_raw(SpNode *n, const char *text) {
    if (!text) text = "";
    size_t len = strlen(text);
    if (!input_reserve(n, len + 1)) return false;
    memmove(n->data.input.text, text, len + 1);
    n->data.input.len = len;
    n->data.input.caret = len;
    n->data.input.anchor = len;
    n->data.input.scroll_x = 0.0f;
    return true;
}

static void input_delete_selection_raw(SpNode *n) {
    size_t lo = n->data.input.caret < n->data.input.anchor ? n->data.input.caret : n->data.input.anchor;
    size_t hi = n->data.input.caret < n->data.input.anchor ? n->data.input.anchor : n->data.input.caret;
    if (lo == hi || !n->data.input.text) return;
    memmove(n->data.input.text + lo, n->data.input.text + hi, n->data.input.len - hi + 1);
    n->data.input.len -= hi - lo;
    n->data.input.caret = lo;
    n->data.input.anchor = lo;
}

static size_t input_index_from_x(SpNode *n, SpUi *ui, float px) {
    (void)ui;
    SpFont *font = sp__node_font(n);
    if (!font) return n->data.input.len;
    SpRect c = sp__node_content_rect(n);
    float local = px - (c.x - n->data.input.scroll_x);
    size_t len = n->data.input.len;
    size_t i = 0;
    float prev_x = 0.0f;
    while (i < len) {
        size_t next = sp__utf8_next(n->data.input.text, len, i);
        float nx = sp__text_width(font, n->data.input.text, next);
        if (local < (prev_x + nx) * 0.5f) return i;
        prev_x = nx;
        i = next;
    }
    return len;
}

SpNode *sp_text_input_create(SpNode *parent, const char *placeholder) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_TEXT_INPUT, parent);
    if (!n) return NULL;
    n->layout.pad[0] = n->layout.pad[2] = 10.0f;
    n->layout.pad[1] = n->layout.pad[3] = 8.0f;
    n->cursor = SP_CURSOR_TEXT;
    n->focusable = true;
    n->data.input.text = sp__strdup("");
    n->data.input.cap = n->data.input.text ? 1 : 0;
    n->data.input.len = 0;
    n->data.input.placeholder = sp__strdup(placeholder ? placeholder : "");
    sp__finalize_type_defaults(n);
    return n;
}

void sp_text_input_set_text_no_signal(SpNode *input, const char *text) {
    if (!input || input->type != SP_NODE_TEXT_INPUT) return;
    if (!input_set_raw(input, text)) return;
    input->data.input.caret_clock = 0.0;
    sp__node_mark_dirty(input->ui);
}

void sp_text_input_set_text(SpNode *input, const char *text) {
    if (!input || input->type != SP_NODE_TEXT_INPUT) return;
    if (!text) text = "";
    if (strcmp(input->data.input.text ? input->data.input.text : "", text) == 0) return;
    if (!input_set_raw(input, text)) return;
    input->data.input.caret_clock = 0.0;
    sp__node_mark_dirty(input->ui);
    input_changed(input);
}

const char *sp_text_input_get_text(const SpNode *input) {
    if (!input || input->type != SP_NODE_TEXT_INPUT || !input->data.input.text) return "";
    return input->data.input.text;
}

void sp_text_input_set_placeholder(SpNode *input, const char *placeholder) {
    if (!input || input->type != SP_NODE_TEXT_INPUT) return;
    free(input->data.input.placeholder);
    input->data.input.placeholder = sp__strdup(placeholder ? placeholder : "");
    sp_ui_request_redraw(input->ui);
}

void sp_text_input_set_max_length(SpNode *input, uint32_t max_length) {
    if (!input || input->type != SP_NODE_TEXT_INPUT) return;
    input->data.input.max_length = max_length;
    sp_ui_request_redraw(input->ui);
}

/* ---- interaction ---------------------------------------------------------- */

void sp__textinput_on_press(SpNode *n, SpUi *ui, float px) {
    size_t idx = input_index_from_x(n, ui, px);
    bool shift = (ui->mods & SP_MOD_SHIFT) != 0;
    if (!shift) n->data.input.anchor = idx;
    n->data.input.caret = idx;
    n->data.input.dragging = true;
    n->data.input.caret_clock = 0.0;
    sp_ui_request_redraw(n->ui);
}

void sp__textinput_on_drag(SpNode *n, SpUi *ui, float px, uint32_t mods) {
    (void)mods;
    if (!n->data.input.dragging) return;
    n->data.input.caret = input_index_from_x(n, ui, px);
    n->data.input.caret_clock = 0.0;
    sp_ui_request_redraw(n->ui);
}

bool sp__textinput_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button) {
    (void)ui;
    (void)inside;
    if (button != SP_MOUSE_LEFT) return false;
    n->data.input.dragging = false;
    sp_ui_request_redraw(n->ui);
    return false;
}

void sp__textinput_on_text(SpNode *n, SpUi *ui, const char *utf8) {
    (void)ui;
    if (!utf8 || !utf8[0]) return;
    /* filter out control characters */
    char clean[64];
    size_t clen = 0;
    size_t i = 0;
    while (utf8[i] && clen + 5 < sizeof(clean)) {
        uint32_t adv = 1;
        unsigned char c = (unsigned char)utf8[i];
        if (c < 0x80) adv = 1;
        else if ((c & 0xE0) == 0xC0) adv = 2;
        else if ((c & 0xF0) == 0xE0) adv = 3;
        else if ((c & 0xF8) == 0xF0) adv = 4;
        for (uint32_t k = 1; k < adv; k++)
            if (!utf8[i + k]) { adv = k; break; }
        bool ctrl = (adv == 1 && (c < 0x20 || c == 0x7F));
        if (!ctrl) {
            memcpy(clean + clen, utf8 + i, adv);
            clen += adv;
        }
        i += adv;
    }
    clean[clen] = '\0';
    if (clen == 0) return;

    size_t lo = n->data.input.caret < n->data.input.anchor ? n->data.input.caret : n->data.input.anchor;
    size_t hi = n->data.input.caret < n->data.input.anchor ? n->data.input.anchor : n->data.input.caret;
    size_t len = n->data.input.len;
    size_t allowed = count_cp(clean, clen);
    if (n->data.input.max_length > 0) {
        const char *t = n->data.input.text;
        size_t cur_cps = t ? count_cp(t, lo) + count_cp(t + hi, len - hi) : 0;
        if (cur_cps >= n->data.input.max_length) allowed = 0;
        else if (allowed > n->data.input.max_length - cur_cps)
            allowed = n->data.input.max_length - cur_cps;
    }
    size_t add_bytes = 0;
    size_t used = 0;
    while (clean[add_bytes] && used < allowed) {
        add_bytes = sp__utf8_next(clean, clen, add_bytes);
        used++;
    }
    /* Reserve before editing so an allocation failure preserves the text
     * and selection, including when replacing the selection with new text. */
    if (add_bytes > 0 && !input_reserve(n, len - (hi - lo) + add_bytes + 1)) return;
    input_delete_selection_raw(n);
    if (add_bytes > 0) {
        char *t = n->data.input.text;
        memmove(t + n->data.input.caret + add_bytes, t + n->data.input.caret,
                n->data.input.len - n->data.input.caret + 1);
        memcpy(t + n->data.input.caret, clean, add_bytes);
        n->data.input.caret += add_bytes;
        n->data.input.len += add_bytes;
        n->data.input.anchor = n->data.input.caret;
        n->data.input.caret_clock = 0.0;
    }
    if (add_bytes > 0 || lo != hi) {
        sp_ui_request_redraw(n->ui);
        input_changed(n);
    }
}

bool sp__textinput_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods) {
    sp_ui_request_redraw(n->ui);
    bool shift = (mods & SP_MOD_SHIFT) != 0;
    bool ctrl = (mods & (SP_MOD_CTRL | SP_MOD_SUPER)) != 0;
    char *t = n->data.input.text;
    size_t len = n->data.input.len;

    if (ctrl) {
        if (key == SP_KEY_A) {
            n->data.input.anchor = 0;
            n->data.input.caret = len;
            n->data.input.caret_clock = 0.0;
            return true;
        }
        return false;
    }

    bool changed = false;
    switch (key) {
    case SP_KEY_LEFT: {
        size_t lo = n->data.input.caret < n->data.input.anchor ? n->data.input.caret : n->data.input.anchor;
        size_t hi = n->data.input.caret < n->data.input.anchor ? n->data.input.anchor : n->data.input.caret;
        if (!shift && lo != hi) n->data.input.caret = lo;
        else n->data.input.caret = sp__utf8_prev(t, n->data.input.caret);
        if (!shift) n->data.input.anchor = n->data.input.caret;
        n->data.input.caret_clock = 0.0;
        return true;
    }
    case SP_KEY_RIGHT: {
        size_t lo = n->data.input.caret < n->data.input.anchor ? n->data.input.caret : n->data.input.anchor;
        size_t hi = n->data.input.caret < n->data.input.anchor ? n->data.input.anchor : n->data.input.caret;
        if (!shift && lo != hi) n->data.input.caret = hi;
        else n->data.input.caret = sp__utf8_next(t, len, n->data.input.caret);
        if (!shift) n->data.input.anchor = n->data.input.caret;
        n->data.input.caret_clock = 0.0;
        return true;
    }
    case SP_KEY_HOME:
        n->data.input.caret = 0;
        if (!shift) n->data.input.anchor = 0;
        n->data.input.caret_clock = 0.0;
        return true;
    case SP_KEY_END:
        n->data.input.caret = len;
        if (!shift) n->data.input.anchor = len;
        n->data.input.caret_clock = 0.0;
        return true;
    case SP_KEY_BACKSPACE:
        if (n->data.input.caret != n->data.input.anchor) {
            input_delete_selection_raw(n);
            changed = true;
        } else if (n->data.input.caret > 0) {
            size_t lo = sp__utf8_prev(t, n->data.input.caret);
            size_t hi = n->data.input.caret;
            memmove(t + lo, t + hi, len - hi + 1);
            n->data.input.len -= hi - lo;
            n->data.input.caret = n->data.input.anchor = lo;
            changed = true;
        }
        break;
    case SP_KEY_DELETE:
        if (n->data.input.caret != n->data.input.anchor) {
            input_delete_selection_raw(n);
            changed = true;
        } else if (n->data.input.caret < len) {
            size_t lo = n->data.input.caret;
            size_t hi = sp__utf8_next(t, len, lo);
            memmove(t + lo, t + hi, len - hi + 1);
            n->data.input.len -= hi - lo;
            n->data.input.anchor = lo;
            changed = true;
        }
        break;
    case SP_KEY_ENTER: {
        SpSignalData d;
        memset(&d, 0, sizeof(d));
        d.str = n->data.input.text ? n->data.input.text : "";
        sp__signal_emit(n, SP_SIGNAL_TEXT_SUBMITTED, d);
        return true;
    }
    case SP_KEY_ESCAPE:
        sp__ui_request_focus(ui, NULL);
        return true;
    default:
        return false;
    }
    if (changed) {
        n->data.input.caret_clock = 0.0;
        input_changed(n);
    }
    return true;
}

void sp__textinput_update(SpNode *n, SpUi *ui, float dt) {
    (void)ui;
    SpFont *font = sp__node_font(n);
    char *t = n->data.input.text;
    if (!t) return;

    if (n->focused) {
        n->data.input.caret_clock += (double)dt;
    } else {
        n->data.input.dragging = false;
    }
    clamp_pos_to_boundary(t, n->data.input.len, &n->data.input.caret);
    clamp_pos_to_boundary(t, n->data.input.len, &n->data.input.anchor);

    if (!n->focused || !font) {
        n->data.input.scroll_x = 0.0f;
        return;
    }
    SpRect c = sp__node_content_rect(n);
    float view_w = c.w;
    float text_w = sp__text_width(font, t, n->data.input.len);
    float caret_x = sp__text_width(font, t, n->data.input.caret);
    float sx = n->data.input.scroll_x;
    if (caret_x - sx > view_w - 2.0f) sx = caret_x - view_w + 2.0f;
    if (caret_x - sx < 1.0f) sx = caret_x - 1.0f;
    float max_sx = sp__max(0.0f, text_w - view_w + 4.0f);
    n->data.input.scroll_x = sp__clamp(sx, 0.0f, max_sx);
}

/* ---- painting -------------------------------------------------------------- */

void sp__textinput_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    bool enabled = sp__node_effective_enabled(n);
    bool embedded = n->parent && n->parent->type == SP_NODE_SEARCH_BAR;
    float hov = sp__clamp(n->hover_t, 0.0f, 1.0f);
    float radius = (n->style.flags & SP_STYLE_RADIUS) ? n->style.radius : th->radius;

    if (!embedded) {
        SpColor fill = sp_color_mix(th->surface, th->surface_hover, hov * 0.6f);
        SpColor border = n->focused ? th->accent : sp_color_mix(th->border, th->border_strong, hov);
        if (!enabled) {
            fill.a *= 0.4f;
            border.a *= 0.4f;
        }
        sp__paint_styled_rect(n, p, n->rect, radius, true, fill, fill, true, border,
                              n->focused ? 1.5f : th->border_width);
    }

    SpFont *font = sp__node_font(n);
    if (!font) return;
    SpRect c = sp__node_content_rect(n);
    float line_h = sp__font_line_height(font);
    float ty = c.y + floorf((c.h - line_h) * 0.5f + 0.5f);
    char *t = n->data.input.text ? n->data.input.text : (char *)"";
    float sx = n->data.input.scroll_x;
    float tx = c.x - sx;
    float fade = enabled ? 1.0f : 0.45f;

    sp_painter_push_clip(p, c);

    if (n->focused && enabled && n->data.input.caret != n->data.input.anchor && n->data.input.len > 0) {
        size_t lo = n->data.input.caret < n->data.input.anchor ? n->data.input.caret : n->data.input.anchor;
        size_t hi = n->data.input.caret < n->data.input.anchor ? n->data.input.anchor : n->data.input.caret;
        float x0 = sp__text_width(font, t, lo);
        float x1 = sp__text_width(font, t, hi);
        SpRect sel = { tx + x0, c.y + 1.0f, x1 - x0, c.h - 2.0f };
        sp_painter_fill(p, sel, 3.0f, th->selection);
    }

    if (n->data.input.len > 0) {
        sp__text_draw_line(p, font, tx, ty, t, n->data.input.len, sp_color_alpha(th->text, th->text.a * fade));
    } else if (n->data.input.placeholder && n->data.input.placeholder[0]) {
        SpColor ph = sp_color_alpha(th->text_muted, th->text_muted.a * fade);
        sp__text_draw_line(p, font, tx, ty, n->data.input.placeholder, strlen(n->data.input.placeholder), ph);
    }

    if (n->focused && enabled) {
        double phase = fmod(n->data.input.caret_clock, SP_CARET_PERIOD);
        if (phase < SP_CARET_VISIBLE) {
            float cx = floorf(tx + sp__text_width(font, t, n->data.input.caret) + 0.5f);
            SpRect cr = { cx, c.y + 3.0f, 1.8f, c.h - 6.0f };
            sp_painter_fill(p, cr, 1.0f, th->accent);
        }
    }
    sp_painter_pop_clip(p);

    if (!embedded) sp__paint_focus_ring(n, p, radius);
}
