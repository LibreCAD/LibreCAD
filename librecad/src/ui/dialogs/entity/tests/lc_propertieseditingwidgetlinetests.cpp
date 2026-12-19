// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>

#include <QLineEdit>

#include "lc_actiontestsupport.h"
#include "lc_graphicviewport.h"
#include "lc_propertieseditingwidget_line.h"
#include "lc_ucs.h"
#include "rs_line.h"

TEST_CASE("Line Properties keeps survey coordinates when editing a point",
          "[gui][dialog][line][issue1556]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    const RS_Vector start{3596987.7735, 6029490.9118};
    const RS_Vector end{3597007.6704, 6029492.9396};
    RS_Line line(&graphic, start, end);
    LC_PropertiesEditingWidgetLine widget;
    widget.setGraphicViewport(view.getViewPort());
    widget.setEntity(&line);
    widget.setupInteractiveInputWidgets();
    auto* x = widget.findChild<QLineEdit*>("leStartX");
    auto* y = widget.findChild<QLineEdit*>("leStartY");
    REQUIRE(x != nullptr);
    REQUIRE(y != nullptr);

    SECTION("reading the displayed values back") {
        CHECK(x->text().toDouble() == start.x);
        CHECK(y->text().toDouble() == start.y);
        x->editingFinished();
        y->editingFinished();
        CHECK(line.getStartpoint().x == start.x);
        CHECK(line.getStartpoint().y == start.y);
    }
    SECTION("a picked point goes through both editors") {
        const RS_Vector point{-3597006.6565, 6029502.8881};
        widget.interactiveInputUpdate(LC_ActionContext::InteractiveInputInfo::POINT,
                                      "startPoint", point.x, point.y);
        CHECK(line.getStartpoint().x == point.x);
        CHECK(line.getStartpoint().y == point.y);
        y->setText("1/8");
        y->editingFinished();
        CHECK(line.getStartpoint().x == point.x);
        CHECK(line.getStartpoint().y == 0.125);
    }
    SECTION("an unchanged point in a rotated coordinate system") {
        LC_UCS ucs;
        ucs.setOrigin({100, 200});
        ucs.setXAxis(RS_Vector(0.37));
        ucs.setYAxis(RS_Vector(0.37 + M_PI_2));
        view.getViewPort()->applyUCS(&ucs);
        widget.setEntity(&line);
        const auto local = view.getViewPort()->toUCS(start);
        CHECK(x->text().toDouble() == local.x);
        CHECK(y->text().toDouble() == local.y);
        x->editingFinished();
        y->editingFinished();
        CHECK(line.getStartpoint().x == start.x);
        CHECK(line.getStartpoint().y == start.y);
    }
    CHECK(line.getEndpoint().x == end.x);
    CHECK(line.getEndpoint().y == end.y);
}
