/* Native integration test. Posts AppKit events to its own window; no
 * Accessibility permission or system-wide input injection is needed. */
#import <AppKit/AppKit.h>

#include <spruce/spruce.h>
#include <spruce/widgets.h>

#include <stdio.h>
#include <string.h>

typedef struct InputCounts {
    unsigned mouse_down, mouse_up, key_down, key_up, text, clicked;
} InputCounts;

static const char test_title[] = "Spruce runtime test";

static void on_event(const SpEvent *event, void *ud) {
    InputCounts *counts = ud;
    switch (event->type) {
    case SP_EVENT_POINTER_DOWN: counts->mouse_down++; break;
    case SP_EVENT_POINTER_UP: counts->mouse_up++; break;
    case SP_EVENT_KEY_DOWN: counts->key_down++; break;
    case SP_EVENT_KEY_UP: counts->key_up++; break;
    case SP_EVENT_TEXT: counts->text++; break;
    default: break;
    }
}

static void on_click(const SpSignal *signal, void *ud) {
    (void)signal;
    ((InputCounts *)ud)->clicked++;
}

static void send_click(NSWindow *window, SpNode *node) {
    SpRect r = sp_node_get_rect(node);
    NSView *view = window.contentView;
    NSPoint point = NSMakePoint(r.x + r.w / 2, view.bounds.size.height - r.y - r.h / 2);
    point = [view convertPoint:point toView:nil];
    NSEventType types[] = {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp};
    for (unsigned i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        NSEvent *event = [NSEvent mouseEventWithType:types[i] location:point modifierFlags:0
                                          timestamp:NSProcessInfo.processInfo.systemUptime
                                       windowNumber:window.windowNumber context:nil
                                        eventNumber:0 clickCount:1 pressure:1.0];
        [NSApp sendEvent:event];
    }
}

static void post_key(NSWindow *window, unsigned short code, NSString *characters) {
    NSEventType types[] = {NSEventTypeKeyDown, NSEventTypeKeyUp};
    for (unsigned i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        NSEvent *event = [NSEvent keyEventWithType:types[i] location:NSZeroPoint modifierFlags:0
                                        timestamp:NSProcessInfo.processInfo.systemUptime
                                     windowNumber:window.windowNumber context:nil
                                       characters:characters charactersIgnoringModifiers:characters
                                        isARepeat:NO keyCode:code];
        [NSApp postEvent:event atStart:NO];
    }
}

static bool exercise_window(SpApp *app, InputCounts *counts) {
    SpWindow *win = sp_app_window(app);
    SpUi *ui = sp_app_ui(app);
    NSWindow *window = nil;
    for (NSWindow *candidate in NSApp.windows) {
        if ([candidate.title isEqualToString:[NSString stringWithUTF8String:test_title]]) {
            window = candidate;
            break;
        }
    }
    SpNode *button = sp_button_create(sp_ui_root(ui), "Click");
    SpNode *input = sp_text_input_create(sp_ui_root(ui), "Type here");
    if (!window || !button || !input) return false;
    sp_signal_connect(button, SP_SIGNAL_CLICKED, on_click, counts, NULL);
    sp_ui_frame(ui, 320, 240, 0);
    sp_window_pump(win, ui, 50);

    /* Use a queue marker and dispatch the click while the pump is live.
     * Requeuing synthetic mouse events can change their window coordinates. */
    const short click_marker = 100;
    id click_monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskApplicationDefined
        handler:^NSEvent *(NSEvent *event) {
            if (event.subtype != click_marker) return event;
            send_click(window, button);
            return nil;
        }];
    NSEvent *click = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
                                  modifierFlags:0 timestamp:0 windowNumber:window.windowNumber
                                        context:nil subtype:click_marker data1:0 data2:0];
    [NSApp postEvent:click atStart:YES];
    /* With no animations or focused text field, the first app frame waits
     * indefinitely for input. A click must wake it and make it return. */
    bool running = sp_app_frame(app, NULL, NULL);
    [NSEvent removeMonitor:click_monitor];
    if (!running || counts->mouse_down != 1 || counts->mouse_up != 1) {
        fprintf(stderr, "native click did not reach Spruce (down=%u, up=%u, active=%d, key=%d, content first responder=%d)\n",
                counts->mouse_down, counts->mouse_up, NSApp.isActive, window.isKeyWindow,
                window.firstResponder == window.contentView);
        return false;
    }
    if (sp_ui_time(ui) != 0.0f) {
        fprintf(stderr, "the first standalone frame advanced UI time\n");
        return false;
    }

    /* Tab from the clicked button to the input, then enter a composed UTF-8
     * character. The next frame must process the click and key events. */
    post_key(window, 48, @"\t");
    post_key(window, 14, @"é");
    unichar left_arrow = NSLeftArrowFunctionKey;
    post_key(window, 123, [NSString stringWithCharacters:&left_arrow length:1]);
    post_key(window, 7, @"x");
    sp_window_pump(win, ui, 0);
    sp_ui_frame(ui, 320, 240, 0);
    if (counts->clicked != 1 || counts->key_down != 4 || counts->key_up != 4 ||
        counts->text == 0 || strcmp(sp_text_input_get_text(input), "xé") != 0) {
        fprintf(stderr, "click/keyboard signals or text missing (click=%u, key=%u/%u, text=%u)\n",
                counts->clicked, counts->key_down, counts->key_up, counts->text);
        return false;
    }

    [window performClose:nil];
    return sp_window_should_close(win) && !sp_app_frame(app, NULL, NULL);
}

typedef struct Animation {
    SpApp *app;
    unsigned frames;
} Animation;

static void animated_frame(SpUi *ui, void *ud) {
    (void)ui;
    Animation *animation = ud;
    if (++animation->frames == 8)
        sp_window_request_close(sp_app_window(animation->app));
}

int main(void) {
    @autoreleasepool {
        InputCounts counts = {0};
        SpAppDesc desc = {.title = test_title, .width = 320, .height = 240,
                          .event_listener = on_event, .event_ud = &counts};
        char error[384];
        SpApp *app = sp_app_create(&desc, error, sizeof(error));
        if (!app) {
            fprintf(stderr, "app initialization failed: %s\n", error);
            return 1;
        }
        bool ok = exercise_window(app, &counts);
        sp_app_destroy(app);
        if (!ok) return 1;

        /* Recreate the app, let app-owned animation wake a static scene,
         * and exercise graceful close requested by a frame callback. */
        desc.event_listener = NULL;
        app = sp_app_create(&desc, error, sizeof(error));
        if (!app) {
            fprintf(stderr, "app recreation failed: %s\n", error);
            return 1;
        }
        Animation animation = {.app = app};
        sp_app_set_animating(app, true);
        sp_app_run(app, animated_frame, &animation);
        ok = animation.frames == 8 && sp_ui_time(sp_app_ui(app)) > 0.0f;
        sp_app_destroy(app);
        return ok ? 0 : 1;
    }
}
