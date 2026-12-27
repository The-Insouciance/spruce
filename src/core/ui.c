/* Spruce - UI context: lifecycle, input processing, focus, animations, frame */
#include "internal.h"
#include "sp_embedded_fonts.h"

/* ---- lifecycle -------------------------------------------------------------- */

SpUi *sp_ui_create(const SpTheme *theme) {
    SpUi *ui = (SpUi *)calloc(1, sizeof(SpUi));
    if (!ui) return NULL;
    ui->theme = theme ? *theme : sp_theme_dark();
    ui->window_focused = true;
    ui->cursor = SP_CURSOR_DEFAULT;
    ui->pixel_scale = 1.0f;
    sp__atlas_init(&ui->atlas);

    if (!ui->theme.font_body)
        ui->theme.font_body = sp_font_load_memory(ui, sp__font_inter_regular, sp__font_inter_regular_size, 15.0f);
    if (!ui->theme.font_bold)
        ui->theme.font_bold = sp_font_load_memory(ui, sp__font_inter_semibold, sp__font_inter_semibold_size, 15.0f);
    if (!ui->theme.font_title)
        ui->theme.font_title = sp_font_load_memory(ui, sp__font_inter_semibold, sp__font_inter_semibold_size, 20.0f);
    if (!ui->theme.font_display)
        ui->theme.font_display = sp_font_load_memory(ui, sp__font_inter_semibold, sp__font_inter_semibold_size, 32.0f);
    if (!ui->theme.font_small)
        ui->theme.font_small = sp_font_load_memory(ui, sp__font_inter_regular, sp__font_inter_regular_size, 13.0f);
    if (!ui->theme.font_mono)
        ui->theme.font_mono = sp_font_load_memory(ui, sp__font_jetbrains_mono, sp__font_jetbrains_mono_size, 14.0f);

    SpNode *root = sp__node_alloc(ui, SP_NODE_BOX, NULL);
    if (!root) {
        sp_ui_destroy(ui);
        return NULL;
    }
    root->name = sp__strdup("root");
    root->layout.direction = SP_DIR_COLUMN;
    ui->root = root;
    return ui;
}

void sp_ui_destroy(SpUi *ui) {
    if (!ui) return;
    ui->in_frame = false;
    if (ui->root) {
        SpNode *root = ui->root;
        ui->root = NULL;
        sp__node_destroy_tree(root);
    }
    sp__process_zombies(ui);
    free(ui->events);
    free(ui->zombies);
    free(ui->hubs);
    sp__atlas_free(&ui->atlas);
    sp__fonts_destroy(ui);
    sp__draw_free(&ui->draw);
    free(ui);
}

SpNode *sp_ui_root(SpUi *ui) { return ui ? ui->root : NULL; }

/* NOTE: sp_ui_set_window() is defined by the active platform backend, not
 * here: it attaches the window AND installs that backend's window-op table
 * (SpWindowOps) so header bars can act on the window. Headless builds never
 * link a backend, so ui->win_ops stays NULL and window actions no-op. */

/* ---- default header bar ------------------------------------------------------ */

/* Window-action handlers for the default header's buttons. They read the
 * attached window at event time, so they stay safe across theme/window
 * changes and no-op in headless use. */
static void header_action_close(const SpSignal *s, void *ud) {
    (void)s;
    SpUi *ui = (SpUi *)ud;
    if (ui->win_ops && ui->win_ops->request_close && ui->window)
        ui->win_ops->request_close(ui->window);
}
static void header_action_minimize(const SpSignal *s, void *ud) {
    (void)s;
    SpUi *ui = (SpUi *)ud;
    if (ui->win_ops && ui->win_ops->iconify && ui->window)
        ui->win_ops->iconify(ui->window);
}
static void header_action_maximize(const SpSignal *s, void *ud) {
    (void)s;
    SpUi *ui = (SpUi *)ud;
    const SpWindowOps *ops = ui->win_ops;
    if (ops && ops->set_maximized && ops->is_maximized && ui->window)
        ops->set_maximized(ui->window, !ops->is_maximized(ui->window));
}

/* Icons drawn with painter primitives (no font dependency): minimize is a
 * bar, maximize an outlined square. Close uses the button's "x" label. */
static void paint_minimize_icon(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    SpUi *ui = n->ui;
    float a = sp__node_effective_enabled(n) ? 1.0f : 0.45f;
    float cx = n->rect.x + n->rect.w * 0.5f;
    float cy = n->rect.y + n->rect.h * 0.5f;
    SpRect bar = { cx - 5.0f, cy - 0.75f, 10.0f, 1.5f };
    sp_painter_fill(p, bar, 0.75f, sp_color_alpha(ui->theme.text, ui->theme.text.a * a));
}
static void paint_maximize_icon(SpNode *n, SpPainter *p, void *ud) {
    (void)ud;
    SpUi *ui = n->ui;
    float a = sp__node_effective_enabled(n) ? 1.0f : 0.45f;
    SpRect sq = { n->rect.x + n->rect.w * 0.5f - 4.5f, n->rect.y + n->rect.h * 0.5f - 4.5f,
                  9.0f, 9.0f };
    sp_painter_outline(p, sq, 1.5f, sp_color_alpha(ui->theme.text, ui->theme.text.a * a), 1.2f);
}

/* Small flat window button: fixed square, ghost hover, painted icon. */
static SpNode *header_button(SpNode *bar, const char *text, SpPaintFn icon) {
    SpNode *b = sp_button_create(bar, text);
    if (!b) return NULL;
    sp_button_set_variant(b, SP_BUTTON_GHOST);
    sp_node_set_width(b, sp_px(44.0f));
    sp_node_set_radius(b, 4.0f);
    b->layout.pad[0] = b->layout.pad[2] = 0.0f;
    b->focus_on_click = false;
    if (icon) sp_node_set_paint(b, icon, NULL);
    return b;
}

void sp_ui_install_default_header(SpUi *ui, SpWindow *window) {
    if (!ui || !ui->root) return;
    /* prepend so app content added earlier stays below the bar */
    SpNode *bar = sp_header_create(ui->root);
    if (!bar) return;
    if (ui->root->child_count >= 2) {
        SpNode **ch = ui->root->children;
        SpNode *h = ch[ui->root->child_count - 1];
        memmove(&ch[1], &ch[0], (ui->root->child_count - 1) * sizeof(SpNode *));
        ch[0] = h;
    }
    bar->name = sp__strdup("default_header");

    /* centered title inside the space left of the buttons */
    SpNode *title_area = sp_box_create(bar);
    if (title_area) {
        sp_node_set_grow(title_area, 1.0f);
        title_area->layout.justify = SP_JUSTIFY_CENTER;
        title_area->layout.align = SP_ALIGN_CENTER;
        SpNode *title = sp_label_create(title_area, window && ui->win_ops && ui->win_ops->get_title
                                                          ? ui->win_ops->get_title(window)
                                                          : "");
        if (title) {
            title->layout.margin[0] = title->layout.margin[2] = 16.0f;
            ui->header_title = title;
        }
    }

    SpNode *buttons = sp_box_create(bar);
    if (buttons) {
        buttons->layout.direction = SP_DIR_ROW;
        buttons->layout.gap = 2.0f;
        sp_node_set_align(buttons, SP_ALIGN_STRETCH); /* buttons fill the bar height */
        SpNode *minb = header_button(buttons, "", paint_minimize_icon);
        SpNode *maxb = header_button(buttons, "", paint_maximize_icon);
        SpNode *closeb = header_button(buttons, "\xC3\x97", NULL); /* U+00D7 */
        if (closeb && closeb->data.button.label)
            sp_label_set_font(closeb->data.button.label, ui->theme.font_title);
        if (minb) sp_signal_connect(minb, SP_SIGNAL_PRESSED, header_action_minimize, ui, NULL);
        if (maxb) sp_signal_connect(maxb, SP_SIGNAL_PRESSED, header_action_maximize, ui, NULL);
        if (closeb) sp_signal_connect(closeb, SP_SIGNAL_PRESSED, header_action_close, ui, NULL);
    }
    sp__node_mark_dirty(ui);
}

SpTheme *sp_ui_theme(SpUi *ui) { return ui ? &ui->theme : NULL; }

void sp_ui_set_theme(SpUi *ui, const SpTheme *theme) {
    if (!ui) return;
    SpTheme old = ui->theme;
    ui->theme = theme ? *theme : sp_theme_dark();
    if (!ui->theme.font_body) ui->theme.font_body = old.font_body;
    if (!ui->theme.font_bold) ui->theme.font_bold = old.font_bold;
    if (!ui->theme.font_title) ui->theme.font_title = old.font_title;
    if (!ui->theme.font_display) ui->theme.font_display = old.font_display;
    if (!ui->theme.font_small) ui->theme.font_small = old.font_small;
    if (!ui->theme.font_mono) ui->theme.font_mono = old.font_mono;
    sp__node_mark_dirty(ui);
}

void sp_ui_request_redraw(SpUi *ui) {
    if (ui) ui->needs_redraw = true;
}

bool sp_ui_needs_redraw(const SpUi *ui) {
    return ui ? ui->needs_redraw : false;
}

void sp_ui_set_event_listener(SpUi *ui, void (*fn)(const SpEvent *ev, void *ud), void *ud) {
    if (!ui) return;
    ui->event_listener = fn;
    ui->event_listener_ud = ud;
}

void sp_ui_set_shortcut_hook(SpUi *ui, bool (*fn)(const SpEvent *ev, void *ud), void *ud) {
    if (!ui) return;
    ui->shortcut_fn = fn;
    ui->shortcut_ud = ud;
}

void sp_ui_set_pixel_scale(SpUi *ui, float pixel_scale) {
    if (!ui) return;
    if (!(pixel_scale > 0.0f)) pixel_scale = 1.0f;
    if (fabsf(pixel_scale - ui->pixel_scale) < 1e-4f) return;
    ui->pixel_scale = pixel_scale;
    /* Glyphs are cached at the rasterization scale; drop them so the next
     * layout/paint pass rasterizes at the new device resolution. Logical
     * layout metrics do not change. */
    sp__fonts_reset_glyphs(ui);
    sp__atlas_reset(&ui->atlas);
    sp_ui_request_redraw(ui);
}

void sp_ui_handle_event(SpUi *ui, const SpEvent *event) {
    if (!ui || !event) return;
    ui->needs_redraw = true;
    /* Observers see every event immediately, even before the next frame
     * consumes the queue (shortcuts, fullscreen toggles, logging). */
    if (ui->event_listener) ui->event_listener(event, ui->event_listener_ud);
    if (ui->event_count == ui->event_cap) {
        uint32_t nc = ui->event_cap ? ui->event_cap * 2 : 32;
        SpEvent *ne = (SpEvent *)realloc(ui->events, (size_t)nc * sizeof(SpEvent));
        if (!ne) return;
        ui->events = ne;
        ui->event_cap = nc;
    }
    ui->events[ui->event_count++] = *event;
}

/* ---- focus ------------------------------------------------------------------ */

void sp__ui_set_focus(SpUi *ui, SpNode *node) {
    if (node && (!sp__node_alive(node) || !node->focusable)) return;
    if (node == ui->focus) return;
    ui->needs_redraw = true;
    bool drain = sp__begin_deferred_destroy(ui);
    SpNode *old = ui->focus;
    if (old) {
        old->focused = false;
        ui->focus = NULL;
        if (sp__node_alive(old))
            sp__signal_emit(old, SP_SIGNAL_FOCUS_EXITED, SP_SIGNAL_DATA_NONE);
    }
    if (node && sp__node_alive(node) && node->focusable) {
        ui->focus = node;
        node->focused = true;
        if (node->type == SP_NODE_TEXT_INPUT) node->data.input.caret_clock = 0.0;
        sp__signal_emit(node, SP_SIGNAL_FOCUS_ENTERED, SP_SIGNAL_DATA_NONE);
    }
    if (drain) sp__end_deferred_destroy(ui);
}

void sp__ui_request_focus(SpUi *ui, SpNode *node) {
    if (!ui) return;
    if (ui->in_frame) {
        ui->pending_focus = node;
        ui->has_pending_focus = true;
    } else {
        sp__ui_set_focus(ui, node);
    }
}

void sp__ui_resolve_focus(SpUi *ui) {
    for (int guard = 0; guard < 8 && ui->has_pending_focus; guard++) {
        SpNode *target = ui->pending_focus;
        ui->has_pending_focus = false;
        ui->pending_focus = NULL;
        if (target && (!sp__node_alive(target) || !target->focusable)) continue;
        sp__ui_set_focus(ui, target);
    }
    ui->has_pending_focus = false;
    ui->pending_focus = NULL;
}

/* ---- hit testing & hover ----------------------------------------------------- */

static SpNode *hit_test_rec(SpNode *n, float x, float y, bool clip_active, SpRect clip) {
    if (!sp__node_alive(n) || !n->visible || !n->enabled) return NULL;
    if (clip_active && !sp_rect_contains(clip, x, y)) return NULL;

    SpRect child_clip = clip;
    bool child_clipped = clip_active;
    if (n->layout.clip || n->type == SP_NODE_SCROLL) {
        SpRect cr = n->type == SP_NODE_SCROLL ? sp__node_content_rect(n) : n->rect;
        child_clip = clip_active ? sp_rect_intersect(clip, cr) : cr;
        child_clipped = true;
    }
    if (n->laid_out) {
        if (n->type == SP_NODE_SCROLL && n->mouse_filter == SP_MOUSE_STOP &&
            sp__scroll_hit_scrollbar(n, x, y))
            return n;
        for (uint32_t i = n->child_count; i > 0; i--) {
            SpNode *c = n->children[i - 1];
            SpNode *hit = hit_test_rec(c, x, y, child_clipped, child_clip);
            if (hit) return hit;
        }
        if (n->mouse_filter == SP_MOUSE_STOP && sp_rect_contains(n->rect, x, y))
            return n;
    }
    return NULL;
}

SpNode *sp__hit_test(SpUi *ui, float x, float y) {
    if (!ui->root) return NULL;
    return hit_test_rec(ui->root, x, y, false, ui->screen);
}

static void emit_pointer(SpUi *ui, SpNode *node, const char *name, SpMouseButton button) {
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.pointer.x = ui->pointer.x;
    d.pointer.y = ui->pointer.y;
    d.pointer.button = button;
    d.pointer.mods = ui->mods;
    sp__signal_emit(node, name, d);
}

static void update_hover(SpUi *ui) {
    SpNode *target = NULL;
    if (ui->captured) {
        SpNode *c = sp__node_alive(ui->captured) ? ui->captured : NULL;
        if (c && ui->pointer_inside &&
            sp_rect_contains(c->rect, ui->pointer.x, ui->pointer.y))
            target = c;
    } else if (ui->pointer_inside && ui->window_focused) {
        target = sp__hit_test(ui, ui->pointer.x, ui->pointer.y);
    }
    if (ui->hovered && !sp__node_alive(ui->hovered)) ui->hovered = NULL;
    if (target == ui->hovered) {
        ui->cursor = ui->hovered ? ui->hovered->cursor : SP_CURSOR_DEFAULT;
        return;
    }
    SpNode *old = ui->hovered;
    ui->hovered = target;
    ui->needs_redraw = true;
    if (old) {
        old->hovered = false;
        if (sp__node_alive(old)) emit_pointer(ui, old, SP_SIGNAL_POINTER_EXITED, SP_MOUSE_NONE);
    }
    if (target && sp__node_alive(target) && ui->hovered == target) {
        target->hovered = true;
        if (!ui->captured) emit_pointer(ui, target, SP_SIGNAL_POINTER_ENTERED, SP_MOUSE_NONE);
    }
    SpNode *h = (ui->hovered && sp__node_alive(ui->hovered)) ? ui->hovered : NULL;
    ui->cursor = h ? h->cursor : SP_CURSOR_DEFAULT;
}

/* ---- event processing -------------------------------------------------------- */

static void cancel_capture(SpUi *ui) {
    SpNode *c = ui->captured;
    if (!c) return;
    ui->captured = NULL;
    if (!sp__node_alive(c)) return;
    c->active = false;
    if (c->type == SP_NODE_SLIDER) c->data.slider.dragging = false;
    else if (c->type == SP_NODE_TEXT_INPUT) c->data.input.dragging = false;
    else if (c->type == SP_NODE_COLOR_PICKER) c->data.colorpicker.dragging = false;
    else if (c->type == SP_NODE_SCROLL) { c->data.scroll.dragging_y = false; c->data.scroll.dragging_x = false; }
}

static void collect_focusable(SpNode *n, SpNode ***arr, uint32_t *count, uint32_t *cap) {
    if (!sp__node_alive(n) || !n->visible || !sp__node_effective_enabled(n)) return;
    if (n->focusable && n->laid_out) {
        if (*count == *cap) {
            uint32_t nc = *cap ? *cap * 2 : 16;
            SpNode **na = (SpNode **)realloc(*arr, (size_t)nc * sizeof(SpNode *));
            if (!na) return;
            *arr = na;
            *cap = nc;
        }
        (*arr)[(*count)++] = n;
    }
    for (uint32_t i = 0; i < n->child_count; i++)
        collect_focusable(n->children[i], arr, count, cap);
}

static void focus_step(SpUi *ui, int dir) {
    SpNode **arr = NULL;
    uint32_t count = 0, cap = 0;
    collect_focusable(ui->root, &arr, &count, &cap);
    if (count == 0) {
        free(arr);
        ui->focus_visible = true;
        sp__ui_request_focus(ui, NULL);
        return;
    }
    int cur = -1;
    for (uint32_t i = 0; i < count; i++)
        if (arr[i] == ui->focus) { cur = (int)i; break; }
    int next;
    if (cur < 0) next = dir > 0 ? 0 : (int)count - 1;
    else next = (cur + dir + (int)count) % (int)count;
    SpNode *target = arr[next];
    free(arr);
    ui->focus_visible = true;
    sp__ui_request_focus(ui, target);
    sp__ui_resolve_focus(ui);
}

static void handle_pointer_down(SpUi *ui, SpMouseButton button, float x, float y) {
    ui->pointer = sp_vec2(x, y);
    ui->pointer_inside = true;
    if (button >= 0 && button < SP_MOUSE_COUNT) ui->mouse_buttons |= (1u << button);
    update_hover(ui);
    SpNode *target = sp__hit_test(ui, x, y);
    ui->focus_visible = false;

    if (!target) {
        sp__ui_set_focus(ui, NULL);
        sp__ui_resolve_focus(ui);
        update_hover(ui);
        return;
    }

    if (target->focusable && target->focus_on_click) sp__ui_set_focus(ui, target);
    else if (!target->focusable) sp__ui_set_focus(ui, NULL);
    /* focusable but click-focus disabled: leave keyboard focus where it is
     * (standard desktop behavior for toolbar-style buttons) */
    if (!sp__node_alive(target)) return;

    if (button == SP_MOUSE_LEFT) {
        ui->captured = target;
        target->active = true;
        switch (target->type) {
        case SP_NODE_BUTTON: sp__button_on_press(target, ui); break;
        case SP_NODE_CHECKBOX: sp__checkbox_on_press(target, ui); break;
        case SP_NODE_RADIO: sp__radio_on_press(target, ui); break;
        case SP_NODE_SLIDER: sp__slider_on_press(target, ui, x); break;
        case SP_NODE_TEXT_INPUT: sp__textinput_on_press(target, ui, x); break;
        case SP_NODE_SEARCH_BAR: sp__searchbar_on_press(target, ui, x); break;
        case SP_NODE_COLOR_PICKER: sp__colorpicker_on_press(target, ui, x, y); break;
        case SP_NODE_SWITCH: sp__switch_on_press(target, ui); break;
        case SP_NODE_SCROLL: sp__scroll_on_press(target, ui, x, y); break;
        case SP_NODE_HEADER: sp__header_on_press(target, ui, x, y); break;
        default: break;
        }
    }
    if (sp__node_alive(target)) emit_pointer(ui, target, SP_SIGNAL_POINTER_DOWN, button);
    sp__ui_resolve_focus(ui);
    update_hover(ui);
}

static void handle_pointer_up(SpUi *ui, SpMouseButton button, float x, float y) {
    ui->pointer = sp_vec2(x, y);
    if (button >= 0 && button < SP_MOUSE_COUNT) ui->mouse_buttons &= ~(1u << button);

    SpNode *cap = ui->captured;
    if (cap && sp__node_alive(cap) && button == SP_MOUSE_LEFT) {
        bool inside = sp_rect_contains(cap->rect, x, y);
        bool activated = false;
        switch (cap->type) {
        case SP_NODE_BUTTON: activated = sp__button_on_release(cap, ui, inside, button); break;
        case SP_NODE_CHECKBOX: activated = sp__checkbox_on_release(cap, ui, inside, button); break;
        case SP_NODE_RADIO: activated = sp__radio_on_release(cap, ui, inside, button); break;
        case SP_NODE_SLIDER: activated = sp__slider_on_release(cap, ui, inside, button); break;
        case SP_NODE_TEXT_INPUT: activated = sp__textinput_on_release(cap, ui, inside, button); break;
        case SP_NODE_SEARCH_BAR: activated = sp__searchbar_on_release(cap, ui, inside, button); break;
        case SP_NODE_COLOR_PICKER: activated = sp__colorpicker_on_release(cap, ui, inside, button); break;
        case SP_NODE_SWITCH: activated = sp__switch_on_release(cap, ui, inside, button); break;
        case SP_NODE_SCROLL: activated = sp__scroll_on_release(cap, ui, inside, button); break;
        default: break;
        }
        cap->active = false;
        ui->captured = NULL;
        if (sp__node_alive(cap)) {
            emit_pointer(ui, cap, SP_SIGNAL_POINTER_UP, button);
            if (activated && sp__node_alive(cap))
                emit_pointer(ui, cap, SP_SIGNAL_CLICKED, button);
        }
    } else{
        SpNode *target = sp__hit_test(ui, x, y);
        if (target && sp__node_alive(target)) emit_pointer(ui, target, SP_SIGNAL_POINTER_UP, button);
    }
    sp__ui_resolve_focus(ui);
    update_hover(ui);
}

static void handle_key_down(SpUi *ui, const SpEvent *ev) {
    SpKey code = ev->key.code;
    uint32_t mods = ev->key.mods;
    ui->mods = mods;
    bool handled = false;
    SpNode *focus = ui->focus;
    if (focus && sp__node_alive(focus) && sp__node_effective_enabled(focus)) {
        switch (focus->type) {
        case SP_NODE_BUTTON: handled = sp__button_on_key(focus, ui, code, mods); break;
        case SP_NODE_CHECKBOX: handled = sp__checkbox_on_key(focus, ui, code, mods); break;
        case SP_NODE_RADIO: handled = sp__radio_on_key(focus, ui, code, mods); break;
        case SP_NODE_SLIDER: handled = sp__slider_on_key(focus, ui, code, mods); break;
        case SP_NODE_TEXT_INPUT: handled = sp__textinput_on_key(focus, ui, code, mods); break;
        case SP_NODE_COLOR_PICKER: handled = sp__colorpicker_on_key(focus, ui, code, mods); break;
        case SP_NODE_SWITCH: handled = sp__switch_on_key(focus, ui, code, mods); break;
        default: break;
        }
        if (sp__node_alive(focus)) {
            SpSignalData d;
            memset(&d, 0, sizeof(d));
            d.key.key = code;
            d.key.mods = mods;
            sp__signal_emit(focus, SP_SIGNAL_KEY_DOWN, d);
        }
    }
    sp__ui_resolve_focus(ui);
    if (!handled && code == SP_KEY_TAB && !ev->key.repeat) {
        focus_step(ui, (mods & SP_MOD_SHIFT) ? -1 : 1);
    }
}

static void process_event(SpUi *ui, const SpEvent *ev) {
    /* consumable app-level shortcuts run before any widget/focus dispatch */
    if (ui->shortcut_fn && ui->shortcut_fn(ev, ui->shortcut_ud)) return;
    switch (ev->type) {
    case SP_EVENT_FOCUS:
        ui->window_focused = ev->focus.focused;
        if (!ev->focus.focused) {
            ui->mouse_buttons = 0;
            cancel_capture(ui);
        }
        update_hover(ui);
        break;
    case SP_EVENT_MODIFIERS:
        ui->mods = ev->modifiers.mods;
        break;
    case SP_EVENT_POINTER_ENTER:
        ui->pointer = sp_vec2(ev->pointer.x, ev->pointer.y);
        ui->pointer_inside = true;
        update_hover(ui);
        break;
    case SP_EVENT_POINTER_LEAVE:
        ui->pointer_inside = false;
        update_hover(ui);
        break;
    case SP_EVENT_POINTER_MOVE: {
        ui->pointer = sp_vec2(ev->pointer.x, ev->pointer.y);
        ui->pointer_inside = true;
        SpNode *c = ui->captured;
        if (c && sp__node_alive(c)) {
            ui->pointer = sp_vec2(ev->pointer.x, ev->pointer.y);
            switch (c->type) {
            case SP_NODE_SLIDER: sp__slider_on_drag(c, ui, ev->pointer.x); break;
            case SP_NODE_TEXT_INPUT: sp__textinput_on_drag(c, ui, ev->pointer.x, ui->mods); break;
            case SP_NODE_COLOR_PICKER: sp__colorpicker_on_drag(c, ui, ev->pointer.x, ev->pointer.y); break;
            case SP_NODE_SCROLL: sp__scroll_on_drag(c, ui, ev->pointer.y); break;
            case SP_NODE_HEADER: sp__header_on_drag(c, ui, ev->pointer.x, ev->pointer.y); break;
            default: break;
            }
        }
        update_hover(ui);
        break;
    }
    case SP_EVENT_POINTER_DOWN:
        handle_pointer_down(ui, ev->button.which, ev->button.x, ev->button.y);
        break;
    case SP_EVENT_POINTER_UP:
        handle_pointer_up(ui, ev->button.which, ev->button.x, ev->button.y);
        break;
    case SP_EVENT_POINTER_WHEEL: {
        ui->pointer = sp_vec2(ev->wheel.x, ev->wheel.y);
        ui->pointer_inside = true;
        SpNode *hit = sp__hit_test(ui, ev->wheel.x, ev->wheel.y);
        SpNode *sc = NULL;
        for (SpNode *a = hit; a; a = a->parent) {
            if (a->type == SP_NODE_SCROLL) { sc = a; break; }
        }
        if (sc) {
            sp__scroll_on_wheel(sc, ui, ev->wheel.dx, ev->wheel.dy);
            sp__node_mark_dirty(ui);
        }
        break;
    }
    case SP_EVENT_KEY_DOWN:
        handle_key_down(ui, ev);
        break;
    case SP_EVENT_KEY_UP:
        ui->mods = ev->key.mods;
        break;
    case SP_EVENT_TEXT:
        if (ui->focus && sp__node_alive(ui->focus) && ui->focus->type == SP_NODE_TEXT_INPUT &&
            sp__node_effective_enabled(ui->focus)) {
            sp__textinput_on_text(ui->focus, ui, ev->text.utf8);
        }
        break;
    default:
        break;
    }
    sp__ui_resolve_focus(ui);
}

/* ---- animations -------------------------------------------------------------- */

static void animate_toward(float *cur, float target, float dt, float tau, bool *moving) {
    float diff = target - *cur;
    if (fabsf(diff) < 0.002f) {
        *cur = target;
        return;
    }
    if (dt > 0.0f) {
        *cur += diff * (1.0f - expf(-dt / tau));
        if (*cur < 0.0f) *cur = 0.0f;
        if (*cur > 1.0f) *cur = 1.0f;
    }
    if (fabsf(target - *cur) < 0.002f) *cur = target;
    else *moving = true;
}

static void update_animations(SpUi *ui, SpNode *n, float dt) {
    if (!sp__node_alive(n) || !n->visible) return;
    switch (n->type) {
    case SP_NODE_BUTTON:
    case SP_NODE_CHECKBOX:
    case SP_NODE_RADIO:
    case SP_NODE_SLIDER:
    case SP_NODE_TEXT_INPUT:
    case SP_NODE_SEARCH_BAR:
    case SP_NODE_SWITCH:
    case SP_NODE_SCROLL: {
        bool enabled = sp__node_effective_enabled(n);
        float hover_target = (ui->hovered == n && enabled) ? 1.0f : 0.0f;
        float press_target = (ui->captured == n && n->active) ? 1.0f : 0.0f;
        animate_toward(&n->hover_t, hover_target, dt, 0.06f, &ui->animating);
        animate_toward(&n->press_t, press_target, dt, 0.045f, &ui->animating);
        if (n->type == SP_NODE_TEXT_INPUT) sp__textinput_update(n, ui, ui->raw_dt);
        if (n->type == SP_NODE_SWITCH) {
            animate_toward(&n->data.switch_.toggle_t,
                           n->data.switch_.checked ? 1.0f : 0.0f,
                           dt, 0.06f, &ui->animating);
        }
        break;
    }
    case SP_NODE_SPINNER:
        if (sp__node_effective_enabled(n)) ui->animating = true;
        break;
    default:
        break;
    }
    /* the default header's title follows the window title */
    if (n == ui->header_title && ui->win_ops && ui->win_ops->get_title && ui->window) {
        const char *t = ui->win_ops->get_title(ui->window);
        if (t && !sp__str_eq(t, sp_label_get_text(n))) sp_label_set_text(n, t);
    }
    for (uint32_t i = 0; i < n->child_count; i++)
        update_animations(ui, n->children[i], dt);
}

static void compute_timeout(SpUi *ui) {
    if (ui->animating) {
        ui->next_timeout_ms = 0;
        return;
    }
    SpNode *f = ui->focus;
    if (f && sp__node_alive(f) && f->type == SP_NODE_TEXT_INPUT && sp__node_effective_enabled(f)) {
        double phase = fmod(f->data.input.caret_clock, SP_CARET_PERIOD);
        if (phase < 0.0) phase += SP_CARET_PERIOD;
        double rem = phase < SP_CARET_VISIBLE ? (SP_CARET_VISIBLE - phase) : (SP_CARET_PERIOD - phase);
        int ms = (int)ceil(rem * 1000.0);
        if (ms < 1) ms = 1;
        ui->next_timeout_ms = ms;
        return;
    }
    ui->next_timeout_ms = -1;
}

/* ---- frame ------------------------------------------------------------------- */

const SpDrawList *sp_ui_frame(SpUi *ui, float width, float height, float dt) {
    if (!ui) return NULL;
    if (dt < 0.0f) dt = 0.0f;
    if (width < 0.0f) width = 0.0f;
    if (height < 0.0f) height = 0.0f;
    float raw_dt = dt;
    if (dt > 0.25f) dt = 0.25f;

    ui->in_frame = true;
    ui->tree_dirty = false;
    ui->animating = false;
    ui->needs_redraw = false;
    ui->width = width;
    ui->height = height;
    ui->screen = sp_rect(0.0f, 0.0f, width, height);
    ui->dt = dt;
    ui->raw_dt = raw_dt;
    ui->time += (double)dt;

    sp__layout_run(ui, width, height);
    sp__draw_reset(&ui->draw);
    sp__painter_begin(&ui->painter, ui, &ui->draw, ui->screen);

    sp__ui_resolve_focus(ui);
    uint32_t n_events = ui->event_count;
    SpEvent *batch = NULL;
    if (n_events > 0) {
        batch = (SpEvent *)malloc((size_t)n_events * sizeof(SpEvent));
        if (batch) {
            memcpy(batch, ui->events, (size_t)n_events * sizeof(SpEvent));
            ui->event_count = 0; /* events queued by handlers wait for next frame */
        }
    }
    for (uint32_t i = 0; i < n_events; i++) {
        if (batch) {
            process_event(ui, &batch[i]);
        } else {
            SpEvent ev = ui->events[i];
            process_event(ui, &ev);
        }
    }
    free(batch);
    if (!batch) ui->event_count = 0;
    sp__ui_resolve_focus(ui);

    if (ui->tree_dirty) sp__layout_run(ui, width, height);

    update_animations(ui, ui->root, dt);
    /* State changes made while processing this frame are included in the
     * paint below; only requests raised after painting (e.g. from destroyed
     * handlers) need another frame. */
    ui->needs_redraw = false;
    sp__paint_frame(ui);
    if (!ui->defer_destruction) sp__process_zombies(ui);
    compute_timeout(ui);
    ui->in_frame = false;
    return &ui->draw;
}

const SpDrawList *sp_ui_draw_list(const SpUi *ui) { return ui ? &ui->draw : NULL; }
const SpAtlas *sp_ui_atlas(const SpUi *ui) { return ui ? &ui->atlas : NULL; }

SpFrame sp_ui_get_frame(const SpUi *ui, float pixel_scale) {
    SpFrame f;
    memset(&f, 0, sizeof(f));
    if (!ui) return f;
    f.draw_list = &ui->draw;
    f.atlas = &ui->atlas;
    f.width = ui->width;
    f.height = ui->height;
    f.scale = pixel_scale > 0.0f ? pixel_scale : 1.0f;
    f.clear_color = ui->theme.bg;
    return f;
}
int sp_ui_next_timeout_ms(const SpUi *ui) {
    if (!ui) return -1;
    if (ui->event_count || ui->needs_redraw) return 0;
    return ui->next_timeout_ms;
}
bool sp_ui_is_animating(const SpUi *ui) { return ui ? ui->animating : false; }
SpCursor sp_ui_get_cursor(const SpUi *ui) { return ui ? ui->cursor : SP_CURSOR_DEFAULT; }
float sp_ui_time(const SpUi *ui) { return ui ? (float)ui->time : 0.0f; }
