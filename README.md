# WinSnow

Snow (and rain) on the Windows 11 desktop, inspired by
[xsnow](https://github.com/rics/xsnow) and [ZSnoW](https://github.com/ZSnoW).
Smooth, click-through, low CPU, in a single self-contained executable.

- `wsnow.exe` — the animation. One click-through layered window per monitor,
  driven by a `DwmFlush()` paced loop, with a tray icon for Pause / Reload /
  Settings / Quit.
- `wsnow-settings.exe` — a themed FOX 2 settings window. Optional; the tray
  falls back to opening `config.ini` when it is not installed.

![WinSnow running over the Windows 11 desktop](screenshots/Screenshot1.jpg)

License: **GPL-3.0-or-later**. The flake images come from xsnow, which is under
the same license; see `NOTICE.md`.

## Using it

```
wsnow.exe [options]

  --type snow|rain        particle kind
  --particles N           maximum number of particles per monitor
  --speed F               speed multiplier
  --scale N               snowflake size multiplier (snow only)
  --color RRGGBB          particle colour, six hex digits
  --ignore A,B            monitors to skip (DISPLAY2, or a zero based index)
  --behind-windows on|off draw the snow behind the application windows
  --lying-snow on|off     let the snow lie on windows and the taskbar
  --snow-height CM        maximum height of the lying snow in cm (default 3)
  --config FILE           use FILE instead of the default config
```

The configuration file is `%APPDATA%\WinSnow\config.ini` and is created with
defaults on the first run. `wsnow-settings.exe` writes it and asks the running
engine to reload through the `WinSnow.ReloadConfig` window message.

The overlay covers each monitor's work area, never takes the focus, has no
taskbar button and lets every click pass through to what is underneath.

## Building

Cross-compiled from Linux with MinGW-w64; the result runs on Windows 10/11.

```bash
# once, and only for the settings window
extern/fox-toolkit-phase2/scripts/build-fox2-mingw-cross.sh --cmake --release

scripts/build-snow.sh          # -> build-win32/wsnow.exe
scripts/build-settings.sh      # -> build-win32/wsnow-settings.exe + FOX DLLs
scripts/test-engine-linux.sh   # native tests, no Windows needed
scripts/release.sh             # -> dist/winsnow-<version>-win64{,.zip}
```

Requirements: `x86_64-w64-mingw32-g++`, `windres`, and the two submodules
(`git submodule update --init --recursive`).

`wsnow.exe` is linked statically: its only imports are GDI32, USER32, KERNEL32,
dwmapi, winmm, gdiplus and wtsapi32, all of which ship with Windows.
`wsnow-settings.exe` needs `libFOX-2.0.dll` and the MinGW C++ runtime next to
it, because FOX's DLL shares that runtime with the executable.

## Source layout

```
src/common/config.h/.cpp        Config, ConfigOverrides, INI load/save, CLI
src/common/config/              Configfile2 engine + the [winsnow] section
src/common/log/                 asynchronous file logger (not wired up yet)
src/snow/flake.*                XPM parsing, sprite cache, tint and scale
src/snow/engine.*               snow simulation
src/snow/rain.*                 rain simulation
src/snow/renderer.*             premultiplied ARGB blitting
src/snow/overlay.*              the layered window and its DIB
src/snow/animator.*             DwmFlush paced frame loop
src/snow/app.*                  SnowApp: monitors, engines, tray, IPC
src/snow/tray.*                 notification icon and menu
src/snow/sprite_gdiplus.*       anti-aliased sprite pre-render
src/settings/                   the FOX 2 settings window
resources/pixmaps/              xsnow XPM images (GPL)
scripts/                        build, test, icon and release scripts
docs/PLAN.md                    the phase plan and what each phase proved
```

## How it works

- Each monitor gets a `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
  WS_EX_TOOLWINDOW | WS_EX_TOPMOST` popup over its work area, backed by a
  top-down 32 bpp DIB of premultiplied ARGB and presented with
  `UpdateLayeredWindow(..., ULW_ALPHA)`.
- A render thread paces itself on `DwmFlush()`: the loop follows the monitor
  refresh rate without a busy wait, and falls back to a 60 Hz `Sleep` budget
  when no compositor is available.
- The simulation is time based (seconds, so frame rate independent) with a
  0.1 s step clamp, so a stalled or suspended process does not teleport flakes.
- Flake sprites are pre-rendered once per `(pattern, scale, colour)` with GDI+
  and cached; a frame is only a clear plus a few hundred sprite blits.
- The engine parks itself while the session is locked, during suspend, and when
  the tray menu pauses it.
- FOX is used for the settings window only: it cannot give a per-pixel alpha,
  click-through window, which is exactly what the overlay needs.

## Known gaps

- Multi-monitor, lock/unlock, tray interaction and the settings window have
  been verified as far as Wine allows; clicking through them on a real Windows
  desktop is still open.
- The asynchronous file logger copied from serial2channel is not wired up yet;
  `wsnow.exe` logs to stderr and `OutputDebugString`.

See `docs/PLAN.md` for the full step-by-step record.
