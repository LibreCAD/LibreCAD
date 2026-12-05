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

// Drawing Preferences lists the drawing's line types as they are: the ones the
// drawing defines first, the built-ins it leaves alone second, each with its
// own picture.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVariant>
#include <QWidget>

#include "lc_actiontestsupport.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "lc_linetypestab.h"
#include "qg_dlgoptionsdrawing.h"
#include "qg_linetypebox.h"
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

struct LitRun {
    int start;
    int length;
};

qreal pixelRatio(const QImage& image) {
    return image.devicePixelRatio() > 0.0 ? image.devicePixelRatio() : 1.0;
}

void skipUnlessWholePixelRatio(const QImage& image) {
    const qreal ratio = pixelRatio(image);
    if (std::abs(ratio - qRound(ratio)) > 0.001) {
        SKIP("the picture is not drawn in whole device pixels");
    }
}

int logicalWidth(const QImage& image) {
    return qRound(image.width() / pixelRatio(image));
}

std::vector<LitRun> litRuns(const QImage& image) {
    const qreal ratio = pixelRatio(image);
    std::vector<LitRun> runs;
    const int y = image.height() / 2;
    int x = 0;
    while (x < image.width()) {
        while (x < image.width() && image.pixelColor(x, y).alpha() <= 32) {
            ++x;
        }
        const int start = x;
        while (x < image.width() && image.pixelColor(x, y).alpha() > 32) {
            ++x;
        }
        if (x > start) {
            const int logicalStart = qRound(start / ratio);
            const int logicalEnd = qRound(x / ratio);
            runs.push_back({logicalStart, logicalEnd - logicalStart});
        }
    }
    return runs;
}

QImage iconImage(const QIcon& icon, const QSize& size) {
    return icon.pixmap(size).toImage().convertToFormat(QImage::Format_ARGB32);
}

QTreeWidget* lineTypesTree(QWidget& widget) {
    auto* tab = widget.findChild<LC_LineTypesTab*>();
    REQUIRE(tab != nullptr);
    auto* tree = tab->findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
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

std::vector<LC_LineType> builtInEntriesOf(const LC_LineTypeList& list) {
    std::vector<LC_LineType> result;
    for (unsigned i = 0; i < list.count(); ++i) {
        const LC_LineType* entry = list.at(i);
        if (entry == nullptr || QG_LineTypeBox::isDrawingEntry(*entry)) {
            continue;
        }
        const RS2::LineType type = LC_LineTypeNames::nameToLineType(entry->name);
        if (type != RS2::LineByLayer && type != RS2::LineByBlock) {
            result.push_back(*entry);
        }
    }
    return result;
}

} // namespace

TEST_CASE("Drawing Preferences shows a line types tab after Dimensions",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QG_DlgOptionsDrawing dialog;

    auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("tabWidget"));
    REQUIRE(tabs != nullptr);
    auto* unitsPage = dialog.findChild<QWidget*>(QStringLiteral("tabUnits"));
    auto* gridPage = dialog.findChild<QWidget*>(QStringLiteral("tabGrid"));
    auto* dimsPage = dialog.findChild<QWidget*>(QStringLiteral("tabDims"));
    REQUIRE(unitsPage != nullptr);
    REQUIRE(gridPage != nullptr);
    REQUIRE(dimsPage != nullptr);

    CHECK(tabs->indexOf(unitsPage) == 1);
    CHECK(tabs->indexOf(gridPage) == 2);
    CHECK(tabs->indexOf(dimsPage) == 3);
    CHECK(tabs->widget(3) == dimsPage);

    const int lineTypesIndex = tabs->indexOf(dimsPage) + 1;
    REQUIRE(lineTypesIndex > 0);
    auto* lineTypesPage = qobject_cast<LC_LineTypesTab*>(tabs->widget(lineTypesIndex));
    CHECK(lineTypesPage != nullptr);
    CHECK(tabs->tabText(lineTypesIndex) == QStringLiteral("&Line Types"));
}

TEST_CASE("The line types tab lists the drawing's line types and the built-ins",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks"));
    addLineType(graphic, QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0});
    addLineType(graphic, QStringLiteral("DASHED"), {25.0, -10.0});

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    QTreeWidget* tree = lineTypesTree(dialog);

    REQUIRE(tree->topLevelItemCount() == 2);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* builtInGroup = tree->topLevelItem(1);
    CHECK(drawingGroup->text(0) == QStringLiteral("This drawing"));
    CHECK(builtInGroup->text(0) == QStringLiteral("Built-in"));

    REQUIRE(drawingGroup->childCount() == 3);
    CHECK(drawingGroup->child(0)->text(0) == QStringLiteral("DASHED"));
    CHECK(drawingGroup->child(1)->text(0) == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(drawingGroup->child(2)->text(0) == QStringLiteral("VENDOR_TAB"));
    CHECK(drawingGroup->child(0)->text(2).isEmpty());
    CHECK(drawingGroup->child(1)->text(2).isEmpty());
    CHECK(drawingGroup->child(2)->text(2) == QStringLiteral("Tab marks"));

    const std::vector<LC_LineType> expected = builtInEntriesOf(graphic.getLineTypeList());
    REQUIRE(builtInGroup->childCount() == static_cast<int>(expected.size()));
    for (int i = 0; i < builtInGroup->childCount(); ++i) {
        CHECK(builtInGroup->child(i)->text(0) == expected.at(static_cast<std::size_t>(i)).name);
    }
    REQUIRE(builtInGroup->childCount() > 0);
    CHECK(builtInGroup->child(0)->text(0) == QStringLiteral("CONTINUOUS"));
    CHECK(childByText(builtInGroup, QStringLiteral("DASHED")) == nullptr);
    CHECK(childByText(builtInGroup, QStringLiteral("VENDOR_TAB")) == nullptr);
    CHECK(childByText(builtInGroup, QStringLiteral("VENDOR_DASHDOT")) == nullptr);
}

TEST_CASE("Line type rows have the selection and edit behavior of a list",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    QTreeWidget* tree = lineTypesTree(dialog);
    REQUIRE(tree->topLevelItemCount() == 2);

    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* group = tree->topLevelItem(i);
        CHECK((group->flags() & Qt::ItemIsSelectable) == 0);
        CHECK((group->flags() & Qt::ItemIsEditable) == 0);
        CHECK(tree->isFirstColumnSpanned(tree->indexOfTopLevelItem(group), QModelIndex()));
    }

    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    REQUIRE(drawingGroup->childCount() == 1);
    QTreeWidgetItem* entry = drawingGroup->child(0);
    CHECK((entry->flags() & Qt::ItemIsSelectable) != 0);
    CHECK((entry->flags() & Qt::ItemIsEditable) == 0);
    CHECK(entry->data(0, Qt::UserRole).toString() == QStringLiteral("VENDOR_TAB"));
}

TEST_CASE("A millimeter drawing shows line types at full size", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0}, QStringLiteral("Tab marks"));

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    QTreeWidget* tree = lineTypesTree(dialog);
    REQUIRE(tree->topLevelItemCount() == 2);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* builtInGroup = tree->topLevelItem(1);

    const QSize iconSize = tree->iconSize();
    QTreeWidgetItem* tabItem = childByText(drawingGroup, QStringLiteral("VENDOR_TAB"));
    REQUIRE(tabItem != nullptr);
    const QImage tabImage = iconImage(tabItem->icon(1), iconSize);
    skipUnlessWholePixelRatio(tabImage);
    const std::vector<LitRun> tabRuns = litRuns(tabImage);
    REQUIRE(!tabRuns.empty());
    CHECK(tabRuns.front().start == 0);
    CHECK(std::abs(tabRuns.front().length - 10) <= 1);

    const QStringList sizes = {QStringLiteral("DASHED2"), QStringLiteral("DASHED"),
                               QStringLiteral("DASHEDX2")};
    int previousLength = -1;
    for (const QString& name : sizes) {
        QTreeWidgetItem* item = childByText(builtInGroup, name);
        INFO("built-in row: " << name.toStdString());
        REQUIRE(item != nullptr);
        const QImage image = iconImage(item->icon(1), iconSize);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(!runs.empty());
        CHECK(runs.front().start == 0);
        CHECK(runs.front().length > previousLength);
        previousLength = runs.front().length;
    }

    QTreeWidgetItem* continuousItem = builtInGroup->child(0);
    REQUIRE(continuousItem != nullptr);
    CHECK(continuousItem->text(0) == QStringLiteral("CONTINUOUS"));
    const QImage continuousImage = iconImage(continuousItem->icon(1), iconSize);
    skipUnlessWholePixelRatio(continuousImage);
    const std::vector<LitRun> continuousRuns = litRuns(continuousImage);
    REQUIRE(continuousRuns.size() == 1);
    CHECK(continuousRuns.front().start == 0);
    CHECK(continuousRuns.front().length == logicalWidth(continuousImage));
}

TEST_CASE("A redefined built-in shows its own dashes", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    addLineType(graphic, QStringLiteral("DASHED"), {25.0, -10.0});

    QG_DlgOptionsDrawing dialog;
    dialog.setGraphic(&graphic);
    QTreeWidget* tree = lineTypesTree(dialog);
    QTreeWidgetItem* drawingGroup = tree->topLevelItem(0);
    QTreeWidgetItem* dashedItem = childByText(drawingGroup, QStringLiteral("DASHED"));
    REQUIRE(dashedItem != nullptr);

    const QSize iconSize = tree->iconSize();
    const QImage dashedImage = iconImage(dashedItem->icon(1), iconSize);
    skipUnlessWholePixelRatio(dashedImage);
    const LC_LineTypeNames::BuiltinMetric* seed =
        LC_LineTypeNames::builtinMetric(RS2::DashLine);
    REQUIRE(seed != nullptr);
    const QImage seedImage = iconImage(
        QG_LineTypeBox::patternIcon(seed->pattern, 96.0 / 100.0, iconSize,
                                    pixelRatio(dashedImage), dialog.palette()),
        iconSize);
    CHECK(dashedImage != seedImage);
}

TEST_CASE("An inch drawing shows the same line type in its own units",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic inchGraphic;
    inchGraphic.initForNewDocument();
    inchGraphic.setUnit(RS2::Inch);
    addLineType(inchGraphic, QStringLiteral("VENDOR_TAB"), {0.5, -0.25});
    QG_DlgOptionsDrawing inchDialog;
    inchDialog.setGraphic(&inchGraphic);
    QTreeWidget* inchTree = lineTypesTree(inchDialog);
    QTreeWidgetItem* inchItem =
        childByText(inchTree->topLevelItem(0), QStringLiteral("VENDOR_TAB"));
    REQUIRE(inchItem != nullptr);
    const QImage inchImage = iconImage(inchItem->icon(1), inchTree->iconSize());
    skipUnlessWholePixelRatio(inchImage);
    const std::vector<LitRun> inchRuns = litRuns(inchImage);
    REQUIRE(!inchRuns.empty());
    const double expected = 0.5 * 96.0 / (100.0 / 25.4);
    CHECK(inchRuns.front().start == 0);
    CHECK(std::abs(inchRuns.front().length - expected) <= 1.0);

    RS_Graphic noneGraphic;
    noneGraphic.initForNewDocument();
    noneGraphic.setUnit(RS2::None);
    addLineType(noneGraphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    QG_DlgOptionsDrawing noneDialog;
    noneDialog.setGraphic(&noneGraphic);
    QTreeWidget* noneTree = lineTypesTree(noneDialog);
    QTreeWidgetItem* noneItem =
        childByText(noneTree->topLevelItem(0), QStringLiteral("VENDOR_TAB"));
    REQUIRE(noneItem != nullptr);
    const QImage noneImage = iconImage(noneItem->icon(1), noneTree->iconSize());
    skipUnlessWholePixelRatio(noneImage);
    const std::vector<LitRun> noneRuns = litRuns(noneImage);
    REQUIRE(!noneRuns.empty());
    CHECK(noneRuns.front().length == 10);
}

TEST_CASE("patternIcon lays out dashes at a physical scale", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    QWidget widget;
    const QSize iconSize(96, 14);
    const qreal ratio = widget.devicePixelRatioF();
    const auto pictureOf = [&widget, &iconSize, ratio](const std::vector<double>& pattern,
                                                       const double pixelsPerUnit) {
        return iconImage(
            QG_LineTypeBox::patternIcon(pattern, pixelsPerUnit, iconSize, ratio,
                                        widget.palette()),
            iconSize);
    };

    SECTION("a period that fits the width") {
        const QImage image = pictureOf({10.0, -5.0}, 2.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        // The dash the right edge would cut at 90 is left out.
        REQUIRE(runs.size() == 3);
        CHECK(runs.at(0).start == 0);
        CHECK(runs.at(0).length == 20);
        CHECK(runs.at(1).start == 30);
        CHECK(runs.at(1).length == 20);
        CHECK(runs.at(2).start == 60);
        CHECK(runs.at(2).length == 20);

        const qreal imageRatio = pixelRatio(image);
        const int middleColumn = qRound(3.0 * imageRatio);
        int firstLit = image.height();
        int lastLit = -1;
        for (int y = 0; y < image.height(); ++y) {
            if (image.pixelColor(middleColumn, y).alpha() > 32) {
                firstLit = std::min(firstLit, y);
                lastLit = std::max(lastLit, y);
            }
        }
        REQUIRE(lastLit >= firstLit);
        CHECK(lastLit - firstLit + 1 == qRound(3.0 * imageRatio));
        CHECK(qRound(firstLit / imageRatio) == (iconSize.height() - 3) / 2);
    }

    SECTION("a period wider than the width") {
        const QImage image = pictureOf({100.0, -50.0}, 2.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().start == 0);
        CHECK(runs.front().length == 64);
    }

    SECTION("a dash the right edge would cut does not read as a dot") {
        // One period takes 92 of the 96 pixels: the next dash would show as a
        // 4-pixel piece.
        const QImage image = pictureOf({64.0, -32.0}, 0.96);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().start == 0);
        CHECK(runs.front().length == 61);
    }

    SECTION("a pattern smaller than the minimum segment") {
        const QImage image = pictureOf({0.1, -0.1}, 2.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(!runs.empty());
        for (const LitRun& run : runs) {
            CHECK(run.length == 3);
        }
        CHECK(runs.front().start == 0);
    }

    SECTION("minimum widths do not push the first period's dot out of the sample") {
        const QImage image = pictureOf({94.0, -1.0, 0.0, -1.0}, 1.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 2);
        CHECK(runs.at(0).start == 0);
        CHECK(runs.at(0).length == 87);
        CHECK(runs.at(1).start == 90);
        CHECK(runs.at(1).length == 3);
    }

    SECTION("a period too dense to fit shows complete elements at its start") {
        std::vector<double> pattern;
        for (int i = 0; i < 32; ++i) {
            pattern.push_back(1.0);
            pattern.push_back(-1.0);
        }
        const QImage image = pictureOf(pattern, 2.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 16);
        CHECK(runs.back().start == 90);
        CHECK(runs.back().length == 3);
    }

    SECTION("no scale shows one whole period") {
        const QImage image = pictureOf({10.0, -5.0}, 0.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().start == 0);
        CHECK(runs.front().length == 64);
    }

    SECTION("no scale also fits a subnormal period") {
        const QImage image = pictureOf({1.0e-310, -1.0e-310}, 0.0);
        skipUnlessWholePixelRatio(image);
        const std::vector<LitRun> runs = litRuns(image);
        REQUIRE(runs.size() == 1);
        CHECK(runs.front().start == 0);
        CHECK(runs.front().length == 48);
    }
}

TEST_CASE("The combo list picture keeps its centred drawing area",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});

    QG_LineTypeBox box;
    box.init(&graphic.getLineTypeList(), true, false);
    const int row = box.findText(QStringLiteral("VENDOR_TAB"));
    REQUIRE(row >= 0);
    const QImage image = iconImage(box.itemIcon(row), box.iconSize());
    skipUnlessWholePixelRatio(image);

    const int width = logicalWidth(image);
    const int areaX = (width - 32) / 2;
    const std::vector<LitRun> runs = litRuns(image);
    REQUIRE(!runs.empty());
    for (const LitRun& run : runs) {
        CHECK(run.start >= areaX);
        CHECK(run.start + run.length <= areaX + 32);
    }
}

TEST_CASE("A line types tab without a drawing shows no rows",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    QG_DlgOptionsDrawing dialog;
    QTreeWidget* tree = lineTypesTree(dialog);
    CHECK(tree->topLevelItemCount() == 0);

    dialog.setGraphic(&graphic);
    REQUIRE(tree->topLevelItemCount() > 0);
    dialog.setGraphic(nullptr);
    CHECK(tree->topLevelItemCount() == 0);
}

TEST_CASE("A null list empties a filled line types tab", "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});

    LC_LineTypesTab tab;
    tab.setLineTypeList(&graphic.getLineTypeList(), RS2::Millimeter);
    auto* tree = tab.findChild<QTreeWidget*>(QStringLiteral("twLineTypes"));
    REQUIRE(tree != nullptr);
    CHECK(tree->topLevelItemCount() == 2);

    tab.setLineTypeList(nullptr, RS2::Millimeter);
    CHECK(tree->topLevelItemCount() == 0);
}
