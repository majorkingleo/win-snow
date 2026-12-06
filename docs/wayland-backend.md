# WinSnow Wayland backend — implementation plan for a low-cost agent

This document is a step-by-step plan to finish the **native Linux/Wayland
backend** of WinSnow. It is written so that a cheap, less-capable coding agent
can follow it without re-deriving the design.

The goal is a first, testable cut: let the existing WinSnow snow/rain engine
run on a Wayland desktop, drawn **behind** the normal windows, with clicks
passing through, and with the same low CPU behaviour as ZSnoW.

## Status

- [x] Fix the two build blockers (section 3) — done.
- [x] Build `build-wayland/wsnow-wayland` (section 5) — done.
- [x] Smoke test snow and rain, 60 fps, ~2.5 % CPU (section 6) — done.
- [x] FPS logging from the render path (section 4.3) — done.
- [x] Follow-up 9.2: HiDPI buffer scale — done (code-complete, needs a
      scale=2 display to verify visually).
- [x] Follow-up 9.3: output hot-plug and unplug — done.
- [x] Follow-up 9.5: `--behind-windows off` chooses the OVERLAY layer — done.
- [x] Follow-up 9.4: lying snow on windows — implemented in Phases 1–4 of
      `docs/wayland-lying-snow.md` (window-provider abstraction; rectangles come
      from a KWin script over D-Bus, since no standard Wayland protocol exposes
      them). sway/Hyprland providers remain as the stretch Phase 5.

Valgrind reports 0 memory errors over a full start/run/exit cycle.

---

## 1. Background in two paragraphs

WinSnow is currently a Windows-only program (`wsnow.exe`). The snow physics,
the rain physics, the software renderer, the sprite cache and the config parser
are already platform independent. They are the files under `src/snow/` and
`src/common/` that do **not** include `windows.h`:

- `src/snow/engine.cpp` / `engine.h` — snow simulation
- `src/snow/rain.cpp` / `rain.h` — rain simulation
- `src/snow/renderer.cpp` / `renderer.h` — writes premultiplied ARGB pixels
- `src/snow/flake.cpp` / `flake.h` — loads XPM flake pixmaps, sprite cache
- `src/snow/pile.cpp` / `pile.h` — lying snow (currently unused on Wayland)
- `src/common/config.cpp` / `config.h` — INI + CLI parsing

The Windows-specific part is the *presentation* layer (`overlay.cpp`,
`animator.cpp`, `tray.cpp`, `app.cpp`, `main.cpp`). A Linux port only needs a
replacement presentation layer.

ZSnoW (`../ZSnoW`) already implements the same idea for Wayland and uses much
less CPU than xsnow's X11 code. Its technique is:

1. one `zwlr_layer_shell_v1` **background** surface per `wl_output`,
2. two `wl_shm` buffers per surface (double buffering),
3. render straight into the mapped buffer, then `wl_surface_attach` +
   `wl_surface_damage` + `wl_surface_commit`,
4. pace with `wl_surface_frame` callbacks (no busy loop, no X11 pixmap copies).

Do **not** copy ZSnoW's Zig source (it is CC BY-NC-SA). Re-implement the
technique in fresh C++, which is what the started files already do.

The project conventions and licensing rules are in `docs/PLAN.md`. New code
gets the GPL header from `docs/HEADER.txt`.

---

## 2. What already exists on disk

The following files were started and are a good base. **Leave them in place**
and only patch what is listed in section 4.

| File | Purpose | Status |
| --- | --- | --- |
| `src/wayland/main.cpp` | Whole Wayland backend (registry, output, layer shell, shm double buffer, frame loop, cleanup) | Written, syntax-clean after the two fixes in section 4 |
| `scripts/build-wayland.sh` | Generates protocol bindings and links `build-wayland/wsnow-wayland` | Written, needs one include path |
| `resources/protocols/wlr-layer-shell-unstable-v1.xml` | Vendored wlr-layer-shell protocol (version 5) | Downloaded, needs one rename |
| `build-wayland/` | Build output directory (untracked) | Generated protocol files already present |

`src/wayland/main.cpp` already:

- parses the same CLI as `wsnow.exe` (`--type`, `--particles`, `--speed`,
  `--scale`, `--color`, `--ignore`, `--config`, plus `--quit-after-ms`),
- loads flake patterns from `resources/pixmaps/flake0.xpm … flake6.xpm`,
- connects to the Wayland display and binds `wl_compositor`, `wl_shm`,
  `zwlr_layer_shell_v1` and every `wl_output`,
- creates one click-through background layer surface per output,
- double-buffers with `memfd_create` + `mmap` + `wl_shm`,
- runs the snow/rain engines on `wl_surface_frame` callbacks,
- tears everything down on exit.

---

## 3. The two blocking issues (do these first)

The build was aborted before producing a binary. Two small problems must be
fixed before `scripts/build-wayland.sh` can link. They are verified.

### Fix A — add the `src/snow` include path

`src/wayland/main.cpp` includes `engine.h`, `renderer.h`, etc. Those live in
`src/snow/`, but the build script only adds `-I "$ROOT/src"`.

**File:** `scripts/build-wayland.sh`
**Action:** in the `INCLUDES` array, add one line right after
`-I "$ROOT/src"`:

```bash
  -I "$ROOT/src/snow"
```

### Fix B — `namespace` is a C++ keyword in the generated header

The vendored protocol XML names one argument `namespace`. `wayland-scanner`
copies that name into the generated C header, which then fails to compile as
C++ (`expected ',' or '...' before 'namespace'`).

**File:** `resources/protocols/wlr-layer-shell-unstable-v1.xml`
**Action:** change line 67 from:

```xml
      <arg name="namespace" type="string" summary="namespace for the layer surface"/>
```

to:

```xml
      <arg name="name_space" type="string" summary="namespace for the layer surface"/>
```

Argument names are only used in generated code and documentation; the wire
protocol is unaffected. After the edit, delete the stale generated header so
the build script regenerates it:

```bash
rm -f build-wayland/gen/wlr-layer-shell-unstable-v1-client-protocol.h \
      build-wayland/gen/wlr-layer-shell-unstable-v1-protocol.c
```

---

## 4. Optional but recommended cleanup

1. **Guard `_GNU_SOURCE`** in `src/wayland/main.cpp`. g++ predefines it, so the
   unconditional `#define _GNU_SOURCE` produces a harmless warning. Replace:

   ```cpp
   #define _GNU_SOURCE   // memfd_create
   ```

   with:

   ```cpp
   #ifndef _GNU_SOURCE
   #define _GNU_SOURCE   // memfd_create
   #endif
   ```

2. **Ignore the build directory.** Add one line to `.gitignore`:

   ```
   /build-wayland/
   ```

3. **Log the FPS while the animation is running.** The current stats line only
   prints when the Wayland socket has been idle for 5 s, which almost never
   happens during animation. This is cosmetic; the startup log already proves
   the app runs. If desired, log in `renderFrame()` in `src/wayland/main.cpp`
   every 5 s instead of (or in addition to) the idle path in `mainLoop()`.

---

## 5. Build

Requirements (already present on the test machine, CachyOS/Arch):

- `g++`, `gcc`
- `wayland-client` and `wayland-scanner` (`pkg-config wayland-client` must work)
- `wayland-protocols` for `xdg-shell.xml`
- the vendored `resources/protocols/wlr-layer-shell-unstable-v1.xml` (no
  system `wlr-protocols` package needed)

Run:

```bash
cd /home/martin/programs/win-snow
scripts/build-wayland.sh
```

Expected result: a binary at `build-wayland/wsnow-wayland`.

The script regenerates protocol bindings into `build-wayland/gen/` and compiles
the platform-independent sources plus `src/wayland/main.cpp`, then links with
`-lwayland-client`.

---

## 6. Smoke test

The machine runs a Wayland session (KDE KWin) and the compositor advertises
`zwlr_layer_shell_v1` (version 5). Confirm before running:

```bash
echo "$XDG_SESSION_TYPE"      # should print: wayland
wayland-info | grep layer_shell
```

Run for a bounded 3 seconds (the `--quit-after-ms` test hook already exists):

```bash
build-wayland/wsnow-wayland --type snow --particles 150 --quit-after-ms 3000
```

Expected output on stderr:

```
[wsnow] loaded 7 flake patterns
[wsnow] 1 output(s), type=snow particles=150 speed=1.00 scale=1 color=FFFFFF
[wsnow] layer surface created for output <NAME>
```

Then the process exits by itself. A normal interactive run is:

```bash
build-wayland/wsnow-wayland --type snow --particles 150
# stop with Ctrl-C
```

Rain works the same way:

```bash
build-wayland/wsnow-wayland --type rain --particles 300 --quit-after-ms 3000
```

What to look for on screen:

- snow falls **behind** the application windows, above the wallpaper,
- clicking anywhere reaches the window underneath (click-through),
- no window appears in the task bar.

---

## 7. If it does not build or run

- **`engine.h: No such file or directory`** → Fix A was not applied.
- **`expected ',' or '...' before 'namespace'`** → Fix B was not applied, or the
  stale generated header was not deleted.
- **`cannot connect to the Wayland display`** → not running inside a Wayland
  session, or `WAYLAND_DISPLAY`/`XDG_RUNTIME_DIR` is wrong.
- **`does not support zwlr_layer_shell_v1`** → the compositor lacks wlr-layer
  shell (GNOME needs the `xwayland-shell`-like extension; KWin, sway, Hyprland,
  wlroots compositors support it).
- **Blank or black surface instead of snow** → the buffer is rendered but the
  pixel format may be interpreted differently. The renderer writes premultiplied
  ARGB (`0xAARRGGBB`). ZSnoW does the same with `WL_SHM_FORMAT_ARGB8888`, so
  visual behaviour should match ZSnoW. If flakes look too dark, the compositor
  is treating the data as straight alpha; this is a known nuance and is not a
  first-cut blocker.

---

## 8. Explicitly out of scope for this cut

The first cut deliberately skips several WinSnow features. Do not try to
implement them yet; just keep the boundary clean.

- **Tray icon and menu** — Wayland has no global tray protocol; this needs a
  compositor-specific StatusNotifier/D-Bus implementation later.
- **Lying snow on windows** — implemented via a window provider; see
  `docs/wayland-lying-snow.md`. Rectangles come from a KWin script (D-Bus) or a
  FIFO producer, because no standard protocol exposes toplevel rects. On KWin,
  run `scripts/install-kwin-script.sh` once to enable it.
- **HiDPI buffer scale** — the surface uses buffer scale 1, so on `scale=2`
  outputs the compositor upscales the logical-size buffer (slightly soft but
  functional). Proper scaling needs the renderer to write at
  `width*scale × height*scale` and `wl_surface_set_buffer_scale(surface, scale)`.
- **Hot-plug of outputs** — outputs discovered at startup only;
  `wl_registry.global_remove` is a no-op.
- **`--behind-windows off`** — the layer is always `BACKGROUND`. Moving it to
  `OVERLAY` would need `zwlr_layer_surface_v1_set_layer` and a re-config path.
- **Settings application** — `wsnow-settings.exe` is Windows/FOX only.

---

## 9. Suggested follow-up order after the smoke test passes

1. Fix the FPS logging (section 4.3).
2. Implement proper HiDPI: store `wl_output.scale`, set buffer scale, allocate
   `width*scale × height*scale`, and either add a scale parameter to the
   renderer or render at logical size and scale coordinates.
3. Implement hot-plug: handle `wl_registry.global_remove` and the second
   `wl_output.done` (reconfigure) path.
4. Revisit lying snow with a compositor-specific window list (wlr-foreign-toplevel
   only gives titles/app-ids, not rectangles, so this may stay limited).
5. Add a `--behind-windows off` option using `zwlr_layer_surface_v1_set_layer`.

---

## 10. Diagnosing a stutter

Frame callbacks (not a timer) drive the animation, so when the flakes stop for a
moment, the compositor stopped sending frames — the client cannot cause or fix
that. To tell the two apart, run with `WSNOW_FRAME_STATS=1`:

```bash
WSNOW_FRAME_STATS=1 build-wayland/wsnow-wayland
# [wsnow] 57 fps (283 frames)
# [wsnow] stutter: 5 gap(s) > 50 ms, worst 93.1 ms, 20 frames lost, render worst 0.91 ms
```

`render worst` is the time spent drawing a frame inside this process. A low
value with a non-zero `stutter` means the compositor was late: it withheld
frame callbacks across several vblanks. Measured on KWin 6.8 / NVIDIA with
plasmashell running, this is a ~60-120 ms gap roughly once a second; with
`kill -STOP $(pgrep -x plasmashell)` the same build reported 59-60 fps, no gaps,
while the machine was at load average 17. So before blaming the snow: check
the numbers, and compare against another animation if in doubt (a plain
`es2gears_wayland`, or a stop/continue test of a suspect helper process).

---

## 11. Reference map

| What | Where |
| --- | --- |
| Wayland backend to finish | `src/wayland/main.cpp` |
| Build script | `scripts/build-wayland.sh` |
| Vendored layer-shell protocol | `resources/protocols/wlr-layer-shell-unstable-v1.xml` |
| Low-CPU technique reference (read, do not copy) | `../ZSnoW/src/LayerSurface.zig`, `../ZSnoW/src/DoubleBuffer.zig`, `../ZSnoW/src/Wayland.zig` |
| Platform-independent engine to reuse | `src/snow/engine.{h,cpp}`, `rain.{h,cpp}`, `renderer.{h,cpp}`, `flake.{h,cpp}` |
| Native unit tests (already passing) | `scripts/test-engine-linux.sh` |
| Project conventions / licensing | `docs/PLAN.md`, `docs/HEADER.txt` |
