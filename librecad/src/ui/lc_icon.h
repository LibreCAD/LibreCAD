/*
 * Palette-aware built-in icons.
 *
 * This file is part of LibreCAD and is licensed under the GNU General Public
 * License, version 2 or (at your option) any later version.
 */
#ifndef LC_ICON_H
#define LC_ICON_H

#include <QIcon>
#include <QString>

namespace LC_Icon {
QIcon fromResource(const QString &path);
QIcon fromSvg(const QString &path);
}

#endif // LC_ICON_H
