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
    ui->setupUi(this);
    ui->lblFile->setText(tr("File: %1").arg(QDir::toNativeSeparators(fileName)));
    ui->twLineTypes->setIconSize(QG_LineTypeBox::sampleIconSize());
    ui->twLineTypes->header()->setStretchLastSection(true);

    ui->cbFileUnit->addItem(RS_Units::unitToString(RS2::Millimeter),
                            static_cast<int>(RS2::Millimeter));
    ui->cbFileUnit->addItem(RS_Units::unitToString(RS2::Inch), static_cast<int>(RS2::Inch));
    // A file most likely matches the drawing: inches for an inch drawing,
    // millimeters otherwise.
    ui->cbFileUnit->setCurrentIndex(m_drawingUnit == RS2::Inch ? 1 : 0);

    if (drawingList != nullptr) {
        for (unsigned i = 0; i < drawingList->count(); ++i) {
            const LC_LineType* entry = drawingList->at(i);
            if (entry != nullptr) {
                m_presentKeys.insert(entry->key());
            }
        }
    }
    for (const LC_LineType& entry : pendingEntries) {
        m_presentKeys.insert(entry.key());
    }

    readFile();
    fillTree({});

    connect(ui->cbFileUnit, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &LC_DlgLoadLineTypes::onFileUnitChanged);
    connect(ui->tbSelectAll, &QPushButton::clicked, this, &LC_DlgLoadLineTypes::selectAll);
    connect(ui->tbClearAll, &QPushButton::clicked, this, &LC_DlgLoadLineTypes::clearAll);
    connect(ui->twLineTypes, &QTreeWidget::itemChanged, this, &LC_DlgLoadLineTypes::updateOk);
    updateOk();
}

RS2::Unit LC_DlgLoadLineTypes::fileUnit() const {
    return static_cast<RS2::Unit>(ui->cbFileUnit->currentData().toInt());
}

// The file is read again rather than its values scaled, so the reader's checks
// see the converted values and report one the conversion pushes out of range.
void LC_DlgLoadLineTypes::readFile() {
    const double factor = RS_Units::convert(1.0, fileUnit(), m_drawingUnit);
    m_result = LC_LinFile::read(m_data, factor);
}

void LC_DlgLoadLineTypes::onFileUnitChanged(const int index) {
    (void) index;
    QHash<QString, bool> checkStates;
    for (const QTreeWidgetItem* item : m_newItems) {
        checkStates.insert(LC_LineTypeNames::foldName(item->text(0).trimmed()),
                           item->checkState(0) == Qt::Checked);
    }
    readFile();
    fillTree(checkStates);
    updateOk();
}

void LC_DlgLoadLineTypes::fillTree(const QHash<QString, bool>& checkStates) {
    ui->twLineTypes->clear();
    m_newItems.clear();

    const QSize iconSize = ui->twLineTypes->iconSize();
    const double pixelsPerUnit = QG_LineTypeBox::samplePixelsPerUnit(m_drawingUnit);
    const qreal devicePixelRatio = devicePixelRatioF();
    const QPalette& currentPalette = palette();

    bool hasNew = false;
    bool hasKnown = false;
    for (const LC_LineType& entry : m_result.entries) {
        if (m_presentKeys.contains(entry.key())) {
            hasKnown = true;
        } else {
            hasNew = true;
        }
    }
    QTreeWidgetItem* newGroup = hasNew ? addGroupRow(ui->twLineTypes, tr("New")) : nullptr;
    QTreeWidgetItem* knownGroup =
        hasKnown ? addGroupRow(ui->twLineTypes, tr("Already in this drawing")) : nullptr;
    for (std::size_t i = 0; i < m_result.entries.size(); ++i) {
        const LC_LineType& entry = m_result.entries[i];
        if (m_presentKeys.contains(entry.key())) {
            auto* item = new QTreeWidgetItem(knownGroup);
            item->setText(0, entry.name);
            setEntryPicture(item, entry, pixelsPerUnit, iconSize, devicePixelRatio, currentPalette);
            item->setText(2, entry.description);
            // Qt derives the disabled look from the Normal pixmap, as it greys
            // the row's text; the icon's own Disabled picture is not grey.
            const QIcon colored = item->icon(1);
            item->setIcon(1, QIcon(colored.pixmap(iconSize, devicePixelRatio)));
            item->setFlags(Qt::NoItemFlags);
            item->setToolTip(0, tr("The drawing keeps its own definition of this line type."));
            continue;
        }
        auto* item = new QTreeWidgetItem(newGroup);
        item->setText(0, entry.name);
        setEntryPicture(item, entry, pixelsPerUnit, iconSize, devicePixelRatio, currentPalette);
        item->setText(2, entry.description);
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(0, checkStates.value(entry.key(), true) ? Qt::Checked : Qt::Unchecked);
        m_newItems.append(item);
    }

    QTreeWidgetItem* issueGroup = nullptr;
    for (const LC_LinFile::Issue& issue : m_result.issues) {
        if (issueGroup == nullptr) {
            issueGroup = addGroupRow(ui->twLineTypes, tr("Cannot be loaded"));
        }
        auto* item = new QTreeWidgetItem(issueGroup);
        const QString text = cappedIssueText(issue.text);
        item->setText(0, issue.name.isEmpty() ? tr("Line %1").arg(issue.line)
                                              : cappedIssueText(issue.name));
        QString reasonText = reasonFor(issue.kind);
        if (!text.isEmpty() &&
            (issue.kind == LC_LinFile::Issue::Kind::BadNumber ||
             issue.kind == LC_LinFile::Issue::Kind::UnknownLine ||
             issue.kind == LC_LinFile::Issue::Kind::OrphanPattern)) {
            reasonText += QStringLiteral(": ") + text;
        }
        if (!issue.name.isEmpty()) {
            reasonText = tr("%1 (line %2)").arg(reasonText).arg(issue.line);
        }
        item->setText(2, reasonText);
        if (issue.kind == LC_LinFile::Issue::Kind::UnknownLine ||
            issue.kind == LC_LinFile::Issue::Kind::OrphanPattern) {
            item->setToolTip(2, text);
        }
        item->setFlags(Qt::NoItemFlags);
    }

    ui->twLineTypes->expandAll();
    ui->twLineTypes->resizeColumnToContents(0);
    ui->twLineTypes->resizeColumnToContents(1);
}

LC_DlgLoadLineTypes::~LC_DlgLoadLineTypes() {
    delete ui;
}

std::vector<LC_LineType> LC_DlgLoadLineTypes::chosenEntries() const {
    std::vector<LC_LineType> entries;
    for (const QTreeWidgetItem* item : m_newItems) {
        if (item->checkState(0) != Qt::Checked) {
            continue;
        }
        const int index = item->data(0, Qt::UserRole).toInt();
        LC_LineType entry = m_result.entries.at(static_cast<std::size_t>(index));
        entry.origin = LC_LineType::Origin::Imported;
        entry.hasImportedRecord = false;
        entries.push_back(entry);
    }
    return entries;
}

void LC_DlgLoadLineTypes::selectAll() {
    for (QTreeWidgetItem* item : m_newItems) {
        item->setCheckState(0, Qt::Checked);
    }
    updateOk();
}

void LC_DlgLoadLineTypes::clearAll() {
    for (QTreeWidgetItem* item : m_newItems) {
        item->setCheckState(0, Qt::Unchecked);
    }
    updateOk();
}

void LC_DlgLoadLineTypes::updateOk() {
    int checked = 0;
    for (const QTreeWidgetItem* item : m_newItems) {
        if (item->checkState(0) == Qt::Checked) {
            ++checked;
        }
    }
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(checked > 0);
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
