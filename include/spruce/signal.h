/* Spruce - Godot-style signals: connect callbacks to named events on nodes */
#ifndef SPRUCE_SIGNAL_H
#define SPRUCE_SIGNAL_H

#include "spruce/types.h"
#include "spruce/event.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SpNode SpNode;
typedef struct SpUi SpUi;

/* Payload accompanying a pointer-related signal. */
typedef struct SpPointerInfo {
    float x, y;
    SpMouseButton button;
    uint32_t mods;
} SpPointerInfo;

/* Payload accompanying a keyboard signal. */
typedef struct SpKeyInfo {
    SpKey key;
    uint32_t mods;
} SpKeyInfo;

typedef union SpSignalData {
    bool b;
    int64_t i;
    double f;
    const char *str;
    SpVec2 vec2;
    void *ptr;
    uint32_t u32;
    SpPointerInfo pointer;
    SpKeyInfo key;
    SpColor color;
} SpSignalData;

typedef struct SpSignal {
    SpNode *emitter;
    const char *name;
    SpSignalData data;
} SpSignal;

typedef void (*SpSignalFn)(const SpSignal *signal, void *userdata);

/* Handle returned by sp_signal_connect(). Valid until disconnected, the
 * emitter is destroyed, or the UI is destroyed. */
typedef struct SpConnection {
    SpUi *ui;
    uint64_t node_uid;
    uint32_t id;
} SpConnection;

/* Connect `fn` to signal `name` on `emitter`.
 * Fails (returns false) if the node does not declare a signal with that name.
 * `out` is optional. */
SP_API bool sp_signal_connect(SpNode *emitter, const char *name, SpSignalFn fn,
                              void *userdata, SpConnection *out);

/* Disconnect a single connection. Safe to call from inside a signal handler
 * and safe to call more than once. */
SP_API void sp_signal_disconnect(SpConnection connection);

/* Disconnect every handler from `name` (or all signals when name is NULL). */
SP_API void sp_signal_disconnect_all(SpNode *emitter, const char *name);

/* Declare a custom signal name on a node so it can be connected and emitted. */
SP_API bool sp_node_define_signal(SpNode *node, const char *name);

/* True if `node` declares signal `name` (built-in, widget, or custom). */
SP_API bool sp_signal_has(const SpNode *node, const char *name);

/* Emit a signal by name. Returns the number of handlers invoked, or 0 if the
 * node does not declare `name`. */
SP_API uint32_t sp_signal_emit(SpNode *emitter, const char *name, SpSignalData data);

/* Built-in signal names (available on every node) */
#define SP_SIGNAL_DESTROYED       "destroyed"
#define SP_SIGNAL_POINTER_ENTERED "pointer_entered"
#define SP_SIGNAL_POINTER_EXITED  "pointer_exited"
#define SP_SIGNAL_POINTER_DOWN    "pointer_down"
#define SP_SIGNAL_POINTER_UP      "pointer_up"
#define SP_SIGNAL_CLICKED         "clicked"
#define SP_SIGNAL_FOCUS_ENTERED   "focus_entered"
#define SP_SIGNAL_FOCUS_EXITED    "focus_exited"
#define SP_SIGNAL_KEY_DOWN        "key_down"

/* Widget signal names */
#define SP_SIGNAL_PRESSED       "pressed"        /* Button */
#define SP_SIGNAL_TOGGLED       "toggled"        /* Button (toggle mode), Checkbox, Radio, Switch: bool */
#define SP_SIGNAL_VALUE_CHANGED "value_changed"  /* Slider: double */
#define SP_SIGNAL_DRAG_STARTED  "drag_started"   /* Slider, ColorPicker */
#define SP_SIGNAL_DRAG_ENDED    "drag_ended"     /* Slider, ColorPicker */
#define SP_SIGNAL_TEXT_CHANGED  "text_changed"   /* TextInput, SearchBar: const char* */
#define SP_SIGNAL_TEXT_SUBMITTED "text_submitted" /* TextInput: const char* */
#define SP_SIGNAL_SEARCH_SUBMITTED "search_submitted" /* SearchBar: const char* */
#define SP_SIGNAL_CLEARED       "cleared"        /* SearchBar */
#define SP_SIGNAL_SCROLLED      "scrolled"       /* Scroll: SpVec2 offset */
#define SP_SIGNAL_SELECTION_CHANGED "selection_changed" /* RadioGroup: SpNode* selected (or NULL) */
#define SP_SIGNAL_COLOR_CHANGED "color_changed"  /* ColorPicker: SpColor */

/* Convenience initializer for emitting a signal without a payload. */
#define SP_SIGNAL_DATA_NONE ((SpSignalData){ .i = 0 })

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_SIGNAL_H */
