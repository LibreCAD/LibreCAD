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

#include "lc_dlgexportlinetypes.h"

#include <QDialogButtonBox>
#include <QPushButton>

#include "ui_lc_dlgexportlinetypes.h"

LC_DlgExportLineTypes::LC_DlgExportLineTypes(QWidget* parent,
                                             const std::vector<LC_LineType>& entries,
                                             const RS2::Unit unit)
    : LC_Dialog(parent, "ExportLineTypes"), ui(new Ui::LC_DlgExportLineTypes),
      m_entries(entries) {
    (void) unit;
    ui->setupUi(this);
    connect(ui->tbSelectAll, &QPushButton::clicked, this, &LC_DlgExportLineTypes::selectAll);
    connect(ui->tbClearAll, &QPushButton::clicked, this, &LC_DlgExportLineTypes::clearAll);
    updateOk();
}

LC_DlgExportLineTypes::~LC_DlgExportLineTypes() {
    delete ui;
}

std::vector<LC_LineType> LC_DlgExportLineTypes::chosenEntries() const {
    return {};
}

void LC_DlgExportLineTypes::selectAll() {
}

void LC_DlgExportLineTypes::clearAll() {
}

void LC_DlgExportLineTypes::updateOk() {
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
}
