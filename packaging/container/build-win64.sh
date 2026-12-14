#!/bin/sh
#
# Build the Windows zip. Runs inside packaging/container/fedora-win64.Dockerfile
# with the repository mounted at /src; scripts/build-package.sh starts it.
#
# scripts/build-fox2-win32.sh builds the FOX 2 library for Windows (Wine-free,
# the icon table comes from a host reswrap), scripts/release.sh then builds
# both executables, runs the native tests and writes the zip and its checksum.
#
set -eu

cd /src

# The mount is owned by the host user while this runs as root; without this,
# git refuses to look at it ("dubious ownership") and scripts/gen-version.sh
# and release.sh quietly fall back to "unknown"/"fail".
git config --global --add safe.directory /src

# The FOX build tree goes into the volume, never into the mounted tree: a CMake
# cache records absolute paths, and the host has its own build tree under the
# submodule.
export FOX_ROOT=${FOX_ROOT:-/src/extern/fox-toolkit-phase2}
export FOX_BUILD=${FOX_BUILD:-/deps/fox2-win32}
export MINGW_SYSROOT=${MINGW_SYSROOT:-/usr/x86_64-w64-mingw32/sys-root/mingw}

cleanup() {
  if [ -n "${HOST_UID:-}" ] && [ -n "${HOST_GID:-}" ]; then
    for dir in /deps /src/build-win32 /src/build-native /src/dist; do
      [ -e "$dir" ] && chown -R "$HOST_UID:$HOST_GID" "$dir"
    done
  fi
}
trap cleanup EXIT INT TERM

echo "== FOX 2 for Windows =="
scripts/build-fox2-win32.sh

echo "== release =="
# Builds wsnow.exe and wsnow-settings.exe, runs the native tests and stages
# dist/winsnow-<version>-win64{,.zip,.zip.sha256}.
scripts/release.sh

zip=dist/winsnow-$VERSION-win64.zip

# The unquoted glob would also match the .zip.sha256 next to it, which unzip
# then takes for a member name.
echo "== contents =="
unzip -l "$zip" | sed -n '4,24p'

echo "== runtime DLL closure =="
# Every non-system DLL the binaries import has to be in the zip.
work=$(mktemp -d)
unzip -q "$zip" -d "$work"
dir=$(dirname "$(find "$work" -name wsnow.exe | head -1)")
scripts/check-win32-dlls.sh "$dir"
rm -rf "$work"

echo "== done =="
ls -l dist/*.zip
