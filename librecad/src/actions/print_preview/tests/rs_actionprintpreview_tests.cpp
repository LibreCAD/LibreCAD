/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 Dongxu Li (github.com/dxli)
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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 * USA.
 * ********************************************************************************
 */

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <memory>

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSettings>
#include <QTemporaryDir>

#include "lc_actioncontext.h"
#include "lc_graphicviewrenderer.h"
#include "lc_print_preview_options_widget.h"
#include "lc_settingguard.h"
#include "rs_actionprintpreview.h"
#include "rs_coordinateevent.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_settings.h"

namespace {

using lc::test::SettingGuard;

QApplication& application() {
    static int argc = 1;
    static char name[] = "librecad-tests";
    static char* argv[] = {name, nullptr};
    static QApplication* app = [] {
        auto* existing = qobject_cast<QApplication*>(QCoreApplication::instance());
        return existing != nullptr ? existing : new QApplication(argc, argv);
    }();
    static bool settingsReady = [] {
        QCoreApplication::setOrganizationName("LibreCAD");
        QCoreApplication::setApplicationName("LibreCAD-tests");
        RS_Settings::init("LibreCAD", "LibreCAD-tests");
        return true;
    }();
    (void)settingsReady;
    return *app;
}

class PrintPreviewTestView final : public RS_GraphicView {
public:
    PrintPreviewTestView() : RS_GraphicView(nullptr) {
        getViewPort()->setSize(getWidth(), getHeight());
        setRenderer(std::make_unique<LC_GraphicViewRenderer>(getViewPort(), this));
    }

    int getWidth() const override { return 640; }
    int getHeight() const override { return 480; }
    void redraw([[maybe_unused]] RS2::RedrawMethod method = RS2::RedrawAll,
                [[maybe_unused]] bool immediately = false) override {}
    void adjustOffsetControls() override {}
    void adjustZoomControls() override {}
    void setMouseCursor([[maybe_unused]] RS2::CursorType cursor) override {}
    void updateGridStatusWidget([[maybe_unused]] QString status) override {}
};

void addTestGeometry(RS_Graphic& graphic) {
    graphic.addEntity(new RS_Line(&graphic, RS_Vector{0.0, 0.0}, RS_Vector{100.0, 100.0}));
    graphic.calculateBorders();
}

} // namespace

TEST_CASE("fixed print preview preserves document scale and placement",
          "[print_preview][issue2741]") {
    (void)application();
    SettingGuard legacyFixed{RS_SETTINGS, "PrintPreview", "PrintScaleFixed"};
    SettingGuard currentFixed{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleFixed"};
    SettingGuard savedScale{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleValue"};
    legacyFixed.set(false);
    currentFixed.set(true);
    savedScale.set(0.125);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addTestGeometry(graphic);
    constexpr double documentScale = 2.5;
    const RS_Vector documentBase{17.0, -9.0};
    graphic.getPlotSettings()->setPaperScale(documentScale);
    graphic.setPaperInsertionBase(documentBase);

    PrintPreviewTestView view;
    view.setDocument(&graphic);
    LC_ActionContext context;
    context.setDocumentAndView(&graphic, &view);
    auto action = std::make_unique<RS_ActionPrintPreview>(&context);
    action->postCreateInit();

    CHECK(action->isPaperScaleFixed());
    CHECK(action->getScale() == Catch::Approx(documentScale));
    CHECK(graphic.getPaperInsertionBase() == documentBase);

    CHECK_FALSE(action->setScale(0.25, false));
    CHECK(action->getScale() == Catch::Approx(documentScale));
    CHECK(graphic.getPaperInsertionBase() == documentBase);
}

TEST_CASE("automatic print preview fits once after loading options",
          "[print_preview][issue2741]") {
    (void)application();
    SettingGuard legacyFixed{RS_SETTINGS, "PrintPreview", "PrintScaleFixed"};
    SettingGuard currentFixed{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleFixed"};
    SettingGuard savedScale{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleValue"};
    legacyFixed.set(true);
    currentFixed.set(false);
    savedScale.set(0.125);

    // The page of a new drawing comes from these two settings. Fitting a
    // drawing to a page of a few millionths of a unit gives a scale that
    // getPaperScale() takes for "no scale" and reports as 1, so the test
    // fixes the page it measures instead of taking whatever is stored.
    SettingGuard unit{RS_SETTINGS, "Defaults", "Unit"};
    SettingGuard paperWidth{RS_SETTINGS, "Print", "PaperSizeX"};
    SettingGuard paperHeight{RS_SETTINGS, "Print", "PaperSizeY"};
    unit.set(QStringLiteral("Millimeter"));
    paperWidth.set(210.0);
    paperHeight.set(297.0);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addTestGeometry(graphic);
    graphic.getPlotSettings()->setPaperScale(2.5);
    graphic.setPaperInsertionBase(RS_Vector{17.0, -9.0});

    const RS_Vector printArea = graphic.getPlotSettings()->getPrintAreaSize(false);
    const double expectedScale = std::min(printArea.x, printArea.y) / 100.0;

    PrintPreviewTestView view;
    view.setDocument(&graphic);
    LC_ActionContext context;
    context.setDocumentAndView(&graphic, &view);
    auto action = std::make_unique<RS_ActionPrintPreview>(&context);
    action->postCreateInit();

    CHECK_FALSE(action->isPaperScaleFixed());
    CHECK(action->getScale() == Catch::Approx(expectedScale));
    CHECK(action->getScale() != Catch::Approx(0.125));
    CHECK(graphic.isModified());
}

TEST_CASE("Scale and page counts follow the printable drawing after Fit", "[print_preview][issue1355]") {
    (void)application();
    SettingGuard fixed{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleFixed"};
    fixed.set(false);
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.setUnit(RS2::Millimeter);
    auto* plot = graphic.getPlotSettings();
    plot->setDrawingPaperSize({100., 100.});
    plot->setMarginsInMm(0., 0., 0., 0.);
    auto* line = new RS_Line(&graphic, RS_Vector{20., 10.}, RS_Vector{120., 60.});
    graphic.addEntity(line);
    auto* guides = new RS_Layer("Guides");
    graphic.addLayer(guides);
    guides->setPrint(false);
    auto* guide = new RS_Line(&graphic, RS_Vector{1020., 910.}, RS_Vector{1120., 960.});
    guide->setLayer(guides);
    graphic.addEntity(guide);
    graphic.calculateBorders();

    PrintPreviewTestView view;
    view.setDocument(&graphic);
    LC_ActionContext context;
    context.setDocumentAndView(&graphic, &view);
    RS_ActionPrintPreview action(&context);
    action.loadOptions();
    REQUIRE(action.getScale() == Catch::Approx(1.));
    const RS_Vector center{70., 35.};
    REQUIRE(graphic.getPaperInsertionBase() + center == RS_Vector(50., 50.));

    SECTION("Fit shows the printable drawing in the middle of the preview") {
        const auto* viewport = view.getViewPort();
        CHECK(viewport->toGuiX(center.x) == Catch::Approx(view.getWidth() / 2.).margin(1.));
        CHECK(viewport->toGuiY(center.y) == Catch::Approx(view.getHeight() / 2.).margin(1.));
    }
    SECTION("Changing scale preserves a manual offset from the page center") {
        graphic.setPaperInsertionBase(graphic.getPaperInsertionBase() + RS_Vector{3., 5.});
        REQUIRE(action.setScale(0.5, false));
        CHECK(graphic.getPaperInsertionBase() + center * action.getScale() == RS_Vector(53., 55.));
    }
    SECTION("Automatic page counts exclude the guide") {
        action.calcPagesNum(true);
        CHECK(action.getPagesNumHorizontal() == 1);
        CHECK(action.getPagesNumVertical() == 1);
    }
    SECTION("Fitting to two pages across") {
        REQUIRE(action.getUnit() != RS2::None);
        action.setPagesNumHorizontal(2);
        CHECK(action.getPagesNumVertical() == 1);
        CHECK(action.getScale() == Catch::Approx(200. / 105.));
    }
    SECTION("Fitting to two pages down") {
        action.setPagesNumVertical(2);
        CHECK(action.getPagesNumHorizontal() == 4);
        CHECK(action.getScale() == Catch::Approx(200. / 55.));
    }
    SECTION("A vertical line needs just one column even after tiling") {
        line->setEndpoint({20., 60.});
        graphic.calculateBorders();
        action.setPagesNum(3, 2);
        action.setPagesNumVertical(2);
        CHECK(action.getPagesNumHorizontal() == 1);
        CHECK(action.getScale() == Catch::Approx(200. / 55.));
    }
    SECTION("A short printable line fits against the axis with a span") {
        SECTION("vertical") {
            line->setEndpoint({20., 10.5});
        }
        SECTION("horizontal") {
            line->setEndpoint({20.5, 10.});
        }
        graphic.calculateBorders();
        action.fit();
        CHECK(action.getScale() == Catch::Approx(200.));
        const RS_Vector midpoint = (line->getStartpoint() + line->getEndpoint()) * 0.5;
        CHECK(graphic.getPaperInsertionBase() + midpoint * action.getScale() == RS_Vector(50., 50.));
    }
    SECTION("Unitless drawings center on the entire tile grid") {
        graphic.setUnit(RS2::None);
        REQUIRE(action.getUnit() == RS2::None);
        plot->setDrawingPaperSize({100., 100.});
        action.setPagesNumHorizontal(2);
        CHECK_FALSE(plot->isBiggerThanPaper({100., 50.}));
        CHECK(graphic.getPaperInsertionBase() + center * action.getScale() == RS_Vector(100., 50.));
    }
    CHECK(graphic.getSize() == RS_Vector(1100., 950.));
}

TEST_CASE("Unlocked print preview retains explicit edits until Fit", "[print_preview][issue3358]") {
    (void)application();
    SettingGuard fixed{RS_SETTINGS, "ActionFilePrintPreview", "PrintScaleFixed"};
    SettingGuard unit{RS_SETTINGS, "Defaults", "Unit"};
    fixed.set(false);
    unit.set(QStringLiteral("Millimeter"));

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addTestGeometry(graphic);
    auto* ps = graphic.getPlotSettings();
    ps->setDrawingPaperSize({100.0, 100.0});
    ps->setMarginsInMm(0, 0, 0, 0);
    graphic.setModified(false);

    PrintPreviewTestView view;
    view.setPrintPreview(true);
    view.setDocument(&graphic);
    LC_ActionContext context;
    context.setDocumentAndView(&graphic, &view);
    RS_ActionPrintPreview action(&context);
    // Bind the toolbar directly so Fit and page changes need no main window.
    action.loadOptions();
    LC_PrintPreviewOptionsWidget options;
    options.setAction(&action);
    auto* scale = options.findChild<QComboBox*>("cbScale");
    REQUIRE(scale);
    scale->lineEdit()->editingFinished();
    view.getViewPort()->zoomAuto(false);
    CHECK_FALSE(graphic.isModified());
    CHECK_FALSE(ps->hasManualPrintLayout());
    REQUIRE(action.getScale() == Catch::Approx(1.0));

    SECTION("Choosing the fitted ratio explicitly keeps 1:1 at the origin") {
        scale->textActivated("1:1");
        CHECK(graphic.getPaperInsertionBase() == RS_Vector(0., 0.));
    }
    SECTION("Dragging alone keeps placement") {
        const auto base = graphic.getPaperInsertionBase();
        const QPointF start(100, 100), end(125, 150);
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        action.mousePressEvent(&press);
        action.mouseMoveEvent(&move);
        REQUIRE(graphic.getPaperInsertionBase() != base);
    }
    SECTION("Typed scale and offset") {
        scale->lineEdit()->selectAll();
        scale->lineEdit()->insert("1:20");
        scale->lineEdit()->editingFinished();
        REQUIRE(action.getScale() == Catch::Approx(0.05));
        const auto base = graphic.getPaperInsertionBase();
        RS_CoordinateEvent offset({17., -9.});
        action.coordinateEvent(&offset);
        CHECK(graphic.getPaperInsertionBase() == base - RS_Vector(17., -9.));
    }
    SECTION("Tiled printing") {
        action.setPagesNumHorizontal(2);
        REQUIRE(action.getPagesNumHorizontal() == 2);
    }
    SECTION("A second plot setup and unrelated XDATA survive without replacing the active setup") {
        DRW_PlotSettings settings;
        REQUIRE(settings.addExtData(std::make_unique<DRW_Variant>(1001, "LibreCad")));
        REQUIRE(settings.addExtData(std::make_unique<DRW_Variant>(1000, "OtherPlotData")));
        graphic.dwgAdvancedMetadata().addPlotSettings(settings);
        DRW_PlotSettings other;
        other.plotViewName = "8x9";
        graphic.dwgAdvancedMetadata().addPlotSettings(other);
        REQUIRE(action.setScale(0.5, false));
    }

    REQUIRE(ps->hasManualPrintLayout());
    CHECK(graphic.isModified());
    const auto ratio = action.getScale();
    const auto base = graphic.getPaperInsertionBase();
    const auto pages = action.getPagesNumHorizontal();
    graphic.setModified(false);
    RS_ActionPrintPreview reopened(&context);
    reopened.postCreateInit();
    CHECK(reopened.getScale() == Catch::Approx(ratio));
    CHECK(graphic.getPaperInsertionBase() == base);
    CHECK_FALSE(graphic.isModified());

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto path = dir.filePath("preview.dxf");
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(graphic, path, RS2::FormatDXFRW));
    RS_Graphic loaded;
    REQUIRE(filter.fileImport(loaded, path, RS2::FormatDXFRW));
    loaded.calculateBorders();
    PrintPreviewTestView loadedView;
    loadedView.setDocument(&loaded);
    LC_ActionContext loadedContext;
    loadedContext.setDocumentAndView(&loaded, &loadedView);
    RS_ActionPrintPreview preview(&loadedContext);
    preview.loadOptions();
    REQUIRE(loaded.getPlotSettings()->hasManualPrintLayout());
    CHECK_FALSE(preview.isPaperScaleFixed());
    CHECK(preview.getScale() == Catch::Approx(ratio));
    CHECK(loaded.getPaperInsertionBase().x == Catch::Approx(base.x).margin(1e-9));
    CHECK(loaded.getPaperInsertionBase().y == Catch::Approx(base.y).margin(1e-9));
    CHECK(preview.getPagesNumHorizontal() == pages);

    auto checkSavedLayout = [&](int markers) {
        REQUIRE(filter.fileExport(loaded, path, RS2::FormatDXFRW));
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        const auto data = file.readAll();
        CHECK(data.count("ManualPrintLayout") == markers);
        if (!graphic.dwgAdvancedMetadata().plotSettings().empty()) {
            CHECK(data.count("OtherPlotData") == 1);
            CHECK(data.count("8x9") == 1);
        }
    };
    checkSavedLayout(1);
    loaded.setModified(false);
    preview.fit();
    CHECK(loaded.isModified());
    CHECK_FALSE(loaded.getPlotSettings()->hasManualPrintLayout());
    CHECK(preview.getScale() == Catch::Approx(1.0));
    CHECK(preview.getPagesNumHorizontal() == 1);
    checkSavedLayout(0);
}

TEST_CASE("Portrait and Landscape keep the size of a custom paper", "[print_preview][issue3187]") {
    (void)application();
    SettingGuard unit{RS_SETTINGS, "Defaults", "Unit"};
    SettingGuard paperWidth{RS_SETTINGS, "Print", "PaperSizeX"};
    SettingGuard paperHeight{RS_SETTINGS, "Print", "PaperSizeY"};
    unit.set(QStringLiteral("Inch"));

    RS_Graphic graphic;
    graphic.initForNewDocument();
    addTestGeometry(graphic);
    LC_PlotSettings* ps = graphic.getPlotSettings();
    ps->setPaperSize(RS_Vector{20.0, 13.0});
    bool landscape = false;
    REQUIRE(ps->getPaperFormat(&landscape) == RS2::Custom);

    PrintPreviewTestView view;
    view.setDocument(&graphic);
    LC_ActionContext context;
    context.setDocumentAndView(&graphic, &view);
    auto action = std::make_unique<RS_ActionPrintPreview>(&context);
    action->postCreateInit();

    // what the Portrait and Landscape buttons of the print preview do;
    // a custom paper used to become 0 x 0, which Fit then replaced by A4
    action->setPaperOrientation(true);
    CHECK(ps->getPaperSize().x == Catch::Approx(13.0));
    CHECK(ps->getPaperSize().y == Catch::Approx(20.0));
    action->setPaperOrientation(false);
    CHECK(ps->getPaperSize().x == Catch::Approx(20.0));
    CHECK(ps->getPaperSize().y == Catch::Approx(13.0));
}
