#!/usr/bin/env bash
#
# Build and run the platform independent tests on the build host (no Win32,
# no Wine). Fast feedback loop for the config layer and, later, the particle
# engine.
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CPPUTILS="$ROOT/extern/cpputils"
BUILD="$ROOT/build-native"

CXX=${CXX:-g++}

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

CXXFLAGS=(-std=c++20 -O1 -g -Wall -Wextra -Wno-deprecated-declarations "${INCLUDES[@]}")

# cpputils sources the config and logger layers need. Coloured output is used
# by OutDebug, the format helpers build every log message.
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
  "$CPPUTILS/io/DetectLocale.cc"
  "$CPPUTILS/io/ConvertEncoding.cc"
  "$CPPUTILS/io/read_file.cc"
)

PROJECT_SOURCES=(
  "$ROOT/src/common/config.cpp"
  "$ROOT/src/common/config/Configfile2.cc"
  "$ROOT/src/common/config/ConfigWinSnow.cc"
  "$ROOT/src/common/config/ConfigGlobal.cc"
)

mkdir -p "$BUILD/obj"

OBJECTS=()
for source in "${CPPUTILS_SOURCES[@]}" "${PROJECT_SOURCES[@]}"; do
  object="$BUILD/obj/$(echo "${source#${ROOT}/}" | tr '/' '_' | sed -E 's/\.(cc|cpp|c)$/.o/')"
  OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ]; then
    echo "== compile ${source#${ROOT}/}"
    "$CXX" "${CXXFLAGS[@]}" -c "$source" -o "$object"
  fi
done

echo "== link config_test"
"$CXX" "${CXXFLAGS[@]}" -o "$BUILD/config_test" \
  "$ROOT/src/common/config_test.cpp" \
  "${OBJECTS[@]}"

echo "== run config_test"
"$BUILD/config_test"
