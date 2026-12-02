/*
 * tools_config.h for cpputils.
 *
 * cpputils is configured by a generated header that lives one directory above
 * the cpputils checkout: cpputils/io/DetectLocale.h, cpputils/io/read_file.h,
 * cpputils/thread/thread.h and cpputils/fox/theme.h all include
 * "../../tools_config.h", which resolves to extern/tools_config.h here.
 *
 * WinSnow uses cpputils only for the INI parser, string helpers, formatting and
 * the debug output backends, so none of the optional modules are enabled.
 * Enable them here (and add the matching -l flags) if that changes.
 */
#ifndef TOOLS_CONFIG_H
#define TOOLS_CONFIG_H

// cpputils converts debug messages through ReadFile/ConvertEncoding, which need
// libiconv. WinSnow only logs narrow strings, so the read_file layer (and with
// it DetectLocale) is switched off: OutDebug and CpputilsDebug guard their use
// of it with the same macro.
#define DISABLE_CPPUTILS_READFILE

// #define TOOLS_USE_THREADS
// #define TOOLS_USE_MYSQL
// #define TOOLS_USE_ODBC
// #define TOOLS_USE_DB
// #define TOOLS_USE_ORACLE
// #define TOOLS_USE_GUI

#endif // TOOLS_CONFIG_H
