#!/usr/bin/env bash
#
# Build the native Wayland backend (wsnow-wayland).
#
# This reuses the platform independent snow/rain engine, the software renderer,
# the sprite cache and the config layer, and adds a wlr-layer-shell backend in
# src/wayland. It is the same technique ZSnoW uses (layer shell + wl_shm double
# buffering + frame callbacks), so the per-frame cost stays a buffer clear plus
# a few sprite blits.
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CPPUTILS="$ROOT/extern/cpputils"
BUILD="$ROOT/build-wayland"
GEN="$BUILD/gen"
OBJ="$BUILD/obj"

CXX=${CXX:-g++}
CC=${CC:-gcc}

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
  PROJECT_SOURCES+=("$ROOT/src/wayland/provider_dbus.cpp")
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

echo "== done"
ls -l "$BUILD/wsnow-wayland"
