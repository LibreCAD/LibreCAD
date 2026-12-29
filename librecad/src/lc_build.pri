# This file is part of LibreCAD. SPDX-License-Identifier: GPL-2.0-or-later

# All three projects sit one level below librecad/. Use the same flags for
# the library and its consumers, with separate outputs for each build pass.
CONFIG(debug, debug|release): LC_CONFIG = debug
else: LC_CONFIG = release
LC_BUILD_DIR = ../../generated/$$LC_CONFIG
LC_SHARED_DIR = $$LC_BUILD_DIR/librecad_lib
GENERATED_DIR = $$LC_BUILD_DIR/$$TARGET

DEFINES += DWGSUPPORT
DEFINES -= JWW_WRITE_SUPPORT

LC_VERSION="2.2.2.6-alpha"
LC_PRERELEASE = true

include(../../common.pri)
include(boost.pri)
include(muparser.pri)
unix:!macx: DEFINES -= QT_NO_SHORTCUT

CONFIG += qt \
    warn_on \
    link_prl \
    verbose \
    depend_includepath

QT += widgets printsupport network

# Native OpenType shaping is available only through an explicit, versioned font
# profile; enabling the backend does not replace any existing LFF font. Pass
# LIBRECAD_ENABLE_OPENTYPE=true to qmake to build the experimental backend.
isEmpty(LIBRECAD_ENABLE_OPENTYPE): LIBRECAD_ENABLE_OPENTYPE = false
!contains(LIBRECAD_ENABLE_OPENTYPE, ^(true|false)$): error("LIBRECAD_ENABLE_OPENTYPE must be true or false")
equals(LIBRECAD_ENABLE_OPENTYPE, true) {
    DEFINES += LC_WITH_OPENTYPE=1
    # Explicit overrides support native Windows toolchains without pkg-config.
    # Supply complete link inputs (including dependencies for static libraries).
    !isEmpty(LIBRECAD_OPENTYPE_INCLUDEPATH):!isEmpty(LIBRECAD_OPENTYPE_LIBS) {
        INCLUDEPATH += $$LIBRECAD_OPENTYPE_INCLUDEPATH
        LIBS += $$LIBRECAD_OPENTYPE_LIBS
    } else {
        !packagesExist(harfbuzz): error("HarfBuzz development package not found; supply LIBRECAD_OPENTYPE_INCLUDEPATH/LIBRECAD_OPENTYPE_LIBS or set LIBRECAD_ENABLE_OPENTYPE=false")
        !system($$pkgConfigExecutable() --atleast-version=2.6.0 harfbuzz): error("HarfBuzz >= 2.6.0 is required")
        # freetype2.pc reports the libtool ABI version, not the FreeType release;
        # the runtime source checks FREETYPE_MAJOR/MINOR in the actual headers.
        !packagesExist(freetype2): error("FreeType development package not found; supply LIBRECAD_OPENTYPE_INCLUDEPATH/LIBRECAD_OPENTYPE_LIBS or set LIBRECAD_ENABLE_OPENTYPE=false")
        CONFIG += link_pkgconfig
        PKGCONFIG += harfbuzz freetype2
    }
} else {
    DEFINES += LC_WITH_OPENTYPE=0
}

# Qt 6 uic can generate string-based connections. Qt 5 uic does not
# understand this option, so keep qmake builds compatible with both.
greaterThan(QT_MAJOR_VERSION, 5): QMAKE_UIC_FLAGS += --connections string

# Unquoted: main.cpp stringifies it with XSTR(), as CMakeLists.txt does.
DEFINES += QC_APPDIR=librecad

# Let RS_System find plugins installed to LIBRECAD_PLUGIN_INSTALL_DIR.
!isEmpty(LIBRECAD_PLUGIN_INSTALL_DIR) {
    DEFINES += "LC_PLUGIN_INSTALL_DIR=\"\\\"$$LIBRECAD_PLUGIN_INSTALL_DIR\\\"\""
}

unix:exists($$PWD/../../.git) {
    # qmake runs in the project directory, including for shadow builds.
    gitVersion = $$system(git describe --always 2>/dev/null)
    !isEmpty(gitVersion): LC_VERSION = $$gitVersion
}
win32 {
    # add MSYSGIT_DIR = PathToGitBinFolder (without quotes) in custom.pro file, for commit hash in about dialog
    !isEmpty( MSYSGIT_DIR ) {
        LC_VERSION = $$system( \"$$MSYSGIT_DIR/git.exe\" describe || echo "$${LC_VERSION}")
    }

    msvc {
        QMAKE_CXXFLAGS += /bigobj
    } else {
        QMAKE_CXXFLAGS += -Wa,-mbig-obj
    }
}

# Make does not notice changed -D flags. Only main.h readers need the
# revision. write_file preserves the timestamp when the value is unchanged.
!lupdate_only:!equals(TARGET, LibreCADOffsetWorker) {
    versionDefine = "$${LITERAL_HASH}define LC_VERSION $$LC_VERSION"
    !write_file($$OUT_PWD/$$GENERATED_DIR/lc_build_version.h, versionDefine): error("Cannot write LibreCAD version")
    INCLUDEPATH += $$GENERATED_DIR
    DEFINES += LC_QMAKE_VERSION
}
DEFINES += LC_PRERELEASE=\"$$LC_PRERELEASE\"

# Pass NO_TIMESTAMP=true to qmake to omit the build date (reproducible builds).
isEmpty(NO_TIMESTAMP): NO_TIMESTAMP = false
!contains(NO_TIMESTAMP, ^(true|false)$): error("NO_TIMESTAMP must be true or false")
equals(NO_TIMESTAMP, true): DEFINES += NO_TIMESTAMP

# The include directories below are relative to this file, independent of
# which executable is being built. Leave user and package paths untouched.
LC_INCLUDE_DIRS = \
    ../../libraries/libdxfrw/src \
    ../../libraries/libdxfrw/src/intern \
    ../../libraries/jwwlib/src \
    ../../libraries/shapelib/src \
    ../../libraries/qtbidi \
    cmd \
    lib/actions \
    lib/actions/visual_snap \
    lib/actions/options \
    lib/creation \
    lib/debug \
    lib/engine \
    lib/engine/document \
    lib/engine/document/blocks \
    lib/engine/document/container \
    lib/engine/document/dimstyles \
    lib/engine/document/entities \
    lib/engine/document/entities/support \
    lib/engine/document/fonts \
    lib/engine/document/layers \
    lib/engine/document/linetypes \
    lib/engine/document/patterns \
    lib/engine/document/selection \
    lib/engine/document/textstyles \
    lib/engine/document/ucs \
    lib/engine/document/variables \
    lib/engine/document/views \
    lib/engine/clipboard \
    lib/engine/overlays \
    lib/engine/overlays/angles_base \
    lib/engine/overlays/highlight \
    lib/engine/overlays/preview \
    lib/engine/overlays/references \
    lib/engine/overlays/crosshair \
    lib/engine/overlays/info_cursor \
    lib/engine/overlays/overlay_box \
    lib/engine/overlays/ucs_mark \
    lib/engine/undo \
    lib/engine/utils \
    lib/engine/settings \
    lib/fileio \
    lib/filters \
    lib/generators \
    lib/generators/makercamsvg \
    lib/generators/layers \
    lib/generators/image \
    lib/gui \
    lib/gui/grid \
    lib/gui/render \
    lib/gui/render/headless \
    lib/gui/render/widget \
    lib/information \
    lib/math \
    lib/modification \
    lib/selection \
    lib/selection/metaentity \
    lib/selection/metaentity/entities \
    lib/printing \
    lib/properties \
    actions \
    actions/dock_widgets \
    actions/dock_widgets/block \
    actions/dock_widgets/entity_info \
    actions/dock_widgets/layer \
    actions/dock_widgets/library \
    actions/dock_widgets/ucs_list \
    actions/drawing \
    actions/drawing/draw \
    actions/drawing/draw/arc \
    actions/drawing/draw/circle \
    actions/drawing/draw/curve \
    actions/drawing/draw/spline \
    actions/drawing/draw/dimensions \
    actions/drawing/draw/ellipse \
    actions/drawing/draw/hatch \
    actions/drawing/draw/image \
    actions/drawing/draw/line \
    actions/drawing/draw/point \
    actions/drawing/draw/rect \
    actions/drawing/draw/polygon \
    actions/drawing/draw/line/misc \
    actions/drawing/draw/polyline \
    actions/drawing/draw/text \
    actions/drawing/edit \
    actions/drawing/info \
    actions/drawing/pick \
    actions/drawing/modify \
    actions/drawing/pen \
    actions/drawing/rel_zero \
    actions/drawing/selection \
    actions/drawing/snap \
    actions/drawing/zoom \
    actions/file \
    actions/options \
    actions/print_preview \
    ui \
    ui/action_options \
    ui/action_options/circle \
    ui/action_options/curve \
    ui/action_options/spline \
    ui/action_options/dimensions \
    ui/action_options/edit \
    ui/action_options/image \
    ui/action_options/info \
    ui/action_options/insert \
    ui/action_options/line \
    ui/action_options/rect \
    ui/action_options/polygon \
    ui/action_options/misc \
    ui/action_options/modify \
    ui/action_options/ellipse \
    ui/action_options/other \
    ui/action_options/polyline \
    ui/action_options/point \
    ui/action_options/print_preview \
    ui/action_options/selection \
    ui/action_options/snap \
    ui/action_options/text \
    ui/actions \
    ui/components \
    ui/components/relative_position_assistant \
    ui/components/comboboxes \
    ui/components/containers \
    ui/components/creators \
    ui/components/layouts \
    ui/components/pen \
    ui/components/status_bar \
    ui/components/toolbars \
    ui/components/utils \
    ui/dialogs \
    ui/dialogs/actions \
    ui/dialogs/actions/quick_selection \
    ui/dialogs/entity \
    ui/dialogs/creators \
    ui/dialogs/file \
    ui/dialogs/file/export \
    ui/dialogs/file/export/layers \
    ui/dialogs/file/export/image \
    ui/dialogs/file/export/makercam \
    ui/dialogs/main \
    ui/dialogs/settings \
    ui/dialogs/settings/dimstyles \
    ui/dialogs/settings/dimstyles/dimstyle_manager \
    ui/dialogs/settings/dimstyles/dimstyle_manager/support \
    ui/dialogs/settings/options_device \
    ui/dialogs/settings/options_drawing \
    ui/dialogs/settings/options_general \
    ui/dialogs/settings/options_widget \
    ui/dialogs/settings/shortcuts \
    ui/dock_widgets \
    ui/dock_widgets/block_widget \
    ui/dock_widgets/command_line \
    ui/dock_widgets/entity_info \
    ui/dock_widgets/layer_widget \
    ui/dock_widgets/layers_tree \
    ui/dock_widgets/library_widget \
    ui/dock_widgets/pen_palette \
    ui/dock_widgets/pen_wizard \
    ui/dock_widgets/property_sheet \
    ui/dock_widgets/property_sheet/lib \
    ui/dock_widgets/property_sheet/lib/view \
    ui/dock_widgets/property_sheet/lib/view/edit \
    ui/dock_widgets/property_sheet/lib/widgets \
    ui/dock_widgets/property_sheet/lib/widgets/sheet \
    ui/dock_widgets/property_sheet/metaentity \
    ui/dock_widgets/property_sheet/metaentity/entities \
    ui/dock_widgets/property_sheet/metaentity/entities/document \
    ui/dock_widgets/property_sheet/properties \
    ui/dock_widgets/property_sheet/properties/action \
    ui/dock_widgets/property_sheet/properties/bool \
    ui/dock_widgets/property_sheet/properties/color \
    ui/dock_widgets/property_sheet/properties/double \
    ui/dock_widgets/property_sheet/properties/enum \
    ui/dock_widgets/property_sheet/properties/int \
    ui/dock_widgets/property_sheet/properties/layer \
    ui/dock_widgets/property_sheet/properties/linetype \
    ui/dock_widgets/property_sheet/properties/linewidth \
    ui/dock_widgets/property_sheet/properties/rect \
    ui/dock_widgets/property_sheet/properties/rsvector \
    ui/dock_widgets/property_sheet/properties/string \
    ui/dock_widgets/views_list \
    ui/dock_widgets/ucs_list \
    ui/dock_widgets/workspaces \
    ui/dock_widgets/cad \
    ui/main \
    ui/main/init \
    ui/main/persistence \
    ui/main/release_check \
    ui/main/support \
    ui/main/fontviewer \
    ui/main/workspaces \
    ui/view \
    main \
    main/console_dxf2pdf \
    plugins
for(dir, LC_INCLUDE_DIRS): INCLUDEPATH += $$clean_path($$PWD/$$dir)
