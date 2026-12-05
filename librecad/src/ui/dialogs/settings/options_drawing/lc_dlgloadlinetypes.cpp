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

#include "lc_dlgloadlinetypes.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFont>
#include <QHeaderView>
#include <QPalette>
#include <QPushButton>
#include <QSet>
#include <QSize>
#include <QTreeWidgetItem>

#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "qg_linetypebox.h"
#include "rs_units.h"
#include "ui_lc_dlgloadlinetypes.h"

namespace {
// A line the reader could not take may be as long as the file; the list shows
// its start.
const qsizetype kMaxIssueText = 60;

QString cappedIssueText(const QString& text) {
    return text.size() > kMaxIssueText
        ? text.left(kMaxIssueText) + QChar(0x2026)
        : text;
}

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

void setEntryPicture(QTreeWidgetItem* item, const LC_LineType& entry, const double pixelsPerUnit,
                     const QSize& iconSize, const qreal devicePixelRatio, const QPalette& palette) {
    item->setIcon(1, QG_LineTypeBox::patternIcon(entry.pattern, pixelsPerUnit, iconSize,
                                                 devicePixelRatio, palette));
}
}

LC_DlgLoadLineTypes::LC_DlgLoadLineTypes(QWidget* parent, const QString& fileName,
                                         const QByteArray& data,
                                         const LC_LineTypeList* drawingList,
                                         const std::vector<LC_LineType>& pendingEntries,
                                         const RS2::Unit unit)
    : LC_Dialog(parent, "LoadLineTypes"), ui(new Ui::LC_DlgLoadLineTypes), m_data(data),
      m_drawingUnit(unit == RS2::None ? RS2::Millimeter : unit) {
    (void) drawingList;
    (void) pendingEntries;
    ui->setupUi(this);
    ui->lblFile->setText(tr("File: %1").arg(QDir::toNativeSeparators(fileName)));
    ui->twLineTypes->setIconSize(QG_LineTypeBox::sampleIconSize());
    ui->twLineTypes->header()->setStretchLastSection(true);
    connect(ui->tbSelectAll, &QPushButton::clicked, this, &LC_DlgLoadLineTypes::selectAll);
    connect(ui->tbClearAll, &QPushButton::clicked, this, &LC_DlgLoadLineTypes::clearAll);
    updateOk();
}

void LC_DlgLoadLineTypes::onFileUnitChanged(const int index) {
    (void) index;
}

LC_DlgLoadLineTypes::~LC_DlgLoadLineTypes() {
    delete ui;
}

std::vector<LC_LineType> LC_DlgLoadLineTypes::chosenEntries() const {
    return {};
}

void LC_DlgLoadLineTypes::selectAll() {
}

void LC_DlgLoadLineTypes::clearAll() {
}

void LC_DlgLoadLineTypes::updateOk() {
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
}

QString LC_DlgLoadLineTypes::reasonFor(const LC_LinFile::Issue::Kind kind) const {
    switch (kind) {
        case LC_LinFile::Issue::Kind::UnknownLine:
            return tr("is not part of a line type");
        case LC_LinFile::Issue::Kind::MissingPattern:
            return tr("has no line of dashes");
        case LC_LinFile::Issue::Kind::OrphanPattern:
            return tr("is a line of dashes without a name");
        case LC_LinFile::Issue::Kind::BadNumber:
            return tr("holds a value that is not a number");
        case LC_LinFile::Issue::Kind::FirstElementNotDash:
            return tr("starts with a gap");
        case LC_LinFile::Issue::Kind::CannotDraw:
            return tr("draws nothing");
        case LC_LinFile::Issue::Kind::TooManyElements:
            return tr("has more dashes and gaps than LibreCAD draws");
        case LC_LinFile::Issue::Kind::ComplexElement:
            return tr("holds text or shapes, which LibreCAD cannot draw");
        case LC_LinFile::Issue::Kind::InvalidName:
            return tr("is not a name a line type can have");
        case LC_LinFile::Issue::Kind::BuiltInName:
            return tr("is the name of a line type LibreCAD has built in");
        case LC_LinFile::Issue::Kind::DuplicateName:
            return tr("repeats a name the file already has");
    }
    return QString();
}
