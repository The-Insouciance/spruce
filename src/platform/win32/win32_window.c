/* Spruce - Win32 window/input backend (user32, VK_KHR_win32_surface)
 *
 * Event semantics mirror the Wayland and macOS backends:
 *   - sizes are logical; pixels = logical * sp_window_get_content_scale().
 *     Scale is the window DPI / 96 (Per-Monitor V2 when available, with a
 *     system-DPI fallback for older Windows and Wine).
 *   - SP_EVENT_POINTER_WHEEL: positive dy = scroll up, positive dx = scroll
 *     left. WM_MOUSEWHEEL/HWHEEL report +/-WHEEL_DELTA (120) per detent,
 *     forwarded as delta/12 = +/-10 per detent, matching the Wayland
 *     backend's axis_value120 scaling.
 *   - key repeat is produced by Windows itself (bit 30 of the WM_KEYDOWN
 *     lParam), so like macOS no software repeat timer is needed.
 *   - WM_SYSKEYDOWN/WM_SYSKEYUP (Alt chords, F10) go through the same
 *     translation; they still reach DefWindowProc so Alt+F4 closes.
 * Text arrives via WM_CHAR as UTF-16 (surrogate pairs handled) -> UTF-8;
 * Control chords and control characters are treated as shortcuts, not text.
 * Full IME composition is not implemented yet, matching the other backends'
 * known text-input gap.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "spruce/platform.h"
#include "spruce/ui.h"

/* SpUi layout and the backend-installed SpWindowOps table (sp_ui_set_window). */
#include "../../core/internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "win32_keymap.h"

struct SpWindow {
    HWND hwnd;
    HINSTANCE hinst;
    uint32_t width, height; /* logical units */
    uint32_t min_w, min_h;  /* minimum content size, logical units (0 = free) */
    float scale;            /* logical -> device pixels */
    bool should_close;
    bool focused;
    bool fullscreen;
    bool pointer_inside;
    double pointer_x, pointer_y; /* logical */
    uint32_t mods;
    SpCursor cursor;
    HCURSOR hcursor;
    bool leave_armed;
    WCHAR pending_high; /* high surrogate waiting for its low half */
    SpUi *pump_ui;

    /* fullscreen bookkeeping (borderless toggle) */
    DWORD saved_style;
    WINDOWPLACEMENT saved_placement;
    bool has_saved_placement;

    /* client-drawn chrome (custom header bar) */
    bool custom_deco;
    char *title; /* UTF-8 cache for sp_window_get_title */
};

/* ---- event helpers --------------------------------------------------------- */

static void feed(SpWindow *w, const SpEvent *ev) {
    if (w->pump_ui) sp_ui_handle_event(w->pump_ui, ev);
}

static void feed_resize_px(SpWindow *w, int px_w, int px_h) {
    float s = w->scale > 0.0f ? w->scale : 1.0f;
    uint32_t lw = (uint32_t)((double)px_w / s + 0.5);
    uint32_t lh = (uint32_t)((double)px_h / s + 0.5);
    uint32_t old_w = w->width, old_h = w->height;
    w->width = lw;
    w->height = lh;
    if (lw != old_w || lh != old_h) {
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_RESIZE;
        ev.resize.width = lw;
        ev.resize.height = lh;
        feed(w, &ev);
    }
}

static void feed_quit(SpWindow *w) {
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_QUIT;
    feed(w, &ev);
}

/* ---- DPI / scale ------------------------------------------------------------ */

typedef UINT(WINAPI *GetDpiForWindowFn)(HWND);

static float scale_for_hwnd(HWND hwnd) {
    static GetDpiForWindowFn dpi_fn; /* Win10 1607+; resolved once */
    UINT dpi = 0;
    if (!dpi_fn) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) dpi_fn = (GetDpiForWindowFn)GetProcAddress(u32, "GetDpiForWindow");
    }
    if (dpi_fn) {
        dpi = dpi_fn(hwnd);
    } else {
        HDC hdc = GetDC(hwnd); /* fallback: GDI LOGPIXELS of the window's DC */
        if (hdc) {
            dpi = (UINT)GetDeviceCaps(hdc, LOGPIXELSX);
            ReleaseDC(hwnd, hdc);
        }
    }
    if (dpi == 0) dpi = 96;
    return (float)dpi / 96.0f;
}

/* Opt into Per-Monitor V2 so WM_DPICHANGED arrives and scale queries track
 * the monitor; resolved dynamically so the binary still loads on older
 * Windows (they keep the virtualized system DPI). */
static void enable_dpi_awareness(void) {
    typedef BOOL(WINAPI * SetCtxFn)(void *);
    typedef BOOL(WINAPI * SetDPIAwareFn)(void);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        SetCtxFn fn = (SetCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn && fn((void *)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) return;
        SetDPIAwareFn legacy = (SetDPIAwareFn)GetProcAddress(u32, "SetProcessDPIAware");
        if (legacy) legacy();
    }
}

/* ---- text helpers ------------------------------------------------------------ */

static WCHAR *utf8_to_utf16(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, NULL, 0);
    if (n <= 0) return NULL;
    WCHAR *out = (WCHAR *)malloc((size_t)n * sizeof(WCHAR));
    if (!out) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, out, n);
    return out;
}

static char *sp__w32_strdup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static void feed_text_utf16(SpWindow *w, const WCHAR *u16, int n16) {
    if (n16 <= 0) return;
    SpEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SP_EVENT_TEXT;
    int n8 = WideCharToMultiByte(CP_UTF8, 0, u16, n16, (char *)ev.text.utf8,
                                 (int)sizeof(ev.text.utf8) - 1, NULL, NULL);
    if (n8 <= 0) return;
    ev.text.utf8[n8] = '\0';
    feed(w, &ev);
}

/* ---- window class ------------------------------------------------------------ */

static const wchar_t *SPRUCE_CLASS = L"SpruceWindow";

static LRESULT CALLBACK spruce_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static bool register_class(HINSTANCE hinst) {
    static bool done;
    if (done) return true;
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = spruce_wnd_proc;
    wc.hInstance = hinst;
    wc.hCursor = NULL; /* WM_SETCURSOR applies the Spruce cursor */
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.lpszClassName = SPRUCE_CLASS;
    if (!RegisterClassExW(&wc)) return false;
    done = true;
    return true;
}

/* ---- modifiers --------------------------------------------------------------- */

static void update_mods(SpWindow *w) {
    uint32_t m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= SP_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= SP_MOD_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) m |= SP_MOD_ALT;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) m |= SP_MOD_SUPER;
    if (GetKeyState(VK_CAPITAL) & 0x0001) m |= SP_MOD_CAPS_LOCK;
    if (GetKeyState(VK_NUMLOCK) & 0x0001) m |= SP_MOD_NUM_LOCK;
    if (m != w->mods) {
        w->mods = m;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_MODIFIERS;
        ev.modifiers.mods = m;
        feed(w, &ev);
    }
}

/* ---- mouse helpers ----------------------------------------------------------- */

static void arm_leave(SpWindow *w) {
    if (w->leave_armed) return;
    TRACKMOUSEEVENT tme;
    memset(&tme, 0, sizeof(tme));
    tme.cbSize = sizeof(tme);
    tme.dwFlags = TME_LEAVE;
    tme.hwndTrack = w->hwnd;
    if (TrackMouseEvent(&tme)) w->leave_armed = true;
}

/* SpEvent is a union: callers must pass the x/y fields of the active member
 * (pointer / button / wheel) so we don't clobber it through another member. */
static void pointer_xy(SpWindow *w, int px_x, int px_y, float *x, float *y) {
    float s = w->scale > 0.0f ? w->scale : 1.0f;
    w->pointer_x = (double)px_x / s;
    w->pointer_y = (double)px_y / s;
    *x = (float)w->pointer_x;
    *y = (float)w->pointer_y;
}

static void client_pos(LPARAM lp, int *px, int *py) {
    *px = (short)LOWORD(lp);
    *py = (short)HIWORD(lp);
}

static void client_pos_from_screen(SpWindow *w, LPARAM lp, int *px, int *py) {
    POINT pt;
    pt.x = (short)LOWORD(lp);
    pt.y = (short)HIWORD(lp);
    ScreenToClient(w->hwnd, &pt);
    *px = pt.x;
    *py = pt.y;
}

/* ---- fullscreen --------------------------------------------------------------- */

static void apply_fullscreen(SpWindow *w, bool fullscreen) {
    if (fullscreen == w->fullscreen) return;
    if (fullscreen) {
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
        w->saved_style = (DWORD)GetWindowLongPtrW(w->hwnd, GWL_STYLE);
        w->saved_placement.length = sizeof(w->saved_placement);
        w->has_saved_placement = GetWindowPlacement(w->hwnd, &w->saved_placement) != FALSE;
        DWORD style = w->saved_style & ~(DWORD)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU |
                                                WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)style);
        SetWindowPos(w->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        w->fullscreen = true;
    } else {
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)w->saved_style);
        if (w->has_saved_placement)
            SetWindowPlacement(w->hwnd, &w->saved_placement);
        else
            SetWindowPos(w->hwnd, NULL, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        w->fullscreen = false;
    }
}

/* ---- client-drawn chrome (custom header bar) ----------------------------------- */

static void apply_custom_decorations(SpWindow *w, bool custom) {
    if (!w->hwnd || w->custom_deco == custom) return;
    w->custom_deco = custom;

    /* preserve the client area across the style change */
    RECT cr;
    GetClientRect(w->hwnd, &cr);
    LONG client_w = cr.right - cr.left;
    LONG client_h = cr.bottom - cr.top;

    /* WS_POPUP drops caption and resize borders; WS_MINIMIZEBOX/WS_MAXIMIZEBOX
     * keep a maximized borderless window inside the work area */
    DWORD style = custom ? (DWORD)(WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
                         : (DWORD)WS_OVERLAPPEDWINDOW;
    SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)style);

    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = client_w;
    rc.bottom = client_h;
    AdjustWindowRectEx(&rc, style, FALSE, (DWORD)GetWindowLongPtrW(w->hwnd, GWL_EXSTYLE));
    SetWindowPos(w->hwnd, NULL, 0, 0, (int)(rc.right - rc.left), (int)(rc.bottom - rc.top),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

/* ---- window procedure --------------------------------------------------------- */

static LRESULT CALLBACK spruce_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SpWindow *w = (SpWindow *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        break;
    }

    case WM_NCHITTEST: {
        /* Borderless windows get manual resize zones; dragging itself is
         * started by the header bar via sp_window_begin_move (HTCAPTION). */
        if (w && w->custom_deco && !w->fullscreen && !IsZoomed(w->hwnd)) {
            POINT pt;
            pt.x = (short)LOWORD(lp); /* screen coordinates */
            pt.y = (short)HIWORD(lp);
            RECT wr;
            if (GetWindowRect(w->hwnd, &wr)) {
                int margin = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                long rx = pt.x - wr.left, ry = pt.y - wr.top;
                long wpx = wr.right - wr.left, hpx = wr.bottom - wr.top;
                bool left = rx < margin, right = rx >= wpx - margin;
                bool top = ry < margin, bottom = ry >= hpx - margin;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }
        }
        break; /* DefWindowProc */
    }

    case WM_CLOSE:
        if (w) {
            w->should_close = true;
            feed_quit(w);
        }
        return 0; /* sp_window_destroy() destroys */

    case WM_SIZE:
        if (w) {
            if (wp == SIZE_MINIMIZED) {
                feed_resize_px(w, 0, 0);
            } else {
                feed_resize_px(w, (int)(unsigned short)LOWORD(lp),
                               (int)(unsigned short)HIWORD(lp));
            }
        }
        return 0;

    case WM_GETMINMAXINFO:
        /* Enforce the logical minimum size (scaled to device pixels, plus
         * the current non-client frame). The message also arrives during
         * creation before GWLP_USERDATA is set: w == NULL then, so the
         * defaults stand. mmi comes prefilled, so editing MinTrackSize and
         * returning 0 keeps every other default. */
        if (w && w->hwnd && (w->min_w > 0 || w->min_h > 0)) {
            MINMAXINFO *mmi = (MINMAXINFO *)lp;
            RECT cr, wr;
            if (GetClientRect(w->hwnd, &cr) && GetWindowRect(w->hwnd, &wr)) {
                int dx = (wr.right - wr.left) - (cr.right - cr.left);
                int dy = (wr.bottom - wr.top) - (cr.bottom - cr.top);
                int min_px_w = (int)(w->min_w * w->scale + 0.5f) + dx;
                int min_px_h = (int)(w->min_h * w->scale + 0.5f) + dy;
                if (min_px_w > mmi->ptMinTrackSize.x) mmi->ptMinTrackSize.x = min_px_w;
                if (min_px_h > mmi->ptMinTrackSize.y) mmi->ptMinTrackSize.y = min_px_h;
            }
            return 0;
        }
        break;

    case WM_DPICHANGED:
        if (w) {
            UINT dpi = LOWORD(wp); /* X dpi in the low word */
            w->scale = (float)dpi / 96.0f;
            RECT *r = (RECT *)lp;
            SetWindowPos(w->hwnd, NULL, r->left, r->top, r->right - r->left,
                         r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_SCALE;
            ev.scale.scale = w->scale;
            feed(w, &ev); /* WM_SIZE follows with the new logical size */
        }
        return 0;

    case WM_SETFOCUS:
        if (w) {
            w->focused = true;
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_FOCUS;
            ev.focus.focused = true;
            feed(w, &ev);
        }
        return 0;

    case WM_KILLFOCUS:
        if (w) {
            w->focused = false;
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_FOCUS;
            ev.focus.focused = false;
            feed(w, &ev);
        }
        return 0;

    case WM_MOUSEMOVE: {
        if (!w) break;
        if (!w->pointer_inside) {
            w->pointer_inside = true;
            arm_leave(w);
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_POINTER_ENTER;
            int px, py;
            client_pos(lp, &px, &py);
            pointer_xy(w, px, py, &ev.pointer.x, &ev.pointer.y);
            feed(w, &ev);
        }
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_POINTER_MOVE;
        int px, py;
        client_pos(lp, &px, &py);
        pointer_xy(w, px, py, &ev.pointer.x, &ev.pointer.y);
        feed(w, &ev);
        return 0;
    }

    case WM_MOUSELEAVE:
        if (w) {
            w->pointer_inside = false;
            w->leave_armed = false;
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_POINTER_LEAVE;
            feed(w, &ev);
        }
        return 0;

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        if (!w) break;
        bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN;
        SpMouseButton which = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP)
                                  ? SP_MOUSE_LEFT
                                  : ((msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP)
                                         ? SP_MOUSE_RIGHT
                                         : SP_MOUSE_MIDDLE);
        /* Capture while a button is held so drags keep feeding moves when the
         * pointer leaves the client area (macOS gives the same via
         * mouseDragged); release when nothing is pressed. */
        if (down)
            SetCapture(hwnd);
        else if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)))
            ReleaseCapture();
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = down ? SP_EVENT_POINTER_DOWN : SP_EVENT_POINTER_UP;
        ev.button.which = which;
        int px, py;
        client_pos(lp, &px, &py);
        pointer_xy(w, px, py, &ev.button.x, &ev.button.y);
        feed(w, &ev);
        return 0;
    }

    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        if (!w) break;
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_POINTER_WHEEL;
        float delta = (float)(short)HIWORD(wp) / 12.0f; /* 120/detent -> 10/detent */
        ev.wheel.dy = msg == WM_MOUSEWHEEL ? delta : 0.0f;
        ev.wheel.dx = msg == WM_MOUSEHWHEEL ? -delta : 0.0f; /* +dx = scroll left */
        int px, py;
        client_pos_from_screen(w, lp, &px, &py);
        pointer_xy(w, px, py, &ev.wheel.x, &ev.wheel.y);
        feed(w, &ev);
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (w) {
            update_mods(w);
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_KEY_DOWN;
            ev.key.code = sp_win32_key(wp);
            ev.key.repeat = (lp & (1u << 30)) != 0; /* KF_REPEAT */
            ev.key.mods = w->mods;
            if (ev.key.code != SP_KEY_UNKNOWN) feed(w, &ev);
        }
        break; /* DefWindowProc: Alt+F4 -> WM_CLOSE, menu mnemonics */

    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (w) {
            SpEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SP_EVENT_KEY_UP;
            ev.key.code = sp_win32_key(wp);
            ev.key.mods = w->mods;
            if (ev.key.code != SP_KEY_UNKNOWN) feed(w, &ev);
            update_mods(w);
        }
        break;

    case WM_CHAR: {
        if (!w) break;
        WCHAR u16 = (WCHAR)wp;
        if (u16 < 0x20 || u16 == 0x7F) { /* control chord / Enter / Tab */
            w->pending_high = 0;
            return 0;
        }
        if (u16 >= 0xD800 && u16 <= 0xDBFF) { /* high surrogate: wait */
            w->pending_high = u16;
            return 0;
        }
        if (u16 >= 0xDC00 && u16 <= 0xDFFF) { /* low surrogate */
            if (!w->pending_high) return 0;
            WCHAR pair[2] = { w->pending_high, u16 };
            w->pending_high = 0;
            feed_text_utf16(w, pair, 2);
            return 0;
        }
        w->pending_high = 0;
        feed_text_utf16(w, &u16, 1);
        return 0;
    }

    case WM_SETCURSOR:
        if (w && LOWORD(lp) == HTCLIENT) {
            SetCursor(w->hcursor ? w->hcursor : LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_ERASEBKGND:
        return 1; /* the renderer repaints every frame; no flicker fill */

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        EndPaint(hwnd, &ps);
        return 0;
    }

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---- public API --------------------------------------------------------------- */

SpWindow *sp_window_create(const char *title, uint32_t width, uint32_t height) {
    if (width == 0) width = 800;
    if (height == 0) height = 600;
    enable_dpi_awareness();

    SpWindow *w = (SpWindow *)calloc(1, sizeof(SpWindow));
    if (!w) return NULL;
    w->hinst = GetModuleHandleW(NULL);
    w->scale = 1.0f; /* corrected after the window exists */
    w->cursor = SP_CURSOR_DEFAULT;

    if (!register_class(w->hinst)) {
        free(w);
        return NULL;
    }

    WCHAR *wtitle = utf8_to_utf16(title ? title : "Spruce");
    if (!wtitle) {
        free(w);
        return NULL;
    }

    /* Client area = logical size at the (assumed) current scale; the window
     * lands on a monitor, then the frame is re-fit to its real DPI. */
    RECT rc;
    rc.left = 0;
    rc.top = 0;
    rc.right = (LONG)width;
    rc.bottom = (LONG)height;
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    w->hwnd = CreateWindowExW(0, SPRUCE_CLASS, wtitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                              CW_USEDEFAULT, (int)(rc.right - rc.left),
                              (int)(rc.bottom - rc.top), NULL, NULL, w->hinst, w);
    free(wtitle);
    if (!w->hwnd) {
        free(w);
        return NULL;
    }

    w->scale = scale_for_hwnd(w->hwnd);
    rc.left = 0;
    rc.top = 0;
    rc.right = (LONG)(width * w->scale);
    rc.bottom = (LONG)(height * w->scale);
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(w->hwnd, NULL, 0, 0, (int)(rc.right - rc.left), (int)(rc.bottom - rc.top),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    w->width = width;
    w->height = height;
    w->title = sp__w32_strdup(title ? title : "Spruce");

    ShowWindow(w->hwnd, SW_SHOW);
    return w;
}

void sp_window_destroy(SpWindow *w) {
    if (!w) return;
    if (w->hwnd) DestroyWindow(w->hwnd);
    free(w->title);
    free(w);
}

bool sp_window_should_close(const SpWindow *win) {
    if (!win) return true;
    return win->should_close;
}

void sp_window_request_close(SpWindow *win) {
    if (!win || !win->hwnd) return;
    PostMessageW(win->hwnd, WM_CLOSE, 0, 0);
}

void sp_window_get_size(const SpWindow *win, uint32_t *width, uint32_t *height) {
    if (!win) {
        if (width) *width = 0;
        if (height) *height = 0;
        return;
    }
    if (width) *width = win->width;
    if (height) *height = win->height;
}

float sp_window_get_content_scale(const SpWindow *win) {
    if (!win || !win->hwnd) return 1.0f;
    return scale_for_hwnd(win->hwnd);
}

bool sp_window_native_surface(const SpWindow *win, SpNativeSurfaceType *type, void **display,
                              void **surface) {
    if (!win || !win->hwnd) return false;
    if (type) *type = SP_NATIVE_WIN32;
    if (display) *display = (void *)win->hinst;
    if (surface) *surface = (void *)win->hwnd;
    return true;
}

void sp_window_set_cursor(SpWindow *win, SpCursor cursor) {
    if (!win || win->cursor == cursor) return;
    win->cursor = cursor;
    switch (cursor) {
    case SP_CURSOR_POINTER: win->hcursor = LoadCursorW(NULL, (LPCWSTR)IDC_HAND); break;
    case SP_CURSOR_TEXT: win->hcursor = LoadCursorW(NULL, (LPCWSTR)IDC_IBEAM); break;
    case SP_CURSOR_CROSSHAIR: win->hcursor = LoadCursorW(NULL, (LPCWSTR)IDC_CROSS); break;
    case SP_CURSOR_DEFAULT: win->hcursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW); break;
    }
    if (win->pointer_inside && win->hwnd) SetCursor(win->hcursor);
}

void sp_window_set_title(SpWindow *win, const char *title) {
    if (!win || !win->hwnd || !title) return;
    WCHAR *wtitle = utf8_to_utf16(title);
    if (!wtitle) return;
    SetWindowTextW(win->hwnd, wtitle);
    free(wtitle);
    free(win->title);
    win->title = sp__w32_strdup(title);
}

void sp_window_set_min_size(SpWindow *win, uint32_t min_width, uint32_t min_height) {
    if (!win || !win->hwnd) return;
    win->min_w = min_width;
    win->min_h = min_height;
    /* clamp the current window size right away (WM_GETMINMAXINFO only
     * constrains future interactive resizes) */
    RECT cr, wr;
    if (min_width == 0 && min_height == 0) return;
    if (GetClientRect(win->hwnd, &cr) && GetWindowRect(win->hwnd, &wr)) {
        int dx = (wr.right - wr.left) - (cr.right - cr.left);
        int dy = (wr.bottom - wr.top) - (cr.bottom - cr.top);
        int min_px_w = (int)(min_width * win->scale + 0.5f) + dx;
        int min_px_h = (int)(min_height * win->scale + 0.5f) + dy;
        int wd = wr.right - wr.left, ht = wr.bottom - wr.top;
        if (wd < min_px_w || ht < min_px_h)
            SetWindowPos(win->hwnd, NULL, 0, 0, wd < min_px_w ? min_px_w : wd,
                         ht < min_px_h ? min_px_h : ht,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void sp_window_iconify(SpWindow *win) {
    if (!win || !win->hwnd) return;
    ShowWindow(win->hwnd, SW_MINIMIZE);
}

void sp_window_set_maximized(SpWindow *win, bool maximized) {
    if (!win || !win->hwnd) return;
    BOOL zoomed = IsZoomed(win->hwnd);
    if (maximized && !zoomed)
        ShowWindow(win->hwnd, SW_MAXIMIZE);
    else if (!maximized && zoomed)
        ShowWindow(win->hwnd, SW_RESTORE);
}

void sp_window_set_fullscreen(SpWindow *win, bool fullscreen) {
    if (!win || !win->hwnd) return;
    apply_fullscreen(win, fullscreen);
}

bool sp_window_is_maximized(const SpWindow *win) {
    return win && win->hwnd && !win->fullscreen ? IsZoomed(win->hwnd) != FALSE : false;
}

const char *sp_window_get_title(const SpWindow *win) {
    return win ? win->title : NULL;
}

void sp_window_set_custom_decorations(SpWindow *win, bool custom) {
    if (!win) return;
    apply_custom_decorations(win, custom);
}

bool sp_window_get_custom_decorations(const SpWindow *win) {
    return win ? win->custom_deco : false;
}

void sp_window_begin_move(SpWindow *win) {
    if (!win || !win->hwnd) return;
    /* enter the system move loop as if the user grabbed the caption; only
     * meaningful while the left button is held (header-bar drag) */
    if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
    POINT pt;
    GetCursorPos(&pt);
    PostMessageW(win->hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(pt.x, pt.y));
}

/* ---- window-op table for header bars (sp_ui_set_window) ------------------------ */

static const SpWindowOps sp__w32_window_ops = {
    .begin_move = sp_window_begin_move,
    .is_maximized = sp_window_is_maximized,
    .set_maximized = sp_window_set_maximized,
    .request_close = sp_window_request_close,
    .iconify = sp_window_iconify,
    .get_title = sp_window_get_title,
};

void sp_ui_set_window(SpUi *ui, SpWindow *window) {
    if (!ui) return;
    ui->window = window;
    ui->win_ops = window ? &sp__w32_window_ops : NULL;
}

void sp_window_pump(SpWindow *w, SpUi *ui, int timeout_ms) {
    if (!w) return;
    w->pump_ui = ui;
    /* Wait up to timeout_ms for input (-1 = block, 0 = poll), then drain
     * everything currently queued. TranslateMessage synthesizes WM_CHAR
     * from WM_KEYDOWN; the queue is empty once PeekMessage reports so. */
    DWORD timeout = timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms;
    MsgWaitForMultipleObjects(0, NULL, FALSE, timeout, QS_ALLINPUT);
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    w->pump_ui = NULL;
}
