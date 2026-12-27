/* Spruce - renderer-facing draw list and the painter API used by widgets */
#ifndef SPRUCE_DRAW_H
#define SPRUCE_DRAW_H

#include "spruce/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpUi SpUi;
typedef struct SpFont SpFont;
typedef struct SpPainter SpPainter;

/* ------------------------------------------------------------------------- */
/* Painter: the drawing API handed to widgets and custom paint callbacks.    */
/* All coordinates are logical UI coordinates. Draw order is call order.     */
/* ------------------------------------------------------------------------- */

SP_API void sp_painter_fill(SpPainter *p, SpRect rect, float radius, SpColor fill);
SP_API void sp_painter_fill_gradient(SpPainter *p, SpRect rect, float radius,
                                     SpColor top, SpColor bottom);
SP_API void sp_painter_outline(SpPainter *p, SpRect rect, float radius,
                               SpColor color, float width);
SP_API void sp_painter_shadow(SpPainter *p, SpRect rect, float radius,
                              SpColor color, float blur, float offset_x, float offset_y);
/* Draws a single line of text; `pos` is the top-left of the text box. */
SP_API void sp_painter_text(SpPainter *p, const SpFont *font, SpVec2 pos,
                            const char *text, SpColor color);
SP_API void sp_painter_push_clip(SpPainter *p, SpRect rect);
SP_API void sp_painter_pop_clip(SpPainter *p);

/* ------------------------------------------------------------------------- */
/* Draw list: backend-agnostic output consumed by renderers (e.g. Vulkan).   */
/*                                                                           */
/* A vertex color is packed RGBA8: r | g<<8 | b<<16 | a<<24.                 */
/* Shape vertices describe a quad containing either a rounded box SDF or a */
/* circular arc SDF:                                                         */
/*   (x, y)      quad corner in logical coords                               */
/*   (lx, ly)    corner relative to the shape center                         */
/*   (hx, hy)    shape half extents (without shadow/AA padding); for an arc  */
/*               (kind = 1) hx is the outer circle radius                    */
/*   color       fill top color; color2 fill bottom color (vertical grad)    */
/*   border_color / border  outline color and width; for an arc, border is   */
/*               the ring thickness                                          */
/*   radius      corner radius; softness > 0 = blurred shadow (quad expanded)*/
/*   kind        0 = rounded box, 1 = circular arc                           */
/*   start_angle / sweep_angle  arc start (clockwise from +x, radians) and   */
/*               angular span                                                */
/* Text vertices are textured quads sampling the R8 coverage atlas.          */
/* ------------------------------------------------------------------------- */

typedef struct SpShapeVertex {
    float x, y;
    float lx, ly;
    float hx, hy;
    uint32_t color;
    uint32_t color2;
    uint32_t border_color;
    float radius;
    float softness;
    float border;
    float kind;
    float start_angle;
    float sweep_angle;
} SpShapeVertex; /* 60 bytes */

typedef struct SpTextVertex {
    float x, y;
    float u, v;
    uint32_t color;
} SpTextVertex; /* 20 bytes */

typedef enum SpPipeline {
    SP_PIPELINE_SHAPE = 0,
    SP_PIPELINE_TEXT = 1
} SpPipeline;

typedef struct SpDrawCmd {
    SpPipeline pipeline;
    uint32_t index_offset;
    uint32_t index_count;
    SpRect clip; /* logical scissor rect */
} SpDrawCmd;

typedef struct SpDrawList {
    SpShapeVertex *shape_vertices;
    uint32_t shape_vertex_count, shape_vertex_capacity;
    uint32_t *shape_indices;
    uint32_t shape_index_count, shape_index_capacity;

    SpTextVertex *text_vertices;
    uint32_t text_vertex_count, text_vertex_capacity;
    uint32_t *text_indices;
    uint32_t text_index_count, text_index_capacity;

    SpDrawCmd *cmds;
    uint32_t cmd_count, cmd_capacity;
} SpDrawList;

/* Font atlas: single channel (R8) coverage, owned by the UI context.
 * Renderers upload `pixels` (width*height bytes) whenever `generation`
 * differs from what they last uploaded, as an R8_UNORM texture. */
typedef struct SpAtlas {
    uint32_t width, height;
    uint8_t *pixels;
    uint64_t generation;

    /* internal shelf packer state */
    uint32_t _pen_x, _pen_y, _row_h;
} SpAtlas;

/* One frame handed to a renderer. `width`/`height` are logical UI units;
 * renderers target their own framebuffer size and derive the pixel scale.
 * Renderers blend straight-alpha output into an opaque UNORM target; keep
 * `clear_color.a` at 1.0 for correct compositing. */
typedef struct SpFrame {
    const SpDrawList *draw_list;
    const SpAtlas *atlas;
    float width, height;
    float scale;
    SpColor clear_color;
} SpFrame;

/* Pack straight float RGBA into RGBA8 (R in the low byte). */
static inline uint32_t sp_color_pack(SpColor c) {
    uint32_t r = (uint32_t)(c.r < 0.0f ? 0.0f : (c.r > 1.0f ? 1.0f : c.r) * 255.0f + 0.5f);
    uint32_t g = (uint32_t)(c.g < 0.0f ? 0.0f : (c.g > 1.0f ? 1.0f : c.g) * 255.0f + 0.5f);
    uint32_t b = (uint32_t)(c.b < 0.0f ? 0.0f : (c.b > 1.0f ? 1.0f : c.b) * 255.0f + 0.5f);
    uint32_t a = (uint32_t)(c.a < 0.0f ? 0.0f : (c.a > 1.0f ? 1.0f : c.a) * 255.0f + 0.5f);
    return r | (g << 8) | (b << 16) | (a << 24);
}

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_DRAW_H */
