#!/usr/bin/env bash
#
# Install (and enable) the KWin script that feeds window rectangles to
# wsnow-wayland over D-Bus. Pass --uninstall to remove it again.
#
# The script is a normal KWin script; it is copied to
# ~/.local/share/kwin/scripts/wsnow-ledges and enabled through kwinrc.
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
NAME=wsnow-ledges
SOURCE="$ROOT/scripts/kwin/$NAME"
DEST="${XDG_DATA_HOME:-$HOME/.local/share}/kwin/scripts/$NAME"

# Pick the tools of the running Plasma major version.
kwriteconfig=
qdbus=
for candidate in kwriteconfig6 kwriteconfig5; do
  if command -v "$candidate" >/dev/null 2>&1; then kwriteconfig=$candidate; break; fi
done
for candidate in qdbus6 qdbus; do
  if command -v "$candidate" >/dev/null 2>&1; then qdbus=$candidate; break; fi
done

reconfigure() {
  if [ -n "$qdbus" ]; then
    "$qdbus" org.kde.KWin /KWin reconfigure >/dev/null 2>&1 || true
  fi
}

# KWin does not restart a script on a bare reconfigure: the plugin list has to
# change, so toggle the enabled flag off and on again. Updates to main.js only
# take effect after this, or after the next login.
reload() {
  if [ -z "$kwriteconfig" ]; then
    return 0
  fi

  "$kwriteconfig" --file kwinrc --group Plugins --key "${NAME}Enabled" false || true
  reconfigure
  sleep 1
  "$kwriteconfig" --file kwinrc --group Plugins --key "${NAME}Enabled" true || true
  reconfigure
  sleep 1
}

if [ "${1:-}" = "--uninstall" ]; then
  if [ -n "$kwriteconfig" ]; then
    "$kwriteconfig" --file kwinrc --group Plugins --key "${NAME}Enabled" false || true
  fi
  rm -rf "$DEST"
  reconfigure
  echo "removed $NAME"
  exit 0
fi

if [ ! -f "$SOURCE/metadata.json" ]; then
  echo "missing $SOURCE/metadata.json" >&2
  exit 1
fi

install -d "$DEST/contents/code"
install -m 0644 "$SOURCE/metadata.json" "$DEST/metadata.json"
install -m 0644 "$SOURCE/contents/code/main.js" "$DEST/contents/code/main.js"

if [ -n "$kwriteconfig" ]; then
  reload
else
  echo "warning: kwriteconfig6/5 not found; enable '$NAME' in System Settings > KWin Scripts" >&2
fi

echo "installed and enabled $NAME in $DEST"
echo "start wsnow-wayland, then move or open a window to see the snow settle."
