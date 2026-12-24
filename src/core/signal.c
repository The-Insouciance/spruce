/* Spruce - signals (Godot-style named events on nodes) */
#include "internal.h"

static const char *const base_signals[] = {
    SP_SIGNAL_DESTROYED,
    SP_SIGNAL_POINTER_ENTERED,
    SP_SIGNAL_POINTER_EXITED,
    SP_SIGNAL_POINTER_DOWN,
    SP_SIGNAL_POINTER_UP,
    SP_SIGNAL_CLICKED,
    SP_SIGNAL_FOCUS_ENTERED,
    SP_SIGNAL_FOCUS_EXITED,
    SP_SIGNAL_KEY_DOWN
};

static const char *const button_signals[] = { SP_SIGNAL_PRESSED, SP_SIGNAL_TOGGLED };
static const char *const checkbox_signals[] = { SP_SIGNAL_TOGGLED };
static const char *const radio_signals[] = { SP_SIGNAL_TOGGLED };
static const char *const radio_group_signals[] = { SP_SIGNAL_SELECTION_CHANGED };
static const char *const switch_signals[] = { SP_SIGNAL_TOGGLED };
static const char *const searchbar_signals[] = {
    SP_SIGNAL_TEXT_CHANGED, SP_SIGNAL_SEARCH_SUBMITTED, SP_SIGNAL_CLEARED
};
static const char *const colorpicker_signals[] = {
    SP_SIGNAL_COLOR_CHANGED, SP_SIGNAL_DRAG_STARTED, SP_SIGNAL_DRAG_ENDED
};
static const char *const slider_signals[] = {
    SP_SIGNAL_VALUE_CHANGED, SP_SIGNAL_DRAG_STARTED, SP_SIGNAL_DRAG_ENDED
};
static const char *const textinput_signals[] = { SP_SIGNAL_TEXT_CHANGED, SP_SIGNAL_TEXT_SUBMITTED };
static const char *const scroll_signals[] = { SP_SIGNAL_SCROLLED };

static bool name_in_list(const char *name, const char *const *list, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (strcmp(name, list[i]) == 0) return true;
    return false;
}

static void widget_signals(SpNodeType type, const char *const **out, size_t *n) {
    switch (type) {
    case SP_NODE_BUTTON: *out = button_signals; *n = sizeof(button_signals) / sizeof(button_signals[0]); break;
    case SP_NODE_CHECKBOX: *out = checkbox_signals; *n = sizeof(checkbox_signals) / sizeof(checkbox_signals[0]); break;
    case SP_NODE_RADIO: *out = radio_signals; *n = sizeof(radio_signals) / sizeof(radio_signals[0]); break;
    case SP_NODE_RADIO_GROUP: *out = radio_group_signals; *n = sizeof(radio_group_signals) / sizeof(radio_group_signals[0]); break;
    case SP_NODE_SWITCH: *out = switch_signals; *n = sizeof(switch_signals) / sizeof(switch_signals[0]); break;
    case SP_NODE_SEARCH_BAR: *out = searchbar_signals; *n = sizeof(searchbar_signals) / sizeof(searchbar_signals[0]); break;
    case SP_NODE_COLOR_PICKER: *out = colorpicker_signals; *n = sizeof(colorpicker_signals) / sizeof(colorpicker_signals[0]); break;
    case SP_NODE_SLIDER: *out = slider_signals; *n = sizeof(slider_signals) / sizeof(slider_signals[0]); break;
    case SP_NODE_TEXT_INPUT: *out = textinput_signals; *n = sizeof(textinput_signals) / sizeof(textinput_signals[0]); break;
    case SP_NODE_SCROLL: *out = scroll_signals; *n = sizeof(scroll_signals) / sizeof(scroll_signals[0]); break;
    default: *out = NULL; *n = 0; break;
    }
}

static bool hub_has_defined(const SpSignalHub *hub, const char *name) {
    if (!hub) return false;
    for (uint32_t i = 0; i < hub->defined_count; i++)
        if (strcmp(hub->defined[i], name) == 0) return true;
    return false;
}

static bool signal_known(const SpNode *node, const char *name) {
    if (!node || !name) return false;
    if (name_in_list(name, base_signals, sizeof(base_signals) / sizeof(base_signals[0])))
        return true;
    const char *const *list;
    size_t n;
    widget_signals(node->type, &list, &n);
    if (name_in_list(name, list, n)) return true;
    return hub_has_defined(node->signals, name);
}

/* ---- hub registry (uid -> hub) ------------------------------------------- */

void sp__hub_register(SpUi *ui, uint64_t uid, SpSignalHub *hub) {
    if (ui->hub_count == ui->hub_cap) {
        uint32_t nc = ui->hub_cap ? ui->hub_cap * 2 : 16;
        SpHubEntry *ne = (SpHubEntry *)realloc(ui->hubs, nc * sizeof(SpHubEntry));
        if (!ne) return;
        ui->hubs = ne;
        ui->hub_cap = nc;
    }
    ui->hubs[ui->hub_count].uid = uid;
    ui->hubs[ui->hub_count].hub = hub;
    ui->hub_count++;
}

void sp__hub_unregister(SpUi *ui, uint64_t uid) {
    if (!ui) return;
    for (uint32_t i = 0; i < ui->hub_count; i++) {
        if (ui->hubs[i].uid == uid) {
            ui->hubs[i] = ui->hubs[ui->hub_count - 1];
            ui->hub_count--;
            return;
        }
    }
}

SpSignalHub *sp__hub_find(SpUi *ui, uint64_t uid) {
    if (!ui) return NULL;
    for (uint32_t i = 0; i < ui->hub_count; i++)
        if (ui->hubs[i].uid == uid) return ui->hubs[i].hub;
    return NULL;
}

/* ---- hub lifecycle -------------------------------------------------------- */

static void hub_compact(SpSignalHub *hub) {
    uint32_t w = 0;
    for (uint32_t i = 0; i < hub->count; i++) {
        if (hub->slots[i].dead) {
            free(hub->slots[i].name);
            continue;
        }
        if (w != i) hub->slots[w] = hub->slots[i];
        w++;
    }
    hub->count = w;
}

static void hub_maybe_free(SpSignalHub *hub) {
    if (!hub) return;
    if (hub->owner_alive || hub->refs > 0 || hub->emit_depth > 0) return;
    hub_compact(hub);
    for (uint32_t i = 0; i < hub->count; i++) free(hub->slots[i].name);
    for (uint32_t i = 0; i < hub->defined_count; i++) free(hub->defined[i]);
    free(hub->defined);
    free(hub->slots);
    free(hub);
}

static SpSignalHub *hub_ensure(SpNode *node) {
    if (node->signals) return node->signals;
    SpSignalHub *hub = (SpSignalHub *)calloc(1, sizeof(SpSignalHub));
    if (!hub) return NULL;
    hub->owner_alive = true;
    node->signals = hub;
    sp__hub_register(node->ui, node->uid, hub);
    return hub;
}

void sp__signal_node_destroy(SpNode *node) {
    SpSignalHub *hub = node->signals;
    if (!hub) return;
    hub->owner_alive = false;
    sp__hub_unregister(node->ui, node->uid);
    node->signals = NULL;
    hub_maybe_free(hub);
}

/* ---- public API ----------------------------------------------------------- */

bool sp_signal_has(const SpNode *node, const char *name) {
    return signal_known(node, name);
}

bool sp_node_define_signal(SpNode *node, const char *name) {
    if (!node || !name || !name[0]) return false;
    if (signal_known(node, name)) return true;
    SpSignalHub *hub = hub_ensure(node);
    if (!hub) return false;
    if (hub->defined_count == hub->defined_cap) {
        uint32_t nc = hub->defined_cap ? hub->defined_cap * 2 : 4;
        char **nd = (char **)realloc(hub->defined, nc * sizeof(char *));
        if (!nd) return false;
        hub->defined = nd;
        hub->defined_cap = nc;
    }
    char *copy = sp__strdup(name);
    if (!copy) return false;
    hub->defined[hub->defined_count++] = copy;
    return true;
}

bool sp_signal_connect(SpNode *emitter, const char *name, SpSignalFn fn, void *userdata,
                       SpConnection *out) {
    if (!emitter || !name || !fn) return false;
    if (!signal_known(emitter, name)) {
        SP_ERROR("unknown signal '%s' on node '%s' (type %d)", name,
                 emitter->name ? emitter->name : "?", (int)emitter->type);
        return false;
    }
    SpSignalHub *hub = hub_ensure(emitter);
    if (!hub) return false;
    if (hub->emit_depth == 0) hub_compact(hub);

    SpConnSlot *slot = NULL;
    if (hub->count == hub->cap) {
        uint32_t nc = hub->cap ? hub->cap * 2 : 4;
        SpConnSlot *ns = (SpConnSlot *)realloc(hub->slots, nc * sizeof(SpConnSlot));
        if (!ns) return false;
        hub->slots = ns;
        hub->cap = nc;
    }
    slot = &hub->slots[hub->count++];
    memset(slot, 0, sizeof(*slot));
    slot->id = ++hub->next_id;
    if (slot->id == 0) slot->id = ++hub->next_id;
    slot->name = sp__strdup(name);
    slot->fn = fn;
    slot->userdata = userdata;
    slot->dead = false;

    if (out) {
        out->ui = emitter->ui;
        out->node_uid = emitter->uid;
        out->id = slot->id;
    }
    return true;
}

void sp_signal_disconnect(SpConnection conn) {
    if (!conn.ui || conn.id == 0) return;
    SpSignalHub *hub = sp__hub_find(conn.ui, conn.node_uid);
    if (!hub) return;
    for (uint32_t i = 0; i < hub->count; i++) {
        if (hub->slots[i].id == conn.id) {
            hub->slots[i].dead = true;
            hub->slots[i].userdata = NULL;
            break;
        }
    }
    if (hub->emit_depth == 0) hub_maybe_free(hub);
}

void sp_signal_disconnect_all(SpNode *emitter, const char *name) {
    if (!emitter || !emitter->signals) return;
    SpSignalHub *hub = emitter->signals;
    for (uint32_t i = 0; i < hub->count; i++) {
        if (!name || strcmp(hub->slots[i].name, name) == 0) {
            hub->slots[i].dead = true;
            hub->slots[i].userdata = NULL;
        }
    }
    if (hub->emit_depth == 0) hub_compact(hub);
}

uint32_t sp__signal_emit(SpNode *node, const char *name, SpSignalData data) {
    if (!node || !name) return 0;
    if (!signal_known(node, name)) return 0;
    SpSignalHub *hub = node->signals;
    if (!hub || hub->count == 0) return 0;
    if (!hub->owner_alive) return 0;
    if (hub->emit_depth == 0) hub_compact(hub);

    SpSignal sig;
    sig.emitter = node;
    sig.name = name;
    sig.data = data;

    hub->emit_depth++;
    hub->refs++;
    uint32_t snapshot = hub->count;
    uint32_t invoked = 0;
    for (uint32_t i = 0; i < snapshot; i++) {
        if (!hub->owner_alive) break;
        SpConnSlot *slot = &hub->slots[i];
        if (slot->dead || strcmp(slot->name, name) != 0) continue;
        SpSignalFn fn = slot->fn;
        void *ud = slot->userdata;
        fn(&sig, ud);
        invoked++;
    }
    hub->refs--;
    hub->emit_depth--;
    if (hub->emit_depth == 0) hub_compact(hub);
    hub_maybe_free(hub);
    return invoked;
}

uint32_t sp_signal_emit(SpNode *emitter, const char *name, SpSignalData data) {
    return sp__signal_emit(emitter, name, data);
}
