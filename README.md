# Spruce

A GPU-accelerated, cross-platform UI library for C11 built on Vulkan, with a
retained node tree and Godot-style named signals.

**Current status (v0.1):** the UI core is complete and tested headlessly —
node tree, signals, layout engine, fonts/text, widgets, input handling,
animation and a renderer-agnostic draw list. Two rendering stacks consume the
same draw list: a Vulkan renderer (Wayland, Win32, macOS via MoltenVK) and a
native Metal renderer (macOS), plus Wayland, macOS and Win32 platform backends.
The core never includes Vulkan, Metal or OS headers.

## Features

- **Retained tree + signals**: build a tree of nodes once; connect callbacks to
  named signals (`sp_signal_connect(node, "pressed", fn, ud, &conn)`) and emit
  them from widgets or user code. Custom signals via `sp_node_define_signal`.
- **Composition-based**: every widget is an `SpNode` with a tagged payload;
  style, layout and signals work uniformly across all node types. No
  inheritance, no vtables.
- **CSS-flex-lite layout**: row/column containers, auto/px/percent sizing,
  flex-basis, grow, min/max, padding/margin/gap, alignment/justification,
  clipping, scrolling containers and an equal-track **grid** with column
  spans (`sp_grid_create`) that makes keypads, forms and dashboards a single
  container.
- **Built-in widgets**: box/row/column/panel/grid, label, button (default,
  primary, ghost, danger, toggle), checkbox, radio buttons and radio group,
  switch, slider, progress bar, single-line text input, search bar, color
  picker (square or circular), spinner, scroll container and a window header
  bar (`sp_header_create` - draggable custom title bar chrome).
- **Text**: TrueType via vendored `stb_truetype`, UTF-8, word wrapping, font
  rasterization into a shared R8 glyph atlas. Default UI fonts (Inter and
  JetBrains Mono subsets) are embedded at build time.
- **Safe destruction during callbacks**: node destruction is deferred until
  the end of the current frame, focus change, or radio selection update when
  that operation is still using the node.
- **Renderer-agnostic output**: `sp_ui_frame()` produces an `SpDrawList` of
  indexed shape/text vertices with clip commands; any renderer can consume it.
- **Testable headless core**: the whole tree runs without a GPU or window,
  and `spruce/testing.h` adds find-by-name, synthetic clicks/keys/text, a
  layout dump and a children-fit-inside-parent layout assertion.
- **Application layer**: `sp_app_create()` / `sp_app_run()` own the window,
  renderer selection (Metal on macOS, Vulkan on Wayland/Win32), delta time,
  HiDPI content scale, Windows console/message-box handling and the frame
  loop — applications only build UI and react to signals.

## Repository layout

```
include/spruce/     Public headers (app umbrella: spruce.h, core umbrella: core.h)
src/core/           UI core: tree, signals, layout, paint, widgets, fonts, input
src/app/            Application convenience layer: window + renderer + frame loop
src/render/vk/      Vulkan renderer (Wayland / Win32 / MoltenVK-Metal / offscreen)
src/render/metal/   Native Metal renderer (macOS)
src/platform/       wayland/, macos/ and win32/ window+input backends
shaders/            GLSL (Vulkan) and MSL (Metal) shader sources
third_party/        stb_truetype.h (vendored), xdg-shell.xml
assets/fonts/       Embedded font subsets + OFL license texts
tools/              embed_fonts.py, embed_shaders.py, compare_frames.py,
                    vulkan-1.def, mingw-w64-toolchain.cmake
tests/              Core, native macOS runtime, and render-parity tests (CTest)
examples/           demo.c, widgets_demo.c and calculator.c (windowed demos),
                    golden_dump.c (parity golden)
```

## Building

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Options:

- `-DSPRUCE_BUILD_TESTS=ON|OFF` (default `ON`)
- `-DSPRUCE_BUILD_SHARED=ON|OFF` (default `OFF`, static library)
- `-DSPRUCE_BUILD_VK=ON|OFF` (default `ON`; needs Vulkan SDK + glslangValidator;
  on macOS this means MoltenVK — see MACOS.md)
- `-DSPRUCE_BUILD_WAYLAND=ON|OFF` (default `ON`; Linux only, needs
  wayland-client/cursor, xkbcommon, wayland-scanner)
- `-DSPRUCE_BUILD_METAL=ON|OFF` (default `ON`; macOS only)
- `-DSPRUCE_BUILD_MACOS=ON|OFF` (default `ON`; macOS only)
- `-DSPRUCE_BUILD_WIN32=ON|OFF` (default `ON`; Windows only, links user32/gdi32)

Optional render-parity targets: `spruce_golden` (built when `spruce_vk` exists)
renders a fixed scene offscreen and dumps BGRA8 pixels; on macOS `spruce_parity`
renders the same scene with Metal and compares against the golden dump and/or
MoltenVK (see MACOS.md).

A core test executable (`spruce_tests`, ~900 checks over API/layout/widgets/
draw/on-demand redraw) is built by default and wired into CTest.

When a renderer and platform backend are available, the `spruce_app`
convenience layer (see `include/spruce/spruce.h`) and three windowed demos built
on it are added: `spruce_demo` (general overview), `spruce_widgets_demo`
(radio groups, switches, search bars, square/circular color pickers and
spinner) and `spruce_calculator` (a simple calculator with keyboard support).

Requires CMake ≥ 3.16, a C11 compiler, Python 3 (only to embed fonts/shaders at
build time) and libm. Linux needs the Wayland/xkbcommon dev packages; macOS
needs Xcode Command Line Tools (Metal shaders are compiled at runtime and
cached for the process, so no Metal build toolchain is required); Windows
needs only a C11 toolchain plus Vulkan headers and a `vulkan-1` import library
(see below).

### Windows

The general demo (`spruce_demo`) runs three ways:

- **Prebuilt x64 exe** (`prebuilt/windows/spruce_demo.exe`): built with
  MinGW-w64, statically linked mingw runtime, GUI subsystem (no console
  window), and depends only on KERNEL32/USER32/GDI32, the Windows UCRT
  (`api-ms-win-crt-*`, included with Windows 10/11) and `vulkan-1.dll` —
  which ships with every Vulkan-capable GPU driver. Also runs under Wine on
  Linux.
- **Native build** (MinGW-w64 or MSVC): the only non-obvious dependency is a
  `vulkan-1` import library. With the LunarG Vulkan SDK installed,
  `find_package(Vulkan)` finds everything; on a plain toolchain, generate the
  import library from the vendored `tools/vulkan-1.def` —
  `lib /def:vulkan-1.def /machine:x64 /out:vulkan-1.lib` (MSVC) or
  `x86_64-w64-mingw32-dlltool -d tools/vulkan-1.def -l libvulkan-1.dll.a -D vulkan-1.dll`
  (MinGW) — and configure with `-DVulkan_INCLUDE_DIR=<Vulkan headers>` and
  `-DVulkan_LIBRARY=<import library>`.
- **Cross-compile from Linux**: install `x86_64-w64-mingw32-gcc` and Windows
  Vulkan headers (e.g. the `mingw-w64-vulkan-headers` AUR package, or the
  Khronos Vulkan-Headers), then configure with
  `-DCMAKE_TOOLCHAIN_FILE=tools/mingw-w64-toolchain.cmake` (this also
  statically links the mingw runtime) plus the same Vulkan variables. Point
  `Vulkan_INCLUDE_DIR` at a directory containing only `vulkan/` and `vk_video/`;
  using the host's `/usr/include` does not work for cross-compiling because its
  libc headers shadow MinGW's.

The exe is built as a Windows GUI-subsystem binary, so it does not open a
console window. `sp_app_create()` attaches to the parent terminal when
launched from an existing one (`cmd`, PowerShell, or Wine's console) so
`fprintf(stderr, ...)` diagnostics remain visible; when double-clicked, fatal
startup errors are shown in a message box. Configure with
`-DSPRUCE_DEMO_CONSOLE=ON` to build the old console-subsystem variant for
debugging.

## Quick start

```c
/* app.c - a complete Spruce application */
#include <spruce/spruce.h>
#include <stdio.h>

static void on_click(const SpSignal *sig, void *ud) {
    int *clicks = (int *)ud;
    (*clicks)++;
    printf("clicked %d times (emitter: %s)\n", *clicks,
           sp_node_get_name(sig->emitter));
}

int main(void) {
    SpAppDesc desc = { .title = "Spruce", .width = 940, .height = 660 };
    SpApp *app = sp_app_create(&desc, NULL, 0);
    if (!app) return 1;

    SpUi *ui = sp_app_ui(app);

    SpNode *panel = sp_panel_create(sp_ui_root(ui));
    sp_node_set_size(panel, sp_px(320), sp_auto());

    SpNode *title = sp_label_create(panel, "Spruce");
    sp_label_set_font(title, sp_ui_theme(ui)->font_title);

    int clicks = 0;
    SpNode *button = sp_button_create(panel, "Click me");
    sp_button_set_variant(button, SP_BUTTON_PRIMARY);
    sp_node_set_name(button, "click_button");
    sp_signal_connect(button, SP_SIGNAL_PRESSED, on_click, &clicks, NULL);

    sp_app_run(app, NULL, NULL); /* per-frame logic: pass an SpAppFrameFn */
    sp_app_destroy(app);
    return 0;
}
```

The window, the platform renderer (native Metal on macOS, Vulkan on
Wayland/Win32), Windows console attachment and fatal-error message boxes,
monotonic delta time, HiDPI content scale, the event pump, animation/idle
pacing and teardown are all owned by the `spruce_app` layer
(`include/spruce/spruce.h`) — the application only builds the node tree and
reacts to signals. Frames are rendered **on demand**: when no widget is
animating, no caret/timer is pending, no input is queued, no redraw was
requested and no app-owned animation is active, the loop blocks in the
platform event pump without calling the frame callback or renderer (0% idle
CPU). All state setters, theme/scale changes and events mark a redraw
automatically; call `sp_ui_request_redraw(ui)` after changing custom paint
data. Per-frame app logic (animations, live values) goes into an
`SpAppFrameFn` callback passed to `sp_app_run()` (see `examples/demo.c`) and
must keep `sp_app_set_animating(app, true)` set while it needs continuous
frames; `sp_app_frame()` offers a single-step variant for custom loops, and
`sp_app_window()` / `sp_app_ui()` expose the owned low-level objects, so
nothing is hidden behind the convenience layer.

### Low-level, headless usage

```c
#include <spruce/core.h>
#include <stdio.h>

static void on_click(const SpSignal *sig, void *ud) {
    int *clicks = (int *)ud;
    (*clicks)++;
    printf("clicked %d times (emitter: %s)\n", *clicks,
           sp_node_get_name(sig->emitter));
}

int main(void) {
    SpUi *ui = sp_ui_create(NULL); /* NULL = default dark theme */
    SpNode *root = sp_ui_root(ui);

    SpNode *panel = sp_panel_create(root);
    sp_node_set_size(panel, sp_px(320), sp_auto());

    SpNode *title = sp_label_create(panel, "Spruce");
    sp_label_set_font(title, sp_ui_theme(ui)->font_title);

    int clicks = 0;
    SpNode *button = sp_button_create(panel, "Click me");
    sp_button_set_variant(button, SP_BUTTON_PRIMARY);
    sp_node_set_name(button, "click_button");
    sp_signal_connect(button, SP_SIGNAL_PRESSED, on_click, &clicks, NULL);

    /* Events are queued and processed by the next sp_ui_frame(). */
    SpEvent ev = { .type = SP_EVENT_POINTER_MOVE, .pointer = { 60, 80 } };
    sp_ui_handle_event(ui, &ev);

    const SpDrawList *draw = sp_ui_frame(ui, 800, 600, 1.0f / 60.0f);
    SpFrame frame = sp_ui_get_frame(ui, 1.0f); /* hand to a renderer */
    printf("%u commands, %u shape verts, %u text verts\n",
           draw->cmd_count, draw->shape_vertex_count, draw->text_vertex_count);
    printf("next timeout: %d ms\n", sp_ui_next_timeout_ms(ui));

    (void)frame;
    sp_ui_destroy(ui);
    return 0;
}
```

## Core concepts

### Nodes and tree

All widgets are `SpNode`s created under a parent. The root node fills the
window (`sp_ui_root(ui)`). `sp_node_destroy()` destroys a subtree; it is
immediate outside a frame and deferred to frame end when called during a
signal handler (including from `"destroyed"` handlers).

Generic API lives in `include/spruce/node.h`:

- Tree: `sp_node_create`, `sp_node_destroy`, `sp_node_get_parent/child_count/child`
- Identity: `sp_node_set/get_name`, `sp_node_set/get_userdata`
- Flags: `visible`, `enabled` (disables the whole subtree for input),
  `mouse_filter` (`SP_MOUSE_PASS`, `SP_MOUSE_STOP`, `SP_MOUSE_IGNORE`),
  `focusable`, `cursor`, custom paint callback
- State queries: rect/size, hovered, active, focus, `sp_node_grab_focus`,
  `sp_node_release_focus`
- Layout setters and visual style overrides (see below)

### Layout

Layout is a compact flexbox-like system. Each node has:

- `direction`: `SP_DIR_COLUMN` (default) or `SP_DIR_ROW`
- `width`/`height`: `sp_auto()`, `sp_px(v)`, `sp_percent(p)`
- `basis` (`sp_node_set_basis`): CSS-style flex-basis; replaces the node's
  main-axis contribution before `grow` distribution. Basis 0 + grow 1 gives
  every node an equal share of the free space regardless of content width
  (equal keypad columns without the width = px(0) workaround)
- `min_size`/`max_size`, `grow` (share free main-axis space)
- `padding(l,t,r,b)`, `margin(l,t,r,b)`, `gap`
- `align` (cross axis): START, CENTER, END, STRETCH
- `justify` (main axis): START, CENTER, END, SPACE_BETWEEN
- `clip`: clip children to this node's rect

Widgets have sensible preferred sizes (buttons/inputs use theme
`control_height`, labels measure their text and wrap when constrained).

`SP_NODE_SCROLL` clips its children, measures content, and scrolls on both
axes with eased offsets. It handles wheel input plus draggable scrollbars.

`SP_NODE_GRID` (`sp_grid_create(parent, columns)`) flows children into
`columns` **equal-width tracks**, wrapping after the last column. Separate
column/row gaps come from `sp_grid_set_gaps`; `sp_node_set_grid_span(child, n)`
makes a child occupy `n` columns (spans that do not fit wrap early). Row
heights follow the tallest child; children with `grow > 0` make their rows
share leftover vertical space and the grid's `justify` distributes what
remains. Children stretch to fill their cell unless they carry an explicit
width/height (`align`/`justify` position those inside the cell):

```c
SpNode *keypad = sp_grid_create(root, 4);
sp_grid_set_gaps(keypad, 8, 8);
sp_node_set_grow(keypad, 1);
sp_button_create(keypad, "7"); /* ... every key gets an equal cell ... */
```

Empty labels reserve one line of height, so a display line does not collapse
between texts (no `" "` placeholder needed).

### Style overrides

Unset fields fall back to widget/theme defaults:

```c
sp_node_set_background(node, color);
sp_node_set_background_gradient(node, top, bottom);
sp_node_clear_background(node);
sp_node_set_border(node, color, width);
sp_node_clear_border(node);
sp_node_set_radius(node, radius);
sp_node_set_shadow(node, color, blur, dx, dy);
sp_node_clear_shadow(node);
```

### Widgets

| Constructor | Signals (beyond base signals) |
|---|---|
| `sp_box_create`, `sp_row_create`, `sp_column_create`, `sp_panel_create` | — |
| `sp_header_create(parent)` | — (window chrome: drag moves the window, double-click
  toggles maximize via the window attached with `sp_ui_set_window()`; its presence
  suppresses the app layer's default header) |
| `sp_grid_create(parent, columns)` | — (equal tracks, gaps via `sp_grid_set_gaps`, spans via `sp_node_set_grid_span`) |
| `sp_label_create(parent, text)` | — |
| `sp_button_create(parent, text)` | `pressed`, `toggled` (bool, toggle mode) |
| `sp_checkbox_create(parent, text)` | `toggled` (bool) |
| `sp_radio_group_create(parent)`, `sp_radio_create(parent, text)` | `toggled` (bool); group: `selection_changed` (`SpNode *` selected or `NULL`) |
| `sp_switch_create(parent)` | `toggled` (bool) |
| `sp_slider_create(parent, min, max, value)` | `value_changed` (double), `drag_started`, `drag_ended` |
| `sp_text_input_create(parent, placeholder)` | `text_changed` (const char *), `text_submitted` (const char *) |
| `sp_search_bar_create(parent, placeholder)` | `text_changed` (const char *), `search_submitted` (const char *), `cleared` |
| `sp_color_picker_create(parent, shape, color)` | `color_changed` (`SpColor`), `drag_started`, `drag_ended` |
| `sp_progress_create(parent, value)` | — |
| `sp_spinner_create(parent)` | — (animates continuously while visible/enabled; scheduling is on-demand otherwise) |
| `sp_scroll_create(parent)` | `scrolled` (`SpVec2` target offset) |

Setters that change state (`sp_button_set_active`, `sp_checkbox_set_checked`,
`sp_radio_set_selected`, `sp_switch_set_checked`, `sp_slider_set_value`,
`sp_text_input_set_text`, `sp_search_bar_set_text`,
`sp_color_picker_set_color`) emit the corresponding signal when the value
changes; `*_no_signal` variants do not.

Radios inside a `SpRadioGroup` (or sharing the same direct parent) are mutually
exclusive. A search bar wraps a text input, adds a magnifier icon and a clear
button, and forwards editing signals. Color pickers are created with either
`SP_COLOR_PICKER_SQUARE` (saturation/value square + hue bar) or
`SP_COLOR_PICKER_CIRCLE` (hue/saturation wheel + value bar); clicks, drags and
arrow keys update the selected color.

### Signals

Every node declares the base signals:

- `destroyed` (payload `ptr` = emitter)
- `pointer_entered`, `pointer_exited`, `pointer_down`, `pointer_up`,
  `clicked` (payload `SpPointerInfo`)
- `focus_entered`, `focus_exited`
- `key_down` (payload `SpKeyInfo`)

```c
SpConnection conn;
sp_signal_connect(emitter, "pressed", handler, userdata, &conn);
sp_signal_disconnect(conn);           /* safe from handlers, idempotent */
sp_signal_disconnect_all(emitter, NULL); /* all signals; or pass a name */

sp_node_define_signal(node, "my_signal");
sp_signal_emit(node, "my_signal", (SpSignalData){ .i = 42 });
```

Connecting to an undeclared signal logs `[spruce] unknown signal ...` and
returns `false`. Emitting snapshots the handler list: handlers connected during
an emission run on the next emission; disconnected handlers are skipped; and if
a handler destroys the emitter, the remaining handlers for that emission are
not called. Hub lifetimes are refcounted so this is memory-safe.

### Input and frames

`sp_ui_handle_event(ui, &event)` queues an `SpEvent` (pointer, wheel, key,
text, modifiers, focus, resize, quit). Events are processed in order inside
`sp_ui_frame(ui, width, height, dt)`:

1. Layout (measure + arrange)
2. Reset draw list; process queued events (hover, capture, click, focus, Tab
   traversal, key/text dispatch, wheel scrolling)
3. Re-layout if the tree changed during event processing
4. Animation smoothing (hover/press transitions, scroll easing, caret clock)
5. Paint into the draw list
6. Process deferred destroys
7. Compute `sp_ui_next_timeout_ms()`:
   `0` = queued input, pending redraw or animating, `>0` = caret blink timer,
   `-1` = idle

For custom low-level loops, `sp_ui_needs_redraw(ui)` reports mutations since
the last frame and `sp_ui_request_redraw(ui)` forces one; combined with
`sp_ui_next_timeout_ms()` (`>= 0` means a frame/timer is pending) this gives
the same on-demand scheduling `sp_app_run()` uses. `sp_ui_frame()` itself
always runs a frame unconditionally.

Pointer capture routes drags to the pressed widget. `Tab` / `Shift+Tab` move
focus among focusable widgets; `ui->focus_visible` toggles focus rings (shown
for keyboard navigation, hidden after pointer presses). Fonts are measured and
glyphs rasterized lazily into `ui->atlas` during layout/paint.

**Global shortcuts**: `sp_ui_set_event_listener()` observes raw events at
feed time but cannot consume them. `sp_ui_set_shortcut_hook(ui, fn, ud)`
instead runs when the queued event is processed, *before* focus dispatch;
returning `true` swallows the event, so `Enter` can trigger an app-wide
action without a focused button also handling it. Handlers run inside the
frame and may mutate the tree safely.

**Focus policy**: `sp_node_set_focus_on_click(node, false)` keeps a widget
Tab-reachable but stops it from taking keyboard focus when clicked (standard
desktop toolbar behavior; focus stays where it was). The default is `true`.

**Numpad keys**: `SpKey` carries `SP_KEY_NUM_LOCK`, `SP_KEY_KP_0`...`KP_9` and
`SP_KEY_KP_ADD/SUBTRACT/MULTIPLY/DIVIDE/DECIMAL/ENTER`, mapped by all three
platform backends, distinct from the number row.

**Window constraints**: `sp_window_set_min_size(win, w, h)` requests a minimum
content size in logical units (Wayland xdg-toplevel, macOS `contentMinSize`,
Win32 `WM_GETMINMAXINFO` plus an immediate clamp of the current size).

**Headless testing** (`spruce/testing.h`, included by `core.h`):
`sp_ui_find_node(ui, name)` / `sp_node_find_by_name(root, name)` search by
`sp_node_set_name` names, `sp_ui_click(ui, node)` synthesizes a left click at
`sp_node_center(node)`, `sp_ui_send_key` / `sp_ui_send_text` synthesize
keyboard input (text splits between UTF-8 code points), `sp_ui_dump_layout`
prints the laid-out tree and `sp_ui_check_layout` asserts that every visible
child fits inside its parent (scroll/clip subtrees exempt).

### Fonts and text

- `sp_font_load_file(ui, path, size)` and `sp_font_load_memory(...)` create
  fonts owned by the UI context.
- Theme font slots (`font_body`, `font_bold`, `font_title`, `font_display`,
  `font_small`, `font_mono`) default to built-in Inter / JetBrains Mono
  subsets; `font_display` (32px semibold) serves display-heavy apps such as
  calculators and clocks.
- Arbitrary sizes need no extra fonts: `sp_font_derive(ui, font, size)`
  returns the same typeface rasterized at any pixel size (cached per
  source/size pair, glyphs generated on demand from the source's data).
- `sp_node_set_font_size(node, px)` sizes text directly, CSS-style: the
  override is inherited by descendants until one sets its own size, and it
  applies to everything the node draws — label text, button text, input text
  and placeholders. `sp_node_get_font_size` reads a node's own override
  (0 = unset); `px <= 0` clears it and falls back to the theme slot size.
- Text is UTF-8; labels support wrapping and three alignments.
- The glyph atlas is single-channel R8 coverage (`SpAtlas`). Renderers upload
  `atlas->pixels` whenever `atlas->generation` changes.
- Call `sp_ui_set_pixel_scale(ui, content_scale)` before `sp_ui_frame()` with
  the window's content scale (e.g. `sp_window_get_content_scale()`). Glyphs
  are rasterized at `font size * pixel_scale` and snapped to device pixels so
  text stays crisp on HiDPI displays; layout metrics stay in logical units.
  When the scale changes the glyph cache and atlas are reset and the atlas is
  rebuilt on the next frame.

### Theme

`sp_theme_dark()` and `sp_theme_light()` return full palettes and metrics.
`sp_ui_theme(ui)` returns a mutable pointer (effective next frame);
`sp_ui_set_theme(ui, &theme)` swaps the theme while keeping fonts for slots
left `NULL`.

Instead of copying colors, widgets can reference semantic roles:
`sp_theme_color(&theme, SP_COLOR_TEXT_MUTED)` resolves any `SpColorRole`
against a palette, and `sp_label_set_color_role(label, SP_COLOR_TEXT_MUTED)`
makes a label re-resolve at paint time so theme switches apply automatically
(no manual refresh). Setting an explicit color clears the role and vice versa.
Buttons come in `SP_BUTTON_DEFAULT`, `SP_BUTTON_PRIMARY`, `SP_BUTTON_GHOST`
and `SP_BUTTON_DANGER` (uses the `danger`/`danger_hover` colors and the
`danger_text` label color; custom themes may leave `danger_text` zeroed to
get the built-in white).

### Header bars (window chrome)

Spruce apps draw their own title bar instead of the native one. The pieces:

- **Default header** — `sp_app_create()` installs one automatically unless the
  app builds its own bar: centered window title (follows
  `sp_window_set_title()`), minimize/maximize/close buttons on the right, drag
  anywhere on the bar to move the window, double-click to maximize. The mode
  is chosen with `SpAppDesc.header`: `SP_APP_HEADER_AUTO` (default) installs
  it only when no `SP_NODE_HEADER` exists after the first frame — sources
  cannot be scanned at compile time, so "did the developer build a header?"
  is a runtime check on the built tree — and `SP_APP_HEADER_NONE` never
  installs one.
- **Compile-time opt-out** — build the application with
  `SPRUCE_NO_DEFAULT_HEADER` defined to make `SP_APP_HEADER_AUTO` behave like
  `SP_APP_HEADER_NONE`.
- **Custom header** — `sp_header_create(parent)` creates the bar as a regular
  node: a themed surface of `theme.header_height` spanning the parent's
  width. Fill it like any row (title label, buttons, tabs). Dragging and
  double-click work through the window attached with
  `sp_ui_set_window(ui, win)` (the app layer calls it; custom loops should
  too, otherwise window actions no-op). Its presence is what suppresses the
  default bar.
- **Window plumbing** — the app layer switches the window to client-drawn
  decorations when a header is wanted (`sp_window_set_custom_decorations`):
  Wayland asks for xdg-decoration CLIENT mode, Windows swaps to a borderless
  style with edge-resize zones, macOS makes the titlebar transparent with the
  title hidden (traffic lights stay). `sp_window_begin_move()` starts a
  pointer-driven move for header drags, `sp_window_is_maximized()` /
  `sp_window_get_title()` round out the state custom chrome needs. Raw
  `sp_window_create()` users who draw their own header opt in by calling
  these themselves.

## Rendering contract (Vulkan and Metal backends)

`sp_ui_get_frame(ui, pixel_scale)` returns an `SpFrame` with the draw list,
atlas, logical size, pixel scale and clear color.

`SpDrawList` stores:

- **Shape vertices** (`SpShapeVertex`, 60 bytes): quads describing a rounded
  box SDF (`kind == 0`) or a circular arc band (`kind == 1`). For a rounded
  box, the fragment shader computes the signed distance from `(lx, ly)` to a
  box of half-extents `(hx, hy)`; `color`/`color2` give a vertical fill
  gradient; `border_color`/`border` give an outline (outer coverage minus
  inner); `softness > 0` produces a blurred shadow over the expanded quad.
  For an arc, `hx` is the outer radius, `border` is the band thickness, and
  `start_angle`/`sweep_angle` (radians, clockwise from +x) select the filled
  span. Alpha is straight (non-premultiplied).
- **Text vertices** (`SpTextVertex`, 20 bytes): textured quads with UVs into
  the R8 atlas; coverage multiplies the vertex color alpha.
- **Commands** (`SpDrawCmd`): pipeline (`SP_PIPELINE_SHAPE` / `SP_PIPELINE_TEXT`),
  index range within the pipeline's index buffer, and a logical scissor rect.
  Adjacent draws with the same pipeline and clip are batched.

Colors are packed RGBA8 as `r | g<<8 | b<<16 | a<<24`. Coordinates are logical
UI units; the renderer maps them to framebuffer pixels using `SpFrame.scale`.
The shape shader evaluates its anti-aliased edge band in device pixels (via a
pixel-scale push constant), so rounded corners, borders and outlines stay ~1
physical pixel wide on HiDPI/Retina displays. Both backends use dynamic
viewport/scissor (or their equivalents), a logical size and pixel scale passed
like push constants, an UNORM BGRA8 target and a single R8_UNORM atlas texture
with linear sampling, so the two renderers produce matching output;
`spruce_parity` verifies this pixel-for-pixel on macOS. Blending is straight
alpha into an opaque target, so `clear_color.a` should be 1.0. Offscreen
targets on both backends are sized from `SpFrame` (width/height × scale)
rather than from the surface descriptor; readback returns tightly packed BGRA8
bytes. Set `SPRUCE_VK_VALIDATION=1` to enable the Khronos validation layer
(`VK_LAYER_KHRONOS_validation`) and `VK_EXT_debug_utils` message logging when
the layer is installed.

## Platform backends

- **Wayland** (`src/platform/wayland/`): xdg-shell (configure handshake,
  restore-size on un-maximize, wm_base ping), HiDPI content scale via
  wl_output scale + wl_surface.preferred_buffer_scale (compositor v6) +
  fractional-scale-v1, `SP_EVENT_SCALE` when it changes; wl_seat v8 pointer
  with frame-based wheel aggregation (axis_value120 detents > discrete >
  smooth deltas), xkbcommon keymaps, wl_cursor themes that scale with the
  content scale, software key repeat (repeat_info + focus-entry seeding),
  zxdg_decoration_v1 server-side decoration request, output/seat hotplug
  (registry global_remove), window ops (iconify/maximize/fullscreen), and a
  prepare_read/poll/read_events event loop with protocol-error reporting,
  and client-side decoration mode (`sp_window_set_custom_decorations`) for
  header-bar apps, plus `sp_window_begin_move` (xdg_toplevel.move with the
  active press serial) for dragging them.
  Known gap: IME (zwp_text_input_v3) is not implemented yet — plain UTF-8
  text events only.
- **macOS** (`src/platform/macos/`): AppKit window with a CAMetalLayer-backed
  content view, full NSEvent translation (mouse/scroll/keyboard/text with
  UTF-8 composition), `backingScaleFactor` for sharp Retina output (with
  `SP_EVENT_SCALE` on backing changes), window ops (miniaturize/zoom/
  fullscreen), custom-header support (transparent full-size-content titlebar
  with hidden title text; traffic lights stay; dragging via
  `sp_window_begin_move`), and the standard app menu. Known gap: IME
  (`NSTextInputClient`) is not implemented yet, so CJK input methods do not
  compose — same functional gap as Wayland.
- **Windows** (`src/platform/win32/`): plain Win32 (user32) window and message
  loop feeding the same `SpEvent` stream, rendered with the Vulkan renderer
  via `VK_KHR_win32_surface`. Per-Monitor V2 DPI awareness (resolved at
  runtime, system-DPI fallback for older Windows and Wine); content scale is
  the window DPI / 96, `WM_DPICHANGED` fires `SP_EVENT_SCALE` and re-fits the
  window, and sizes are logical = client pixels / scale. Wheel: detents are
  forwarded as ±10 per notch (identical to the Wayland value120 scaling),
  positive dy = up / dx = left. Keyboard: VK-to-SpKey map, native repeat
  (`KF_REPEAT`), `WM_CHAR` UTF-16 text with surrogate pairs converted to
  UTF-8, Control chords treated as shortcuts. `SetCapture` keeps drags feeding
  pointer moves outside the client area, `TrackMouseEvent` drives
  enter/leave, fullscreen is a borderless monitor-rect toggle, and window ops
  (iconify/maximize/fullscreen) mirror the other backends. Custom-header
  support: `sp_window_set_custom_decorations` switches to a borderless
  WS_POPUP style (client size preserved) with WM_NCHITTEST edge-resize zones,
  and `sp_window_begin_move` runs the system caption-drag loop. Known gap:
  IME (Imm32) is not implemented yet — same functional gap as the other
  backends.

## Roadmap

- Clipboard (wl_data_device / NSPasteboard / Win32 clipboard) and IME
  (zwp_text_input_v3 / NSTextInputClient / Imm32) for text input; multiline
  text input
- Runtime font weight/variation construction (faux bold, variable fonts)

## Fonts

Inter and JetBrains Mono subsets are distributed under the SIL Open Font
License 1.1; see `assets/fonts/OFL-Inter.txt` and
`assets/fonts/OFL-JetBrainsMono.txt`. `stb_truetype.h` is public domain / MIT
(see header).
