#!/usr/bin/env bash
#
# Build both executables, strip them and package a relocatable directory plus a
# zip in dist/.
#
# usage: scripts/release.sh [--skip-build] [--skip-test]
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
OUT="$ROOT/build-win32"
DIST="$ROOT/dist"

FOX_ROOT=${FOX_ROOT:-"$ROOT/extern/fox-toolkit-phase2"}
FOX_BUILD=${FOX_BUILD:-"$FOX_ROOT/tmp/build-fox2-cross-cmake"}

SKIP_BUILD=0
SKIP_TEST=0

for argument in "$@"; do
  case "$argument" in
    --skip-build) SKIP_BUILD=1 ;;
    --skip-test)  SKIP_TEST=1 ;;
    -h|--help)    sed -n '2,8p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "unknown option '$argument'" >&2; exit 1 ;;
  esac
done

VERSION=$(tr -d '[:space:]' < "$ROOT/VERSION.txt")
NAME="winsnow-$VERSION-win64"
STAGE="$DIST/$NAME"

if git -C "$ROOT" rev-parse --git-dir >/dev/null 2>&1; then
  if ! git -C "$ROOT" diff --quiet || ! git -C "$ROOT" diff --cached --quiet; then
    echo "warning: the working tree is dirty, the build will not match any commit" >&2
  fi
fi

if [ "$SKIP_BUILD" -eq 0 ]; then
  echo "== build wsnow.exe"
  "$ROOT/scripts/build-snow.sh"

  echo "== build wsnow-settings.exe"
  FOX_ROOT="$FOX_ROOT" FOX_BUILD="$FOX_BUILD" "$ROOT/scripts/build-settings.sh"
fi

for required in "$OUT/wsnow.exe" "$OUT/wsnow-settings.exe" "$OUT/libFOX-2.0.dll"; do
  if [ ! -f "$required" ]; then
    echo "missing $required" >&2
    exit 1
  fi
done

if [ "$SKIP_TEST" -eq 0 ]; then
  echo "== native tests"
  "$ROOT/scripts/test-engine-linux.sh"
fi

echo "== stage $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"

cp -f "$OUT/wsnow.exe" \
      "$OUT/wsnow-settings.exe" \
      "$OUT/libFOX-2.0.dll" \
      "$OUT/libgcc_s_seh-1.dll" \
      "$OUT/libstdc++-6.dll" \
      "$OUT/libwinpthread-1.dll" \
      "$STAGE/"

cp -f "$ROOT/README.md" "$ROOT/LICENSE" "$ROOT/NOTICE.md" "$STAGE/"
cp -f "$ROOT/VERSION.txt" "$STAGE/"

cat > "$STAGE/README-win64.txt" <<'TXT'
WinSnow - snow on the Windows desktop
=====================================

Unpack anywhere and run wsnow.exe. It draws snow (or rain) over the desktop,
stays in the notification area, and never takes the focus or a click.

  wsnow.exe            the animation; Quit is in the tray menu
  wsnow-settings.exe   the settings window (also reachable from the tray)

Command line (all optional, overrides config.ini for this run):

  --type snow|rain        particle kind
  --particles N           maximum number of particles per monitor
  --speed F               speed multiplier
  --scale N               snowflake size multiplier
  --color RRGGBB          particle colour
  --ignore A,B            monitors to skip (DISPLAY2, or an index)
  --config FILE           use FILE instead of the default config

The configuration file is %APPDATA%\WinSnow\config.ini and is created on the
first run.

License: GPL-3.0-or-later. See LICENSE and NOTICE.md.
TXT

echo "== zip"
rm -f "$DIST/$NAME.zip" "$DIST/$NAME.zip.sha256"

if command -v zip >/dev/null 2>&1; then
  (cd "$DIST" && zip -qr "$NAME.zip" "$NAME")
else
  # `zip` is not installed everywhere; Python can produce the same archive.
  (cd "$DIST" && python3 -c '
import os, sys, zipfile
name = sys.argv[1]
with zipfile.ZipFile(name + ".zip", "w", zipfile.ZIP_DEFLATED) as archive:
    for root, _, files in os.walk(name):
        for entry in sorted(files):
            path = os.path.join(root, entry)
            archive.write(path, path)
' "$NAME")
fi

(cd "$DIST" && sha256sum "$NAME.zip" > "$NAME.zip.sha256")

echo "== done"
ls -l "$DIST/$NAME.zip" "$DIST/$NAME.zip.sha256"
