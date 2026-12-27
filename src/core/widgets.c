/* Spruce - built-in themes and container constructors
 *
 * Deep Forest palette: green-tinted neutrals throughout (no blue-gray).
 * Dark uses a calm forest-green accent; light is anchored on bg E4EAE6 /
 * surface D9E2DC / accent 2D7A56 with hover/active/track derived from that
 * ramp. danger/danger_hover stay a red pair, which keeps accent-vs-danger
 * separation usable under deuteranopia (dE2000 ~15 in light mode vs ~2.5
 * for an orange accent). All text/surface pairs pass WCAG AA.
 */
#include "internal.h"

SpTheme sp_theme_dark(void) {
    SpTheme t;
    memset(&t, 0, sizeof(t));
    t.bg = sp_color_hex(0x0C1210, 1.0f);
    t.surface = sp_color_hex(0x121917, 1.0f);
    t.surface_hover = sp_color_hex(0x1A2420, 1.0f);
    t.surface_active = sp_color_hex(0x222E28, 1.0f);
    t.border = sp_color_hex(0x243029, 1.0f);
    t.border_strong = sp_color_hex(0x3E4F45, 1.0f);
    t.text = sp_color_hex(0xE6EDE9, 1.0f);
    t.text_muted = sp_color_hex(0x8B9C93, 1.0f);
    t.accent = sp_color_hex(0x52B788, 1.0f);
    t.accent_hover = sp_color_hex(0x66C79E, 1.0f);
    t.accent_active = sp_color_hex(0x47A379, 1.0f);
    t.accent_text = sp_color_hex(0x08150E, 1.0f);
    t.danger = sp_color_hex(0xE5484D, 1.0f);
    t.danger_hover = sp_color_hex(0xF25B60, 1.0f);
    t.danger_text = sp_color_hex(0xFFFFFF, 1.0f);
    t.shadow = sp_color_hex(0x000000, 0.45f);
    t.track = sp_color_hex(0x1E2924, 1.0f);
    t.selection = sp_color_hex(0x52B788, 0.32f);
    t.focus_ring = sp_color_hex(0x52B788, 0.85f);

    t.radius = 8.0f;
    t.radius_panel = 12.0f;
    t.border_width = 1.0f;
    t.control_height = 36.0f;
    t.padding = 16.0f;
    t.gap = 10.0f;
    t.focus_ring_width = 2.0f;
    t.header_height = 40.0f;
    return t;
}

SpTheme sp_theme_light(void) {
    SpTheme t;
    memset(&t, 0, sizeof(t));
    t.bg = sp_color_hex(0xE4EAE6, 1.0f);
    t.surface = sp_color_hex(0xD9E2DC, 1.0f);
    t.surface_hover = sp_color_hex(0xCCD8CF, 1.0f);
    t.surface_active = sp_color_hex(0xB8CBBE, 1.0f);
    t.border = sp_color_hex(0xC2CFC7, 1.0f);
    t.border_strong = sp_color_hex(0x93AC9C, 1.0f);
    t.text = sp_color_hex(0x1A241E, 1.0f);
    t.text_muted = sp_color_hex(0x4C5B53, 1.0f);
    t.accent = sp_color_hex(0x2D7A56, 1.0f);
    t.accent_hover = sp_color_hex(0x266E4E, 1.0f);
    t.accent_active = sp_color_hex(0x1F6144, 1.0f);
    t.accent_text = sp_color_hex(0xFFFFFF, 1.0f);
    t.danger = sp_color_hex(0xD93843, 1.0f);
    t.danger_hover = sp_color_hex(0xE5484D, 1.0f);
    t.danger_text = sp_color_hex(0xFFFFFF, 1.0f);
    t.shadow = sp_color_hex(0x0F1D16, 0.14f);
    t.track = sp_color_hex(0xC0D0C7, 1.0f);
    t.selection = sp_color_hex(0x2D7A56, 0.26f);
    t.focus_ring = sp_color_hex(0x2D7A56, 0.75f);

    t.radius = 8.0f;
    t.radius_panel = 12.0f;
    t.border_width = 1.0f;
    t.control_height = 36.0f;
    t.padding = 16.0f;
    t.gap = 10.0f;
    t.focus_ring_width = 2.0f;
    t.header_height = 40.0f;
    return t;
}

SpColor sp_theme_color(const SpTheme *th, SpColorRole role) {
    if (!th) return sp_color_rgb(0, 0, 0);
    switch (role) {
    case SP_COLOR_BG: return th->bg;
    case SP_COLOR_SURFACE: return th->surface;
    case SP_COLOR_SURFACE_HOVER: return th->surface_hover;
    case SP_COLOR_SURFACE_ACTIVE: return th->surface_active;
    case SP_COLOR_BORDER: return th->border;
    case SP_COLOR_BORDER_STRONG: return th->border_strong;
    case SP_COLOR_TEXT: return th->text;
    case SP_COLOR_TEXT_MUTED: return th->text_muted;
    case SP_COLOR_ACCENT: return th->accent;
    case SP_COLOR_ACCENT_HOVER: return th->accent_hover;
    case SP_COLOR_ACCENT_ACTIVE: return th->accent_active;
    case SP_COLOR_ACCENT_TEXT: return th->accent_text;
    case SP_COLOR_DANGER: return th->danger;
    case SP_COLOR_DANGER_HOVER: return th->danger_hover;
    case SP_COLOR_DANGER_TEXT:
        /* custom themes may leave the slot zeroed */
        return th->danger_text.a > 0.0f ? th->danger_text : sp_color_rgb(255, 255, 255);
    case SP_COLOR_SHADOW: return th->shadow;
    case SP_COLOR_TRACK: return th->track;
    case SP_COLOR_SELECTION: return th->selection;
    case SP_COLOR_FOCUS_RING: return th->focus_ring;
    case SP_COLOR_NONE:
    default: return th->text;
    }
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

SpNode *sp_grid_create(SpNode *parent, uint32_t columns) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_GRID, parent);
    if (!n) return NULL;
    n->data.grid.columns = columns < 1 ? 1 : columns;
    n->layout.align = SP_ALIGN_STRETCH;
    n->layout.justify = SP_JUSTIFY_START;
    sp__finalize_type_defaults(n);
    return n;
}

void sp_grid_set_columns(SpNode *grid, uint32_t columns) {
    if (!grid || grid->type != SP_NODE_GRID) return;
    grid->data.grid.columns = columns < 1 ? 1 : columns;
    sp__node_mark_dirty(grid->ui);
}

uint32_t sp_grid_get_columns(const SpNode *grid) {
    return (grid && grid->type == SP_NODE_GRID && grid->data.grid.columns > 0)
               ? grid->data.grid.columns : 1;
}

void sp_grid_set_gaps(SpNode *grid, float column_gap, float row_gap) {
    if (!grid || grid->type != SP_NODE_GRID) return;
    grid->data.grid.col_gap = column_gap < 0.0f ? 0.0f : column_gap;
    grid->data.grid.row_gap = row_gap < 0.0f ? 0.0f : row_gap;
    sp__node_mark_dirty(grid->ui);
}

float sp_grid_get_column_gap(const SpNode *grid) {
    return (grid && grid->type == SP_NODE_GRID) ? grid->data.grid.col_gap : 0.0f;
}

float sp_grid_get_row_gap(const SpNode *grid) {
    return (grid && grid->type == SP_NODE_GRID) ? grid->data.grid.row_gap : 0.0f;
}
