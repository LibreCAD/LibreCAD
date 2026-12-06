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

#ifndef LC_DLGLINETYPEEDITOR_H
#define LC_DLGLINETYPEEDITOR_H

#include <vector>

#include <QString>

#include "lc_dialog.h"
#include "lc_linfile.h"
#include "lc_linetype.h"
#include "rs.h"

class LC_LineTypeList;

namespace Ui {
    class LC_DlgLineTypeEditor;
}

/// Creates a line type or edits the definition of one the drawing defines.
class LC_DlgLineTypeEditor : public LC_Dialog {
    Q_OBJECT
public:
    LC_DlgLineTypeEditor(QWidget* parent, const LC_LineTypeList* list,
                         const std::vector<LC_LineType>& pending, RS2::Unit unit,
                         const LC_LineType* entryToEdit = nullptr);
    ~LC_DlgLineTypeEditor() override;
    LC_LineType result() const;
    bool isValid() const;
    QString errorText() const;
private slots:
    void updateState();
private:
    QString newNameError(const QString& name) const;
    QString convertedIssue(const LC_LinFile::Issue::Kind kind) const;
    void setPatternText(const std::vector<double>& pattern);
    Ui::LC_DlgLineTypeEditor* ui;
    const LC_LineTypeList* m_list{nullptr};
    std::vector<QString> m_pendingKeys;
    RS2::Unit m_unit{RS2::None};
    const LC_LineType* m_editEntry{nullptr};
    QString m_originalPatternText;
    QString m_originalDescriptionText;
    std::vector<double> m_pattern;
    LC_LineType m_result;
    bool m_valid{false};
    QString m_error;
};

#endif
