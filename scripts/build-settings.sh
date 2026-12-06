#!/usr/bin/env bash
#
# Cross-compile wsnow-settings.exe with MinGW-w64, linked against FOX 2.
#
# FOX is only used by this executable: the snow engine needs a click-through
# window with per-pixel alpha, which FOX does not offer.
#
# Prerequisites:
#   extern/fox-toolkit-phase2/scripts/build-fox2-mingw-cross.sh --cmake --release
#
# FOX_ROOT and FOX_BUILD can be overridden to use a FOX checkout/build that
# lives outside this repository.
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CPPUTILS="$ROOT/extern/cpputils"

FOX_ROOT=${FOX_ROOT:-"$ROOT/extern/fox-toolkit-phase2"}
FOX_BUILD=${FOX_BUILD:-"$FOX_ROOT/tmp/build-fox2-cross-cmake"}

FOX_INC="$FOX_ROOT/fox2/include"
FOX_GEN_INC="$FOX_BUILD/include"
FOX_LIB="$FOX_BUILD/lib/libFOX-2.0.dll.a"

OUT="$ROOT/build-win32"
OBJ="$OUT/settings-obj"

CXX=${CXX:-x86_64-w64-mingw32-g++}
STRIP=${STRIP:-x86_64-w64-mingw32-strip}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}

for required in "$FOX_LIB" "$FOX_INC/fx.h" "$FOX_GEN_INC/fxver.h"; do
  if [ ! -e "$required" ]; then
    echo "missing $required" >&2
    echo "build it with: $FOX_ROOT/scripts/build-fox2-mingw-cross.sh --cmake --release" >&2
    exit 1
  fi
done

INCLUDES=(
  -I "$ROOT/src"
  -I "$ROOT/src/common"
  -I "$ROOT/src/common/config"
  -I "$ROOT/src/snow"
  -I "$FOX_INC"
  -I "$FOX_GEN_INC"
  -I "$CPPUTILS/cpputilsshared"
  -I "$CPPUTILS/cpputilsshared/cpputilsformat"
  -I "$CPPUTILS/io"
  -I "$CPPUTILS/thread"
)

# -Wno-deprecated-enum-enum-conversion: FOX combines its option flags as enums;
# that is the toolkit's style, not something this project should change.
CXXFLAGS=(-std=c++20 -O2 -D WIN32 -D NOMINMAX
          -Wno-deprecated-declarations -Wno-deprecated-enum-enum-conversion
          "${INCLUDES[@]}")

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

# Only the configuration layer, no simulation and no Win32 overlay.
PROJECT_SOURCES=(
  "$ROOT/src/common/config.cpp"
  "$ROOT/src/common/config/Configfile2.cc"
  "$ROOT/src/common/config/ConfigWinSnow.cc"
  "$ROOT/src/common/config/ConfigGlobal.cc"
  "$ROOT/src/snow/logging.cpp"
  "$ROOT/src/settings/autostart.cpp"
  "$ROOT/src/settings/settingswindow.cpp"
  "$ROOT/src/settings/main.cpp"
)

# FOX's own platform libraries, from its generated fox-config.
FOX_PLATFORM_LIBS=(-lcomctl32 -lwsock32 -lwinspool -lmpr -lgdi32 -limm32
                   -lmsimg32 -lgdiplus -lshell32 -luser32)

# The C++ runtime is linked *dynamically* on purpose: libFOX-2.0.dll imports
# libstdc++-6.dll, and a second, statically linked C++ runtime inside the exe
# makes the process crash on exit (the shutdown paths of the two runtimes get
# mixed up). Both must use the same DLL.
RUNTIME=()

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

RESOURCE_O="$OUT/winsnow-settings-res.o"

echo "== resources"
VERSION=$("$ROOT/scripts/gen-version.sh" "$OUT")
echo "-- version $VERSION" >&2
"$WINDRES" -i "$ROOT/resources/winsnow-settings.rc" -o "$RESOURCE_O" \
  -I "$OUT" -I "$ROOT/resources" -I "$ROOT/resources/icons"

echo "== link wsnow-settings.exe"
"$CXX" "${CXXFLAGS[@]}" -mwindows -o "$OUT/wsnow-settings.exe" \
  "${OBJECTS[@]}" "$RESOURCE_O" "${RUNTIME[@]}" "$FOX_LIB" "${FOX_PLATFORM_LIBS[@]}" -lole32 -luuid

echo "== runtime files"
# The FOX build already collects libFOX-2.0.dll together with everything it
# imports (MinGW runtime, jpeg, tiff, jxl, zlib, ...), so copy the whole set:
# the program must start without the MSYS2 directories on the PATH.
shopt -s nullglob
FOX_DLLS=("$FOX_BUILD"/bin/*.dll)
shopt -u nullglob

if [ "${#FOX_DLLS[@]}" -eq 0 ]; then
  echo "no DLLs found in $FOX_BUILD/bin" >&2
  exit 1
fi

cp -f "${FOX_DLLS[@]}" "$OUT/"

if [ "${WSNOW_STRIP:-1}" = "1" ]; then
  "$STRIP" --strip-unneeded "$OUT/wsnow-settings.exe" || true
  "$STRIP" --strip-unneeded "$OUT/libFOX-2.0.dll" || true
fi

echo "== done"
ls -l "$OUT/wsnow-settings.exe" "$OUT/libFOX-2.0.dll" 2>/dev/null || ls -l "$OUT/wsnow-settings.exe"
