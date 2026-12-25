/* Spruce - macOS Metal render parity test
 *
 * Renders the deterministic parity scene (tests/parity_scene.h) with the
 * native Metal renderer (offscreen) and verifies pixel output:
 *   1. Against a Linux-generated golden dump (spruce_golden) when one is
 *      provided via argv[1] or SPRUCE_GOLDEN (path base, i.e. the file
 *      <base>.rgba + <base>.meta).
 *   2. Against the Vulkan renderer running through MoltenVK on the same
 *      Mac when built with SPRUCE_PARITY_WITH_VK (spruce_vk linked).
 *
 * Always writes parity_metal.rgba (+ .meta) and, when comparing,
 * parity_diff.rgba (heat map: green = within tolerance, red = mismatch).
 *
 * Pass criteria per comparison: >= 99.9% of pixels within tolerance
 * (default 2/255 per channel) AND max channel difference <= 32.
 * Exit code 0 = pass, 1 = fail.
 */
#import <Foundation/Foundation.h>

#include <spruce/spruce.h>
#include <spruce/spruce_metal.h>
#ifdef SPRUCE_PARITY_WITH_VK
#include <spruce/spruce_vk.h>
#endif
#include "parity_scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return buf;
}

static bool write_file(const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fwrite(data, 1, size, f);
    fclose(f);
    return true;
}

static void write_meta(const char *base, uint32_t w, uint32_t h) {
    char path[512];
    snprintf(path, sizeof(path), "%s.meta", base);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "width=%u\nheight=%u\nformat=BGRA8\norigin=top-left\n", w, h);
    fclose(f);
}

/* Returns true on pass. */
static bool compare(const char *label, const uint8_t *a, const uint8_t *b, uint32_t w,
                    uint32_t h, int tol, const char *diff_path) {
    size_t n = (size_t)w * h * 4;
    size_t mismatch = 0;
    int max_diff = 0;
    double sum = 0.0;
    uint8_t *diff = (uint8_t *)malloc(n);
    for (size_t i = 0; i < n; i++) {
        int d = abs((int)a[i] - (int)b[i]);
        sum += d;
        if (d > max_diff) max_diff = d;
        bool ok = d <= tol;
        if (!ok) mismatch++;
        uint8_t v = ok ? 60 : 255;
        diff[i] = v;
    }
    double pct_bad = 100.0 * (double)mismatch / (double)(w * h);
    printf("[%s] tolerance=%d  pixels_inside=%6.2f%%  pixels_outside=%6.4f%%  "
           "max_diff=%d  mean_diff=%.4f\n",
           label, tol, 100.0 - pct_bad, pct_bad, max_diff, sum / (double)n);
    if (diff_path) write_file(diff_path, diff, n);
    free(diff);
    bool pass = pct_bad <= 0.1 && max_diff <= 32;
    printf("[%s] %s\n", label, pass ? "PASS" : "FAIL");
    return pass;
}

static bool render_metal(SpUi *ui, const SpFrame *frame, uint8_t **out, size_t *out_size,
                         char *err, size_t err_size) {
    (void)ui;
    SpMetalSurfaceDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.type = SP_METAL_SURFACE_OFFSCREEN;
    /* width/height/scale are intentionally left zero: offscreen targets are
     * sized from the SpFrame, not from the descriptor. */
    SpMetalRenderer *m = sp_metal_create(&desc, err, err_size);
    if (!m) return false;
    if (!sp_metal_render(m, frame)) {
        sp_metal_destroy(m);
        snprintf(err, err_size, "sp_metal_render failed");
        return false;
    }
    float scale = frame->scale > 0.0f ? frame->scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame->width * scale);
    uint32_t px_h = (uint32_t)lroundf(frame->height * scale);
    size_t need = (size_t)px_w * px_h * 4;
    uint8_t *px = (uint8_t *)malloc(need);
    if (!px || !sp_metal_readback_pixels(m, px, need)) {
        free(px);
        sp_metal_destroy(m);
        snprintf(err, err_size, "readback failed");
        return false;
    }
    sp_metal_destroy(m);
    *out = px;
    *out_size = need;
    return true;
}

typedef struct RenderProbe {
    SpRect clip;
    SpColor fill;
} RenderProbe;

static void paint_probe(SpNode *node, SpPainter *p, void *ud) {
    (void)node;
    const RenderProbe *probe = (const RenderProbe *)ud;
    sp_painter_push_clip(p, probe->clip);
    sp_painter_fill(p, sp_rect(4, 4, 20, 16), 0, probe->fill);
    sp_painter_pop_clip(p);
}

/* Check actual pixels even when neither a Vulkan device nor an external
 * golden is available. The first readback must wait for the first submit. */
static bool check_metal_frames(void) {
    char error[256];
    SpMetalSurfaceDesc desc = {};
    desc.type = SP_METAL_SURFACE_OFFSCREEN;
    SpMetalRenderer *renderer = sp_metal_create(&desc, error, sizeof(error));
    if (!renderer) {
        fprintf(stderr, "Metal frame check initialization failed: %s\n", error);
        return false;
    }
    SpUi *ui = sp_ui_create(NULL);
    if (!ui) {
        sp_metal_destroy(renderer);
        return false;
    }

    RenderProbe probe = {sp_rect(0, 0, 32, 32), sp_color_rgb(255, 0, 0)};
    const uint8_t red[] = {0, 0, 255, 255};
    const uint8_t black[] = {0, 0, 0, 255};
    uint8_t pixels[48 * 32 * 4];
    sp_node_set_paint(sp_ui_root(ui), paint_probe, &probe);
    sp_ui_frame(ui, 32, 32, 0);
    SpFrame frame = sp_ui_get_frame(ui, 1);
    frame.clear_color = sp_color_rgb(0, 0, 0);
    bool ok = sp_metal_render(renderer, &frame) &&
              sp_metal_readback_pixels(renderer, pixels, sizeof(pixels)) &&
              memcmp(pixels, black, sizeof(black)) == 0 &&
              memcmp(pixels + (8 * 32 + 8) * 4, red, sizeof(red)) == 0;
    if (!ok) fprintf(stderr, "first Metal readback did not contain the submitted frame\n");

    /* Submit again, then change both the target size and the draw commands
     * without a readback in between. An empty fractional clip covers no pixel. */
    if (ok && sp_metal_render(renderer, &frame)) {
        probe.clip = sp_rect(8.5f, 0, 0, 32);
        sp_ui_frame(ui, 48, 32, 0);
        frame = sp_ui_get_frame(ui, 1);
        frame.clear_color = sp_color_rgb(0, 0, 0);
        ok = sp_metal_render(renderer, &frame) &&
             sp_metal_readback_pixels(renderer, pixels, sizeof(pixels));
        for (size_t i = 0; ok && i < sizeof(pixels); i += 4)
            ok = memcmp(pixels + i, black, sizeof(black)) == 0;
        if (!ok) fprintf(stderr, "resized Metal frame drew through an empty clip\n");
    } else {
        ok = false;
    }
    sp_metal_destroy(renderer);
    sp_ui_destroy(ui);
    return ok;
}

#ifdef SPRUCE_PARITY_WITH_VK
static bool render_vk(SpUi *ui, const SpFrame *frame, uint8_t **out, size_t *out_size, char *err,
                      size_t err_size) {
    (void)ui;
    SpVkSurfaceDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.type = SP_VK_SURFACE_OFFSCREEN;
    /* width/height/scale are intentionally left zero: offscreen targets are
     * sized from the SpFrame, not from the descriptor. */
    SpVkRenderer *v = sp_vk_create(&desc, err, err_size);
    if (!v) return false;
    if (!sp_vk_render(v, frame)) {
        sp_vk_destroy(v);
        snprintf(err, err_size, "sp_vk_render failed");
        return false;
    }
    float scale = frame->scale > 0.0f ? frame->scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame->width * scale);
    uint32_t px_h = (uint32_t)lroundf(frame->height * scale);
    size_t need = (size_t)px_w * px_h * 4;
    uint8_t *px = (uint8_t *)malloc(need);
    if (!px || !sp_vk_readback_pixels(v, px, need)) {
        free(px);
        sp_vk_destroy(v);
        snprintf(err, err_size, "readback failed");
        return false;
    }
    sp_vk_destroy(v);
    *out = px;
    *out_size = need;
    return true;
}
#endif

int main(int argc, char **argv) {
    if (!check_metal_frames()) return 1;
    int tol = 2;
    const char *golden_base = getenv("SPRUCE_GOLDEN");
    if (argc > 1) golden_base = argv[1];
    if (argc > 2) tol = atoi(argv[2]);

    char err[256];
    SpUi *ui = sp_ui_create(NULL);
    if (!ui) {
        fprintf(stderr, "sp_ui_create failed\n");
        return 1;
    }
    SpFrame frame = parity_frame(ui);

    uint8_t *metal = NULL;
    size_t metal_size = 0;
    if (!render_metal(ui, &frame, &metal, &metal_size, err, sizeof(err))) {
        fprintf(stderr, "Metal rendering failed: %s\n", err);
        sp_ui_destroy(ui);
        return 1;
    }
    float pscale = frame.scale > 0.0f ? frame.scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame.width * pscale);
    uint32_t px_h = (uint32_t)lroundf(frame.height * pscale);
    write_file("parity_metal.rgba", metal, metal_size);
    write_meta("parity_metal", px_w, px_h);
    printf("wrote parity_metal.rgba (%u x %u)\n", px_w, px_h);

    bool all_pass = true;

    /* 1. Metal vs MoltenVK on the same Mac (strongest same-machine check). */
#ifdef SPRUCE_PARITY_WITH_VK
    {
        uint8_t *vk = NULL;
        size_t vk_size = 0;
        if (render_vk(ui, &frame, &vk, &vk_size, err, sizeof(err))) {
            all_pass &= compare("metal-vs-moltenvk", metal, vk, px_w, px_h, tol,
                                "parity_diff.rgba");
            free(vk);
        } else {
            printf("[metal-vs-moltenvk] skipped: Vulkan unavailable (%s)\n", err);
        }
    }
#endif

    /* 2. Metal vs Linux golden dump (cross-machine, if provided). */
    if (golden_base) {
        char path[512];
        snprintf(path, sizeof(path), "%s.rgba", golden_base);
        size_t size = 0;
        uint8_t *gold = read_file(path, &size);
        if (!gold || size != metal_size) {
            fprintf(stderr, "golden %s missing or size mismatch (%zu vs %zu)\n", path, size,
                    metal_size);
            all_pass = false;
        } else {
            all_pass &= compare("metal-vs-golden-linux", metal, gold, px_w, px_h, tol,
                                "parity_diff.rgba");
        }
        free(gold);
    } else {
        printf("[metal-vs-golden-linux] skipped: no golden provided "
               "(set SPRUCE_GOLDEN=<base> or pass argv[1])\n");
    }

    free(metal);
    sp_ui_destroy(ui);
    return all_pass ? 0 : 1;
}
