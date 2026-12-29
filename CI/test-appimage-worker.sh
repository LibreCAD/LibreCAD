#!/usr/bin/env bash
set -euo pipefail

images=(LibreCAD*.AppImage)
[[ ${#images[@]} == 1 && -x ${images[0]} ]]
image="$PWD/${images[0]}"
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
(cd "$scratch" && "$image" --appimage-extract >/dev/null)
export APPDIR="$scratch/squashfs-root" QT_QPA_PLATFORM=offscreen
bin="$APPDIR/usr/bin"
# Verify the paths used from the loader directory after extraction.
[[ $APPDIR/lib/librecad -ef $APPDIR/usr/lib/librecad ]]
[[ $APPDIR/share -ef $APPDIR/usr/share ]]
for plugin in unix/plugins/*/*.so; do
    # A Qt 6.4 plugin built without its sources still produces a .so.
    nm -D --defined-only "$APPDIR/lib/librecad/${plugin##*/}" | grep ' qt_plugin_instance$'
done
for ts in librecad/ts/librecad_*.ts plugins/ts/plugins_*.ts; do
    catalog=${ts##*/}
    catalog=${catalog%.ts}.qm
    test -s "unix/$catalog"
    cmp "unix/$catalog" "$APPDIR/share/librecad/qm/$catalog"
done
timeout 60 "$APPDIR/AppRun" --help

# Exercise both preview and commit with the packaged worker and its normal deadlines.
# AppRun uses ARGV0 to select an alternate entry point. Give the test the
# same library search path as the deployed binaries in the disposable copy.
client=librecad_appimage_worker_tests
install -m 755 "unix/$client" "$bin/$client"
patchelf --set-rpath "$(patchelf --print-rpath "$bin/LibreCADOffsetWorker")" "$bin/$client"
ARGV0="$client.AppImage" timeout 180 "$APPDIR/AppRun" '[worker-client][area][closed]' \
    --reporter compact --out "$scratch/result" || { cat "$scratch/result" >&2; exit 1; }
# A launcher falling back to the GUI cannot produce the Catch2 report.
test -s "$scratch/result"
cat "$scratch/result"
