/* Spruce - Label widget */
#include "internal.h"

SpNode *sp_label_create(SpNode *parent, const char *text) {
    if (!parent) return NULL;
    SpNode *n = sp__node_alloc(parent->ui, SP_NODE_LABEL, parent);
    if (!n) return NULL;
    n->data.label.text = sp__strdup(text ? text : "");
    n->data.label.align = SP_TEXT_LEFT;
    sp__finalize_type_defaults(n);
    return n;
}

void sp_label_set_text(SpNode *label, const char *text) {
    if (!label || label->type != SP_NODE_LABEL) return;
    char *copy = sp__strdup(text ? text : "");
    if (!copy) return;
    free(label->data.label.text);
    label->data.label.text = copy;
    sp__node_mark_dirty(label->ui);
}

const char *sp_label_get_text(const SpNode *label) {
    if (!label || label->type != SP_NODE_LABEL || !label->data.label.text) return "";
    return label->data.label.text;
}

void sp_label_set_color(SpNode *label, SpColor color) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.color = color;
    label->data.label.color_set = true;
    label->data.label.color_role = SP_COLOR_NONE; /* explicit color wins */
    sp_ui_request_redraw(label->ui);
}

void sp_label_clear_color(SpNode *label) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.color_set = false;
    label->data.label.color_role = SP_COLOR_NONE;
    sp_ui_request_redraw(label->ui);
}

void sp_label_set_color_role(SpNode *label, SpColorRole role) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.color_role = role;
    if (role != SP_COLOR_NONE) label->data.label.color_set = false;
    sp_ui_request_redraw(label->ui);
}

SpColorRole sp_label_get_color_role(const SpNode *label) {
    return (label && label->type == SP_NODE_LABEL) ? label->data.label.color_role
                                                   : SP_COLOR_NONE;
}

void sp_label_set_font(SpNode *label, SpFont *font) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.font = font;
    sp__node_mark_dirty(label->ui);
}

void sp_label_set_align(SpNode *label, SpTextAlign align) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.align = align;
    sp_ui_request_redraw(label->ui);
}

void sp_label_set_wrap(SpNode *label, bool wrap) {
    if (!label || label->type != SP_NODE_LABEL) return;
    label->data.label.wrap = wrap;
    sp__node_mark_dirty(label->ui);
}

void sp__label_paint(SpNode *n, SpPainter *p, SpUi *ui) {
    SpTheme *th = &ui->theme;
    sp__paint_styled_rect(n, p, n->rect, 0.0f, false, th->surface, th->surface,
                          false, th->border, 0.0f);

    SpFont *font = n->data.label.font ? n->data.label.font : th->font_body;
    if (!font) return;

    SpColor color;
    if (n->data.label.color_role != SP_COLOR_NONE) {
        /* role is resolved at paint time so theme switches apply for free */
        color = sp_theme_color(th, n->data.label.color_role);
    } else if (n->data.label.color_set) {
        color = n->data.label.color;
    } else if (n->parent && n->parent->type == SP_NODE_BUTTON &&
               sp__button_label_color(n->parent, ui, &color)) {
        /* color set by the button variant */
    } else {
        color = th->text;
    }
    if (!sp__node_effective_enabled(n)) color = sp_color_alpha(color, color.a * 0.45f);

    SpRect box = sp__node_content_rect(n);
    sp__text_draw(p, font, box, n->data.label.text ? n->data.label.text : "", color,
                  n->data.label.align, n->data.label.wrap);
}
