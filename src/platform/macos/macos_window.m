/* Spruce - macOS window/input backend (AppKit, CAMetalLayer, NSCursor)
 *
 * Event semantics mirror the Wayland backend:
 *   - sizes are logical (points); pixels = points * sp_window_get_content_scale()
 *   - SP_EVENT_POINTER_WHEEL: positive dy = scroll up, positive dx = scroll
 *     left. AppKit's scrollingDelta already reports positive = up/left, so
 *     deltas pass through; AppKit "precise" (trackpad) deltas are line-scaled
 *     like the wl_fixed values the Wayland backend forwards (~10 per notch).
 *   - key repeat is produced by macOS itself (repeated keyDown events), so
 *     unlike Wayland no software repeat timer is needed.
 * Text arrives via SP_EVENT_TEXT (ev.characters, UTF-8, composed with
 * Shift/Alt); Command/Control chords are treated as shortcuts, not text.
 * Full IME (NSTextInputClient) is not implemented yet, matching the
 * Wayland backend's known text-input gap.
 */
#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

#include "spruce/platform.h"
#include "spruce/ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct SpWindow {
    /* ObjC objects held with +1 via __bridge_retained (see create/destroy) */
    void *window;   /* NSWindow* */
    void *view;     /* SpSpruceView* */
    void *delegate; /* SpSpruceWindowDelegate* */

    uint32_t width, height; /* logical points */
    bool should_close;
    bool focused;
    bool fullscreen;
    bool pointer_inside;
    double pointer_x, pointer_y;
    uint32_t mods;
    SpCursor cursor;
    SpUi *pump_ui;
};

static void feed(SpWindow *w, const SpEvent *ev) {
    if (w->pump_ui) sp_ui_handle_event(w->pump_ui, ev);
}

static void feed_resize(SpWindow *w, uint32_t width, uint32_t height) {
    uint32_t old_w = w->width, old_h = w->height;
    w->width = width;
    w->height = height;
    if (width != old_w || height != old_h) {
        SpEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SP_EVENT_RESIZE;
        ev.resize.width = width;
        ev.resize.height = height;
        feed(w, &ev);
    }
}

/* ---- macOS virtual keycodes -> SpKey --------------------------------------- */

#include "macos_keymap.h"

static uint32_t mods_from_flags(NSEventModifierFlags f) {
    uint32_t m = 0;
    if (f & NSEventModifierFlagShift) m |= SP_MOD_SHIFT;
    if (f & NSEventModifierFlagControl) m |= SP_MOD_CTRL;
    if (f & NSEventModifierFlagOption) m |= SP_MOD_ALT;
    if (f & NSEventModifierFlagCommand) m |= SP_MOD_SUPER;
    if (f & NSEventModifierFlagCapsLock) m |= SP_MOD_CAPS_LOCK;
    if (f & NSEventModifierFlagNumericPad) m |= SP_MOD_NUM_LOCK;
    return m;
}

/* ---- event-receiving view (layer-backed, CAMetalLayer) ---------------------- */

@interface SpSpruceView : NSView
@end

@interface SpSpruceWindowDelegate : NSObject <NSWindowDelegate>
@end

@implementation SpSpruceView {
    struct SpWindow *spWin; /* set after the C struct exists; not retained */
}

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.wantsLayer = YES;
        NSTrackingAreaOptions opts = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                     NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect;
        [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                           options:opts
                                                             owner:self
                                                          userInfo:nil]];
    }
    return self;
}

- (CALayer *)makeBackingLayer {
    return [CAMetalLayer layer];
}

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (BOOL)isFlipped {
    return NO; /* AppKit geometry stays bottom-up; events convert to top-down */
}

- (void)setSpWin:(struct SpWindow *)w {
    spWin = w;
}

/* Clear the back pointer before the C struct is freed (window teardown). */
- (void)detachSpWin {
    spWin = NULL;
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *ta in self.trackingAreas) [self removeTrackingArea:ta];
    NSTrackingAreaOptions opts = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited |
                                 NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect;
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds
                                                       options:opts
                                                         owner:self
                                                      userInfo:nil]];
}

- (void)mouseMoved:(NSEvent *)ev      { [self pointerMove:ev]; }
- (void)mouseDragged:(NSEvent *)ev    { [self pointerMove:ev]; }
- (void)rightMouseDragged:(NSEvent *)ev { [self pointerMove:ev]; }
- (void)otherMouseDragged:(NSEvent *)ev { [self pointerMove:ev]; }

- (void)pointerMove:(NSEvent *)ev {
    if (!spWin) return;
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    spWin->pointer_x = p.x;
    spWin->pointer_y = self.bounds.size.height - p.y;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_POINTER_MOVE;
    e.pointer.x = (float)spWin->pointer_x;
    e.pointer.y = (float)spWin->pointer_y;
    feed(spWin, &e);
}

- (void)mouseEntered:(NSEvent *)ev {
    if (!spWin) return;
    (void)ev;
    spWin->pointer_inside = true;
    [self pointerMove:ev];
}

- (void)mouseExited:(NSEvent *)ev {
    if (!spWin) return;
    (void)ev;
    spWin->pointer_inside = false;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_POINTER_LEAVE;
    feed(spWin, &e);
}

- (void)mouseDown:(NSEvent *)ev    { [self button:ev which:SP_MOUSE_LEFT down:YES]; }
- (void)mouseUp:(NSEvent *)ev      { [self button:ev which:SP_MOUSE_LEFT down:NO]; }
- (void)rightMouseDown:(NSEvent *)ev { [self button:ev which:SP_MOUSE_RIGHT down:YES]; }
- (void)rightMouseUp:(NSEvent *)ev   { [self button:ev which:SP_MOUSE_RIGHT down:NO]; }
- (void)otherMouseDown:(NSEvent *)ev {
    if (ev.buttonNumber == 2) [self button:ev which:SP_MOUSE_MIDDLE down:YES];
}
- (void)otherMouseUp:(NSEvent *)ev {
    if (ev.buttonNumber == 2) [self button:ev which:SP_MOUSE_MIDDLE down:NO];
}

- (void)button:(NSEvent *)ev which:(SpMouseButton)which down:(BOOL)down {
    if (!spWin) return;
    NSPoint p = [self convertPoint:ev.locationInWindow fromView:nil];
    spWin->pointer_x = p.x;
    spWin->pointer_y = self.bounds.size.height - p.y;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = down ? SP_EVENT_POINTER_DOWN : SP_EVENT_POINTER_UP;
    e.button.which = which;
    e.button.x = (float)spWin->pointer_x;
    e.button.y = (float)spWin->pointer_y;
    feed(spWin, &e);
}

- (void)scrollWheel:(NSEvent *)ev {
    if (!spWin) return;
    float dx, dy;
    if (ev.hasPreciseScrollingDeltas) {
        dx = (float)ev.scrollingDeltaX;
        dy = (float)ev.scrollingDeltaY;
    } else {
        /* Notches: AppKit reports +/-1 per detent; the Wayland backend
         * forwards wl_fixed deltas (~10 per detent), so scale to match. */
        dx = (float)ev.scrollingDeltaX * 10.0f;
        dy = (float)ev.scrollingDeltaY * 10.0f;
    }
    /* AppKit positive = scroll up/left; Spruce UI positive = scroll up/left. */
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_POINTER_WHEEL;
    e.wheel.dx = dx;
    e.wheel.dy = dy;
    e.wheel.x = (float)spWin->pointer_x;
    e.wheel.y = (float)spWin->pointer_y;
    feed(spWin, &e);
}

- (void)keyDown:(NSEvent *)ev {
    if (!spWin) return;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_KEY_DOWN;
    e.key.code = sp_macos_key(ev.keyCode);
    e.key.repeat = ev.isARepeat;
    e.key.mods = mods_from_flags(ev.modifierFlags);
    feed(spWin, &e);

    /* Text input: composed characters, skipping Command/Control chords. */
    NSEventModifierFlags f = ev.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
    if (f & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) return;
    NSString *chars = ev.characters;
    if (chars.length == 0) return;
    /* AppKit encodes arrows and other function keys as private-use
     * characters. They are key events, not text to insert into a widget. */
    if (chars.length == 1) {
        unichar ch = [chars characterAtIndex:0];
        if (ch >= NSUpArrowFunctionKey && ch <= NSModeSwitchFunctionKey) return;
    }
    const char *utf8 = chars.UTF8String;
    if (!utf8) return;
    size_t len = strlen(utf8);
    if (len == 0 || len >= sizeof(e.text.utf8)) return;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_TEXT;
    memcpy(e.text.utf8, utf8, len);
    feed(spWin, &e);
}

- (void)keyUp:(NSEvent *)ev {
    if (!spWin) return;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_KEY_UP;
    e.key.code = sp_macos_key(ev.keyCode);
    e.key.mods = mods_from_flags(ev.modifierFlags);
    feed(spWin, &e);
}

- (void)flagsChanged:(NSEvent *)ev {
    if (!spWin) return;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_MODIFIERS;
    e.modifiers.mods = mods_from_flags(ev.modifierFlags);
    spWin->mods = e.modifiers.mods;
    feed(spWin, &e);
}

@end

@implementation SpSpruceWindowDelegate {
    struct SpWindow *spWin;
}

- (void)setSpWin:(struct SpWindow *)w {
    spWin = w;
}

- (void)detachSpWin {
    spWin = NULL;
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    if (spWin) {
        spWin->should_close = true;
        SpEvent e;
        memset(&e, 0, sizeof(e));
        e.type = SP_EVENT_QUIT;
        feed(spWin, &e);
    }
    return YES;
}

- (void)windowDidResize:(NSNotification *)note {
    if (!spWin) return;
    NSView *view = ((NSWindow *)note.object).contentView;
    NSSize s = view.bounds.size;
    feed_resize(spWin, (uint32_t)lround(s.width), (uint32_t)lround(s.height));
}

- (void)windowDidBecomeKey:(NSNotification *)note {
    (void)note;
    if (!spWin) return;
    spWin->focused = true;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_FOCUS;
    e.focus.focused = true;
    feed(spWin, &e);
}

- (void)windowDidResignKey:(NSNotification *)note {
    (void)note;
    if (!spWin) return;
    spWin->focused = false;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_FOCUS;
    e.focus.focused = false;
    feed(spWin, &e);
}

- (void)windowDidChangeBackingProperties:(NSNotification *)note {
    if (!spWin) return;
    (void)note;
    NSWindow *nsw = (NSWindow *)note.object;
    CGFloat scale = nsw.backingScaleFactor;
    if (scale <= 0.0) scale = 1.0;
    SpEvent e;
    memset(&e, 0, sizeof(e));
    e.type = SP_EVENT_SCALE;
    e.scale.scale = (float)scale;
    feed(spWin, &e);
}

- (void)windowDidEnterFullScreen:(NSNotification *)note {
    (void)note;
    if (spWin) spWin->fullscreen = true;
}

- (void)windowDidExitFullScreen:(NSNotification *)note {
    (void)note;
    if (spWin) spWin->fullscreen = false;
}

@end

/* ---- app menu (so Cmd+Q and friends work) ----------------------------------- */

static void install_app_menu(void) {
    NSMenu *menubar = [[NSMenu alloc] init];
    NSMenuItem *app_item = [[NSMenuItem alloc] init];
    [menubar addItem:app_item];
    NSMenu *app_menu = [[NSMenu alloc] init];
    NSMenuItem *quit = [[NSMenuItem alloc] initWithTitle:@"Quit Spruce"
                                                  action:@selector(terminate:)
                                           keyEquivalent:@"q"];
    [app_menu addItem:quit];
    app_item.submenu = app_menu;
    NSApp.mainMenu = menubar;
}

/* ---- public API -------------------------------------------------------------- */

SpWindow *sp_window_create(const char *title, uint32_t width, uint32_t height) {
    if (width == 0) width = 800;
    if (height == 0) height = 600;
    SpWindow *w = (SpWindow *)calloc(1, sizeof(SpWindow));
    if (!w) return NULL;
    w->width = width;
    w->height = height;

    if (!NSApp) [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    install_app_menu();

    SpSpruceWindowDelegate *dlg = [[SpSpruceWindowDelegate alloc] init];
    SpSpruceView *view = [[SpSpruceView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
    NSWindow *nsw = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, width, height)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    nsw.contentView = view;
    nsw.delegate = dlg;
    nsw.releasedWhenClosed = NO;
    nsw.title = title ? [NSString stringWithUTF8String:title] : @"Spruce";
    view.spWin = w;
    dlg.spWin = w;

    /* +1 references held by the C struct (released in sp_window_destroy). */
    w->window = (__bridge_retained void *)nsw;
    w->view = (__bridge_retained void *)view;
    w->delegate = (__bridge_retained void *)dlg;

    [nsw makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    return w;
}

void sp_window_destroy(SpWindow *w) {
    if (!w) return;
    /* Drop the back pointers first so no late event can touch freed memory. */
    if (w->view) {
        [(__bridge SpSpruceView *)w->view detachSpWin];
    }
    if (w->delegate) {
        [(__bridge SpSpruceWindowDelegate *)w->delegate detachSpWin];
    }
    if (w->window) {
        NSWindow *nsw = (__bridge_transfer NSWindow *)w->window;
        w->window = NULL;
        [nsw orderOut:nil];
        nsw = nil;
    }
    if (w->view) {
        (void)(__bridge_transfer SpSpruceView *)w->view;
        w->view = NULL;
    }
    if (w->delegate) {
        (void)(__bridge_transfer SpSpruceWindowDelegate *)w->delegate;
        w->delegate = NULL;
    }
    free(w);
}

bool sp_window_should_close(const SpWindow *win) {
    if (!win) return true;
    return win->should_close;
}

void sp_window_request_close(SpWindow *win) {
    if (!win) return;
    win->should_close = true;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    [nsw performClose:nil];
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
    NSWindow *nsw = win ? (__bridge NSWindow *)win->window : nil;
    CGFloat scale = nsw ? nsw.backingScaleFactor : [NSScreen mainScreen].backingScaleFactor;
    if (scale <= 0.0) scale = 1.0;
    return (float)scale;
}

bool sp_window_native_surface(const SpWindow *win, SpNativeSurfaceType *type, void **display,
                              void **surface) {
    if (!win || !win->view) return false;
    SpSpruceView *view = (__bridge SpSpruceView *)win->view;
    CALayer *layer = view.layer;
    if (![layer isKindOfClass:[CAMetalLayer class]]) return false;
    if (type) *type = SP_NATIVE_MACOS;
    if (display) *display = (__bridge void *)NSApp;
    if (surface) *surface = (__bridge void *)layer;
    return true;
}

void sp_window_set_cursor(SpWindow *win, SpCursor cursor) {
    if (!win || win->cursor == cursor) return;
    win->cursor = cursor;
    if (!win->pointer_inside) return;
    NSCursor *ns = NSCursor.arrowCursor;
    switch (cursor) {
    case SP_CURSOR_POINTER: ns = NSCursor.pointingHandCursor; break;
    case SP_CURSOR_TEXT: ns = NSCursor.IBeamCursor; break;
    case SP_CURSOR_CROSSHAIR: ns = NSCursor.crosshairCursor; break;
    case SP_CURSOR_DEFAULT: break;
    }
    [ns set];
}

void sp_window_set_title(SpWindow *win, const char *title) {
    if (!win || !title) return;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    nsw.title = [NSString stringWithUTF8String:title];
}

void sp_window_set_min_size(SpWindow *win, uint32_t min_width, uint32_t min_height) {
    if (!win) return;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    /* contentMinSize is in points, i.e. logical units */
    nsw.contentMinSize = NSMakeSize((CGFloat)min_width, (CGFloat)min_height);
}

void sp_window_iconify(SpWindow *win) {
    if (!win) return;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    [nsw miniaturize:nil];
}

void sp_window_set_maximized(SpWindow *win, bool maximized) {
    if (!win) return;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    /* AppKit "zoom" is a toggle; apply only when it would change the state. */
    if (maximized != (bool)nsw.isZoomed) [nsw zoom:nil];
}

void sp_window_set_fullscreen(SpWindow *win, bool fullscreen) {
    if (!win) return;
    NSWindow *nsw = (__bridge NSWindow *)win->window;
    /* toggleFullScreen is the only AppKit entry point; track the resulting
     * state via windowDidEnter/ExitFullScreen so repeated calls stay sane. */
    if (fullscreen != win->fullscreen) [nsw toggleFullScreen:nil];
}

void sp_window_pump(SpWindow *w, SpUi *ui, int timeout_ms) {
    if (!w || w->should_close) return;
    @autoreleasepool {
        w->pump_ui = ui;
        NSDate *poll = [NSDate distantPast];
        NSDate *until = poll;
        if (timeout_ms < 0) {
            until = [NSDate distantFuture];
        } else if (timeout_ms > 0) {
            until = [NSDate dateWithTimeIntervalSinceNow:(double)timeout_ms / 1000.0];
        }
        while (!w->should_close) {
            NSEvent *ev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                             untilDate:until
                                                inMode:NSDefaultRunLoopMode
                                               dequeue:YES];
            if (!ev) break;
            [NSApp sendEvent:ev];
            [NSApp updateWindows];
            /* Only wait for the first event. Drain ready events, then let
             * sp_ui_frame consume them; never wait for another input here. */
            until = poll;
        }
        w->pump_ui = NULL;
    }
}
