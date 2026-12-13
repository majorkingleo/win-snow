# WinSnow Wayland — lying snow via a window provider

This document is the implementation plan for **lying snow on Wayland**: snow
that settles on the top edge of every application window and on the floor.
It is the follow-up to `docs/wayland-backend.md` and is written so a cheaper
coding agent can execute it step by step.

The engine side already exists: `Piles`, `Ledge`, `WindowRect`, `buildLedges()`
and `Engine::update()`'s landing / shake-off logic live in the platform
independent `src/snow/pile.{h,cpp}` and `src/snow/engine.cpp`. The Windows build
(`src/snow/app.cpp::updateLedges`) only feeds it a list of window rectangles
once in a while. The Wayland backend needs the same thing — it just has to
obtain the rectangles from a compositor that does not hand them out for free.

---

## Status

- [x] Phase 1 — abstraction, snapshot format, FIFO transport, engine wiring.
- [x] Phase 2 — D-Bus transport (libdbus-1, optional at build time).
- [x] Phase 3 — KWin script deliverable + installer.
- [x] Phase 4 — config keys, docs.
- [ ] Phase 5 (stretch) — sway / Hyprland pull providers.

---

## 1. Background — what is and is not available (verified)

Verified live on the development machine (KWin 6 / Plasma, single 2560×1440
output at scale 1):

| Source | Geometry? | Usable by us? |
| --- | --- | --- |
| `ext-foreign-toplevel-list-v1`, `zwlr_foreign_toplevel_management` | **no** (title/app_id/state only) | no — identity only |
| `org_kde_plasma_window_management` (Wayland) | yes — `geometry`, `client_geometry`, `get_stacking_order` | **no** — spec says *"Only one client can bind this interface at a time"* and *"Regular clients must not use this protocol"*; the Plasma panel owns the slot |
| `org.kde.KWin.getWindowInfo(uuid)` (D-Bus) | yes — `x,y,width,height`, `resourceClass`, `skipTaskbar`, … | yes, but **no list-all method**; needs uuids from elsewhere |
| KWin scripting (`org.kde.kwin.Scripting`) | yes — `workspace.windowList()` → `.frameGeometry`, `.internalId`, `.skipTaskbar` | **yes** — the sanctioned path on KWin |
| sway IPC (`swaymsg -t get_tree`) | yes — `rect.{x,y,width,height}` | yes (sway) |
| Hyprland (`hyprctl clients -j`) | yes — `at:[x,y]`, `size:[w,h]` | yes (Hyprland) |
| `wl_output.geometry` | position `x,y`, physical size, mode | yes — already bound, used for output origin |

Consequences for this plan:

- There is **no portable** Wayland source. We need a per-compositor
  **window provider** behind one small interface.
- On KWin the only realistic path is a **KWin script** that pushes rectangles
  out. KWin scripts have `callDBus(...)` but no file-system write API, so the
  transport for KWin is **D-Bus**, not a FIFO.
- A **FIFO** transport is still worth having: it is trivially testable and lets
  a shell / sway / Hyprland bridge push rectangles without our binary knowing
  how to query the compositor. So we implement both transports and select one.

---

## 2. Architecture — the `WindowProvider` abstraction

One interface, several implementations. The provider produces **snapshots** of
all eligible top-level windows in **global compositor coordinates**, topmost
first. Everything below that (per-output translation, ledge building, pile
updates) is compositor independent and already exists.

```
                    push (event)                pull (timer)
   KWin script ──D-Bus──┐                 ┌── swaymsg ── sway
                        ▼                 │
                   ┌──────────────────┐   │
   any script ──FIFO──► WindowProvider ◄──┘  hyprctl ── Hyprland
                   └────────┬─────────┘
                            │ snapshot: vector<WindowRect> (global px)
                            ▼
        per output: translate to layer-local device px, buildLedges(),
                    snow.piles().setLedges(...)
```

New files (all under `src/wayland/`):

| File | Contents |
| --- | --- |
| `window_provider.h` | `WindowRect` is reused from `pile.h`; declares the `WindowProvider` interface, `WindowSnapshot`, and helpers `parseWindowSnapshot()` / `hashWindowId()`. |
| `window_provider.cpp` | Snapshot parser, id hashing, shared filtering, factory `createWindowProvider(config, *log)`. |
| `provider_fifo.cpp` | FIFO transport (`$XDG_RUNTIME_DIR/wsnow/ledges.fifo`). |
| `provider_dbus.cpp` | D-Bus service transport (compiled only with `-DWSN_HAVE_DBUS=1`). |
| `provider_pull.cpp` | sway / Hyprland pull providers (Phase 5). |

Proposed interface (concrete, adjust naming as you like):

```cpp
// window_provider.h
#pragma once
#include "pile.h"          // wsn::WindowRect
#include <memory>
#include <string>
#include <vector>

namespace wsn::wayland {

struct WindowSnapshot
{
    std::vector<WindowRect> windows;   // global compositor px, topmost first
    std::uint64_t           serial{0}; // bumped on every new snapshot
};

class WindowProvider
{
public:
    virtual ~WindowProvider() = default;

    /// Human readable name for the log ("dbus", "fifo", "sway", ...).
    virtual const char * name() const = 0;

    /// File descriptor to add to the Wayland poll set, or -1 for pure pull
    /// providers. When it becomes readable call onReadable().
    virtual int pollFd() const { return -1; }
    virtual void onReadable() {}

    /// Periodic tick for pull providers (dt in seconds). Push providers do
    /// nothing here. Called from the main loop at a fixed cadence.
    virtual void tick( double /*dt*/ ) {}

    /// Returns true and fills `out` when a snapshot newer than the last call
    /// is available.
    virtual bool takeSnapshot( WindowSnapshot & /*out*/ ) { return false; }
};

std::unique_ptr<WindowProvider> createWindowProvider( const Config & config,
                                                     bool * enabled );

/// Parses the line based snapshot format (section 3). Returns false on a
/// malformed payload (empty result is fine).
bool parseWindowSnapshot( const std::string & text, WindowSnapshot & out );

/// Stable-per-run id for a window token (uuid string, or any token).
std::uintptr_t hashWindowId( const std::string & token );

} // namespace wsn::wayland
```

---

## 3. The snapshot format (transport neutral)

Both transports carry the **same** UTF-8 text. One snapshot is a full replace,
delimited so the reader knows when the set is complete:

```
BEGIN
<id> <x> <y> <width> <height> <app_id or ->
<id> <x> <y> <width> <height> <app_id or ->
END
```

- `<id>` — a token without spaces that is stable while the window lives (KWin:
  `internalId` uuid; FIFO producers: anything, e.g. a window title hash). It is
  hashed with `hashWindowId()` to fill `WindowRect::id`, so a pile follows its
  window when it moves.
- `<x> <y> <width> <height>` — integers, **global compositor logical
  coordinates** (the same space KWin's `frameGeometry` and `wl_output.geometry`
  x/y use).
- `<app_id>` — optional, informational only (logged, not used by the engine).
- Lines are ordered **topmost first** (see §8 on ordering accuracy). Whitespace
  separated; the app_id may contain spaces and is simply the rest of the line.
- Unknown lines are ignored; a snapshot without `BEGIN`/`END` is ignored.

Parsing rule in `parseWindowSnapshot()`: only accept the region between the
last `BEGIN` and the following `END`; tolerate leading/trailing garbage so a
FIFO reader that starts mid-stream still recovers at the next `BEGIN`.

---

## 4. Transport A — FIFO (Phase 1, always available)

Purpose: compositor-independent, trivially testable, and a landing spot for
scripts.

- Path: `$XDG_RUNTIME_DIR/wsnow/ledges.fifo` (create the directory, `0700`).
- Create with `mkfifo()` if missing; open `O_RDWR | O_NONBLOCK` (the `O_RDWR`
  trick keeps a reader from seeing EOF when the writer closes).
- Add the fd to the poll set; on readable, read into a buffer, keep the tail
  after the last `BEGIN`, and parse every complete `BEGIN…END` block.
- On success, bump `serial` and store the snapshot.

Producer examples (also the Phase 1 test):

```bash
FIFO="${XDG_RUNTIME_DIR}/wsnow/ledges.fifo"
# one fake window: id=1  x=200 y=300 w=800 h=500
printf 'BEGIN\n1 200 300 800 500 demo\nEND\n' > "$FIFO"
```

The FIFO is opened by the app; a plain `printf > fifo` opens/closes a writer for
that one snapshot. Parsing of partial reads must therefore survive the writer
coming and going.

---

## 5. Transport B — D-Bus (Phase 2, KWin)

Purpose: the channel a KWin script can actually use (`callDBus`).

- Bus: **session bus**. Dependency: `libdbus-1` via `pkg-config dbus-1`
  (verified present: 1.16.4). Compile the transport only when the build script
  finds it; define `WSN_HAVE_DBUS=1`. If it is absent, `createWindowProvider`
  falls back to FIFO / none and logs why.
- Well-known name: `org.winsnow.WindowProvider`
  (`DBUS_NAME_FLAG_DO_NOT_QUEUE`; if already owned, disable and log).
- Object path: `/org/winsnow/WindowProvider`
- Interface: `org.winsnow.WindowProvider`
- Methods:
  - `Update(s snapshot)` — replace the whole set (the §3 text).
  - `Clear()` — no windows (e.g. script unloaded / session locked).
- Implementation notes (low level libdbus-1, no glib):
  - `dbus_bus_get(DBUS_BUS_SESSION, …)`, `dbus_bus_request_name(...)`.
  - `dbus_connection_register_object_path(conn, path, &vtable, this)` with a
    `DBusObjectPathVTable::message_function` that reads the string argument via
    `DBusMessageIter` and calls `parseWindowSnapshot`.
  - Integrate into the existing poll loop: `dbus_connection_get_unix_fd()`
    returns the socket; add it to the `pollfd` array next to the Wayland fd, and
    on `POLLIN` call `dbus_connection_read_write_dispatch(conn, 0)`.
  - `dbus_connection_set_exit_on_disconnect(conn, FALSE)`.
- All D-Bus calls come from the same session (the KWin script running inside
  KWin connects to the same bus).

Manual test without KWin:

```bash
gdbus call --session --dest org.winsnow.WindowProvider \
  --object-path /org/winsnow/WindowProvider \
  --method org.winsnow.WindowProvider.Update \
  'BEGIN
1 200 300 800 500 demo
END'
```

The provider releases its name again when it is torn down (a reload can switch
lying snow off and back on); the object path is unregistered in the same step.

### Control channel — `org.winsnow.Control`

The settings window needs a way to make a running instance re-read its file.
That cannot live on the provider above: the provider only exists while lying
snow is on, and turning lying snow on is exactly what a file change may do. It
gets its own name, created whenever the instance starts:

- Name/path/interface: `org.winsnow.Control`, `/org/winsnow/Control`
- Method: `Reload() -> s` — returns `reloading` right away; the main loop then
  re-reads the config (command line flags still win), reconfigures the engines,
  rebuilds the layer surfaces when `--behind-windows` or the monitor filter
  changed (the layer is fixed at surface creation) and recreates the window
  provider when lying snow, the particle type or the transport changed.

```bash
qdbus6 org.winsnow.Control /org/winsnow/Control org.winsnow.Control.Reload
```

---

## 6. Pull providers — sway / Hyprland (Phase 5, stretch)

Same interface, `pollFd() == -1`; `tick()` runs the tool at ~4 Hz (roughly the
Win32 `WINDOW_SCAN_SECONDS = 0.1`, but 4 Hz is plenty for lying snow).

- sway: `swaymsg -t get_tree -r` → walk the JSON tree, take nodes with
  `app_id != null` and a non-degenerate `rect`. (swaymsg verified present.)
- Hyprland: `hyprctl clients -j` → each client `at:[x,y]`, `size:[w,h]`.
- JSON parsing: no JSON library in the project. Either add a ~100-line
  recursive-descent JSON reader (`src/wayland/json_lite.{h,cpp}`), or pipe
  through `jq` when present (`swaymsg … | jq -r '…'`). Prefer a tiny in-tree
  parser to avoid a runtime dependency; mark this phase optional.
- Selected only when `window_provider = auto` and the tool exists, or when
  named explicitly.

---

## 7. KWin script deliverable (Phase 3)

Files:

```
scripts/kwin/wsnow-ledges/
  metadata.json
  contents/code/main.js
scripts/install-kwin-script.sh      # install + enable + reconfigure
```

`metadata.json` (KPlugin, KWin script):

```json
{
  "KPlugin": {
    "Id": "wsnow-ledges",
    "Name": "WinSnow ledges",
    "Description": "Pushes window rectangles to WinSnow for lying snow",
    "Version": "1.0",
    "License": "GPL-3.0-or-later"
  },
  "X-Plasma-API": "javascript",
  "X-Plasma-MainScript": "code/main.js"
}
```

`contents/code/main.js` (sketch):

```js
const SERVICE = "org.winsnow.WindowProvider";
const PATH    = "/org/winsnow/WindowProvider";
const IFACE   = "org.winsnow.WindowProvider";

function snapshot() {
    let s = "BEGIN\n";
    // TODO: sort topmost-first if a stacking accessor exists; see §8.
    const list = workspace.windowList();
    for (const w of list) {
        if (w.skipTaskbar || w.minimized || w.deleted) continue;
        const g = w.frameGeometry;
        if (g.width < 24 || g.height < 16) continue;
        s += w.internalId + " " +
             Math.round(g.x) + " " + Math.round(g.y) + " " +
             Math.round(g.width) + " " + Math.round(g.height) + " " +
             (w.resourceClass || "-") + "\n";
    }
    s += "END\n";
    return s;
}

function push() {
    callDBus(SERVICE, PATH, IFACE, "Update", snapshot());
}

function watch(w) {
    w.frameGeometryChanged.connect(push);
}

push();                              // initial full snapshot on load
workspace.windowAdded.connect(function (w) { watch(w); push(); });
workspace.windowRemoved.connect(push);
workspace.windowList().forEach(watch);
```

`install-kwin-script.sh` (no-op safe, documented):

```bash
install -d "$HOME/.local/share/kwin/scripts/wsnow-ledges/contents/code"
cp metadata.json .../wsnow-ledges/
cp contents/code/main.js .../wsnow-ledges/contents/code/
kwriteconfig6 --file kwinrc --group Plugins --key wsnow-ledgesEnabled true
qdbus org.kde.KWin /KWin reconfigure || qdbus6 org.kde.KWin /KWin reconfigure
```

This is the Phase 3 verification path: with wsnow-wayland running and the
provider active, real windows get snow on their top edge.

---

## 8. Engine integration (compositor independent)

Add to `src/wayland/main.cpp`:

1. **Store the output origin and DPI.** Extend `Output`:
   ```cpp
   int outX = 0, outY = 0;        // wl_output.geometry x,y (global logical)
   int physWidthMm = 0, physHeightMm = 0;
   int modeWidth = 0, modeHeight = 0;   // from wl_output.mode (device px)
   ```
   Fill them in the existing `outputGeometry` / `outputMode` stubs (currently
   empty). `dpi()` helper:
   ```cpp
   double dpi = (physWidthMm > 0) ? modeWidth * 25.4 / physWidthMm : 96.0;
   ```

2. **Enable lying snow.** In `configureOutput()` replace
   `snowParams.lyingSnow = false;` with the config value and set the pile
   height like the Windows build:
   ```cpp
   snowParams.lyingSnow = config.lying_snow && config.type == ParticleType::Snow;
   snowParams.pileHeight = config.snow_height_cm / 2.54 * dpi;   // device px
   ```
   The engine runs in device pixels (§ wayland-backend.md HiDPI), so piles and
   rectangles must be device pixels too.

3. **Translate global → layer-local device pixels** (mirror `app.cpp`):
   ```cpp
   void updateLedges( App & app, const std::vector<WindowRect> & global )
   {
       for( auto & out : app.outputs ) {
           std::vector<WindowRect> local;
           local.reserve( global.size() );
           for( const WindowRect & w : global ) {
               WindowRect r;
               r.id     = w.id;
               r.left   = static_cast<int>( std::lround( (w.left  - out->outX) * out->scale ) );
               r.top    = static_cast<int>( std::lround( (w.top   - out->outY) * out->scale ) );
               r.right  = static_cast<int>( std::lround( (w.right - out->outX) * out->scale ) );
               r.bottom = static_cast<int>( std::lround( (w.bottom- out->outY) * out->scale ) );
               // drop rectangles fully off this output
               if( r.right <= 0 || r.bottom <= 0 ||
                   r.left >= out->pixelWidth || r.top >= out->pixelHeight ) continue;
               local.push_back( r );
           }
           auto ledges = buildLedges( local, out->pixelWidth, out->pixelHeight,
                                      app.config.behind_windows );
           out->snow.piles().setLedges( ledges, &local );
       }
   }
   ```
   `buildLedges`, `WindowRect`, `Ledge` come from `pile.h` — no Windows code.

4. **Drive it from the snapshot.** In `mainLoop`, when a provider snapshot
   arrives, call `updateLedges(app, snap.windows)`. Only when
   `config.lying_snow && type == Snow`. Also clear once (`setLedges({})`) when
   the provider reports no windows (e.g. `Clear()`).

5. **Poll set.** Add `provider->pollFd()` to the `pollfd` array in `mainLoop`
   (alongside the Wayland fd). On its readability call `provider->onReadable()`.
   Call `provider->tick(dt)` on the existing timeout branch. Take snapshots
   after dispatch and after each tick.

The engine already does the rest: `Engine::update()` lands flakes onto
`Piles`, shakes snow off moved windows (`takeReleased()` + `blow()`), and
flushes piles of closed windows. **No engine change is required.**

### Ordering

`buildLedges()` expects windows **topmost first** so it knows which windows
cover which. The Windows backend gets that order from `EnumWindows`;
`workspace.windowList()` is in no particular order, but
`workspace.stackingOrder` is, bottom to top, so the script reverses it before
building the snapshot (verified live with two overlapping windows: the front
one ends up first). The old list order made the snow drawn on top of the
windows ignore a covering window that happened to be listed later.

### Rendering / Z-order note

The default layer is `BACKGROUND` (behind windows). Piles drawn exactly on a
window's top edge would then be hidden *by that window*. For clearly visible
lying snow, run with `--behind-windows off` (the `OVERLAY` layer), which
matches the Windows topmost behaviour. Mention this in the README/plan; do not
silently change the default.

Behind the windows a ledge is left whole on purpose: the compositor already
hides the covered part of a pile, row by row, so a drift can continue behind an
overlapping window and stick out above it. Clipping the ledge where another
window covered the row above the top edge (the earlier behaviour) chopped every
such pile off with a vertical wall of snow at that window's edge, which looked
like the snow belonged to the wrong window.

---

## 9. Config additions (Phase 4)

In `src/common/config.{h,cpp}` (shared with the Windows build — additive only):

| Key / flag | Values | Default | Meaning |
| --- | --- | --- | --- |
| `window_provider` / `--window-provider` | `auto`, `none`, `dbus`, `fifo`, `sway`, `hyprland` | `auto` | where rectangles come from |

`auto` resolution order: `dbus` if built and name acquired → `fifo` if the app
created the FIFO → `sway`/`hyprland` if the tool exists → `none`.
Log the chosen provider once at startup. If `lying_snow` is on but the provider
is `none`, log a single explanatory line and keep snow falling without piles.

`--snow-height` and `--lying-snow` already exist and keep working.

---

## 10. Step-by-step implementation (one commit per phase)

### Phase 1 — abstraction, format, FIFO, wiring

1. Add `src/wayland/window_provider.h` + `.cpp` (interface, parser, hashing,
   factory that returns a FIFO provider or null; `DBUS`/pull stubs return null
   for now).
2. Add `src/wayland/provider_fifo.cpp`.
3. Extend `Output` with origin/DPI fields; fill `outputGeometry`/`outputMode`.
4. In `configureOutput()` honour `lying_snow` and compute `pileHeight`.
5. Add `updateLedges()`; call it when a snapshot arrives.
6. Wire `pollFd()`/`onReadable()`/`tick()` into `mainLoop`.
7. Put the new sources in `scripts/build-wayland.sh`.
8. **Test:** run the app, then `printf 'BEGIN\n1 200 300 800 500 demo\nEND\n' > $XDG_RUNTIME_DIR/wsnow/ledges.fifo` and watch snow accumulate on the fake ledge (use `--behind-windows off` to see it). Also verify no regression with the provider off.
9. Commit: *"Wayland: window provider abstraction, snapshot format, FIFO transport, lying snow"*.

### Phase 2 — D-Bus transport

1. Add `src/wayland/provider_dbus.cpp` guarded by `WSN_HAVE_DBUS`.
2. Build script: `pkg-config --exists dbus-1` → add `dbus-1` cflags/libs and
   `-DWSN_HAVE_DBUS=1`, compile and link the file; otherwise skip it.
3. Factory: prefer D-Bus in `auto`, fall back to FIFO.
4. Integrate the bus fd into the poll set.
5. **Test:** `gdbus call … Update 'BEGIN\n…\nEND'` (section 5) and see piles;
   confirm `dbus-monitor` shows the method call.
6. Commit: *"Wayland: optional D-Bus window provider transport"*.

### Phase 3 — KWin script

1. Add `scripts/kwin/wsnow-ledges/{metadata.json,contents/code/main.js}`.
2. Add `scripts/install-kwin-script.sh`.
3. **Test:** install the script, restart `wsnow-wayland`, open/move/resize
   windows and watch snow settle on the top edges and shake off when a window
   moves. Verify ordering note (§8).
4. Commit: *"KWin script: push window rectangles to WinSnow over D-Bus"*.

### Phase 4 — config + docs

1. Add the `window_provider` key/flag and `auto` resolution.
2. Update `docs/wayland-backend.md` (move lying snow out of "out of scope"),
   `README.md`, and this file's Status.
3. Commit: *"Config: window_provider selection; docs for lying snow"*.

### Phase 5 (stretch) — sway / Hyprland

1. Add `src/wayland/provider_pull.cpp` (+ optional `json_lite`).
2. Factory + config already cover them.
3. Commit: *"Wayland: sway and Hyprland window providers"*.

---

## 11. Testing summary

- **FIFO (no compositor dependency):** echo a snapshot, observe piles on the
  fake ledge; echo a moved rect and observe the snow get shaken off.
- **D-Bus (no KWin script):** `gdbus call … Update …`.
- **KWin:** real windows, drag/resize/minimize, closed window → pile flushed;
  switch virtual desktops and activities → no pile left behind.
- **Regression:** with `window_provider = none`, behaviour must match the
  current backend exactly (snow still falls, no piles).
- **Leaks:** run under `valgrind` for a start/run/exit cycle, as for the base
  backend.

---

## 12. Limitations & known risks

- **Single binding / privacy:** the sanctioned KWin path is the script; the
  Wayland `plasma-window-management` protocol must not be used. Do not attempt
  to bind it.
- **Coordinates & DPI:** this plan assumes window geometry and `wl_output`
  positions share the compositor's logical space and converts with the output
  scale. Mixed-DPI multi-monitor layouts may be off by the scale factor; verify
  on a scale=2 output and document. Only the tested scale-1 case is guaranteed.
- **Ordering:** only the windows in the snapshot matter; the KWin script sends
  them topmost first (§8). A stale provider can still make the snow lag behind
  a window that just moved.
- **Fractional coordinates:** KWin reports animated geometry as floats
  (`335.289…`); round with `std::lround`.
- **Script lifecycle:** if the KWin script is disabled, snapshots stop; the app
  should treat a stale snapshot as still valid (last known rects) and only
  flush on an explicit `Clear()` or when the provider reports empty.
- **KWin "one client":** the script owns nothing exclusive — multiple D-Bus
  method calls are fine; only the *Wayland* plasma protocol is single-client.
- **Panel/desktop:** `skipTaskbar` windows (desktop, panel) are filtered out by
  the script; the floor remains the bottom of the layer.
- **Virtual desktops, activities, show desktop:** a window on another desktop or
  activity is not visible, so the script leaves it out of the snapshot. The
  script pushes a new snapshot on `currentDesktopChanged`,
  `currentActivityChanged`, `desktopsChanged`, `activitiesChanged`,
  `showingDesktopChanged` and the per-window `desktopsChanged` /
  `activitiesChanged` / `minimizedChanged` signals. Without that, a pile stayed
  where a window of the desktop you left had been (KWin only: the script is the
  only provider so far).

---

## 13. Reference map

| What | Where |
| --- | --- |
| Ledge/pile model and `buildLedges()` | `src/snow/pile.h`, `src/snow/pile.cpp` |
| Landing / shake-off logic (reused as-is) | `src/snow/engine.cpp` (`update()`, `blow()`) |
| Windows equivalent to mirror | `src/snow/app.cpp::updateLedges`, `src/snow/window_scan.cpp::scanWindows` |
| Wayland backend to extend | `src/wayland/main.cpp` |
| Wayland backend plan | `docs/wayland-backend.md` |
| Build script | `scripts/build-wayland.sh` |
| Base/flake code | `src/snow/flake.{h,cpp}`, `src/snow/renderer.{h,cpp}` |
| Project conventions / GPL header | `docs/PLAN.md`, `docs/HEADER.txt` |
