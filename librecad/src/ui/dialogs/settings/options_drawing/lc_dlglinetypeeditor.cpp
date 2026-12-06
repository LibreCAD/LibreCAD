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

#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSize>
#include <QStringList>
#include <QToolButton>

#include "lc_dlgloadlinetypes.h"
#include "lc_linfile.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "qg_linetypebox.h"
#include "ui_lc_dlglinetypeeditor.h"

namespace {
const QSize kSampleSize(288, 16);

QString upperFirst(const QString& text) {
    if (text.isEmpty()) {
        return text;
    }
    QString result = text;
    result[0] = result[0].toUpper();
    return result;
}
}

LC_DlgLineTypeEditor::LC_DlgLineTypeEditor(QWidget* parent, const LC_LineTypeList* list,
                                           const std::vector<LC_LineType>& pending,
                                           const RS2::Unit unit, const LC_LineType* entryToEdit)
    : LC_Dialog(parent, "LineTypeEditor"), ui(new Ui::LC_DlgLineTypeEditor), m_list(list),
      m_unit(unit), m_editEntry(entryToEdit), m_result(QString()) {
    ui->setupUi(this);
    setWindowTitle(entryToEdit != nullptr ? tr("Edit Line Type") : tr("New Line Type"));
    ui->leName->setMaxLength(255);
    // Renaming comes later; the field is disabled, as the layer dialog does
    // for a name that cannot change.
    ui->leName->setEnabled(entryToEdit == nullptr);
    for (const LC_LineType& entry : pending) {
        m_pendingKeys.push_back(entry.key());
    }
    if (entryToEdit != nullptr) {
        ui->leName->setText(entryToEdit->name);
        ui->leDescription->setText(entryToEdit->description);
        setPatternText(entryToEdit->pattern);
    }
    connect(ui->leName, &QLineEdit::textChanged, this, &LC_DlgLineTypeEditor::updateState);
    connect(ui->leDescription, &QLineEdit::textChanged, this, &LC_DlgLineTypeEditor::updateState);
    connect(ui->lePattern, &QLineEdit::textChanged, this, &LC_DlgLineTypeEditor::updateState);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &LC_DlgLineTypeEditor::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &LC_DlgLineTypeEditor::reject);
    updateState();
}

LC_DlgLineTypeEditor::~LC_DlgLineTypeEditor() {
    delete ui;
}

void LC_DlgLineTypeEditor::setPatternText(const std::vector<double>& pattern) {
    QStringList parts;
    for (const double value : pattern) {
        parts << QString::number(value, 'g', 10);
    }
    ui->lePattern->setText(parts.join(QStringLiteral(", ")));
}

LC_LineType LC_DlgLineTypeEditor::result() const {
    return m_result;
}

bool LC_DlgLineTypeEditor::isValid() const {
    return m_valid;
}

QString LC_DlgLineTypeEditor::errorText() const {
    return m_error;
}

QString LC_DlgLineTypeEditor::convertedIssue(const LC_LinFile::Issue::Kind kind) const {
    return upperFirst(LC_DlgLoadLineTypes::reasonFor(kind));
}

void LC_DlgLineTypeEditor::updateState() {
    const QString name = ui->leName->text().trimmed();
    const QString description = ui->leDescription->text().trimmed();
    const QByteArray synthetic = QByteArray("*N\nA,") + ui->lePattern->text().toUtf8();
    const LC_LinFile::ReadResult parsed = LC_LinFile::read(synthetic);

    m_pattern.clear();
    m_error.clear();
    QString patternError;
    if (!parsed.issues.empty()) {
        patternError = convertedIssue(parsed.issues.front().kind);
    } else if (!parsed.entries.empty()) {
        m_pattern = parsed.entries.front().pattern;
    } else {
        patternError = convertedIssue(LC_LinFile::Issue::Kind::CannotDraw);
    }

    // The fields are checked in the order they are filled in: the name first.
    switch (LC_LineType::checkName(name)) {
        case LC_LineType::NameCheck::Ok:
            break;
        case LC_LineType::NameCheck::Empty:
            m_error = tr("Enter a name.");
            break;
        case LC_LineType::NameCheck::TooLong:
            m_error = tr("A name has at most 255 characters.");
            break;
        case LC_LineType::NameCheck::ControlCharacter:
            m_error = tr("A name cannot hold control characters.");
            break;
        case LC_LineType::NameCheck::ReservedCharacter:
            m_error = tr("A name cannot hold any of these characters: %1")
                          .arg(QStringLiteral("<>/\\\":;?*|,=`"));
            break;
    }
    if (m_error.isEmpty() && LC_LineTypeList::isBuiltInName(name)) {
        m_error = tr("LibreCAD has a built-in line type of that name.");
    }
    if (m_error.isEmpty() && m_editEntry == nullptr) {
        const QString key = LC_LineTypeNames::foldName(name);
        bool present = m_list != nullptr && m_list->find(name) != nullptr;
        for (const QString& pendingKey : m_pendingKeys) {
            if (pendingKey == key) {
                present = true;
                break;
            }
        }
        if (present) {
            m_error = tr("The drawing already has a line type of that name.");
        }
    }
    if (m_error.isEmpty()) {
        m_error = patternError;
    }

    m_valid = m_error.isEmpty();
    ui->lblError->setText(m_error);
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(m_valid);

    if (m_valid) {
        if (m_editEntry != nullptr) {
            m_result = *m_editEntry;
            m_result.description = description;
            m_result.pattern = m_pattern;
        } else {
            m_result = LC_LineType(name);
            m_result.description = description;
            m_result.pattern = m_pattern;
            m_result.origin = LC_LineType::Origin::Imported;
            m_result.hasImportedRecord = false;
        }
    }

    if (m_pattern.empty()) {
        ui->lblSample->clear();
    } else {
        const QIcon icon = QG_LineTypeBox::patternIcon(
            m_pattern, QG_LineTypeBox::samplePixelsPerUnit(m_unit), kSampleSize,
            devicePixelRatioF(), palette());
        ui->lblSample->setPixmap(icon.pixmap(kSampleSize));
    }
}
