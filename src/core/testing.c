/* Spruce - headless testing helpers (find, synthesize, dump, assert) */
#include "internal.h"
#include "spruce/testing.h"

#include <string.h>

/* ---- find ----------------------------------------------------------------- */

SpNode *sp_node_find_by_name(SpNode *root, const char *name) {
    if (!root || !name || !name[0]) return NULL;
    if (!sp__node_alive(root)) return NULL;
    const char *own = root->name ? root->name : "";
    if (strcmp(own, name) == 0) return root;
    for (uint32_t i = 0; i < root->child_count; i++) {
        SpNode *hit = sp_node_find_by_name(root->children[i], name);
        if (hit) return hit;
    }
    return NULL;
}

SpNode *sp_ui_find_node(SpUi *ui, const char *name) {
    return ui ? sp_node_find_by_name(ui->root, name) : NULL;
}

/* ---- synthesize ------------------------------------------------------------ */

SpVec2 sp_node_center(const SpNode *node) {
    if (!node) return sp_vec2(0.0f, 0.0f);
    return sp_vec2(node->rect.x + node->rect.w * 0.5f,
                   node->rect.y + node->rect.h * 0.5f);
}

static void send_pointer(SpUi *ui, SpEventType type, float x, float y) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.button.which = SP_MOUSE_LEFT;
    ev.button.x = x;
    ev.button.y = y;
    sp_ui_handle_event(ui, &ev);
}

bool sp_ui_click(SpUi *ui, SpNode *node) {
    if (!ui || !node || !sp__node_alive(node) || !node->visible || !node->laid_out)
        return false;
    SpVec2 c = sp_node_center(node);
    send_pointer(ui, SP_EVENT_POINTER_MOVE, c.x, c.y);
    send_pointer(ui, SP_EVENT_POINTER_DOWN, c.x, c.y);
    send_pointer(ui, SP_EVENT_POINTER_UP, c.x, c.y);
    return true;
}

void sp_ui_send_key(SpUi *ui, SpKey key, uint32_t mods) {
    if (!ui) return;
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_KEY_DOWN;
    ev.key.code = key;
    ev.key.mods = mods;
    sp_ui_handle_event(ui, &ev);
    ev.type = SP_EVENT_KEY_UP;
    sp_ui_handle_event(ui, &ev);
}

/* Length of the UTF-8 code point starting at `p` (1..4), 0 for a stray
 * continuation/invalid byte. */
static size_t utf8_cp_len(const unsigned char *p) {
    if (p[0] < 0x80u) return 1;
    if ((p[0] & 0xE0u) == 0xC0u) return 2;
    if ((p[0] & 0xF0u) == 0xE0u) return 3;
    if ((p[0] & 0xF8u) == 0xF0u) return 4;
    return 0;
}

void sp_ui_send_text(SpUi *ui, const char *utf8) {
    if (!ui || !utf8) return;
    size_t i = 0;
    while (utf8[i]) {
        char buf[32]; /* SpEvent.text.utf8 capacity: 31 bytes + NUL */
        size_t len = 0;
        while (utf8[i]) {
            size_t cp = utf8_cp_len((const unsigned char *)utf8 + i);
            if (cp == 0) {
                i++; /* skip invalid byte */
                continue;
            }
            if (len + cp > sizeof(buf) - 1) break;
            memcpy(buf + len, utf8 + i, cp);
            len += cp;
            i += cp;
        }
        if (len == 0) break;
        buf[len] = '\0';
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_TEXT;
        memcpy(ev.text.utf8, buf, len + 1);
        sp_ui_handle_event(ui, &ev);
    }
}

/* ---- dump & assert ---------------------------------------------------------- */

static const char *type_name(SpNodeType t) {
    switch (t) {
    case SP_NODE_BOX: return "box";
    case SP_NODE_LABEL: return "label";
    case SP_NODE_BUTTON: return "button";
    case SP_NODE_CHECKBOX: return "checkbox";
    case SP_NODE_SLIDER: return "slider";
    case SP_NODE_TEXT_INPUT: return "text_input";
    case SP_NODE_PROGRESS: return "progress";
    case SP_NODE_SCROLL: return "scroll";
    case SP_NODE_RADIO_GROUP: return "radio_group";
    case SP_NODE_RADIO: return "radio";
    case SP_NODE_SEARCH_BAR: return "search_bar";
    case SP_NODE_COLOR_PICKER: return "color_picker";
    case SP_NODE_SWITCH: return "switch";
    case SP_NODE_SPINNER: return "spinner";
    case SP_NODE_GRID: return "grid";
    default: return "?";
    }
}

static void dump_rec(const SpNode *n, int depth) {
    printf("%*s%-12s '%s' rect=(%.1f, %.1f %.1fx%.1f)%s\n", depth * 2, "",
           type_name(n->type), n->name ? n->name : "", n->rect.x, n->rect.y,
           n->rect.w, n->rect.h, n->visible ? "" : "  [hidden]");
    for (uint32_t i = 0; i < n->child_count; i++)
        dump_rec(n->children[i], depth + 1);
}

void sp_ui_dump_layout(SpUi *ui) {
    if (!ui || !ui->root) return;
    printf("sp_ui_dump_layout (%.0fx%.0f logical):\n", ui->width, ui->height);
    dump_rec(ui->root, 0);
}

#define SP_CHECK_TOL 0.5f

/* `exempt` marks nodes whose own parent scrolls/clips: they intentionally
 * overflow and are skipped. Deeper levels are checked strictly again. */
static void check_rec(SpNode *n, bool exempt, bool *ok) {
    if (!sp__node_alive(n) || !n->visible) return;
    bool own_clip = n->type == SP_NODE_SCROLL || n->layout.clip;
    if (!exempt && !own_clip && n->laid_out) {
        for (uint32_t i = 0; i < n->child_count; i++) {
            SpNode *c = n->children[i];
            if (!sp__node_alive(c) || !c->visible || !c->laid_out) continue;
            SpRect r = n->rect, cr = c->rect;
            if (cr.x < r.x - SP_CHECK_TOL || cr.y < r.y - SP_CHECK_TOL ||
                cr.x + cr.w > r.x + r.w + SP_CHECK_TOL ||
                cr.y + cr.h > r.y + r.h + SP_CHECK_TOL) {
                SP_ERROR("layout: %s '%s' (rect %.1f,%.1f %.1fx%.1f) overflows %s '%s' "
                         "(rect %.1f,%.1f %.1fx%.1f)",
                         type_name(c->type), c->name ? c->name : "",
                         cr.x, cr.y, cr.w, cr.h,
                         type_name(n->type), n->name ? n->name : "",
                         r.x, r.y, r.w, r.h);
                *ok = false;
            }
        }
    }
    for (uint32_t i = 0; i < n->child_count; i++)
        check_rec(n->children[i], own_clip, ok);
}

bool sp_ui_check_layout(SpUi *ui) {
    if (!ui || !ui->root) return true;
    bool ok = true;
    check_rec(ui->root, false, &ok);
    return ok;
}
