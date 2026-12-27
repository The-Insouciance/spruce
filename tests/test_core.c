/* Spruce - headless core tests (API, tree, signals, layout, widgets, draw) */
#include "internal.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;
static const char *g_current = "";

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        fprintf(stderr, "FAIL [%s] %s:%d: %s\n", g_current, __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CHECK_NEAR(a, b, eps) do { \
    double _a = (double)(a), _b = (double)(b); \
    g_checks++; \
    if (fabs(_a - _b) > (eps)) { \
        g_failures++; \
        fprintf(stderr, "FAIL [%s] %s:%d: %s = %.4f, expected %.4f (+-%g)\n", \
                g_current, __FILE__, __LINE__, #a, _a, _b, (double)(eps)); \
    } \
} while (0)

#define RUN(fn) do { \
    g_current = #fn; \
    int before = g_failures; \
    fn(); \
    printf("  %-32s %s\n", #fn, g_failures == before ? "ok" : "FAILED"); \
} while (0)

static void push_move(SpUi *ui, float x, float y) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_MOVE;
    ev.pointer.x = x;
    ev.pointer.y = y;
    sp_ui_handle_event(ui, &ev);
}

static void push_leave(SpUi *ui) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_LEAVE;
    sp_ui_handle_event(ui, &ev);
}

static void push_button(SpUi *ui, SpEventType type, SpMouseButton which, float x, float y) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.button.which = which;
    ev.button.x = x;
    ev.button.y = y;
    sp_ui_handle_event(ui, &ev);
}

static void push_key(SpUi *ui, SpKey key, uint32_t mods) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_KEY_DOWN;
    ev.key.code = key;
    ev.key.mods = mods;
    sp_ui_handle_event(ui, &ev);
}

static void push_text(SpUi *ui, const char *utf8) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_TEXT;
    snprintf(ev.text.utf8, sizeof(ev.text.utf8), "%s", utf8);
    sp_ui_handle_event(ui, &ev);
}

static void push_wheel(SpUi *ui, float x, float y, float dx, float dy) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_POINTER_WHEEL;
    ev.wheel.x = x;
    ev.wheel.y = y;
    ev.wheel.dx = dx;
    ev.wheel.dy = dy;
    sp_ui_handle_event(ui, &ev);
}

static void push_resize(SpUi *ui, uint32_t w, uint32_t h) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_RESIZE;
    ev.resize.width = w;
    ev.resize.height = h;
    sp_ui_handle_event(ui, &ev);
}

static void click_at(SpUi *ui, float x, float y) {
    push_move(ui, x, y);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, x, y);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, x, y);
    sp_ui_frame(ui, 400, 300, 0.0f);
}

/* ---- color --------------------------------------------------------------- */

static void test_colors(void) {
    SpColor c = sp_color_hex(0x3366CC, 0.5f);
    CHECK_NEAR(c.r, 0x33 / 255.0f, 1e-5);
    CHECK_NEAR(c.g, 0x66 / 255.0f, 1e-5);
    CHECK_NEAR(c.b, 0xCC / 255.0f, 1e-5);
    CHECK_NEAR(c.a, 0.5f, 1e-5);

    SpColor r = sp_color_rgb(255, 0, 128);
    CHECK_NEAR(r.a, 1.0f, 1e-6);
    CHECK_NEAR(r.b, 128 / 255.0f, 1e-5);

    SpColor m = sp_color_mix(sp_color_rgb(0, 0, 0), sp_color_rgb(255, 255, 255), 0.25f);
    CHECK_NEAR(m.r, 0.25f, 1e-5);
    CHECK_NEAR(sp_color_alpha(r, 0.1f).a, 0.1f, 1e-6);
    CHECK_NEAR(sp_color_lighten(sp_color_rgb(0, 0, 0), 0.5f).r, 0.5f, 1e-5);
    CHECK_NEAR(sp_color_darken(sp_color_rgb(255, 255, 255), 0.5f).g, 0.5f, 1e-5);

    uint32_t packed = sp_color_pack(sp_color_rgba(0x12, 0x34, 0x56, 0x78));
    CHECK((packed & 0xFF) == 0x12);
    CHECK(((packed >> 8) & 0xFF) == 0x34);
    CHECK(((packed >> 16) & 0xFF) == 0x56);
    CHECK(((packed >> 24) & 0xFF) == 0x78);

    SpRect a = sp_rect(0, 0, 10, 10), b = sp_rect(5, 5, 10, 10);
    SpRect i = sp_rect_intersect(a, b);
    CHECK_NEAR(i.x, 5, 1e-6);
    CHECK_NEAR(i.w, 5, 1e-6);
    CHECK(sp_rect_contains(b, 6, 6));
    CHECK(!sp_rect_contains(b, 20, 6));
}

/* ---- tree & destruction --------------------------------------------------- */

typedef struct DestroyCtx {
    int count;
    SpNode *last_emitter;
    SpNode *expected_emitter;
    void *last_ptr;
} DestroyCtx;

static void on_destroyed(const SpSignal *sig, void *ud) {
    DestroyCtx *ctx = (DestroyCtx *)ud;
    ctx->count++;
    ctx->last_emitter = sig->emitter;
    ctx->last_ptr = sig->data.ptr;
}

static void test_tree_basics(void) {
    SpUi *ui = sp_ui_create(NULL);
    CHECK(ui != NULL);
    SpNode *root = sp_ui_root(ui);
    CHECK(root != NULL);
    CHECK(sp_node_get_parent(root) == NULL);
    CHECK(sp_node_get_ui(root) == ui);
    CHECK(sp_node_get_type(root) == SP_NODE_BOX);

    SpNode *box = sp_node_create(root);
    CHECK(box != NULL);
    CHECK(sp_node_get_parent(box) == root);
    CHECK(sp_node_get_ui(box) == ui);
    CHECK(sp_node_get_type(box) == SP_NODE_BOX);
    CHECK(sp_node_get_child_count(root) == 1);
    CHECK(sp_node_get_child(root, 0) == box);
    CHECK(sp_node_get_child(root, 1) == NULL);
    CHECK(sp_node_get_mouse_filter(box) == SP_MOUSE_PASS);

    sp_node_set_name(box, "panel");
    CHECK(strcmp(sp_node_get_name(box), "panel") == 0);
    int marker = 42;
    sp_node_set_userdata(box, &marker);
    CHECK(sp_node_get_userdata(box) == &marker);
    CHECK(sp_node_get_hovered(ui) == NULL);
    CHECK(sp_node_get_focus(ui) == NULL);

    SpNode *label = sp_label_create(box, "hello");
    CHECK(sp_node_get_type(label) == SP_NODE_LABEL);
    CHECK(strcmp(sp_label_get_text(label), "hello") == 0);
    CHECK(sp_node_get_child_count(box) == 1);

    sp_node_set_visible(label, false);
    CHECK(!sp_node_is_visible(label));
    sp_node_set_visible(label, true);
    sp_node_set_enabled(box, false);
    CHECK(!sp_node_is_enabled(box));
    CHECK(!sp_node_is_enabled(label));
    sp_node_set_enabled(box, true);
    CHECK(sp_node_is_enabled(label));

    sp_node_destroy(box);
    CHECK(sp_node_get_child_count(root) == 0);
    sp_ui_destroy(ui);
}

static void test_immediate_destroy_signal(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *box = sp_box_create(root);
    SpNode *child = sp_label_create(box, "x");

    DestroyCtx dc;
    memset(&dc, 0, sizeof(dc));
    SpConnection c1, c2;
    CHECK(sp_signal_connect(box, SP_SIGNAL_DESTROYED, on_destroyed, &dc, &c1));
    CHECK(sp_signal_connect(child, SP_SIGNAL_DESTROYED, on_destroyed, &dc, &c2));

    sp_node_destroy(box);
    CHECK(dc.count == 2);
    CHECK(dc.last_ptr == box || dc.last_ptr == child);
    CHECK(sp_node_get_child_count(root) == 0);

    /* Stale connection handles are harmless. */
    sp_signal_disconnect(c1);
    sp_signal_disconnect(c2);
    sp_ui_destroy(ui);
}

static void test_root_cannot_be_destroyed(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *c = sp_box_create(root);
    sp_node_destroy(root); /* logs an error but must keep the tree valid */
    CHECK(sp_ui_root(ui) == root);
    CHECK(sp_node_get_child_count(root) == 1);
    CHECK(sp_node_get_child(root, 0) == c);
    (void)c;
    sp_ui_destroy(ui);
}

/* ---- signals -------------------------------------------------------------- */

typedef struct SignalCtx {
    int a_count, b_count;
    SpSignal last;
    SpSignalData last_data;
    bool connected_second;
    SpNode *emitter;
    SpNode *other;
} SignalCtx;

static void on_sig_b(const SpSignal *sig, void *ud);

static void on_sig_a(const SpSignal *sig, void *ud) {
    SignalCtx *ctx = (SignalCtx *)ud;
    ctx->a_count++;
    ctx->last = *sig;
    ctx->last_data = sig->data;
    if (!ctx->connected_second && ctx->emitter) {
        ctx->connected_second = true;
        sp_signal_connect(ctx->emitter, "custom", on_sig_b, ctx, NULL);
    }
}

static void on_sig_b(const SpSignal *sig, void *ud) {
    SignalCtx *ctx = (SignalCtx *)ud;
    ctx->b_count++;
    ctx->last = *sig;
    ctx->last_data = sig->data;
}

static void test_signal_basics(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *btn = sp_button_create(sp_ui_root(ui), "b");
    SignalCtx ctx;
    memset(&ctx, 0, sizeof(ctx));

    SpConnection ca = {0}, cb = {0}, cc = {0};
    CHECK(sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_sig_a, &ctx, &ca));
    CHECK(sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_sig_b, &ctx, &cb));
    CHECK(ca.id != cb.id);
    CHECK(ca.ui == ui);

    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.i = 123;
    CHECK(sp_signal_emit(btn, SP_SIGNAL_PRESSED, d) == 2);
    CHECK(ctx.a_count == 1 && ctx.b_count == 1);
    CHECK(strcmp(ctx.last.name, SP_SIGNAL_PRESSED) == 0);
    CHECK(ctx.last.emitter == btn);
    CHECK(ctx.last_data.i == 123);

    /* Disconnect one; remaining still fires. */
    sp_signal_disconnect(ca);
    sp_signal_disconnect(ca); /* idempotent */
    CHECK(sp_signal_emit(btn, SP_SIGNAL_PRESSED, d) == 1);
    CHECK(ctx.a_count == 1 && ctx.b_count == 2);

    /* Disconnect all for one signal. */
    sp_signal_disconnect_all(btn, SP_SIGNAL_PRESSED);
    CHECK(sp_signal_emit(btn, SP_SIGNAL_PRESSED, d) == 0);
    CHECK(ctx.b_count == 2);

    /* Emitting a signal nobody listens to is harmless. */
    CHECK(sp_signal_emit(btn, SP_SIGNAL_CLICKED, d) == 0);

    /* Unknown signals are rejected and not declared. */
    CHECK(!sp_signal_has(btn, "nope"));
    CHECK(!sp_signal_connect(btn, "nope", on_sig_a, &ctx, &cc));
    CHECK(sp_signal_emit(btn, "nope", d) == 0);
    CHECK(sp_signal_has(btn, SP_SIGNAL_CLICKED));
    CHECK(sp_signal_has(btn, SP_SIGNAL_DESTROYED));
    CHECK(sp_signal_has(btn, SP_SIGNAL_PRESSED));
    /* "toggled" belongs to Button too. */
    CHECK(sp_signal_has(btn, SP_SIGNAL_TOGGLED));
    CHECK(!sp_signal_has(sp_label_create(sp_ui_root(ui), "l"), SP_SIGNAL_PRESSED));

    sp_ui_destroy(ui);
}

static void test_signal_custom_and_connect_in_handler(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *a = sp_node_create(root);
    SpNode *b = sp_node_create(root);

    SignalCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.emitter = a;
    ctx.other = b;
    CHECK(sp_node_define_signal(a, "custom"));
    CHECK(sp_node_define_signal(a, "custom")); /* idempotent */
    CHECK(sp_signal_has(a, "custom"));
    CHECK(!sp_signal_has(b, "custom"));
    CHECK(!sp_signal_has(a, "other"));

    sp_signal_disconnect_all(a, NULL);
    CHECK(sp_signal_connect(a, "custom", on_sig_a, &ctx, NULL));

    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.i = 7;
    CHECK(sp_signal_emit(a, "custom", d) == 1);
    CHECK(ctx.a_count == 1 && ctx.b_count == 0);
    CHECK(ctx.connected_second);

    /* Listener connected during emission is not invoked for that emission. */
    CHECK(sp_signal_emit(a, "custom", d) == 2);
    CHECK(ctx.a_count == 2 && ctx.b_count == 1);

    sp_ui_destroy(ui);
}

typedef struct DestroyInSignalCtx {
    SpNode *target;
    int destroyed;
    int clicks;
} DestroyInSignalCtx;

static void on_destroy_emitter(const SpSignal *sig, void *ud) {
    (void)sig;
    DestroyInSignalCtx *c = (DestroyInSignalCtx *)ud;
    c->destroyed++;
}

static void on_destroy_emitter_handler(const SpSignal *sig, void *ud) {
    (void)sig;
    DestroyInSignalCtx *c = (DestroyInSignalCtx *)ud;
    sp_node_destroy(c->target);
}

static void on_clicked_after_destroy(const SpSignal *sig, void *ud) {
    (void)sig;
    DestroyInSignalCtx *c = (DestroyInSignalCtx *)ud;
    c->clicks++;
}

static void test_destroy_emitter_in_handler_outside_frame(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *box = sp_box_create(root);
    DestroyInSignalCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.target = box;
    CHECK(sp_signal_connect(box, SP_SIGNAL_DESTROYED, on_destroy_emitter, &ctx, NULL));
    CHECK(sp_signal_connect(box, "go", on_destroy_emitter_handler, &ctx, NULL) == false);
    CHECK(sp_node_define_signal(box, "go"));
    CHECK(sp_signal_connect(box, "go", on_destroy_emitter_handler, &ctx, NULL));
    CHECK(sp_signal_connect(box, "go", on_clicked_after_destroy, &ctx, NULL));

    SpSignalData d;
    memset(&d, 0, sizeof(d));
    sp_signal_emit(box, "go", d);
    CHECK(ctx.destroyed == 1);
    CHECK(ctx.clicks == 0); /* loop stops when owner dies */
    CHECK(sp_node_get_child_count(root) == 0);
    sp_ui_destroy(ui);
}

static void test_signal_payloads_public_emit(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *slider = sp_slider_create(sp_ui_root(ui), 0, 10, 5);
    SignalCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    CHECK(sp_signal_connect(slider, SP_SIGNAL_VALUE_CHANGED, on_sig_a, &ctx, NULL));

    sp_slider_set_value(slider, 7.5);
    CHECK(ctx.a_count == 1);
    CHECK_NEAR(ctx.last_data.f, 7.5, 1e-9);
    sp_slider_set_value(slider, 7.5);
    CHECK(ctx.a_count == 1);
    sp_slider_set_value_no_signal(slider, 2.0);
    CHECK(ctx.a_count == 1);
    CHECK_NEAR(sp_slider_get_value(slider), 2.0, 1e-9);

    sp_slider_set_step(slider, 0.5);
    sp_slider_set_value(slider, 2.3);
    CHECK_NEAR(sp_slider_get_value(slider), 2.5, 1e-9);

    /* Emitting a widget signal manually with arbitrary data. */
    SpSignalData d;
    memset(&d, 0, sizeof(d));
    d.f = 3.25;
    CHECK(sp_signal_emit(slider, SP_SIGNAL_VALUE_CHANGED, d) == 1);
    CHECK_NEAR(ctx.last_data.f, 3.25, 1e-9);

    /* A label has no value_changed. */
    SpNode *label = sp_label_create(sp_ui_root(ui), "x");
    CHECK(!sp_signal_has(label, SP_SIGNAL_VALUE_CHANGED));
    sp_ui_destroy(ui);
}

/* ---- layouts -------------------------------------------------------------- */

static void test_layout_column_padding_gap(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(200), sp_auto());
    sp_node_set_padding_all(col, 10);
    sp_node_set_gap(col, 5);
    SpNode *a = sp_box_create(col);
    sp_node_set_size(a, sp_px(100), sp_px(20));
    SpNode *b = sp_box_create(col);
    sp_node_set_size(b, sp_px(100), sp_px(30));
    sp_ui_frame(ui, 400, 300, 0);

    SpRect cr = sp_node_get_rect(col);
    CHECK_NEAR(cr.x, 0, 1e-4);
    CHECK_NEAR(cr.y, 0, 1e-4);
    CHECK_NEAR(cr.w, 200, 1e-4);
    CHECK_NEAR(cr.h, 75, 1e-4);
    SpRect ar = sp_node_get_rect(a);
    CHECK_NEAR(ar.x, 10, 1e-4);
    CHECK_NEAR(ar.y, 10, 1e-4);
    CHECK_NEAR(ar.w, 100, 1e-4);
    CHECK_NEAR(ar.h, 20, 1e-4);
    SpRect br = sp_node_get_rect(b);
    CHECK_NEAR(br.x, 10, 1e-4);
    CHECK_NEAR(br.y, 35, 1e-4);
    CHECK_NEAR(br.w, 100, 1e-4);
    CHECK_NEAR(br.h, 30, 1e-4);
    sp_ui_destroy(ui);
}

static void test_layout_grow_percent_minmax(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *row = sp_row_create(root);
    sp_node_set_size(row, sp_px(300), sp_px(100));
    SpNode *c1 = sp_box_create(row);
    sp_node_set_height(c1, sp_px(20));
    sp_node_set_grow(c1, 1);
    SpNode *c2 = sp_box_create(row);
    sp_node_set_height(c2, sp_px(20));
    sp_node_set_grow(c2, 2);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r1 = sp_node_get_rect(c1);
    SpRect r2 = sp_node_get_rect(c2);
    CHECK_NEAR(r1.w, 100, 1e-3);
    CHECK_NEAR(r2.w, 200, 1e-3);
    CHECK_NEAR(r1.x, 0, 1e-3);
    CHECK_NEAR(r2.x, 100, 1e-3);
    CHECK_NEAR(r1.h, 20, 1e-3);

    /* Percent width and min/max clamps */
    SpNode *row2 = sp_row_create(root);
    sp_node_set_size(row2, sp_px(300), sp_px(50));
    SpNode *p = sp_box_create(row2);
    sp_node_set_size(p, sp_percent(50), sp_px(10));
    SpNode *clamped = sp_box_create(row2);
    sp_node_set_size(clamped, sp_px(50), sp_px(10));
    sp_node_set_min_size(clamped, 70, 0);
    sp_node_set_max_size(clamped, 60, 0); /* min wins order: max applied after min -> 60 */
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_node_get_rect(p).w, 150, 1e-3);
    /* clamp_size applies min then max, so max_w=60 wins over min_w=70 */
    CHECK_NEAR(sp_node_get_rect(clamped).w, 60, 1e-3);
    sp_ui_destroy(ui);
}

static void test_layout_grid(void) {
    /* scenario 1: 4 equal tracks, column/row gaps, wrapping */
    SpUi *ui = sp_ui_create(NULL);
    SpNode *grid = sp_grid_create(sp_ui_root(ui), 4);
    sp_node_set_size(grid, sp_px(300), sp_auto());
    sp_grid_set_gaps(grid, 10, 8);
    CHECK(sp_grid_get_columns(grid) == 4);
    CHECK_NEAR(sp_grid_get_column_gap(grid), 10, 1e-4);
    CHECK_NEAR(sp_grid_get_row_gap(grid), 8, 1e-4);
    SpNode *cells[8];
    for (int i = 0; i < 8; i++) {
        cells[i] = sp_box_create(grid);
        sp_node_set_height(cells[i], sp_px(20));
    }
    sp_ui_frame(ui, 400, 300, 0);

    float track = (300.0f - 3.0f * 10.0f) / 4.0f; /* 67.5 */
    for (int i = 0; i < 8; i++) {
        SpRect r = sp_node_get_rect(cells[i]);
        int col = i % 4, row = i / 4;
        CHECK_NEAR(r.x, col * (track + 10.0f), 1e-3);
        CHECK_NEAR(r.w, track, 1e-3);       /* auto width fills the cell */
        CHECK_NEAR(r.h, 20, 1e-3);
        CHECK_NEAR(r.y, row * (20.0f + 8.0f), 1e-3);
    }
    SpRect gr = sp_node_get_rect(grid);
    CHECK_NEAR(gr.w, 300, 1e-4);
    CHECK_NEAR(gr.h, 2 * 20.0f + 8.0f, 1e-3); /* two auto rows + row gap */
    sp_ui_destroy(ui);

    /* scenario 2: spans, including a span that wraps to the next row */
    SpUi *ui2 = sp_ui_create(NULL);
    SpNode *g2 = sp_grid_create(sp_ui_root(ui2), 4);
    sp_node_set_size(g2, sp_px(300), sp_auto());
    SpNode *a = sp_box_create(g2);
    sp_node_set_height(a, sp_px(10));
    SpNode *b = sp_box_create(g2);
    sp_node_set_height(b, sp_px(10));
    SpNode *wide = sp_box_create(g2);
    sp_node_set_height(wide, sp_px(10));
    sp_node_set_grid_span(wide, 2);
    SpNode *overflow = sp_box_create(g2);
    sp_node_set_height(overflow, sp_px(10));
    sp_node_set_grid_span(overflow, 2);
    sp_ui_frame(ui2, 400, 300, 0);
    float track2 = 300.0f / 4.0f; /* 75, no gaps in this grid */
    /* track = 75 (no gaps): a@0, b@1, wide spans cols 2..3, overflow wraps */
    SpRect wr = sp_node_get_rect(wide);
    CHECK_NEAR(wr.x, 2.0f * track2, 1e-3);
    CHECK_NEAR(wr.w, 2.0f * track2, 1e-3);
    SpRect orr = sp_node_get_rect(overflow);
    CHECK_NEAR(orr.x, 0, 1e-3);
    CHECK_NEAR(orr.y, 10, 1e-3); /* second row, no row gap set */
    CHECK_NEAR(orr.w, 2.0f * track2, 1e-3);
    sp_ui_destroy(ui2);

    /* scenario 3: growing rows share extra height; children fill the row */
    SpUi *ui3 = sp_ui_create(NULL);
    SpNode *grid3 = sp_grid_create(sp_ui_root(ui3), 2);
    sp_node_set_size(grid3, sp_px(100), sp_px(100));
    sp_grid_set_gaps(grid3, 0, 4);
    SpNode *ga = sp_button_create(grid3, "a");
    sp_node_set_grow(ga, 1.0f);
    SpNode *gb = sp_button_create(grid3, "b");
    sp_node_set_grow(gb, 1.0f);
    SpNode *gc = sp_button_create(grid3, "c");
    sp_node_set_grow(gc, 1.0f);
    SpNode *gd = sp_button_create(grid3, "d");
    sp_node_set_grow(gd, 1.0f);
    sp_ui_frame(ui3, 400, 300, 0);
    SpRect ra = sp_node_get_rect(ga);
    SpRect rb = sp_node_get_rect(gb);
    SpRect rc = sp_node_get_rect(gc);
    SpRect rd = sp_node_get_rect(gd);
    CHECK_NEAR(ra.h, 48, 1e-3); /* (100 - 4) / 2 */
    CHECK_NEAR(rb.h, 48, 1e-3);
    CHECK_NEAR(rc.h, 48, 1e-3);
    CHECK_NEAR(rd.h, 48, 1e-3);
    CHECK_NEAR(ra.y, 0, 1e-3);
    CHECK_NEAR(rb.y, 0, 1e-3);
    CHECK_NEAR(rc.y, 48 + 4, 1e-3);
    CHECK_NEAR(rd.y, 48 + 4, 1e-3);
    CHECK_NEAR(ra.w, 50, 1e-3);
    CHECK_NEAR(rb.x, 50, 1e-3);
    sp_ui_destroy(ui3);
}

static void test_layout_basis(void) {
    /* scenario 1: the keypad recipe — basis 0 + grow 1 gives equal columns
     * regardless of label width (DEL is wider than 7) */
    SpUi *ui = sp_ui_create(NULL);
    SpNode *row = sp_row_create(sp_ui_root(ui));
    sp_node_set_size(row, sp_px(240), sp_px(36));
    SpNode *del = sp_button_create(row, "DEL");
    sp_node_set_basis(del, sp_px(0));
    sp_node_set_grow(del, 1);
    SpNode *seven = sp_button_create(row, "7");
    sp_node_set_basis(seven, sp_px(0));
    sp_node_set_grow(seven, 1);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_node_get_rect(del).w, 120, 1e-3);
    CHECK_NEAR(sp_node_get_rect(seven).w, 120, 1e-3);
    CHECK_NEAR(sp_node_get_rect(seven).x, 120, 1e-3);
    CHECK(sp_node_get_basis(del).kind == SP_DIM_PX);
    CHECK_NEAR(sp_node_get_basis(del).value, 0, 1e-4);
    CHECK(sp_node_get_basis(row).kind == SP_DIM_AUTO); /* unset by default */
    sp_ui_destroy(ui);

    /* scenario 2: basis without grow fixes the main-axis contribution */
    SpUi *ui2 = sp_ui_create(NULL);
    SpNode *row2 = sp_row_create(sp_ui_root(ui2));
    sp_node_set_size(row2, sp_px(240), sp_px(30));
    SpNode *fix = sp_box_create(row2);
    sp_node_set_basis(fix, sp_px(50));
    SpNode *norm = sp_box_create(row2);
    sp_node_set_width(norm, sp_px(30));
    sp_ui_frame(ui2, 400, 300, 0);
    CHECK_NEAR(sp_node_get_rect(fix).w, 50, 1e-3);
    CHECK_NEAR(sp_node_get_rect(norm).w, 30, 1e-3);
    CHECK_NEAR(sp_node_get_rect(norm).x, 50, 1e-3);
    sp_ui_destroy(ui2);

    /* scenario 3: column direction — basis applies to height */
    SpUi *ui3 = sp_ui_create(NULL);
    SpNode *col = sp_column_create(sp_ui_root(ui3));
    sp_node_set_size(col, sp_px(60), sp_px(120));
    SpNode *top = sp_box_create(col);
    sp_node_set_basis(top, sp_px(0));
    sp_node_set_grow(top, 1);
    SpNode *bottom = sp_box_create(col);
    sp_node_set_basis(bottom, sp_px(0));
    sp_node_set_grow(bottom, 1);
    sp_ui_frame(ui3, 400, 300, 0);
    CHECK_NEAR(sp_node_get_rect(top).h, 60, 1e-3);
    CHECK_NEAR(sp_node_get_rect(bottom).h, 60, 1e-3);
    CHECK_NEAR(sp_node_get_rect(bottom).y, 60, 1e-3);

    /* clearing back to AUTO restores preferred sizing */
    sp_node_set_basis(top, sp_auto());
    CHECK(sp_node_get_basis(top).kind == SP_DIM_AUTO);
    sp_ui_destroy(ui3);
}

static void test_layout_align_justify(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *row = sp_row_create(root);
    sp_node_set_size(row, sp_px(200), sp_px(100));
    sp_node_set_align(row, SP_ALIGN_CENTER);
    sp_node_set_justify(row, SP_JUSTIFY_SPACE_BETWEEN);
    SpNode *a = sp_box_create(row);
    sp_node_set_size(a, sp_px(50), sp_px(20));
    SpNode *b = sp_box_create(row);
    sp_node_set_size(b, sp_px(50), sp_px(20));
    sp_ui_frame(ui, 400, 300, 0);

    SpRect ar = sp_node_get_rect(a);
    SpRect br = sp_node_get_rect(b);
    CHECK_NEAR(ar.x, 0, 1e-3);
    CHECK_NEAR(br.x, 150, 1e-3);
    CHECK_NEAR(ar.y, 40, 1e-3);
    CHECK_NEAR(br.y, 40, 1e-3);

    /* justify END + align END */
    sp_node_set_justify(row, SP_JUSTIFY_END);
    sp_node_set_align(row, SP_ALIGN_END);
    sp_ui_frame(ui, 400, 300, 0);
    ar = sp_node_get_rect(a);
    br = sp_node_get_rect(b);
    CHECK_NEAR(ar.x, 100, 1e-3);
    CHECK_NEAR(br.x, 150, 1e-3);
    CHECK_NEAR(ar.y, 80, 1e-3);

    /* Stretch cross axis */
    sp_node_set_align(row, SP_ALIGN_STRETCH);
    sp_node_set_justify(row, SP_JUSTIFY_START);
    sp_node_set_height(a, sp_auto());
    sp_node_set_height(b, sp_auto());
    sp_ui_frame(ui, 400, 300, 0);
    ar = sp_node_get_rect(a);
    CHECK_NEAR(ar.h, 100, 1e-3);
    CHECK_NEAR(ar.x, 0, 1e-3);
    sp_ui_destroy(ui);
}

static void test_layout_margin_and_padding(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(200), sp_auto());
    SpNode *a = sp_box_create(col);
    sp_node_set_size(a, sp_px(50), sp_px(20));
    sp_node_set_margin(a, 5, 7, 9, 11);
    SpNode *b = sp_box_create(col);
    sp_node_set_size(b, sp_px(50), sp_px(10));
    sp_ui_frame(ui, 400, 300, 0);

    SpRect ar = sp_node_get_rect(a);
    SpRect br = sp_node_get_rect(b);
    CHECK_NEAR(ar.x, 5, 1e-3);
    CHECK_NEAR(ar.y, 7, 1e-3);
    CHECK_NEAR(br.x, 0, 1e-3);
    CHECK_NEAR(br.y, 7 + 20 + 11, 1e-3);
    CHECK_NEAR(sp_node_get_rect(col).h, 7 + 20 + 11 + 10, 1e-3);
    sp_ui_destroy(ui);
}

static void test_layout_widget_sizes(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(300), sp_auto());

    SpNode *btn = sp_button_create(col, "Click me");
    SpNode *cb = sp_checkbox_create(col, "Option");
    SpNode *ti = sp_text_input_create(col, "Type here");

    sp_ui_frame(ui, 400, 300, 0);

    SpRect br = sp_node_get_rect(btn);
    CHECK_NEAR(br.h, 36, 1e-3);
    CHECK(br.w > 28 + 30);
    SpNode *blabel = btn->children[0];
    CHECK(blabel != NULL && blabel->type == SP_NODE_LABEL);
    CHECK(sp_node_get_rect(blabel).x >= br.x &&
          sp_node_get_rect(blabel).x + sp_node_get_rect(blabel).w <= br.x + br.w + 0.01f);

    SpRect cr = sp_node_get_rect(cb);
    CHECK(cr.h >= 36 - 0.01f);
    SpNode *clabel = cb->children[0];
    CHECK(clabel != NULL);
    CHECK_NEAR(sp_node_get_rect(clabel).x, cr.x + SP_CHECKBOX_BOX + SP_CHECKBOX_GAP, 1e-3);

    SpRect tr = sp_node_get_rect(ti);
    CHECK_NEAR(tr.h, 36, 1e-3);
    CHECK_NEAR(tr.w, 180.0f + 20.0f, 1e-3); /* 180 content + horizontal padding */

    sp_ui_destroy(ui);
}

static void test_layout_wrap_label(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(70), sp_auto());
    SpNode *label = sp_label_create(col, "the quick brown fox jumps over the lazy dog");
    sp_label_set_wrap(label, true);
    sp_ui_frame(ui, 400, 300, 0);

    SpFont *font = sp_ui_theme(ui)->font_body;
    float lh = sp_font_line_height(font);
    SpRect r = sp_node_get_rect(label);
    CHECK(r.w <= 70.5f);
    CHECK(r.w > 10.0f);
    CHECK(r.h >= lh * 2.0f - 0.01f);
    CHECK(r.h > lh * 3.0f); /* long text wraps many lines */

    /* Without wrap the label wants a single line width. */
    sp_label_set_wrap(label, false);
    sp_ui_frame(ui, 400, 300, 0);
    r = sp_node_get_rect(label);
    CHECK(r.h <= lh * 1.5f);
    CHECK(r.w > 70.0f);
    sp_ui_destroy(ui);
}

/* ---- fonts & text --------------------------------------------------------- */

static void test_fonts(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpTheme *th = sp_ui_theme(ui);
    CHECK(th->font_body != NULL);
    CHECK(th->font_bold != NULL);
    CHECK(th->font_title != NULL);
    CHECK(th->font_small != NULL);
    CHECK(th->font_mono != NULL);

    CHECK_NEAR(sp_font_pixel_size(th->font_body), 15.0f, 1e-4);
    CHECK_NEAR(sp_font_pixel_size(th->font_title), 20.0f, 1e-4);
    CHECK(sp_font_line_height(th->font_body) >= 15.0f);
    CHECK(sp_font_ascent(th->font_body) > 5.0f);
    CHECK(sp_font_measure_text(th->font_body, "Hello") > 10.0f);
    CHECK(sp_font_measure_text(th->font_body, "") == 0.0f);
    CHECK(sp_font_measure_text(NULL, "x") == 0.0f);
    float w1 = sp_font_measure_text(th->font_body, "Hello World");
    float w2 = sp_font_measure_text(th->font_body, "Hello\nWorld");
    CHECK(w1 > w2);
    float w_title = sp_font_measure_text(th->font_title, "Hello");
    float w_body = sp_font_measure_text(th->font_body, "Hello");
    CHECK(w_title > w_body);

    char path[512];
    snprintf(path, sizeof(path), "%s/assets/fonts/JetBrainsMono-Regular.ttf", SPRUCE_SOURCE_DIR);
    SpFont *mono = sp_font_load_file(ui, path, 22.0f);
    CHECK(mono != NULL);
    CHECK_NEAR(sp_font_pixel_size(mono), 22.0f, 1e-4);
    CHECK(sp_font_measure_text(mono, "mono") > 20.0f);

    /* Non-ASCII (UTF-8) should measure as a single glyph, not four. */
    float utf_w = sp_font_measure_text(th->font_body, "\xC3\xA9"); /* é */
    float ascii_w = sp_font_measure_text(th->font_body, "e");
    CHECK(utf_w > 0.0f && utf_w < ascii_w * 1.5f);

    CHECK(sp_font_load_file(ui, "/nonexistent/nope.ttf", 12.0f) == NULL);
    CHECK(sp_font_load_memory(ui, "xx", 2, 12.0f) == NULL);
    sp_ui_destroy(ui);
}

/* ---- widgets & interaction ------------------------------------------------ */

typedef struct ClickCtx {
    int clicked, pressed, down, up, toggled, drag_start, drag_end, value_changes;
    int enter, exit_, keys;
    SpNode *click_destroy_target;
    bool destroy_on_press;
    SpPointerInfo last_pointer;
    SpVec2 last_vec;
    double last_value;
    bool last_bool;
    SpKey last_key;
} ClickCtx;

static void on_clicked_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->clicked++;
}
static void on_pressed_sig(const SpSignal *s, void *ud) {
    (void)s;
    ClickCtx *c = (ClickCtx *)ud;
    c->pressed++;
    if (c->destroy_on_press && c->click_destroy_target)
        sp_node_destroy(c->click_destroy_target);
}
static void on_pointer_down_sig(const SpSignal *s, void *ud) {
    ClickCtx *c = (ClickCtx *)ud;
    c->down++;
    c->last_pointer = s->data.pointer;
}
static void on_pointer_up_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->up++;
}
static void on_enter_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->enter++;
}
static void on_exit_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->exit_++;
}
static void on_toggled_sig(const SpSignal *s, void *ud) {
    ClickCtx *c = (ClickCtx *)ud;
    c->toggled++;
    c->last_bool = s->data.b;
}
static void on_key_down_sig(const SpSignal *s, void *ud) {
    ClickCtx *c = (ClickCtx *)ud;
    c->keys++;
    c->last_key = s->data.key.key;
}
static void on_value_sig(const SpSignal *s, void *ud) {
    ClickCtx *c = (ClickCtx *)ud;
    c->value_changes++;
    c->last_value = s->data.f;
}
static void on_drag_start_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->drag_start++;
}
static void on_drag_end_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ClickCtx *)ud)->drag_end++;
}
static void on_scrolled_sig(const SpSignal *s, void *ud) {
    ClickCtx *c = (ClickCtx *)ud;
    c->last_vec = s->data.vec2;
}

static void test_button_click_and_hover(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_padding_all(col, 10);
    SpNode *btn = sp_button_create(col, "Click");
    sp_node_set_size(btn, sp_px(120), sp_px(40));

    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(btn, SP_SIGNAL_CLICKED, on_clicked_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_POINTER_DOWN, on_pointer_down_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_POINTER_UP, on_pointer_up_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_POINTER_ENTERED, on_enter_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_POINTER_EXITED, on_exit_sig, &ctx, NULL);

    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(btn);
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;

    /* Hover */
    push_move(ui, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.enter == 1 && ctx.exit_ == 0);
    CHECK(sp_node_is_hovered(btn));
    CHECK(sp_node_get_hovered(ui) == btn);
    CHECK(sp_ui_get_cursor(ui) == SP_CURSOR_POINTER);
    CHECK(sp_node_is_hovered(btn));

    /* Move away */
    push_move(ui, 390, 290);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.exit_ == 1);
    CHECK(!sp_node_is_hovered(btn));
    CHECK(sp_ui_get_cursor(ui) == SP_CURSOR_DEFAULT);

    /* Press with modifier; no click until release. */
    SpEvent mod;
    memset(&mod, 0, sizeof(mod));
    mod.type = SP_EVENT_MODIFIERS;
    mod.modifiers.mods = SP_MOD_SHIFT;
    sp_ui_handle_event(ui, &mod);
    push_move(ui, cx, cy);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.clicked == 0 && ctx.pressed == 0);
    CHECK(ctx.down == 1 && ctx.up == 0);
    CHECK(sp_node_is_active(btn));
    CHECK(sp_node_has_focus(btn));
    CHECK(ctx.last_pointer.button == SP_MOUSE_LEFT);
    CHECK_NEAR(ctx.last_pointer.x, cx, 1e-3);
    CHECK_NEAR(ctx.last_pointer.y, cy, 1e-3);
    CHECK(ctx.last_pointer.mods == SP_MOD_SHIFT);

    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.clicked == 1 && ctx.pressed == 1);
    CHECK(ctx.up == 1);
    CHECK(!sp_node_is_active(btn));
    CHECK(sp_node_has_focus(btn));
    CHECK(!ui->focus_visible); /* pointer focus hides focus ring */

    /* Drag out before releasing: no activation. */
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, cx, cy);
    push_move(ui, 390, 290);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, 390, 290);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.clicked == 1 && ctx.pressed == 1);
    CHECK(ctx.up == 2); /* pointer_up is still delivered to the captured node */
    CHECK(!sp_node_is_active(btn));
    CHECK(ui->captured == NULL);

    /* Right click does not activate (but base pointer signals still fire). */
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_RIGHT, cx, cy);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_RIGHT, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.clicked == 1 && ctx.pressed == 1);
    CHECK(ctx.down == 3 && ctx.up == 3);

    sp_ui_destroy(ui);
}

static void test_button_keyboard_and_focus_tab(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_padding_all(col, 10);
    SpNode *a = sp_button_create(col, "A");
    sp_node_set_size(a, sp_px(80), sp_px(36));
    SpNode *b = sp_button_create(col, "B");
    sp_node_set_size(b, sp_px(80), sp_px(36));
    sp_ui_frame(ui, 400, 300, 0);

    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(a, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);
    sp_signal_connect(b, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);

    /* Tab focuses first button, second Tab moves to b, Shift+Tab back. */
    push_key(ui, SP_KEY_TAB, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(a));
    CHECK(ui->focus_visible);

    push_key(ui, SP_KEY_TAB, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(b));
    CHECK(!sp_node_has_focus(a));

    push_key(ui, SP_KEY_TAB, SP_MOD_SHIFT);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(a));

    /* Space and Enter activate the focused button. */
    push_key(ui, SP_KEY_SPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.pressed == 1);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.pressed == 2);
    CHECK(sp_node_get_focus(ui) == a);

    /* Pointer down on b sets focus_visible=false */
    SpRect br = sp_node_get_rect(b);
    push_move(ui, br.x + 5, br.y + 5);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, br.x + 5, br.y + 5);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(b));
    CHECK(!ui->focus_visible);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, br.x + 5, br.y + 5);
    sp_ui_frame(ui, 400, 300, 0);

    sp_ui_destroy(ui);
}

static bool shortcut_consume_enter_and_digits(const SpEvent *ev, void *ud) {
    uint32_t *hits = (uint32_t *)ud;
    if (ev->type == SP_EVENT_KEY_DOWN &&
        (ev->key.code == SP_KEY_ENTER || ev->key.code == SP_KEY_KP_7)) {
        (*hits)++;
        return true; /* consumed: never reaches the focused widget */
    }
    return false;
}

static void test_shortcut_hook(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *btn = sp_button_create(sp_ui_root(ui), "btn");
    sp_ui_frame(ui, 400, 300, 0);

    uint32_t hits = 0;
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);

    /* hook consumes Enter before the focused button's own handling */
    sp_ui_set_shortcut_hook(ui, shortcut_consume_enter_and_digits, &hits);
    sp_node_grab_focus(btn);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(btn));
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(hits == 1);
    CHECK(ctx.pressed == 0); /* button did not activate */
    CHECK(sp_node_has_focus(btn)); /* focus dispatch skipped entirely */

    /* non-consumed keys still reach the focused button */
    push_key(ui, SP_KEY_SPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.pressed == 1);
    CHECK(hits == 1);

    /* removing the hook restores normal dispatch */
    sp_ui_set_shortcut_hook(ui, NULL, NULL);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(hits == 1);
    CHECK(ctx.pressed == 2); /* button handled Enter itself */
    sp_ui_destroy(ui);
}

static void test_focus_on_click(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *input = sp_text_input_create(sp_ui_root(ui), "field");
    SpNode *btn = sp_button_create(sp_ui_root(ui), "toolbar");
    sp_ui_frame(ui, 400, 300, 0);

    SpRect ir = sp_node_get_rect(input);
    push_move(ui, ir.x + 5, ir.y + 5);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, ir.x + 5, ir.y + 5);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, ir.x + 5, ir.y + 5);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(input)); /* click-focus on by default */

    /* button with focus_on_click = false leaves focus on the text field */
    CHECK(sp_node_get_focus_on_click(btn));
    sp_node_set_focus_on_click(btn, false);
    CHECK(!sp_node_get_focus_on_click(btn));
    SpRect br = sp_node_get_rect(btn);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, br.x + 5, br.y + 5);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, br.x + 5, br.y + 5);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_has_focus(input)); /* focus untouched */
    CHECK(!sp_node_has_focus(btn));

    /* default remains true for new nodes */
    SpNode *other = sp_button_create(sp_ui_root(ui), "other");
    CHECK(sp_node_get_focus_on_click(other));
    sp_ui_destroy(ui);
}

static void test_numpad_keys(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *btn = sp_button_create(sp_ui_root(ui), "btn");
    sp_ui_frame(ui, 400, 300, 0);
    sp_node_grab_focus(btn);
    sp_ui_frame(ui, 400, 300, 0);

    /* KP codes exist and dispatch through the focus path like other keys */
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(btn, SP_SIGNAL_KEY_DOWN, on_key_down_sig, &ctx, NULL);
    push_key(ui, SP_KEY_KP_7, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.last_key == SP_KEY_KP_7);
    push_key(ui, SP_KEY_KP_ADD, 0);
    push_key(ui, SP_KEY_KP_ENTER, 0);
    push_key(ui, SP_KEY_KP_DECIMAL, 0);
    push_key(ui, SP_KEY_NUM_LOCK, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.last_key == SP_KEY_NUM_LOCK);
    /* keypad Enter does not activate a plain button (only ENTER/SPACE do) */
    ClickCtx act;
    memset(&act, 0, sizeof(act));
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &act, NULL);
    push_key(ui, SP_KEY_KP_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(act.pressed == 0);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(act.pressed == 1);
    sp_ui_destroy(ui);
}

static void test_button_variants_toggle_and_setters(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *p = sp_button_create(root, "Primary");
    sp_button_set_variant(p, SP_BUTTON_PRIMARY);
    sp_node_set_size(p, sp_px(100), sp_px(36));
    SpNode *g = sp_button_create(root, "Ghost");
    sp_button_set_variant(g, SP_BUTTON_GHOST);
    sp_node_set_size(g, sp_px(100), sp_px(36));
    SpNode *t = sp_button_create(root, "Toggle");
    sp_node_set_size(t, sp_px(100), sp_px(36));
    sp_button_set_toggle_mode(t, true);
    CHECK(sp_button_get_toggle_mode(t));
    sp_ui_frame(ui, 400, 300, 0);

    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(t, SP_SIGNAL_TOGGLED, on_toggled_sig, &ctx, NULL);
    sp_signal_connect(t, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);
    SpRect r = sp_node_get_rect(t);
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;

    click_at(ui, cx, cy);
    CHECK(ctx.pressed == 1 && ctx.toggled == 1);
    CHECK(sp_button_is_active(t));
    CHECK(ctx.last_bool == true);
    click_at(ui, cx, cy);
    CHECK(ctx.pressed == 2 && ctx.toggled == 2);
    CHECK(!sp_button_is_active(t));
    CHECK(ctx.last_bool == false);

    sp_button_set_active(t, true);
    CHECK(ctx.toggled == 3 && ctx.last_bool == true);
    sp_button_set_active(t, true);
    CHECK(ctx.toggled == 3);
    sp_button_set_active_no_signal(t, false);
    CHECK(!sp_button_is_active(t));
    CHECK(ctx.toggled == 3);

    sp_button_set_text(t, "New");
    CHECK(strcmp(sp_button_get_text(t), "New") == 0);
    CHECK(strcmp(sp_label_get_text(t->data.button.label), "New") == 0);

    /* Non-toggle: set_active does not emit toggled. */
    sp_button_set_active(p, true);
    CHECK(sp_button_is_active(p));
    CHECK(ctx.toggled == 3);

    sp_ui_destroy(ui);
}

static void test_color_roles_and_danger_button(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *label = sp_label_create(sp_ui_root(ui), "muted text");
    sp_label_set_color_role(label, SP_COLOR_TEXT_MUTED);
    CHECK(sp_label_get_color_role(label) == SP_COLOR_TEXT_MUTED);
    sp_ui_frame(ui, 200, 100, 0);
    SpColor want_dark = sp_theme_color(&ui->theme, SP_COLOR_TEXT_MUTED);
    CHECK(ui->draw.text_vertex_count >= 4);
    CHECK(ui->draw.text_vertices[0].color == sp_color_pack(want_dark));

    /* switching themes re-resolves the role at paint time, no manual refresh */
    SpTheme light = sp_theme_light();
    sp_ui_set_theme(ui, &light);
    sp_ui_frame(ui, 200, 100, 0);
    SpColor want_light = sp_theme_color(sp_ui_theme(ui), SP_COLOR_TEXT_MUTED);
    CHECK(ui->draw.text_vertex_count >= 4);
    CHECK(ui->draw.text_vertices[0].color == sp_color_pack(want_light));
    CHECK(fabs(want_dark.r - want_light.r) > 0.05f); /* palettes really differ */

    /* explicit color and role clear each other (last setter wins) */
    sp_label_set_color(label, sp_color_rgb(255, 0, 0));
    CHECK(sp_label_get_color_role(label) == SP_COLOR_NONE);
    sp_label_set_color_role(label, SP_COLOR_ACCENT);
    CHECK(sp_label_get_color_role(label) == SP_COLOR_ACCENT);
    CHECK(!label->data.label.color_set);
    sp_label_clear_color(label);
    CHECK(sp_label_get_color_role(label) == SP_COLOR_NONE);

    /* danger button paints the danger fill with white label text */
    SpNode *danger = sp_button_create(sp_ui_root(ui), "clear");
    sp_button_set_variant(danger, SP_BUTTON_DANGER);
    sp_ui_frame(ui, 200, 200, 0);
    SpColor want_fill = sp_ui_theme(ui)->danger;
    CHECK(ui->draw.shape_vertex_count >= 4);
    CHECK(ui->draw.shape_vertices[0].color == sp_color_pack(want_fill));
    /* label glyph color == danger_text (white fallback if zeroed); the
     * muted label from earlier paints first, so scan for the danger
     * label's glyphs rather than taking vertex 0 */
    SpColor want_label = sp_theme_color(sp_ui_theme(ui), SP_COLOR_DANGER_TEXT);
    CHECK(ui->draw.text_vertex_count >= 4);
    bool found_white = false;
    for (uint32_t v = 0; v + 3 < ui->draw.text_vertex_count; v += 4)
        if (ui->draw.text_vertices[v].color == sp_color_pack(want_label))
            found_white = true;
    CHECK(found_white);
    sp_ui_destroy(ui);

    /* resolver covers every role in both built-in palettes */
    SpTheme dark = sp_theme_dark();
    light = sp_theme_light();
    const SpColorRole roles[] = {
        SP_COLOR_BG, SP_COLOR_SURFACE, SP_COLOR_SURFACE_HOVER,
        SP_COLOR_SURFACE_ACTIVE, SP_COLOR_BORDER, SP_COLOR_BORDER_STRONG,
        SP_COLOR_TEXT, SP_COLOR_TEXT_MUTED, SP_COLOR_ACCENT,
        SP_COLOR_ACCENT_HOVER, SP_COLOR_ACCENT_ACTIVE, SP_COLOR_ACCENT_TEXT,
        SP_COLOR_DANGER, SP_COLOR_DANGER_HOVER, SP_COLOR_DANGER_TEXT,
        SP_COLOR_SHADOW, SP_COLOR_TRACK, SP_COLOR_SELECTION, SP_COLOR_FOCUS_RING
    };
    for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
        CHECK(sp_theme_color(&dark, roles[i]).a > 0.0f);
        CHECK(sp_theme_color(&light, roles[i]).a > 0.0f);
    }
    CHECK(sp_theme_color(&dark, SP_COLOR_NONE).a > 0.0f); /* falls back to text */
    /* zeroed custom theme danger_text falls back to white */
    SpTheme custom = sp_theme_dark();
    memset(&custom.danger_text, 0, sizeof(custom.danger_text));
    SpColor fallback = sp_theme_color(&custom, SP_COLOR_DANGER_TEXT);
    CHECK_NEAR(fallback.r, 1.0f, 1e-4);
    CHECK_NEAR(fallback.g, 1.0f, 1e-4);
    CHECK_NEAR(fallback.b, 1.0f, 1e-4);
}

static void test_checkbox(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *cb = sp_checkbox_create(root, "Accept");
    sp_node_set_size(cb, sp_px(160), sp_px(36));
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(cb, SP_SIGNAL_TOGGLED, on_toggled_sig, &ctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r = sp_node_get_rect(cb);
    click_at(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    CHECK(ctx.toggled == 1 && ctx.last_bool == true);
    CHECK(sp_checkbox_is_checked(cb));
    click_at(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    CHECK(ctx.toggled == 2 && ctx.last_bool == false);
    CHECK(!sp_checkbox_is_checked(cb));

    sp_checkbox_set_checked(cb, true);
    CHECK(ctx.toggled == 3 && ctx.last_bool == true);
    sp_checkbox_set_checked(cb, true);
    CHECK(ctx.toggled == 3);
    sp_checkbox_set_checked_no_signal(cb, false);
    CHECK(!sp_checkbox_is_checked(cb));
    CHECK(ctx.toggled == 3);

    sp_checkbox_set_text(cb, "Changed");
    CHECK(strcmp(sp_checkbox_get_text(cb), "Changed") == 0);

    /* Space toggles focused checkbox */
    sp_node_grab_focus(cb);
    CHECK(sp_node_has_focus(cb));
    push_key(ui, SP_KEY_SPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_checkbox_is_checked(cb));
    CHECK(ctx.toggled == 4);
    sp_ui_destroy(ui);
}

static void test_slider(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *sl = sp_slider_create(root, 0, 100, 50);
    sp_node_set_size(sl, sp_px(200), sp_px(36));
    sp_node_set_margin_all(sl, 20);

    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(sl, SP_SIGNAL_VALUE_CHANGED, on_value_sig, &ctx, NULL);
    sp_signal_connect(sl, SP_SIGNAL_DRAG_STARTED, on_drag_start_sig, &ctx, NULL);
    sp_signal_connect(sl, SP_SIGNAL_DRAG_ENDED, on_drag_end_sig, &ctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r = sp_node_get_rect(sl);
    float x0 = r.x + 8.0f;
    float span = r.w - 16.0f;
    float y = r.y + r.h * 0.5f;
    float x25 = x0 + span * 0.25f;
    float x75 = x0 + span * 0.75f;

    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, x25, y);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.drag_start == 1);
    CHECK(ctx.value_changes >= 1);
    CHECK_NEAR(sp_slider_get_value(sl), 25.0, 0.05);
    CHECK(sp_node_is_active(sl));
    CHECK(sp_node_has_focus(sl));

    push_move(ui, x75, y);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_slider_get_value(sl), 75.0, 0.05);
    CHECK(ctx.value_changes >= 2);

    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, x75, y);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.drag_end == 1);
    CHECK(!sp_node_is_active(sl));

    /* Keyboard */
    sp_slider_set_step(sl, 0);
    double before = sp_slider_get_value(sl);
    push_key(ui, SP_KEY_RIGHT, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_slider_get_value(sl), before + 5.0, 1e-3);
    push_key(ui, SP_KEY_HOME, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_slider_get_value(sl), 0.0, 1e-6);
    push_key(ui, SP_KEY_END, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(sp_slider_get_value(sl), 100.0, 1e-6);

    sp_slider_set_range(sl, 10, 20);
    CHECK_NEAR(sp_slider_get_min(sl), 10.0, 1e-6);
    CHECK_NEAR(sp_slider_get_max(sl), 20.0, 1e-6);
    CHECK_NEAR(sp_slider_get_value(sl), 20.0, 1e-6);

    sp_ui_destroy(ui);
}

static void test_progress(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *p = sp_progress_create(root, 0.25);
    sp_node_set_size(p, sp_px(180), sp_px(8));
    CHECK_NEAR(sp_progress_get_value(p), 0.25, 1e-9);
    sp_progress_set_value(p, 2.0);
    CHECK_NEAR(sp_progress_get_value(p), 1.0, 1e-9);
    sp_progress_set_value(p, -1.0);
    CHECK_NEAR(sp_progress_get_value(p), 0.0, 1e-9);
    sp_ui_frame(ui, 400, 300, 0);
    const SpDrawList *dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_index_count >= 6); /* track drawn */
    sp_progress_set_value(p, 0.5);
    sp_ui_frame(ui, 400, 300, 0);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_index_count >= 12); /* track + fill */
    sp_ui_destroy(ui);
}

/* ---- radio, switch, search bars, color pickers, spinners ----------------- */

typedef struct GroupCtx {
    int changes;
    SpNode *selected;
} GroupCtx;

static void on_selection_changed_sig(const SpSignal *s, void *ud) {
    GroupCtx *c = (GroupCtx *)ud;
    c->changes++;
    c->selected = (SpNode *)s->data.ptr;
}

static void test_radio_buttons(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *group = sp_radio_group_create(root);
    SpNode *r1 = sp_radio_create(group, "One");
    SpNode *r2 = sp_radio_create(group, "Two");
    SpNode *r3 = sp_radio_create(group, "Three");
    CHECK(group->type == SP_NODE_RADIO_GROUP);
    CHECK(r1->type == SP_NODE_RADIO);
    CHECK(sp_node_get_child_count(group) == 3);
    CHECK(sp_node_get_parent(r1) == group);
    CHECK(strcmp(sp_radio_get_text(r1), "One") == 0);
    sp_radio_set_text(r1, "First");
    CHECK(strcmp(sp_radio_get_text(r1), "First") == 0);
    CHECK(r1->children[0]->type == SP_NODE_LABEL);
    CHECK(sp_signal_has(group, SP_SIGNAL_SELECTION_CHANGED));
    CHECK(sp_signal_has(r1, SP_SIGNAL_TOGGLED));

    ClickCtx c1, c2, c3;
    memset(&c1, 0, sizeof(c1));
    memset(&c2, 0, sizeof(c2));
    memset(&c3, 0, sizeof(c3));
    GroupCtx gc;
    memset(&gc, 0, sizeof(gc));
    sp_signal_connect(r1, SP_SIGNAL_TOGGLED, on_toggled_sig, &c1, NULL);
    sp_signal_connect(r2, SP_SIGNAL_TOGGLED, on_toggled_sig, &c2, NULL);
    sp_signal_connect(r3, SP_SIGNAL_TOGGLED, on_toggled_sig, &c3, NULL);
    sp_signal_connect(group, SP_SIGNAL_SELECTION_CHANGED, on_selection_changed_sig, &gc, NULL);

    sp_ui_frame(ui, 400, 300, 0);
    SpRect r1r = sp_node_get_rect(r1);
    SpRect r2r = sp_node_get_rect(r2);
    SpRect r3r = sp_node_get_rect(r3);
    CHECK(r1r.h >= 36.0f - 0.01f);
    SpRect lr = sp_node_get_rect(r1->children[0]);
    CHECK_NEAR(lr.x, r1r.x + SP_RADIO_SIZE + SP_RADIO_GAP, 1e-3);
    CHECK(r2r.y > r1r.y && r3r.y > r2r.y);

    click_at(ui, r2r.x + r2r.w * 0.5f, r2r.y + r2r.h * 0.5f);
    CHECK(sp_radio_is_selected(r2));
    CHECK(!sp_radio_is_selected(r1) && !sp_radio_is_selected(r3));
    CHECK(c2.toggled == 1 && c2.last_bool);
    CHECK(c1.toggled == 0 && c3.toggled == 0);
    CHECK(gc.changes == 1 && gc.selected == r2);

    /* Clicking a selected radio keeps it selected without signals. */
    click_at(ui, r2r.x + r2r.w * 0.5f, r2r.y + r2r.h * 0.5f);
    CHECK(sp_radio_is_selected(r2));
    CHECK(c2.toggled == 1 && gc.changes == 1);

    click_at(ui, r1r.x + r1r.w * 0.5f, r1r.y + r1r.h * 0.5f);
    CHECK(sp_radio_is_selected(r1) && !sp_radio_is_selected(r2));
    CHECK(c2.toggled == 2 && !c2.last_bool);
    CHECK(c1.toggled == 1 && c1.last_bool);
    CHECK(gc.changes == 2 && gc.selected == r1);

    /* Keyboard activation on a focused radio. */
    sp_node_grab_focus(r3);
    push_key(ui, SP_KEY_SPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_radio_is_selected(r3) && !sp_radio_is_selected(r1));
    CHECK(c3.toggled == 1 && c3.last_bool);
    CHECK(c1.toggled == 2 && !c1.last_bool);
    CHECK(gc.changes == 3 && gc.selected == r3);

    sp_radio_set_selected(r2, true);
    CHECK(sp_radio_is_selected(r2) && !sp_radio_is_selected(r3));
    CHECK(c2.toggled == 3 && c2.last_bool);
    CHECK(c3.toggled == 2 && !c3.last_bool);
    CHECK(gc.changes == 4 && gc.selected == r2);

    sp_radio_set_selected_no_signal(r1, true);
    CHECK(sp_radio_is_selected(r1) && !sp_radio_is_selected(r2));
    CHECK(c1.toggled == 2 && c2.toggled == 3 && gc.changes == 4);

    sp_radio_set_selected(r1, false);
    CHECK(!sp_radio_is_selected(r1));
    CHECK(c1.toggled == 3 && !c1.last_bool);
    CHECK(gc.changes == 5 && gc.selected == NULL);

    sp_radio_group_set_selected(group, r3);
    CHECK(sp_radio_is_selected(r3) && sp_radio_group_get_selected(group) == r3);
    CHECK(c3.toggled == 3 && c3.last_bool);
    CHECK(gc.changes == 6 && gc.selected == r3);

    sp_radio_group_clear_selection(group);
    CHECK(!sp_radio_is_selected(r3));
    CHECK(sp_radio_group_get_selected(group) == NULL);
    CHECK(c3.toggled == 4 && !c3.last_bool);
    CHECK(gc.changes == 7 && gc.selected == NULL);
    sp_radio_group_clear_selection(group);
    CHECK(gc.changes == 7);

    /* Disabled radios are not hit-testable. */
    sp_node_set_enabled(r1, false);
    sp_ui_frame(ui, 400, 300, 0);
    r1r = sp_node_get_rect(r1);
    int c1_before = c1.toggled;
    int gc_before = gc.changes;
    click_at(ui, r1r.x + r1r.w * 0.5f, r1r.y + r1r.h * 0.5f);
    CHECK(!sp_radio_is_selected(r1));
    CHECK(c1.toggled == c1_before && gc.changes == gc_before);
    sp_node_set_enabled(r1, true);

    /* Radios sharing a plain parent form an implicit group. */
    SpNode *box = sp_box_create(root);
    SpNode *ra = sp_radio_create(box, "A");
    SpNode *rb = sp_radio_create(box, "B");
    sp_ui_frame(ui, 400, 300, 0);
    sp_radio_set_selected(ra, true);
    CHECK(sp_radio_is_selected(ra));
    SpRect rbr = sp_node_get_rect(rb);
    click_at(ui, rbr.x + rbr.w * 0.5f, rbr.y + rbr.h * 0.5f);
    CHECK(sp_radio_is_selected(rb) && !sp_radio_is_selected(ra));

    /* A radio outside an explicit group is not selected through it. */
    sp_radio_group_set_selected(group, rb);
    CHECK(sp_radio_is_selected(rb) && sp_radio_group_get_selected(group) == NULL);
    CHECK(sp_radio_group_get_selected(NULL) == NULL);
    CHECK(!sp_radio_is_selected(NULL));
    sp_ui_destroy(ui);
}

static void test_switch(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *sw = sp_switch_create(root);
    sp_node_set_margin_all(sw, 10);
    CHECK(sw->type == SP_NODE_SWITCH);
    CHECK(!sp_switch_is_checked(sw));
    CHECK(sp_signal_has(sw, SP_SIGNAL_TOGGLED));

    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(sw, SP_SIGNAL_TOGGLED, on_toggled_sig, &ctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(sw);
    CHECK_NEAR(r.w, 44.0f, 1e-3);
    CHECK_NEAR(r.h, 24.0f, 1e-3);

    click_at(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    CHECK(sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 1 && ctx.last_bool);
    sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(sw->data.switch_.toggle_t > 0.0f && sw->data.switch_.toggle_t < 1.0f);
    CHECK(sp_ui_is_animating(ui));
    int guard = 0;
    while (sp_ui_is_animating(ui) && guard++ < 100) sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(!sp_ui_is_animating(ui));
    CHECK_NEAR(sw->data.switch_.toggle_t, 1.0f, 1e-4);

    click_at(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    CHECK(!sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 2 && !ctx.last_bool);
    guard = 0;
    while (sp_ui_is_animating(ui) && guard++ < 100) sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(!sp_ui_is_animating(ui));
    CHECK_NEAR(sw->data.switch_.toggle_t, 0.0f, 1e-4);

    sp_node_grab_focus(sw);
    push_key(ui, SP_KEY_SPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 3 && ctx.last_bool);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 4 && !ctx.last_bool);

    sp_switch_set_checked(sw, true);
    CHECK(sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 5 && ctx.last_bool);
    sp_switch_set_checked(sw, true);
    CHECK(ctx.toggled == 5);
    sp_switch_set_checked_no_signal(sw, false);
    CHECK(!sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 5);

    sp_node_set_enabled(sw, false);
    click_at(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    CHECK(!sp_switch_is_checked(sw));
    CHECK(ctx.toggled == 5);
    sp_node_set_enabled(sw, true);

    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_ui_draw_list(ui)->shape_vertex_count > 0);
    sp_ui_destroy(ui);
}

/* ---- text input ----------------------------------------------------------- */

typedef struct TextCtx {
    int changed, submitted;
    char last[128];
} TextCtx;

static void on_text_changed(const SpSignal *s, void *ud) {
    TextCtx *c = (TextCtx *)ud;
    c->changed++;
    snprintf(c->last, sizeof(c->last), "%s", s->data.str ? s->data.str : "");
}
static void on_text_submitted(const SpSignal *s, void *ud) {
    TextCtx *c = (TextCtx *)ud;
    c->submitted++;
    snprintf(c->last, sizeof(c->last), "%s", s->data.str ? s->data.str : "");
}

static void test_text_input_editing(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *ti = sp_text_input_create(root, "placeholder");
    sp_node_set_size(ti, sp_px(220), sp_px(36));
    sp_node_set_margin_all(ti, 20);
    TextCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(ti, SP_SIGNAL_TEXT_CHANGED, on_text_changed, &ctx, NULL);
    sp_signal_connect(ti, SP_SIGNAL_TEXT_SUBMITTED, on_text_submitted, &ctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r = sp_node_get_rect(ti);
    click_at(ui, r.x + 30, r.y + r.h * 0.5f);
    CHECK(sp_node_has_focus(ti));
    CHECK(sp_ui_get_cursor(ui) == SP_CURSOR_TEXT);
    CHECK(strcmp(sp_text_input_get_text(ti), "") == 0);

    push_text(ui, "Hello");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "Hello") == 0);
    CHECK(ctx.changed == 1);
    CHECK(strcmp(ctx.last, "Hello") == 0);

    push_key(ui, SP_KEY_BACKSPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "Hell") == 0);
    CHECK(ctx.changed == 2);

    push_key(ui, SP_KEY_LEFT, 0);
    push_text(ui, "X");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "HelXl") == 0);

    /* Ctrl+A then type replaces selection */
    push_key(ui, SP_KEY_A, SP_MOD_CTRL);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ti->data.input.caret == 5 && ti->data.input.anchor == 0);
    push_text(ui, "Z");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "Z") == 0);
    CHECK(ti->data.input.caret == 1);
    CHECK(ctx.changed == 4);

    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.submitted == 1);
    CHECK(strcmp(ctx.last, "Z") == 0);

    /* Delete at end does nothing; Home + Delete removes first char */
    push_key(ui, SP_KEY_HOME, 0);
    push_key(ui, SP_KEY_DELETE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "") == 0);
    CHECK(ctx.changed == 5);

    /* Programmatic setters */
    sp_text_input_set_text(ti, "abc");
    CHECK(ctx.changed == 6);
    CHECK(strcmp(ctx.last, "abc") == 0);
    sp_text_input_set_text(ti, "abc");
    CHECK(ctx.changed == 6);
    sp_text_input_set_text_no_signal(ti, "xyz");
    CHECK(ctx.changed == 6);
    CHECK(strcmp(sp_text_input_get_text(ti), "xyz") == 0);

    sp_text_input_set_max_length(ti, 3);
    push_key(ui, SP_KEY_A, SP_MOD_CTRL);
    sp_ui_frame(ui, 400, 300, 0);
    push_text(ui, "abcdef");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "abc") == 0);

    /* Escape releases focus */
    push_key(ui, SP_KEY_ESCAPE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_get_focus(ui) == NULL);

    /* Text while unfocused is ignored. */
    int changed_before = ctx.changed;
    push_text(ui, "nope");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "abc") == 0);
    CHECK(ctx.changed == changed_before);

    sp_text_input_set_placeholder(ti, "new placeholder");
    CHECK(ti->data.input.placeholder && strcmp(ti->data.input.placeholder, "new placeholder") == 0);

    /* The public setter can receive a substring of its current buffer. */
    sp_text_input_set_text(ti, sp_text_input_get_text(ti) + 1);
    CHECK(strcmp(sp_text_input_get_text(ti), "bc") == 0);
    CHECK(ctx.changed == changed_before + 1);
    sp_ui_destroy(ui);
}

static void test_text_input_caret_timeout_and_scroll(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *ti = sp_text_input_create(root, "");
    sp_node_set_size(ti, sp_px(80), sp_px(36));
    sp_node_set_margin_all(ti, 20);
    sp_ui_frame(ui, 400, 300, 0);

    /* Idle: no animations, no focus -> -1 */
    push_leave(ui);
    sp_ui_frame(ui, 400, 300, 0.25f);
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    CHECK(!sp_ui_is_animating(ui));

    SpRect r = sp_node_get_rect(ti);
    click_at(ui, r.x + 10, r.y + r.h * 0.5f);
    CHECK(sp_node_has_focus(ti));

    /* Move the pointer away so hover animation settles; caret keeps blinking. */
    push_leave(ui);
    for (int i = 0; i < 6; i++) sp_ui_frame(ui, 400, 300, 0.25f);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) > 0);
    CHECK(sp_ui_next_timeout_ms(ui) <= 1000);

    /* Long text scrolls the caret into view. */
    push_text(ui, "This is a long piece of text");
    sp_ui_frame(ui, 400, 300, 0.0f);
    CHECK(strcmp(sp_text_input_get_text(ti), "This is a long piece of text") == 0);
    CHECK(ti->data.input.scroll_x > 0.0f);
    push_key(ui, SP_KEY_HOME, 0);
    sp_ui_frame(ui, 400, 300, 0.0f);
    CHECK_NEAR(ti->data.input.scroll_x, 0.0f, 0.5);

    /* Escape -> focus released, idle again. */
    push_key(ui, SP_KEY_ESCAPE, 0);
    sp_ui_frame(ui, 400, 300, 0.0f);
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    sp_ui_destroy(ui);
}

typedef struct SearchCtx {
    int changed, submitted, cleared;
    char last[128];
    char last_submit[128];
} SearchCtx;

static void on_search_text_changed(const SpSignal *s, void *ud) {
    SearchCtx *c = (SearchCtx *)ud;
    c->changed++;
    snprintf(c->last, sizeof(c->last), "%s", s->data.str ? s->data.str : "");
}
static void on_search_submitted(const SpSignal *s, void *ud) {
    SearchCtx *c = (SearchCtx *)ud;
    c->submitted++;
    snprintf(c->last_submit, sizeof(c->last_submit), "%s", s->data.str ? s->data.str : "");
}
static void on_search_cleared(const SpSignal *s, void *ud) {
    (void)s;
    ((SearchCtx *)ud)->cleared++;
}

static void test_search_bar(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *sb = sp_search_bar_create(root, "Find...");
    sp_node_set_size(sb, sp_px(260), sp_px(36));
    sp_node_set_margin_all(sb, 10);
    CHECK(sb->type == SP_NODE_SEARCH_BAR);
    CHECK(sp_signal_has(sb, SP_SIGNAL_TEXT_CHANGED));
    CHECK(sp_signal_has(sb, SP_SIGNAL_SEARCH_SUBMITTED));
    CHECK(sp_signal_has(sb, SP_SIGNAL_CLEARED));
    CHECK(sp_search_bar_get_clearable(sb));

    SearchCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(sb, SP_SIGNAL_TEXT_CHANGED, on_search_text_changed, &ctx, NULL);
    sp_signal_connect(sb, SP_SIGNAL_SEARCH_SUBMITTED, on_search_submitted, &ctx, NULL);
    sp_signal_connect(sb, SP_SIGNAL_CLEARED, on_search_cleared, &ctx, NULL);

    sp_ui_frame(ui, 400, 300, 0);
    SpRect sr = sp_node_get_rect(sb);
    CHECK_NEAR(sr.w, 260.0f, 1e-3);
    CHECK_NEAR(sr.h, 36.0f, 1e-3);
    SpNode *input = sp_search_bar_get_input(sb);
    CHECK(input && input->type == SP_NODE_TEXT_INPUT);
    CHECK(sp_node_get_parent(input) == sb);
    SpRect ir = sp_node_get_rect(input);
    CHECK(ir.x >= sr.x + 33.9f);
    CHECK(ir.x + ir.w <= sr.x + sr.w - 29.9f);
    CHECK(strcmp(input->data.input.placeholder, "Find...") == 0);

    /* Clicking inside the embedded input focuses it and edits normally. */
    click_at(ui, sr.x + 80, sr.y + sr.h * 0.5f);
    CHECK(sp_node_has_focus(input));
    CHECK(!sp_node_has_focus(sb));
    push_text(ui, "hello");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_search_bar_get_text(sb), "hello") == 0);
    CHECK(strcmp(sp_text_input_get_text(input), "hello") == 0);
    CHECK(ctx.changed == 1 && strcmp(ctx.last, "hello") == 0);

    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.submitted == 1 && strcmp(ctx.last_submit, "hello") == 0);
    CHECK(ctx.changed == 1);

    /* Clicking the clear button area clears the text and reports signals. */
    float clear_x = sr.x + sr.w - 15.0f;
    float cy = sr.y + sr.h * 0.5f;
    CHECK(sp__hit_test(ui, clear_x, cy) == sb);
    click_at(ui, clear_x, cy);
    CHECK(strcmp(sp_search_bar_get_text(sb), "") == 0);
    CHECK(ctx.changed == 2 && ctx.last[0] == '\0');
    CHECK(ctx.cleared == 1);
    CHECK(sp_node_has_focus(input));

    sp_search_bar_set_text(sb, "abc");
    CHECK(ctx.changed == 3 && strcmp(ctx.last, "abc") == 0);
    CHECK(strcmp(sp_search_bar_get_text(sb), "abc") == 0);
    sp_search_bar_set_text(sb, "abc");
    CHECK(ctx.changed == 3);
    sp_search_bar_set_text_no_signal(sb, "xyz");
    CHECK(ctx.changed == 3);
    CHECK(strcmp(sp_search_bar_get_text(sb), "xyz") == 0);

    sp_search_bar_set_placeholder(sb, "New prompt");
    CHECK(strcmp(input->data.input.placeholder, "New prompt") == 0);
    sp_search_bar_set_max_length(sb, 3);
    sp_node_grab_focus(input);
    push_key(ui, SP_KEY_A, SP_MOD_CTRL);
    push_text(ui, "abcdef");
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_search_bar_get_text(sb), "abc") == 0);
    CHECK(ctx.changed == 4 && strcmp(ctx.last, "abc") == 0);

    /* Disabling clearable leaves the text intact and hides the clear hit. */
    sp_search_bar_set_clearable(sb, false);
    CHECK(!sp_search_bar_get_clearable(sb));
    sp_ui_frame(ui, 400, 300, 0);
    int changes_before = ctx.changed;
    int cleared_before = ctx.cleared;
    click_at(ui, clear_x, cy);
    CHECK(strcmp(sp_search_bar_get_text(sb), "abc") == 0);
    CHECK(ctx.changed == changes_before && ctx.cleared == cleared_before);

    sp_search_bar_set_clearable(sb, true);
    CHECK(sp_search_bar_get_clearable(sb));
    sp_ui_frame(ui, 400, 300, 0);
    click_at(ui, clear_x, cy);
    CHECK(strcmp(sp_search_bar_get_text(sb), "") == 0);
    CHECK(ctx.changed == changes_before + 1);
    CHECK(ctx.cleared == cleared_before + 1);
    CHECK(ctx.last[0] == '\0');

    /* Clearing an already-empty search bar is a no-op. */
    int changed_empty = ctx.changed;
    int cleared_empty = ctx.cleared;
    click_at(ui, clear_x, cy);
    CHECK(ctx.changed == changed_empty && ctx.cleared == cleared_empty);

    /* Direct edits to the internal input still forward to the search bar. */
    sp_search_bar_set_text_no_signal(sb, "lens");
    CHECK(ctx.changed == changed_empty);
    sp_text_input_set_text(input, "lens2");
    CHECK(ctx.changed == changed_empty + 1 && strcmp(ctx.last, "lens2") == 0);
    sp_node_grab_focus(input);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ctx.submitted == 2 && strcmp(ctx.last_submit, "lens2") == 0);

    /* Clicking the icon area focuses the embedded input. */
    push_key(ui, SP_KEY_ESCAPE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_node_has_focus(input));
    CHECK(sp__hit_test(ui, sr.x + 10, cy) == sb);
    click_at(ui, sr.x + 10, cy);
    CHECK(sp_node_has_focus(input));
    CHECK(sp_ui_draw_list(ui)->shape_vertex_count > 0);

    CHECK(strcmp(sp_search_bar_get_text(NULL), "") == 0);
    CHECK(sp_search_bar_get_input(NULL) == NULL);
    CHECK(!sp_search_bar_get_clearable(NULL));
    sp_ui_destroy(ui);
}

typedef struct ColorCtx {
    int changes, drag_start, drag_end;
    SpColor last;
} ColorCtx;

static void on_color_changed_sig(const SpSignal *s, void *ud) {
    ColorCtx *c = (ColorCtx *)ud;
    c->changes++;
    c->last = s->data.color;
}
static void on_cp_drag_start_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ColorCtx *)ud)->drag_start++;
}
static void on_cp_drag_end_sig(const SpSignal *s, void *ud) {
    (void)s;
    ((ColorCtx *)ud)->drag_end++;
}

static void test_color_picker(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *p = sp_color_picker_create(root, SP_COLOR_PICKER_SQUARE, sp_color_rgb(255, 0, 0));
    sp_node_set_size(p, sp_px(180), sp_px(180));
    sp_node_set_margin_all(p, 10);
    CHECK(p->type == SP_NODE_COLOR_PICKER);
    CHECK(sp_color_picker_get_shape(p) == SP_COLOR_PICKER_SQUARE);
    CHECK(sp_signal_has(p, SP_SIGNAL_COLOR_CHANGED));
    CHECK(sp_signal_has(p, SP_SIGNAL_DRAG_STARTED));
    CHECK(sp_signal_has(p, SP_SIGNAL_DRAG_ENDED));
    SpColor init = sp_color_picker_get_color(p);
    CHECK_NEAR(init.r, 1.0f, 1e-6);
    CHECK_NEAR(init.g, 0.0f, 1e-6);
    CHECK_NEAR(init.b, 0.0f, 1e-6);
    CHECK_NEAR(init.a, 1.0f, 1e-6);

    ColorCtx cp;
    memset(&cp, 0, sizeof(cp));
    sp_signal_connect(p, SP_SIGNAL_COLOR_CHANGED, on_color_changed_sig, &cp, NULL);
    sp_signal_connect(p, SP_SIGNAL_DRAG_STARTED, on_cp_drag_start_sig, &cp, NULL);
    sp_signal_connect(p, SP_SIGNAL_DRAG_ENDED, on_cp_drag_end_sig, &cp, NULL);

    sp_ui_frame(ui, 500, 600, 0);
    SpRect pr = sp_node_get_rect(p);
    CHECK_NEAR(pr.x, 10.0f, 1e-3);
    CHECK_NEAR(pr.y, 10.0f, 1e-3);
    float size = pr.w < pr.h - 22.0f ? pr.w : pr.h - 22.0f;
    float area_x = pr.x + (pr.w - size) * 0.5f;
    float area_y = pr.y + sp__max(0.0f, (pr.h - 22.0f - size) * 0.5f);
    float bar_x = area_x;
    float bar_y = area_y + size + 10.0f;
    CHECK_NEAR(size, 158.0f, 1e-3);

    /* Click in the saturation/value square: x = sat, y = 1 - val. */
    click_at(ui, area_x + size * 0.25f, area_y + size * 0.25f);
    CHECK(cp.changes == 1 && cp.drag_start == 1 && cp.drag_end == 1);
    SpColor c = sp_color_picker_get_color(p);
    CHECK_NEAR(c.r, 0.75f, 1e-3);
    CHECK_NEAR(c.g, 0.5625f, 1e-3);
    CHECK_NEAR(c.b, 0.5625f, 1e-3);
    CHECK_NEAR(cp.last.r, 0.75f, 1e-3);

    /* Clicking the hue bar at one third sets hue = 120 (green). */
    click_at(ui, bar_x + size / 3.0f, bar_y + 6.0f);
    CHECK(cp.changes == 2 && cp.drag_start == 2 && cp.drag_end == 2);
    c = sp_color_picker_get_color(p);
    CHECK_NEAR(c.r, 0.5625f, 1e-3);
    CHECK_NEAR(c.g, 0.75f, 1e-3);
    CHECK_NEAR(c.b, 0.5625f, 1e-3);

    /* Dragging within the area updates saturation/value continuously. */
    push_move(ui, area_x + size * 0.25f, area_y + size * 0.25f);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT,
                area_x + size * 0.25f, area_y + size * 0.25f);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK(sp_node_is_active(p));
    CHECK(cp.drag_start == 3);
    CHECK(cp.changes == 2); /* same coordinates/hue => no color change */
    push_move(ui, area_x + size * 0.75f, area_y + size * 0.5f);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK(sp_node_is_active(p));
    CHECK(cp.changes == 3);
    c = sp_color_picker_get_color(p);
    CHECK_NEAR(c.r, 0.125f, 1e-3);
    CHECK_NEAR(c.g, 0.5f, 1e-3);
    CHECK_NEAR(c.b, 0.125f, 1e-3);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT,
                area_x + size * 0.75f, area_y + size * 0.5f);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK(!sp_node_is_active(p));
    CHECK(cp.drag_end == 3);

    /* Keyboard nudges hue and value. */
    sp_node_grab_focus(p);
    float hue_before = p->data.colorpicker.hue;
    push_key(ui, SP_KEY_LEFT, 0);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK_NEAR(p->data.colorpicker.hue, hue_before - 2.0f, 1e-3);
    CHECK(cp.changes == 4);
    push_key(ui, SP_KEY_RIGHT, 0);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK_NEAR(p->data.colorpicker.hue, hue_before, 1e-3);
    CHECK(cp.changes == 5);
    push_key(ui, SP_KEY_UP, 0);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK_NEAR(p->data.colorpicker.val, 0.52f, 1e-3);
    CHECK(cp.changes == 6);
    push_key(ui, SP_KEY_UP, SP_MOD_SHIFT);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK_NEAR(p->data.colorpicker.val, 0.62f, 1e-3);
    CHECK(cp.changes == 7);

    /* Programmatic setters, no-signal variants and clamping. */
    sp_color_picker_set_color(p, sp_color_rgb(0, 255, 0));
    CHECK(cp.changes == 8 && cp.last.g > 0.999f);
    CHECK_NEAR(sp_color_picker_get_color(p).g, 1.0f, 1e-5);
    sp_color_picker_set_color(p, sp_color_rgb(0, 255, 0));
    CHECK(cp.changes == 8);
    sp_color_picker_set_color_no_signal(p, sp_color_rgb(0, 0, 255));
    CHECK(cp.changes == 8);
    c = sp_color_picker_get_color(p);
    CHECK_NEAR(c.b, 1.0f, 1e-5);
    CHECK_NEAR(c.r, 0.0f, 1e-5);
    SpColor oob = { 2.0f, -1.0f, 0.5f, 3.0f };
    sp_color_picker_set_color_no_signal(p, oob);
    c = sp_color_picker_get_color(p);
    CHECK_NEAR(c.r, 1.0f, 1e-6);
    CHECK_NEAR(c.g, 0.0f, 1e-6);
    CHECK_NEAR(c.b, 0.5f, 1e-6);
    CHECK_NEAR(c.a, 1.0f, 1e-6);

    /* Shape selection. */
    sp_color_picker_set_shape(p, SP_COLOR_PICKER_CIRCLE);
    CHECK(sp_color_picker_get_shape(p) == SP_COLOR_PICKER_CIRCLE);
    sp_color_picker_set_shape(p, (SpColorPickerShape)99);
    CHECK(sp_color_picker_get_shape(p) == SP_COLOR_PICKER_SQUARE);
    CHECK(sp_color_picker_get_shape(NULL) == SP_COLOR_PICKER_SQUARE);
    CHECK_NEAR(sp_color_picker_get_color(NULL).a, 1.0f, 1e-6);

    /* Circular wheel: angle selects hue, distance selects saturation;
     * a click preserved alpha. */
    SpColor init_c = { 1.0f, 0.0f, 0.0f, 0.5f };
    SpNode *circ = sp_color_picker_create(root, SP_COLOR_PICKER_CIRCLE, init_c);
    sp_node_set_size(circ, sp_px(160), sp_px(160));
    sp_node_set_margin_all(circ, 10);
    CHECK(sp_color_picker_get_shape(circ) == SP_COLOR_PICKER_CIRCLE);
    ColorCtx cc;
    memset(&cc, 0, sizeof(cc));
    sp_signal_connect(circ, SP_SIGNAL_COLOR_CHANGED, on_color_changed_sig, &cc, NULL);
    sp_signal_connect(circ, SP_SIGNAL_DRAG_STARTED, on_cp_drag_start_sig, &cc, NULL);
    sp_signal_connect(circ, SP_SIGNAL_DRAG_ENDED, on_cp_drag_end_sig, &cc, NULL);
    sp_ui_frame(ui, 500, 600, 0);

    SpRect cr = sp_node_get_rect(circ);
    float csize = sp__min(cr.w, cr.h - 22.0f);
    float carea_x = cr.x + (cr.w - csize) * 0.5f;
    float carea_y = cr.y + sp__max(0.0f, (cr.h - 22.0f - csize) * 0.5f);
    float radius = csize * 0.5f;
    float cx = carea_x + radius;
    float cy = carea_y + radius;
    float cbar_x = carea_x;
    float cbar_y = carea_y + csize + 10.0f;

    click_at(ui, cx + radius * 0.5f, cy);
    CHECK(cc.changes == 1 && cc.drag_start == 1 && cc.drag_end == 1);
    c = sp_color_picker_get_color(circ);
    CHECK_NEAR(c.r, 1.0f, 1e-3);
    CHECK_NEAR(c.g, 0.5f, 1e-3);
    CHECK_NEAR(c.b, 0.5f, 1e-3);
    CHECK_NEAR(c.a, 0.5f, 1e-6);

    click_at(ui, cx, cy - radius * 0.25f);
    CHECK(cc.changes == 2);
    c = sp_color_picker_get_color(circ);
    CHECK_NEAR(c.r, 0.875f, 1e-3);
    CHECK_NEAR(c.g, 0.75f, 1e-3);
    CHECK_NEAR(c.b, 1.0f, 1e-3);
    CHECK_NEAR(c.a, 0.5f, 1e-6);

    click_at(ui, cbar_x + csize * 0.25f, cbar_y + 6.0f);
    CHECK(cc.changes == 3);
    c = sp_color_picker_get_color(circ);
    CHECK_NEAR(c.r, 0.21875f, 1e-3);
    CHECK_NEAR(c.g, 0.1875f, 1e-3);
    CHECK_NEAR(c.b, 0.25f, 1e-3);
    CHECK_NEAR(c.a, 0.5f, 1e-6);

    /* The wheel is a smooth triangle fan whose colors are scaled by the
     * current brightness value (0.25 here); its vertices stay inside the
     * circular border instead of spilling past it. */
    const SpDrawList *dl = sp_ui_draw_list(ui);
    int wheel_verts = 0;
    uint32_t center_color = 0;
    bool wheel_inside = true;
    for (uint32_t i = 0; i < dl->shape_vertex_count; i++) {
        const SpShapeVertex *v = &dl->shape_vertices[i];
        if (v->lx == 0.0f && v->ly == 0.0f && v->hx == 1.0f && v->hy == 1.0f &&
            v->radius == 0.0f && v->softness == 0.0f && v->border == 0.0f) {
            if (wheel_verts == 0) center_color = v->color;
            float wx = v->x - cx, wy = v->y - cy;
            if (sqrtf(wx * wx + wy * wy) > radius - 0.5f) wheel_inside = false;
            wheel_verts++;
        }
    }
    CHECK(wheel_verts == 128 * 3);
    CHECK(wheel_inside);
    CHECK((center_color & 0xFFu) == 64u);
    CHECK(((center_color >> 8) & 0xFFu) == 64u);
    CHECK(((center_color >> 16) & 0xFFu) == 64u);
    CHECK(((center_color >> 24) & 0xFFu) == 255u);

    sp_node_set_enabled(circ, false);
    int cc_before = cc.changes;
    click_at(ui, carea_x + csize * 0.5f, carea_y + csize * 0.5f);
    CHECK(cc.changes == cc_before);
    sp_node_set_enabled(circ, true);
    sp_color_picker_set_shape(circ, SP_COLOR_PICKER_SQUARE);
    CHECK(sp_color_picker_get_shape(circ) == SP_COLOR_PICKER_SQUARE);
    sp_ui_frame(ui, 500, 600, 0);
    CHECK(sp_ui_draw_list(ui)->shape_vertex_count > 0);
    sp_ui_destroy(ui);
}

static void test_spinner(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *sp = sp_spinner_create(root);
    sp_node_set_margin_all(sp, 10);
    CHECK(sp->type == SP_NODE_SPINNER);
    CHECK(sp_node_get_mouse_filter(sp) == SP_MOUSE_IGNORE);

    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(sp);
    CHECK_NEAR(r.w, 24.0f, 1e-3);
    CHECK_NEAR(r.h, 24.0f, 1e-3);
    CHECK(sp__hit_test(ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f) == NULL);
    CHECK(sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);

    /* At time zero only the thick track ring is drawn (one rounded-box quad). */
    const SpDrawList *dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_vertex_count == 4);
    const SpShapeVertex *ring = &dl->shape_vertices[0];
    CHECK(ring->kind == 0.0f);
    CHECK_NEAR(ring->radius, 12.0f, 1e-3);
    CHECK_NEAR(ring->border, 3.84f, 1e-3);
    float thickness = ring->border;
    uint32_t track_color = ring->border_color;

    float t0 = sp_ui_time(ui);
    const float step = SP_SPINNER_PERIOD * 0.125f; /* dt is clamped to 0.25s */

    /* When the leading end reaches 225 degrees from the top (-pi/2), the
     * trailing end starts moving; until then the arc grows from the top. */
    for (int i = 0; i < 5; i++) sp_ui_frame(ui, 400, 300, step);
    CHECK_NEAR(sp_ui_time(ui) - t0, SP_SPINNER_PERIOD * SP_SPINNER_TAIL_START, 1e-5);
    CHECK(sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_vertex_count == 8);
    const SpShapeVertex *arc = &dl->shape_vertices[4];
    CHECK(arc->kind == 1.0f);
    CHECK_NEAR(arc->hx, 12.0f, 1e-3);
    CHECK_NEAR(arc->border, thickness, 1e-4);
    CHECK_NEAR(arc->start_angle, -SP_PI * 0.5f, 1e-3);
    CHECK_NEAR(arc->sweep_angle, 5.0f * SP_PI * 0.25f, 1e-3);
    CHECK((arc->color >> 24) == 255u);
    CHECK(arc->color != track_color);

    /* After 315 degrees both ends are moving; the trailing end chases the
     * leading end so the sweep shrinks and the arc slides clockwise. */
    for (int i = 0; i < 2; i++) sp_ui_frame(ui, 400, 300, step);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_vertex_count == 8);
    arc = &dl->shape_vertices[4];
    CHECK_NEAR(arc->start_angle, SP_PI * 5.0f / 6.0f, 1e-3);
    CHECK_NEAR(arc->sweep_angle, SP_PI * 5.0f / 12.0f, 1e-3);

    /* One full cycle returns to the bare track ring at the starting point. */
    sp_ui_frame(ui, 400, 300, step);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_vertex_count == 4);

    /* Disabled spinner still paints (faded) but stops driving animation. */
    sp_ui_frame(ui, 400, 300, SP_SPINNER_PERIOD * 0.125f);
    sp_node_set_enabled(sp, false);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->shape_vertex_count == 8);
    CHECK((dl->shape_vertices[0].border_color >> 24) < (track_color >> 24));
    CHECK((dl->shape_vertices[4].color >> 24) < 255u);

    sp_node_set_enabled(sp, true);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);

    /* Hidden spinner does not paint or animate. */
    sp_node_set_visible(sp, false);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    CHECK(sp_ui_draw_list(ui)->shape_vertex_count == 0);
    sp_ui_destroy(ui);
}

/* ---- scrolling ------------------------------------------------------------ */

static void test_scroll(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *scroll = sp_scroll_create(root);
    sp_node_set_size(scroll, sp_px(200), sp_px(100));
    sp_node_set_padding_all(scroll, 5);
    sp_node_set_gap(scroll, 10);
    sp_node_set_margin_all(scroll, 10);

    for (int i = 0; i < 8; i++) {
        SpNode *c = sp_box_create(scroll);
        sp_node_set_size(c, sp_px(100), sp_px(40));
    }
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(scroll, SP_SIGNAL_SCROLLED, on_scrolled_sig, &ctx, NULL);

    sp_ui_frame(ui, 400, 300, 0);
    SpRect sr = sp_node_get_rect(scroll);
    /* content: 8*40 + 7*10 = 390; viewport = content rect (190x90) */
    CHECK_NEAR(scroll->data.scroll.content_h, 390, 1e-3);
    CHECK_NEAR(scroll->data.scroll.view_h, 90, 1e-3);
    CHECK_NEAR(scroll->data.scroll.view_w, 190, 1e-3);

    /* Wheel down (dy = -1) over the scroll area -> target +56 */
    float px = sr.x + sr.w * 0.5f, py = sr.y + sr.h * 0.5f;
    push_wheel(ui, px, py, 0, -1);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(scroll->data.scroll.target_y, 56.0, 1e-3);
    CHECK(ctx.last_vec.y > 55.9f);
    CHECK(sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);

    for (int i = 0; i < 12; i++) sp_ui_frame(ui, 400, 300, 0.1f);
    CHECK_NEAR(scroll->data.scroll.offset_y, 56.0, 0.3);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    /* Clamp at maximum */
    for (int i = 0; i < 20; i++) {
        push_wheel(ui, px, py, 0, -1);
        sp_ui_frame(ui, 400, 300, 0.1f);
    }
    for (int i = 0; i < 12; i++) sp_ui_frame(ui, 400, 300, 0.1f);
    CHECK_NEAR(scroll->data.scroll.target_y, 390.0f - 90.0f, 1e-3);
    CHECK_NEAR(scroll->data.scroll.offset_y, 300.0f, 0.3);

    /* Wheel up */
    push_wheel(ui, px, py, 0, 1);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(scroll->data.scroll.target_y, 300.0 - 56.0, 1e-3);

    /* Children moved up by the scroll offset */
    SpNode *first = sp_node_get_child(scroll, 0);
    CHECK_NEAR(sp_node_get_rect(first).y, sr.y + 5.0f - scroll->data.scroll.offset_y, 0.5);

    /* Programmatic offsets */
    sp_scroll_set_offset_immediate(scroll, 0, 100);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(scroll->data.scroll.offset_y, 100.0, 1e-3);
    CHECK_NEAR(sp_scroll_get_offset(scroll).y, 100.0, 1e-3);
    sp_scroll_set_offset(scroll, 0, 0);
    for (int i = 0; i < 12; i++) sp_ui_frame(ui, 400, 300, 0.1f);
    CHECK_NEAR(scroll->data.scroll.offset_y, 0.0, 0.3);
    CHECK_NEAR(sp_scroll_get_offset(scroll).x, 0.0, 1e-6);

    /* Scrollbar hit test takes priority over children covering the area */
    push_move(ui, px, py);
    SpRect tr = scroll->layout.pad[0] ? scroll->rect : scroll->rect;
    (void)tr;
    SpRect content = sp__node_content_rect(scroll);
    float sbx = content.x + content.w - 4.0f;
    float sby = content.y + 10.0f;
    SpNode *hit = sp__hit_test(ui, sbx, sby);
    CHECK(hit == scroll);

    /* Horizontal wheel clamps to zero (no horizontal overflow). */
    push_wheel(ui, px, py, -1, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK_NEAR(scroll->data.scroll.target_x, 0.0, 1e-6);

    sp_ui_destroy(ui);
}

static void test_clipping_and_hit_test(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *clip = sp_column_create(root);
    sp_node_set_size(clip, sp_px(50), sp_px(50));
    sp_node_set_margin_all(clip, 10);
    sp_node_set_clip(clip, true);
    SpNode *child = sp_box_create(clip);
    sp_node_set_size(child, sp_px(100), sp_px(100));
    sp_node_set_background(child, sp_color_rgb(255, 0, 0));
    sp_node_set_mouse_filter(child, SP_MOUSE_STOP);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect cr = sp_node_get_rect(clip);
    SpRect chr = sp_node_get_rect(child);
    CHECK_NEAR(cr.x, 10, 1e-4);
    CHECK_NEAR(cr.w, 50, 1e-4);
    CHECK_NEAR(chr.w, 100, 1e-4);

    const SpDrawList *dl = sp_ui_draw_list(ui);
    bool found_clipped_shape = false;
    for (uint32_t i = 0; i < dl->cmd_count; i++) {
        const SpDrawCmd *cmd = &dl->cmds[i];
        if (cmd->pipeline == SP_PIPELINE_SHAPE && cmd->index_count > 0) {
            if (cmd->clip.w <= 50.01f && cmd->clip.h <= 50.01f) found_clipped_shape = true;
        }
    }
    CHECK(found_clipped_shape);

    CHECK(sp__hit_test(ui, 20, 20) == child);
    CHECK(sp__hit_test(ui, 80, 80) != child); /* outside clip, inside child rect */
    CHECK(sp__hit_test(ui, 80, 80) == NULL);
    sp_ui_destroy(ui);
}

/* ---- events, animations, visibility, painting ----------------------------- */

static void test_visibility_disabled_and_clicks(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(200), sp_px(100));
    sp_node_set_padding_all(col, 10);
    SpNode *btn = sp_button_create(col, "B");
    sp_node_set_size(btn, sp_px(100), sp_px(40));
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(btn, SP_SIGNAL_CLICKED, on_clicked_sig, &ctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(btn);
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;

    /* Disabled node is not clickable */
    sp_node_set_enabled(btn, false);
    click_at(ui, cx, cy);
    CHECK(ctx.clicked == 0);
    sp_node_set_enabled(btn, true);
    click_at(ui, cx, cy);
    CHECK(ctx.clicked == 1);

    /* Hidden node is not clickable */
    sp_node_set_visible(btn, false);
    click_at(ui, cx, cy);
    CHECK(ctx.clicked == 1);
    CHECK(sp__hit_test(ui, cx, cy) != btn);
    sp_node_set_visible(btn, true);

    /* Disabling the parent disables the subtree for input */
    sp_node_set_enabled(col, false);
    click_at(ui, cx, cy);
    CHECK(ctx.clicked == 1);
    CHECK(!sp_node_is_enabled(btn));
    sp_node_set_enabled(col, true);
    click_at(ui, cx, cy);
    CHECK(ctx.clicked == 2);

    /* Window focus loss clears hover and cancels capture */
    push_move(ui, cx, cy);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_is_active(btn));
    SpEvent fev;
    memset(&fev, 0, sizeof(fev));
    fev.type = SP_EVENT_FOCUS;
    fev.focus.focused = false;
    sp_ui_handle_event(ui, &fev);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_node_is_active(btn));
    CHECK(!sp_node_is_hovered(btn));
    CHECK(sp_node_get_hovered(ui) == NULL);
    sp_ui_destroy(ui);
}

static void test_animations_and_time(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *btn = sp_button_create(root, "Hover");
    sp_node_set_size(btn, sp_px(100), sp_px(36));
    sp_node_set_margin_all(btn, 20);
    sp_ui_frame(ui, 400, 300, 0.25f);
    CHECK_NEAR(sp_ui_time(ui), 0.25f, 1e-6);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    SpRect r = sp_node_get_rect(btn);
    push_move(ui, r.x + 5, r.y + 5);
    sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(sp_node_is_hovered(btn));
    CHECK(btn->hover_t > 0.0f && btn->hover_t < 1.0f);
    CHECK(sp_ui_is_animating(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);

    int guard = 0;
    while (sp_ui_is_animating(ui) && guard++ < 50) sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(!sp_ui_is_animating(ui));
    CHECK_NEAR(btn->hover_t, 1.0f, 1e-4);
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    /* Pressure animation */
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, r.x + 5, r.y + 5);
    sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK(btn->press_t > 0.0f);
    CHECK(sp_ui_is_animating(ui));
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, r.x + 5, r.y + 5);
    guard = 0;
    while (sp_ui_is_animating(ui) && guard++ < 50) sp_ui_frame(ui, 400, 300, 0.05f);
    CHECK_NEAR(btn->press_t, 0.0f, 1e-4);
    CHECK(!sp_ui_is_animating(ui));

    /* dt is clamped to 0.25 */
    float t0 = sp_ui_time(ui);
    sp_ui_frame(ui, 400, 300, 10.0f);
    CHECK_NEAR(sp_ui_time(ui) - t0, 0.25f, 1e-6);

    /* Resize event doesn't crash */
    push_resize(ui, 800, 600);
    sp_ui_frame(ui, 800, 600, 0.016f);
    CHECK(sp_ui_draw_list(ui) != NULL);
    sp_ui_destroy(ui);
}

typedef struct PaintCtx {
    int calls;
    SpFont *font;
} PaintCtx;

static void custom_paint(SpNode *node, SpPainter *painter, void *ud) {
    PaintCtx *ctx = (PaintCtx *)ud;
    ctx->calls++;
    SpRect r = sp_node_get_rect(node);
    sp_painter_fill(painter, r, 3.0f, sp_color_rgb(255, 0, 0));
    sp_painter_fill_gradient(painter, r, 3.0f, sp_color_rgb(1, 2, 3), sp_color_rgb(4, 5, 6));
    sp_painter_outline(painter, r, 3.0f, sp_color_rgb(255, 255, 255), 1.0f);
    sp_painter_shadow(painter, r, 3.0f, sp_color_rgba(0, 0, 0, 128), 8.0f, 1.0f, 2.0f);
    sp_painter_text(painter, ctx->font, sp_vec2(r.x, r.y), "Hi", sp_color_rgb(255, 255, 255));
    SpRect clip = { r.x, r.y, 10.0f, 10.0f };
    sp_painter_push_clip(painter, clip);
    sp_painter_fill(painter, r, 0.0f, sp_color_rgb(0, 255, 0));
    sp_painter_pop_clip(painter);
}

static void test_paint_and_draw_list(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *box = sp_box_create(root);
    sp_node_set_size(box, sp_px(100), sp_px(50));
    sp_node_set_margin_all(box, 10);
    sp_node_set_background(box, sp_color_rgb(10, 20, 30));
    sp_node_set_border(box, sp_color_rgb(200, 200, 200), 1.0f);
    sp_node_set_radius(box, 6.0f);

    PaintCtx pctx;
    memset(&pctx, 0, sizeof(pctx));
    pctx.font = sp_ui_theme(ui)->font_body;
    sp_node_set_paint(box, custom_paint, &pctx);

    SpNode *label = sp_label_create(box, "Hello");
    sp_label_set_font(label, sp_ui_theme(ui)->font_bold);
    sp_label_set_color(label, sp_color_rgb(255, 255, 0));
    sp_label_set_align(label, SP_TEXT_CENTER);

    SpNode *hidden = sp_label_create(box, "Hidden");
    sp_node_set_visible(hidden, false);

    sp_ui_frame(ui, 400, 300, 0);
    CHECK(pctx.calls == 1);

    const SpDrawList *dl = sp_ui_draw_list(ui);
    CHECK(dl != NULL);
    CHECK(dl->shape_vertex_count >= 4 * 5); /* bg + 4 painter shapes (fill, grad, outline, shadow, clip fill) */
    CHECK(dl->shape_index_count >= 6 * 5);
    CHECK(dl->text_vertex_count >= 4 * 2);
    CHECK(dl->cmd_count >= 2);

    /* Default background fill was drawn: first shape command spans box rect. */
    bool has_bg = false, has_10x10_clip = false, has_text_cmd = false;
    for (uint32_t i = 0; i < dl->cmd_count; i++) {
        const SpDrawCmd *cmd = &dl->cmds[i];
        CHECK(cmd->index_count > 0);
        if (cmd->pipeline == SP_PIPELINE_TEXT) has_text_cmd = true;
        if (cmd->pipeline == SP_PIPELINE_SHAPE) {
            if (cmd->clip.w == 400.0f && cmd->clip.h == 300.0f) has_bg = true;
            if (cmd->clip.w == 10.0f && cmd->clip.h == 10.0f) has_10x10_clip = true;
        }
        /* index ranges are contiguous with offsets */
        uint32_t max_index = cmd->pipeline == SP_PIPELINE_SHAPE ? dl->shape_index_count : dl->text_index_count;
        CHECK((uint64_t)cmd->index_offset + cmd->index_count <= max_index);
    }
    CHECK(has_bg);
    CHECK(has_10x10_clip);
    CHECK(has_text_cmd);

    /* Atlas got populated with glyph coverage and its generation changed. */
    const SpAtlas *atlas = sp_ui_atlas(ui);
    CHECK(atlas != NULL);
    CHECK(atlas->width == SP_ATLAS_W && atlas->height == SP_ATLAS_H);
    CHECK(atlas->generation > 1);
    size_t nonzero = 0;
    for (size_t i = 0; i < (size_t)atlas->width * atlas->height; i++)
        if (atlas->pixels[i] != 0) { nonzero++; break; }
    CHECK(nonzero == 1);

    /* Custom paint function is NULL-safe to clear */
    sp_node_set_paint(box, NULL, NULL);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(pctx.calls == 1);
    sp_ui_destroy(ui);
}

static void test_clip_and_pop_balance(void) {
    /* Many nested clips should not overflow the clip stack */
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *n = root;
    for (int i = 0; i < SP_MAX_CLIP + 10; i++) {
        SpNode *c = sp_box_create(n);
        sp_node_set_size(c, sp_px(200), sp_px(200));
        sp_node_set_clip(c, true);
        n = c;
    }
    sp_node_set_size(n, sp_px(10), sp_px(10));
    sp_node_set_background(n, sp_color_rgb(1, 2, 3));
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(ui->painter.clip_depth == 0);
    CHECK(sp_ui_draw_list(ui)->shape_vertex_count > 0);
    sp_ui_destroy(ui);
}

static void test_deferred_destroy_during_frame(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(200), sp_px(100));
    sp_node_set_padding_all(col, 10);
    SpNode *btn = sp_button_create(col, "Boom");
    sp_node_set_size(btn, sp_px(120), sp_px(40));
    SpNode *sibling = sp_button_create(col, "Sibling");
    sp_node_set_size(sibling, sp_px(120), sp_px(40));

    DestroyInSignalCtx dctx;
    memset(&dctx, 0, sizeof(dctx));
    dctx.target = btn;
    ClickCtx cctx;
    memset(&cctx, 0, sizeof(cctx));
    cctx.destroy_on_press = true;
    cctx.click_destroy_target = btn;
    sp_signal_connect(btn, SP_SIGNAL_DESTROYED, on_destroy_emitter, &dctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &cctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_CLICKED, on_clicked_sig, &cctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r = sp_node_get_rect(btn);
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    push_move(ui, cx, cy);
    push_button(ui, SP_EVENT_POINTER_DOWN, SP_MOUSE_LEFT, cx, cy);
    push_button(ui, SP_EVENT_POINTER_UP, SP_MOUSE_LEFT, cx, cy);
    sp_ui_frame(ui, 400, 300, 0);

    CHECK(cctx.pressed == 1);
    CHECK(cctx.clicked == 0);      /* destroyed before clicked could fire */
    CHECK(dctx.destroyed == 1);    /* zombie processed at end of frame */
    CHECK(sp_node_get_child_count(col) == 1);
    CHECK(sp_node_get_child(col, 0) == sibling);
    CHECK(ui->captured == NULL);
    CHECK(ui->focus == NULL || ui->focus != btn);
    CHECK(sp_node_get_hovered(ui) == NULL);

    /* No stale hover after the destroyed node is gone. */
    sp_ui_frame(ui, 400, 300, 0.1f);
    CHECK(sp_node_get_hovered(ui) == NULL);
    sp_ui_destroy(ui);
}

static void test_programmatic_focus_callback_destroys_target(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *old = sp_button_create(root, "Old focus");
    SpNode *next = sp_button_create(root, "Next focus");
    DestroyInSignalCtx ctx = {.target = next};
    sp_signal_connect(next, SP_SIGNAL_DESTROYED, on_destroy_emitter, &ctx, NULL);
    sp_signal_connect(old, SP_SIGNAL_FOCUS_EXITED, on_destroy_emitter_handler, &ctx, NULL);
    sp_node_grab_focus(old);
    sp_node_grab_focus(next);
    CHECK(sp_node_get_focus(ui) == NULL);
    CHECK(ctx.destroyed == 1);
    CHECK(sp_node_get_child_count(root) == 1);
    sp_ui_destroy(ui);
}

static void test_programmatic_radio_callback_destroys_target(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *group = sp_radio_group_create(root);
    SpNode *old = sp_radio_create(group, "Old selection");
    SpNode *next = sp_radio_create(group, "Next selection");
    DestroyInSignalCtx ctx = {.target = next};
    sp_signal_connect(next, SP_SIGNAL_DESTROYED, on_destroy_emitter, &ctx, NULL);
    sp_radio_set_selected(old, true);
    SpConnection conn = {0};
    CHECK(sp_signal_connect(old, SP_SIGNAL_TOGGLED, on_destroy_emitter_handler, &ctx, &conn));
    sp_radio_set_selected(next, true);
    CHECK(sp_radio_group_get_selected(group) == NULL);
    CHECK(ctx.destroyed == 1);
    CHECK(sp_node_get_child_count(group) == 1);

    sp_signal_disconnect(conn);
    sp_radio_set_selected(old, true);
    ctx.target = group;
    sp_signal_connect(old, SP_SIGNAL_TOGGLED, on_destroy_emitter_handler, &ctx, NULL);
    sp_radio_group_clear_selection(group);
    CHECK(sp_node_get_child_count(root) == 0);
    sp_ui_destroy(ui);
}

static void test_deferred_destroy_ancestor(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *col = sp_column_create(root);
    sp_node_set_size(col, sp_px(200), sp_px(100));
    sp_node_set_padding_all(col, 10);
    SpNode *btn = sp_button_create(col, "Boom");
    sp_node_set_size(btn, sp_px(120), sp_px(40));

    DestroyInSignalCtx dctx;
    memset(&dctx, 0, sizeof(dctx));
    dctx.target = col;
    ClickCtx cctx;
    memset(&cctx, 0, sizeof(cctx));
    cctx.destroy_on_press = true;
    cctx.click_destroy_target = col;
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &cctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_DESTROYED, on_destroy_emitter, &dctx, NULL);
    sp_ui_frame(ui, 400, 300, 0);

    SpRect r = sp_node_get_rect(btn);
    click_at(ui, r.x + 10, r.y + 10);
    CHECK(cctx.pressed == 1);
    CHECK(dctx.destroyed == 1); /* child destroyed as part of subtree */
    CHECK(sp_node_get_child_count(root) == 0);
    CHECK(ui->captured == NULL);
    CHECK(ui->hovered == NULL);
    CHECK(ui->focus == NULL);
    sp_ui_destroy(ui);
}

static void test_theme_and_fonts_swap(void) {
    SpTheme light = sp_theme_light();
    SpUi *ui = sp_ui_create(&light);
    SpTheme *th = sp_ui_theme(ui);
    CHECK(th->font_body != NULL);
    /* light theme bg differs from dark */
    SpTheme dark = sp_theme_dark();
    CHECK_NEAR(dark.bg.r, 0x0C / 255.0f, 1e-4);
    CHECK(light.bg.r > 0.85f);

    SpNode *badge = sp_label_create(sp_ui_root(ui), "Theme");
    sp_label_set_color(badge, sp_color_hex(0xFF0000, 1.0f));
    sp_label_clear_color(badge);
    sp_label_set_align(badge, SP_TEXT_RIGHT);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_ui_theme(ui)->font_body != NULL);

    SpTheme dark2 = sp_theme_dark();
    sp_ui_set_theme(ui, &dark2);
    CHECK_NEAR(sp_ui_theme(ui)->bg.r, 0x0C / 255.0f, 1e-4);
    CHECK(sp_ui_theme(ui)->font_body != NULL);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_ui_draw_list(ui)->text_vertex_count > 0);
    sp_ui_destroy(ui);
}

static void test_font_display_and_empty_label(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpTheme *th = sp_ui_theme(ui);
    CHECK(th->font_display != NULL);
    CHECK(sp_font_pixel_size(th->font_display) > sp_font_pixel_size(th->font_title));

    /* survives theme swaps when the new theme leaves the slot NULL */
    SpTheme light = sp_theme_light();
    sp_ui_set_theme(ui, &light);
    CHECK(sp_ui_theme(ui)->font_display == th->font_display);
    CHECK(sp_ui_theme(ui)->font_body == th->font_body);
    sp_ui_destroy(ui);

    /* empty labels reserve one line height, so display lines do not
     * collapse between texts (no " " placeholder hack needed) */
    SpUi *ui2 = sp_ui_create(NULL);
    SpNode *col = sp_column_create(sp_ui_root(ui2));
    SpNode *empty = sp_label_create(col, "");
    SpNode *text = sp_label_create(col, "42");
    sp_ui_frame(ui2, 200, 200, 0);
    float lh = sp_font_line_height(sp_ui_theme(ui2)->font_body);
    SpRect re = sp_node_get_rect(empty);
    SpRect rt = sp_node_get_rect(text);
    CHECK_NEAR(re.h, lh, 1e-3);
    CHECK_NEAR(rt.h, lh, 1e-3);
    /* typing into the previously empty line keeps the same height */
    sp_label_set_text(empty, "12.5 + 3");
    sp_ui_frame(ui2, 200, 200, 0);
    CHECK_NEAR(sp_node_get_rect(empty).h, lh, 1e-3);
    sp_ui_destroy(ui2);
}

static void test_font_size_override(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpTheme *th = sp_ui_theme(ui);
    SpFont *body = th->font_body;

    /* ---- sp_font_derive: same typeface, arbitrary pixel size ---- */
    SpFont *d40 = sp_font_derive(ui, body, 40.0f);
    CHECK(d40 != NULL && d40 != body);
    CHECK_NEAR(sp_font_pixel_size(d40), 40.0f, 1e-4);
    CHECK(sp_font_line_height(d40) > sp_font_line_height(body));
    CHECK(sp_font_measure_text(d40, "Hello") > sp_font_measure_text(body, "Hello"));
    /* cached: the same (source, size) pair returns the same font */
    CHECK(sp_font_derive(ui, body, 40.0f) == d40);
    /* the source's own size returns the source itself */
    CHECK(sp_font_derive(ui, body, sp_font_pixel_size(body)) == body);
    /* deriving from a derived font keeps working */
    SpFont *d80 = sp_font_derive(ui, d40, 80.0f);
    CHECK(d80 != NULL && d80 != d40);
    CHECK_NEAR(sp_font_pixel_size(d80), 80.0f, 1e-4);
    CHECK(sp_font_measure_text(d80, "H") > sp_font_measure_text(d40, "H"));
    /* guards */
    CHECK(sp_font_derive(ui, NULL, 20.0f) == NULL);
    CHECK(sp_font_derive(NULL, body, 20.0f) == NULL);
    SpUi *ui2 = sp_ui_create(NULL);
    CHECK(sp_font_derive(ui, sp_ui_theme(ui2)->font_body, 20.0f) == NULL);
    sp_ui_destroy(ui2);
    /* works for user-loaded fonts too */
    char path[512];
    snprintf(path, sizeof(path), "%s/assets/fonts/JetBrainsMono-Regular.ttf", SPRUCE_SOURCE_DIR);
    SpFont *mono22 = sp_font_load_file(ui, path, 22.0f);
    CHECK(mono22 != NULL);
    SpFont *mono30 = sp_font_derive(ui, mono22, 30.0f);
    CHECK(mono30 != NULL);
    CHECK_NEAR(sp_font_pixel_size(mono30), 30.0f, 1e-4);
    CHECK(sp_font_measure_text(mono30, "mono") > sp_font_measure_text(mono22, "mono"));

    /* ---- per-node override resizes the text a label draws ---- */
    SpNode *col = sp_column_create(sp_ui_root(ui));
    SpNode *label = sp_label_create(col, "Hello");
    CHECK(sp_node_get_font_size(label) == 0.0f);
    sp_ui_frame(ui, 200, 400, 0);
    float base_h = sp_node_get_rect(label).h;
    CHECK_NEAR(base_h, sp_font_line_height(body), 1e-3);

    sp_node_set_font_size(label, 40.0f);
    CHECK(sp_node_get_font_size(label) == 40.0f);
    sp_ui_frame(ui, 200, 400, 0);
    CHECK_NEAR(sp_node_get_rect(label).h, sp_font_line_height(d40), 1e-3);
    CHECK(sp_node_get_rect(label).h > base_h);
    CHECK(sp_ui_draw_list(ui)->text_vertex_count > 0); /* actually drawn */

    /* clearing the override falls back to the theme slot */
    sp_node_set_font_size(label, 0.0f);
    CHECK(sp_node_get_font_size(label) == 0.0f);
    sp_ui_frame(ui, 200, 400, 0);
    CHECK_NEAR(sp_node_get_rect(label).h, base_h, 1e-3);

    /* ---- inheritance: ancestors apply until overridden ---- */
    sp_node_set_font_size(col, 30.0f);
    SpNode *inherited = sp_label_create(col, "A");
    SpNode *own = sp_label_create(col, "B");
    sp_node_set_font_size(own, 14.0f);
    SpNode *empty30 = sp_label_create(col, "");
    sp_ui_frame(ui, 200, 400, 0);
    SpFont *d30 = sp_font_derive(ui, body, 30.0f);
    CHECK_NEAR(sp_node_get_rect(inherited).h, sp_font_line_height(d30), 1e-3);
    CHECK_NEAR(sp_node_get_rect(own).h,
               sp_font_line_height(sp_font_derive(ui, body, 14.0f)), 1e-3);
    CHECK_NEAR(sp_node_get_rect(empty30).h, sp_font_line_height(d30), 1e-3);
    CHECK(sp_node_get_font_size(inherited) == 0.0f); /* own flag still unset */

    /* ---- buttons: the internal label follows the button's override ---- */
    SpNode *btn = sp_button_create(col, "OK");
    sp_ui_frame(ui, 200, 400, 0);
    SpNode *btn_label = sp_node_get_child(btn, 0);
    CHECK(btn_label != NULL);
    float btn_base_h = sp_node_get_rect(btn_label).h;
    sp_node_set_font_size(btn, 40.0f);
    sp_ui_frame(ui, 200, 400, 0);
    CHECK_NEAR(sp_node_get_rect(btn_label).h, sp_font_line_height(d40), 1e-3);
    CHECK(sp_node_get_rect(btn_label).h > btn_base_h);
    CHECK(sp_node_get_rect(btn).h > 40.0f); /* button grows to fit */

    /* ---- text inputs: text, placeholder and metrics all follow ---- */
    /* (the column still inherits 30px here, so the baseline is lh(30)) */
    SpNode *input = sp_text_input_create(col, "type here");
    sp_ui_frame(ui, 200, 600, 0);
    float input_base_h = sp_node_get_rect(input).h;
    sp_node_set_font_size(input, 36.0f);
    sp_ui_frame(ui, 200, 600, 0);
    float grown_h = sp_node_get_rect(input).h;
    CHECK(grown_h > input_base_h + 5.0f);
    CHECK_NEAR(grown_h - input_base_h,
               sp_font_line_height(sp_font_derive(ui, body, 36.0f)) -
                   sp_font_line_height(sp_font_derive(ui, body, 30.0f)),
               1e-3);
    /* caret/selection geometry uses the same font: click into the field */
    sp_ui_click(ui, input);
    sp_ui_frame(ui, 200, 600, 0); /* processes the click through input_index_from_x */
    CHECK(sp_text_input_get_text(input)[0] == '\0'); /* placeholder, no crash */

    sp_ui_destroy(ui);
}

/* ---- header bar ------------------------------------------------------------- */

static char fake_title[64] = "Test App";
static bool fake_maximized, fake_closed, fake_iconified, fake_moved;
static int fake_max_calls;
static int fake_window_obj; /* never dereferenced; ops drive everything */

static const char *fake_ops_get_title(const SpWindow *win) {
    (void)win;
    return fake_title;
}
static bool fake_ops_is_maximized(const SpWindow *win) {
    (void)win;
    return fake_maximized;
}
static void fake_ops_set_maximized(SpWindow *win, bool m) {
    (void)win;
    fake_maximized = m;
    fake_max_calls++;
}
static void fake_ops_request_close(SpWindow *win) {
    (void)win;
    fake_closed = true;
}
static void fake_ops_iconify(SpWindow *win) {
    (void)win;
    fake_iconified = true;
}
static void fake_ops_begin_move(SpWindow *win) {
    (void)win;
    fake_moved = true;
}

static void send_button(SpUi *ui, float x, float y, bool down) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = down ? SP_EVENT_POINTER_DOWN : SP_EVENT_POINTER_UP;
    ev.button.which = SP_MOUSE_LEFT;
    ev.button.x = x;
    ev.button.y = y;
    sp_ui_handle_event(ui, &ev);
}

static void test_header_bar(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpTheme *th = sp_ui_theme(ui);
    CHECK_NEAR(th->header_height, 40.0f, 1e-4);

    /* the widget: full-width bar of the theme header height, content below */
    SpNode *col = sp_column_create(sp_ui_root(ui));
    SpNode *bar = sp_header_create(col);
    CHECK(bar != NULL);
    CHECK(sp_node_get_type(bar) == SP_NODE_HEADER);
    SpNode *content = sp_panel_create(col);
    sp_node_set_grow(content, 1.0f);
    sp_ui_frame(ui, 300, 200, 0);
    SpRect rb = sp_node_get_rect(bar);
    CHECK_NEAR(rb.h, th->header_height, 1e-3);
    CHECK_NEAR(rb.w, 300.0f, 1e-3);
    CHECK_NEAR(rb.x, 0.0f, 1e-3);
    CHECK_NEAR(sp_node_get_rect(content).y, rb.y + rb.h, 1e-3);
    CHECK(sp_ui_check_layout(ui));

    /* headless (no window attached): press/drag must not crash or misbehave */
    sp_ui_click(ui, bar);
    sp_ui_frame(ui, 300, 200, 0);
    push_move(ui, 50.0f, 20.0f);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(sp_node_get_child_count(col) == 2);

    /* ---- default header with a fake ops table ---- */
    const SpWindowOps fake_ops = {
        .begin_move = fake_ops_begin_move,
        .is_maximized = fake_ops_is_maximized,
        .set_maximized = fake_ops_set_maximized,
        .request_close = fake_ops_request_close,
        .iconify = fake_ops_iconify,
        .get_title = fake_ops_get_title,
    };
    ui->window = (SpWindow *)&fake_window_obj;
    ui->win_ops = &fake_ops;

    sp_ui_install_default_header(ui, ui->window);
    sp_ui_frame(ui, 300, 200, 0);
    SpNode *def = sp_node_get_child(sp_ui_root(ui), 0);
    CHECK(sp_node_get_type(def) == SP_NODE_HEADER);
    CHECK(def != bar); /* a separate bar, prepended above the app content */
    CHECK(sp_ui_check_layout(ui));
    CHECK(sp_ui_draw_list(ui)->text_vertex_count > 0); /* the "x" label draws */
    /* structure: [title area, buttons row] */
    CHECK(sp_node_get_child_count(def) == 2);
    SpNode *btn_area = sp_node_get_child(def, 1);
    CHECK(sp_node_get_child_count(btn_area) == 3);
    CHECK(ui->header_title != NULL);
    CHECK(sp__str_eq("Test App", sp_label_get_text(ui->header_title)));

    /* buttons fire window actions through the ops table */
    SpNode *minb = sp_node_get_child(btn_area, 0);
    SpNode *maxb = sp_node_get_child(btn_area, 1);
    SpNode *closeb = sp_node_get_child(btn_area, 2);
    sp_ui_click(ui, closeb);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_closed);
    sp_ui_click(ui, minb);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_iconified);
    sp_ui_click(ui, maxb);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_maximized && fake_max_calls == 1);
    sp_ui_click(ui, maxb);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(!fake_maximized && fake_max_calls == 2);

    /* the title label follows the window title on the next frame */
    snprintf(fake_title, sizeof(fake_title), "Renamed");
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(sp__str_eq("Renamed", sp_label_get_text(ui->header_title)));

    /* dragging the bar moves the window past a small threshold */
    fake_moved = false;
    SpRect rd = sp_node_get_rect(def);
    float hx = rd.x + rd.w * 0.5f, hy = rd.y + rd.h * 0.5f;
    send_button(ui, hx, hy, true);
    push_move(ui, hx + 2.0f, hy + 2.0f);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(!fake_moved); /* below the drag threshold */
    push_move(ui, hx + 20.0f, hy + 20.0f);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_moved); /* crossed the threshold -> begin_move */
    send_button(ui, hx + 20.0f, hy + 20.0f, false);
    sp_ui_frame(ui, 300, 200, 0);

    /* double click toggles maximize instead of dragging */
    fake_maximized = false;
    fake_max_calls = 0;
    send_button(ui, hx, hy, true);
    sp_ui_frame(ui, 300, 200, 0); /* dt = 0: both presses share one timestamp */
    send_button(ui, hx, hy, false);
    sp_ui_frame(ui, 300, 200, 0);
    send_button(ui, hx, hy, true);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_maximized && fake_max_calls == 1);
    send_button(ui, hx, hy, false);
    sp_ui_frame(ui, 300, 200, 0);

    /* the press after a double click is a fresh gesture: dragging works but
     * no triple-click maximize fires */
    fake_moved = false;
    send_button(ui, hx, hy, true);
    push_move(ui, hx + 20.0f, hy + 20.0f);
    sp_ui_frame(ui, 300, 200, 0);
    CHECK(fake_moved && fake_max_calls == 1);
    send_button(ui, hx + 20.0f, hy + 20.0f, false);
    sp_ui_frame(ui, 300, 200, 0);

    sp_ui_destroy(ui);
}

static void test_testing_helpers(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *col = sp_column_create(sp_ui_root(ui));
    sp_node_set_name(col, "panel");
    SpNode *btn = sp_button_create(col, "hit me");
    sp_node_set_name(btn, "the-button");
    SpNode *input = sp_text_input_create(col, "");
    sp_node_set_name(input, "field");
    sp_ui_frame(ui, 300, 300, 0);

    /* find by name */
    CHECK(sp_ui_find_node(ui, "the-button") == btn);
    CHECK(sp_ui_find_node(ui, "field") == input);
    CHECK(sp_node_find_by_name(col, "the-button") == btn);
    CHECK(sp_ui_find_node(ui, "nope") == NULL);
    CHECK(sp_ui_find_node(ui, "") == NULL);
    CHECK(sp_ui_find_node(NULL, "x") == NULL);
    SpVec2 center = sp_node_center(btn);
    SpRect br = sp_node_get_rect(btn);
    CHECK_NEAR(center.x, br.x + br.w * 0.5f, 1e-3);
    CHECK_NEAR(center.y, br.y + br.h * 0.5f, 1e-3);

    /* click drives a button without manual rect math */
    ClickCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_sig, &ctx, NULL);
    sp_signal_connect(btn, SP_SIGNAL_CLICKED, on_clicked_sig, &ctx, NULL);
    CHECK(sp_ui_click(ui, btn));
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(ctx.pressed == 1 && ctx.clicked == 1);
    /* invisible nodes refuse to be clicked */
    sp_node_set_visible(btn, false);
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(!sp_ui_click(ui, btn));
    sp_node_set_visible(btn, true);
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(sp_ui_click(ui, btn));
    sp_ui_frame(ui, 300, 300, 0); /* consume the click before touching focus */

    /* text + keys reach a focused input, splitting on UTF-8 boundaries */
    sp_node_grab_focus(input);
    sp_ui_frame(ui, 300, 300, 0);
    sp_ui_send_text(ui, "h\xc3\xa9llo");
    sp_ui_send_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(input), "h\xc3\xa9llo") == 0);
    /* 20 two-byte code points = 40 bytes > the 31-byte payload: the split
     * must fall between code points, never inside one */
    sp_ui_send_text(ui,
                    "\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1"
                    "\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1"
                    "\xce\xb1\xce\xb1\xce\xb1\xce\xb1");
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(input),
                 "h\xc3\xa9llo\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1"
                 "\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1\xce\xb1"
                 "\xce\xb1\xce\xb1\xce\xb1\xce\xb1") == 0);

    /* layout assertion: sane tree passes */
    CHECK(sp_ui_check_layout(ui));
    /* a fixed-width child in a narrower row overflows and is reported */
    SpNode *row = sp_row_create(sp_ui_root(ui));
    sp_node_set_width(row, sp_px(50));
    SpNode *big = sp_box_create(row);
    sp_node_set_size(big, sp_px(100), sp_px(10));
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(!sp_ui_check_layout(ui));
    /* scroll containers are exempt: their children intentionally overflow */
    SpNode *scroll = sp_scroll_create(sp_ui_root(ui));
    sp_node_set_size(scroll, sp_px(50), sp_px(50));
    SpNode *inner = sp_box_create(scroll);
    sp_node_set_size(inner, sp_px(120), sp_px(10));
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(!sp_ui_check_layout(ui)); /* the big box is still there */
    sp_node_destroy(row);
    sp_ui_frame(ui, 300, 300, 0);
    CHECK(sp_ui_check_layout(ui)); /* scroll child no longer fails the check */
    /* dump runs and does not crash */
    sp_ui_dump_layout(ui);
    sp_ui_destroy(ui);
}

static void test_theme_from_system(void) {
    /* Whatever the OS reports (or fails to report), the answer must be
     * one of the built-in themes, and consistent with the boolean form. */
    SpTheme sys = sp_theme_from_system();
    SpTheme dark = sp_theme_dark();
    SpTheme light = sp_theme_light();
    bool is_dark = memcmp(&sys, &dark, sizeof(SpTheme)) == 0;
    bool is_light = memcmp(&sys, &light, sizeof(SpTheme)) == 0;
    CHECK(is_dark || is_light);
    CHECK(sp_system_prefers_dark() == is_dark);
}

static void test_utf8_text_input(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    SpNode *ti = sp_text_input_create(root, "");
    sp_node_set_size(ti, sp_px(200), sp_px(36));
    sp_node_set_margin_all(ti, 10);
    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(ti);
    click_at(ui, r.x + 20, r.y + 10);
    push_text(ui, "caf\xC3\xA9 \xE2\x86\x92");
    sp_ui_frame(ui, 400, 300, 0);
    const char *s = sp_text_input_get_text(ti);
    CHECK(strcmp(s, "caf\xC3\xA9 \xE2\x86\x92") == 0);
    size_t len = strlen(s);
    push_key(ui, SP_KEY_BACKSPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "caf\xC3\xA9 ") == 0);
    /* Delete the trailing space, then the é (both UTF-8 bytes) */
    push_key(ui, SP_KEY_BACKSPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "caf\xC3\xA9") == 0);
    push_key(ui, SP_KEY_BACKSPACE, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(strcmp(sp_text_input_get_text(ti), "caf") == 0);
    (void)len;
    sp_ui_destroy(ui);
}

typedef struct QueueMoveCtx {
    SpUi *ui;
    float x, y;
} QueueMoveCtx;

static void on_pressed_queue_move(const SpSignal *s, void *ud) {
    (void)s;
    QueueMoveCtx *q = (QueueMoveCtx *)ud;
    push_move(q->ui, q->x, q->y);
}

static void test_event_queued_in_handler_waits(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *btn = sp_button_create(sp_ui_root(ui), "Q");
    sp_node_set_size(btn, sp_px(100), sp_px(36));
    sp_node_set_margin_all(btn, 20);
    QueueMoveCtx q = { ui, 390.0f, 290.0f };
    sp_signal_connect(btn, SP_SIGNAL_CLICKED, on_pressed_queue_move, &q, NULL);
    sp_ui_frame(ui, 400, 300, 0);
    SpRect r = sp_node_get_rect(btn);
    click_at(ui, r.x + 5, r.y + 5);
    CHECK(sp_node_is_hovered(btn)); /* queued move waits for the next frame */
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_get_hovered(ui) == NULL);
    sp_ui_destroy(ui);
}

static void test_idle_ui_wakes_for_queued_event(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *btn = sp_button_create(sp_ui_root(ui), "Queue event");
    QueueMoveCtx q = { ui, 5.0f, 5.0f };
    sp_signal_connect(btn, SP_SIGNAL_PRESSED, on_pressed_queue_move, &q, NULL);
    sp_node_grab_focus(btn);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(sp_node_get_hovered(ui) == NULL);
    CHECK(sp_ui_next_timeout_ms(ui) == 0);

    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_node_get_hovered(ui) == btn);
    sp_ui_destroy(ui);
}

static void test_get_frame(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *lbl = sp_label_create(sp_ui_root(ui), "Frame");
    (void)lbl;
    sp_ui_frame(ui, 320, 200, 0);
    SpFrame f = sp_ui_get_frame(ui, 2.0f);
    CHECK(f.draw_list == sp_ui_draw_list(ui));
    CHECK(f.atlas == sp_ui_atlas(ui));
    CHECK_NEAR(f.width, 320.0f, 1e-6);
    CHECK_NEAR(f.height, 200.0f, 1e-6);
    CHECK_NEAR(f.scale, 2.0f, 1e-6);
    CHECK(f.clear_color.a == sp_ui_theme(ui)->bg.a);
    CHECK_NEAR(f.clear_color.r, sp_ui_theme(ui)->bg.r, 1e-6);
    SpFrame f0 = sp_ui_get_frame(ui, 0.0f);
    CHECK_NEAR(f0.scale, 1.0f, 1e-6);
    SpFrame fn = sp_ui_get_frame(NULL, 1.0f);
    CHECK(fn.draw_list == NULL);
    sp_ui_destroy(ui);
}

static uint32_t atlas_coverage(const SpAtlas *a) {
    uint32_t n = 0;
    size_t total = (size_t)a->width * a->height;
    for (size_t i = 0; i < total; i++)
        if (a->pixels[i]) n++;
    return n;
}

static void test_pixel_scale_text(void) {
    SpUi *ui = sp_ui_create(NULL);
    sp_label_create(sp_ui_root(ui), "HH");
    sp_ui_frame(ui, 240, 80, 0);

    const SpAtlas *atlas = sp_ui_atlas(ui);
    uint64_t gen1 = atlas->generation;
    uint32_t cov1 = atlas_coverage(atlas);
    CHECK(cov1 > 0);
    const SpDrawList *dl = sp_ui_draw_list(ui);
    CHECK(dl->text_vertex_count >= 8);
    float tw1 = fabsf(dl->text_vertices[1].x - dl->text_vertices[0].x);
    float th1 = fabsf(dl->text_vertices[3].y - dl->text_vertices[0].y);
    CHECK(tw1 > 2.0f && th1 > 4.0f);

    /* 2x: glyphs rasterize at device resolution (atlas ~4x pixels) while
     * logical text size/positions stay on the same layout grid. */
    sp_ui_set_pixel_scale(ui, 2.0f);
    sp_ui_frame(ui, 240, 80, 0);
    atlas = sp_ui_atlas(ui);
    CHECK(atlas->generation > gen1);
    uint32_t cov2 = atlas_coverage(atlas);
    CHECK(cov2 > cov1 * 2);
    dl = sp_ui_draw_list(ui);
    CHECK(dl->text_vertex_count >= 8);
    float tw2 = fabsf(dl->text_vertices[1].x - dl->text_vertices[0].x);
    float th2 = fabsf(dl->text_vertices[3].y - dl->text_vertices[0].y);
    CHECK(fabsf(tw2 - tw1) <= 1.5f);
    CHECK(fabsf(th2 - th1) <= 1.5f);
    for (uint32_t i = 0; i < dl->text_vertex_count; i++) {
        CHECK_NEAR(dl->text_vertices[i].x * 2.0f, roundf(dl->text_vertices[i].x * 2.0f), 1e-3);
        CHECK_NEAR(dl->text_vertices[i].y * 2.0f, roundf(dl->text_vertices[i].y * 2.0f), 1e-3);
    }

    /* Back to 1x: the 2x cache is cleared and re-rasterized identically. */
    sp_ui_set_pixel_scale(ui, 1.0f);
    sp_ui_frame(ui, 240, 80, 0);
    CHECK(atlas_coverage(sp_ui_atlas(ui)) == cov1);
    sp_ui_set_pixel_scale(NULL, 2.0f);
    sp_ui_set_pixel_scale(ui, 0.0f); /* invalid -> 1.0 (no-op here) */
    sp_ui_frame(ui, 240, 80, 0);
    CHECK(atlas_coverage(sp_ui_atlas(ui)) == cov1);
    sp_ui_destroy(ui);
}

static void test_on_demand_redraw(void) {
    SpUi *ui = sp_ui_create(NULL);
    SpNode *root = sp_ui_root(ui);
    CHECK(sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);
    CHECK(!sp_ui_needs_redraw(NULL));
    CHECK(sp_ui_next_timeout_ms(NULL) == -1);
    sp_ui_request_redraw(NULL);

    SpNode *box = sp_box_create(root);
    SpNode *label = sp_label_create(box, "Idle");
    SpNode *btn = sp_button_create(box, "Button");
    SpNode *check = sp_checkbox_create(box, "Check");
    SpNode *slider = sp_slider_create(box, 0.0, 10.0, 2.0);
    SpNode *progress = sp_progress_create(box, 0.25);
    SpNode *picker = sp_color_picker_create(box, SP_COLOR_PICKER_SQUARE,
                                            sp_color_rgb(10, 20, 30));
    SpNode *input = sp_text_input_create(box, "Placeholder");
    SpNode *search = sp_search_bar_create(box, "Search");
    SpNode *scroll = sp_scroll_create(box);
    SpNode *radio_group = sp_radio_group_create(box);
    SpNode *radio_a = sp_radio_create(radio_group, "A");
    SpNode *radio_b = sp_radio_create(radio_group, "B");
    SpNode *sw = sp_switch_create(box);

    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    sp_ui_set_pixel_scale(ui, 1.0f); /* unchanged: no request */
    CHECK(!sp_ui_needs_redraw(ui));

#define EXPECT_REDRAW(stmt) do { \
        stmt; \
        CHECK(sp_ui_needs_redraw(ui)); \
        CHECK(sp_ui_next_timeout_ms(ui) == 0); \
        sp_ui_frame(ui, 400, 300, 0); \
        CHECK(!sp_ui_needs_redraw(ui)); \
        CHECK(sp_ui_next_timeout_ms(ui) == -1); \
    } while (0)

    EXPECT_REDRAW(sp_ui_request_redraw(ui));
    EXPECT_REDRAW(sp_label_set_color(label, sp_color_rgb(200, 100, 50)));
    EXPECT_REDRAW(sp_label_clear_color(label));
    EXPECT_REDRAW(sp_label_set_align(label, SP_TEXT_CENTER));
    EXPECT_REDRAW(sp_label_set_font(label, sp_ui_theme(ui)->font_bold));
    EXPECT_REDRAW(sp_label_set_wrap(label, true));
    EXPECT_REDRAW(sp_label_set_text(label, "Changed"));
    EXPECT_REDRAW(sp_node_set_visible(label, false));
    EXPECT_REDRAW(sp_node_set_visible(label, true));
    EXPECT_REDRAW(sp_node_set_enabled(btn, false));
    EXPECT_REDRAW(sp_node_set_enabled(btn, true));
    EXPECT_REDRAW(sp_node_set_margin(btn, 1.0f, 2.0f, 3.0f, 4.0f));
    EXPECT_REDRAW(sp_node_set_clip(box, true));
    EXPECT_REDRAW(sp_node_set_background(box, sp_color_rgb(12, 34, 56)));
    EXPECT_REDRAW(sp_node_set_radius(box, 4.0f));
    EXPECT_REDRAW(sp_node_clear_background(box));
    EXPECT_REDRAW(sp_node_set_paint(box, NULL, NULL));
    EXPECT_REDRAW(sp_button_set_variant(btn, SP_BUTTON_PRIMARY));
    EXPECT_REDRAW(sp_button_set_active_no_signal(btn, true));
    EXPECT_REDRAW(sp_checkbox_set_checked_no_signal(check, true));
    EXPECT_REDRAW(sp_checkbox_set_checked_no_signal(check, false));
    EXPECT_REDRAW(sp_slider_set_value_no_signal(slider, 5.0));
    EXPECT_REDRAW(sp_slider_set_step(slider, 1.0));
    EXPECT_REDRAW(sp_slider_set_range(slider, 0.0, 20.0));
    EXPECT_REDRAW(sp_progress_set_value(progress, 0.75));
    EXPECT_REDRAW(sp_text_input_set_text_no_signal(input, "abc"));
    EXPECT_REDRAW(sp_text_input_set_text(input, "abcd"));
    EXPECT_REDRAW(sp_text_input_set_placeholder(input, "New placeholder"));
    EXPECT_REDRAW(sp_text_input_set_max_length(input, 32));
    EXPECT_REDRAW(sp_search_bar_set_clearable(search, false));
    EXPECT_REDRAW(sp_search_bar_set_clearable(search, true));
    EXPECT_REDRAW(sp_search_bar_set_placeholder(search, "Find"));
    EXPECT_REDRAW(sp_search_bar_set_text_no_signal(search, "hello"));
    EXPECT_REDRAW(sp_search_bar_set_text(search, "hello2"));
    EXPECT_REDRAW(sp_scroll_set_offset(scroll, 5.0f, 10.0f));
    EXPECT_REDRAW(sp_scroll_set_offset_immediate(scroll, 0.0f, 0.0f));
    EXPECT_REDRAW(sp_radio_set_selected_no_signal(radio_a, true));
    EXPECT_REDRAW(sp_radio_set_selected(radio_b, true));
    EXPECT_REDRAW(sp_radio_group_clear_selection(radio_group));
    EXPECT_REDRAW(sp_radio_set_selected(radio_a, true));
    EXPECT_REDRAW(sp_radio_set_selected_no_signal(radio_a, false));
    EXPECT_REDRAW(sp_color_picker_set_shape(picker, SP_COLOR_PICKER_CIRCLE));
    EXPECT_REDRAW(sp_color_picker_set_color_no_signal(picker, sp_color_rgb(50, 60, 70)));
    EXPECT_REDRAW(sp_color_picker_set_color(picker, sp_color_rgb(80, 90, 100)));
    SpTheme light = sp_theme_light();
    EXPECT_REDRAW(sp_ui_set_theme(ui, &light));
    EXPECT_REDRAW(sp_ui_set_pixel_scale(ui, 2.0f));
    EXPECT_REDRAW(sp_ui_set_pixel_scale(ui, 1.0f));
#undef EXPECT_REDRAW

    /* Switch changes animate the knob for a few frames, then go idle. */
    sp_switch_set_checked_no_signal(sw, true);
    CHECK(sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);
    for (int i = 0; i < 100; i++) {
        sp_ui_frame(ui, 400, 300, 0.05f);
        if (!sp_ui_is_animating(ui)) break;
    }
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_is_animating(ui));
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    sp_switch_set_checked(sw, false);
    CHECK(sp_ui_needs_redraw(ui));
    for (int i = 0; i < 100; i++) {
        sp_ui_frame(ui, 400, 300, 0.05f);
        if (!sp_ui_is_animating(ui)) break;
    }
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    /* Node creation and destruction also schedule a frame. */
    SpNode *late = sp_node_create(box);
    CHECK(late && sp_ui_needs_redraw(ui));
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    sp_node_destroy(late);
    CHECK(sp_ui_needs_redraw(ui));
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    /* Queued input requests a frame and is consumed by it. */
    push_move(ui, 390.0f, 290.0f);
    CHECK(sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);

    /* State changes processed during a frame are painted by that frame and
     * do not leave the UI permanently dirty. */
    sp_button_set_active_no_signal(btn, false);
    sp_button_set_toggle_mode(btn, true);
    sp_node_grab_focus(btn);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    push_key(ui, SP_KEY_ENTER, 0);
    sp_ui_frame(ui, 400, 300, 0);
    CHECK(sp_button_is_active(btn));
    CHECK(!sp_ui_needs_redraw(ui));
    CHECK(sp_ui_next_timeout_ms(ui) == -1);
    sp_ui_destroy(ui);
}

int main(void) {
    printf("Spruce core tests\n");
    RUN(test_colors);
    RUN(test_tree_basics);
    RUN(test_immediate_destroy_signal);
    RUN(test_root_cannot_be_destroyed);
    RUN(test_signal_basics);
    RUN(test_signal_custom_and_connect_in_handler);
    RUN(test_destroy_emitter_in_handler_outside_frame);
    RUN(test_signal_payloads_public_emit);
    RUN(test_layout_column_padding_gap);
    RUN(test_layout_grow_percent_minmax);
    RUN(test_layout_grid);
    RUN(test_layout_basis);
    RUN(test_layout_align_justify);
    RUN(test_layout_margin_and_padding);
    RUN(test_layout_widget_sizes);
    RUN(test_layout_wrap_label);
    RUN(test_fonts);
    RUN(test_button_click_and_hover);
    RUN(test_button_keyboard_and_focus_tab);
    RUN(test_shortcut_hook);
    RUN(test_focus_on_click);
    RUN(test_numpad_keys);
    RUN(test_button_variants_toggle_and_setters);
    RUN(test_color_roles_and_danger_button);
    RUN(test_checkbox);
    RUN(test_radio_buttons);
    RUN(test_switch);
    RUN(test_slider);
    RUN(test_progress);
    RUN(test_text_input_editing);
    RUN(test_text_input_caret_timeout_and_scroll);
    RUN(test_search_bar);
    RUN(test_color_picker);
    RUN(test_spinner);
    RUN(test_scroll);
    RUN(test_clipping_and_hit_test);
    RUN(test_visibility_disabled_and_clicks);
    RUN(test_animations_and_time);
    RUN(test_paint_and_draw_list);
    RUN(test_clip_and_pop_balance);
    RUN(test_deferred_destroy_during_frame);
    RUN(test_deferred_destroy_ancestor);
    RUN(test_programmatic_focus_callback_destroys_target);
    RUN(test_programmatic_radio_callback_destroys_target);
    RUN(test_theme_and_fonts_swap);
    RUN(test_font_display_and_empty_label);
    RUN(test_font_size_override);
    RUN(test_header_bar);
    RUN(test_theme_from_system);
    RUN(test_testing_helpers);
    RUN(test_utf8_text_input);
    RUN(test_event_queued_in_handler_waits);
    RUN(test_idle_ui_wakes_for_queued_event);
    RUN(test_get_frame);
    RUN(test_pixel_scale_text);
    RUN(test_on_demand_redraw);
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
