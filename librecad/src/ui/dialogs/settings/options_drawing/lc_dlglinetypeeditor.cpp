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

#include "lc_dlglinetypeeditor.h"

#include "ui_lc_dlglinetypeeditor.h"

LC_DlgLineTypeEditor::LC_DlgLineTypeEditor(QWidget* parent, const LC_LineTypeList* list,
                                           const std::vector<LC_LineType>& pending,
                                           const RS2::Unit unit, const LC_LineType* entryToEdit)
    : LC_Dialog(parent, "LineTypeEditor"), ui(new Ui::LC_DlgLineTypeEditor), m_list(list),
      m_unit(unit), m_editEntry(entryToEdit), m_result(QString()) {
    (void) pending;
    ui->setupUi(this);
    setWindowTitle(entryToEdit != nullptr ? tr("Edit Line Type") : tr("New Line Type"));
}

LC_DlgLineTypeEditor::~LC_DlgLineTypeEditor() {
    delete ui;
}

LC_LineType LC_DlgLineTypeEditor::result() const {
    return m_result;
}

bool LC_DlgLineTypeEditor::isValid() const {
    return false;
}

QString LC_DlgLineTypeEditor::errorText() const {
    return QString();
}

void LC_DlgLineTypeEditor::updateState() {
}

QString LC_DlgLineTypeEditor::validate() const {
    return QString();
}

QString LC_DlgLineTypeEditor::convertedIssue(const LC_LinFile::Issue::Kind kind) const {
    (void) kind;
    return QString();
}

void LC_DlgLineTypeEditor::setPatternText(const std::vector<double>& pattern) {
    (void) pattern;
}
