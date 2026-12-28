# This file is part of LibreCAD. SPDX-License-Identifier: GPL-2.0-or-later

# These files belong to the GUI executable and to the translation catalog.
HEADERS += \
    $$PWD/main/console_command_utils.h \
    $$PWD/main/console_dxf2dwg.h \
    $$PWD/main/console_dxf2pdf/console_dxf2pdf.h \
    $$PWD/main/console_dxf2pdf/pdf_print_loop.h \
    $$PWD/main/console_dxf2png.h \
    $$PWD/ui/dialogs/main/qg_dlginitial.h

SOURCES += \
    $$PWD/main/main.cpp \
    $$PWD/main/console_command_utils.cpp \
    $$PWD/main/console_dxf2dwg.cpp \
    $$PWD/main/console_dxf2pdf/console_dxf2pdf.cpp \
    $$PWD/main/console_dxf2pdf/pdf_print_loop.cpp \
    $$PWD/main/console_dxf2png.cpp \
    $$PWD/ui/dialogs/main/qg_dlginitial.cpp

FORMS += $$PWD/ui/dialogs/main/qg_dlginitial.ui
