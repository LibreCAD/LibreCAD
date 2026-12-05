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
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QIcon>
#include <QImage>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include "lc_actiontestsupport.h"
#include "lc_dlgloadlinetypes.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "rs.h"
#include "rs_graphic.h"

namespace {

void addLineType(RS_Graphic& graphic, const QString& name, const std::vector<double>& pattern,
                 const QString& description = QString()) {
    auto* entry = new LC_LineType(name);
    entry->pattern = pattern;
    entry->description = description;
    entry->origin = LC_LineType::Origin::Imported;
    graphic.addLineType(entry);
}

LC_LineType resultEntry(const QString& name, const std::vector<double>& pattern,
                        const QString& description = QString()) {
    LC_LineType entry(name);
    entry.pattern = pattern;
    entry.description = description;
    entry.origin = LC_LineType::Origin::Imported;
    entry.hasImportedRecord = false;
    return entry;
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
    CHECK((knownItem->flags() & Qt::ItemIsEnabled) == 0);
    CHECK((knownItem->flags() & Qt::ItemIsUserCheckable) == 0);
    CHECK(knownItem->toolTip(0) ==
          QStringLiteral("The drawing keeps its own definition of this line type."));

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

    LC_LinFile::ReadResult result;
    std::vector<LC_LineType> pending;
    pending.push_back(resultEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0}));

    LC_DlgLoadLineTypes dialog(nullptr, QStringLiteral("/tmp/vendor.lin"), singleTabData(),
                               &graphic.getLineTypeList(), pending, RS2::Millimeter);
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
    CHECK(issues->child(0)->toolTip(2) == shown);
}


TEST_CASE("A known row's disabled picture follows its grey text",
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
    const QIcon icon = knownGroup->child(0)->icon(1);
    const QSize size = tree->iconSize();
    const qreal ratio = tree->devicePixelRatioF();
    if (std::abs(ratio - qRound(ratio)) > 0.001) {
        SKIP("the picture is not drawn in whole device pixels");
    }
    const QImage normal =
        icon.pixmap(size, ratio, QIcon::Normal).toImage().convertToFormat(QImage::Format_ARGB32);
    const QImage disabled =
        icon.pixmap(size, ratio, QIcon::Disabled).toImage().convertToFormat(QImage::Format_ARGB32);
    const auto meanLit = [](const QImage& image) {
        double sum = 0.0;
        int count = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.alpha() > 32) {
                    sum += (pixel.red() + pixel.green() + pixel.blue()) / 3.0;
                    ++count;
                }
            }
        }
        return count > 0 ? sum / count : 0.0;
    };
    CHECK(meanLit(disabled) > meanLit(normal));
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
    CHECK(groupByText(tree, QStringLiteral("New")) != nullptr);
    CHECK(dialog.chosenEntries().size() == 1);

    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
    REQUIRE(combo != nullptr);
    combo->setCurrentIndex(1);
    CHECK(groupByText(tree, QStringLiteral("New")) == nullptr);
    QTreeWidgetItem* issues = groupByText(tree, QStringLiteral("Cannot be loaded"));
    REQUIRE(issues != nullptr);
    REQUIRE(issues->childCount() == 1);
    CHECK(issues->child(0)->text(0) == QStringLiteral("VENDOR_BIG"));
    CHECK(issues->child(0)->text(2).contains(QStringLiteral("not a number")));
    CHECK(dialog.chosenEntries().empty());
}
