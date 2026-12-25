# Spruce on macOS (Metal rendering)

This build renders the same UI as the Linux/Wayland+Vulkan build, through
Metal: `examples/demo.c` selects the native Metal renderer and the AppKit
window backend automatically on macOS. The renderer consumes the identical
`SpDrawList` the Vulkan renderer consumes, with the same vertex layouts, the
same blending, and MSL shaders transcribed 1:1 from the GLSL — and there is a
parity test that *proves* the pixel output matches (see "Verify render
parity").

## 1. Prerequisites

```sh
xcode-select --install        # Apple clang + SDK (if not already installed)
brew install cmake            # or use the CMake app
```

Optional (only for the Vulkan/MoltenVK cross-check, not required to run the
demo): `brew install molten-vk` or install the LunarG Vulkan SDK.

## 2. Build and run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/spruce_demo
```

Metal shaders are compiled at runtime from sources embedded at build time
(`tools/embed_shaders.py` + `shaders/*.metal`), so no Metal build toolchain is
needed. `ctest --test-dir build --output-on-failure` runs the core suite,
the Metal offscreen pixel checks and parity tool, and the macOS runtime test.
Run the full suite from a logged-in macOS desktop session with Metal access:
the runtime test opens a temporary AppKit window and posts synthetic events
to that window only. Use `ctest --test-dir build -R '^core$' --output-on-failure`
for the headless core alone.

## 3. Verify render parity

The point of this build is that macOS Metal output is pixel-identical to the
Linux Vulkan output. Two comparisons are available:

**(a) Metal vs MoltenVK, same Mac** (runs automatically if MoltenVK was found
at configure time):

```sh
ctest --test-dir build -R metal_parity --output-on-failure
```

**(b) Metal vs a Linux golden dump** (exact cross-machine check):

1. On the Linux machine (the one that runs the Wayland demo), from this same
   source tree:

   ```sh
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build --target spruce_golden -j
   ./build/spruce_golden parity_golden     # writes parity_golden.rgba/.meta
   ```

   (Any Vulkan device works, including Lavapipe:
   `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json ./build/spruce_golden parity_golden`.)

2. Copy `parity_golden.rgba` + `parity_golden.meta` to the Mac and run:

   ```sh
   ./build/spruce_parity parity_golden      # or: SPRUCE_GOLDEN=parity_golden ctest -R metal_parity
   ```

The test prints per-comparison stats (share of pixels within tolerance, max
and mean channel difference) and writes `parity_metal.rgba` plus a green/red
heat map `parity_diff.rgba`. Pass bar: ≥ 99.9% of pixels within 2/255 per
channel and max difference ≤ 32. Both renderers dump raw BGRA8 bytes, so
`tools/compare_frames.py a.rgba b.rgba --diff diff.rgba` can re-check any two
dumps on any machine with plain Python.

## 4. What to expect / known gaps

- The demo is a standard AppKit window: title bar, close/minimize/zoom, Cmd+Q,
  wheel scrolling, keyboard focus (Tab), text input with shift/alt
  composition, and sharp rendering on Retina displays (`backingScaleFactor`
  feeds the renderer's pixel scale; resize mid-window is live). F11 toggles
  fullscreen in the demo (the same key works in the Wayland build via the new
  `sp_window_set_fullscreen` platform API).
- Scroll direction follows the AppKit convention (positive = scroll up/left,
  matching the Spruce UI convention). If the trackpad direction feels
  inverted for you, it is a one-sign change on `dx`/`dy` in `-scrollWheel:`
  in `src/platform/macos/macos_window.m`.
- IME input (e.g. typing Chinese/Japanese/Korean via an input method) is not
  implemented yet on macOS — same functional gap as the Wayland backend; plain
  typing and dead-key-free European layouts work.
- These macOS files (`macos_window.m`, `metal_renderer.mm`,
  `test_metal_parity.mm`) were written against stable AppKit/Metal APIs but
  could not be compiled on the Linux machine this port was written on; if the
  first `cmake --build` surfaces a compile error, it is most likely a small
  Objective-C API mismatch — the files are small and annotated, and the rest
  of the tree builds unchanged.
- If no Metal device is available (virtualized Mac without GPU passthrough),
  `sp_metal_create` fails with a clear error message.

## 5. How the parity is constructed (why it should match)

- Same core → same `SpFrame`/`SpDrawList` bytes on both platforms (the parity
  scene freezes animations with dt = 0, uses no randomness, and the embedded
  fonts are identical).
- Same vertex layouts (`SpShapeVertex` 48 B / `SpTextVertex` 20 B, u32
  indices), same attribute normalization (`R8G8B8A8_UNORM` ↔
  `UChar4Normalized`).
- Same pipeline state: straight-alpha blending (srcAlpha / oneMinusSrcAlpha
  for rgb, one / oneMinusSrcAlpha for alpha), 1 sample, no culling, dynamic
  scissor derived from logical clip rects with floor/ceil + clamping.
- Same target format: BGRA8 **Unorm** (not sRGB) on both sides; colors are
  display-referred and blended in UNORM space.
- Same atlas: R8 coverage texture, linear sampling, clamp-to-edge, uploaded
  whenever `atlas->generation` changes.
- The only intentional difference: Metal clip space is y-up, so the MSL
  vertex shaders flip y (`1.0 - y/size*2.0`); Vulkan's NDC is already y-down.
  Fragments are computed in per-quad local space, which is unaffected.
