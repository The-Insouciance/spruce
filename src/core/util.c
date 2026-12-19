/* Spruce - colors and small utilities */
#include "internal.h"

static float clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

SpColor sp_color_hex(uint32_t rgb, float alpha) {
    SpColor c;
    c.r = (float)((rgb >> 16) & 0xFF) / 255.0f;
    c.g = (float)((rgb >> 8) & 0xFF) / 255.0f;
    c.b = (float)(rgb & 0xFF) / 255.0f;
    c.a = clamp01(alpha);
    return c;
}

SpColor sp_color_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return sp_color_rgba(r, g, b, 255);
}

SpColor sp_color_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    SpColor c = { (float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f, (float)a / 255.0f };
    return c;
}

SpColor sp_color_alpha(SpColor c, float alpha) {
    c.a = clamp01(alpha);
    return c;
}

SpColor sp_color_mix(SpColor a, SpColor b, float t) {
    t = clamp01(t);
    SpColor c = {
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    };
    return c;
}

SpColor sp_color_lighten(SpColor c, float amount) {
    SpColor w = { 1.0f, 1.0f, 1.0f, c.a };
    return sp_color_mix(c, w, amount);
}

SpColor sp_color_darken(SpColor c, float amount) {
    SpColor k = { 0.0f, 0.0f, 0.0f, c.a };
    return sp_color_mix(c, k, amount);
}

char *sp__strdup(const char *s) {
    if (!s) s = "";
    size_t n = strlen(s) + 1;
    char *r = (char *)malloc(n);
    if (r) memcpy(r, s, n);
    return r;
}

char *sp__strndup(const char *s, size_t n) {
    char *r = (char *)malloc(n + 1);
    if (!r) return NULL;
    memcpy(r, s, n);
    r[n] = '\0';
    return r;
}

bool sp__str_eq(const char *a, const char *b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return strcmp(a, b) == 0;
}
