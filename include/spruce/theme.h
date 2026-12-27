/* Spruce - theme: colors, metrics and default fonts */
#ifndef SPRUCE_THEME_H
#define SPRUCE_THEME_H

#include "spruce/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpFont SpFont;

/* Semantic color roles. Referencing a role instead of copying a color keeps
 * widgets in sync with theme switches (see sp_theme_color() and
 * sp_label_set_color_role()). */
typedef enum SpColorRole {
    SP_COLOR_NONE = 0,
    SP_COLOR_BG,
    SP_COLOR_SURFACE,
    SP_COLOR_SURFACE_HOVER,
    SP_COLOR_SURFACE_ACTIVE,
    SP_COLOR_BORDER,
    SP_COLOR_BORDER_STRONG,
    SP_COLOR_TEXT,
    SP_COLOR_TEXT_MUTED,
    SP_COLOR_ACCENT,
    SP_COLOR_ACCENT_HOVER,
    SP_COLOR_ACCENT_ACTIVE,
    SP_COLOR_ACCENT_TEXT,
    SP_COLOR_DANGER,
    SP_COLOR_DANGER_HOVER,
    SP_COLOR_DANGER_TEXT,
    SP_COLOR_SHADOW,
    SP_COLOR_TRACK,
    SP_COLOR_SELECTION,
    SP_COLOR_FOCUS_RING
} SpColorRole;

typedef struct SpTheme {
    /* Colors */
    SpColor bg;             /* window background */
    SpColor surface;        /* panels and controls */
    SpColor surface_hover;
    SpColor surface_active;
    SpColor border;
    SpColor border_strong;
    SpColor text;
    SpColor text_muted;
    SpColor accent;
    SpColor accent_hover;
    SpColor accent_active;
    SpColor accent_text;    /* text drawn on top of accent */
    SpColor danger;
    SpColor danger_hover;
    SpColor danger_text;    /* text drawn on top of danger (SP_BUTTON_DANGER);
                               leave zeroed for the built-in white */
    SpColor shadow;         /* panel/control drop shadow */
    SpColor track;          /* slider track, progress track, scrollbar track */
    SpColor selection;      /* text selection highlight */
    SpColor focus_ring;

    /* Metrics (logical pixels) */
    float radius;           /* default corner radius for controls */
    float radius_panel;     /* default corner radius for panels */
    float border_width;
    float control_height;   /* preferred height of buttons/inputs */
    float padding;          /* default panel padding */
    float gap;              /* default spacing */
    float focus_ring_width;
    float header_height;    /* height of the window header bar
                               (sp_header_create / the default header); 0 -> 40 */

    /* Fonts. NULL entries are filled with built-in embedded fonts when the
     * UI is created. */
    SpFont *font_body;
    SpFont *font_bold;
    SpFont *font_title;
    /* Large display numerals for calculators, clocks and other
     * display-heavy apps; NULL -> built-in 32px semibold. */
    SpFont *font_display;
    SpFont *font_small;
    SpFont *font_mono;
} SpTheme;

SP_API SpTheme sp_theme_dark(void);
SP_API SpTheme sp_theme_light(void);

/* Resolve a semantic role against a palette. Unknown/SP_COLOR_NONE resolves
 * to the text color; a zeroed danger_text falls back to white. */
SP_API SpColor sp_theme_color(const SpTheme *theme, SpColorRole role);

/* True when the OS color-scheme preference is dark. Reads the XDG desktop
 * portal on Linux, the Personalize registry key on Windows and
 * NSGlobalDomain on macOS; falls back to dark when nothing can be read. */
SP_API bool sp_system_prefers_dark(void);

/* Built-in theme matching the OS color-scheme preference. */
SP_API SpTheme sp_theme_from_system(void);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_THEME_H */
