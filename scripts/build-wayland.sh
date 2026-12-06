#!/usr/bin/env bash
#
# Build the native Wayland backend (wsnow-wayland) and, if a native FOX 2
# build is available, the FOX settings window (wsnow-settings).
#
# This reuses the platform independent snow/rain engine, the software renderer,
# the sprite cache and the config layer, and adds a wlr-layer-shell backend in
# src/wayland. It is the same technique ZSnoW uses (layer shell + wl_shm double
# buffering + frame callbacks), so the per-frame cost stays a buffer clear plus
# a few sprite blits.
#
# The settings window is the only thing here that links FOX. Build the library
# first, once:
#
#   ./extern/fox-toolkit-phase2/scripts/build-fox2-linux.sh --release
#
# FOX_ROOT and FOX_BUILD can be overridden to use a FOX checkout/build outside
# this repository. Without a FOX build the script still produces
# wsnow-wayland and only skips the settings window.
#
# Options:
#   --no-settings   do not build the FOX settings window
#   -h|--help       show this help
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CPPUTILS="$ROOT/extern/cpputils"
BUILD="$ROOT/build-wayland"
GEN="$BUILD/gen"
OBJ="$BUILD/obj"

CXX=${CXX:-g++}
CC=${CC:-gcc}

WITH_SETTINGS=yes

for argument in "$@"; do
  case "$argument" in
    --no-settings) WITH_SETTINGS=no ;;
    -h|--help)     sed -n '2,23p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *)             echo "unknown option '$argument'" >&2; exit 1 ;;
  esac
done

if [ ! -d "$CPPUTILS/cpputilsshared" ]; then
  echo "missing $CPPUTILS/cpputilsshared" >&2
  echo "run: git submodule update --init --recursive" >&2
  exit 1
fi

command -v wayland-scanner >/dev/null 2>&1 || { echo "missing wayland-scanner" >&2; exit 1; }
pkg-config --exists wayland-client || { echo "missing wayland-client (pkg-config)" >&2; exit 1; }

XDG_XML=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
WLR_XML="$ROOT/resources/protocols/wlr-layer-shell-unstable-v1.xml"

if [ ! -f "$WLR_XML" ]; then
  echo "missing $WLR_XML" >&2
  exit 1
fi

mkdir -p "$GEN" "$OBJ"

echo "== protocols"
wayland-scanner client-header "$XDG_XML" "$GEN/xdg-shell-client-protocol.h"
wayland-scanner private-code "$XDG_XML" "$GEN/xdg-shell-protocol.c"
wayland-scanner client-header "$WLR_XML" "$GEN/wlr-layer-shell-unstable-v1-client-protocol.h"
wayland-scanner private-code "$WLR_XML" "$GEN/wlr-layer-shell-unstable-v1-protocol.c"

WAYLAND_CFLAGS=$(pkg-config --cflags wayland-client)
WAYLAND_LIBS=$(pkg-config --libs wayland-client)

# D-Bus is optional: used by the KWin script to push window rectangles.
DBUS_CFLAGS=""
DBUS_LIBS=""
HAVE_DBUS=0
if pkg-config --exists dbus-1; then
  HAVE_DBUS=1
  DBUS_CFLAGS=$(pkg-config --cflags dbus-1)
  DBUS_LIBS=$(pkg-config --libs dbus-1)
fi

INCLUDES=(
  -I "$ROOT/src"
  -I "$ROOT/src/snow"
  -I "$ROOT/src/common"
  -I "$ROOT/src/common/config"
  -I "$ROOT/src/common/log"
  -I "$CPPUTILS/cpputilsshared"
  -I "$CPPUTILS/cpputilsshared/cpputilsformat"
  -I "$CPPUTILS/io"
  -I "$CPPUTILS/thread"
  -I "$GEN"
)

CXXFLAGS=(-std=c++20 -O2 -g -Wall -Wextra -Wno-deprecated-declarations "${INCLUDES[@]}" $WAYLAND_CFLAGS $DBUS_CFLAGS)
CFLAGS=(-O2 -g -Wall "${INCLUDES[@]}" $WAYLAND_CFLAGS)
DEFINES=(-DWINSNOW_RESOURCE_DIR="\"$ROOT/resources\"")
if [ "$HAVE_DBUS" = "1" ]; then
  DEFINES+=(-DWSN_HAVE_DBUS=1)
fi

# cpputils sources the config and logger layers need.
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
  "$ROOT/src/snow/renderer.cpp"
  "$ROOT/src/snow/rain.cpp"
  "$ROOT/src/wayland/main.cpp"
  "$ROOT/src/wayland/window_provider.cpp"
  "$ROOT/src/wayland/provider_fifo.cpp"
)

if [ "$HAVE_DBUS" = "1" ]; then
  PROJECT_SOURCES+=("$ROOT/src/wayland/provider_dbus.cpp"
                    "$ROOT/src/wayland/control_dbus.cpp")
fi

PROTOCOL_SOURCES=(
  "$GEN/xdg-shell-protocol.c"
  "$GEN/wlr-layer-shell-unstable-v1-protocol.c"
)

object_of() {
  echo "$OBJ/$(echo "${1#${ROOT}/}" | tr '/' '_' | sed -E 's/\.(cc|cpp|c)$/.o/')"
}

# Headers are not tracked per object, so a changed header (a new config field,
# say) rebuilds everything; a stale object would otherwise disagree about the
# struct layout.
NEWEST_HEADER=$(find "$ROOT/src" "$CPPUTILS" -name '*.h' -printf '%T@ %p\n' \
  | sort -n | tail -1 | cut -d' ' -f2-)

CPPUTILS_OBJECTS=()
for source in "${CPPUTILS_SOURCES[@]}"; do
  object=$(object_of "$source")
  CPPUTILS_OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ] || [ "$NEWEST_HEADER" -nt "$object" ]; then
    echo "== compile ${source#${ROOT}/}"
    "$CXX" "${CXXFLAGS[@]}" "${DEFINES[@]}" -c "$source" -o "$object"
  fi
done

PROJECT_OBJECTS=()
for source in "${PROJECT_SOURCES[@]}"; do
  object=$(object_of "$source")
  PROJECT_OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ] || [ "$NEWEST_HEADER" -nt "$object" ]; then
    echo "== compile ${source#${ROOT}/}"
    "$CXX" "${CXXFLAGS[@]}" "${DEFINES[@]}" -c "$source" -o "$object"
  fi
done

PROTOCOL_OBJECTS=()
for source in "${PROTOCOL_SOURCES[@]}"; do
  object="$OBJ/$(basename "${source%.c}").o"
  PROTOCOL_OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ]; then
    echo "== compile $(basename "$source")"
    "$CC" "${CFLAGS[@]}" -c "$source" -o "$object"
  fi
done

echo "== link wsnow-wayland"
"$CXX" "${CXXFLAGS[@]}" "${DEFINES[@]}" -o "$BUILD/wsnow-wayland" \
  "${CPPUTILS_OBJECTS[@]}" "${PROJECT_OBJECTS[@]}" "${PROTOCOL_OBJECTS[@]}" \
  $WAYLAND_LIBS $DBUS_LIBS

# ────────────────────────────────────────────────────────────────────────
# wsnow-settings: the FOX configuration window, native build.

if [ "$WITH_SETTINGS" = "yes" ]; then
  FOX_ROOT=${FOX_ROOT:-"$ROOT/extern/fox-toolkit-phase2"}

  # Autotools puts the library in lib/.libs, CMake in lib/.
  fox_libdir() {
    local build=$1 dir

    for dir in "$build/lib/.libs" "$build/lib"; do
      if [ -e "$dir/libFOX-2.0.so" ] || [ -e "$dir/libFOX-2.0.a" ]; then
        echo "$dir"
        return 0
      fi
    done

    return 1
  }

  if [ -n "${FOX_BUILD:-}" ]; then
    FOX_LIBDIR=$(fox_libdir "$FOX_BUILD") || FOX_LIBDIR=
  else
    FOX_BUILD=
    FOX_LIBDIR=

    for candidate in "$FOX_ROOT/tmp/build-fox2-linux" \
                     "$FOX_ROOT/tmp/build-fox2-linux-cmake" \
                     "$FOX_ROOT/tmp/build-fox2-wayland"; do
      if [ -f "$candidate/include/fxver.h" ] && FOX_LIBDIR=$(fox_libdir "$candidate"); then
        FOX_BUILD=$candidate
        break
      fi

      FOX_LIBDIR=
    done
  fi

  if [ -z "$FOX_BUILD" ] || [ -z "$FOX_LIBDIR" ] || [ ! -f "$FOX_BUILD/include/fxver.h" ]; then
    echo "== skipping wsnow-settings: no native FOX 2 build found" >&2
    echo "   build it with: $FOX_ROOT/scripts/build-fox2-linux.sh --release" >&2
  else
    echo "== settings against FOX in ${FOX_BUILD#${ROOT}/}"

    SETTINGS_OBJ="$BUILD/settings-obj"
    mkdir -p "$SETTINGS_OBJ"

    # The generated fxver.h lives in the build tree, the headers in the source
    # tree; the installed layout has both under one include directory.
    SETTINGS_INCLUDES=(
      -I "$ROOT/src"
      -I "$ROOT/src/common"
      -I "$ROOT/src/common/config"
      -I "$ROOT/src/common/log"
      -I "$ROOT/src/snow"
      -I "$FOX_ROOT/fox2/include"
      -I "$FOX_BUILD/include"
      -I "$CPPUTILS/cpputilsshared"
      -I "$CPPUTILS/cpputilsshared/cpputilsformat"
      -I "$CPPUTILS/io"
      -I "$CPPUTILS/thread"
    )

    # -Wno-deprecated-enum-enum-conversion: FOX combines its option flags as
    # enums; that is the toolkit's style, not something this project changes.
    SETTINGS_FLAGS=(-std=c++20 -O2 -g -Wall -Wextra
                    -Wno-deprecated-declarations -Wno-deprecated-enum-enum-conversion
                    "${SETTINGS_INCLUDES[@]}" $DBUS_CFLAGS)

    # The settings window asks a running engine to reload over D-Bus, like the
    # Windows build does with a window message.
    SETTINGS_DEFINES=()
    if [ "$HAVE_DBUS" = "1" ]; then
      SETTINGS_DEFINES+=(-DWSN_HAVE_DBUS=1)
    fi

    SETTINGS_SOURCES=(
      "${CPPUTILS_SOURCES[@]}"
      "$ROOT/src/common/config.cpp"
      "$ROOT/src/common/config/Configfile2.cc"
      "$ROOT/src/common/config/ConfigWinSnow.cc"
      "$ROOT/src/common/config/ConfigGlobal.cc"
      "$ROOT/src/snow/logging.cpp"
      "$ROOT/src/settings/autostart.cpp"
      "$ROOT/src/settings/settingswindow.cpp"
      "$ROOT/src/settings/main.cpp"
    )

    # FOX's own platform libraries, from the fox-config its build generated.
    # Its -L points at the install prefix, so it is rewritten to the build
    # tree; the rpath lets the binary run without installing FOX.
    if [ -x "$FOX_BUILD/fox-config" ]; then
      FOX_LIBS=$("$FOX_BUILD/fox-config" --libs | sed -E "s#-L[^ ]*#-L$FOX_LIBDIR#g")
    else
      FOX_LIBS="-L$FOX_LIBDIR -lFOX-2.0 -lX11 -lXext -lXcursor -lXrender -lXrandr \
-lXfixes -lXi -lXft -lfreetype -lfontconfig -ldl -lpthread -lrt"
    fi

    SETTINGS_OBJECTS=()
    for source in "${SETTINGS_SOURCES[@]}"; do
      object="$SETTINGS_OBJ/$(echo "${source#${ROOT}/}" | tr '/' '_' | sed -E 's/\.(cc|cpp|c)$/.o/')"
      SETTINGS_OBJECTS+=("$object")

      if [ ! -f "$object" ] || [ "$source" -nt "$object" ] || [ "$NEWEST_HEADER" -nt "$object" ]; then
        echo "== compile ${source#${ROOT}/}"
        "$CXX" "${SETTINGS_FLAGS[@]}" "${SETTINGS_DEFINES[@]}" -c "$source" -o "$object"
      fi
    done

    echo "== link wsnow-settings"
    "$CXX" "${SETTINGS_FLAGS[@]}" "${SETTINGS_DEFINES[@]}" -o "$BUILD/wsnow-settings" \
      "${SETTINGS_OBJECTS[@]}" $FOX_LIBS $DBUS_LIBS -Wl,-rpath,"$FOX_LIBDIR"

    SETTINGS_BUILT=yes
  fi
fi

echo "== done"
ls -l "$BUILD/wsnow-wayland"
if [ "${SETTINGS_BUILT:-no}" = "yes" ]; then
  ls -l "$BUILD/wsnow-settings"
fi
