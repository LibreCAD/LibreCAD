#!/usr/bin/env bash
set -euo pipefail

sudo snap install snapcraft --classic
sudo snap run snapcraft --destructive-mode

shopt -s nullglob
snaps=(librecad*.snap)
if (( ${#snaps[@]} != 1 )); then
    echo "Expected one librecad*.snap, found ${#snaps[@]}" >&2
    exit 1
fi

# Require nonempty regular files executable by all users in the final SquashFS.
for binary in librecad LibreCADOffsetWorker; do
    if ! unsquashfs -lln "${snaps[0]}" "usr/bin/$binary" |
        awk -v path="squashfs-root/usr/bin/$binary" '
            $1 ~ /^-..x..x..x$/ && $3 > 0 && $NF == path { print; found = 1 }
            END { exit !found }'; then
        echo "Missing, empty or non-executable usr/bin/$binary in ${snaps[0]}" >&2
        exit 1
    fi
done
