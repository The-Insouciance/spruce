/* Spruce - macOS virtual keycode -> SpKey translation table
 *
 * macOS virtual keycodes are hardware-ish positions (kbd-layout independent).
 * Codes not present in SpKey (Insert, F13+, non-US keys) map to
 * SP_KEY_UNKNOWN. Keypad digits/operators map to the dedicated SP_KEY_KP_*
 * codes. This file is included once from macos_window.m; it is not a public
 * header. */
#ifndef SPRUCE_MACOS_KEYMAP_H
#define SPRUCE_MACOS_KEYMAP_H

#include "spruce/event.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef kVK_ANSI_A
/* Standard macOS virtual keycodes (HIToolbox/Events.h) */
#define kVK_ANSI_A 0x00
#define kVK_ANSI_S 0x01
#define kVK_ANSI_D 0x02
#define kVK_ANSI_F 0x03
#define kVK_ANSI_H 0x04
#define kVK_ANSI_G 0x05
#define kVK_ANSI_Z 0x06
#define kVK_ANSI_X 0x07
#define kVK_ANSI_C 0x08
#define kVK_ANSI_V 0x09
#define kVK_ANSI_B 0x0B
#define kVK_ANSI_Q 0x0C
#define kVK_ANSI_W 0x0D
#define kVK_ANSI_E 0x0E
#define kVK_ANSI_R 0x0F
#define kVK_ANSI_Y 0x10
#define kVK_ANSI_T 0x11
#define kVK_ANSI_1 0x12
#define kVK_ANSI_2 0x13
#define kVK_ANSI_3 0x14
#define kVK_ANSI_4 0x15
#define kVK_ANSI_6 0x16
#define kVK_ANSI_5 0x17
#define kVK_ANSI_Equal 0x18
#define kVK_ANSI_9 0x19
#define kVK_ANSI_7 0x1A
#define kVK_ANSI_Minus 0x1B
#define kVK_ANSI_8 0x1C
#define kVK_ANSI_0 0x1D
#define kVK_ANSI_RightBracket 0x1E
#define kVK_ANSI_O 0x1F
#define kVK_ANSI_U 0x20
#define kVK_ANSI_LeftBracket 0x21
#define kVK_ANSI_I 0x22
#define kVK_ANSI_P 0x23
#define kVK_Return 0x24
#define kVK_ANSI_L 0x25
#define kVK_ANSI_J 0x26
#define kVK_ANSI_Quote 0x27
#define kVK_ANSI_K 0x28
#define kVK_ANSI_Semicolon 0x29
#define kVK_ANSI_Backslash 0x2A
#define kVK_ANSI_Comma 0x2B
#define kVK_ANSI_Slash 0x2C
#define kVK_ANSI_N 0x2D
#define kVK_ANSI_M 0x2E
#define kVK_ANSI_Period 0x2F
#define kVK_Tab 0x30
#define kVK_Space 0x31
#define kVK_ANSI_Grave 0x32
#define kVK_Delete 0x33 /* backspace */
#define kVK_Escape 0x35
#define kVK_Command 0x37
#define kVK_Shift 0x38
#define kVK_CapsLock 0x39
#define kVK_Option 0x3A
#define kVK_Control 0x3B
#define kVK_RightShift 0x3C
#define kVK_RightOption 0x3D
#define kVK_RightControl 0x3E
#define kVK_Function 0x3F
#define kVK_F17 0x40
#define kVK_VolumeUp 0x48
#define kVK_VolumeDown 0x49
#define kVK_F18 0x4A
#define kVK_F19 0x4C
#define kVK_F20 0x5A
/* Numeric keypad (Apple HIToolbox/Events.h values; KeypadSeparator does not
 * exist in Events.h - the decimal key is KeypadDecimal). */
#define kVK_ANSI_Keypad0 0x52
#define kVK_ANSI_Keypad1 0x53
#define kVK_ANSI_Keypad2 0x54
#define kVK_ANSI_Keypad3 0x55
#define kVK_ANSI_Keypad4 0x56
#define kVK_ANSI_Keypad5 0x57
#define kVK_ANSI_Keypad6 0x58
#define kVK_ANSI_Keypad7 0x59
#define kVK_ANSI_Keypad8 0x5B
#define kVK_ANSI_Keypad9 0x5C
#define kVK_ANSI_KeypadDecimal 0x41
#define kVK_ANSI_KeypadMultiply 0x43
#define kVK_ANSI_KeypadPlus 0x45
#define kVK_ANSI_KeypadClear 0x47 /* Num Lock / clear */
#define kVK_ANSI_KeypadDivide 0x4B
#define kVK_ANSI_KeypadEnter 0x4C /* keypad enter */
#define kVK_ANSI_KeypadMinus 0x4E
#define kVK_ANSI_KeypadEquals 0x51
#define kVK_F5 0x60
#define kVK_F6 0x61
#define kVK_F7 0x62
#define kVK_F3 0x63
#define kVK_F8 0x64
#define kVK_F9 0x65
#define kVK_F11 0x67
#define kVK_F13 0x69
#define kVK_F16 0x6A
#define kVK_F14 0x6B
#define kVK_F10 0x6D
#define kVK_F12 0x6F
#define kVK_F15 0x71
#define kVK_Help 0x72
#define kVK_Home 0x73
#define kVK_PageUp 0x74
#define kVK_ForwardDelete 0x75
#define kVK_F4 0x76
#define kVK_End 0x77
#define kVK_F2 0x78
#define kVK_PageDown 0x79
#define kVK_F1 0x7A
#define kVK_LeftArrow 0x7B
#define kVK_RightArrow 0x7C
#define kVK_DownArrow 0x7D
#define kVK_UpArrow 0x7E
#endif /* kVK_ANSI_A */

static SpKey sp_macos_key(unsigned short code) {
    switch (code) {
    case kVK_ANSI_A: return SP_KEY_A;
    case kVK_ANSI_B: return SP_KEY_B;
    case kVK_ANSI_C: return SP_KEY_C;
    case kVK_ANSI_D: return SP_KEY_D;
    case kVK_ANSI_E: return SP_KEY_E;
    case kVK_ANSI_F: return SP_KEY_F;
    case kVK_ANSI_G: return SP_KEY_G;
    case kVK_ANSI_H: return SP_KEY_H;
    case kVK_ANSI_I: return SP_KEY_I;
    case kVK_ANSI_J: return SP_KEY_J;
    case kVK_ANSI_K: return SP_KEY_K;
    case kVK_ANSI_L: return SP_KEY_L;
    case kVK_ANSI_M: return SP_KEY_M;
    case kVK_ANSI_N: return SP_KEY_N;
    case kVK_ANSI_O: return SP_KEY_O;
    case kVK_ANSI_P: return SP_KEY_P;
    case kVK_ANSI_Q: return SP_KEY_Q;
    case kVK_ANSI_R: return SP_KEY_R;
    case kVK_ANSI_S: return SP_KEY_S;
    case kVK_ANSI_T: return SP_KEY_T;
    case kVK_ANSI_U: return SP_KEY_U;
    case kVK_ANSI_V: return SP_KEY_V;
    case kVK_ANSI_W: return SP_KEY_W;
    case kVK_ANSI_X: return SP_KEY_X;
    case kVK_ANSI_Y: return SP_KEY_Y;
    case kVK_ANSI_Z: return SP_KEY_Z;
    case kVK_ANSI_0: return SP_KEY_0;
    case kVK_ANSI_1: return SP_KEY_1;
    case kVK_ANSI_2: return SP_KEY_2;
    case kVK_ANSI_3: return SP_KEY_3;
    case kVK_ANSI_4: return SP_KEY_4;
    case kVK_ANSI_5: return SP_KEY_5;
    case kVK_ANSI_6: return SP_KEY_6;
    case kVK_ANSI_7: return SP_KEY_7;
    case kVK_ANSI_8: return SP_KEY_8;
    case kVK_ANSI_9: return SP_KEY_9;
    case kVK_Escape: return SP_KEY_ESCAPE;
    case kVK_Return: return SP_KEY_ENTER;
    case kVK_ANSI_KeypadEnter: return SP_KEY_KP_ENTER;
    case kVK_ANSI_KeypadClear: return SP_KEY_NUM_LOCK;
    case kVK_ANSI_Keypad0: return SP_KEY_KP_0;
    case kVK_ANSI_Keypad1: return SP_KEY_KP_1;
    case kVK_ANSI_Keypad2: return SP_KEY_KP_2;
    case kVK_ANSI_Keypad3: return SP_KEY_KP_3;
    case kVK_ANSI_Keypad4: return SP_KEY_KP_4;
    case kVK_ANSI_Keypad5: return SP_KEY_KP_5;
    case kVK_ANSI_Keypad6: return SP_KEY_KP_6;
    case kVK_ANSI_Keypad7: return SP_KEY_KP_7;
    case kVK_ANSI_Keypad8: return SP_KEY_KP_8;
    case kVK_ANSI_Keypad9: return SP_KEY_KP_9;
    case kVK_ANSI_KeypadPlus: return SP_KEY_KP_ADD;
    case kVK_ANSI_KeypadMinus: return SP_KEY_KP_SUBTRACT;
    case kVK_ANSI_KeypadMultiply: return SP_KEY_KP_MULTIPLY;
    case kVK_ANSI_KeypadDivide: return SP_KEY_KP_DIVIDE;
    case kVK_ANSI_KeypadDecimal: return SP_KEY_KP_DECIMAL;
    case kVK_Tab: return SP_KEY_TAB;
    case kVK_Delete: return SP_KEY_BACKSPACE;
    case kVK_ForwardDelete: return SP_KEY_DELETE;
    case kVK_Space: return SP_KEY_SPACE;
    case kVK_LeftArrow: return SP_KEY_LEFT;
    case kVK_RightArrow: return SP_KEY_RIGHT;
    case kVK_UpArrow: return SP_KEY_UP;
    case kVK_DownArrow: return SP_KEY_DOWN;
    case kVK_Home: return SP_KEY_HOME;
    case kVK_End: return SP_KEY_END;
    case kVK_PageUp: return SP_KEY_PAGE_UP;
    case kVK_PageDown: return SP_KEY_PAGE_DOWN;
    case kVK_ANSI_Minus: return SP_KEY_MINUS;
    case kVK_ANSI_Equal: return SP_KEY_EQUAL;
    case kVK_ANSI_LeftBracket: return SP_KEY_LEFT_BRACKET;
    case kVK_ANSI_RightBracket: return SP_KEY_RIGHT_BRACKET;
    case kVK_ANSI_Backslash: return SP_KEY_BACKSLASH;
    case kVK_ANSI_Semicolon: return SP_KEY_SEMICOLON;
    case kVK_ANSI_Quote: return SP_KEY_APOSTROPHE;
    case kVK_ANSI_Grave: return SP_KEY_GRAVE;
    case kVK_ANSI_Comma: return SP_KEY_COMMA;
    case kVK_ANSI_Period: return SP_KEY_PERIOD;
    case kVK_ANSI_Slash: return SP_KEY_SLASH;
    case kVK_Shift: case kVK_RightShift: return SP_KEY_SHIFT;
    case kVK_Control: case kVK_RightControl: return SP_KEY_CTRL;
    case kVK_Option: case kVK_RightOption: return SP_KEY_ALT;
    case kVK_Command: case kVK_Function: return SP_KEY_SUPER;
    case kVK_CapsLock: return SP_KEY_UNKNOWN; /* reported via SP_MOD_CAPS_LOCK */
    case kVK_F1: return SP_KEY_F1;
    case kVK_F2: return SP_KEY_F2;
    case kVK_F3: return SP_KEY_F3;
    case kVK_F4: return SP_KEY_F4;
    case kVK_F5: return SP_KEY_F5;
    case kVK_F6: return SP_KEY_F6;
    case kVK_F7: return SP_KEY_F7;
    case kVK_F8: return SP_KEY_F8;
    case kVK_F9: return SP_KEY_F9;
    case kVK_F10: return SP_KEY_F10;
    case kVK_F11: return SP_KEY_F11;
    case kVK_F12: return SP_KEY_F12;
    default: return SP_KEY_UNKNOWN;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* SPRUCE_MACOS_KEYMAP_H */
