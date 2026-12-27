/* Spruce - internal shared definitions (not installed) */
#ifndef SP_INTERNAL_H
#define SP_INTERNAL_H

#include "spruce/spruce.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <float.h>

#define SP_PI 3.14159265358979323846f
#define SP_INF 1.0e30f
#define SP_MAX_CLIP 64
#define SP_ATLAS_W 1024
#define SP_ATLAS_H 1024
#define SP_SCROLL_STEP 56.0f
#define SP_CARET_PERIOD 1.0
#define SP_CARET_VISIBLE 0.6
#define SP_SPINNER_PERIOD 1.1
#define SP_SPINNER_TAIL_START (225.0f / 360.0f)
#define SP_CHECKBOX_BOX 18.0f
#define SP_CHECKBOX_GAP 8.0f
#define SP_RADIO_SIZE 18.0f
#define SP_RADIO_GAP 8.0f

#define SP_ERROR(...) do { fprintf(stderr, "[spruce] "); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)

static inline float sp__min(float a, float b) { return a < b ? a : b; }
static inline float sp__max(float a, float b) { return a > b ? a : b; }
static inline float sp__clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ------------------------------------------------------------------------- */
/* Style overrides                                                           */
/* ------------------------------------------------------------------------- */
enum {
    SP_STYLE_BG          = 1u << 0,
    SP_STYLE_BG_GRADIENT = 1u << 1,
    SP_STYLE_BORDER      = 1u << 2,
    SP_STYLE_RADIUS      = 1u << 3,
    SP_STYLE_SHADOW      = 1u << 4
};

typedef struct SpStyleProps {
    uint32_t flags;
    SpColor bg_top, bg_bottom;
    SpColor border_color;
    float border_width;
    float radius;
    SpColor shadow_color;
    float shadow_blur, shadow_dx, shadow_dy;
} SpStyleProps;

typedef struct SpLayoutProps {
    SpDim width, height;
    SpDim basis;     /* flex-basis for the parent's main axis (AUTO = unset) */
    float min_w, min_h, max_w, max_h;
    float grow;
    uint32_t grid_span; /* columns occupied inside an SP_NODE_GRID parent */
    float pad[4];    /* left, top, right, bottom */
    float margin[4]; /* left, top, right, bottom */
    float gap;
    SpDirection direction;
    SpAlign align;
    SpJustify justify;
    bool clip;
} SpLayoutProps;

/* ------------------------------------------------------------------------- */
/* Signals                                                                   */
/* ------------------------------------------------------------------------- */
typedef struct SpConnSlot {
    uint32_t id;
    char *name;
    SpSignalFn fn;
    void *userdata;
    bool dead;
} SpConnSlot;

typedef struct SpSignalHub {
    SpConnSlot *slots;
    uint32_t count, cap;
    uint32_t next_id;
    char **defined;
    uint32_t defined_count, defined_cap;
    uint32_t emit_depth;
    uint32_t refs;       /* >0 while a handler is running or queued */
    bool owner_alive;    /* false while/after the owning node is destroyed */
} SpSignalHub;

typedef struct SpHubEntry {
    uint64_t uid;
    SpSignalHub *hub;
} SpHubEntry;

/* ------------------------------------------------------------------------- */
/* Fonts (defined in font.c)                                                 */
/* ------------------------------------------------------------------------- */
struct SpFont;

/* Window operations the header bar needs, installed by the active platform
 * backend when sp_ui_set_window() is called (defined per backend; headless
 * builds leave ui->win_ops NULL so window actions no-op). */
typedef struct SpWindowOps {
    void (*begin_move)(SpWindow *win);
    bool (*is_maximized)(const SpWindow *win);
    void (*set_maximized)(SpWindow *win, bool maximized);
    void (*request_close)(SpWindow *win);
    void (*iconify)(SpWindow *win);
    const char *(*get_title)(const SpWindow *win);
} SpWindowOps;

/* Header-bar interaction state (double-click detection / drag threshold). */
typedef struct SpHeaderData {
    double last_press_time; /* ui->time of the previous press; <0 = consumed */
    float last_press_x, last_press_y;
} SpHeaderData;

/* ------------------------------------------------------------------------- */
/* Node                                                                      */
/* ------------------------------------------------------------------------- */
enum {
    SP_FLAG_DEAD  = 1u << 0,
    SP_FLAG_PANEL = 1u << 1  /* BOX node styled as a themed panel */
};

struct SpNode {
    SpNodeType type;
    SpUi *ui;
    SpNode *parent;
    SpNode **children;
    uint32_t child_count, child_cap;
    uint64_t uid;
    char *name;
    void *userdata;

    bool visible;
    bool enabled;
    bool mouse_filter_set;
    SpMouseFilter mouse_filter;
    bool focusable;
    bool focusable_set;
    bool focus_on_click;
    SpCursor cursor;
    SpPaintFn paint_fn;
    void *paint_ud;

    /* text size override in logical px (sp_node_set_font_size); 0 = unset.
     * Inherited by descendants until overridden; >0 resizes the font text is
     * drawn with (sp__node_font). */
    float font_size;

    SpLayoutProps layout;
    SpStyleProps style;

    /* computed layout */
    SpRect rect;          /* absolute border box */
    float pref_w, pref_h; /* border-box preferred size from last measure */
    bool laid_out;

    /* interaction state */
    bool hovered;
    bool active;
    bool focused;
    float hover_t, press_t; /* animated 0..1 */
    uint32_t flags;
    SpSignalHub *signals;

    union {
        struct {
            char *text;
            SpColor color;
            bool color_set;
            SpColorRole color_role;
            SpFont *font;
            SpTextAlign align;
            bool wrap;
        } label;
        struct {
            SpNode *label;
            SpButtonVariant variant;
            bool toggle_mode;
            bool active_state;
        } button;
        struct {
            SpNode *label;
            bool checked;
        } checkbox;
        struct {
            double min, max, value, step;
            bool dragging;
        } slider;
        struct {
            double value;
        } progress;
        struct {
            char *text;
            size_t len, cap;
            char *placeholder;
            uint32_t max_length;
            size_t caret, anchor;
            float scroll_x;
            double caret_clock;
            bool dragging;
        } input;
        struct {
            SpNode *label;
            bool selected;
        } radio;
        struct {
            SpNode *input;
            bool clearable;
            bool clear_pressed;
        } search;
        struct {
            SpColorPickerShape shape;
            float hue, sat, val, alpha;
            SpColor color;
            int drag_region;
            bool dragging;
        } colorpicker;
        struct {
            bool checked;
            float toggle_t;
        } switch_;
        struct {
            float offset_x, offset_y;
            float target_x, target_y;
            float content_w, content_h;
            float view_w, view_h;
            bool dragging_y, dragging_x;
            float drag_start_offset, drag_start_pointer;
            float drag_start_offset_x, drag_start_pointer_x;
        } scroll;
        struct {
            uint32_t columns;   /* >= 1 */
            float col_gap, row_gap;
        } grid;
        struct SpHeaderData header;
    } data;
};

/* ------------------------------------------------------------------------- */
/* Painter & draw list                                                       */
/* ------------------------------------------------------------------------- */
struct SpPainter {
    SpUi *ui;
    SpDrawList *list;
    SpRect clip_stack[SP_MAX_CLIP];
    uint32_t clip_depth;
    SpRect clip;
};

/* ------------------------------------------------------------------------- */
/* UI context                                                                */
/* ------------------------------------------------------------------------- */
struct SpUi {
    SpNode *root;
    SpTheme theme;
    SpAtlas atlas;
    SpDrawList draw;
    SpPainter painter;
    SpFont *fonts;

    /* attached platform window (sp_ui_set_window): header bars drag /
     * maximize through it; NULL in headless use */
    SpWindow *window;
    const SpWindowOps *win_ops;
    /* title label of the default header (sp_ui_install_default_header);
     * follows sp_window_get_title() each frame. Checked with
     * sp__node_alive() before use. */
    SpNode *header_title;

    /* queued input events */
    SpEvent *events;
    uint32_t event_count, event_cap;

    /* observer for raw platform events (set via sp_ui_set_event_listener) */
    void (*event_listener)(const SpEvent *ev, void *ud);
    void *event_listener_ud;

    /* consumable shortcut hook (set via sp_ui_set_shortcut_hook); runs when
     * a queued event is processed, before focus dispatch */
    bool (*shortcut_fn)(const SpEvent *ev, void *ud);
    void *shortcut_ud;

    /* live input state */
    SpVec2 pointer;
    bool pointer_inside;
    uint32_t mouse_buttons;
    uint32_t mods;
    bool window_focused;

    /* interaction */
    SpNode *hovered;
    SpNode *captured;
    SpNode *focus;
    SpNode *pending_focus;
    bool has_pending_focus;
    bool focus_visible;

    /* deferred destroys */
    SpNode **zombies;
    uint32_t zombie_count, zombie_cap;
    bool defer_destruction;

    /* signal hub registry (uid -> hub) */
    SpHubEntry *hubs;
    uint32_t hub_count, hub_cap;

    bool in_frame;
    bool tree_dirty;
    bool needs_redraw;
    double time;
    float dt;      /* clamped dt used for animation smoothing */
    float raw_dt;  /* unclamped dt since last frame (caret blink timing) */
    float width, height;
    float pixel_scale; /* device pixels per logical unit (glyph rasterization) */
    SpRect screen;
    SpCursor cursor;

    bool animating;
    int next_timeout_ms;
    uint64_t next_uid;
};

/* ------------------------------------------------------------------------- */
/* Internal functions                                                        */
/* ------------------------------------------------------------------------- */

/* util.c */
char *sp__strdup(const char *s);
char *sp__strndup(const char *s, size_t n);
bool sp__str_eq(const char *a, const char *b);

/* draw.c */
void sp__draw_reset(SpDrawList *list);
void sp__draw_free(SpDrawList *list);
SpDrawCmd *sp__draw_cmd(SpDrawList *list, SpPipeline pipe, SpRect clip);
void sp__draw_add_text_quad(SpDrawList *list, SpRect clip, const SpTextVertex verts[4]);
void sp__painter_begin(SpPainter *p, SpUi *ui, SpDrawList *list, SpRect screen);
void sp__shape_quad(SpPainter *p, SpRect shape_rect, float pad, float radius,
                    float softness, SpColor top, SpColor bottom,
                    SpColor border_color, float border_width);
/* Gouraud-filled triangle (used for the color wheel fan). The shape SDF is
 * disabled internally; vertex colors are interpolated across the triangle. */
void sp__shape_triangle(SpPainter *p, SpVec2 a, SpColor ca, SpVec2 b, SpColor cb,
                        SpVec2 c, SpColor cc);
/* Circular arc band (kind = 1) covering `rect`; angles are radians measured
 * clockwise on screen from +x. `thickness` is the band width. */
void sp__shape_arc(SpPainter *p, SpRect rect, float start_angle, float sweep_angle,
                   float thickness, SpColor color);

/* signal.c */
uint32_t sp__signal_emit(SpNode *node, const char *name, SpSignalData data);
void sp__signal_node_destroy(SpNode *node);
SpSignalHub *sp__hub_find(SpUi *ui, uint64_t uid);
void sp__hub_register(SpUi *ui, uint64_t uid, SpSignalHub *hub);
void sp__hub_unregister(SpUi *ui, uint64_t uid);

/* node.c */
SpNode *sp__node_alloc(SpUi *ui, SpNodeType type, SpNode *parent);
void sp__node_unlink(SpNode *node);
bool sp__node_alive(const SpNode *node);
bool sp__node_effective_enabled(const SpNode *node);
void sp__node_destroy_tree(SpNode *node);
void sp__node_mark_dirty(SpUi *ui);
SpRect sp__node_content_rect(const SpNode *node);
float sp__node_inset_left(const SpNode *node);

/* layout.c */
void sp__layout_run(SpUi *ui, float width, float height);

/* paint.c */
void sp__paint_frame(SpUi *ui);

/* ui.c */
void sp__ui_set_focus(SpUi *ui, SpNode *node);       /* immediate, emits signals */
void sp__ui_request_focus(SpUi *ui, SpNode *node);   /* deferred to safe point */
void sp__ui_resolve_focus(SpUi *ui);
SpNode *sp__hit_test(SpUi *ui, float x, float y);

/* font.c */
float sp__font_ascent(const SpFont *font);
float sp__font_line_height(const SpFont *font);
float sp__font_baseline(const SpFont *font);
/* Widget font with the inherited font_size override applied (derive on fly). */
SpFont *sp__node_font(const SpNode *node);
float sp__text_width(const SpFont *font, const char *text, size_t len);
size_t sp__text_next_line(const SpFont *font, const char *text, size_t pos,
                          float max_width, size_t *len_out, float *width_out);
void sp__text_draw_line(SpPainter *p, const SpFont *font, float x, float line_top,
                        const char *text, size_t len, SpColor color);
float sp__text_draw(SpPainter *p, const SpFont *font, SpRect box, const char *text,
                    SpColor color, SpTextAlign align, bool wrap);
void sp__text_measure_block(const SpFont *font, const char *text, float max_width, bool wrap,
                            float *out_w, float *out_h);
size_t sp__utf8_prev(const char *s, size_t pos);
size_t sp__utf8_next(const char *s, size_t len, size_t pos);

/* atlas (font.c) */
void sp__atlas_init(SpAtlas *a);
void sp__atlas_free(SpAtlas *a);
void sp__atlas_reset(SpAtlas *a);
void sp__fonts_reset_glyphs(SpUi *ui);
void sp__fonts_destroy(SpUi *ui);

/* node.c */
void sp__process_zombies(SpUi *ui);
bool sp__begin_deferred_destroy(SpUi *ui);
void sp__end_deferred_destroy(SpUi *ui);
void sp__finalize_type_defaults(SpNode *node);

/* paint.c helpers */
void sp__paint_styled_rect(SpNode *n, SpPainter *p, SpRect r, float def_radius,
                           bool def_fill, SpColor fill_top, SpColor fill_bottom,
                           bool def_border, SpColor def_border_color, float def_border_w);
void sp__paint_focus_ring(SpNode *n, SpPainter *p, float radius);
void sp__paint_widget_bg(SpNode *node, SpPainter *p, SpUi *ui);
void sp__paint_widget_fg(SpNode *node, SpPainter *p, SpUi *ui);

/* widget paint hooks (implemented per widget file) */
void sp__label_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__button_paint_bg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__button_paint_fg(SpNode *n, SpPainter *p, SpUi *ui);
bool sp__button_label_color(const SpNode *button, const SpUi *ui, SpColor *out);
void sp__checkbox_paint_bg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__checkbox_paint_fg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__radio_paint_bg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__searchbar_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__colorpicker_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__switch_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__spinner_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__slider_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__textinput_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__progress_paint(SpNode *n, SpPainter *p, SpUi *ui);
void sp__scroll_paint_bg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__scroll_paint_fg(SpNode *n, SpPainter *p, SpUi *ui);
void sp__header_paint(SpNode *n, SpPainter *p, SpUi *ui);
float sp__header_height(const SpTheme *th);

/* widget interaction hooks (implemented per widget file) */
void sp__button_on_press(SpNode *n, SpUi *ui);
bool sp__button_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
bool sp__button_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);

void sp__header_on_press(SpNode *n, SpUi *ui, float px, float py);
void sp__header_on_drag(SpNode *n, SpUi *ui, float px, float py);

void sp__checkbox_on_press(SpNode *n, SpUi *ui);
bool sp__checkbox_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
bool sp__checkbox_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);

void sp__radio_on_press(SpNode *n, SpUi *ui);
bool sp__radio_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
bool sp__radio_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);

void sp__searchbar_on_press(SpNode *n, SpUi *ui, float px);
bool sp__searchbar_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);

void sp__colorpicker_on_press(SpNode *n, SpUi *ui, float px, float py);
void sp__colorpicker_on_drag(SpNode *n, SpUi *ui, float px, float py);
bool sp__colorpicker_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
bool sp__colorpicker_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);

void sp__switch_on_press(SpNode *n, SpUi *ui);
bool sp__switch_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
bool sp__switch_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);

void sp__slider_on_press(SpNode *n, SpUi *ui, float px);
bool sp__slider_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
void sp__slider_on_drag(SpNode *n, SpUi *ui, float px);
bool sp__slider_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);
void sp__slider_set_from_x(SpNode *n, SpUi *ui, float px, bool force);

void sp__textinput_on_press(SpNode *n, SpUi *ui, float px);
bool sp__textinput_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
void sp__textinput_on_drag(SpNode *n, SpUi *ui, float px, uint32_t mods);
bool sp__textinput_on_key(SpNode *n, SpUi *ui, SpKey key, uint32_t mods);
void sp__textinput_on_text(SpNode *n, SpUi *ui, const char *utf8);
void sp__textinput_update(SpNode *n, SpUi *ui, float dt);

void sp__scroll_on_press(SpNode *n, SpUi *ui, float px, float py);
bool sp__scroll_on_release(SpNode *n, SpUi *ui, bool inside, SpMouseButton button);
void sp__scroll_on_drag(SpNode *n, SpUi *ui, float py);
void sp__scroll_on_wheel(SpNode *n, SpUi *ui, float dx, float dy);
bool sp__scroll_hit_scrollbar(const SpNode *n, float x, float y);

#endif /* SP_INTERNAL_H */
