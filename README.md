# WinSnow

Snow (and rain) on the Windows 11 desktop, inspired by
[xsnow](https://www.ratrabbit.nl/ratrabbit/xsnow/) and [ZSnoW](https://github.com/DarkVanityOfLight/ZSnoW).
Smooth, click-through, low CPU. An experimental native
[Linux/Wayland backend](#linux--wayland-experimental) runs the same engine.

- `wsnow.exe` — the animation with a tray icon for Pause / Reload /
  Settings / Quit.
- `wsnow-settings.exe` — a settings window. 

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
scripts/build-package.sh --target win64   # the same in a Fedora container
```

`scripts/build-package.sh` is what the release workflow runs: it builds in
`packaging/container/fedora-win64.Dockerfile` (Fedora is the distribution that
packages the MinGW toolchain the way this build needs it), with FOX compiled
by `scripts/build-fox2-win32.sh` - no Wine, the icon table comes from a host
reswrap. The resulting zip is checked for missing DLLs before it is packed.

Pushing a `v*` tag runs `.github/workflows/release.yml`: it builds the zip and
attaches it, with its checksum, to a draft GitHub release.

Requirements: `x86_64-w64-mingw32-g++`, `windres`, and the two submodules
(`git submodule update --init --recursive`).

`wsnow.exe` is linked statically: its only imports are GDI32, USER32, KERNEL32,
dwmapi, winmm, gdiplus and wtsapi32, all of which ship with Windows.
`wsnow-settings.exe` needs `libFOX-2.0.dll` and the MinGW C++ runtime next to
it, because FOX's DLL shares that runtime with the executable.

### Linux / Wayland (experimental)

A native Wayland backend reuses the same engine and renderer and draws one
click-through `wlr-layer-shell` background surface per output, with `wl_shm`
double buffering and frame-callback pacing — the technique ZSnoW uses, which
keeps the CPU cost low. It needs `wayland-client`, `wayland-scanner`,
`wayland-protocols` and a compositor that supports `zwlr_layer_shell_v1`
(KWin, sway, Hyprland, most wlroots compositors).

```bash
# once, and only for the settings window
extern/fox-toolkit-phase2/scripts/build-fox2-linux.sh --release

scripts/build-wayland.sh   # -> build-wayland/wsnow-wayland and wsnow-settings
build-wayland/wsnow-wayland --type snow --particles 150
build-wayland/wsnow-settings   # the same FOX dialog, editing ~/.config/winsnow
```

The settings window is built when a native FOX 2 build is found (override with
`FOX_BUILD=…`); `--no-settings` skips it. It is linked with an rpath into the
FOX build tree, so FOX does not have to be installed. Saving asks the running
instance to re-read the file over D-Bus (`org.winsnow.Control.Reload`), so the
change shows up immediately; without a running engine it takes effect on the
next start.

"Start WinSnow at login" writes `~/.config/autostart/winsnow.desktop` pointing
at the `wsnow-wayland` next to the settings window, so the same dialog that
edits the settings also sets up the login entry. The same switch works without
a display, which is handy from a script:

```bash
build-wayland/wsnow-settings --autostart on      # or off, or status
```

Snow can lie on window tops too. On KWin, install the bundled KWin script once
(it pushes window rectangles over D-Bus):

```bash
scripts/install-kwin-script.sh          # enable; --uninstall to remove
```

Elsewhere, any producer can push rectangles to
`$XDG_RUNTIME_DIR/wsnow/ledges.fifo`, or select a transport with
`--window-provider auto|none|dbus|fifo|sway|hyprland`. Because the surface is
behind the windows by default, run with `--behind-windows off` to see piles
sitting on top of windows.

See `docs/wayland-backend.md` and `docs/wayland-lying-snow.md` for details and
the remaining limitations (no tray icon yet; sway/Hyprland providers pending).
