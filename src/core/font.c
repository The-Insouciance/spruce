/* Spruce - TrueType fonts, glyph atlas and text layout (UTF-8) */
#include "internal.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../../third_party/stb_truetype.h"

typedef struct SpGlyph {
    int32_t glyph_index;
    int32_t atlas_x, atlas_y; /* top-left of the glyph bitmap in the atlas */
    int32_t w, h;             /* bitmap size in raster pixels */
    int32_t xoff, yoff;       /* bitmap offset in raster pixels from pen/baseline */
    float advance;            /* logical units */
    bool missing;             /* nothing to draw */
} SpGlyph;

struct SpFont {
    SpUi *ui;
    stbtt_fontinfo info;
    unsigned char *data;
    bool owns_data; /* derived fonts share the source's data */
    float pixel_size;
    float scale;
    float ascent, descent, line_height, baseline;

    SpGlyph *glyphs;
    uint32_t glyph_count, glyph_cap;

    uint32_t *map_keys; /* 0 = empty */
    uint32_t *map_vals;
    uint32_t map_cap;

    /* cache of fonts derived from this one (sp_font_derive) */
    struct {
        float pixel_size;
        SpFont *font;
    } *derivs;
    uint32_t deriv_count, deriv_cap;

    SpFont *next;
};

/* ---- glyph map (codepoint -> glyph index) --------------------------------- */

static bool map_grow(SpFont *f, uint32_t new_cap) {
    uint32_t *nk = (uint32_t *)calloc(new_cap, sizeof(uint32_t));
    uint32_t *nv = (uint32_t *)calloc(new_cap, sizeof(uint32_t));
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return false;
    }
    for (uint32_t i = 0; i < f->map_cap; i++) {
        uint32_t key = f->map_keys[i];
        if (!key) continue;
        uint32_t h = (key * 2654435761u) & (new_cap - 1);
        while (nk[h]) h = (h + 1) & (new_cap - 1);
        nk[h] = key;
        nv[h] = f->map_vals[i];
    }
    free(f->map_keys);
    free(f->map_vals);
    f->map_keys = nk;
    f->map_vals = nv;
    f->map_cap = new_cap;
    return true;
}

static bool map_get(const SpFont *f, uint32_t key, uint32_t *out) {
    if (f->map_cap == 0) return false;
    uint32_t h = (key * 2654435761u) & (f->map_cap - 1);
    while (f->map_keys[h]) {
        if (f->map_keys[h] == key) {
            *out = f->map_vals[h];
            return true;
        }
        h = (h + 1) & (f->map_cap - 1);
    }
    return false;
}

static void map_put(SpFont *f, uint32_t key, uint32_t value) {
    if (f->map_cap == 0 || (f->glyph_count + 1) * 10 >= f->map_cap * 7) {
        uint32_t nc = f->map_cap ? f->map_cap * 2 : 64;
        if (!map_grow(f, nc)) return;
    }
    uint32_t h = (key * 2654435761u) & (f->map_cap - 1);
    while (f->map_keys[h] && f->map_keys[h] != key) h = (h + 1) & (f->map_cap - 1);
    f->map_keys[h] = key;
    f->map_vals[h] = value;
}

/* ---- atlas ---------------------------------------------------------------- */

void sp__atlas_init(SpAtlas *a) {
    memset(a, 0, sizeof(*a));
    a->width = SP_ATLAS_W;
    a->height = SP_ATLAS_H;
    a->pixels = (uint8_t *)calloc((size_t)a->width * a->height, 1);
    a->generation = 1;
    a->_pen_x = 1;
    a->_pen_y = 1;
    a->_row_h = 0;
}

void sp__atlas_free(SpAtlas *a) {
    free(a->pixels);
    memset(a, 0, sizeof(*a));
}

/* Drop every packed glyph and bump the generation so renderers re-upload.
 * Used when the glyph rasterization scale changes. */
void sp__atlas_reset(SpAtlas *a) {
    if (!a || !a->pixels) return;
    memset(a->pixels, 0, (size_t)a->width * a->height);
    a->_pen_x = 1;
    a->_pen_y = 1;
    a->_row_h = 0;
    a->generation++;
}

static bool atlas_alloc(SpAtlas *a, uint32_t rw, uint32_t rh, uint32_t *ox, uint32_t *oy) {
    if (!a->pixels || rw > a->width || rh > a->height) return false;
    if (a->_pen_x + rw > a->width) {
        a->_pen_x = 1;
        a->_pen_y += a->_row_h + 1;
        a->_row_h = 0;
    }
    if (a->_pen_y + rh > a->height) return false;
    *ox = a->_pen_x;
    *oy = a->_pen_y;
    a->_pen_x += rw + 1;
    if (rh > a->_row_h) a->_row_h = rh;
    return true;
}

/* ---- glyph lookup / rasterization ----------------------------------------- */

static SpGlyph *font_glyph(SpFont *f, uint32_t cp) {
    uint32_t idx;
    if (map_get(f, cp, &idx)) return &f->glyphs[idx];

    SpGlyph g;
    memset(&g, 0, sizeof(g));
    int gi = stbtt_FindGlyphIndex(&f->info, (int)cp);
    if (gi == 0 && cp != '?') gi = stbtt_FindGlyphIndex(&f->info, '?');
    if (gi == 0) {
        g.missing = true;
        g.advance = f->pixel_size * 0.4f;
    } else {
        g.glyph_index = gi;
        int adv, lsb;
        stbtt_GetGlyphHMetrics(&f->info, gi, &adv, &lsb);
        g.advance = (float)adv * f->scale; /* logical units */

        /* Rasterize at device resolution: layout stays in logical units via
         * f->scale, while bitmap pixels use f->scale * pixel_scale so glyphs
         * map 1:1 onto device pixels on HiDPI displays. */
        float ps = f->ui->pixel_scale > 0.0f ? f->ui->pixel_scale : 1.0f;
        float rs = f->scale * ps;
        int x0, y0, x1, y1;
        stbtt_GetGlyphBitmapBox(&f->info, gi, rs, rs, &x0, &y0, &x1, &y1);
        int w = x1 - x0, h = y1 - y0;
        g.xoff = x0;
        g.yoff = y0;
        if (w > 0 && h > 0) {
            uint32_t ax, ay;
            if (atlas_alloc(&f->ui->atlas, (uint32_t)w + 2, (uint32_t)h + 2, &ax, &ay)) {
                uint8_t *dst = f->ui->atlas.pixels + (size_t)(ay + 1) * f->ui->atlas.width + (ax + 1);
                stbtt_MakeGlyphBitmap(&f->info, dst, w, h, (int)f->ui->atlas.width,
                                      rs, rs, gi);
                g.atlas_x = (int32_t)(ax + 1);
                g.atlas_y = (int32_t)(ay + 1);
                g.w = w;
                g.h = h;
                f->ui->atlas.generation++;
            } else {
                SP_ERROR("font atlas is full (%ux%u); glyph U+%04X skipped",
                         f->ui->atlas.width, f->ui->atlas.height, (unsigned)cp);
                g.missing = true;
            }
        }
    }

    if (f->glyph_count == f->glyph_cap) {
        uint32_t nc = f->glyph_cap ? f->glyph_cap * 2 : 128;
        SpGlyph *ng = (SpGlyph *)realloc(f->glyphs, (size_t)nc * sizeof(SpGlyph));
        if (!ng) {
            static SpGlyph dummy;
            return &dummy;
        }
        f->glyphs = ng;
        f->glyph_cap = nc;
    }
    uint32_t new_idx = f->glyph_count++;
    f->glyphs[new_idx] = g;
    map_put(f, cp, new_idx);
    return &f->glyphs[new_idx];
}

static float font_kern(const SpFont *f, int32_t g1, int32_t g2) {
    if (!g1 || !g2) return 0.0f;
    return (float)stbtt_GetGlyphKernAdvance(&f->info, g1, g2) * f->scale;
}

/* ---- UTF-8 ----------------------------------------------------------------- */

static uint32_t utf8_decode(const char *s, uint32_t *adv) {
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] < 0x80) { *adv = 1; return p[0]; }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *adv = 2;
        return ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *adv = 3;
        return ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *adv = 4;
        return ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
               ((uint32_t)(p[2] & 0x3F) << 6) | (uint32_t)(p[3] & 0x3F);
    }
    *adv = 1;
    return '?';
}

size_t sp__utf8_prev(const char *s, size_t pos) {
    if (pos == 0) return 0;
    pos--;
    while (pos > 0 && (((unsigned char)s[pos]) & 0xC0) == 0x80) pos--;
    return pos;
}

size_t sp__utf8_next(const char *s, size_t len, size_t pos) {
    if (pos >= len) return len;
    pos++;
    while (pos < len && (((unsigned char)s[pos]) & 0xC0) == 0x80) pos++;
    return pos;
}

/* ---- font creation --------------------------------------------------------- */

/* Common metrics for a freshly created font over `data`. */
static bool font_init_metrics(SpFont *f, unsigned char *data, float pixel_size) {
    if (pixel_size <= 0.0f) pixel_size = 15.0f;
    f->pixel_size = pixel_size;
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    if (offset < 0 || !stbtt_InitFont(&f->info, data, offset)) return false;
    f->scale = stbtt_ScaleForPixelHeight(&f->info, pixel_size);
    int a, d, gap;
    stbtt_GetFontVMetrics(&f->info, &a, &d, &gap);
    f->ascent = (float)a * f->scale;
    f->descent = (float)d * f->scale;
    f->baseline = floorf(f->ascent + 0.5f);
    f->line_height = ceilf(f->ascent - f->descent + (float)gap * f->scale);
    if (f->line_height < pixel_size) f->line_height = pixel_size;
    return true;
}

static SpFont *font_create(SpUi *ui, unsigned char *data, size_t size, float pixel_size) {
    (void)size;
    SpFont *f = (SpFont *)calloc(1, sizeof(SpFont));
    if (!f) {
        free(data);
        return NULL;
    }
    f->ui = ui;
    f->data = data;
    f->owns_data = true;
    if (!font_init_metrics(f, data, pixel_size)) {
        SP_ERROR("failed to parse font data");
        free(data);
        free(f);
        return NULL;
    }
    f->next = ui->fonts;
    ui->fonts = f;
    return f;
}

SpFont *sp_font_load_memory(SpUi *ui, const void *data, size_t size, float pixel_size) {
    if (!ui || !data || size < 12) return NULL;
    unsigned char *copy = (unsigned char *)malloc(size);
    if (!copy) return NULL;
    memcpy(copy, data, size);
    return font_create(ui, copy, size, pixel_size);
}

SpFont *sp_font_load_file(SpUi *ui, const char *path, float pixel_size) {
    if (!ui || !path) return NULL;
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        SP_ERROR("cannot open font file '%s'", path);
        return NULL;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) {
        fclose(fp);
        return NULL;
    }
    unsigned char *buf = (unsigned char *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        fclose(fp);
        free(buf);
        return NULL;
    }
    fclose(fp);
    return font_create(ui, buf, (size_t)sz, pixel_size);
}

SpFont *sp_font_derive(SpUi *ui, const SpFont *source, float pixel_size) {
    if (!ui || !source || source->ui != ui) return NULL;
    if (pixel_size <= 0.0f) pixel_size = 15.0f;
    if (pixel_size == source->pixel_size) return (SpFont *)source;

    for (uint32_t i = 0; i < source->deriv_count; i++)
        if (source->derivs[i].pixel_size == pixel_size) return source->derivs[i].font;

    SpFont *f = (SpFont *)calloc(1, sizeof(SpFont));
    if (!f) return NULL;
    f->ui = ui;
    f->data = source->data; /* shared, freed by the owning font */
    if (!font_init_metrics(f, f->data, pixel_size)) {
        free(f);
        return NULL;
    }
    f->next = ui->fonts;
    ui->fonts = f;

    /* remember it on the source so repeated lookups are stable */
    if (source->deriv_count == source->deriv_cap) {
        uint32_t nc = source->deriv_cap ? source->deriv_cap * 2 : 8;
        void *nd = realloc((void *)source->derivs, (size_t)nc * sizeof(*source->derivs));
        if (!nd) return f; /* font works, just not cached */
        ((SpFont *)source)->derivs = nd;
        ((SpFont *)source)->deriv_cap = nc;
    }
    SpFont *src = (SpFont *)source;
    src->derivs[src->deriv_count].pixel_size = pixel_size;
    src->derivs[src->deriv_count].font = f;
    src->deriv_count++;
    return f;
}

void sp__fonts_reset_glyphs(SpUi *ui) {
    if (!ui) return;
    for (SpFont *f = ui->fonts; f; f = f->next) {
        f->glyph_count = 0;
        if (f->map_keys && f->map_cap)
            memset(f->map_keys, 0, (size_t)f->map_cap * sizeof(uint32_t));
    }
}

void sp__fonts_destroy(SpUi *ui) {
    SpFont *f = ui->fonts;
    while (f) {
        SpFont *next = f->next;
        if (f->owns_data) free(f->data);
        free(f->glyphs);
        free(f->map_keys);
        free(f->map_vals);
        free(f->derivs);
        free(f);
        f = next;
    }
    ui->fonts = NULL;
}

/* ---- node font resolution ---------------------------------------------------- */

/* The font a text-bearing node paints with: the widget's own font choice
 * (label override / theme slot), with the nearest inherited font_size
 * override (sp_node_set_font_size) applied by deriving the base typeface at
 * the requested size. */
SpFont *sp__node_font(const SpNode *n) {
    if (!n || !n->ui) return NULL;
    SpFont *base = NULL;
    if (n->type == SP_NODE_LABEL)
        base = n->data.label.font ? n->data.label.font : n->ui->theme.font_body;
    else if (n->type == SP_NODE_TEXT_INPUT)
        base = n->ui->theme.font_body;
    if (!base) return NULL;

    for (const SpNode *a = n; a; a = a->parent) {
        if (a->font_size > 0.0f) {
            if (a->font_size != base->pixel_size)
                base = sp_font_derive(n->ui, base, a->font_size);
            break;
        }
    }
    return base;
}

float sp__font_ascent(const SpFont *f) { return f ? f->ascent : 0.0f; }
float sp__font_line_height(const SpFont *f) { return f ? f->line_height : 0.0f; }
float sp__font_baseline(const SpFont *f) { return f ? f->baseline : 0.0f; }
float sp_font_ascent(const SpFont *f) { return sp__font_ascent(f); }
float sp_font_line_height(const SpFont *f) { return sp__font_line_height(f); }
float sp_font_pixel_size(const SpFont *f) { return f ? f->pixel_size : 0.0f; }

/* ---- text measurement / layout --------------------------------------------- */

float sp__text_width(const SpFont *f, const char *text, size_t len) {
    if (!f || !text) return 0.0f;
    float x = 0.0f;
    int32_t prev = 0;
    size_t i = 0;
    while (i < len) {
        uint32_t adv;
        uint32_t cp = utf8_decode(text + i, &adv);
        if (cp == '\n') break;
        i += adv;
        if (i > len) break;
        SpGlyph *g = font_glyph((SpFont *)f, cp);
        x += font_kern(f, prev, g->glyph_index) + g->advance;
        prev = g->glyph_index;
    }
    return x;
}

float sp_font_measure_text(const SpFont *f, const char *text) {
    if (!f || !text) return 0.0f;
    float max_w = 0.0f;
    size_t pos = 0;
    while (text[pos]) {
        size_t len;
        float w;
        size_t next = sp__text_next_line(f, text, pos, 0.0f, &len, &w);
        if (w > max_w) max_w = w;
        if (next <= pos) break;
        pos = next;
    }
    return max_w;
}

/* Returns the byte offset where the next line starts. */
size_t sp__text_next_line(const SpFont *f, const char *text, size_t pos, float max_width,
                          size_t *len_out, float *width_out) {
    *len_out = 0;
    *width_out = 0.0f;
    if (!f || !text || !text[pos]) return pos;

    size_t i = pos;
    float x = 0.0f;
    int32_t prev = 0;
    bool wrap = max_width > 0.5f;

    bool has_cand = false;
    size_t cand_len = 0, cand_next = 0;
    float cand_w = 0.0f;
    bool in_spaces = false;

    while (text[i]) {
        uint32_t adv;
        uint32_t cp = utf8_decode(text + i, &adv);
        if (cp == '\n') {
            *len_out = i - pos;
            *width_out = x;
            return i + 1;
        }
        SpGlyph *g = font_glyph((SpFont *)f, cp);
        float kw = font_kern(f, prev, g->glyph_index);
        float nx = x + kw + g->advance;

        if (cp == ' ') {
            if (!in_spaces) {
                in_spaces = true;
                cand_len = i - pos;
                cand_w = x;
                cand_next = i + adv; /* refined when the next word starts */
            }
            x = nx;
            prev = g->glyph_index;
            i += adv;
            continue;
        }
        if (in_spaces) {
            has_cand = true;
            in_spaces = false;
            cand_next = i;
        }

        if (wrap && nx > max_width && i > pos) {
            if (has_cand && cand_next > pos) {
                *len_out = cand_len;
                *width_out = cand_w;
                return cand_next;
            }
            *len_out = i - pos;
            *width_out = x;
            return i;
        }
        x = nx;
        prev = g->glyph_index;
        i += adv;
    }
    *len_out = i - pos;
    *width_out = x;
    return i;
}

void sp__text_measure_block(const SpFont *f, const char *text, float max_width, bool wrap,
                            float *out_w, float *out_h) {
    float max_w = 0.0f;
    uint32_t lines = 0;
    if (!f || !text) {
        *out_w = 0.0f;
        *out_h = 0.0f;
        return;
    }
    size_t pos = 0;
    while (text[pos]) {
        size_t len;
        float lw;
        size_t next = sp__text_next_line(f, text, pos, wrap ? max_width : 0.0f, &len, &lw);
        if (lw > max_w) max_w = lw;
        lines++;
        if (next <= pos || lines > 100000) break;
        pos = next;
    }
    if (lines == 0) lines = 1;
    *out_w = max_w;
    *out_h = (float)lines * f->line_height;
}

/* ---- text drawing ----------------------------------------------------------- */

void sp__text_draw_line(SpPainter *p, const SpFont *f, float x, float line_top,
                        const char *text, size_t len, SpColor color) {
    if (!p || !f || !text || len == 0 || color.a <= 0.0f) return;
    SpAtlas *atlas = &p->ui->atlas;
    float ps = p->ui->pixel_scale > 0.0f ? p->ui->pixel_scale : 1.0f;
    float inv_w = 1.0f / (float)atlas->width;
    float inv_h = 1.0f / (float)atlas->height;
    /* Work in device pixels for positioning so each glyph quad lands on the
     * pixel grid (1:1 with its atlas bitmap), then convert to logical units
     * for the draw list / renderer. */
    float baseline_px = floorf((line_top + f->baseline) * ps + 0.5f);
    float pen_px = floorf(x * ps + 0.5f);
    uint32_t packed = sp_color_pack(color);
    int32_t prev = 0;
    size_t i = 0;

    while (i < len) {
        uint32_t adv;
        uint32_t cp = utf8_decode(text + i, &adv);
        if (cp == '\n') break;
        i += adv;
        if (i > len) break;
        SpGlyph *g = font_glyph((SpFont *)f, cp);
        pen_px += font_kern(f, prev, g->glyph_index) * ps;
        prev = g->glyph_index;
        if (g->w > 0 && g->h > 0 && !g->missing) {
            float gx_px = floorf(pen_px + 0.5f) + (float)g->xoff;
            float gy_px = baseline_px + (float)g->yoff;
            float u0 = (float)g->atlas_x * inv_w;
            float v0 = (float)g->atlas_y * inv_h;
            float u1 = (float)(g->atlas_x + g->w) * inv_w;
            float v1 = (float)(g->atlas_y + g->h) * inv_h;
            float x0 = gx_px / ps, y0 = gy_px / ps;
            float x1 = (gx_px + (float)g->w) / ps, y1 = (gy_px + (float)g->h) / ps;
            SpTextVertex v[4] = {
                { x0, y0, u0, v0, packed },
                { x1, y0, u1, v0, packed },
                { x1, y1, u1, v1, packed },
                { x0, y1, u0, v1, packed }
            };
            sp__draw_add_text_quad(p->list, p->clip, v);
        }
        pen_px += g->advance * ps;
    }
}

float sp__text_draw(SpPainter *p, const SpFont *f, SpRect box, const char *text,
                    SpColor color, SpTextAlign align, bool wrap) {
    if (!p || !f || !text) return 0.0f;
    float max_w = 0.0f;
    size_t pos = 0;
    float line_top = box.y;
    while (text[pos]) {
        size_t len;
        float lw;
        size_t next = sp__text_next_line(f, text, pos, wrap ? box.w : 0.0f, &len, &lw);
        float x = box.x;
        if (align == SP_TEXT_CENTER) x = box.x + (box.w - lw) * 0.5f;
        else if (align == SP_TEXT_RIGHT) x = box.x + box.w - lw;
        if (lw > max_w) max_w = lw;
        sp__text_draw_line(p, f, x, line_top, text + pos, len, color);
        line_top += f->line_height;
        if (next <= pos) break;
        pos = next;
    }
    return max_w;
}

void sp_painter_text(SpPainter *p, const SpFont *font, SpVec2 pos, const char *text, SpColor color) {
    if (!p || !font || !text) return;
    sp__text_draw_line(p, font, pos.x, pos.y, text, strlen(text), color);
}
