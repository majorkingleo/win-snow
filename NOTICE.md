# Third-party notices

## xsnow pixmaps

The image files in `resources/pixmaps/` (`.xpm` and `.xbm`) are copied from
xsnow's `src/Pixmaps/` directory:

- Project: xsnow — let it snow on your desktop
- Copyright (C) 1984,1988,1990,1993-1995,2000-2001 Rick Jansen
- Copyright (C) 2019-2026 Willem Vermin
- License: GNU General Public License v3.0 or later (see `LICENSE`)

They are used as sprite/image sources for the snow animation and scenery.
No modifications other than copying and, where necessary, conversion at build
time.

## serial2channel backend — config and async file logger

The files in `src/common/config/` (`Configfile2.*`, `ConfigGlobal.*`) and
`src/common/log/` (`AsyncFileLogger.*`, `AsyncOutDebug.*`, `LogFileBase.*`,
`TimeFormatBase.*`) are copied from the serial2channel backend
(`/home/martin/programs/serial2channel/backend/{config,common}`):

- Project: serial2channel backend
- License: GNU General Public License v3.0 or later (see the backend's `COPYING`)

They provide the INI config engine (built on cpputils `leoini`) and the
asynchronous file logger used by WinSnow.

## cpputils

`extern/cpputils` is a git submodule:

- URL: https://github.com/majorkingleo/cpputils.git
- License: GNU General Public License v3.0, with the additional permission
  exception in `extern/cpputils/COPYING.exception` (some companies may use it
  without publishing source). WinSnow relies on the plain GPL-3.0 terms.

It provides `leoini`, `string_utils`, `format`, `OutDebug`, `ColoredOutput`,
`FastDelivery`, `DetectLocale`, and the other `Tools::` helpers used by the
copied config and logger code.

## FOX 2

`extern/fox-toolkit-phase2` is a git submodule used **only** by
`wsnow-settings.exe`:

- URL: https://github.com/majorkingleo/fox-toolkit-phase2.git
- License: GNU Lesser General Public License v3.0
- Shipped as a replaceable `libFOX-2.0.dll` next to `wsnow-settings.exe`, as
  the LGPL requires. `wsnow.exe` does not link it.

## Generated files

- `resources/icons/winsnow.ico` is generated from `resources/pixmaps/flake3.xpm`
  by `scripts/make-icon.py` (Pillow). Only the shape comes from xsnow, so the
  icon is covered by the same GPL-3.0 terms as the pixmaps.
- `version.h`, `flakes.rc` and the staged release directory are build output and
  are not tracked.

## FOX skills

`.github/skills/` is copied from the FOX 2 toolkit repository
(`fox-toolkit-phase2/.github/skills/`) as reference material for the FOX 2
settings window, plus one skill documenting the serial2channel coding style the
copied config/logger code follows.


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

- The asynchronous file logger copied from serial2channel is not wired up yet;
  `wsnow.exe` logs to stderr and `OutputDebugString`.

See `docs/PLAN.md` for the full step-by-step record.

