# This file is part of LibreCAD. SPDX-License-Identifier: GPL-2.0-or-later

TEMPLATE = app
TARGET = LibreCADOffsetWorker
CONFIG += console
CONFIG -= app_bundle
include(../src/lc_link.pri)
macx: DESTDIR = $$INSTALLDIR/LibreCAD.app/Contents/MacOS

HEADERS += ../src/lib/offset_worker/lc_offsetworkerkernel.h
SOURCES += ../src/lib/offset_worker/lc_offsetworkerkernel.cpp \
           ../src/lib/offset_worker/lc_offsetworkermain.cpp
