#!/usr/bin/env bash
set -euo pipefail
cd appdir

# With an extracted AppRun, Qt reports lib or lib64 as the executable
# directory. Keep LibreCAD's ../lib and ../share lookups inside the image.
mkdir -p lib
ln -sfnT ../usr/lib/librecad lib/librecad
ln -sfnT usr/share share

# With go-appimage -s, Qt sees the loader as /proc/self/exe. Launch the
# sibling worker with that same loader, even on hosts with an older glibc.
worker=usr/bin/LibreCADOffsetWorker
test -x "$worker"
find . -type f -name 'ld-*.so.*' -executable -print0 |
while IFS= read -r -d '' loader; do
    dir=${loader%/*}
    # AppRun picks the first matching name. A second, unpatched copy under
    # usr/ can otherwise shadow the executable loader after extraction.
    duplicate=usr/${loader#./}
    if [[ -f $duplicate && ! -x $duplicate ]]; then
        ln -srfT "$loader" "$duplicate"
    fi
    [[ $dir -ef usr/bin ]] && continue
    target=$(realpath --relative-to="$dir" "$worker")
    cat > "$dir/LibreCADOffsetWorker" <<EOF
#!/bin/sh
dir=\${0%/*}
exec "\$dir/${loader##*/}" "\$dir/$target" "\$@"
EOF
    chmod 755 "$dir/LibreCADOffsetWorker"
done
