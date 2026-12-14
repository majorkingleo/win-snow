#!/usr/bin/env bash
#
# Cross-compile FOX 2 for Windows (Win32 backend) with MinGW-w64, without Wine.
#
# extern/fox-toolkit-phase2/scripts/build-fox2-mingw-cross.sh is the toolkit
# project's own script; it builds the tests and applications too and expects
# the target binaries to be runnable on the host. Here only the library
# libFOX-2.0.dll is needed (the settings window links it), and CI has no Wine
# and no binfmt handler, so the two steps that would need one are done on the
# host:
#
#   reswrap  FOX generates its icon table by running its reswrap target, which
#            under cross compilation is a Windows .exe. reswrap.cpp is
#            standalone, so it is compiled once with the host compiler and put
#            where the cross build left its binary; Ninja then runs the icon
#            rule with a tool this machine can execute.
#
#   DLLs     the MinGW runtime DLLs import by libFOX-2.0.dll are copied next to
#            it, read from the binaries by scripts/check-win32-dlls.sh (the
#            settings build and release.sh pick them up from $FOX_BUILD/bin).
#
# Options:
#   --clean    delete the build directory first
#   -h|--help  show this help
#
# Environment:
#   FOX_ROOT     FOX checkout (default: extern/fox-toolkit-phase2)
#   FOX_BUILD    build directory (default: $FOX_ROOT/tmp/build-fox2-cross-cmake)
#   CXX, CC, WINDRES, STRIP   MinGW cross tools
#   HOST_CXX     host compiler for reswrap (default: g++)
#   WSNOW_STRIP  0 keeps the DLLs unstripped (default: 1)
#   MINGW_SYSROOT  directory holding the MinGW runtime DLLs
#                  (default: /usr/x86_64-w64-mingw32/sys-root/mingw)
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
FOX_ROOT=${FOX_ROOT:-"$ROOT/extern/fox-toolkit-phase2"}
FOX_SRC="$FOX_ROOT/fox2"
BUILD=${FOX_BUILD:-"$FOX_ROOT/tmp/build-fox2-cross-cmake"}

CXX=${CXX:-x86_64-w64-mingw32-g++}
CC=${CC:-x86_64-w64-mingw32-gcc}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}
HOST_CXX=${HOST_CXX:-g++}
MINGW_SYSROOT=${MINGW_SYSROOT:-/usr/x86_64-w64-mingw32/sys-root/mingw}

clean=no
while [ $# -gt 0 ]; do
  case "$1" in
    --clean) clean=yes ;;
    -h|--help) sed -n '2,36p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "error: unknown option '$1'" >&2; exit 2 ;;
  esac
  shift
done

[ -f "$FOX_SRC/CMakeLists.txt" ] || {
  echo "error: the FOX submodule is missing:" >&2
  echo "       git submodule update --init --recursive" >&2
  exit 1
}
for tool in cmake ninja "$CXX" "$CC" "$WINDRES" "$HOST_CXX"; do
  command -v "$tool" >/dev/null 2>&1 || { echo "error: $tool not on PATH" >&2; exit 1; }
done

jobs=$(nproc 2>/dev/null || echo 4)

if [ "$clean" = yes ]; then
  echo "==> removing $BUILD"
  rm -rf -- "$BUILD"
fi
mkdir -p -- "$BUILD"

echo "== FOX 2 (win32) ============================================="
echo "source : $FOX_SRC"
echo "build  : $BUILD"

# FOX_BUILD_TESTS=OFF: only the library, none of the test programs and
# applications (they would need a Windows-capable reswrap run for the tools
# too, and take most of the build time).
#
# NTDDI_VERSION: fxpty_win32.cpp uses the pseudo-console API, which mingw-w64
# declares only at NTDDI_VERSION >= 0x0A000006 (Windows 10). The headers 11 and
# 12 (Ubuntu 24.04, Fedora 41/42) do not declare it otherwise and the build
# fails with "'HPCON' was not declared"; the headers 14 and newer (Arch, Fedora
# rawhide) declare it unconditionally. The application targets Windows 10
# anyway.
echo "==> cmake configure"
cmake -S "$FOX_SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_FLAGS="-DNTDDI_VERSION=0x0A000006" \
  -DCMAKE_C_FLAGS="-DNTDDI_VERSION=0x0A000006" \
  -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_C_COMPILER="$CC" \
  -DCMAKE_RC_COMPILER="$WINDRES" \
  -DCMAKE_BUILD_TYPE=Release \
  -DFOX_PLATFORM=win32 \
  -DFOX_BUILD_TESTS=OFF \
  -DFOX_WITH_CUPS=OFF \
  -DFOX_WITH_OPENGL=OFF

# Only so the dependency edge of the icon rule is satisfied; the binary the
# cross build writes cannot be executed here.
echo "==> cmake build (target reswrap)"
cmake --build "$BUILD" --target reswrap -j "$jobs"

echo "==> host reswrap"
mkdir -p "$BUILD/host"
"$HOST_CXX" -O2 -o "$BUILD/host/reswrap" "$FOX_SRC/utils/reswrap.cpp"

replaced=0
for candidate in "$BUILD/bin/reswrap.exe" "$BUILD/utils/reswrap.exe" \
                 "$BUILD/utils/reswrap"; do
  if [ -e "$candidate" ]; then
    cp -f "$BUILD/host/reswrap" "$candidate"
    replaced=$((replaced + 1))
  fi
done
[ "$replaced" -gt 0 ] || {
  echo "error: the cross build produced no reswrap to replace" >&2; exit 1; }

echo "==> cmake build (target FOX)"
cmake --build "$BUILD" --target FOX -j "$jobs"

for required in "$BUILD/lib/libFOX-2.0.dll.a" "$BUILD/bin/libFOX-2.0.dll"; do
  [ -e "$required" ] || { echo "error: $required was not produced" >&2; exit 1; }
done

echo "==> runtime DLLs"
# libwinpthread-1.dll, libstdc++-6.dll, libgcc_s_seh-1.dll and whatever the
# library imports, read from the binaries rather than listed here.
"$ROOT/scripts/check-win32-dlls.sh" --copy-from "$MINGW_SYSROOT/bin" "$BUILD/bin"

# The distribution's DLLs come with their symbol tables (Fedora's
# libstdc++-6.dll is 26 MB, 2.2 MB stripped) and release.sh copies them into
# the zip as they are.
if [ "${WSNOW_STRIP:-1}" = "1" ]; then
  STRIP=${STRIP:-x86_64-w64-mingw32-strip}
  echo "==> strip runtime DLLs"
  for dll in "$BUILD"/bin/*.dll; do
    "$STRIP" --strip-unneeded "$dll" || true
  done
fi

echo "== done =="
ls -l "$BUILD/lib/libFOX-2.0.dll.a" "$BUILD/bin/"*.dll
