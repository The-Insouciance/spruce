/* Spruce - fonts (TrueType via stb_truetype, UTF-8 text) */
#ifndef SPRUCE_FONT_H
#define SPRUCE_FONT_H

#include "spruce/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpUi SpUi;
typedef struct SpFont SpFont;

/* Fonts are owned by the UI context and live until sp_ui_destroy(). */

/* Load a TrueType/OpenType font from a file at `pixel_size` px. */
SP_API SpFont *sp_font_load_file(SpUi *ui, const char *path, float pixel_size);

/* Load a font from memory (the data is copied). */
SP_API SpFont *sp_font_load_memory(SpUi *ui, const void *data, size_t size, float pixel_size);

/* The same typeface as `source`, rasterized at an arbitrary `pixel_size`.
 * The glyphs are generated on demand from the source font's data, so any
 * size works without keeping extra font files around. Fonts for a given
 * (source, size) pair are cached and shared, and live until
 * sp_ui_destroy(). Passing the source's own size returns `source`. */
SP_API SpFont *sp_font_derive(SpUi *ui, const SpFont *source, float pixel_size);

/* Width of the widest line of `text` when laid out without wrapping. */
SP_API float sp_font_measure_text(const SpFont *font, const char *text);

SP_API float sp_font_line_height(const SpFont *font);
SP_API float sp_font_ascent(const SpFont *font);
SP_API float sp_font_pixel_size(const SpFont *font);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_FONT_H */
