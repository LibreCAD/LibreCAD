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

#ifndef LC_DLGEXPORTLINETYPES_H
#define LC_DLGEXPORTLINETYPES_H

#include <vector>

#include <QList>

#include "lc_dialog.h"
#include "lc_linetype.h"
#include "rs.h"

class QTreeWidgetItem;

namespace Ui {
    class LC_DlgExportLineTypes;
}

/// Chooses the drawing's line types that are written to a file.
class LC_DlgExportLineTypes : public LC_Dialog {
    Q_OBJECT
public:
    LC_DlgExportLineTypes(QWidget* parent, const std::vector<LC_LineType>& entries,
                          RS2::Unit unit);
    ~LC_DlgExportLineTypes() override;
    /// The checked entries in the given order.
    std::vector<LC_LineType> chosenEntries() const;
private slots:
    void selectAll();
    void clearAll();
    void updateOk();
private:
    Ui::LC_DlgExportLineTypes* ui;
    std::vector<LC_LineType> m_entries;
    QList<QTreeWidgetItem*> m_items;
};

#endif
