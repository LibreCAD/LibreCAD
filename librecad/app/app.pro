# This file is part of LibreCAD. SPDX-License-Identifier: GPL-2.0-or-later

TEMPLATE = app
TARGET = LibreCAD
unix:!macx: TARGET = librecad
DISABLE_POSTSCRIPT = false
include(../src/lc_link.pri)
include(../src/lc_app_sources.pri)
VERSION = $$LC_VERSION

RESOURCES += ../res/arrows/arrows.qrc
RESOURCES += ../res/controls/controls.qrc
RESOURCES += ../res/dxf/dxf.qrc
RESOURCES += ../res/gdt/gdt.qrc
RESOURCES += ../res/icons/icons.qrc
RESOURCES += ../res/images/images.qrc
RESOURCES += ../../licenses/licenses.qrc

unix {
    macx {
        # CFBundleShortVersionString/CFBundleVersion must be numeric x.y.z, so
        # reduce LC_VERSION to that ("2.2.2_alpha1-618-g27add5380" -> "2.2.2"),
        # matching what the CMake build derives from PROJECT_VERSION. Uses cut
        # rather than a sed regex because qmake eats the backslashes.
        VERSION=$$system(echo "$${LC_VERSION}" | sed -e 's/^v//' | cut -d- -f1 | cut -d_ -f1 | cut -d. -f1-3)
        QMAKE_INFO_PLIST = ../src/Info.plist.app
        ICON = ../res/images/librecad.icns
        contains(DISABLE_POSTSCRIPT, false) {
            QMAKE_POST_LINK = /bin/sh $$_PRO_FILE_PWD_/../../scripts/postprocess-osx.sh $$OUT_PWD/$${DESTDIR}/$${TARGET}.app/ $$[QT_INSTALL_BINS];
            # PlistBuddy's Set takes no type argument (only Add does), so a
            # literal "string" here ended up in the value.
            QMAKE_POST_LINK += /usr/libexec/PlistBuddy -c \"Set :CFBundleGetInfoString $${TARGET} $${LC_VERSION}\" $$OUT_PWD/$${DESTDIR}/$${TARGET}.app/Contents/Info.plist;
        }
    }
    else {
        RC_FILE = ../res/images/librecad.icns
        contains(DISABLE_POSTSCRIPT, false) {
            QMAKE_POST_LINK = cd $$_PRO_FILE_PWD_/../.. && scripts/postprocess-unix.sh $$[QT_INSTALL_BINS]
        }
    }
}
win32 {
    RC_FILE = ../res/images/librecad.rc
    RC_ICONS = ../res/images/librecad.ico
    contains(DISABLE_POSTSCRIPT, false) {
        QMAKE_POST_LINK = "$$_PRO_FILE_PWD_/../../scripts/postprocess-win.bat" $$LC_VERSION
    }
}
