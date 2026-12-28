#!/usr/bin/env bash
set -euo pipefail

# Reuse the production client and its closed Area cases without shipping tests.
client=librecad_offset_worker_client_tests
cmake -S . -B unix -DBUILD_TESTS=ON
cmake --build unix --target "$client" -j"$(nproc)"

images=(LibreCAD*.AppImage)
[[ ${#images[@]} == 1 && -x ${images[0]} ]]
image="$PWD/${images[0]}"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
(cd "$scratch" && "$image" --appimage-extract >/dev/null)
export APPDIR="$scratch/squashfs-root" QT_QPA_PLATFORM=offscreen
bin="$APPDIR/usr/bin"
timeout 60 "$APPDIR/AppRun" --help

# AppRun uses ARGV0 to select an alternate entry point. Give the test the
# same library search path as the deployed binaries in the disposable copy.
install -m 755 "unix/$client" "$bin/$client"
patchelf --set-rpath "$(patchelf --print-rpath "$bin/LibreCADOffsetWorker")" "$bin/$client"
ARGV0="$client.AppImage" timeout 180 "$APPDIR/AppRun" '[worker-client][area][closed]' \
    --reporter compact --out "$scratch/result" || { cat "$scratch/result" >&2; exit 1; }
# A launcher falling back to the GUI cannot produce the Catch2 report.
test -s "$scratch/result"
cat "$scratch/result"
