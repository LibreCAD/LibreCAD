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

#include "lc_shortcutstreemodel.h"

#include <QApplication>

#include "lc_actiongroup.h"
#include "lc_actiongroupmanager.h"
#include "lc_shortcuttreeitem.h"

LC_ShortcutsTreeModel::LC_ShortcutsTreeModel(QObject *parent):QAbstractItemModel(parent) {
    m_filteringRegexp.setPatternOptions(QRegularExpression::CaseInsensitiveOption);
}

LC_ShortcutsTreeModel::~LC_ShortcutsTreeModel() {
    delete m_rootItem;
    qDeleteAll(m_shortcuts);
}

QModelIndex LC_ShortcutsTreeModel::rebuildModel(LC_ActionGroupManager* pManager, const QModelIndex& selection) {
    // Only the shortcut records survive the reset. Every visible group has at
    // least one action, so its first action also identifies the group.
    const auto* selected = getItemForIndex(selection);
    const bool restoreGroup = selected && selected->isGroup();
    const auto* actionToRestore = restoreGroup ? selected->child(0) : selected;
    const auto* shortcutToRestore = actionToRestore ? actionToRestore->getShortcutInfo() : nullptr;
    LC_ShortcutTreeItem* restored = nullptr;

    beginResetModel();
    auto* root = new LC_ShortcutTreeItem(nullptr, QIcon(), "", "");

    const QList<LC_ActionGroup *> &groupsList = pManager->allGroupsList();

    for (const LC_ActionGroup* group: groupsList){
        if (group->isActionMappingsMayBeConfigured()) {
            auto *groupChild = new LC_ShortcutTreeItem(root, group->getIcon(), group->getDescription(),
                                                       group->getDescription());

            for (const QAction *action: group->actions()) {

                const QVariant &configurable = action->property(LC_ShortcutInfo::PROPERTY_ACTION_SHORTCUT_CONFIGURABLE);
                if (configurable.isValid()){
                    if (!configurable.toBool()){
                        continue;
                    }
                }

                QString actionName = action->objectName();
                bool hasRegexpMatch = false;
                if (m_filterForConflicts) {
                } else if (m_hasRegexp) {
                    QString actionText = action->text().remove("&").toLower();
                    hasRegexpMatch = m_filteringRegexp.match(actionText, 0).hasMatch();

                    if (m_regexpHighlightMode) {
                        // we'll highlight it later based on the flag
                    } else { // in filtering mode, skip if no match
                        if (hasRegexpMatch) {
                            // don't need it anymore for highlight mode, so we'll clear it
                            hasRegexpMatch = false;
                        } else {
                            continue; // skip this layer at all as it was not matched
                        }
                    }
                }

                auto *shortcutInfo = m_shortcuts[actionName];
                if (shortcutInfo == nullptr) {
                    shortcutInfo = new LC_ShortcutInfo(actionName, action->shortcut());
                    m_shortcuts[actionName] = shortcutInfo;
                }
                if (m_filterForConflicts) {
                    if (shortcutInfo->hasCollision()) {
//                        LC_ERR << shortcutInfo->getName();
                    }
                    else{
                        continue;
                    }
                }
                LC_ShortcutTreeItem *child = groupChild->addChild(action, shortcutInfo);
                child->setMatched(hasRegexpMatch);
                if (shortcutInfo == shortcutToRestore) {
                    restored = restoreGroup ? groupChild : child;
                }
            }
            if (groupChild->childCount() > 0) {
                root->addChild(groupChild);
            } else {
                delete groupChild;
            }
        }
    }

    delete m_rootItem;
    setRootItem(root);
    endResetModel();
    dataChanged(QModelIndex(), QModelIndex());
    return restored ? createIndex(restored->row(), 0, restored) : QModelIndex{};
}

Qt::ItemFlags LC_ShortcutsTreeModel::flags(const QModelIndex &index) const {
    return QAbstractItemModel::flags(index);
}

int LC_ShortcutsTreeModel::columnCount([[maybe_unused]]const QModelIndex &parent) const {
    return LAST;
}

int LC_ShortcutsTreeModel::rowCount(const QModelIndex &parent) const {
    const LC_ShortcutTreeItem *parentItem = nullptr;
    if (!parent.isValid()) {
        parentItem = m_rootItem;
    }
    else {
        parentItem = getItemForIndex(parent);
    }

    if (parentItem == nullptr) {
        return 0;
    }

    const int result = parentItem->childCount();
    return result;
}

int LC_ShortcutsTreeModel::translateColumn(const int column) const{
    return column;
}

QModelIndexList LC_ShortcutsTreeModel::getPersistentIndexList() const {
    return persistentIndexList();
}

QVariant LC_ShortcutsTreeModel::data(const QModelIndex &index, const int role) const {
    if (index.isValid()) {
        LC_ShortcutTreeItem *mappingItem = getItemForIndex(index);
        if (mappingItem == nullptr) {
            return QVariant();
        }
        const int col = translateColumn(index.column());

        switch (role) {
            case Qt::DecorationRole: {
                if (col == ICON) {
                    return mappingItem->getIcon();
                }
                break;
            }
            case Qt::UserRole: {
                return mappingItem->getName();
            }
            case Qt::DisplayRole: {
                switch (col){
                    case NAME:
                        return mappingItem->getName();
                    case SHORTCUT:
                        return mappingItem->getShortcutViewString();
                    default:
                        break;
                }
                break;
            }
            case Qt::BackgroundRole: {
                if (mappingItem->isGroup()){
                    QPalette palette = QApplication::palette();

                    // Option A: Subtle contrast (alternate item view color)
                    return palette.color(QPalette::AlternateBase);

                    // Option B: Distinct panel contrast (window container color)
                    // return palette.color(QPalette::Window);
                }
                break;
            }
            case Qt::FontRole: {
                QFont font;
                if (mappingItem->isModified()){
                    font.setItalic(true);
                    if (SHORTCUT == col){
                        font.setBold(true);
                    }
                    return font;
                }
                if (mappingItem ->hasCollision()){
                    font.setBold(true);
                    return font;
                }
                break;
            }
            case Qt::ForegroundRole:{
                if (mappingItem -> isMatched()){ // highlighting of items that are matched by filter regexpt
                    return QColorConstants::Blue/*options->matchedItemColor*/ ;
                }

                if (mappingItem->hasCollision()){
                    return QColorConstants::Red;
                }
                break;
            }

/*        case Qt::ToolTipRole:{
            if (options->showToolTips){ // show tooltip with full name of layer
                if (NAME == col) {
                    QString displayName =  layerItem->getFullName();
                    return displayName;
                }
            }
            break;
        }*/

            default:
                // do nothing;
                break;
        }
    }

    return QVariant();
}

QModelIndex LC_ShortcutsTreeModel::parent(const QModelIndex &index) const {
    if (index.isValid()){
        const LC_ShortcutTreeItem *childItem = getItemForIndex(index);
        if (childItem != nullptr) {
            const LC_ShortcutTreeItem *parentItem = childItem->parent();
            if (parentItem != m_rootItem) {
                return createIndex(parentItem->row(), 0, parentItem);
            }
        }
    }
    return QModelIndex();
}

QModelIndex LC_ShortcutsTreeModel::index(const int row, const int column, const QModelIndex &parent) const {
    if (!hasIndex(row, column, parent)) {
        return QModelIndex();
    }

    const LC_ShortcutTreeItem *parentItem = nullptr;

    if (!parent.isValid()) {
        parentItem = m_rootItem;
    }
    else {
        parentItem = getItemForIndex(parent);
    }

    const LC_ShortcutTreeItem *childItem = parentItem->child(row);
    if (childItem != nullptr) {
        return createIndex(row, column, childItem);
    }
    return QModelIndex();
}

LC_ShortcutTreeItem* LC_ShortcutsTreeModel::getItemForIndex(const QModelIndex &index) const{
    LC_ShortcutTreeItem* result = nullptr;
    if (index.isValid()){
        result = static_cast<LC_ShortcutTreeItem*>(index.internalPointer());
    }
    return result;
}

void LC_ShortcutsTreeModel::setFilteringRegexp(const QString &regexp, const bool highlightMode) {
    m_filteringRegexp.setPattern(regexp);
    //filteringRegexp.setPatternSyntax(QRegExp::WildcardUnix);
    m_hasRegexp = !regexp.trimmed().isEmpty();
    m_regexpHighlightMode = highlightMode;
}

void LC_ShortcutsTreeModel::setRootItem(LC_ShortcutTreeItem *rootItem) {
    m_rootItem = rootItem;
}

void LC_ShortcutsTreeModel::resetAllToDefault() {
    for (LC_ShortcutInfo* shortcut:std::as_const(m_shortcuts)){
        shortcut->resetToDefault();
        shortcut->setCollision(false);
    }
    dataChanged(QModelIndex(), QModelIndex());
}

bool LC_ShortcutsTreeModel::checkForCollisions(LC_ShortcutInfo *shortcutInfo) {
    bool hasCollisions = false;
    for (const auto currentShortcut: std::as_const(m_shortcuts)){
        currentShortcut->setCollision(false);
    }
    if (shortcutInfo != nullptr) { // simple check, for this shortcut only
        const QKeySequence keyToTest = shortcutInfo->getKey();
        for (auto *shortcut: std::as_const(m_shortcuts)) {
            if (shortcut != shortcutInfo) {
                if (shortcut->hasTheSameKey(keyToTest)) {
                    shortcut->setCollision(true);
                    hasCollisions = true;
                }
            }
        }
        shortcutInfo->setCollision(hasCollisions);
    }
    else { // checking for all possible duplicates
        for (const auto currentShortcut: std::as_const(m_shortcuts)){
            if (currentShortcut->hasCollision()){
                continue;
            }
            QKeySequence keyToTest = currentShortcut->getKey();
            for (const auto anotherShortcut: std::as_const(m_shortcuts)){
                if (anotherShortcut != currentShortcut){
                    if (anotherShortcut->hasTheSameKey(keyToTest)){
                        hasCollisions = true;
                        currentShortcut->setCollision(true);
                        anotherShortcut->setCollision(true);
//                        LC_ERR << currentShortcut->getName() << " and " << anotherShortcut->getName();
                    }
                }
            }
        }
    }
    return hasCollisions;
}

const QMap<QString, LC_ShortcutInfo *> &LC_ShortcutsTreeModel::getShortcuts() const {
    return m_shortcuts;
}

void LC_ShortcutsTreeModel::setFilterForConflicts(const bool filter) {
    m_filterForConflicts = filter;
}

void LC_ShortcutsTreeModel::collectShortcuts(QList<LC_ShortcutInfo *> &items, const bool includeEmpty) {
    for (const auto shortcut : std::as_const(m_shortcuts)){
        if (shortcut->hasKey() || includeEmpty){
            items << shortcut;
        }
    }
}

/**
 * applies given map of shortcuts mapping to stored map
 * @param map
 * @param replace - defines whether provided shortcuts should be merged into existing map or whether they should replace them.
 * if replace is true, original shortcuts keys are cleared (to no shortcut state) first, otherwise original shortcuts survive if
 *  there is no corresponding key in provided map
 */
void LC_ShortcutsTreeModel::applyShortcuts(const QMap<QString, QKeySequence> &map, const bool replace) {
    if (replace){
        for (const auto shortcut: std::as_const(m_shortcuts)){
            shortcut->clear();
        }
    }
    for (auto [key, value] : map.asKeyValueRange()) {
        LC_ShortcutInfo* existingShortcut = m_shortcuts[key];
        if (existingShortcut != nullptr){
            existingShortcut->setKey(value);
        }
        else{
            // todo - basically, this is not truly possible situation - it means that there is mapping to old action that was removed (or some trash in xml)
            // todo - not sure that should be handled somehow, so let's just skip such entries for now
        }
    }
}

bool LC_ShortcutsTreeModel::isModified() {
    for (const auto shortcut: std::as_const(m_shortcuts)){
        if (shortcut->isModified()){
            return true;
        }
    }
    return false;
}
