# src/common

Shared, platform-independent helpers. The INI engine and the async logger are
copied from the serial2channel backend (GPL-3.0), see `../../NOTICE.md`.

- `config.h/.cpp` — WinSnow configuration: `ParticleType`, `Config`,
  `ConfigOverrides`, `parseArgs`, `applyOverrides`, `loadConfig`,
  `saveConfig`, plus the color and monitor-list helpers.
- `config/` — the copied INI engine: `Configfile2` (generic sections on top of
  cpputils `leoini`), `ConfigWinSnow` (the `[winsnow]` section) and
  `ConfigGlobal` (the serial2channel section, kept because `Configfile2.cc`
  references it).
- `log/` — asynchronous file logger (`AsyncFileLogger`) with rotation and
  timestamps, built on cpputils `OutDebug`/`FastDelivery`.
- `config_test.cpp` — native test suite, run by `scripts/test-engine-linux.sh`.

## cpputils include paths

The copied code includes cpputils headers with angle brackets. These include
directories are required (see `scripts/test-engine-linux.sh`):

```
-I src/common
-I src/common/config
-I src/common/log
-I extern/cpputils/cpputilsshared
-I extern/cpputils/cpputilsshared/cpputilsformat
-I extern/cpputils/io
-I extern/cpputils/thread
```

`extern/cpputils/fox` is only needed for the FOX theme helpers, which WinSnow
does not use yet.

## tools_config.h

cpputils is configured by a generated `tools_config.h` that must live one
directory above the cpputils checkout, because `cpputils/io/DetectLocale.h`,
`cpputils/io/read_file.h`, `cpputils/thread/thread.h` and
`cpputils/fox/theme.h` include `"../../tools_config.h"`.

That is `extern/tools_config.h` in this repository. It enables none of the
optional cpputils modules.
