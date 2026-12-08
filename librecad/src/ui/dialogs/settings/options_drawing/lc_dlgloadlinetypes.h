/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#ifndef LC_DLGLOADLINETYPES_H
#define LC_DLGLOADLINETYPES_H

#include <vector>

#include <QByteArray>
#include <QList>
#include <QSet>

#include "lc_dialog.h"
#include "lc_linfile.h"
#include "rs.h"

class LC_LineTypeList;
class QTreeWidgetItem;

namespace Ui {
    class LC_DlgLoadLineTypes;
}

/// Chooses the line types of a file that the drawing does not have yet.
class LC_DlgLoadLineTypes : public LC_Dialog {
    Q_OBJECT
public:
    LC_DlgLoadLineTypes(QWidget* parent, const QString& fileName, const QByteArray& data,
                        const LC_LineTypeList* drawingList, const QSet<QString>& pendingKeys,
                        RS2::Unit unit);
    ~LC_DlgLoadLineTypes() override;
    /// Whether the file contains neither line type records nor issues.
    bool isEmpty() const;
    /// The checked entries in file order.
    std::vector<LC_LineType> chosenEntries() const;
    /// What is wrong with a record, worded to follow its name or line number.
    static QString reasonFor(LC_LinFile::Issue::Kind kind);
private slots:
    void selectAll();
    void clearAll();
    void updateOk();
    void onFileUnitChanged();
private:
    void readFile();
    void fillTree();
    void setAllChecked(const QList<QTreeWidgetItem*>& items, Qt::CheckState state);
    RS2::Unit fileUnit() const;
    Ui::LC_DlgLoadLineTypes* ui;
    QByteArray m_data;
    RS2::Unit m_drawingUnit{RS2::Millimeter};
    LC_LinFile::ReadResult m_result;
    QSet<QString> m_presentKeys;
    // A unit change can temporarily hide a record that the user unchecked.
    QSet<QString> m_uncheckedKeys;
    // Likewise for a known record that the user checked as a replacement.
    QSet<QString> m_replacementKeys;
    QList<QTreeWidgetItem*> m_newItems;
    QList<QTreeWidgetItem*> m_entryItems;
};

#endif
