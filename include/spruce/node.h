/* Spruce - retained node tree and generic node API */
#ifndef SPRUCE_NODE_H
#define SPRUCE_NODE_H

#include "spruce/types.h"
#include "spruce/event.h"
#include "spruce/signal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpUi SpUi;
typedef struct SpPainter SpPainter;
typedef struct SpFont SpFont;

typedef enum SpNodeType {
    SP_NODE_BOX = 0,     /* generic container / panel */
    SP_NODE_LABEL,       /* text */
    SP_NODE_BUTTON,      /* clickable container with an internal label */
    SP_NODE_CHECKBOX,    /* check box with an internal label */
    SP_NODE_SLIDER,      /* value slider */
    SP_NODE_TEXT_INPUT,  /* single-line editable text field */
    SP_NODE_PROGRESS,    /* non-interactive progress bar (value 0..1) */
    SP_NODE_SCROLL,      /* clipping scroll container */
    SP_NODE_RADIO_GROUP, /* container for mutually exclusive radio buttons */
    SP_NODE_RADIO,       /* radio button with an internal label */
    SP_NODE_SEARCH_BAR,  /* search field with icon and clear button */
    SP_NODE_COLOR_PICKER,/* square or circular color picker */
    SP_NODE_SWITCH,      /* animated on/off toggle switch */
    SP_NODE_SPINNER,     /* animated loading spinner */
    SP_NODE_GRID,        /* equal-track grid: children flow into cells */
    SP_NODE_HEADER       /* window header bar: drags the window and hosts the
                            app's own chrome; its presence suppresses the
                            default header (see sp_header_create) */
} SpNodeType;

typedef enum SpDirection {
    SP_DIR_COLUMN = 0,   /* children stacked top to bottom (default) */
    SP_DIR_ROW           /* children placed left to right */
} SpDirection;

typedef enum SpAlign {
    SP_ALIGN_START = 0,
    SP_ALIGN_CENTER,
    SP_ALIGN_END,
    SP_ALIGN_STRETCH     /* cross axis: fill the container */
} SpAlign;

typedef enum SpJustify {
    SP_JUSTIFY_START = 0,
    SP_JUSTIFY_CENTER,
    SP_JUSTIFY_END,
    SP_JUSTIFY_SPACE_BETWEEN
} SpJustify;

typedef enum SpMouseFilter {
    SP_MOUSE_PASS = 0,   /* not hit-testable itself, children still are */
    SP_MOUSE_STOP,       /* hit-testable; receives pointer signals */
    SP_MOUSE_IGNORE      /* not hit-testable; children still are */
} SpMouseFilter;

typedef enum SpCursor {
    SP_CURSOR_DEFAULT = 0,
    SP_CURSOR_POINTER,
    SP_CURSOR_TEXT,
    SP_CURSOR_CROSSHAIR
} SpCursor;

/* Custom paint callback, invoked after the node's own background and before
 * its children are painted. Use the sp_painter_* API to emit geometry. */
typedef void (*SpPaintFn)(SpNode *node, SpPainter *painter, void *userdata);

/* ---- Tree ---------------------------------------------------------------- */
/* Create a generic container node as a child of `parent`. */
SP_API SpNode *sp_node_create(SpNode *parent);
/* Destroy a node and its subtree. In a frame or a programmatic focus or
 * radio selection change, destruction is deferred until that operation ends. */
SP_API void sp_node_destroy(SpNode *node);

SP_API SpNode *sp_node_get_parent(const SpNode *node);
SP_API SpUi *sp_node_get_ui(const SpNode *node);
SP_API SpNodeType sp_node_get_type(const SpNode *node);
SP_API uint32_t sp_node_get_child_count(const SpNode *node);
SP_API SpNode *sp_node_get_child(const SpNode *node, uint32_t index);

SP_API void sp_node_set_name(SpNode *node, const char *name);
SP_API const char *sp_node_get_name(const SpNode *node);
SP_API void sp_node_set_userdata(SpNode *node, void *userdata);
SP_API void *sp_node_get_userdata(const SpNode *node);

/* ---- Visibility / input flags ------------------------------------------- */
SP_API void sp_node_set_visible(SpNode *node, bool visible);
SP_API bool sp_node_is_visible(const SpNode *node);
/* Disabling a node disables its whole subtree for input. */
SP_API void sp_node_set_enabled(SpNode *node, bool enabled);
SP_API bool sp_node_is_enabled(const SpNode *node); /* effective */
SP_API void sp_node_set_mouse_filter(SpNode *node, SpMouseFilter filter);
SP_API SpMouseFilter sp_node_get_mouse_filter(const SpNode *node);
SP_API void sp_node_set_focusable(SpNode *node, bool focusable);
SP_API bool sp_node_is_focusable(const SpNode *node);
/* Whether clicking the node with the pointer moves keyboard focus to it
 * (standard desktop behavior lets buttons be Tab-reachable without stealing
 * focus from a text field when clicked). Default: true. */
SP_API void sp_node_set_focus_on_click(SpNode *node, bool focus_on_click);
SP_API bool sp_node_get_focus_on_click(const SpNode *node);
SP_API void sp_node_set_cursor(SpNode *node, SpCursor cursor);
SP_API SpCursor sp_node_get_cursor(const SpNode *node);
SP_API void sp_node_set_paint(SpNode *node, SpPaintFn fn, void *userdata);

/* ---- State queries ------------------------------------------------------- */
SP_API SpRect sp_node_get_rect(const SpNode *node); /* absolute logical rect */
SP_API SpVec2 sp_node_get_size(const SpNode *node);
SP_API bool sp_node_is_hovered(const SpNode *node);
SP_API bool sp_node_is_active(const SpNode *node); /* mouse pressed on it */
SP_API bool sp_node_has_focus(const SpNode *node);
SP_API SpNode *sp_node_get_focus(const SpUi *ui);
SP_API SpNode *sp_node_get_hovered(const SpUi *ui);
SP_API void sp_node_grab_focus(SpNode *node);       /* NULL releases focus */
SP_API void sp_node_release_focus(SpNode *node);

/* ---- Layout -------------------------------------------------------------- */
SP_API void sp_node_set_direction(SpNode *node, SpDirection dir);
SP_API void sp_node_set_align(SpNode *node, SpAlign align);       /* items */
SP_API void sp_node_set_justify(SpNode *node, SpJustify justify);
SP_API void sp_node_set_gap(SpNode *node, float gap);
SP_API void sp_node_set_padding(SpNode *node, float left, float top, float right, float bottom);
SP_API void sp_node_set_padding_all(SpNode *node, float padding);
SP_API void sp_node_set_margin(SpNode *node, float left, float top, float right, float bottom);
SP_API void sp_node_set_margin_all(SpNode *node, float margin);
SP_API void sp_node_set_size(SpNode *node, SpDim width, SpDim height);
SP_API void sp_node_set_width(SpNode *node, SpDim width);
SP_API void sp_node_set_height(SpNode *node, SpDim height);
SP_API void sp_node_set_min_size(SpNode *node, float min_w, float min_h);
SP_API void sp_node_set_max_size(SpNode *node, float max_w, float max_h);
SP_API void sp_node_set_grow(SpNode *node, float grow);
/* CSS-style flex-basis: the main-axis size a node contributes to its parent
 * row/column before grow distributes leftover space (AUTO = unset, i.e. the
 * resolved width/height/preferred size is used). sp_node_set_basis(node,
 * sp_px(0)) plus grow 1.0 gives every node an equal share of the free space,
 * regardless of its content width (equal keypad columns, form columns ...). */
SP_API void sp_node_set_basis(SpNode *node, SpDim basis);
SP_API SpDim sp_node_get_basis(const SpNode *node);
/* Number of grid columns a node occupies when its parent is an SpNodeGrid
 * (sp_grid_create); 1 = single cell. Clamped to the grid's column count. */
SP_API void sp_node_set_grid_span(SpNode *node, uint32_t span);
SP_API uint32_t sp_node_get_grid_span(const SpNode *node);
SP_API void sp_node_set_clip(SpNode *node, bool clip);

/* ---- Visual style overrides (unset fields fall back to the widget theme) - */
SP_API void sp_node_set_background(SpNode *node, SpColor color);
SP_API void sp_node_set_background_gradient(SpNode *node, SpColor top, SpColor bottom);
SP_API void sp_node_clear_background(SpNode *node);
SP_API void sp_node_set_border(SpNode *node, SpColor color, float width);
SP_API void sp_node_clear_border(SpNode *node);
SP_API void sp_node_set_radius(SpNode *node, float radius);
SP_API void sp_node_set_shadow(SpNode *node, SpColor color, float blur,
                               float offset_x, float offset_y);
SP_API void sp_node_clear_shadow(SpNode *node);

/* ---- Text sizing ---------------------------------------------------------- */
/* Text size in logical pixels used by this node and — like CSS font-size —
 * inherited by descendants until one sets its own size. Applies to every
 * text the node draws (labels, button text, input text and placeholders...);
 * glyphs are rasterized on demand from the resolved font's typeface data
 * (sp_font_derive), so any size works without pre-loading more fonts.
 * `pixel_size <= 0` clears the override and falls back to the theme font
 * slot's own size. */
SP_API void sp_node_set_font_size(SpNode *node, float pixel_size);
/* This node's own override; 0 when unset (the effective size may still come
 * from the nearest ancestor that set one). */
SP_API float sp_node_get_font_size(const SpNode *node);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_NODE_H */
