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
    SP_BUTTON_GHOST,       /* text-only, transparent until hovered */
    SP_BUTTON_DANGER       /* danger-colored destructive action (clear/delete) */
} SpButtonVariant;

typedef enum SpTextAlign {
    SP_TEXT_LEFT = 0,
    SP_TEXT_CENTER,
    SP_TEXT_RIGHT
} SpTextAlign;

typedef enum SpColorPickerShape {
    SP_COLOR_PICKER_SQUARE = 0, /* saturation/value square + hue bar */
    SP_COLOR_PICKER_CIRCLE      /* hue/saturation wheel + value bar */
} SpColorPickerShape;

/* ---- Containers ---------------------------------------------------------- */
SP_API SpNode *sp_box_create(SpNode *parent);
SP_API SpNode *sp_row_create(SpNode *parent);     /* direction = ROW */
SP_API SpNode *sp_column_create(SpNode *parent);  /* direction = COLUMN */
/* Themed surface panel: background, border, radius and padding. */
SP_API SpNode *sp_panel_create(SpNode *parent);

/* ---- Header bar ------------------------------------------------------------ */
/* A client-side window header (custom title bar): a themed bar sized by the
 * theme's `header_height` that spans its parent's width (override with
 * sp_node_set_width when nesting). Dragging it moves the window and
 * double-clicking toggles maximize (no-ops when no window is attached via
 * sp_ui_set_window()). Add your own content as children - a centered title
 * label, window buttons, tabs ... A SP_NODE_HEADER anywhere in the tree
 * suppresses the default header bar the app layer would otherwise install
 * (see SpAppDesc.header). */
SP_API SpNode *sp_header_create(SpNode *parent);

/* ---- Grid ----------------------------------------------------------------- */
/* Children flow left-to-right into `columns` equal-width tracks, wrapping to
 * the next row after the last column (spans wrap early when they do not fit).
 * Track widths are always equal: each column gets an equal share of the
 * grid's content width minus the column gaps. Row heights follow the tallest
 * child in the row; children with grow > 0 make their rows share leftover
 * vertical space, and the grid's justify field distributes what remains
 * (SP_JUSTIFY_START/CENTER/END/SPACE_BETWEEN). Children stretch to fill
 * their cell unless they carry an explicit width/height; align positions
 * them horizontally then (cross axis), justify vertically. Key pads, forms
 * and dashboards reduce to one container. */
SP_API SpNode *sp_grid_create(SpNode *parent, uint32_t columns);
SP_API void sp_grid_set_columns(SpNode *grid, uint32_t columns);
SP_API uint32_t sp_grid_get_columns(const SpNode *grid);
/* Separate gaps between tracks (sp_node_set_gap() is unused by grids). */
SP_API void sp_grid_set_gaps(SpNode *grid, float column_gap, float row_gap);
SP_API float sp_grid_get_column_gap(const SpNode *grid);
SP_API float sp_grid_get_row_gap(const SpNode *grid);

/* ---- Label --------------------------------------------------------------- */
SP_API SpNode *sp_label_create(SpNode *parent, const char *text);
SP_API void sp_label_set_text(SpNode *label, const char *text);
SP_API const char *sp_label_get_text(const SpNode *label);
SP_API void sp_label_set_color(SpNode *label, SpColor color);
SP_API void sp_label_clear_color(SpNode *label); /* back to theme text color */
/* Follow a theme color role instead of a copied color: the label re-resolves
 * the role at paint time, so theme switches apply automatically (no manual
 * refresh needed). SP_COLOR_NONE falls back to normal label coloring.
 * Setting an explicit color clears the role and vice versa. */
SP_API void sp_label_set_color_role(SpNode *label, SpColorRole role);
SP_API SpColorRole sp_label_get_color_role(const SpNode *label);
/* NULL = theme body. To keep the slot's typeface but draw it at another
 * size, prefer sp_node_set_font_size() — no extra font loading needed. */
SP_API void sp_label_set_font(SpNode *label, SpFont *font);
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

/* ---- Radio buttons ------------------------------------------------------- */
/* Signals: "toggled" (bool). Radios inside an SpRadioGroup are mutually
 * exclusive; otherwise radios sharing the same direct parent form a group. */
SP_API SpNode *sp_radio_group_create(SpNode *parent);
/* Signals on the group: "selection_changed" (SpNode* selected radio or NULL). */
SP_API SpNode *sp_radio_create(SpNode *parent, const char *text);
SP_API void sp_radio_set_text(SpNode *radio, const char *text);
SP_API const char *sp_radio_get_text(const SpNode *radio);
/* Selecting a radio deselects the other radios in its group and emits
 * "toggled" on each radio whose state changes. Clicking a selected radio
 * keeps it selected (standard radio behavior). */
SP_API void sp_radio_set_selected(SpNode *radio, bool selected);
SP_API void sp_radio_set_selected_no_signal(SpNode *radio, bool selected);
SP_API bool sp_radio_is_selected(const SpNode *radio);
SP_API SpNode *sp_radio_group_get_selected(const SpNode *group);
SP_API void sp_radio_group_set_selected(SpNode *group, SpNode *radio);
SP_API void sp_radio_group_clear_selection(SpNode *group);

/* ---- Switch -------------------------------------------------------------- */
/* Signals: "toggled" (bool). Animated pill-shaped on/off toggle. */
SP_API SpNode *sp_switch_create(SpNode *parent);
SP_API void sp_switch_set_checked(SpNode *sw, bool checked); /* emits if changed */
SP_API void sp_switch_set_checked_no_signal(SpNode *sw, bool checked);
SP_API bool sp_switch_is_checked(const SpNode *sw);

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

/* ---- Search bar ---------------------------------------------------------- */
/* Rounded search field with a magnifier icon and a clear button. Signals:
 * "text_changed" (const char*), "search_submitted" (const char*), "cleared". */
SP_API SpNode *sp_search_bar_create(SpNode *parent, const char *placeholder);
SP_API void sp_search_bar_set_text(SpNode *search, const char *text);
SP_API void sp_search_bar_set_text_no_signal(SpNode *search, const char *text);
SP_API const char *sp_search_bar_get_text(const SpNode *search);
SP_API void sp_search_bar_set_placeholder(SpNode *search, const char *placeholder);
SP_API void sp_search_bar_set_max_length(SpNode *search, uint32_t max_length);
SP_API void sp_search_bar_set_clearable(SpNode *search, bool clearable);
SP_API bool sp_search_bar_get_clearable(const SpNode *search);
SP_API SpNode *sp_search_bar_get_input(SpNode *search);

/* ---- Color picker -------------------------------------------------------- */
/* Changes color on click/drag and with arrow keys when focused.
 * Signals: "color_changed" (SpColor), "drag_started", "drag_ended". */
SP_API SpNode *sp_color_picker_create(SpNode *parent, SpColorPickerShape shape,
                                      SpColor initial);
SP_API void sp_color_picker_set_shape(SpNode *picker, SpColorPickerShape shape);
SP_API SpColorPickerShape sp_color_picker_get_shape(const SpNode *picker);
/* Setting a color emits "color_changed" if the packed RGBA color changes. */
SP_API void sp_color_picker_set_color(SpNode *picker, SpColor color);
SP_API void sp_color_picker_set_color_no_signal(SpNode *picker, SpColor color);
SP_API SpColor sp_color_picker_get_color(const SpNode *picker);

/* ---- Spinner ------------------------------------------------------------- */
/* Non-interactive loading indicator; draws a thick track ring with a
 * rounded-end accent arc that grows to 225 degrees and then chases itself
 * back to the start. Animates continuously while visible and enabled. */
SP_API SpNode *sp_spinner_create(SpNode *parent);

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
