/* Spruce - theme: colors, metrics and default fonts */
#ifndef SPRUCE_THEME_H
#define SPRUCE_THEME_H

#include "spruce/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpFont SpFont;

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

    /* Fonts. NULL entries are filled with built-in embedded fonts when the
     * UI is created. */
    SpFont *font_body;
    SpFont *font_bold;
    SpFont *font_title;
    SpFont *font_small;
    SpFont *font_mono;
} SpTheme;

SP_API SpTheme sp_theme_dark(void);
SP_API SpTheme sp_theme_light(void);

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
