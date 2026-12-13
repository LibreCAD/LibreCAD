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

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QIcon>
#include <QImage>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVariant>
#include <QWidget>

#include "lc_actiontestsupport.h"
#include "lc_dlgexportlinetypes.h"
#include "lc_dlglinetypeeditor.h"
#include "lc_dlgloadlinetypes.h"
#include "lc_linfile.h"
#include "lc_linetype.h"
#include "lc_linetypenames.h"
#include "qg_dlgoptionsdrawing.h"
#include "qg_linetypebox.h"
#include "rs.h"
#include "rs_color.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "rs_pen.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {

void addLineType(RS_Graphic& graphic, const QString& name, const std::vector<double>& pattern,
                 const QString& description = {}) {
    auto* entry = new LC_LineType(name);
    entry->pattern = pattern;
    entry->description = description;
    entry->origin = LC_LineType::Origin::Imported;
    graphic.addLineType(entry);
}

QStringList names(const QTreeWidgetItem& group) {
    QStringList result;
    for (int i = 0; i < group.childCount(); ++i) {
        result.append(group.child(i)->text(0));
    }
    return result;
}

// Start and length of each opaque run in logical pixels.
using LitRun = std::pair<int, int>;

std::vector<LitRun> litRuns(const QIcon& icon, const QSize& size) {
    const QImage image = icon.pixmap(size).toImage();
    REQUIRE(!image.isNull());
    const qreal ratio = image.devicePixelRatio();
    if (std::abs(ratio - qRound(ratio)) > 0.001) {
        SKIP("the picture is not drawn in whole device pixels");
    }

    std::vector<LitRun> runs;
    const int y = image.height() / 2;
    int start = -1;
    for (int x = 0; x <= image.width(); ++x) {
        if (x < image.width() && qAlpha(image.pixel(x, y)) > 32) {
            if (start < 0) {
                start = x;
            }
        } else if (start >= 0) {
            const int logicalStart = qRound(start / ratio);
            runs.emplace_back(logicalStart, qRound(x / ratio) - logicalStart);
            start = -1;
        }
    }
    return runs;
}

std::vector<LitRun> entryRuns(const QTreeWidget& tree, int group, const QString& name) {
    const auto* parent = tree.topLevelItem(group);
    REQUIRE(parent != nullptr);
    for (int i = 0; i < parent->childCount(); ++i) {
        const auto* item = parent->child(i);
        if (item->text(0) == name) {
            return litRuns(item->icon(1), tree.iconSize());
        }
    }
    FAIL("Missing line type " << name.toStdString());
    return {};
}

QImage iconImage(const QIcon& icon, const QSize& size) {
    return icon.pixmap(size).toImage().convertToFormat(QImage::Format_ARGB32);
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

QTreeWidgetItem* childByText(QTreeWidgetItem* parent, const QString& text) {
    for (int i = 0; i < parent->childCount(); ++i) {
        QTreeWidgetItem* child = parent->child(i);
        if (child->text(0) == text) {
            return child;
        }
    }
    return nullptr;
}

LC_LineType pendingEntry(const QString& name, const std::vector<double>& pattern,
                         const QString& description = QString()) {
    LC_LineType entry(name);
    entry.pattern = pattern;
    entry.description = description;
    entry.origin = LC_LineType::Origin::Imported;
    entry.hasImportedRecord = false;
    return entry;
}

void pressOk(QWidget& dialog) {
    // Accepting preferences can create the application window and scan its CAD library.
    if (!RS_SYSTEM->checkInit()) {
        RS_SYSTEM->init("LibreCAD", "tests", "librecad-tests", "librecad_tests");
    }
    auto* buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
    REQUIRE(buttons != nullptr);
    buttons->button(QDialogButtonBox::Ok)->click();
}

} // namespace

TEST_CASE("Drawing Preferences keeps existing tab indexes and clears the Line Types tab",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    QG_DlgOptionsDrawing dialog;

    CHECK(dialog.tabWidget->indexOf(dialog.tabUnits) == 1);
    CHECK(dialog.tabWidget->indexOf(dialog.tabGrid) == 2);
    CHECK(dialog.tabWidget->indexOf(dialog.tabDims) == 3);
    CHECK(dialog.tabWidget->indexOf(dialog.tabLineTypes) == 4);
    CHECK(dialog.tabWidget->tabText(4) == QStringLiteral("&Line Types"));

    CHECK(dialog.twLineTypes->topLevelItemCount() == 0);
    dialog.setGraphic(&graphic);
    REQUIRE(dialog.twLineTypes->topLevelItemCount() == 2);
    dialog.setGraphic(nullptr);
    CHECK(dialog.twLineTypes->topLevelItemCount() == 0);
}

TEST_CASE("The line types tab groups drawing records and built-ins in a read-only list",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks"));
    addLineType(graphic, QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0});
    addLineType(graphic, QStringLiteral("DASHED"), {25.0, -10.0});

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    const auto& tree = *dialog.twLineTypes;
    REQUIRE(tree.topLevelItemCount() == 2);
    const auto& drawing = *tree.topLevelItem(0);
    const auto& builtIn = *tree.topLevelItem(1);
    CHECK(drawing.text(0) == QStringLiteral("This drawing"));
    CHECK(builtIn.text(0) == QStringLiteral("Built-in"));
    REQUIRE(names(drawing) == (QStringList{"DASHED", "VENDOR_DASHDOT", "VENDOR_TAB"}));

    QStringList remainingBuiltIns;
    for (const auto& metric : LC_LineTypeNames::builtinMetrics()) {
        if (metric.type != RS2::LineByLayer && metric.type != RS2::LineByBlock &&
            metric.type != RS2::DashLine) {
            remainingBuiltIns.append(LC_LineTypeNames::lineTypeToName(metric.type));
        }
    }
    CHECK(names(builtIn) == remainingBuiltIns);

    for (const auto* group : {&drawing, &builtIn}) {
        CHECK(group->isFirstColumnSpanned());
        CHECK_FALSE(group->flags().testFlag(Qt::ItemIsSelectable));
        CHECK_FALSE(group->flags().testFlag(Qt::ItemIsEditable));
    }
    const auto* vendor = drawing.child(2);
    CHECK(vendor->text(2) == QStringLiteral("Tab marks"));
    CHECK(vendor->data(0, Qt::UserRole).toString() == QStringLiteral("VENDOR_TAB"));
    CHECK(vendor->flags().testFlag(Qt::ItemIsSelectable));
    CHECK_FALSE(vendor->flags().testFlag(Qt::ItemIsEditable));

    const auto redefined = entryRuns(tree, 0, QStringLiteral("DASHED"));
    REQUIRE(!redefined.empty());
    CHECK(redefined.front() == LitRun(0, 24));
}

TEST_CASE("The tab scales patterns in the drawing's units", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    const struct Sample {
        RS2::Unit unit;
        std::vector<double> pattern;
        int dashWidth;
    } samples[] = {
        {RS2::Millimeter, {10.0, -5.0}, 10},
        {RS2::Inch, {0.5, -0.25}, 12},
        {RS2::None, {10.0, -5.0}, 10},
    };

    for (const auto& sample : samples) {
        CAPTURE(sample.unit);
        RS_Graphic graphic;
        graphic.initForNewDocument();
        graphic.setUnit(sample.unit);
        addLineType(graphic, QStringLiteral("VENDOR_TAB"), sample.pattern);

        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        const auto& tree = *dialog.twLineTypes;
        const auto runs = entryRuns(tree, 0, QStringLiteral("VENDOR_TAB"));
        REQUIRE(!runs.empty());
        CHECK(runs.front() == LitRun(0, sample.dashWidth));

        if (sample.unit == RS2::Millimeter) {
            CHECK(entryRuns(tree, 1, QStringLiteral("CONTINUOUS")) ==
                  (std::vector<LitRun>{{0, tree.iconSize().width()}}));
            int previousLength = 0;
            for (const QString& name : QStringList{"DASHED2", "DASHED", "DASHEDX2"}) {
                const auto builtIn = entryRuns(tree, 1, name);
                REQUIRE(!builtIn.empty());
                CHECK(builtIn.front().second > previousLength);
                previousLength = builtIn.front().second;
            }
        }
    }
}

TEST_CASE("Line type samples fit a complete period where possible", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QWidget widget;
    const QSize size(96, 14);
    std::vector<double> densePattern;
    std::vector<LitRun> regularRuns;
    for (int i = 0; i < 16; ++i) {
        densePattern.insert(densePattern.end(), {1.0, -1.0, 1.0, -1.0});
        regularRuns.emplace_back(i * 6, 3);
    }

    const struct Sample {
        const char* description;
        std::vector<double> pattern;
        double scale;
        std::vector<LitRun> expected;
    } samples[] = {
        {"Repeat at physical scale", {10.0, -5.0}, 2.0, {{0, 20}, {30, 20}, {60, 20}}},
        {"Fit a long period", {100.0, -50.0}, 2.0, {{0, 64}}},
        {"Omit a clipped dash", {64.0, -32.0}, 0.96, {{0, 61}}},
        {"Keep tiny dashes visible", {0.1, -0.1}, 2.0, regularRuns},
        {"Reserve room for a dot", {94.0, -1.0, 0.0, -1.0}, 1.0, {{0, 87}, {90, 3}}},
        {"Stop at the last complete element of a dense period", densePattern, 2.0, regularRuns},
        {"Show one period without a scale", {10.0, -5.0}, 0.0, {{0, 64}}},
        {"Fit a subnormal period without overflow", {1e-310, -1e-310}, 0.0, {{0, 48}}},
    };

    for (const auto& sample : samples) {
        CAPTURE(sample.description);
        const auto icon = QG_LineTypeBox::patternIcon(sample.pattern, sample.scale, size,
                                                       widget.devicePixelRatioF(), widget.palette());
        CHECK(litRuns(icon, size) == sample.expected);
    }
}

TEST_CASE("The line type combo keeps its centered legacy preview", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    QG_LineTypeBox box;
    box.init(&graphic.getLineTypeList(), true, false);

    const int row = box.findText(QStringLiteral("VENDOR_TAB"));
    REQUIRE(row >= 0);
    CHECK(litRuns(box.itemIcon(row), box.iconSize()) ==
          (std::vector<LitRun>{{4, 7}, {15, 7}, {26, 7}}));
}

TEST_CASE("readLineTypeFile reads a line type file and rejects a missing path",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vendor.lin"));
    QFile file(path);
    REQUIRE(file.open(QFile::WriteOnly));
    file.write("*VENDOR_TAB,Tab marks\nA,10,-5\n");
    file.close();

    QByteArray data;
    REQUIRE(QG_DlgOptionsDrawing::readLineTypeFile(path, data));
    const LC_LinFile::ReadResult result = LC_LinFile::read(data);
    REQUIRE(result.entries.size() == 1);
    CHECK(result.entries.front().name == QStringLiteral("VENDOR_TAB"));
    CHECK(result.entries.front().description == QStringLiteral("Tab marks"));
    CHECK(result.entries.front().pattern == std::vector<double>{10.0, -5.0});
    CHECK(result.issues.empty());

    QByteArray missing;
    CHECK_FALSE(QG_DlgOptionsDrawing::readLineTypeFile(dir.filePath(QStringLiteral("missing.lin")), missing));
}

TEST_CASE("The tab loads new line types into its pending list",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                                             QStringLiteral("Tab marks")),
                                pendingEntry(QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0})});
    CHECK(dialog.hasPendingLineTypes());

    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    CHECK(drawingGroup->text(0) == QStringLiteral("This drawing"));
    REQUIRE(drawingGroup->childCount() == 3);
    CHECK(drawingGroup->child(0)->text(0) == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(drawingGroup->child(1)->text(0) == QStringLiteral("VENDOR_DOT"));
    CHECK(drawingGroup->child(2)->text(0) == QStringLiteral("VENDOR_TAB"));
    CHECK(!drawingGroup->child(0)->icon(1).isNull());
    CHECK(!drawingGroup->child(2)->icon(1).isNull());
    REQUIRE(tree->currentItem() != nullptr);
    CHECK(tree->currentItem()->text(0) == QStringLiteral("VENDOR_TAB"));

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0})});
    drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    CHECK(drawingGroup->childCount() == 3);
    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_DOT"), {0.0, -5.0})});
    drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    CHECK(drawingGroup->childCount() == 3);
    CHECK(dialog.hasPendingLineTypes());
}

TEST_CASE("Drawing Preferences applies loaded line types on OK only",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    {
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                                                 QStringLiteral("Tab marks"))});
        pressOk(dialog);
    }

    const LC_LineType* added = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(added != nullptr);
    CHECK(added->pattern == std::vector<double>{10.0, -5.0});
    CHECK(added->description == QStringLiteral("Tab marks"));
    CHECK(added->origin == LC_LineType::Origin::Imported);
    CHECK_FALSE(added->hasImportedRecord);
    CHECK(graphic.isModified());

    RS_Graphic untouched;
    untouched.initForNewDocument();
    {
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&untouched);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0})});
    }
    CHECK(untouched.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);
}

TEST_CASE("Loading a line type uses the drawing unit selected in Drawing Preferences",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("vendor.lin"));
    const QByteArray definition("*VENDOR_TAB,Tab marks\nA,25.4,-12.7\n");
    {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(definition) == definition.size());
    }

    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    dialog.cbUnit->setCurrentIndex(RS2::Inch);

    int defaultFileUnit = -1;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (auto* fileDialog = qobject_cast<QFileDialog*>(modal)) {
            fileDialog->selectFile(path);
            static_cast<QDialog*>(fileDialog)->accept();
            if (fileDialog->isVisible()) {
                fileDialog->reject();
            }
            return;
        }
        if (auto* chooser = qobject_cast<LC_DlgLoadLineTypes*>(modal)) {
            auto* units = chooser->findChild<QComboBox*>(QStringLiteral("cbFileUnit"));
            auto* buttons = chooser->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));
            if (units != nullptr && buttons != nullptr) {
                defaultFileUnit = units->currentData().toInt();
                units->setCurrentIndex(units->findData(static_cast<int>(RS2::Millimeter)));
                if (auto* ok = buttons->button(QDialogButtonBox::Ok); ok != nullptr && ok->isEnabled()) {
                    ok->click();
                    return;
                }
            }
        }
        if (auto* unexpected = qobject_cast<QDialog*>(modal)) {
            unexpected->reject();
        }
    });
    const bool useQtDialog = LC_GET_ONE_BOOL("Defaults", "UseQtFileOpenDialog");
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", true);
    driver.start();
    dialog.tbLoad->click();
    driver.stop();
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", useQtDialog);

    CHECK(defaultFileUnit == static_cast<int>(RS2::Inch));
    CHECK(dialog.hasPendingLineTypes());
    CHECK(graphic.getUnit() == RS2::Millimeter);
    pressOk(dialog);

    const LC_LineType* entry = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(entry != nullptr);
    CHECK(graphic.getUnit() == RS2::Inch);
    REQUIRE(entry->pattern.size() == 2);
    CHECK(entry->pattern.front() == Catch::Approx(1.0));
    CHECK(entry->pattern.back() == Catch::Approx(-0.5));
}

TEST_CASE("Loaded line types keep their physical size when the drawing unit changes",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    const QString firstName = QStringLiteral("VENDOR_MM");
    const QString secondName = QStringLiteral("VENDOR_INCH");

    dialog.loadLineTypeEntries({pendingEntry(firstName, {25.4, -12.7})});
    const auto preview = entryRuns(*dialog.twLineTypes, 0, firstName);
    REQUIRE_FALSE(preview.empty());
    dialog.cbUnit->setCurrentIndex(RS2::Inch);
    dialog.loadLineTypeEntries({pendingEntry(secondName, {1.0, -0.5})});
    dialog.cbUnit->setCurrentIndex(RS2::Foot);
    dialog.cbUnit->setCurrentIndex(RS2::Inch);

    CHECK(entryRuns(*dialog.twLineTypes, 0, firstName) == preview);
    CHECK(entryRuns(*dialog.twLineTypes, 0, secondName) == preview);
    CHECK(graphic.getUnit() == RS2::Millimeter);
    CHECK(graphic.findLineType(firstName) == nullptr);
    CHECK(graphic.findLineType(secondName) == nullptr);

    pressOk(dialog);
    CHECK(graphic.getUnit() == RS2::Inch);
    for (const auto& name : {firstName, secondName}) {
        const LC_LineType* entry = graphic.findLineType(name);
        REQUIRE(entry != nullptr);
        REQUIRE(entry->pattern.size() == 2);
        CHECK(entry->pattern.front() == Catch::Approx(1.0));
        CHECK(entry->pattern.back() == Catch::Approx(-0.5));
    }
}

TEST_CASE("A drawing definition added after selection takes precedence at OK",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    const QString name = QStringLiteral("VENDOR_TAB");
    dialog.loadLineTypeEntries({pendingEntry(name, {10.0, -5.0})});
    addLineType(graphic, QStringLiteral("vendor_tab"), {20.0, -10.0});

    pressOk(dialog);

    const LC_LineType* entry = graphic.findLineType(name);
    REQUIRE(entry != nullptr);
    CHECK(entry->name == QStringLiteral("vendor_tab"));
    CHECK(entry->pattern == std::vector<double>{20.0, -10.0});
}

TEST_CASE("An out-of-range loaded line type prevents accepting a unit change",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    const QString regularName = QStringLiteral("VENDOR_TAB");
    const QString largeName = QStringLiteral("VENDOR_BIG");
    dialog.loadLineTypeEntries({pendingEntry(regularName, {10.0, -5.0}),
                                pendingEntry(largeName, {1e307, -5.0})});
    dialog.cbUnit->setCurrentIndex(RS2::Nanometer);

    QString warningText;
    QTimer::singleShot(0, &dialog, [&warningText] {
        if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warningText = warning->text();
            warning->done(QMessageBox::Ok);
        }
    });
    pressOk(dialog);
    CHECK(warningText.contains(largeName));
    CHECK(graphic.getUnit() == RS2::Millimeter);
    CHECK(graphic.findLineType(regularName) == nullptr);
    CHECK(graphic.findLineType(largeName) == nullptr);

    dialog.cbUnit->setCurrentIndex(RS2::Millimeter);
    pressOk(dialog);
    REQUIRE(graphic.findLineType(regularName) != nullptr);
    const LC_LineType* large = graphic.findLineType(largeName);
    REQUIRE(large != nullptr);
    CHECK(large->pattern == std::vector<double>{1e307, -5.0});
}

TEST_CASE("A loaded line type survives a DXF round trip",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    {
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                                                 QStringLiteral("Tab marks"))});
        pressOk(dialog);
    }

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("linetypes.dxf"));
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(graphic, path, RS2::FormatDXFRW));
    RS_Graphic reloaded;
    reloaded.initForNewDocument();
    REQUIRE(filter.fileImport(reloaded, path, RS2::FormatDXFRW));

    const LC_LineType* entry = reloaded.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(entry != nullptr);
    CHECK(entry->pattern == std::vector<double>{10.0, -5.0});
    CHECK(entry->description == QStringLiteral("Tab marks"));
}

TEST_CASE("The line types tab has a load button above its list",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    dialog.resize(700, 600);
    dialog.tabWidget->setCurrentWidget(dialog.tabLineTypes);
    dialog.show();
    QApplication::processEvents();

    auto* loadButton = dialog.findChild<QToolButton*>(QStringLiteral("tbLoad"));
    REQUIRE(loadButton != nullptr);
    CHECK(loadButton->toolTip() == QStringLiteral("Load line types from a file"));
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    const int buttonBottom =
        loadButton->mapTo(dialog.tabLineTypes, QPoint(0, loadButton->height())).y();
    const int treeTop = tree->mapTo(dialog.tabLineTypes, QPoint(0, 0)).y();
    CHECK(buttonBottom <= treeTop);
}

TEST_CASE("Loading an existing name replaces the drawing's definition",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    const QString drawingName = QStringLiteral("Vendor_Tab");
    addLineType(graphic, drawingName, {10.0, -5.0},
                QStringLiteral("Tab marks"));
    graphic.setModified(false);

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    QTreeWidgetItem* row = childByText(drawingGroup, drawingName);
    REQUIRE(row != nullptr);
    const QImage before = iconImage(row->icon(1), tree->iconSize());

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {20.0, -10.0},
                                             QStringLiteral("Wider tab marks"))});
    CHECK(dialog.hasPendingLineTypes());
    drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    row = childByText(drawingGroup, drawingName);
    REQUIRE(row != nullptr);
    CHECK(row->text(2) == QStringLiteral("Wider tab marks"));
    const QImage after = iconImage(row->icon(1), tree->iconSize());
    CHECK(before != after);

    pressOk(dialog);
    const LC_LineType* changed = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(changed != nullptr);
    CHECK(changed->name == drawingName);
    CHECK(changed->pattern == std::vector<double>{20.0, -10.0});
    CHECK(changed->description == QStringLiteral("Wider tab marks"));
    CHECK(graphic.getLineTypeList().isModified());

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {30.0, -15.0},
                                             QStringLiteral("Widest tab marks"))});
    pressOk(dialog);
    const LC_LineType* latest = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(latest != nullptr);
    CHECK(latest->pattern == std::vector<double>{30.0, -15.0});
    CHECK(latest->description == QStringLiteral("Widest tab marks"));
}

TEST_CASE("A replaced line type survives a DXF save", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    const bool hasDashes = GENERATE(true, false);
    CAPTURE(hasDashes);
    const auto originalPattern = hasDashes ? std::vector<double>{10.0, -5.0}
                                           : std::vector<double>{};
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    RS_Graphic source;
    source.initForNewDocument();
    addLineType(source, QStringLiteral("VENDOR_TAB"), originalPattern,
                QStringLiteral("Tab marks"));
    const QString firstPath = dir.filePath(QStringLiteral("first.dxf"));
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(source, firstPath, RS2::FormatDXFRW));

    RS_Graphic graphic;
    graphic.initForNewDocument();
    REQUIRE(filter.fileImport(graphic, firstPath, RS2::FormatDXFRW));
    const LC_LineType* imported = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(imported != nullptr);
    CHECK(imported->hasImportedRecord);
    CHECK(imported->pattern == originalPattern);
    CHECK(imported->description == QStringLiteral("Tab marks"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {20.0, -10.0},
                                             QStringLiteral("Wider tab marks"))});
    pressOk(dialog);

    const QString secondPath = dir.filePath(QStringLiteral("second.dxf"));
    REQUIRE(filter.fileExport(graphic, secondPath, RS2::FormatDXFRW));
    RS_Graphic reloaded;
    reloaded.initForNewDocument();
    REQUIRE(filter.fileImport(reloaded, secondPath, RS2::FormatDXFRW));
    const LC_LineType* saved = reloaded.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(saved != nullptr);
    CHECK(saved->pattern == std::vector<double>{20.0, -10.0});
    CHECK(saved->description == QStringLiteral("Wider tab marks"));
}


TEST_CASE("The tab enables edit only for a drawing's own entry",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});
    addLineType(graphic, QStringLiteral("DASHED"), {25.0, -10.0});

    QG_DlgOptionsDrawing dialog;
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    auto* newButton = dialog.findChild<QToolButton*>(QStringLiteral("tbNew"));
    auto* editButton = dialog.findChild<QToolButton*>(QStringLiteral("tbEdit"));
    REQUIRE(tree != nullptr);
    REQUIRE(newButton != nullptr);
    REQUIRE(editButton != nullptr);
    for (auto* button : {newButton, editButton}) {
        auto* accessible = QAccessible::queryAccessibleInterface(button);
        REQUIRE(accessible != nullptr);
        CHECK_FALSE(accessible->text(QAccessible::Name).isEmpty());
    }
    CHECK_FALSE(newButton->isEnabled());

    dialog.setGraphic(&graphic);
    CHECK(newButton->isEnabled());
    CHECK_FALSE(editButton->isEnabled());

    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* builtInGroup = tree->topLevelItem(1);
    REQUIRE(drawingGroup != nullptr);
    REQUIRE(builtInGroup != nullptr);

    tree->setCurrentItem(drawingGroup);
    CHECK_FALSE(editButton->isEnabled());
    tree->setCurrentItem(builtInGroup);
    CHECK_FALSE(editButton->isEnabled());

    QTreeWidgetItem* continuous = childByText(builtInGroup, QStringLiteral("CONTINUOUS"));
    REQUIRE(continuous != nullptr);
    tree->setCurrentItem(continuous);
    CHECK_FALSE(editButton->isEnabled());

    QTreeWidgetItem* redefined = childByText(drawingGroup, QStringLiteral("DASHED"));
    REQUIRE(redefined != nullptr);
    tree->setCurrentItem(redefined);
    CHECK_FALSE(editButton->isEnabled());

    QTreeWidgetItem* custom = childByText(drawingGroup, QStringLiteral("VENDOR_TAB"));
    REQUIRE(custom != nullptr);
    tree->setCurrentItem(custom);
    CHECK(editButton->isEnabled());

    QTreeWidgetItem* clicked = childByText(drawingGroup, QStringLiteral("VENDOR_DOT"));
    REQUIRE(clicked != nullptr);
    QString editedName;
    QTimer::singleShot(0, &dialog, [&] {
        auto* editor = dialog.findChild<LC_DlgLineTypeEditor*>();
        if (editor != nullptr) {
            if (auto* name = editor->findChild<QLineEdit*>(QStringLiteral("leName"))) {
                editedName = name->text();
            }
            editor->reject();
        }
    });
    emit tree->itemDoubleClicked(clicked, 0);
    CHECK(editedName == QStringLiteral("VENDOR_DOT"));
}

TEST_CASE("The tab creates and edits line types through the editor",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                QStringLiteral("Tab marks"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    auto* newButton = dialog.findChild<QToolButton*>(QStringLiteral("tbNew"));
    auto* editButton = dialog.findChild<QToolButton*>(QStringLiteral("tbEdit"));
    REQUIRE(tree != nullptr);
    REQUIRE(newButton != nullptr);
    REQUIRE(editButton != nullptr);

    bool answered = false;
    bool sawEditor = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto* editor = qobject_cast<LC_DlgLineTypeEditor*>(QApplication::activeModalWidget());
        if (editor == nullptr) {
            editor = dialog.findChild<LC_DlgLineTypeEditor*>();
        }
        if (editor != nullptr) {
            sawEditor = true;
            editor->findChild<QLineEdit*>(QStringLiteral("leName"))
                ->setText(QStringLiteral("VENDOR_NEW"));
            editor->findChild<QLineEdit*>(QStringLiteral("leDescription"))
                ->setText(QStringLiteral("New vendor line"));
            editor->findChild<QLineEdit*>(QStringLiteral("lePattern"))
                ->setText(QStringLiteral("20, -10"));
            if (editor->isValid()) {
                editor->accept();
            } else {
                editor->reject();
            }
        }
        answered = true;
    });
    newButton->click();
    REQUIRE(answered);
    REQUIRE(sawEditor);

    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    QTreeWidgetItem* created = childByText(drawingGroup, QStringLiteral("VENDOR_NEW"));
    REQUIRE(created != nullptr);
    CHECK(created->text(2) == QStringLiteral("New vendor line"));
    REQUIRE(tree->currentItem() != nullptr);
    CHECK(tree->currentItem()->text(0) == QStringLiteral("VENDOR_NEW"));

    QTreeWidgetItem* tabRow = childByText(drawingGroup, QStringLiteral("VENDOR_TAB"));
    REQUIRE(tabRow != nullptr);
    tree->setCurrentItem(tabRow);
    REQUIRE(editButton->isEnabled());

    answered = false;
    sawEditor = false;
    QTimer::singleShot(0, &dialog, [&] {
        auto* editor = qobject_cast<LC_DlgLineTypeEditor*>(QApplication::activeModalWidget());
        if (editor == nullptr) {
            editor = dialog.findChild<LC_DlgLineTypeEditor*>();
        }
        if (editor != nullptr) {
            sawEditor = true;
            editor->findChild<QLineEdit*>(QStringLiteral("leDescription"))
                ->setText(QStringLiteral("Wider tab marks"));
            editor->findChild<QLineEdit*>(QStringLiteral("lePattern"))
                ->setText(QStringLiteral("30, -15"));
            if (editor->isValid()) {
                editor->accept();
            } else {
                editor->reject();
            }
        }
        answered = true;
    });
    editButton->click();
    REQUIRE(answered);
    REQUIRE(sawEditor);

    pressOk(dialog);
    const LC_LineType* edited = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(edited != nullptr);
    CHECK(edited->pattern == std::vector<double>{30.0, -15.0});
    CHECK(edited->description == QStringLiteral("Wider tab marks"));
    CHECK(graphic.findLineType(QStringLiteral("VENDOR_NEW")) != nullptr);
}

TEST_CASE("Editing a name-only line type stages only a changed description",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    const bool changeDescription = GENERATE(false, true);
    const QString name = QStringLiteral("VENDOR_SOLID");
    const QString original = QStringLiteral(" Original ");
    const QString updated = QStringLiteral("Updated");
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, name, {}, original);

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    auto* row = childByText(dialog.twLineTypes->topLevelItem(0), name);
    REQUIRE(row != nullptr);
    dialog.twLineTypes->setCurrentItem(row);
    REQUIRE(dialog.tbEdit->isEnabled());

    bool valid = false;
    QTimer::singleShot(0, &dialog, [&] {
        if (auto* editor = dialog.findChild<LC_DlgLineTypeEditor*>()) {
            if (changeDescription) {
                editor->findChild<QLineEdit*>(QStringLiteral("leDescription"))->setText(updated);
            }
            valid = editor->isValid();
            editor->done(valid ? QDialog::Accepted : QDialog::Rejected);
        }
    });
    dialog.tbEdit->click();
    REQUIRE(valid);
    CHECK(dialog.hasPendingLineTypes() == changeDescription);
    const auto* entry = graphic.findLineType(name);
    REQUIRE(entry != nullptr);
    CHECK(entry->description == original);

    pressOk(dialog);
    CHECK(entry->description == (changeDescription ? updated : original));
    CHECK(entry->pattern.empty());
    CHECK_FALSE(entry->definitionReplaced);
}

TEST_CASE("Export leaves the destination untouched when no line types can be written",
          "[gui][linetype][dialog]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString existingPath = dir.filePath(QStringLiteral("existing.lin"));
    QFile existing(existingPath);
    REQUIRE(existing.open(QIODevice::WriteOnly));
    REQUIRE(existing.write("old contents") == 12);
    existing.close();
    const std::vector<LC_LineType> entries{
        pendingEntry(QStringLiteral("VENDOR_NAME_ONLY"), {}),
    };
    std::vector<LC_LinFile::Issue> issues;
    CHECK(QG_DlgOptionsDrawing::writeLineTypeFile(existingPath, entries, &issues));
    REQUIRE(issues.size() == 1);
    CHECK(issues.front().name == QStringLiteral("VENDOR_NAME_ONLY"));
    REQUIRE(existing.open(QIODevice::ReadOnly));
    CHECK(existing.readAll() == QByteArray("old contents"));
    existing.close();

    const QString missingPath = dir.filePath(QStringLiteral("missing.lin"));
    issues.clear();
    CHECK(QG_DlgOptionsDrawing::writeLineTypeFile(missingPath, entries, &issues));
    REQUIRE(issues.size() == 1);
    CHECK_FALSE(QFile::exists(missingPath));
}

TEST_CASE("The tab lists its drawing rows and enables export while any exist",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic emptyGraphic;
    emptyGraphic.initForNewDocument();
    QG_DlgOptionsDrawing emptyDialog;
    emptyDialog.setGraphic(&emptyGraphic);
    auto* emptyExport = emptyDialog.findChild<QToolButton*>(QStringLiteral("tbExport"));
    REQUIRE(emptyExport != nullptr);
    CHECK_FALSE(emptyExport->isEnabled());

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                QStringLiteral("Tab marks"));
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    auto* exportButton = dialog.findChild<QToolButton*>(QStringLiteral("tbExport"));
    REQUIRE(exportButton != nullptr);
    CHECK(exportButton->isEnabled());

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {20.0, -10.0},
                                             QStringLiteral("Wider tab marks")),
                                pendingEntry(QStringLiteral("VENDOR_NEW"), {30.0, -15.0},
                                             QStringLiteral("New vendor line"))});
    const std::vector<LC_LineType> rows = dialog.drawingLineTypes();
    REQUIRE(rows.size() == 2);
    CHECK(rows.at(0).name == QStringLiteral("VENDOR_NEW"));
    CHECK(rows.at(0).pattern == std::vector<double>{30.0, -15.0});
    CHECK(rows.at(1).name == QStringLiteral("VENDOR_TAB"));
    CHECK(rows.at(1).pattern == std::vector<double>{20.0, -10.0});
    CHECK(rows.at(1).description == QStringLiteral("Wider tab marks"));

    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup != nullptr);
    REQUIRE(drawingGroup->childCount() == static_cast<int>(rows.size()));
    for (int i = 0; i < drawingGroup->childCount(); ++i) {
        CHECK(drawingGroup->child(i)->text(0) == rows.at(static_cast<std::size_t>(i)).name);
    }
}

TEST_CASE("writeLineTypeFile writes the entries and reports what it leaves out",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("vendor.lin"));
    const std::vector<LC_LineType> entries{
        pendingEntry(QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                     QStringLiteral("Tab marks")),
        pendingEntry(QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0}),
    };
    QFile existing(path);
    REQUIRE(existing.open(QFile::WriteOnly));
    REQUIRE(existing.write("old contents") == 12);
    existing.close();
    std::vector<LC_LinFile::Issue> issues;
    REQUIRE(QG_DlgOptionsDrawing::writeLineTypeFile(path, entries, &issues));
    CHECK(issues.empty());

    QFile file(path);
    REQUIRE(file.open(QFile::ReadOnly));
    const LC_LinFile::ReadResult result = LC_LinFile::read(file.readAll());
    file.close();
    REQUIRE(result.entries.size() == 2);
    CHECK(result.entries.at(0).name == QStringLiteral("VENDOR_TAB"));
    CHECK(result.entries.at(0).pattern == std::vector<double>{10.0, -5.0});
    CHECK(result.entries.at(0).description == QStringLiteral("Tab marks"));
    CHECK(result.entries.at(1).name == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(result.entries.at(1).pattern == std::vector<double>{20.0, -5.0, 0.0, -5.0});

    const std::vector<LC_LineType> withBadName{
        pendingEntry(QStringLiteral("VENDOR_BAD") + QChar(0x01), {1.0, -1.0}),
    };
    std::vector<LC_LinFile::Issue> badIssues;
    const QString badPath = dir.filePath(QStringLiteral("bad.lin"));
    CHECK(QG_DlgOptionsDrawing::writeLineTypeFile(badPath, withBadName, &badIssues));
    REQUIRE(badIssues.size() == 1);
    CHECK(badIssues.front().name.startsWith(QStringLiteral("VENDOR_BAD")));
    CHECK_FALSE(QFile::exists(badPath));

    CHECK_FALSE(QG_DlgOptionsDrawing::writeLineTypeFile(
        dir.filePath(QStringLiteral("missing/vendor.lin")), entries, nullptr));
}

TEST_CASE("Export warns only about written built-in names that cannot be loaded",
          "[gui][linetype][dialog][export]") {
    (void)lc::test::application();
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("export.lin"));

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("DASHED"), {10.0, -5.0});
    std::vector<double> tooMany(258);
    for (std::size_t i = 0; i < tooMany.size(); ++i) {
        tooMany[i] = i % 2 == 0 ? 1.0 : -1.0;
    }
    addLineType(graphic, QStringLiteral("CENTER"), tooMany);
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {3.0, -1.0});
    for (const auto& item : std::vector<std::pair<QString, std::vector<double>>>{
             {QStringLiteral("CENTER"), tooMany},
             {QStringLiteral("VENDOR_TAB"), {3.0, -1.0}}}) {
        LC_LineType* entry = graphic.findLineType(item.first);
        REQUIRE(entry != nullptr);
        entry->hasImportedRecord = true;
        DRW_LType archived;
        archived.name = item.first.toStdString();
        archived.path = item.second;
        DRW_LTypeSegment text;
        text.shapeFlags = 2;
        text.text = "GAS";
        archived.segments = {text};
        graphic.dwgAdvancedMetadata().addLineTypeName(archived);
    }
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);

    QString message;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &dialog, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (auto* chooser = qobject_cast<LC_DlgExportLineTypes*>(modal)) {
            chooser->accept();
        } else if (auto* fileDialog = qobject_cast<QFileDialog*>(modal)) {
            fileDialog->selectFile(path);
            static_cast<QDialog*>(fileDialog)->accept();
        } else if (auto* box = qobject_cast<QMessageBox*>(modal)) {
            message = box->text();
            box->accept();
        } else if (auto* unexpected = qobject_cast<QDialog*>(modal)) {
            unexpected->reject();
        }
    });
    const bool useQtDialog = LC_GET_ONE_BOOL("Defaults", "UseQtFileOpenDialog");
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", true);
    driver.start();
    dialog.tbExport->click();
    driver.stop();
    LC_SET_ONE("Defaults", "UseQtFileOpenDialog", useQtDialog);

    CHECK(message.contains(QStringLiteral("Line types exported: 2.")));
    CHECK(message.contains(QStringLiteral("names are built in:\nDASHED\n\nText or shapes")));
    CHECK(message.contains(QStringLiteral("line types:\nVENDOR_TAB\n\nLeft out:")));
    CHECK(message.contains(QStringLiteral("CENTER:")));
    QFile output(path);
    REQUIRE(output.open(QFile::ReadOnly));
    const QByteArray contents = output.readAll();
    CHECK(contents.contains("*DASHED"));
    CHECK(contents.contains("*VENDOR_TAB"));
    CHECK_FALSE(contents.contains("*CENTER"));
}

TEST_CASE("Export detects archived complex line type elements that remain in the drawing",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    const QString name = QStringLiteral("VENDOR_GAS");
    addLineType(graphic, name, {20.0, -10.0});
    LC_LineType* current = graphic.findLineType(name);
    REQUIRE(current != nullptr);
    current->hasImportedRecord = true;

    DRW_LType archived;
    archived.name = name.toStdString();
    archived.path = {20.0, -10.0};
    DRW_LTypeSegment dash;
    dash.length = 20.0;
    DRW_LTypeSegment text;
    text.length = -10.0;
    text.shapeFlags = 2;
    text.text = "GAS";
    archived.segments = {dash, text};
    graphic.dwgAdvancedMetadata().addLineTypeName(archived);

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    const auto isComplex = [&] {
        const auto rows = dialog.drawingLineTypes();
        const auto row = std::find_if(rows.begin(), rows.end(),
                                      [&name](const LC_LineType& entry) { return entry.name == name; });
        REQUIRE(row != rows.end());
        return dialog.drawingLineTypeHasComplexElements(*row);
    };
    REQUIRE(isComplex());

    SECTION("a description-only edit keeps the complex segment") {
        dialog.loadLineTypeEntries({pendingEntry(name, {20.0, -10.0}, QStringLiteral("Updated"))}, true);
        CHECK(isComplex());
    }
    SECTION("a staged replacement discards it even with unchanged dash lengths") {
        dialog.loadLineTypeEntries({pendingEntry(name, {20.0, -10.0})});
        CHECK_FALSE(isComplex());
    }
    SECTION("a replaced drawing definition discards it") {
        current->definitionReplaced = true;
        CHECK_FALSE(isComplex());
    }
    SECTION("changed drawing dash lengths discard it") {
        current->pattern = {10.0, -5.0};
        CHECK_FALSE(isComplex());
    }
    SECTION("a renamed entry keeps the complex segment") {
        const QString renamed = QStringLiteral("VENDOR_FUEL");
        REQUIRE(dialog.renameLineType(name, renamed, nullptr));
        const auto rows = dialog.drawingLineTypes();
        const auto row = std::find_if(rows.begin(), rows.end(),
                                      [&renamed](const LC_LineType& entry) { return entry.name == renamed; });
        REQUIRE(row != rows.end());
        CHECK(dialog.drawingLineTypeHasComplexElements(*row));
    }
    SECTION("ordinary archived dash segments are not complex") {
        archived.segments[1].shapeFlags = 0;
        graphic.dwgAdvancedMetadata().addLineTypeName(archived);
        CHECK_FALSE(isComplex());
    }
}

namespace {
void addUsedLineType(RS_Graphic& graphic, const QString& name) {
    RS_Pen pen(RS_Color(Qt::red), RS2::Width00, RS2::SolidLine);
    pen.setLineTypeName(name);
    auto* line = new RS_Line(&graphic, RS_LineData(RS_Vector{0.0, 0.0}, RS_Vector{1.0, 0.0}));
    line->setPen(pen);
    graphic.addEntity(line);
}

void saveAndReload(RS_Graphic& graphic, const QString& path, RS_Graphic& reloaded) {
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(graphic, path, RS2::FormatDXFRW));
    reloaded.initForNewDocument();
    REQUIRE(filter.fileImport(reloaded, path, RS2::FormatDXFRW));
}
} // namespace

TEST_CASE("Remove and Rename are enabled only for an unused drawing entry",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});
    addLineType(graphic, QStringLiteral("DASHED"), {25.0, -10.0});
    addUsedLineType(graphic, QStringLiteral("VENDOR_DOT"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    auto* removeButton = dialog.findChild<QToolButton*>(QStringLiteral("tbRemove"));
    auto* renameButton = dialog.findChild<QToolButton*>(QStringLiteral("tbRename"));
    REQUIRE(tree != nullptr);
    REQUIRE(removeButton != nullptr);
    REQUIRE(renameButton != nullptr);
    CHECK_FALSE(removeButton->isEnabled());
    CHECK_FALSE(renameButton->isEnabled());

    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* builtInGroup = tree->topLevelItem(1);
    REQUIRE(drawingGroup != nullptr);
    REQUIRE(builtInGroup != nullptr);
    tree->setCurrentItem(drawingGroup);
    CHECK_FALSE(removeButton->isEnabled());
    tree->setCurrentItem(builtInGroup);
    CHECK_FALSE(removeButton->isEnabled());

    QTreeWidgetItem* continuous = childByText(builtInGroup, QStringLiteral("CONTINUOUS"));
    REQUIRE(continuous != nullptr);
    tree->setCurrentItem(continuous);
    CHECK_FALSE(removeButton->isEnabled());

    QTreeWidgetItem* redefined = childByText(drawingGroup, QStringLiteral("DASHED"));
    REQUIRE(redefined != nullptr);
    tree->setCurrentItem(redefined);
    CHECK_FALSE(removeButton->isEnabled());

    QTreeWidgetItem* used = childByText(drawingGroup, QStringLiteral("VENDOR_DOT"));
    REQUIRE(used != nullptr);
    tree->setCurrentItem(used);
    CHECK_FALSE(removeButton->isEnabled());
    CHECK_FALSE(renameButton->isEnabled());
    CHECK(used->toolTip(0) ==
          QStringLiteral("In use in the drawing, so it cannot be renamed or removed."));

    QTreeWidgetItem* unused = childByText(drawingGroup, QStringLiteral("VENDOR_TAB"));
    REQUIRE(unused != nullptr);
    tree->setCurrentItem(unused);
    CHECK(removeButton->isEnabled());
    CHECK(renameButton->isEnabled());

    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_NEW"), {20.0, -10.0})});
    drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* created = childByText(drawingGroup, QStringLiteral("VENDOR_NEW"));
    REQUIRE(created != nullptr);
    tree->setCurrentItem(created);
    CHECK(removeButton->isEnabled());
    CHECK(renameButton->isEnabled());
}

TEST_CASE("Remove drops a pending entry or marks a table entry for removal",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    SECTION("a table entry disappears and stays out of a saved DXF") {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        CHECK(dialog.removeLineType(QStringLiteral("VENDOR_TAB")));
        auto* tree = dialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
        REQUIRE(tree != nullptr);
        CHECK(childByText(tree->topLevelItem(0), QStringLiteral("VENDOR_TAB")) == nullptr);
        pressOk(dialog);
        CHECK(graphic.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);

        QTemporaryDir dir;
        REQUIRE(dir.isValid());
        RS_Graphic reloaded;
        saveAndReload(graphic, dir.filePath(QStringLiteral("removed.dxf")), reloaded);
        CHECK(reloaded.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);
    }
    SECTION("a pending new entry is dropped") {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_NEW"), {20.0, -10.0})});
        CHECK(dialog.removeLineType(QStringLiteral("VENDOR_NEW")));
        CHECK_FALSE(dialog.hasPendingLineTypes());
        pressOk(dialog);
        CHECK(graphic.findLineType(QStringLiteral("VENDOR_NEW")) == nullptr);
    }
    SECTION("a removed name can be created again") {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        REQUIRE(dialog.removeLineType(QStringLiteral("VENDOR_TAB")));
        pressOk(dialog);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {30.0, -15.0},
                                                 QStringLiteral("Back again"))});
        pressOk(dialog);
        const LC_LineType* added = graphic.findLineType(QStringLiteral("VENDOR_TAB"));
        REQUIRE(added != nullptr);
        CHECK(added->pattern == std::vector<double>{30.0, -15.0});
    }
}

TEST_CASE("Rename refuses bad, built-in, held, spelling-only and used names",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_USED"), {5.0, -5.0});
    addUsedLineType(graphic, QStringLiteral("VENDOR_USED"));
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);

    QString error;
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QString(), &error));
    CHECK(error == QStringLiteral("Enter a name."));
    error.clear();
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("DASHED"), &error));
    CHECK(error == QStringLiteral("LibreCAD has a built-in line type of that name."));
    error.clear();
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_DOT"), &error));
    CHECK(error == QStringLiteral("The drawing already has a line type of that name."));
    error.clear();
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("vendor_tab"), &error));
    CHECK(error == QStringLiteral("The drawing already has a line type of that name."));
    error.clear();
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("BAD:NAME"), &error));
    CHECK(error == QStringLiteral("A name cannot hold any of these characters: <>/\\\":;?*|,=`"));
    CHECK_FALSE(dialog.renameLineType(QStringLiteral("VENDOR_USED"), QStringLiteral("VENDOR_MOVED"), &error));
}

TEST_CASE("Rename moves a table entry and it survives a saved DXF",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0},
                QStringLiteral("Tab marks"));
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_MOVED"),
                                  nullptr));
    const std::vector<LC_LineType> rows = dialog.drawingLineTypes();
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().name == QStringLiteral("VENDOR_MOVED"));
    pressOk(dialog);
    const LC_LineType* moved = graphic.findLineType(QStringLiteral("VENDOR_MOVED"));
    REQUIRE(moved != nullptr);
    CHECK(moved->pattern == std::vector<double>{10.0, -5.0});
    CHECK(graphic.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic reloaded;
    saveAndReload(graphic, dir.filePath(QStringLiteral("renamed.dxf")), reloaded);
    const LC_LineType* saved = reloaded.findLineType(QStringLiteral("VENDOR_MOVED"));
    REQUIRE(saved != nullptr);
    CHECK(saved->pattern == std::vector<double>{10.0, -5.0});
    CHECK(reloaded.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);
}

TEST_CASE("Rename works on a pending entry and through a chain",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_NEW"), {20.0, -10.0})});
    REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_NEW"), QStringLiteral("VENDOR_MOVED"),
                                  nullptr));
    pressOk(dialog);
    CHECK(graphic.findLineType(QStringLiteral("VENDOR_NEW")) == nullptr);
    const LC_LineType* moved = graphic.findLineType(QStringLiteral("VENDOR_MOVED"));
    REQUIRE(moved != nullptr);
    CHECK(moved->pattern == std::vector<double>{20.0, -10.0});

    RS_Graphic chainGraphic;
    chainGraphic.initForNewDocument();
    addLineType(chainGraphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    QG_DlgOptionsDrawing chain;
    chain.setGraphic(&chainGraphic);
    REQUIRE(chain.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_B"),
                                 nullptr));
    REQUIRE(chain.renameLineType(QStringLiteral("VENDOR_B"), QStringLiteral("VENDOR_C"),
                                 nullptr));
    pressOk(chain);
    CHECK(chainGraphic.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);
    CHECK(chainGraphic.findLineType(QStringLiteral("VENDOR_C")) != nullptr);
}

TEST_CASE("Edit and Rename keep the new name and the edited definition",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    SECTION("rename then edit") {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_B"),
                                      nullptr));
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_B"), {40.0, -20.0},
                                                 QStringLiteral("Edited after rename"))});
        pressOk(dialog);
        const LC_LineType* entry = graphic.findLineType(QStringLiteral("VENDOR_B"));
        REQUIRE(entry != nullptr);
        CHECK(entry->pattern == std::vector<double>{40.0, -20.0});
        CHECK(entry->description == QStringLiteral("Edited after rename"));
    }
    SECTION("edit then rename") {
        RS_Graphic graphic;
        graphic.initForNewDocument();
        addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
        QG_DlgOptionsDrawing dialog;
        dialog.setGraphic(&graphic);
        dialog.loadLineTypeEntries({pendingEntry(QStringLiteral("VENDOR_TAB"), {50.0, -25.0},
                                                 QStringLiteral("Edited before rename"))});
        REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_C"),
                                      nullptr));
        pressOk(dialog);
        CHECK(graphic.findLineType(QStringLiteral("VENDOR_TAB")) == nullptr);
        const LC_LineType* entry = graphic.findLineType(QStringLiteral("VENDOR_C"));
        REQUIRE(entry != nullptr);
        CHECK(entry->pattern == std::vector<double>{50.0, -25.0});
        CHECK(entry->description == QStringLiteral("Edited before rename"));
    }
}

TEST_CASE("The export and load views follow removals and renames",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_OLD"), {20.0, -10.0});
    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    REQUIRE(dialog.removeLineType(QStringLiteral("VENDOR_TAB")));
    REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_OLD"), QStringLiteral("VENDOR_NEW"),
                                  nullptr));
    const std::vector<LC_LineType> rows = dialog.drawingLineTypes();
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().name == QStringLiteral("VENDOR_NEW"));

    LC_DlgExportLineTypes exportDialog(nullptr, rows, RS2::Millimeter);
    auto* exportTree = exportDialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(exportTree != nullptr);
    REQUIRE(exportTree->topLevelItemCount() == 1);
    CHECK(exportTree->topLevelItem(0)->text(0) == QStringLiteral("VENDOR_NEW"));

    QSet<QString> keys;
    for (const LC_LineType& row : rows) {
        keys.insert(row.key());
    }
    const QByteArray data("*VENDOR_TAB\nA,10,-5\n*VENDOR_OLD\nA,20,-10\n*VENDOR_NEW\nA,30,-15\n");
    LC_DlgLoadLineTypes loadDialog(nullptr, QStringLiteral("/tmp/vendor.lin"), data, nullptr,
                                   keys, RS2::Millimeter);
    auto* loadTree = loadDialog.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(loadTree != nullptr);
    QTreeWidgetItem* newGroup = groupByText(loadTree, QStringLiteral("New"));
    QTreeWidgetItem* knownGroup = groupByText(loadTree, QStringLiteral("Already in this drawing"));
    REQUIRE(newGroup != nullptr);
    REQUIRE(knownGroup != nullptr);
    CHECK(childByText(newGroup, QStringLiteral("VENDOR_TAB")) != nullptr);
    CHECK(childByText(newGroup, QStringLiteral("VENDOR_OLD")) != nullptr);
    CHECK(childByText(knownGroup, QStringLiteral("VENDOR_NEW")) != nullptr);
    CHECK(childByText(knownGroup, QStringLiteral("VENDOR_OLD")) == nullptr);
}

TEST_CASE("Renames that hand a name on apply whatever their order", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_A"), {10.0, -5.0}, QStringLiteral("First"));
    addLineType(graphic, QStringLiteral("VENDOR_B"), {20.0, -10.0}, QStringLiteral("Second"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    QString error;
    REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_B"), QStringLiteral("VENDOR_C"), &error));
    REQUIRE(dialog.renameLineType(QStringLiteral("VENDOR_A"), QStringLiteral("VENDOR_B"), &error));
    pressOk(dialog);

    const LC_LineType* b = graphic.findLineType(QStringLiteral("VENDOR_B"));
    const LC_LineType* c = graphic.findLineType(QStringLiteral("VENDOR_C"));
    REQUIRE(b != nullptr);
    REQUIRE(c != nullptr);
    CHECK(b->description == QStringLiteral("First"));
    CHECK(c->description == QStringLiteral("Second"));
    CHECK(graphic.findLineType(QStringLiteral("VENDOR_A")) == nullptr);
}


TEST_CASE("The action's tab index names the Dimensions page",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QG_DlgOptionsDrawing dialog;
    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("tabWidget"));
    REQUIRE(tabs != nullptr);
    QWidget* page = tabs->widget(QG_DlgOptionsDrawing::kDimensionsTabIndex);
    REQUIRE(page != nullptr);
    CHECK(page == dialog.findChild<QWidget*>(QStringLiteral("tabDims")));

    dialog.showInitialTab(QG_DlgOptionsDrawing::kDimensionsTabIndex);
    CHECK(tabs->currentWidget() == page);
}

TEST_CASE("The action's tab index names the Line Types page",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QG_DlgOptionsDrawing dialog;
    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("tabWidget"));
    REQUIRE(tabs != nullptr);
    QWidget* page = tabs->widget(QG_DlgOptionsDrawing::kLineTypesTabIndex);
    REQUIRE(page != nullptr);
    CHECK(page == dialog.findChild<QWidget*>(QStringLiteral("tabLineTypes")));
    CHECK(tabs->currentIndex() != QG_DlgOptionsDrawing::kLineTypesTabIndex);

    dialog.showInitialTab(QG_DlgOptionsDrawing::kLineTypesTabIndex);
    CHECK(tabs->currentIndex() == QG_DlgOptionsDrawing::kLineTypesTabIndex);
}
