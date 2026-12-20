/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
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

// Issue #2131: LC_GraphicViewport::doZoomAuto() framed a rotated UCS drawing using
// LC_CoordinatesMapper::ucsBoundingBox(), which only transforms two of the WCS box's
// four corners into UCS space -- for a rotated UCS this can be narrower than the box's
// true UCS extent (see lc_scrollmodel_tests.cpp's "The UCS box of a WCS box contains
// all four corners", which documents the same 30 degree case at the mapper level).
// doZoomAuto() now uses ucsBoundsOfWcsBox() (the four-corner box already used to size
// the scrollbars), so Zoom Extents frames the whole rotated drawing.

#include <climits>
#include <cmath>

#include <QKeyEvent>
#include <QMouseEvent>

#include <catch2/catch_test_macros.hpp>

#include "lc_actiontestsupport.h"
#include "lc_graphicviewport.h"
#include "lc_overlayentitiescontainer.h"
#include "lc_settingguard.h"
#include "rs_actionzoomwindow.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_settings.h"

TEST_CASE("Zoom Extents frames the whole drawing under a rotated UCS", "[navigation][2131]") {
    (void)lc::test::application();

    RS_Graphic graphic;
    graphic.initForNewDocument();
    // a wide, short rectangle: rotating its box makes a two-corner-vs-four-corner UCS
    // bounding box mismatch large and unambiguous (matches lc_scrollmodel_tests.cpp's
    // 30 degree case exactly, so the numbers below can be cross-checked against it).
    graphic.addEntity(new RS_Line(&graphic, RS_Vector(0, 0), RS_Vector(100, 0)));
    graphic.addEntity(new RS_Line(&graphic, RS_Vector(100, 0), RS_Vector(100, 10)));
    graphic.addEntity(new RS_Line(&graphic, RS_Vector(100, 10), RS_Vector(0, 10)));
    graphic.addEntity(new RS_Line(&graphic, RS_Vector(0, 10), RS_Vector(0, 0)));
    graphic.calculateBorders();

    LC_GraphicViewport viewport;
    viewport.setSize(800, 600);
    viewport.setBorders(10, 10, 10, 10);
    viewport.setDocument(&graphic);
    viewport.loadSettings();

    // A UCS whose x-axis points at 30 degrees in WCS. LC_GraphicViewport::createUCS()'s
    // angle is that WCS direction: doSetUCS() negates it before storing, the same way
    // lc_scrollmodel_tests.cpp's RotatedMapper(degrees) does.
    viewport.createUCS(RS_Vector(0, 0), RS_Math::deg2rad(30.0));
    REQUIRE(viewport.hasUCS());

    // keepAspectRatio=false: each axis is fit to its own UCS extent independently, so
    // the resulting view's UCS range is exactly the box doZoomAuto() computed -- this
    // makes the two-corner box's shortfall observable regardless of aspect-ratio
    // slack (with keepAspectRatio=true the axis that ISN'T the narrow one can happen
    // to have enough slack to hide the bug for a particular rectangle).
    viewport.zoomAuto(false, false);

    // Ground truth, from the real toUCS() math (verified against
    // lc_scrollmodel_tests.cpp's "The UCS box of a WCS box contains all four corners"
    // 30 degree case): the correct (four-corner) UCS bounds are x in [0, 91.60254],
    // y in [-50, 8.660254]. The OLD, buggy two-corner ucsBoundingBox() gave
    // y in [-41.339746, 0] instead -- too narrow at both ends, by nearly 9 units at
    // the bottom and by 8.66 units at the top.
    for (const RS_Vector& corner : {RS_Vector(0, 0), RS_Vector(100, 0), RS_Vector(100, 10), RS_Vector(0, 10)}) {
        const RS_Vector ucs = viewport.toUCS(corner);
        const double gx = viewport.toGuiX(ucs.x);
        const double gy = viewport.toGuiY(ucs.y);
        INFO("corner " << corner.x << "," << corner.y << " -> ucs " << ucs.x << "," << ucs.y
             << " -> gui " << gx << "," << gy);
        CHECK(gx >= -0.5);
        CHECK(gx <= viewport.getWidth() + 0.5);
        CHECK(gy >= -0.5);
        CHECK(gy <= viewport.getHeight() + 0.5);
    }

    // The corner the old two-corner box cut off at the bottom: WCS (100, 0) is UCS
    // (86.60254, -50). The old box's minY was only -41.339746, so this corner's UCS y
    // fell 8.66 units below the framed view -- it must now land inside it.
    const RS_Vector lowCorner = viewport.toUCS(RS_Vector(100, 0));
    CHECK(lowCorner.y < -41.0);
    CHECK(viewport.toGuiY(lowCorner.y) <= viewport.getHeight() + 0.5);
    CHECK(viewport.toGuiY(lowCorner.y) >= -0.5);
}

// The view offset is an int, and a conversion from a double out of the range of
// int is undefined. A small drawing far from the origin puts the offset of its
// extents there, so it is brought within half the range, with room for the
// borders and for the sums made with offsets.
TEST_CASE("Zoom Extents keeps the offset in range for a small drawing far away", "[navigation][viewport-range]") {
    (void)lc::test::application();

    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.addEntity(new RS_Line(&graphic, RS_Vector(500000., 4000000.), RS_Vector(500000.001, 4000000.001)));
    graphic.calculateBorders();

    LC_GraphicViewport viewport;
    viewport.setSize(800, 600);
    viewport.setBorders(10, 10, 10, 10);
    viewport.setDocument(&graphic);
    viewport.loadSettings();

    viewport.zoomAuto(false);

    for (const double offset : {double(viewport.getOffsetX()), double(viewport.getOffsetY())}) {
        CHECK(offset >= -INT_MAX / 2 - 10.);
        CHECK(offset <= INT_MAX / 2 + 10.);
    }
}

// The same limit decides whether a zoom window is refused: 800 pixels for 0.001
// units puts x = 2000 at 1.6e9 pixels, within the range of int but not half of it.
TEST_CASE("Zoom Window refuses a window out of the range of the offset", "[navigation][viewport-range]") {
    (void)lc::test::application();

    LC_GraphicViewport viewport;
    viewport.setSize(800, 600);
    const RS_Vector factor = viewport.getFactor();
    const int offsetX = viewport.getOffsetX();

    viewport.zoomWindow(RS_Vector(2000., 0.), RS_Vector(2000.001, 0.00075));

    CHECK(viewport.getFactor().x == factor.x);
    CHECK(viewport.getOffsetX() == offsetX);
}

TEST_CASE("Zoom Window uses the active snap only while Ctrl is held", "[navigation][issue1999]") {
    lc::test::ActionFixture<RS_ActionZoomWindow> f;
    auto* viewport = f.m_view.getViewPort();
    viewport->setSize(640, 480);
    const RS_Vector a(20, 20);
    const RS_Vector b(180, 100);
    lc::test::SettingGuard lines{RS_SETTINGS, "Appearance", "indicator_lines_state"};
    lines.set(true);
    RS_SnapMode mode;
    mode.snapEndpoint = true;
    f.m_view.setDefaultSnapMode(mode);

    const auto setup = [&](const RS_Vector& endpoint) {
        f.m_graphic.addEntity(new RS_Line(&f.m_graphic, a, endpoint));
        f.m_graphic.calculateBorders();
        f.m_action->init(0);
    };
    const auto screen = [&](const RS_Vector& point) {
        double x, y;
        viewport->toUI(point, x, y);
        return QPointF(x, y);
    };
    const auto drag = [&](const RS_Vector& from, const RS_Vector& to, Qt::KeyboardModifiers modifiers) {
        const auto start = screen(from);
        const auto end = screen(to);
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, modifiers);
        QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, modifiers);
        QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, modifiers);
        f.m_action->mousePressEvent(&press);
        f.m_action->mouseMoveEvent(&move);
        f.m_action->mouseReleaseEvent(&release);
    };

    const RS_Vector inset(2, 0);
    SECTION("both corners snap to the line endpoints") {
        setup(b);
        drag(a + inset, b - inset, Qt::ControlModifier);
        CHECK(viewport->getFactor().x == 640.0 / 160.0);
    }
    SECTION("an ordinary drag still uses the mouse coordinates") {
        setup(b);
        drag(a + inset, b - inset, Qt::NoModifier);
        CHECK(viewport->getFactor().x == 640.0 / 156.0);
    }
    SECTION("changing Ctrl without moving updates the preview and preserves the first corner") {
        setup(b);
        const auto start = screen(a + inset);
        const auto end = screen(b - inset);
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
        QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        f.m_action->mousePressEvent(&press);
        f.m_action->mouseMoveEvent(&move);

        const auto checkPreview = [&](double right, bool snapping) {
            const auto* preview = viewport->getOverlayEntitiesContainer(RS2::ActionPreviewEntity)->firstEntity();
            REQUIRE(preview != nullptr);
            CHECK(preview->getMin().x == a.x);
            CHECK(preview->getMax().x == right);
            CHECK((viewport->getOverlaysDrawablesContainer(RS2::Snapper)->first() != nullptr) == snapping);
        };
        checkPreview(178., false);
        QKeyEvent ctrlDown(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
        f.m_action->keyPressEvent(&ctrlDown);
        checkPreview(180., true);
        QKeyEvent ctrlUp(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
        f.m_action->keyReleaseEvent(&ctrlUp);
        checkPreview(178., false);
        QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        f.m_action->mouseReleaseEvent(&release);
        CHECK(viewport->getFactor().x == 640.0 / 158.0);
    }
    SECTION("a short snapped drag cannot anchor the next window") {
        const RS_Vector nearby(23, 23);
        setup(nearby);
        drag(a, nearby, Qt::ControlModifier);
        CHECK(viewport->getFactor().x == 1.);
        CHECK(viewport->getOverlaysDrawablesContainer(RS2::Snapper)->first() == nullptr);
        drag({100, 50}, {260, 130}, Qt::NoModifier);
        CHECK(viewport->getFactor().x == 640.0 / 160.0);
    }
    SECTION("window dimensions follow the rotated UCS") {
        const auto rotate = [&](const RS_Vector& endpoint) {
            setup(endpoint);
            viewport->createUCS({0, 0}, RS_Math::deg2rad(45.));
            // Start at one pixel per unit with both endpoints on screen.
            viewport->zoomWindow({-60, -220}, {580, 260});
            REQUIRE(viewport->getFactor().x == 1.);
        };
        SECTION("world-horizontal endpoints bound a square on screen") {
            const RS_Vector horizontal(180, 20);
            rotate(horizontal);
            drag(a, horizontal, Qt::ControlModifier);
            const double side = 160. / std::sqrt(2.);
            CHECK(std::abs(viewport->getFactor().x - 480. / side) < 1.e-9);
        }
        SECTION("world-diagonal endpoints have zero height on screen") {
            const RS_Vector diagonal(180, 180);
            rotate(diagonal);
            drag(a, diagonal, Qt::ControlModifier);
            CHECK(viewport->getFactor().x == 1.);
        }
    }
}
