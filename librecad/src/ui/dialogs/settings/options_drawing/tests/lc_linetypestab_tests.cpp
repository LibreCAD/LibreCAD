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

#include <cmath>
#include <utility>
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
#include "lc_linetypenames.h"
#include "qg_dlgoptionsdrawing.h"
#include "qg_linetypebox.h"
#include "rs.h"
#include "rs_graphic.h"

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
