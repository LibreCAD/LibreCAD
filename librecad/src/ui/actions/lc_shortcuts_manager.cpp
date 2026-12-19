/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2024 LibreCAD.org
 Copyright (C) 2024 sand1024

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

#include "lc_shortcuts_manager.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTextDocument>

#include "lc_shortcutsstorage.h"
#include "rs_debug.h"
#include "rs_settings.h"
#include "rs_system.h"

LC_ShortcutsManager::LC_ShortcutsManager() = default;

int LC_ShortcutsManager::saveShortcuts(
    QMap<QString, LC_ShortcutInfo *> &shortcuts, QMap<QString, QAction *> &actionsMap) const {

    applyShortcutsMapToActionsMap(shortcuts, actionsMap);
    updateActionTooltips(actionsMap);

    const QString defaultShortcutsFileName = getDefaultShortcutsFileName();

    const int saveResult = LC_ShortcutsStorage::saveShortcuts(defaultShortcutsFileName, shortcuts.values(), false);
    return saveResult;
}

int LC_ShortcutsManager::loadShortcuts(QMap<QString, QAction *> &actionsMap) const {
    const QString defaultFileName = getDefaultShortcutsFileName();
    auto shortcuts = QMap<QString, QKeySequence>();
    const int loadResult = loadShortcuts(defaultFileName, &shortcuts);
    if (loadResult == LC_ShortcutsStorage::OK){
        applyKeySequencesMapToActionsMap(shortcuts, actionsMap);
    }
    updateActionTooltips(actionsMap);
    return loadResult;
}

int LC_ShortcutsManager::saveShortcuts(const QString &fileName, const QList<LC_ShortcutInfo *> &shortcutsList) const {
    const int result = LC_ShortcutsStorage::saveShortcuts(fileName, shortcutsList);
    return result;
}

int LC_ShortcutsManager::loadShortcuts(const QString &filename, QMap<QString, QKeySequence> *result) const{
   return LC_ShortcutsStorage::loadShortcuts(filename, result);
}

static bool showShortcutHints() {
    return LC_GET_ONE_BOOL("Appearance", "ShowKeyboardShortcutsInTooltips", true);
}

void LC_ShortcutsManager::updateActionTooltips(const QMap<QString, QAction *> &actionsMap) const {
    updateActionShortcutTooltips(actionsMap, showShortcutHints());
}

void LC_ShortcutsManager::init() const {
    const QString defaultFileName = getDefaultShortcutsFileName();
    if (!defaultFileName.isEmpty()) {
        const QFile defaultFile(defaultFileName);
        if (defaultFile.exists()) {
            const QString backupFileName = defaultFileName + ".bak";
            QFile::copy(defaultFileName, backupFileName);
        }
    }
}

void LC_ShortcutsManager::applyShortcutsMapToActionsMap(QMap<QString, LC_ShortcutInfo*> &shortcuts, QMap<QString, QAction *> &actionsMap) const{
    for (auto [key, shortcut] : shortcuts.asKeyValueRange()){
        QAction* action = actionsMap[key];
        if (action != nullptr){
            action->setShortcut(shortcut->getKey());
        }
    }
}

void LC_ShortcutsManager::applyKeySequencesMapToActionsMap(QMap<QString, QKeySequence> &shortcuts, QMap<QString, QAction *> &actionsMap) const{
    for (auto [name, shortcut] : shortcuts.asKeyValueRange()){
        QAction* action = actionsMap[name];
        if (action != nullptr){
            action->setShortcut(shortcut);
            action->setShortcutContext(Qt::ApplicationShortcut);
        }
    }
}

void LC_ShortcutsManager::assignShortcutsToActions(const QMap<QString, QAction *> &map, const std::vector<LC_ShortcutInfo> &shortcutsList) const {
    for (const LC_ShortcutInfo &a: shortcutsList){
        QAction* createdAction = map[a.getName()];
        if (createdAction != nullptr){
            const QList<QKeySequence> &list = a.getKeysList();
            if (list.isEmpty()) {
                const QKeySequence &sequence = a.getKey();
                if (sequence != QKeySequence::UnknownKey) {
                    createdAction->setShortcut(sequence);
                }
            } else { // todo - support for future
                createdAction->setShortcuts(list);
            }
        }
    }
}

// Literal labels can resemble rich text, even without a shortcut hint.
static constexpr auto PROPERTY_LITERAL_TOOLTIP = "tooltip.literal";

QString LC_ShortcutsManager::getPlainActionToolTip(const QAction* action) {
    if (!action) {
        return {};
    }
    const auto original = action->property(PROPERTY_SHORTCUT_BACKUP);
    return original.isValid() ? original.toString() : action->toolTip();
}

static void setShortcutToolTip(QAction* action, const QString& html) {
    const QColor color = QApplication::palette().color(QPalette::ToolTipText);
    // Black cannot be lightened (QTBUG-9343).
    const QString shortcutColor = color.value() == 0 ? "gray"
        : color.lighter(color.value() < 128 ? 150 : 50).name();
    action->setToolTip(QString(
        "<p style='white-space:pre'>%1&nbsp;&nbsp;<code style='color:%2; font-size:small'>%3</code></p>")
        .arg(html, shortcutColor, action->shortcut().toString(QKeySequence::NativeText).toHtmlEscaped()));
}

static void setLiteralToolTip(QAction* action, const QString& tooltip, bool showHints) {
    if (showHints && !action->shortcut().isEmpty()) {
        setShortcutToolTip(action, tooltip.toHtmlEscaped());
    } else if (Qt::mightBeRichText(tooltip)) {
        action->setToolTip(QStringLiteral("<p style='white-space:pre'>%1</p>").arg(tooltip.toHtmlEscaped()));
    } else {
        action->setToolTip(tooltip);
    }
}

void LC_ShortcutsManager::setActionTextAndToolTip(QAction* action, const QString& pattern, const QString& name) {
    const QString text = name.isEmpty() ? pattern : pattern.arg(QString(name).replace("&", "&&"));
    if (action->text() == text) {
        return;
    }
    action->setText(text);
    // Strip menu markers before interpolation so ellipses in the filename survive.
    const QString label = strippedActionText(pattern);
    const QString tooltip = name.isEmpty() ? label : label.arg(name);
    action->setProperty(PROPERTY_SHORTCUT_BACKUP, tooltip);
    action->setProperty(PROPERTY_LITERAL_TOOLTIP, true);
    setLiteralToolTip(action, tooltip, showShortcutHints());
}

void LC_ShortcutsManager::updateActionShortcutTooltips(const QMap<QString, QAction *> &map, const bool enable) const {
    for (auto [key, action] : map.asKeyValueRange()) {
        if (!action) {
            LC_ERR << "LC_ShortcutsManager::updateActionShortcutTooltips - Action is null in the map, ignored. Key " << key;
            continue;
        }
        const auto original = action->property(PROPERTY_SHORTCUT_BACKUP);
        if (action->property(PROPERTY_LITERAL_TOOLTIP).toBool()) {
            setLiteralToolTip(action, original.toString(), enable);
            continue;
        }
        if (enable && !action->shortcut().isEmpty()) {
            const QString tooltip = original.isValid() ? original.toString() : action->toolTip();
            if (!original.isValid()) {
                action->setProperty(PROPERTY_SHORTCUT_BACKUP, tooltip);
            }
            // A custom tooltip may already contain intentional markup.
            setShortcutToolTip(action, Qt::mightBeRichText(tooltip) ? tooltip : tooltip.toHtmlEscaped());
        } else if (original.isValid()) {
            action->setToolTip(original.toString());
            action->setProperty(PROPERTY_SHORTCUT_BACKUP, QVariant());
        }
    }
}

QString LC_ShortcutsManager::strippedActionText(QString s) {
    s.remove(QStringLiteral("..."));
    s.remove(QChar(0x2026));
    for (int i = 0; i < s.size(); ++i) {
        if (s.at(i) == QLatin1Char('&')) {
            s.remove(i, 1);
        }
    }
    return s.trimmed();
}

QString LC_ShortcutsManager::getShortcutsMappingsFolder() const {
    QString settingsDir = LC_GET_ONE_STR("Paths", "OtherSettingsDir", RS_System::instance()->getAppDataDir()).trimmed();
    return settingsDir;
}

QString LC_ShortcutsManager::getDefaultShortcutsFileName() const {
    const QString path =  getShortcutsMappingsFolder() + "/shortcuts.lcsc";
    return QDir::toNativeSeparators(path);
}
