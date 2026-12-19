/* Spruce - types and small math/color helpers */
#ifndef SPRUCE_TYPES_H
#define SPRUCE_TYPES_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(SPRUCE_SHARED)
#  ifdef SPRUCE_BUILD
#    define SP_API __declspec(dllexport)
#  else
#    define SP_API __declspec(dllimport)
#  endif
#elif defined(SPRUCE_SHARED) && defined(__GNUC__)
#  define SP_API __attribute__((visibility("default")))
#else
#  define SP_API
#endif

typedef struct SpVec2 {
    float x, y;
} SpVec2;

typedef struct SpRect {
    float x, y, w, h;
} SpRect;

/* Straight (non-premultiplied) alpha, components in 0..1. */
typedef struct SpColor {
    float r, g, b, a;
} SpColor;

typedef enum SpDimKind {
    SP_DIM_AUTO = 0,
    SP_DIM_PX,
    SP_DIM_PERCENT
} SpDimKind;

typedef struct SpDim {
    SpDimKind kind;
    float value;
} SpDim;

static inline SpVec2 sp_vec2(float x, float y) {
    SpVec2 v = { x, y };
    return v;
}

static inline SpRect sp_rect(float x, float y, float w, float h) {
    SpRect r = { x, y, w, h };
    return r;
}

static inline SpDim sp_auto(void) {
    SpDim d = { SP_DIM_AUTO, 0.0f };
    return d;
}

static inline SpDim sp_px(float value) {
    SpDim d = { SP_DIM_PX, value };
    return d;
}

static inline SpDim sp_percent(float value) {
    SpDim d = { SP_DIM_PERCENT, value };
    return d;
}

static inline bool sp_rect_contains(SpRect r, float x, float y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static inline SpRect sp_rect_intersect(SpRect a, SpRect b) {
    float x0 = a.x > b.x ? a.x : b.x;
    float y0 = a.y > b.y ? a.y : b.y;
    float x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    float y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    SpRect r = { x0, y0, x1 - x0, y1 - y0 };
    if (r.w < 0.0f) r.w = 0.0f;
    if (r.h < 0.0f) r.h = 0.0f;
    return r;
}

/* Colors */
SP_API SpColor sp_color_hex(uint32_t rgb, float alpha);          /* 0xRRGGBB */
SP_API SpColor sp_color_rgb(uint8_t r, uint8_t g, uint8_t b);    /* a = 1 */
SP_API SpColor sp_color_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
SP_API SpColor sp_color_alpha(SpColor c, float alpha);
SP_API SpColor sp_color_mix(SpColor a, SpColor b, float t);
SP_API SpColor sp_color_lighten(SpColor c, float amount);
SP_API SpColor sp_color_darken(SpColor c, float amount);

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_TYPES_H */
