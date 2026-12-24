/* Spruce golden dump: render the deterministic parity scene with the Vulkan
 * renderer (offscreen) and write raw BGRA8 pixels + a small .meta file.
 *
 * Usage: spruce_golden <output-base>   -> <base>.rgba + <base>.meta
 *
 * The .rgba/.meta pair is the reference for the macOS Metal parity test
 * (tests/test_metal_parity.mm). Works on any Vulkan 1.0 device, including
 * Lavapipe (software): VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json
 */
#include <spruce/platform.h>
#include <spruce/spruce.h>
#include <spruce/spruce_vk.h>
#include "parity_scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output-base>\n", argv[0]);
        return 2;
    }

    SpUi *ui = sp_ui_create(NULL);
    if (!ui) {
        fprintf(stderr, "sp_ui_create failed\n");
        return 1;
    }
    SpFrame frame = parity_frame(ui);

    SpVkSurfaceDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.type = SP_VK_SURFACE_OFFSCREEN;
    /* width/height/scale are intentionally left zero: offscreen targets are
     * sized from the SpFrame, not from the descriptor. */

    char err[256];
    SpVkRenderer *vk = sp_vk_create(&desc, err, sizeof(err));
    if (!vk) {
        fprintf(stderr, "offscreen Vulkan renderer failed: %s\n", err);
        sp_ui_destroy(ui);
        return 1;
    }
    if (!sp_vk_render(vk, &frame)) {
        fprintf(stderr, "sp_vk_render failed\n");
        sp_vk_destroy(vk);
        sp_ui_destroy(ui);
        return 1;
    }

    float scale = frame.scale > 0.0f ? frame.scale : 1.0f;
    uint32_t px_w = (uint32_t)lroundf(frame.width * scale);
    uint32_t px_h = (uint32_t)lroundf(frame.height * scale);
    size_t need = (size_t)px_w * px_h * 4;
    uint8_t *pixels = (uint8_t *)malloc(need);
    if (!pixels || !sp_vk_readback_pixels(vk, pixels, need)) {
        fprintf(stderr, "readback failed\n");
        free(pixels);
        sp_vk_destroy(vk);
        sp_ui_destroy(ui);
        return 1;
    }

    char path[512];
    snprintf(path, sizeof(path), "%s.rgba", argv[1]);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return 1;
    }
    fwrite(pixels, 1, need, f);
    fclose(f);

    snprintf(path, sizeof(path), "%s.meta", argv[1]);
    f = fopen(path, "w");
    if (f) {
        fprintf(f, "width=%u\nheight=%u\nformat=BGRA8\norigin=top-left\n", px_w, px_h);
        fclose(f);
    }
    printf("wrote %s.rgba (%u x %u BGRA8) and %s.meta\n", argv[1], px_w, px_h, argv[1]);

    free(pixels);
    sp_vk_destroy(vk);
    sp_ui_destroy(ui);
    return 0;
}
