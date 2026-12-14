#!/usr/bin/env bash
#
# Build the distribution package in the container that matches it.
#
#   scripts/build-package.sh --target win64      # Fedora -> .zip
#
# Only the Windows zip is produced so far; the native Linux/Wayland build has
# no package of its own yet. The container definition and the recipe it runs
# are checked in under packaging/container/ and build-package.sh is what the
# release workflow calls, so CI and a local run do the same thing.
#
# The repository is mounted at /src, so the FOX build is reused between runs
# (it lives in a named volume, never in the mounted tree), and the finished zip
# lands in dist/.
#
# Options:
#   --target NAME    win64 (default: win64)
#   --engine NAME    docker or podman (default: whatever is installed)
#   --no-cache       build the image without the Docker layer cache
#   --rebuild-image  rebuild the image even if it exists
#   --shell          start a shell in the container instead of building
#   -h, --help       show this help
#
# Environment:
#   ENGINE           same as --engine
#
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
DIST="$ROOT/dist"
CONTAINERS="$ROOT/packaging/container"
VERSION=$(tr -d '[:space:]' < "$ROOT/VERSION.txt")

target=win64
engine=${ENGINE:-}
no_cache=no
rebuild_image=no
shell_only=no

while [ $# -gt 0 ]; do
  case "$1" in
    --target)
      [ $# -gt 1 ] || { echo "error: --target needs a name" >&2; exit 2; }
      target=$2; shift ;;
    --engine)
      [ $# -gt 1 ] || { echo "error: --engine needs a name" >&2; exit 2; }
      engine=$2; shift ;;
    --no-cache) no_cache=yes ;;
    --rebuild-image) rebuild_image=yes ;;
    --shell) shell_only=yes ;;
    -h|--help) sed -n '2,26p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "error: unknown option '$1'" >&2; exit 2 ;;
  esac
  shift
done

case "$target" in
  win64) ;;
  *) echo "error: --target must be win64" >&2; exit 2 ;;
esac

if [ -z "$engine" ]; then
  for candidate in docker podman; do
    command -v "$candidate" >/dev/null 2>&1 && { engine=$candidate; break; }
  done
fi
[ -n "$engine" ] || { echo "error: neither docker nor podman found" >&2; exit 1; }
command -v "$engine" >/dev/null 2>&1 ||
  { echo "error: $engine is not on PATH" >&2; exit 1; }

echo "== WinSnow $VERSION =========================================="
echo "   engine : $engine"
echo "   target : $target"
mkdir -p "$DIST"

image_name() { printf 'winsnow-build-%s:latest' "$1"; }

# Which container definition belongs to the target; the file is named after the
# distribution the build runs in.
container_stem() {
  case "$1" in
    win64) echo fedora-win64 ;;
    *) echo "$1" ;;
  esac
}

build_image() {
  local name=$1 stem dockerfile image
  stem=$(container_stem "$name")
  dockerfile="$CONTAINERS/$stem.Dockerfile"
  [ -f "$dockerfile" ] || { echo "error: no container file for $stem" >&2; exit 1; }
  image=$(image_name "$name")
  if [ "$rebuild_image" = no ] && [ "$no_cache" = no ] &&
     "$engine" image inspect "$image" >/dev/null 2>&1; then
    echo "==> reusing image $image"
    return
  fi
  echo "==> building image $image from $(basename "$dockerfile")"
  local args=(build -t "$image" -f "$dockerfile")
  [ "$no_cache" = yes ] && args+=(--no-cache)
  "$engine" "${args[@]}" "$CONTAINERS"
}

build_image "$target"
script="$CONTAINERS/build-$target.sh"
[ -f "$script" ] || { echo "error: missing $script" >&2; exit 1; }

if [ "$shell_only" = yes ]; then
  echo "==> shell in $(image_name "$target")"
  "$engine" run --rm -it -v "$ROOT:/src" -w /src \
    -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -e VERSION="$VERSION" \
    --entrypoint /bin/bash "$(image_name "$target")"
  exit 0
fi

echo "==> $target"
# The FOX build lives in a named volume: the container must not write into the
# mounted tree (absolute paths in a CMake cache would be wrong outside), and
# rebuilding FOX on every package is wasted time.
"$engine" run --rm \
  -v "$ROOT:/src" -v "winsnow-deps-$target:/deps" -w /src \
  -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -e VERSION="$VERSION" \
  -e FOX_BUILD="/deps/fox2-win32" \
  -e MINGW_SYSROOT="/usr/x86_64-w64-mingw32/sys-root/mingw" \
  "$(image_name "$target")" /bin/sh "/src/packaging/container/build-$target.sh"

echo
echo "== packages =="
ls -l "$DIST"/*.zip 2>/dev/null || true
