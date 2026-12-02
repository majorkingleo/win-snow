# src/common

Shared, platform-independent helpers copied from the serial2channel backend
(GPL-3.0). See `../../NOTICE.md`.

- `config/` — INI config engine (`Configfile2`) built on cpputils `leoini`,
  plus `ConfigGlobal` as the section template (adapt it for WinSnow).
- `log/` — asynchronous file logger (`AsyncFileLogger`) with rotation and
  timestamps, built on cpputils `OutDebug`/`FastDelivery`.

## cpputils include paths

The code includes cpputils headers with angle brackets. Add these include
directories when compiling:

```
-I extern/cpputils/cpputilsshared
-I extern/cpputils/cpputilsshared/cpputilsformat
-I extern/cpputils/io
-I extern/cpputils/thread
```

(`extern/cpputils/fox` is only needed for FOX theme helpers, not for the
config/logger code.)
