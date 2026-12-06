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
#include <QLocale>
#include <QPushButton>
#include <QRegularExpression>
#include <QSize>
#include <QStringList>

#include <algorithm>

#include "lc_dlgloadlinetypes.h"
#include "lc_linfile.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "qg_linetypebox.h"
#include "ui_lc_dlglinetypeeditor.h"

namespace {
const QSize kSampleSize(288, 16);

bool containsLineBreak(const QString& text) {
    static const QRegularExpression lineBreak(QStringLiteral("\\R"));
    return lineBreak.match(text).hasMatch();
}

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
        m_originalPatternText = ui->lePattern->text();
        m_originalDescriptionText = ui->leDescription->text();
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
        parts << QString::number(value, 'g', QLocale::FloatingPointShortest);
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

QString LC_DlgLineTypeEditor::newNameError(const QString& name) const {
    switch (LC_LineType::checkName(name)) {
        case LC_LineType::NameCheck::Ok:
            break;
        case LC_LineType::NameCheck::Empty:
            return tr("Enter a name.");
        case LC_LineType::NameCheck::TooLong:
            return tr("A name has at most 255 characters.");
        case LC_LineType::NameCheck::ControlCharacter:
            return tr("A name cannot hold control characters.");
        case LC_LineType::NameCheck::ReservedCharacter:
            return tr("A name cannot hold any of these characters: %1")
                .arg(QStringLiteral("<>/\\\":;?*|,=`"));
    }
    if (LC_LineTypeList::isBuiltInName(name)) {
        return tr("LibreCAD has a built-in line type of that name.");
    }
    const QString key = LC_LineTypeNames::foldName(name);
    if ((m_list != nullptr && m_list->find(name) != nullptr) ||
        std::find(m_pendingKeys.cbegin(), m_pendingKeys.cend(), key) != m_pendingKeys.cend()) {
        return tr("The drawing already has a line type of that name.");
    }
    return {};
}

void LC_DlgLineTypeEditor::updateState() {
    const QString name = ui->leName->text().trimmed();
    const QString descriptionText = ui->leDescription->text();
    const QString patternText = ui->lePattern->text();
    const bool editing = m_editEntry != nullptr;
    const bool keepDescription = editing && descriptionText == m_originalDescriptionText;

    m_pattern.clear();
    QString patternError;
    if (containsLineBreak(patternText)) {
        patternError = tr("Enter the pattern on one line.");
    } else if (editing && patternText == m_originalPatternText) {
        // Existing drawing patterns can use values the LIN format cannot express.
        m_pattern = m_editEntry->pattern;
    } else {
        const QByteArray synthetic = QByteArray("*N\nA,") + patternText.toUtf8();
        const LC_LinFile::ReadResult parsed = LC_LinFile::read(synthetic);
        if (!parsed.issues.empty()) {
            patternError = convertedIssue(parsed.issues.front().kind);
        } else if (!parsed.entries.empty()) {
            m_pattern = parsed.entries.front().pattern;
        } else {
            patternError = convertedIssue(LC_LinFile::Issue::Kind::CannotDraw);
        }
    }

    m_error = editing ? QString() : newNameError(name);
    if (m_error.isEmpty() && !keepDescription) {
        if (descriptionText.contains(QChar::Null)) {
            m_error = tr("A description cannot hold a null character.");
        } else if (containsLineBreak(descriptionText)) {
            m_error = tr("Enter the description on one line.");
        }
    }
    if (m_error.isEmpty()) {
        m_error = patternError;
    }

    m_valid = m_error.isEmpty();
    ui->lblError->setText(m_error);
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(m_valid);

    if (m_valid) {
        m_result = editing ? *m_editEntry : LC_LineType(name);
        m_result.description = keepDescription ? m_editEntry->description : descriptionText.trimmed();
        m_result.pattern = m_pattern;
    }

    if (m_pattern.empty()) {
        ui->lblSample->clear();
    } else {
        const qreal pixelRatio = devicePixelRatioF();
        const QIcon icon = QG_LineTypeBox::patternIcon(
            m_pattern, QG_LineTypeBox::samplePixelsPerUnit(m_unit), kSampleSize,
            pixelRatio, palette());
        ui->lblSample->setPixmap(icon.pixmap(kSampleSize, pixelRatio));
    }
}
