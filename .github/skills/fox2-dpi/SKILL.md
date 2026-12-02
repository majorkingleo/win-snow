---
name: fox2-dpi
description: Make fox2 widgets, dialogs and applications DPI aware and verify scaling across monitors. Use when a window or dialog looks too small/large, has wrong margins or fonts after moving between low and high DPI monitors, when choosing between getDisplayScale/getScale/scale()/metric(), when writing applyTheme overrides that must follow DPI, or when testing WM_DPICHANGED on Win32. Source of truth for design is docs/dpi-plan.md.
---

# fox2 DPI scaling

Design details: `docs/dpi-plan.md` (steps 1-5). This skill is the working summary and the pitfalls found in practice.

## Model

- Process awareness is per-monitor-v2 by default (`FXApp::getDPIAwareness()`, registry `[SETTINGS] dpiawareness`). `FXApp::getDPI()` is the system DPI.
- Each window stores the DPI of its monitor in `FXWindow::dpi` (`getWindowDPI()`).
  - It is `0` until the native window exists. `FXWindow::create()` fills it from the monitor and calls `applyTheme()`.
  - `FXApp::applyWindowDPI()` sets it recursively on `WM_DPICHANGED` / `WM_DPICHANGED_AFTERPARENT`.
- Scales, from raw to semantic:

| Call | Meaning | Use for |
|---|---|---|
| `window->getScale()` / `scale(n)` / `unscale(n)` | raw `dpi/96`; identity while `dpi==0` | converting logical px to device px when the app owns geometry (chart main window does this) |
| `window->getDisplayScale()` | `FXApp::getWindowScale(dpi)`: `dpifactor*dpi/96` in auto mode, pinned app scale otherwise or when `dpi` unknown | anything that must match fonts and theme metrics; the default choice |
| `window->metric(METRIC_x)` | theme metric at the window display scale | pads, borders, radius, scroll bar size |
| `app->getDisplayScale()` | app-wide scale (system DPI / unknown-DPI windows) | not for per-window layout |

- Only theme metrics, fonts, icons and style chrome scale automatically. Fixed pixel sizes and explicit pads do not.
- Fonts: `getRoleFont(role,dpi)` / `getNormalFont(dpi)` return per-monitor fonts. Widgets re-fetch them in `applyTheme()` (`FXLabel`, `FXTextField`, `FXList`, ...). A widget caching a font must do the same, or the font stays at the DPI of creation.
- Icons: `FXIcon::getScaledIcon(scale)` keeps one copy per scale; `FXSVGIcon` re-rasterizes. Use `window->getScaledIcon(icon)` when measuring and drawing.
- `FXFrame` recomputes only pads that were `DEFAULT_PAD`. `FXPacker`/`FXTopWindow` pads and spacing given explicitly are NOT scaled.

## Event flow on a monitor change (Win32)

`FXApp::dispatchEvent` `WM_DPICHANGED`:
1. `applyWindowDPI(window,newdpi)` - recursive.
2. `updateWindowScale(window)` - calls `applyTheme()` on the whole window tree (parent first), then `recalc()`.
3. Apply the suggested rect, grow to default size if needed. Otherwise `scaleTopWindow` resizes a `FXTopWindow` by `newdpi/olddpi`.

So per-window DPI work belongs in `applyTheme(FXTheme*)` overrides (call the base first). Other top-level windows are untouched.

## Making app code DPI aware

Pattern used by `fox2/apps/chart/ChartAssignmentDialog.cpp`:

- Keep a `layoutScale` member (start 1.0). `applyLayoutScale(factor)` multiplies pads/spacing/fixed sizes by `factor` and sets `layoutScale*=factor`; `applyTheme()` calls it with `getDisplayScale()/layoutScale` when they differ. Also call it once at the end of the constructor with `getDisplayScale()`, then scale the initial size.
- Recurse over children. Handle both `FXPacker` and `FXTopWindow` (`dynamic_cast` each). `FXTopWindow` is an `FXShell`, NOT an `FXPacker`; a dialog's own pad/spacing (`setPadLeft`... `setHSpacing`, `setVSpacing`) is skipped if only packers are handled.
- Scale widgets you create later (e.g. rows added after construction) with the current `layoutScale` right after construction, before relying on layout.
- Fixed-size widgets (`LAYOUT_FIX_WIDTH`, splitter widths) must be re-set from the base logical value times `layoutScale` in `applyLayoutScale`.
- Do not resize the top window from `applyTheme()`; the library already does it in `WM_DPICHANGED`. Resize only once in the constructor, because the constructor runs with `dpi==0` (system scale) and `create()` may land on another monitor, where the handler then corrects it.
- Alternative used by the chart main window (`ChartDemoWindow::updateChartFonts`/`scaleDocumentWidgets`): absolute logical values via `scale(n)`; cheaper to reason about and free of rounding drift, but ignores the user scale factor (`setDisplayScaleFactor`) and does nothing while `dpi==0`.
- Application fonts (e.g. rotated chart fonts): recreate in `applyTheme()` keyed by `(getWindowDPI(),getDisplayScale())`, using `getNormalFont(getWindowDPI())` for plain fonts.
- App-owned icons: rebuild on theme change (dark/light) and let `getScaledIcon` handle scale.

## Pitfalls

- `getScale()` is 1.0 while `dpi==0`; do not use it in constructors. `getDisplayScale()` falls back to the app scale.
- A relative `factor` scheme drifts by a pixel or two over many switches (integer rounding). Acceptable; use stored base values per window only if you also remove entries when widgets are deleted (pointer reuse).
- `applyTheme` of a parent runs before its children's. Do not read child font metrics inside the parent's `applyTheme`; call `recalc()` and let layout run.
- Cached text/label metrics must be invalidated on font change (`FXLabel::applyTheme` sets `cachedLabelValid=false`).
- Hard-coded pixel sizes (slider track, some icons) are listed as not covered in `docs/dpi-plan.md`; check before assuming a widget scales.
- X11/Wayland: window DPI is unknown (`0`), so everything uses the app-wide scale. Guard Win32-only test code with `#if defined(WIN32)`.

## Verifying on Win32

1. Build (see the `build-win32` skill). Kill running fox2 apps first or the DLL link fails with "Permission denied".
2. Simulated change without a second monitor: `tests/dpi simulate` (sends `WM_DPICHANGED` to the main window).
3. Real monitor move of any window: harness that calls `SetWindowPos(hwnd,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE)` to a point on another monitor, pumps `app.runWhileEvents()` (with a short `Sleep` loop), then prints `getWindowDPI()`, `getDisplayScale()`, window size, `getDefaultWidth()`, a pad/spacing value, and a label font text width. Get monitor rectangles with `System.Windows.Forms.Screen.AllScreens`. Write the harness to `tmp/`, build with a bash script in `tmp/` (g++ with `-I fox2/include -I <build>/include -I <build>/apps/<app>/generated`, `-L <build>/lib -lFOX-2.0`, plus the app sources and generated `icons.cpp`) and run it with `<build>/bin` in `PATH`.
4. Hand-sent `WM_DPICHANGED` via `SendMessage` is misleading for children: the native DPI does not really change, so `WM_DPICHANGED_AFTERPARENT` can reset descendants to the real DPI. Prefer real moves for dialogs.
5. Expected: font text width scales with DPI (about 903 at 96 vs 1356 at 144 for the same string), pads and spacing scale, dialog size ends near `base*scale` after each move and returns exactly on the way back.
6. Check the log mode: `tests/dpi` writes `dpi-log.txt` (`FOX_DPI_LOG`) with monitor tables and `window DPI changed A -> B` lines.

## Checklist for a new window or dialog

- [ ] Constructor ends with scaling of explicit pads/spacing/fixed sizes and initial size.
- [ ] `applyTheme()` override re-applies layout scale, fonts, icons and colors, calling the base class first.
- [ ] Packers and top window pads both handled.
- [ ] No hard-coded pixel size left that is not scaled.
- [ ] Tested by moving between a 96 DPI and a 144+ DPI monitor and back.
