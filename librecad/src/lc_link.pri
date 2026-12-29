# This file is part of LibreCAD. SPDX-License-Identifier: GPL-2.0-or-later

# Both applications consume exactly the same archive and its link dependencies.
include(lc_build.pri)
DESTDIR = $$INSTALLDIR
INCLUDEPATH += $$LC_SHARED_DIR/ui

# Use the actual archives for both link order and incremental relinking.
LC_ARCHIVES = $$LC_SHARED_DIR/$${QMAKE_PREFIX_STATICLIB}librecad_lib.$$QMAKE_EXTENSION_STATICLIB
LC_LIBRARIES = dxfrw jwwlib shapelib lcqtbidi
for(lib, LC_LIBRARIES) {
    LC_ARCHIVES += ../../generated/lib/$${QMAKE_PREFIX_STATICLIB}$${lib}.$$QMAKE_EXTENSION_STATICLIB
}
PRE_TARGETDEPS += $$LC_ARCHIVES
LIBS = $$LC_ARCHIVES $$LIBS
win32: LIBS += -ldbghelp -ldwmapi
