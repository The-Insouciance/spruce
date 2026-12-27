/* Spruce - Win32 virtual-key codes -> SpKey
 *
 * wParam of WM_KEYDOWN/WM_KEYUP is a virtual-key code. Letters and digits
 * double as their own VK codes; OEM codes are the US-layout positions of the
 * punctuation keys (same assumption the macOS keymap makes about its
 * position-based keycodes). Modifier VKs map onto the shared SpKey codes.
 */
#ifndef SPRUCE_WIN32_KEYMAP_H
#define SPRUCE_WIN32_KEYMAP_H

#include <spruce/event.h>
#include <windows.h>

static SpKey sp_win32_key(WPARAM vk) {
    switch (vk) {
    case 'A': return SP_KEY_A;
    case 'B': return SP_KEY_B;
    case 'C': return SP_KEY_C;
    case 'D': return SP_KEY_D;
    case 'E': return SP_KEY_E;
    case 'F': return SP_KEY_F;
    case 'G': return SP_KEY_G;
    case 'H': return SP_KEY_H;
    case 'I': return SP_KEY_I;
    case 'J': return SP_KEY_J;
    case 'K': return SP_KEY_K;
    case 'L': return SP_KEY_L;
    case 'M': return SP_KEY_M;
    case 'N': return SP_KEY_N;
    case 'O': return SP_KEY_O;
    case 'P': return SP_KEY_P;
    case 'Q': return SP_KEY_Q;
    case 'R': return SP_KEY_R;
    case 'S': return SP_KEY_S;
    case 'T': return SP_KEY_T;
    case 'U': return SP_KEY_U;
    case 'V': return SP_KEY_V;
    case 'W': return SP_KEY_W;
    case 'X': return SP_KEY_X;
    case 'Y': return SP_KEY_Y;
    case 'Z': return SP_KEY_Z;
    case '0': return SP_KEY_0;
    case '1': return SP_KEY_1;
    case '2': return SP_KEY_2;
    case '3': return SP_KEY_3;
    case '4': return SP_KEY_4;
    case '5': return SP_KEY_5;
    case '6': return SP_KEY_6;
    case '7': return SP_KEY_7;
    case '8': return SP_KEY_8;
    case '9': return SP_KEY_9;
    case VK_ESCAPE: return SP_KEY_ESCAPE;
    case VK_RETURN: return SP_KEY_ENTER;
    case VK_TAB: return SP_KEY_TAB;
    case VK_BACK: return SP_KEY_BACKSPACE;
    case VK_DELETE: return SP_KEY_DELETE;
    case VK_INSERT: return SP_KEY_INSERT;
    case VK_SPACE: return SP_KEY_SPACE;
    case VK_LEFT: return SP_KEY_LEFT;
    case VK_RIGHT: return SP_KEY_RIGHT;
    case VK_UP: return SP_KEY_UP;
    case VK_DOWN: return SP_KEY_DOWN;
    case VK_HOME: return SP_KEY_HOME;
    case VK_END: return SP_KEY_END;
    case VK_PRIOR: return SP_KEY_PAGE_UP;
    case VK_NEXT: return SP_KEY_PAGE_DOWN;
    case VK_OEM_MINUS: return SP_KEY_MINUS;
    case VK_OEM_PLUS: return SP_KEY_EQUAL;   /* '=' key on US layouts */
    case VK_OEM_4: return SP_KEY_LEFT_BRACKET;
    case VK_OEM_6: return SP_KEY_RIGHT_BRACKET;
    case VK_OEM_5: return SP_KEY_BACKSLASH;
    case VK_OEM_1: return SP_KEY_SEMICOLON;
    case VK_OEM_7: return SP_KEY_APOSTROPHE;
    case VK_OEM_3: return SP_KEY_GRAVE;
    case VK_OEM_COMMA: return SP_KEY_COMMA;
    case VK_OEM_PERIOD: return SP_KEY_PERIOD;
    case VK_OEM_2: return SP_KEY_SLASH;
    /* numeric keypad (distinct codes; VK_RETURN with the extended-key flag
     * would need lParam, so keypad Enter reports SP_KEY_ENTER) */
    case VK_NUMPAD0: return SP_KEY_KP_0;
    case VK_NUMPAD1: return SP_KEY_KP_1;
    case VK_NUMPAD2: return SP_KEY_KP_2;
    case VK_NUMPAD3: return SP_KEY_KP_3;
    case VK_NUMPAD4: return SP_KEY_KP_4;
    case VK_NUMPAD5: return SP_KEY_KP_5;
    case VK_NUMPAD6: return SP_KEY_KP_6;
    case VK_NUMPAD7: return SP_KEY_KP_7;
    case VK_NUMPAD8: return SP_KEY_KP_8;
    case VK_NUMPAD9: return SP_KEY_KP_9;
    case VK_ADD: return SP_KEY_KP_ADD;
    case VK_SUBTRACT: return SP_KEY_KP_SUBTRACT;
    case VK_MULTIPLY: return SP_KEY_KP_MULTIPLY;
    case VK_DIVIDE: return SP_KEY_KP_DIVIDE;
    case VK_DECIMAL:
    case VK_SEPARATOR: return SP_KEY_KP_DECIMAL;
    case VK_NUMLOCK: return SP_KEY_NUM_LOCK;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: return SP_KEY_SHIFT;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL: return SP_KEY_CTRL;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: return SP_KEY_ALT;
    case VK_LWIN:
    case VK_RWIN: return SP_KEY_SUPER;
    case VK_F1: return SP_KEY_F1;
    case VK_F2: return SP_KEY_F2;
    case VK_F3: return SP_KEY_F3;
    case VK_F4: return SP_KEY_F4;
    case VK_F5: return SP_KEY_F5;
    case VK_F6: return SP_KEY_F6;
    case VK_F7: return SP_KEY_F7;
    case VK_F8: return SP_KEY_F8;
    case VK_F9: return SP_KEY_F9;
    case VK_F10: return SP_KEY_F10;
    case VK_F11: return SP_KEY_F11;
    case VK_F12: return SP_KEY_F12;
    default: return SP_KEY_UNKNOWN;
    }
}

#endif /* SPRUCE_WIN32_KEYMAP_H */
