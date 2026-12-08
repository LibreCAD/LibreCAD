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

// The dimension style manager offers the drawing's line types beside the
// built-ins, keeps a style's own spelling when it opens, writes a drawing row
// back as a name, and hands the drawing's line types to its preview.

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolButton>

#include "dxf_format.h"
#include "lc_actiontestsupport.h"
#include "lc_dimstyle.h"
#include "lc_dimstylepreviewgraphicview.h"
#include "lc_dlg_dimension.h"
#include "lc_dlgdimstylemanager.h"
#include "lc_linetype.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "qg_graphicview.h"
#include "qg_linetypebox.h"
#include "rs_dimlinear.h"
#include "rs_graphic.h"

namespace {

const std::vector<double> redefinedDashPattern{64.0, -32.0};
constexpr double drawingLineTypeScale = 2.75;

// An imported record as the filter will make it from an LTYPE entry.
void addLineType(RS_Graphic& graphic, const QString& name, const std::vector<double>& pattern) {
    auto* entry = new LC_LineType(name);
    entry->pattern = pattern;
    entry->origin = LC_LineType::Origin::Imported;
    entry->hasImportedRecord = true;
    graphic.addLineType(entry);
}

void addVendorLineTypes(RS_Graphic& graphic) {
    addLineType(graphic, QStringLiteral("VENDOR_TAB"), {10.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_DOT"), {0.0, -5.0});
    addLineType(graphic, QStringLiteral("VENDOR_DASHDOT"), {20.0, -5.0, 0.0, -5.0});
}

void redefineDashLine(RS_Graphic& graphic) {
    addLineType(graphic, QStringLiteral("DASHED"), redefinedDashPattern);
    graphic.addVariable(QStringLiteral("$LTSCALE"), drawingLineTypeScale, DXF_FORMAT_GC_LTScale);
}

// A style whose dimension line names VENDOR_TAB, whose first extension line
// names VENDOR_DOT and whose second extension line carries no name.
void fillVendorStyle(LC_DimStyle& style) {
    style.dimensionLine()->setLineType(QStringLiteral("VENDOR_TAB"));
    style.extensionLine()->setLineTypeFirst(QStringLiteral("VENDOR_DOT"));
    style.extensionLine()->setLineTypeSecond(QString());
}

QG_LineTypeBox* lineTypeBox(LC_DlgDimStyleManager& manager, const char* name) {
    return manager.findChild<QG_LineTypeBox*>(QString::fromLatin1(name));
}

int chooseRow(QG_LineTypeBox& combo, const QString& text) {
    const int row = combo.findText(text);
    if (row >= 0) {
        combo.setCurrentIndex(row);
        emit combo.activated(row);
    }
    return row;
}

const RS_Graphic* previewGraphicOf(const QWidget& dialog) {
    // The preview class carries no Q_OBJECT of its own; find it through its base.
    for (auto* view : dialog.findChildren<QG_GraphicView*>()) {
        if (auto* preview = dynamic_cast<LC_DimStylePreviewGraphicView*>(view)) {
            return preview->getGraphic();
        }
    }
    return nullptr;
}

void checkPreviewDashLine(const RS_Graphic& graphic) {
    const auto* dashed = graphic.findLineType(QStringLiteral("DASHED"));
    REQUIRE(dashed != nullptr);
    CHECK(dashed->pattern == redefinedDashPattern);
    CHECK(graphic.getVariableDouble(QStringLiteral("$LTSCALE"), 1.0) == drawingLineTypeScale);
}

} // namespace

TEST_CASE("The dimension style manager shows a style's drawing line types",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addVendorLineTypes(graphic);

    LC_DimStyle style(QStringLiteral("VENDOR_STYLE"));
    fillVendorStyle(style);
    const QString dimLineRaw = style.dimensionLine()->lineTypeName();
    const QString extLine1Raw = style.extensionLine()->lineTypeFirstRaw();
    const QString extLine2Raw = style.extensionLine()->lineTypeSecondRaw();

    LC_DlgDimStyleManager manager(nullptr, &style, &graphic, RS2::EntityDimLinear);
    QG_LineTypeBox* dimLine = lineTypeBox(manager, "cbDimLineLineType");
    QG_LineTypeBox* extLine1 = lineTypeBox(manager, "cbExtLineType1");
    QG_LineTypeBox* extLine2 = lineTypeBox(manager, "cbExtLineType2");
    REQUIRE(dimLine != nullptr);
    REQUIRE(extLine1 != nullptr);
    REQUIRE(extLine2 != nullptr);

    CHECK(dimLine->currentText() == QStringLiteral("VENDOR_TAB"));
    CHECK(extLine1->currentText() == QStringLiteral("VENDOR_DOT"));
    CHECK(extLine2->currentText() == QStringLiteral("By Layer"));

    // Filling happens before the handlers are connected, so opening rewrites nothing.
    CHECK(style.dimensionLine()->lineTypeName() == dimLineRaw);
    CHECK(style.dimensionLine()->lineType() == LC_LineTypeNames::nameToLineType(dimLineRaw));
    CHECK(style.extensionLine()->lineTypeFirstRaw() == extLine1Raw);
    CHECK(style.extensionLine()->lineTypeFirst() == LC_LineTypeNames::nameToLineType(extLine1Raw));
    CHECK(style.extensionLine()->lineTypeSecondRaw() == extLine2Raw);
}

TEST_CASE("The dimension style manager writes a chosen drawing line type by name",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addVendorLineTypes(graphic);

    LC_DimStyle style(QStringLiteral("VENDOR_STYLE"));
    fillVendorStyle(style);

    LC_DlgDimStyleManager manager(nullptr, &style, &graphic, RS2::EntityDimLinear);
    QG_LineTypeBox* dimLine = lineTypeBox(manager, "cbDimLineLineType");
    QG_LineTypeBox* extLine1 = lineTypeBox(manager, "cbExtLineType1");
    QG_LineTypeBox* extLine2 = lineTypeBox(manager, "cbExtLineType2");
    REQUIRE(dimLine != nullptr);
    REQUIRE(extLine1 != nullptr);
    REQUIRE(extLine2 != nullptr);

    REQUIRE(chooseRow(*dimLine, QStringLiteral("VENDOR_DASHDOT")) >= 0);
    CHECK(style.dimensionLine()->lineTypeName() == QStringLiteral("VENDOR_DASHDOT"));
    CHECK(style.dimensionLine()->lineType() == LC_LineTypeNames::nameToLineType(QStringLiteral("VENDOR_DASHDOT")));

    // A built-in row still writes what the enum setter writes today.
    REQUIRE(chooseRow(*extLine1, QStringLiteral("Dash")) >= 0);
    CHECK(style.extensionLine()->lineTypeFirst() == RS2::DashLine);
    CHECK(style.extensionLine()->lineTypeFirstRaw() == LC_LineTypeNames::lineTypeToName(RS2::DashLine));

    CHECK(style.extensionLine()->lineTypeSecondRaw().isEmpty());
}

TEST_CASE("The dimension style manager keeps a line type the drawing lacks",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addVendorLineTypes(graphic);

    LC_DimStyle style(QStringLiteral("VENDOR_STYLE"));
    style.dimensionLine()->setLineType(QStringLiteral("VENDOR_GONE"));

    LC_DlgDimStyleManager manager(nullptr, &style, &graphic, RS2::EntityDimLinear);
    QG_LineTypeBox* dimLine = lineTypeBox(manager, "cbDimLineLineType");
    REQUIRE(dimLine != nullptr);
    // A missing name gets the combo's temporary row, not a built-in row.
    CHECK(dimLine->currentText().startsWith(QStringLiteral("VENDOR_GONE")));
    CHECK(dimLine->currentText() != QStringLiteral("VENDOR_GONE"));
    CHECK(style.dimensionLine()->lineTypeName() == QStringLiteral("VENDOR_GONE"));
}

TEST_CASE("The dimension style preview takes the drawing's line types",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addVendorLineTypes(graphic);
    redefineDashLine(graphic);

    LC_DimStyle style(QStringLiteral("VENDOR_STYLE"));
    fillVendorStyle(style);

    LC_DlgDimStyleManager manager(nullptr, &style, &graphic, RS2::EntityDimLinear);
    const auto* previewGraphic = previewGraphicOf(manager);
    REQUIRE(previewGraphic != nullptr);
    REQUIRE(previewGraphic->count() > 0);

    const auto* entry = previewGraphic->findLineType(QStringLiteral("VENDOR_TAB"));
    REQUIRE(entry != nullptr);
    CHECK(entry->pattern == std::vector<double>{10.0, -5.0});
    checkPreviewDashLine(*previewGraphic);
}

TEST_CASE("An entity dimension override can select Continuous over inherited drawing line types",
          "[gui][linetype][dialog]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    addVendorLineTypes(graphic);
    redefineDashLine(graphic);

    const QString styleName = QStringLiteral("VENDOR_STYLE");
    auto* baseStyle = new LC_DimStyle(styleName);
    fillVendorStyle(*baseStyle);
    baseStyle->extensionLine()->setLineTypeSecond(QStringLiteral("VENDOR_DASHDOT"));
    graphic.addDimStyle(baseStyle);
    graphic.setDefaultDimStyleName(styleName);
    REQUIRE(baseStyle->dimensionLine()->lineType() == RS2::SolidLine);
    REQUIRE(baseStyle->extensionLine()->lineTypeFirst() == RS2::SolidLine);
    REQUIRE(baseStyle->extensionLine()->lineTypeSecond() == RS2::SolidLine);

    RS_DimensionData data;
    data.definitionPoint = RS_Vector{0.0, 10.0};
    data.middleOfText = RS_Vector{5.0, 10.0};
    data.style = styleName;
    RS_DimLinear dimension(&graphic, data, RS_DimLinearData(RS_Vector{0.0, 0.0}, RS_Vector{10.0, 0.0}, 0.0, 0.0));
    dimension.setLayer(QStringLiteral("0"));
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    LC_DlgDimension dialog(nullptr, view.getViewPort(), &dimension);

    const auto* previewGraphic = previewGraphicOf(dialog);
    REQUIRE(previewGraphic != nullptr);
    checkPreviewDashLine(*previewGraphic);

    auto* newOverride = dialog.findChild<QToolButton*>(QStringLiteral("tbDimNew"));
    REQUIRE(newOverride != nullptr);
    REQUIRE(newOverride->isEnabled());
    QStringList initialLineTypes;
    int changedRows = 0;
    QTimer chooseLineTypes;
    QObject::connect(&chooseLineTypes, &QTimer::timeout, &dialog, [&] {
        auto* manager = qobject_cast<LC_DlgDimStyleManager*>(QApplication::activeModalWidget());
        if (manager == nullptr) {
            return;
        }
        chooseLineTypes.stop();
        for (const char* name : {"cbDimLineLineType", "cbExtLineType1", "cbExtLineType2"}) {
            if (auto* box = lineTypeBox(*manager, name)) {
                initialLineTypes.append(box->currentText());
                changedRows += chooseRow(*box, QStringLiteral("Continuous")) >= 0;
            }
        }
        manager->accept();
    });
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, &dialog, [&dialog] {
        if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            modal->reject();
        }
        else if (auto* manager = dialog.findChild<LC_DlgDimStyleManager*>()) {
            manager->reject();
        }
    });
    chooseLineTypes.start(10);
    watchdog.start(10000);
    newOverride->click();
    chooseLineTypes.stop();
    watchdog.stop();
    CHECK(initialLineTypes == QStringList{QStringLiteral("VENDOR_TAB"), QStringLiteral("VENDOR_DOT"),
                                         QStringLiteral("VENDOR_DASHDOT")});
    REQUIRE(changedRows == 3);
    dialog.updateEntity();

    CHECK(dimension.getStyle() == styleName);
    REQUIRE(dimension.getDimStyleOverride() != nullptr);
    const std::unique_ptr<LC_DimStyle> effectiveStyle{dimension.getEffectiveDimStyle()};
    REQUIRE(effectiveStyle != nullptr);
    const QString continuous = LC_LineTypeNames::lineTypeToName(RS2::SolidLine);
    CHECK(effectiveStyle->dimensionLine()->lineTypeName() == continuous);
    CHECK(effectiveStyle->extensionLine()->lineTypeFirstRaw() == continuous);
    CHECK(effectiveStyle->extensionLine()->lineTypeSecondRaw() == continuous);
}
