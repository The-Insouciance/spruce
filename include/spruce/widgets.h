/* Spruce - built-in widgets. Every widget is a node; connect to its signals
 * with sp_signal_connect() to react to user interaction. */
#ifndef SPRUCE_WIDGETS_H
#define SPRUCE_WIDGETS_H

#include "spruce/node.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpFont SpFont;

typedef enum SpButtonVariant {
    SP_BUTTON_DEFAULT = 0, /* neutral surface */
    SP_BUTTON_PRIMARY,     /* accent-colored call to action */
    SP_BUTTON_GHOST        /* text-only, transparent until hovered */
} SpButtonVariant;

typedef enum SpTextAlign {
    SP_TEXT_LEFT = 0,
    SP_TEXT_CENTER,
    SP_TEXT_RIGHT
} SpTextAlign;

/* ---- Containers ---------------------------------------------------------- */
SP_API SpNode *sp_box_create(SpNode *parent);
SP_API SpNode *sp_row_create(SpNode *parent);     /* direction = ROW */
SP_API SpNode *sp_column_create(SpNode *parent);  /* direction = COLUMN */
/* Themed surface panel: background, border, radius, shadow and padding. */
SP_API SpNode *sp_panel_create(SpNode *parent);

/* ---- Label --------------------------------------------------------------- */
SP_API SpNode *sp_label_create(SpNode *parent, const char *text);
SP_API void sp_label_set_text(SpNode *label, const char *text);
SP_API const char *sp_label_get_text(const SpNode *label);
SP_API void sp_label_set_color(SpNode *label, SpColor color);
SP_API void sp_label_clear_color(SpNode *label); /* back to theme text color */
SP_API void sp_label_set_font(SpNode *label, SpFont *font); /* NULL = theme body */
SP_API void sp_label_set_align(SpNode *label, SpTextAlign align);
SP_API void sp_label_set_wrap(SpNode *label, bool wrap);

/* ---- Button -------------------------------------------------------------- */
/* Signals: "pressed", "toggled" (toggle mode, bool), plus base signals. */
SP_API SpNode *sp_button_create(SpNode *parent, const char *text);
SP_API void sp_button_set_text(SpNode *button, const char *text);
SP_API const char *sp_button_get_text(const SpNode *button);
SP_API void sp_button_set_variant(SpNode *button, SpButtonVariant variant);
SP_API void sp_button_set_toggle_mode(SpNode *button, bool toggle_mode);
SP_API bool sp_button_get_toggle_mode(const SpNode *button);
/* Active (toggled-on) state. Setting emits "toggled" if the state changes. */
SP_API void sp_button_set_active(SpNode *button, bool active);
SP_API void sp_button_set_active_no_signal(SpNode *button, bool active);
SP_API bool sp_button_is_active(const SpNode *button);

/* ---- Checkbox ------------------------------------------------------------ */
/* Signals: "toggled" (bool). */
SP_API SpNode *sp_checkbox_create(SpNode *parent, const char *text);
SP_API void sp_checkbox_set_text(SpNode *checkbox, const char *text);
SP_API const char *sp_checkbox_get_text(const SpNode *checkbox);
/* Setting emits "toggled" if the state changes. */
SP_API void sp_checkbox_set_checked(SpNode *checkbox, bool checked);
SP_API void sp_checkbox_set_checked_no_signal(SpNode *checkbox, bool checked);
SP_API bool sp_checkbox_is_checked(const SpNode *checkbox);

/* ---- Slider -------------------------------------------------------------- */
/* Signals: "value_changed" (double), "drag_started", "drag_ended". */
SP_API SpNode *sp_slider_create(SpNode *parent, double min, double max, double value);
SP_API void sp_slider_set_range(SpNode *slider, double min, double max);
SP_API void sp_slider_set_value(SpNode *slider, double value);   /* emits if changed */
SP_API void sp_slider_set_value_no_signal(SpNode *slider, double value);
SP_API double sp_slider_get_value(const SpNode *slider);
SP_API double sp_slider_get_min(const SpNode *slider);
SP_API double sp_slider_get_max(const SpNode *slider);
SP_API void sp_slider_set_step(SpNode *slider, double step);     /* 0 = continuous */
SP_API double sp_slider_get_step(const SpNode *slider);

/* ---- Progress bar -------------------------------------------------------- */
SP_API SpNode *sp_progress_create(SpNode *parent, double value); /* value 0..1 */
SP_API void sp_progress_set_value(SpNode *progress, double value);
SP_API double sp_progress_get_value(const SpNode *progress);

/* ---- Text input ---------------------------------------------------------- */
/* Signals: "text_changed" (const char*), "text_submitted" (const char*),
 * plus base focus signals. */
SP_API SpNode *sp_text_input_create(SpNode *parent, const char *placeholder);
/* Setting text emits "text_changed" if the text changes. */
SP_API void sp_text_input_set_text(SpNode *input, const char *text);
SP_API void sp_text_input_set_text_no_signal(SpNode *input, const char *text);
SP_API const char *sp_text_input_get_text(const SpNode *input);
SP_API void sp_text_input_set_placeholder(SpNode *input, const char *placeholder);
SP_API void sp_text_input_set_max_length(SpNode *input, uint32_t max_length); /* 0 = unlimited */

/* ---- Scroll container ---------------------------------------------------- */
/* Clips its children and scrolls them with the mouse wheel, trackpad or a
 * draggable scrollbar. Signals: "scrolled" (SpVec2 target offset). */
SP_API SpNode *sp_scroll_create(SpNode *parent);
SP_API void sp_scroll_set_offset(SpNode *scroll, float x, float y); /* animated */
SP_API void sp_scroll_set_offset_immediate(SpNode *scroll, float x, float y);
SP_API SpVec2 sp_scroll_get_offset(const SpNode *scroll);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_WIDGETS_H */
