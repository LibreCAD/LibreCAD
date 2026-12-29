#!/usr/bin/env bash
# Package a native x86_64 or aarch64 CMake build from the repository root.
set -euo pipefail

[[ -f CI/build-appimg.sh && -f librecad.pro ]] || { echo "Run from the LibreCAD root." >&2; exit 1; }
if [[ $# == 1 && $1 == clean ]]; then
    rm -rf appdir LibreCAD*.AppImage
    exit 0
fi

arch=$(uname -m)
QMAKE=$(command -v qmake6)
export QMAKE
qt_plugins=$("$QMAKE" -query QT_INSTALL_PLUGINS)

# Use the same catalogs, data directories and desktop files as cmake --install.
cmake --install unix --component Resources --prefix "$PWD/appdir/usr" >/dev/null
mkdir -p appdir/usr/{bin,lib/librecad,share/doc/librecad,share/icons/hicolor/{256x256,scalable}/apps}
install -s unix/librecad unix/LibreCADOffsetWorker appdir/usr/bin/
install -s unix/plugins/*/*.so appdir/usr/lib/librecad/
cp -R librecad/support/doc/. appdir/usr/share/doc/librecad/

# Keep the X11 and Wayland clients, image formats, input methods, TLS and
# printing. Deploying all Qt plugins pulls in QML, the Wayland compositor
# and the GTK theme, which overrides LibreCAD font settings (#2734).
LC_QT_PLUGINS=(
    platforms/libqxcb.so
    platforms/libqwayland-egl.so
    platforms/libqwayland-generic.so
    platforms/libqminimal.so
    platforms/libqoffscreen.so
    xcbglintegrations/libqxcb-glx-integration.so
    xcbglintegrations/libqxcb-egl-integration.so
    platforminputcontexts/libcomposeplatforminputcontextplugin.so
    platforminputcontexts/libibusplatforminputcontextplugin.so
    iconengines/libqsvgicon.so
    imageformats/libqgif.so
    imageformats/libqico.so
    imageformats/libqjpeg.so
    imageformats/libqpdf.so
    imageformats/libqsvg.so
    imageformats/libqtiff.so
    tls/libqopensslbackend.so
    tls/libqcertonlybackend.so
    printsupport/libcupsprintersupport.so
    wayland-decoration-client/libbradient.so
    wayland-graphics-integration-client/libqt-plugin-wayland-egl.so
    wayland-shell-integration/libxdg-shell.so
)
for plugin in "${LC_QT_PLUGINS[@]}"; do
    if [[ -f $qt_plugins/$plugin ]]; then
        install -D "$qt_plugins/$plugin" "appdir$qt_plugins/$plugin"
    else
        echo "warning: missing Qt plugin $plugin" >&2
    fi
done
cp -R "appdir$qt_plugins/platforms" appdir/usr/bin/
cp -L /usr/lib/"$arch"-linux-gnu/libxcb-cursor.so.* appdir/usr/lib/

cp CI/librecad.svg appdir/usr/share/icons/hicolor/scalable/apps/
convert -resize 256x256 CI/librecad.svg appdir/usr/share/icons/hicolor/256x256/apps/librecad.png

asset=$(wget -qO- https://github.com/probonopd/go-appimage/releases/expanded_assets/continuous |
    awk -F'"' -v suffix="-$arch.AppImage" '/href=.*appimagetool-/ && index($2, suffix) && !found { print $2; found=1 }')
[[ $asset == /probonopd/go-appimage/releases/download/continuous/appimagetool-*-"$arch".AppImage ]]
tool=${asset##*/}
wget -q "https://github.com$asset" -O "$tool"
chmod +x "$tool"

VERSION=$(git describe --always)
export VERSION ARCH="$arch"
"./$tool" -s deploy appdir/usr/share/applications/*.desktop
./CI/prepare-appimage-worker.sh
[ -n "$(find appdir -name libqpdf.so -print -quit)" ] || { echo "libqpdf.so missing from the AppImage" >&2; exit 1; }
[ -n "$(find appdir -name 'libQt6Pdf.so*' -print -quit)" ] || { echo "libQt6Pdf missing from the AppImage" >&2; exit 1; }
# Keep the generated name paired with its .zsync update file (#2754).
"./$tool" ./appdir
chmod +x LibreCAD*.AppImage
