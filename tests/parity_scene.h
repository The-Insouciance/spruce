/* Spruce - deterministic parity scene shared by render-parity tooling
 *
 * Both spruce_golden (Linux, Vulkan offscreen) and spruce_parity (macOS,
 * Metal offscreen) build THIS exact UI and render one frame at 480x360,
 * scale 1.0, dt 0. Same core, same embedded fonts, same draw list ->
 * any pixel difference is a renderer difference.
 *
 * The scene exercises every drawing path: gradient + radius + border
 * (panel/button), shadow (softness), glyph atlas (three fonts, wrapped
 * text), track+fill (slider/progress), checkbox states and a scroll area.
 */
#ifndef SPRUCE_PARITY_SCENE_H
#define SPRUCE_PARITY_SCENE_H

#include <stdio.h>

#include <spruce/spruce.h>

#define PARITY_W 480.0f
#define PARITY_H 360.0f

static void parity_build(SpUi *ui) {
    SpTheme *th = sp_ui_theme(ui);
    SpNode *root = sp_ui_root(ui);
    sp_node_set_padding(root, 20, 16, 20, 16);
    sp_node_set_gap(root, 12);
    sp_node_set_align(root, SP_ALIGN_STRETCH);

    /* panel: gradient fill, rounded corners, border, drop shadow */
    SpNode *panel = sp_panel_create(root);
    sp_node_set_size(panel, sp_px(300), sp_auto());
    sp_node_set_radius(panel, 10);
    sp_node_set_gap(panel, 8);
    sp_node_set_background_gradient(panel, sp_color_rgb(46, 58, 74), sp_color_rgb(30, 38, 50));
    sp_node_set_shadow(panel, sp_color_rgba(0, 0, 0, 115), 14.0f, 0.0f, 5.0f);

    SpNode *title = sp_label_create(panel, "Render parity");
    sp_label_set_font(title, th->font_title);

    SpNode *btn = sp_button_create(panel, "Press me");
    sp_button_set_variant(btn, SP_BUTTON_PRIMARY);

    SpNode *chk = sp_checkbox_create(panel, "Checked");
    sp_checkbox_set_checked_no_signal(chk, true);
    SpNode *chk2 = sp_checkbox_create(panel, "Unchecked");

    SpNode *prog = sp_progress_create(panel, 0.42);

    /* right column: text paths + controls */
    SpNode *right = sp_column_create(root);
    sp_node_set_grow(right, 1.0f);
    sp_node_set_gap(right, 8);

    SpNode *mono = sp_label_create(right, "mono 0123 {}[] gJpq");
    sp_label_set_font(mono, th->font_mono);

    SpNode *body = sp_label_create(right,
        "Body text wraps across lines to exercise the glyph atlas: "
        "The quick brown fox jumps over the lazy dog 0123456789.");
    sp_label_set_font(body, th->font_body);

    SpNode *small = sp_label_create(right, "small muted caption text");
    sp_label_set_font(small, th->font_small);
    sp_label_set_color(small, th->text_muted);

    SpNode *slider = sp_slider_create(right, 0.0, 1.0, 0.7);

    /* scroll strip with content larger than its box (clipping path) */
    SpNode *scroll = sp_scroll_create(root);
    sp_node_set_size(scroll, sp_auto(), sp_px(80));
    sp_node_set_radius(scroll, 6);
    sp_node_set_background(scroll, th->track);
    sp_node_set_padding(scroll, 8, 8, 8, 8);
    sp_node_set_gap(scroll, 4);
    for (int i = 0; i < 8; i++) {
        char buf[32];
        snprintf(buf, sizeof(buf), "scroll row %d", i + 1);
        SpNode *row = sp_label_create(scroll, buf);
        sp_label_set_font(row, th->font_small);
    }
    sp_scroll_set_offset_immediate(scroll, 0, 12); /* deterministic clipped offset */
    (void)slider;
    (void)chk2;
    (void)prog;
}

/* Build the UI and produce the SpFrame for parity rendering. */
static SpFrame parity_frame(SpUi *ui) {
    parity_build(ui);
    sp_ui_frame(ui, PARITY_W, PARITY_H, 0.0f); /* dt 0 keeps animations frozen */
    return sp_ui_get_frame(ui, 1.0f);
}

#endif /* SPRUCE_PARITY_SCENE_H */
