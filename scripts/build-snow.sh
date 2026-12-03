#!/usr/bin/env bash
#
# Cross-compile wsnow.exe with MinGW-w64.
#
# The snow engine is a single executable: Win32 layered windows plus GDI+ for
# the sprite pre-render. No FOX, no runtime DLLs beyond the MinGW C++ runtime.
#
# Set WSNOW_CONSOLE=1 to build a console binary for debugging (it prints its
# log to stderr instead of only to the debugger).
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CPPUTILS="$ROOT/extern/cpputils"
OUT="$ROOT/build-win32"
OBJ="$OUT/obj"

CXX=${CXX:-x86_64-w64-mingw32-g++}
STRIP=${STRIP:-x86_64-w64-mingw32-strip}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}

if [ ! -d "$CPPUTILS/cpputilsshared" ]; then
  echo "missing $CPPUTILS/cpputilsshared" >&2
  echo "run: git submodule update --init --recursive" >&2
  exit 1
fi

INCLUDES=(
  -I "$ROOT/src"
  -I "$ROOT/src/common"
  -I "$ROOT/src/common/config"
  -I "$ROOT/src/common/log"
  -I "$CPPUTILS/cpputilsshared"
  -I "$CPPUTILS/cpputilsshared/cpputilsformat"
  -I "$CPPUTILS/io"
  -I "$CPPUTILS/thread"
)

CXXFLAGS=(-std=c++20 -O2 -D WIN32 -D NOMINMAX -D WIN32_LEAN_AND_MEAN
          -Wno-deprecated-declarations "${INCLUDES[@]}")

CPPUTILS_SOURCES=(
  "$CPPUTILS/cpputilsshared/leoini.cc"
  "$CPPUTILS/cpputilsshared/string_utils.cc"
  "$CPPUTILS/cpputilsshared/utf8_util.cc"
  "$CPPUTILS/cpputilsshared/xml.cc"
  "$CPPUTILS/cpputilsshared/stderr_exception.cc"
  "$CPPUTILS/cpputilsshared/cpputilsformat/cformat.cc"
  "$CPPUTILS/cpputilsshared/cpputilsformat/format1.cc"
  "$CPPUTILS/cpputilsshared/cpputilsformat/format2.cc"
  "$CPPUTILS/io/CpputilsDebug.cc"
  "$CPPUTILS/io/OutDebug.cc"
  "$CPPUTILS/io/ColoredOutput.cc"
)

PROJECT_SOURCES=(
  "$ROOT/src/common/config.cpp"
  "$ROOT/src/common/config/Configfile2.cc"
  "$ROOT/src/common/config/ConfigWinSnow.cc"
  "$ROOT/src/common/config/ConfigGlobal.cc"
  "$ROOT/src/snow/flake.cpp"
  "$ROOT/src/snow/engine.cpp"
  "$ROOT/src/snow/pile.cpp"
  "$ROOT/src/snow/window_scan.cpp"
  "$ROOT/src/snow/renderer.cpp"
  "$ROOT/src/snow/rain.cpp"
  "$ROOT/src/snow/animator.cpp"
  "$ROOT/src/snow/overlay.cpp"
  "$ROOT/src/snow/logging.cpp"
  "$ROOT/src/snow/sprite_gdiplus.cpp"
  "$ROOT/src/snow/tray.cpp"
  "$ROOT/src/snow/flake_resources.cpp"
  "$ROOT/src/snow/app.cpp"
  "$ROOT/src/snow/main.cpp"
)

# gdiplus: anti-aliased sprite pre-render (phase 4)
# msimg32: AlphaBlend, still used by some GDI paths
# dwmapi/winmm: DwmFlush pacing and timeBeginPeriod
# wtsapi32: session lock/unlock notifications (pause while locked)
# shell32/comctl32: tray icon and file paths (phase 5)
LIBS=(-lgdi32 -lgdiplus -lmsimg32 -ldwmapi -lwinmm -lwtsapi32 -lshell32 -luser32 -lcomctl32 -lole32)

# No FOX DLL here, so the C++ runtime can be linked in: wsnow.exe is a single
# self-contained file with no MinGW DLLs next to it.
RUNTIME=(-static -static-libgcc -static-libstdc++)

SUBSYSTEM=(-mwindows)
if [ "${WSNOW_CONSOLE:-0}" = "1" ]; then
  SUBSYSTEM=(-mconsole)
fi

object_of() {
  echo "$OBJ/$(echo "${1#${ROOT}/}" | tr '/' '_' | sed -E 's/\.(cc|cpp|c)$/.o/')"
}

mkdir -p "$OBJ"

# Headers are not tracked per object, so a changed header (a new member in a
# class, say) rebuilds everything; a stale object would otherwise disagree about
# the class layout and corrupt the heap.
NEWEST_HEADER=$(find "$ROOT/src" "$CPPUTILS" -name '*.h' -printf '%T@ %p\n' | sort -n | tail -1 | cut -d' ' -f2-)

OBJECTS=()
for source in "${CPPUTILS_SOURCES[@]}" "${PROJECT_SOURCES[@]}"; do
  object=$(object_of "$source")
  OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ] || [ "$NEWEST_HEADER" -nt "$object" ]; then
    echo "== compile ${source#${ROOT}/}"
    "$CXX" "${CXXFLAGS[@]}" -c "$source" -o "$object"
  fi
done

# The flake XPM files are compiled into the executable as custom resources, so
# wsnow.exe does not depend on its working directory or on side files. The list
# is generated, so adding a flake file is enough to ship it.
RESOURCE_FLAKES="$OUT/flakes.rc"
RESOURCE_O="$OUT/winsnow-res.o"

echo "== resources"
VERSION=$("$ROOT/scripts/gen-version.sh" "$OUT")
echo "-- version $VERSION" >&2

# The paths end up inside the .rc file, where MSYS2 cannot translate them for the
# native windres, so write them in Windows form (D:/...) when cygpath exists.
PIXMAPS="$ROOT/resources/pixmaps"
if command -v cygpath >/dev/null 2>&1; then
  PIXMAPS_RC=$(cygpath -m "$PIXMAPS")
else
  PIXMAPS_RC=$PIXMAPS
fi

: > "$RESOURCE_FLAKES"
flake=0
while [ -f "$PIXMAPS/flake$flake.xpm" ]; do
  printf 'FLAKE%d XPM "%s"\n' "$flake" "$PIXMAPS_RC/flake$flake.xpm" >> "$RESOURCE_FLAKES"
  flake=$((flake + 1))
done
echo "-- $flake flake patterns" >&2

"$WINDRES" -i "$ROOT/resources/winsnow.rc" -o "$RESOURCE_O" \
  -I "$OUT" -I "$ROOT/resources" -I "$ROOT/resources/icons"
OBJECTS+=("$RESOURCE_O")

echo "== link wsnow.exe"
"$CXX" "${CXXFLAGS[@]}" "${SUBSYSTEM[@]}" -o "$OUT/wsnow.exe" "${OBJECTS[@]}" "${RUNTIME[@]}" "${LIBS[@]}"

if [ "${WSNOW_STRIP:-1}" = "1" ]; then
  "$STRIP" --strip-unneeded "$OUT/wsnow.exe" || true
fi

echo "== done"
ls -l "$OUT/wsnow.exe"
