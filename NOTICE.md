# Third-party notices

## xsnow pixmaps

The image files in `resources/pixmaps/` (`.xpm` and `.xbm`) are copied from
xsnow's `src/Pixmaps/` directory:

- Project: xsnow — let it snow on your desktop
- Copyright (C) 1984,1988,1990,1993-1995,2000-2001 Rick Jansen
- Copyright (C) 2019-2026 Willem Vermin
- License: GNU General Public License v3.0 or later (see `../LICENSE`)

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

## FOX skills

`.github/skills/` is copied from the FOX 2 toolkit repository
(`fox-toolkit-phase2/.github/skills/`) as reference material for the future
`wsnow-settings.exe` FOX 2 settings window. The FOX 2 toolkit is LGPL-3.0.
