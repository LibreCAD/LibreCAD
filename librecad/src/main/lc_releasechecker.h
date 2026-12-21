// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreCAD.org

#ifndef LC_RELEASECHECKER_H
#define LC_RELEASECHECKER_H

#include "lc_storepackage.h"

#include <QString>

class QCheckBox;
class QWidget;

namespace LC_ReleaseChecker {
void initOption(QCheckBox* option, bool firstRun);
void saveOption(const QCheckBox* option);
bool shouldCheckOnStartup(bool setupAccepted, bool fromStore = LC_StorePackage::runsFromStorePackage());
QString newerReleaseTag(const QString& currentVersion, const QByteArray& response);
void checkOnStartup(QWidget* parent, bool setupAccepted);
}

#endif
