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
#include <QHeaderView>
#include <QPalette>
#include <QPushButton>
#include <QSize>
#include <QTreeWidgetItem>

#include "qg_linetypebox.h"
#include "ui_lc_dlgexportlinetypes.h"

LC_DlgExportLineTypes::LC_DlgExportLineTypes(QWidget* parent,
                                             const std::vector<LC_LineType>& entries,
                                             const RS2::Unit unit)
    : LC_Dialog(parent, "ExportLineTypes"), ui(new Ui::LC_DlgExportLineTypes),
      m_entries(entries) {
    ui->setupUi(this);
    ui->twLineTypes->setIconSize(QG_LineTypeBox::sampleIconSize());
    ui->twLineTypes->header()->setStretchLastSection(true);

    const QSize iconSize = ui->twLineTypes->iconSize();
    const double pixelsPerUnit = QG_LineTypeBox::samplePixelsPerUnit(unit);
    const qreal devicePixelRatio = devicePixelRatioF();
    const QPalette& currentPalette = palette();
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const LC_LineType& entry = m_entries[i];
        auto* item = new QTreeWidgetItem(ui->twLineTypes);
        item->setText(0, entry.name);
        item->setIcon(1, QG_LineTypeBox::patternIcon(entry.pattern, pixelsPerUnit, iconSize,
                                                      devicePixelRatio, currentPalette));
        item->setText(2, entry.description);
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(0, Qt::Checked);
        m_items.append(item);
    }
    ui->twLineTypes->resizeColumnToContents(0);
    ui->twLineTypes->resizeColumnToContents(1);

    connect(ui->tbSelectAll, &QPushButton::clicked, this, &LC_DlgExportLineTypes::selectAll);
    connect(ui->tbClearAll, &QPushButton::clicked, this, &LC_DlgExportLineTypes::clearAll);
    connect(ui->twLineTypes, &QTreeWidget::itemChanged, this, &LC_DlgExportLineTypes::updateOk);
    updateOk();
}

LC_DlgExportLineTypes::~LC_DlgExportLineTypes() {
    delete ui;
}

std::vector<LC_LineType> LC_DlgExportLineTypes::chosenEntries() const {
    std::vector<LC_LineType> entries;
    for (const QTreeWidgetItem* item : m_items) {
        if (item->checkState(0) != Qt::Checked) {
            continue;
        }
        const int index = item->data(0, Qt::UserRole).toInt();
        entries.push_back(m_entries.at(static_cast<std::size_t>(index)));
    }
    return entries;
}

void LC_DlgExportLineTypes::selectAll() {
    for (QTreeWidgetItem* item : m_items) {
        item->setCheckState(0, Qt::Checked);
    }
    updateOk();
}

void LC_DlgExportLineTypes::clearAll() {
    for (QTreeWidgetItem* item : m_items) {
        item->setCheckState(0, Qt::Unchecked);
    }
    updateOk();
}

void LC_DlgExportLineTypes::updateOk() {
    int checked = 0;
    for (const QTreeWidgetItem* item : m_items) {
        if (item->checkState(0) == Qt::Checked) {
            ++checked;
        }
    }
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(checked > 0);
}
