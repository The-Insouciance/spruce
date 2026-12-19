/* Spruce - built-in themes and container constructors */
#include "internal.h"

SpTheme sp_theme_dark(void) {
    SpTheme t;
    memset(&t, 0, sizeof(t));
    t.bg = sp_color_hex(0x0F1115, 1.0f);
    t.surface = sp_color_hex(0x181C24, 1.0f);
    t.surface_hover = sp_color_hex(0x212734, 1.0f);
    t.surface_active = sp_color_hex(0x2A3142, 1.0f);
    t.border = sp_color_hex(0x2B3242, 1.0f);
    t.border_strong = sp_color_hex(0x46516A, 1.0f);
    t.text = sp_color_hex(0xE8EBF2, 1.0f);
    t.text_muted = sp_color_hex(0x8A93A8, 1.0f);
    t.accent = sp_color_hex(0x3ECF8E, 1.0f);
    t.accent_hover = sp_color_hex(0x58DBA0, 1.0f);
    t.accent_active = sp_color_hex(0x33B87D, 1.0f);
    t.accent_text = sp_color_hex(0x06130D, 1.0f);
    t.danger = sp_color_hex(0xE5484D, 1.0f);
    t.danger_hover = sp_color_hex(0xF25B60, 1.0f);
    t.shadow = sp_color_hex(0x000000, 0.45f);
    t.track = sp_color_hex(0x252C3A, 1.0f);
    t.selection = sp_color_hex(0x3ECF8E, 0.32f);
    t.focus_ring = sp_color_hex(0x3ECF8E, 0.85f);

    t.radius = 8.0f;
    t.radius_panel = 12.0f;
    t.border_width = 1.0f;
    t.control_height = 36.0f;
    t.padding = 16.0f;
    t.gap = 10.0f;
    t.focus_ring_width = 2.0f;
    return t;
}

SpTheme sp_theme_light(void) {
    SpTheme t;
    memset(&t, 0, sizeof(t));
    t.bg = sp_color_hex(0xF4F5F8, 1.0f);
    t.surface = sp_color_hex(0xFFFFFF, 1.0f);
    t.surface_hover = sp_color_hex(0xEEF1F6, 1.0f);
    t.surface_active = sp_color_hex(0xE2E7EF, 1.0f);
    t.border = sp_color_hex(0xD9DEE8, 1.0f);
    t.border_strong = sp_color_hex(0xB3BDCE, 1.0f);
    t.text = sp_color_hex(0x151A23, 1.0f);
    t.text_muted = sp_color_hex(0x5F6B7E, 1.0f);
    t.accent = sp_color_hex(0x12996A, 1.0f);
    t.accent_hover = sp_color_hex(0x17B07C, 1.0f);
    t.accent_active = sp_color_hex(0x0E7F58, 1.0f);
    t.accent_text = sp_color_hex(0xFFFFFF, 1.0f);
    t.danger = sp_color_hex(0xD93843, 1.0f);
    t.danger_hover = sp_color_hex(0xE5484D, 1.0f);
    t.shadow = sp_color_hex(0x0F172A, 0.14f);
    t.track = sp_color_hex(0xE3E7EE, 1.0f);
    t.selection = sp_color_hex(0x12996A, 0.26f);
    t.focus_ring = sp_color_hex(0x12996A, 0.75f);

    t.radius = 8.0f;
    t.radius_panel = 12.0f;
    t.border_width = 1.0f;
    t.control_height = 36.0f;
    t.padding = 16.0f;
    t.gap = 10.0f;
    t.focus_ring_width = 2.0f;
    return t;
}

SpNode *sp_box_create(SpNode *parent) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_BOX, parent);
    if (!n) return NULL;
    sp__finalize_type_defaults(n);
    return n;
}

SpNode *sp_row_create(SpNode *parent) {
    SpNode *n = sp_box_create(parent);
    if (n) n->layout.direction = SP_DIR_ROW;
    return n;
}

SpNode *sp_column_create(SpNode *parent) {
    SpNode *n = sp_box_create(parent);
    if (n) n->layout.direction = SP_DIR_COLUMN;
    return n;
}

SpNode *sp_panel_create(SpNode *parent) {
    if (!parent) return NULL;
    SpUi *ui = parent->ui;
    SpNode *n = sp__node_alloc(ui, SP_NODE_BOX, parent);
    if (!n) return NULL;
    n->flags |= SP_FLAG_PANEL;
    n->layout.direction = SP_DIR_COLUMN;
    n->layout.pad[0] = n->layout.pad[2] = ui->theme.padding;
    n->layout.pad[1] = n->layout.pad[3] = ui->theme.padding;
    n->layout.gap = ui->theme.gap;
    sp__finalize_type_defaults(n);
    return n;
}
