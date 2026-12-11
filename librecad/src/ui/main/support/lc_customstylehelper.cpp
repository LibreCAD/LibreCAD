/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2025 LibreCAD.org
 Copyright (C) 2025 sand1024

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/
#include "lc_customstylehelper.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStyleFactory>
#include <QWidget>

#include "rs_settings.h"
#include "rs_system.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

void LC_CustomStyleHelper::loadFromSettings() {
    LC_GROUP("Widgets");
    {
        const bool allowStyle = LC_GET_BOOL("AllowStyle", false);
        if (allowStyle) {
            const QString style = LC_GET_STR("Style", "");
            QApplication::setStyle(QStyleFactory::create(style));
        }

        const QString sheet_path = LC_GET_STR("StyleSheet", "");
        if (LC_GET_BOOL("AllowStyleSheet", true) && loadStyleSheet(sheet_path)) {
            m_styleSheetPath = sheet_path;
        }
    }
}

bool LC_CustomStyleHelper::loadStyleSheet(const QString& path) {
    QString resolvedPath = path;
    if (!resolvedPath.isEmpty() && !QFile::exists(resolvedPath)) {
        resolvedPath = resolveBundledPath(path);
    }
    bool isDark = false;
    if (!resolvedPath.isEmpty() && QFile::exists(resolvedPath)) {
        QFile file(resolvedPath);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QByteArray contents = file.readAll();
            qApp->setStyleSheet(QString::fromLatin1(contents));
            m_styleSheetPath = path;
            isDark = detectDarkStyleSheet(contents);
            updateTitleBarTheme(isDark);
            return true;
        }
    }
    else {
        qApp->setStyleSheet("");
        m_styleSheetPath = path;
        updateTitleBarTheme(false);
    }
    return false;
}

QStringList LC_CustomStyleHelper::getBundledStyleSheets() const {
    QStringList result;
    const QStringList dirs = RS_System::instance()->getDirectoryList("stylesheets");
    for (const auto& dir : dirs) {
        const QDir d(dir);
        if (d.exists()) {
            const auto entries = d.entryList({"*.qss"}, QDir::Files, QDir::Name);
            for (const auto& entry : entries) {
                const QString name = QFileInfo(entry).completeBaseName();
                if (!result.contains(name)) {
                    result.append(name);
                }
            }
        }
    }
    return result;
}

QString LC_CustomStyleHelper::resolveBundledPath(const QString& name) const {
    const QString fileName = name.endsWith(".qss") ? name : name + ".qss";
    const QStringList dirs = RS_System::instance()->getDirectoryList("stylesheets");
    for (const auto& dir : dirs) {
        const QString fullPath = dir + "/" + fileName;
        if (QFile::exists(fullPath)) {
            return fullPath;
        }
    }
    return {};
}

void LC_CustomStyleHelper::reloadStyleSheet() {
    loadStyleSheet(m_styleSheetPath);
}

bool LC_CustomStyleHelper::detectDarkStyleSheet(const QByteArray& contents) {
    QRegularExpression rx(R"(QWidget\s*\{[^}]*background-color\s*:\s*([^;]+))");
    auto match = rx.match(QString::fromLatin1(contents));
    if (match.hasMatch()) {
        QColor bg(match.captured(1).trimmed());
        if (bg.isValid()) {
            return bg.lightnessF() < 0.4;
        }
    }
    return false;
}

void LC_CustomStyleHelper::updateTitleBarTheme([[maybe_unused]] bool dark) {
#ifdef Q_OS_WIN
    auto *win = qApp->activeWindow();
    if (!win) {
        const auto widgets = qApp->topLevelWidgets();
        for (auto *w : widgets) {
            if (w->isWindow() && w->isVisible()) {
                win = w;
                break;
            }
        }
    }
    if (win) {
        BOOL useDark = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(reinterpret_cast<HWND>(win->winId()),
                              20, &useDark, sizeof(useDark));
    }
#endif
}
