/* Spruce - input events shared by the platform layer and the UI core */
#ifndef SPRUCE_EVENT_H
#define SPRUCE_EVENT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SpKey {
    SP_KEY_UNKNOWN = 0,
    SP_KEY_A, SP_KEY_B, SP_KEY_C, SP_KEY_D, SP_KEY_E, SP_KEY_F, SP_KEY_G,
    SP_KEY_H, SP_KEY_I, SP_KEY_J, SP_KEY_K, SP_KEY_L, SP_KEY_M, SP_KEY_N,
    SP_KEY_O, SP_KEY_P, SP_KEY_Q, SP_KEY_R, SP_KEY_S, SP_KEY_T, SP_KEY_U,
    SP_KEY_V, SP_KEY_W, SP_KEY_X, SP_KEY_Y, SP_KEY_Z,
    SP_KEY_0, SP_KEY_1, SP_KEY_2, SP_KEY_3, SP_KEY_4,
    SP_KEY_5, SP_KEY_6, SP_KEY_7, SP_KEY_8, SP_KEY_9,
    SP_KEY_ESCAPE,
    SP_KEY_ENTER,
    SP_KEY_TAB,
    SP_KEY_BACKSPACE,
    SP_KEY_DELETE,
    SP_KEY_INSERT,
    SP_KEY_SPACE,
    SP_KEY_LEFT,
    SP_KEY_RIGHT,
    SP_KEY_UP,
    SP_KEY_DOWN,
    SP_KEY_HOME,
    SP_KEY_END,
    SP_KEY_PAGE_UP,
    SP_KEY_PAGE_DOWN,
    SP_KEY_MINUS,
    SP_KEY_EQUAL,
    SP_KEY_LEFT_BRACKET,
    SP_KEY_RIGHT_BRACKET,
    SP_KEY_BACKSLASH,
    SP_KEY_SEMICOLON,
    SP_KEY_APOSTROPHE,
    SP_KEY_GRAVE,
    SP_KEY_COMMA,
    SP_KEY_PERIOD,
    SP_KEY_SLASH,
    SP_KEY_SHIFT,
    SP_KEY_CTRL,
    SP_KEY_ALT,
    SP_KEY_SUPER,
    SP_KEY_F1, SP_KEY_F2, SP_KEY_F3, SP_KEY_F4, SP_KEY_F5, SP_KEY_F6,
    SP_KEY_F7, SP_KEY_F8, SP_KEY_F9, SP_KEY_F10, SP_KEY_F11, SP_KEY_F12,
    /* Numeric keypad (distinct from the number row so apps can treat them
     * differently; text events still carry the typed digit/separator). */
    SP_KEY_NUM_LOCK,
    SP_KEY_KP_0, SP_KEY_KP_1, SP_KEY_KP_2, SP_KEY_KP_3, SP_KEY_KP_4,
    SP_KEY_KP_5, SP_KEY_KP_6, SP_KEY_KP_7, SP_KEY_KP_8, SP_KEY_KP_9,
    SP_KEY_KP_ADD,
    SP_KEY_KP_SUBTRACT,
    SP_KEY_KP_MULTIPLY,
    SP_KEY_KP_DIVIDE,
    SP_KEY_KP_DECIMAL,
    SP_KEY_KP_ENTER,
    SP_KEY_COUNT
} SpKey;

typedef enum SpMods {
    SP_MOD_NONE     = 0,
    SP_MOD_SHIFT    = 1u << 0,
    SP_MOD_CTRL     = 1u << 1,
    SP_MOD_ALT      = 1u << 2,
    SP_MOD_SUPER    = 1u << 3,
    SP_MOD_CAPS_LOCK = 1u << 4,
    SP_MOD_NUM_LOCK = 1u << 5
} SpMods;

typedef enum SpMouseButton {
    SP_MOUSE_NONE = -1,
    SP_MOUSE_LEFT = 0,
    SP_MOUSE_RIGHT,
    SP_MOUSE_MIDDLE,
    SP_MOUSE_COUNT
} SpMouseButton;

typedef enum SpEventType {
    SP_EVENT_QUIT = 0,
    SP_EVENT_RESIZE,        /* logical size changed: resize.width/height */
    SP_EVENT_FOCUS,         /* window focus gained/lost: focus.focused */
    SP_EVENT_MODIFIERS,     /* modifier state changed: modifiers.mods */
    SP_EVENT_POINTER_ENTER, /* pointer entered window: pointer.x/y */
    SP_EVENT_POINTER_LEAVE, /* pointer left window */
    SP_EVENT_POINTER_MOVE,  /* pointer.x/y (logical coordinates) */
    SP_EVENT_POINTER_DOWN,  /* button.which/x/y */
    SP_EVENT_POINTER_UP,    /* button.which/x/y */
    SP_EVENT_POINTER_WHEEL, /* wheel.dx/dy, positive = scroll up/left (notches) */
    SP_EVENT_KEY_DOWN,      /* key.code/repeat/mods */
    SP_EVENT_KEY_UP,        /* key.code/mods */
    SP_EVENT_TEXT,          /* text.utf8, null-terminated UTF-8 */
    SP_EVENT_SCALE          /* content scale changed: scale.scale (logical -> px) */
} SpEventType;

typedef struct SpEvent {
    SpEventType type;
    union {
        struct { uint32_t width, height; } resize;
        struct { bool focused; } focus;
        struct { float x, y; } pointer;
        struct { SpMouseButton which; float x, y; } button;
        struct { float dx, dy; float x, y; } wheel;
        struct { SpKey code; bool repeat; uint32_t mods; } key;
        struct { uint32_t mods; } modifiers;
        struct { char utf8[32]; } text;
        struct { float scale; } scale;
    };
} SpEvent;

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_EVENT_H */
