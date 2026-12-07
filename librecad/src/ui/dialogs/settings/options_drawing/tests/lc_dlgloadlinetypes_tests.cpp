/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD.org
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License
** as published by the Free Software Foundation; either version 2
** of the License, or (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
**********************************************************************/

// The load chooser lists the new line types of a file, the ones the drawing
// already has and the records the reader refused, and returns only the checked
// new ones.

#include <cmath>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "lc_actiontestsupport.h"
#include "lc_dlgloadlinetypes.h"
#include "lc_filenameselectionservice.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "rs.h"
#include "rs_graphic.h"
#include "rs_settings.h"

namespace {

void addLineType(RS_Graphic& graphic, const QString& name, const std::vector<double>& pattern,
                 const QString& description = QString()) {
    auto* entry = new LC_LineType(name);
    entry->pattern = pattern;
    entry->description = description;
    entry->origin = LC_LineType::Origin::Imported;
    graphic.addLineType(entry);
}

void checkPattern(const std::vector<double>& actual, const std::vector<double>& expected) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CHECK(std::abs(actual[i] - expected[i]) < 1e-9);
    }
}

LC_LinFile::Issue resultIssue(const LC_LinFile::Issue::Kind kind, const int line,
                              const QString& name, const QString& text = QString()) {
    LC_LinFile::Issue issue;
    issue.kind = kind;
    issue.line = line;
    issue.name = name;
    issue.text = text;
    return issue;
}

QTreeWidget* lineTypesTree(QWidget& dialog) {
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    return tree;
}

QTreeWidgetItem* childByText(QTreeWidgetItem* parent, const QString& text) {
    for (int i = 0; i < parent->childCount(); ++i) {
        QTreeWidgetItem* child = parent->child(i);
        if (child->text(0) == text) {
            return child;
        }
    }
    return nullptr;
}

QTreeWidgetItem* groupByText(QTreeWidget* tree, const QString& text) {
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* item = tree->topLevelItem(i);
        if (item->text(0) == text) {
            return item;
        }
    }
    return nullptr;
}

QPushButton* button(QWidget& dialog, const char* name) {
    auto* result = dialog.findChild<QPushButton*>(QString::fromLatin1(name));
    REQUIRE(result != nullptr);
    return result;
}

QDialogButtonBox* buttonBox(QWidget& dialog) {
    auto* result = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
    REQUIRE(result != nullptr);
    return result;
}

QByteArray sampleData() {
    return QByteArray("*VENDOR_TAB,Tab marks\n"
                      "A,10,-5\n"
                      "*VENDOR_DOT\n"
                      "A,0,-5\n"
                      "*VENDOR_DASHDOT\n"
                      "A,20,-5,0,-5\n"
                      "*VENDOR_CPLX,complex\n"
                      "A,[SHAPE]\n"
                      "*DASHED,custom\n"
                      "A,1,-1\n");
}

QByteArray singleTabData() {
    return QByteArray("*VENDOR_TAB,Tab marks\nA,10,-5\n");
}

} // namespace

TEST_CASE("The file picker preserves the selected line type file's extension",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("vendor.LIN"));
    {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(singleTabData()) == singleTabData().size());
    }

    QWidget parent;
    QTimer::singleShot(0, &parent, [&] {
        auto* fileDialog = parent.findChild<QFileDialog*>();
        if (fileDialog != nullptr) {
            fileDialog->selectFile(path);
            static_cast<QDialog*>(fileDialog)->accept();
            if (fileDialog->isVisible()) {
                fileDialog->reject();
            }
        }
    });
    const bool useQtDialog = LC_GET_ONE_BOOL("Defaults", "UseQtFileOpenDialog");
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", true);
    QString selected;
    const bool accepted = LC_FileNameSelectionService::doObtainFileName(
        &parent, selected, true, QStringLiteral("lin"), QStringLiteral("line_types"),
        QStringLiteral("Load Line Types"), QString(), QStringLiteral("Line type file (*.%1)"));
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", useQtDialog);

    REQUIRE(accepted);
    CHECK(QFileInfo(selected).fileName() == QStringLiteral("vendor.LIN"));
    CHECK(QFileInfo(selected).canonicalFilePath() == QFileInfo(path).canonicalFilePath());
}

TEST_CASE("The save picker returns the path chosen by the dialog",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const bool useQtDialog = LC_GET_ONE_BOOL("Defaults", "UseQtFileOpenDialog");
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", true);

    for (const auto& names : {std::pair{QStringLiteral("vendor.LIN"), QStringLiteral("vendor.LIN")},
                              std::pair{QStringLiteral("vendor.txt"), QStringLiteral("vendor.txt")},
                              std::pair{QStringLiteral("vendor"), QStringLiteral("vendor.lin")}}) {
        QWidget parent;
        const QString path = directory.filePath(names.first);
        QTimer::singleShot(0, &parent, [&] {
            auto* fileDialog = parent.findChild<QFileDialog*>();
            if (fileDialog != nullptr) {
                fileDialog->selectFile(path);
                static_cast<QDialog*>(fileDialog)->accept();
                if (fileDialog->isVisible()) {
                    fileDialog->reject();
                }
            }
        });
        QString selected;
        const bool accepted = LC_FileNameSelectionService::doObtainFileName(
            &parent, selected, false, QStringLiteral("lin"), QStringLiteral("line_types"),
            QString(), QStringLiteral("Export Line Types"), QStringLiteral("Line type file (*.%1)"));
        CHECK(accepted);
        CHECK(selected == directory.filePath(names.second));
    }
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", useQtDialog);
}

TEST_CASE("The load chooser displays file paths and diagnostics as literal text",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    const QString fileName = QStringLiteral("<b>vendor.lin");
    const QByteArray data("<b>vendor</b>\n*VENDOR_BAD\nA,%2,-1\n");
    LC_DlgLoadLineTypes dialog(nullptr, fileName, data, nullptr, {}, RS2::Millimeter);
    auto* label = dialog.findChild<QLabel*>(QStringLiteral("lblFile"));
    REQUIRE(label != nullptr);
    CHECK(label->textFormat() == Qt::PlainText);
    CHECK(label->text().contains(fileName));

    auto* issues = groupByText(lineTypesTree(dialog), QStringLiteral("Cannot be loaded"));
    REQUIRE(issues != nullptr);
    REQUIRE(issues->childCount() == 2);
    QTextDocument tooltip;
    tooltip.setHtml(issues->child(0)->toolTip(2));
    CHECK(tooltip.toPlainText() == QStringLiteral("<b>vendor</b>"));
    CHECK(issues->child(1)->text(2).endsWith(QStringLiteral("%2 (line 3)")));
}

TEST_CASE("The load chooser separates new, known and refused records",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});

    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), sampleData(),
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QTreeWidget* tree = lineTypesTree(dialog);
    REQUIRE(tree->topLevelItemCount() == 3);

    QTreeWidgetItem* newGroup = groupByText(tree, QStringLiteral("New"));
    QTreeWidgetItem* knownGroup = groupByText(tree, QStringLiteral("Already in this drawing"));
    QTreeWidgetItem* issueGroup = groupByText(tree, QStringLiteral("Cannot be loaded"));
    REQUIRE(newGroup != nullptr);
    REQUIRE(knownGroup != nullptr);
    REQUIRE(issueGroup != nullptr);

    REQUIRE(newGroup->childCount() == 2);
    CHECK(newGroup->child(0)->text(0) == QStringLiteral("VENDOR_TAB"));
    CHECK(newGroup->child(0)->checkState(0) == Qt::Checked);
    CHECK(newGroup->child(0)->text(2) == QStringLiteral("Tab marks"));
    CHECK(newGroup->child(1)->text(0) == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(newGroup->child(1)->checkState(0) == Qt::Checked);

    REQUIRE(knownGroup->childCount() == 1);
    QTreeWidgetItem* knownItem = knownGroup->child(0);
    CHECK(knownItem->text(0) == QStringLiteral("VENDOR_DOT"));
    CHECK((knownItem->flags() & Qt::ItemIsEnabled) != 0);
    CHECK((knownItem->flags() & Qt::ItemIsUserCheckable) != 0);
    CHECK(knownItem->checkState(0) == Qt::Unchecked);
    CHECK(knownItem->toolTip(0) ==
          QStringLiteral("Checked, the file's definition replaces the drawing's."));

    REQUIRE(issueGroup->childCount() == 2);
    CHECK(issueGroup->child(0)->text(0) == QStringLiteral("VENDOR_CPLX"));
    CHECK(issueGroup->child(0)->text(2) ==
          QStringLiteral("holds text or shapes, which LibreCAD cannot draw (line 8)"));
    CHECK(issueGroup->child(1)->text(0) == QStringLiteral("DASHED"));
    CHECK(issueGroup->child(1)->text(2) ==
          QStringLiteral("is the name of a line type LibreCAD has built in (line 9)"));

    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 2);
    CHECK(chosen.at(0).name == QStringLiteral("VENDOR_TAB"));
    CHECK(chosen.at(0).pattern == std::vector<double>{10.0, -5.0});
    CHECK(chosen.at(0).description == QStringLiteral("Tab marks"));
    CHECK(chosen.at(0).origin == LC_LineType::Origin::Imported);
    CHECK_FALSE(chosen.at(0).hasImportedRecord);
    CHECK(chosen.at(1).name == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(chosen.at(1).pattern == std::vector<double>{20.0, -5.0, 0.0, -5.0});
    CHECK(chosen.at(1).origin == LC_LineType::Origin::Imported);
    CHECK_FALSE(chosen.at(1).hasImportedRecord);
}

TEST_CASE("The load chooser checks and clears the new records",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});

    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), sampleData(),
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QDialogButtonBox* buttons = buttonBox(dialog);

    button(dialog, "tbClearAll")->click();
    CHECK(dialog.chosenEntries().empty());
    CHECK_FALSE(buttons->button(QDialogButtonBox::Ok)->isEnabled());

    button(dialog, "tbSelectAll")->click();
    CHECK(dialog.chosenEntries().size() == 2);
    CHECK(buttons->button(QDialogButtonBox::Ok)->isEnabled());

    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    newGroup->child(0)->setCheckState(0, Qt::Unchecked);
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 1);
    CHECK(chosen.front().name == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(buttons->button(QDialogButtonBox::Ok)->isEnabled());
}

TEST_CASE("A pending entry counts as already in the drawing",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();

    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), {QStringLiteral("VENDOR_TAB")},
                               RS2::Millimeter);
    QTreeWidget* tree = lineTypesTree(dialog);
    REQUIRE(tree->topLevelItemCount() == 1);
    CHECK(tree->topLevelItem(0)->text(0) == QStringLiteral("Already in this drawing"));
    CHECK(groupByText(tree, QStringLiteral("New")) == nullptr);
    CHECK(groupByText(tree, QStringLiteral("Cannot be loaded")) == nullptr);
    CHECK(dialog.chosenEntries().empty());
    CHECK_FALSE(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());
}

TEST_CASE("The load chooser shows the start of a long line it cannot load",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();

    const QByteArray data = QByteArray("; one\n; two\n") + QByteArray(5000, 'x') + '\n';
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), data,
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QTreeWidgetItem* issues = groupByText(lineTypesTree(dialog), QStringLiteral("Cannot be loaded"));
    REQUIRE(issues != nullptr);
    REQUIRE(issues->childCount() == 1);
    const QString text = issues->child(0)->text(2);
    const QString shown = QString(60, QLatin1Char('x')) + QChar(0x2026);
    CHECK(issues->child(0)->text(0) == QStringLiteral("Line 3"));
    CHECK(text.size() < 200);
    CHECK(text.startsWith(QStringLiteral("is not part of a line type: ") + shown));
    QTextDocument tooltip;
    tooltip.setHtml(issues->child(0)->toolTip(2));
    CHECK(tooltip.toPlainText() == shown);
}


TEST_CASE("The chooser reads a millimeter file in the drawing's millimeter unit",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    REQUIRE(combo->count() == 2);
    CHECK(combo->currentData().toInt() == static_cast<int>(RS2::Millimeter));
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 1);
    checkPattern(chosen.front().pattern, {10.0, -5.0});

    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    const QImage millimeterPicture =
        newGroup->child(0)->icon(1).pixmap(tree->iconSize()).toImage();

    combo->setCurrentIndex(1);
    const std::vector<LC_LineType> inches = dialog.chosenEntries();
    REQUIRE(inches.size() == 1);
    checkPattern(inches.front().pattern, {254.0, -127.0});
    newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    const QImage inchPicture =
        newGroup->child(0)->icon(1).pixmap(tree->iconSize()).toImage();
    CHECK(millimeterPicture != inchPicture);
}

TEST_CASE("The chooser defaults to inches for an inch drawing",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Inch);
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), {}, RS2::Inch);
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    CHECK(combo->currentData().toInt() == static_cast<int>(RS2::Inch));
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 1);
    checkPattern(chosen.front().pattern, {10.0, -5.0});
}

TEST_CASE("The chooser defaults to inches for a drawing in feet",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               nullptr, {}, RS2::Foot);
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    CHECK(combo->currentData().toInt() == static_cast<int>(RS2::Inch));
    const auto chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 1);
    checkPattern(chosen.front().pattern, {10.0 / 12.0, -5.0 / 12.0});
}

TEST_CASE("The chooser converts millimeter values into a meter drawing",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Meter);
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), {}, RS2::Meter);
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    CHECK(combo->currentData().toInt() == static_cast<int>(RS2::Millimeter));
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 1);
    checkPattern(chosen.front().pattern, {0.01, -0.005});
}

TEST_CASE("A unit change keeps a row the user unchecked",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    newGroup->child(0)->setCheckState(0, Qt::Unchecked);
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    combo->setCurrentIndex(1);
    newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    REQUIRE(newGroup->childCount() == 1);
    CHECK(newGroup->child(0)->checkState(0) == Qt::Unchecked);
    CHECK(dialog.chosenEntries().empty());
}

TEST_CASE("An inch reading moves an out-of-range value to BadNumber",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    const QByteArray data("*VENDOR_BIG,big\nA,1e307,-5\n");
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), data,
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    CHECK(dialog.chosenEntries().size() == 1);
    newGroup->child(0)->setCheckState(0, Qt::Unchecked);

    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    combo->setCurrentIndex(1);
    CHECK(groupByText(tree, QStringLiteral("New")) == nullptr);
    QTreeWidgetItem* issues = groupByText(tree, QStringLiteral("Cannot be loaded"));
    REQUIRE(issues != nullptr);
    REQUIRE(issues->childCount() == 1);
    CHECK(issues->child(0)->text(0) == QStringLiteral("VENDOR_BIG"));
    CHECK(issues->child(0)->text(2).contains(QStringLiteral("out-of-range number")));
    CHECK(dialog.chosenEntries().empty());

    combo->setCurrentIndex(0);
    newGroup = groupByText(tree, QStringLiteral("New"));
    REQUIRE(newGroup != nullptr);
    CHECK(newGroup->child(0)->checkState(0) == Qt::Unchecked);
    CHECK_FALSE(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());
}


TEST_CASE("A known row can be checked as a replacement",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});

    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), sampleData(),
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* knownGroup = groupByText(tree, QStringLiteral("Already in this drawing"));
    REQUIRE(knownGroup != nullptr);
    REQUIRE(knownGroup->childCount() == 1);
    QTreeWidgetItem* knownItem = knownGroup->child(0);
    CHECK(knownItem->checkState(0) == Qt::Unchecked);

    button(dialog, "tbSelectAll")->click();
    CHECK(knownItem->checkState(0) == Qt::Unchecked);

    knownItem->setCheckState(0, Qt::Checked);
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    REQUIRE(chosen.size() == 3);
    CHECK(chosen.at(0).name == QStringLiteral("VENDOR_TAB"));
    CHECK(chosen.at(1).name == QStringLiteral("VENDOR_DOT"));
    CHECK(chosen.at(2).name == QStringLiteral("VENDOR_DASHDOT"));

    button(dialog, "tbClearAll")->click();
    CHECK(knownItem->checkState(0) == Qt::Unchecked);
    CHECK(dialog.chosenEntries().empty());
    CHECK_FALSE(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());

    knownItem->setCheckState(0, Qt::Checked);
    const std::vector<LC_LineType> replacement = dialog.chosenEntries();
    REQUIRE(replacement.size() == 1);
    CHECK(replacement.front().name == QStringLiteral("VENDOR_DOT"));
    CHECK(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());
}

TEST_CASE("Clear All clears a replacement hidden by the file unit",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_BIG"), {1.0, -5.0});
    const QByteArray data("*VENDOR_BIG,big\nA,1e307,-5\n");
    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), data,
                               &graphic.getLineTypeList(), {}, RS2::Millimeter);
    auto* tree = lineTypesTree(dialog);
    const auto knownGroup = [tree] {
        return groupByText(tree, QStringLiteral("Already in this drawing"));
    };
    REQUIRE(knownGroup() != nullptr);
    knownGroup()->child(0)->setCheckState(0, Qt::Checked);
    REQUIRE(dialog.chosenEntries().size() == 1);

    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    combo->setCurrentIndex(1);
    REQUIRE(knownGroup() == nullptr);
    button(dialog, "tbClearAll")->click();
    combo->setCurrentIndex(0);

    REQUIRE(knownGroup() != nullptr);
    CHECK(knownGroup()->child(0)->checkState(0) == Qt::Unchecked);
    CHECK(dialog.chosenEntries().empty());
    CHECK_FALSE(buttonBox(dialog)->button(QDialogButtonBox::Ok)->isEnabled());
}
