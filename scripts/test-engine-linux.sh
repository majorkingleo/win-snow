#!/usr/bin/env bash
#
# Build and run the platform independent tests on the build host (no Win32,
# no Wine). Fast feedback loop for the config layer, the sprite cache and,
# later, the particle engine.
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
DEFINES=(-DWINSNOW_RESOURCE_DIR="\"$ROOT/resources\"")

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
  "$ROOT/src/snow/flake.cpp"
  "$ROOT/src/snow/engine.cpp"
  "$ROOT/src/snow/renderer.cpp"
  "$ROOT/src/snow/rain.cpp"
)

# name of the test binary -> source files that provide main() and the checks
declare -A TESTS=(
  [config_test]="$ROOT/src/common/config_test.cpp"
  [flake_test]="$ROOT/src/snow/flake_test.cpp"
  [engine_test]="$ROOT/src/snow/engine_test.cpp"
  [renderer_test]="$ROOT/src/snow/renderer_test.cpp"
  [rain_test]="$ROOT/src/snow/rain_test.cpp"
)
TEST_ORDER=(config_test flake_test engine_test renderer_test rain_test)

object_of() {
  echo "$BUILD/obj/$(echo "${1#${ROOT}/}" | tr '/' '_' | sed -E 's/\.(cc|cpp|c)$/.o/')"
}

mkdir -p "$BUILD/obj"

OBJECTS=()
for source in "${CPPUTILS_SOURCES[@]}" "${PROJECT_SOURCES[@]}"; do
  object=$(object_of "$source")
  OBJECTS+=("$object")

  if [ ! -f "$object" ] || [ "$source" -nt "$object" ]; then
    echo "== compile ${source#${ROOT}/}"
    "$CXX" "${CXXFLAGS[@]}" "${DEFINES[@]}" -c "$source" -o "$object"
  fi
done

failed=0
for test in "${TEST_ORDER[@]}"; do
  echo "== link $test"
  "$CXX" "${CXXFLAGS[@]}" "${DEFINES[@]}" -o "$BUILD/$test" \
    "${TESTS[$test]}" "${OBJECTS[@]}"

  echo "== run $test"
  if ! "$BUILD/$test"; then
    failed=1
  fi
done

if [ "$failed" -ne 0 ]; then
  echo "TESTS FAILED" >&2
  exit 1
fi

echo "all native tests passed"
