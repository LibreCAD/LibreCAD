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

#include "lc_linetypestab.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QFont>
#include <QHeaderView>
#include <QPalette>
#include <QSize>
#include <QTreeWidgetItem>

#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "qg_linetypebox.h"
#include "rs.h"
#include "rs_units.h"
#include "ui_lc_linetypestab.h"

namespace {
// About a pixel per millimeter of the sample length below.
const QSize kEntryIconSize(96, 14);
// The Appearance column shows about this much of a line at full size, as other
// CAD programs show a sample, so line types that differ only in size look
// different.
const double kSampleLengthMm = 100.0;

QTreeWidgetItem* addGroupRow(QTreeWidget* tree, const QString& title) {
    auto* item = new QTreeWidgetItem(tree);
    item->setText(0, title);
    item->setFlags(Qt::ItemIsEnabled);
    item->setFirstColumnSpanned(true);
    QFont font = item->font(0);
    font.setBold(true);
    item->setFont(0, font);
    return item;
}

void addEntryRow(QTreeWidgetItem* parent, const LC_LineType& entry, const double pixelsPerUnit,
                 const QSize& iconSize, const qreal devicePixelRatio, const QPalette& palette) {
    auto* item = new QTreeWidgetItem(parent);
    item->setText(0, entry.name);
    item->setIcon(1, QG_LineTypeBox::patternIcon(entry.pattern, pixelsPerUnit, iconSize,
                                                 devicePixelRatio, palette));
    item->setText(2, entry.description);
    // The stored name maps a row back to its table entry.
    item->setData(0, Qt::UserRole, entry.name);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
}
}

LC_LineTypesTab::LC_LineTypesTab(QWidget* parent)
    : QWidget(parent), ui(new Ui::LC_LineTypesTab) {
    ui->setupUi(this);
    ui->twLineTypes->setIconSize(kEntryIconSize);
    ui->twLineTypes->header()->setStretchLastSection(true);
}

LC_LineTypesTab::~LC_LineTypesTab() {
    delete ui;
}

void LC_LineTypesTab::setLineTypeList(const LC_LineTypeList* list, const RS2::Unit unit) {
    (void) list;
    (void) unit;
}
