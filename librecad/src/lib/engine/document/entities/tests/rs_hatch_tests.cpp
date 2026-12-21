/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
** Copyright (C) 2026 Dongxu Li (github.com/dxli)
**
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
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include <cmath>
#include <memory>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <QImage>
#include <QPainter>

#include <cstdio>
#include <filesystem>
#include <iostream>
#include <map>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QLayout>
#include <QFont>
#include <QLineEdit>

#include "drw_entities.h"
#include "lc_containertraverser.h"
#include "lc_graphicviewport.h"
#include "lc_filtertestsupport.h"
#include "lc_hatchpropertieseditingwidget.h"
#include "lc_hatchtestsupport.h"
#include "lc_hyperbola.h"
#include "lc_looputils.h"
#include "lc_secondmoment.h"
#include "lc_splinepoints.h"
#include "rs.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_color.h"
#include "rs_ellipse.h"
#include "rs_entitycontainer.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_line.h"
#include "rs_painter.h"
#include "rs_pattern.h"
#include "rs_patternlist.h"
#include "rs_polyline.h"
#include "rs_settings.h"
#include "rs_vector.h"

namespace {

/**
 * Build a solid hatch whose single boundary loop is a CCW-wound rectangle
 * from (x1, y1) to (x2, y2).
 *
 * Ownership: caller takes ownership of the returned pointer.
 */
RS_Hatch* makeRectHatch(double x1, double y1, double x2, double y2)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));

    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);

    // CCW winding: bottom → right → top → left
    loop->addEntity(new RS_Line(loop, RS_Vector(x1, y1), RS_Vector(x2, y1)));
    loop->addEntity(new RS_Line(loop, RS_Vector(x2, y1), RS_Vector(x2, y2)));
    loop->addEntity(new RS_Line(loop, RS_Vector(x2, y2), RS_Vector(x1, y2)));
    loop->addEntity(new RS_Line(loop, RS_Vector(x1, y2), RS_Vector(x1, y1)));

    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose single boundary loop is a full circle
 * centered at (cx, cy) with the given radius.
 *
 * Ownership: caller takes ownership of the returned pointer.
 */
RS_Hatch* makeCircleHatch(double cx, double cy, double radius)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));

    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    loop->addEntity(new RS_Circle(loop, RS_CircleData(RS_Vector(cx, cy), radius)));

    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch with two circular boundary loops (annulus):
 *   - outer circle: center (cx,cy), radius r_outer
 *   - inner circle: center (cx,cy), radius r_inner  (hole)
 *
 * Analytical area = π (r_outer² - r_inner²)
 * Centroid = (cx, cy)
 *
 * Ownership: caller takes ownership of the returned pointer.
 */
RS_Hatch* makeConcentricCircleHatch(double cx, double cy, double r_outer, double r_inner)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));

    auto* outer = new RS_EntityContainer(hatch);
    hatch->addEntity(outer);
    outer->addEntity(new RS_Circle(outer, RS_CircleData(RS_Vector(cx, cy), r_outer)));

    auto* inner = new RS_EntityContainer(hatch);
    hatch->addEntity(inner);
    inner->addEntity(new RS_Circle(inner, RS_CircleData(RS_Vector(cx, cy), r_inner)));

    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch with two boundary loops:
 *   - outer CCW rectangle from (ox1,oy1) to (ox2,oy2)
 *   - inner CW rectangle from (ix1,iy1) to (ix2,iy2)  (hole)
 *
 * The LoopOptimizer detects the inner loop as a hole from its CW winding
 * and nesting inside the outer boundary.
 *
 * Ownership: caller takes ownership of the returned pointer.
 */
RS_Hatch* makeAnnularRectHatch(double ox1, double oy1, double ox2, double oy2,
                                double ix1, double iy1, double ix2, double iy2)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));

    // Outer loop: CCW
    auto* outer = new RS_EntityContainer(hatch);
    hatch->addEntity(outer);
    outer->addEntity(new RS_Line(outer, RS_Vector(ox1, oy1), RS_Vector(ox2, oy1)));
    outer->addEntity(new RS_Line(outer, RS_Vector(ox2, oy1), RS_Vector(ox2, oy2)));
    outer->addEntity(new RS_Line(outer, RS_Vector(ox2, oy2), RS_Vector(ox1, oy2)));
    outer->addEntity(new RS_Line(outer, RS_Vector(ox1, oy2), RS_Vector(ox1, oy1)));

    // Inner hole: CW (reverse traversal)
    auto* inner = new RS_EntityContainer(hatch);
    hatch->addEntity(inner);
    inner->addEntity(new RS_Line(inner, RS_Vector(ix1, iy1), RS_Vector(ix1, iy2)));
    inner->addEntity(new RS_Line(inner, RS_Vector(ix1, iy2), RS_Vector(ix2, iy2)));
    inner->addEntity(new RS_Line(inner, RS_Vector(ix2, iy2), RS_Vector(ix2, iy1)));
    inner->addEntity(new RS_Line(inner, RS_Vector(ix2, iy1), RS_Vector(ix1, iy1)));

    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose single boundary loop is a right triangle with
 * the right angle at the origin: (0,0) → (b,0) → (0,h) → (0,0), wound CCW.
 *
 * Analytical properties (b=3, h=4):
 *   Area        = b·h/2
 *   Centroid    = (b/3, h/3)
 *   ixx         = b³·h / 36        (∬(x−cx)² dA)
 *   iyy         = b·h³ / 36        (∬(y−cy)² dA)
 *   ixy         = −b²·h² / 72      (∬(x−cx)(y−cy) dA)  ← non-zero!
 *
 * Ownership: caller takes ownership of the returned pointer.
 */
RS_Hatch* makeTriangleHatch(double b, double h,
                            const RS_HatchData& data = RS_HatchData(true, 1.0, 0.0, "SOLID"))
{
    auto* hatch = new RS_Hatch(nullptr, data);

    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);

    // CCW winding: (0,0) → (b,0) → (0,h) → (0,0)
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0, 0.0), RS_Vector(b,   0.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(b,   0.0), RS_Vector(0.0, h  )));
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0, h  ), RS_Vector(0.0, 0.0)));

    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose boundary is the upper half-disk of radius r:
 *   - CCW arc from (r,0) to (-r,0) (angle1=0, angle2=π, not reversed)
 *   - Closing line from (-r,0) to (r,0)
 *
 * Analytical properties (r=1):
 *   Area        = π r² / 2
 *   Centroid    = (0,  4r/(3π))
 *   ixx         = π r⁴ / 8            (centroidal, ∬(x−cx)² dA)
 *   iyy         = π r⁴/8 − 8r²/(9π)  (centroidal)
 *   ixy         = 0
 */
RS_Hatch* makeHalfDiskHatch(double r)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    loop->addEntity(new RS_Arc(loop, RS_ArcData(RS_Vector(0.0, 0.0), r, 0.0, M_PI, false)));
    loop->addEntity(new RS_Line(loop, RS_Vector(-r, 0.0), RS_Vector(r, 0.0)));
    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose boundary is the quarter-disk of radius r
 * in the first quadrant:
 *   - Line from (0,0) to (r,0)
 *   - CCW arc from (r,0) to (0,r) (angle1=0, angle2=π/2)
 *   - Line from (0,r) to (0,0)
 *
 * Analytical properties (r=1):
 *   Area        = π r² / 4
 *   Centroid    = (4r/(3π),  4r/(3π))
 *   ixx = iyy   = π r⁴/16 − 4r²/(9π)
 *   ixy         = r⁴/8 − 4r²/(9π)   ← non-zero (≈ −0.0165 for r=1)
 */
RS_Hatch* makeQuarterDiskHatch(double r)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0, 0.0), RS_Vector(r, 0.0)));
    loop->addEntity(new RS_Arc(loop, RS_ArcData(RS_Vector(0.0, 0.0), r, 0.0, M_PI / 2.0, false)));
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0, r), RS_Vector(0.0, 0.0)));
    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose boundary is a full ellipse centred at (cx,cy)
 * with semi-major axis a (at angle phi) and semi-minor axis b.
 *
 * A full ellipse is specified by angle1 = angle2 = 0 (isArc = false).
 *
 * Analytical centroidal moments for center at origin:
 *   Area  = π a b
 *   ixx   = π a³ b / 4   (centroidal)
 *   iyy   = π a b³ / 4   (centroidal)
 *   ixy   = 0             (phi=0)
 *   ixy   = π ab(a²−b²)sin(2φ)/8   for arbitrary phi
 */
RS_Hatch* makeFullEllipseHatch(double cx, double cy, double a, double b, double phi)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    RS_EllipseData ed;
    ed.center  = RS_Vector(cx, cy);
    ed.majorP  = RS_Vector(a * std::cos(phi), a * std::sin(phi));
    ed.ratio   = b / a;
    ed.angle1  = 0.0;
    ed.angle2  = 0.0;
    ed.reversed = false;
    loop->addEntity(new RS_Ellipse(loop, ed));
    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose boundary is the upper half of the ellipse
 * x²/a² + y²/b² ≤ 1 (center at origin, major axis along x):
 *   - CCW arc from (a,0) to (-a,0) (angle1=0, angle2=π)
 *   - Closing line from (-a,0) to (a,0)
 *
 * Analytical properties:
 *   Area        = π a b / 2
 *   Centroid    = (0,  4b/(3π))
 *   ixx         = π a³ b / 8         (centroidal)
 *   iyy         = π a b³/8 − 2b·A·(4b/(3π))²/... = π ab³/8 − b²A(4/(3π))²/2
 *                 simplified: π a b³/8 − 2 a b³/(3π) · (8/3) ... let iyy = πab³/8 − (Area)(4b/(3π))²
 *               = πab³/8 − (πab/2)(16b²/(9π²)) = πab³/8 − 8b²a/(9π)
 *               For a=3,b=2: iyy_c = 3π − 64/(3π)
 *   ixy         = 0
 */
RS_Hatch* makeHalfEllipseHatch(double a, double b,
                               RS_Vector center = RS_Vector(0.0, 0.0),
                               double phi = 0.0)
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    const RS_Vector majorP(a * std::cos(phi), a * std::sin(phi));
    RS_EllipseData ed;
    ed.center  = center;
    ed.majorP  = majorP;
    ed.ratio   = b / a;
    ed.angle1  = 0.0;
    ed.angle2  = M_PI;
    ed.reversed = false;
    loop->addEntity(new RS_Ellipse(loop, ed));
    loop->addEntity(new RS_Line(loop, center - majorP, center + majorP));
    hatch->update();
    return hatch;
}

/**
 * Build a solid hatch whose boundary is a closed quadratic B-spline
 * with four control points at (1,0), (0,1), (-1,0), (0,-1).
 *
 * The loop decomposes into four quadratic Bézier segments (one per
 * control point), each spanning from the midpoint between consecutive
 * controls to the next midpoint:
 *   seg 0: (0.5,−0.5) → ctrl (1,0) → (0.5,0.5)
 *   seg 1: (0.5, 0.5) → ctrl (0,1) → (−0.5,0.5)
 *   seg 2: (−0.5,0.5) → ctrl (−1,0) → (−0.5,−0.5)
 *   seg 3: (−0.5,−0.5) → ctrl (0,−1) → (0.5,−0.5)
 *
 * Analytical properties (exact, via 5-point Gauss-Legendre):
 *   Area        = 5/3
 *   Centroid    = (0, 0)
 *   ixx = iyy   = 31/140
 *   ixy         = 0
 */
RS_Hatch* makeClosedSplineHatch(RS_Vector center = RS_Vector(0.0, 0.0))
{
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    LC_SplinePointsData sd(true, false);
    sd.useControlPoints = true;
    sd.controlPoints = {
        center + RS_Vector( 1.0,  0.0),
        center + RS_Vector( 0.0,  1.0),
        center + RS_Vector(-1.0,  0.0),
        center + RS_Vector( 0.0, -1.0)
    };
    loop->addEntity(new LC_SplinePoints(loop, std::move(sd)));
    hatch->update();
    return hatch;
}

using lc::test::TestPainter;

} // anonymous namespace

// ============================================================
// AREA
// ============================================================

TEST_CASE("RS_Hatch area - unit square", "[rs_hatch][area]")
{
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 1.0, 1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(1.0, 1e-6));
}

TEST_CASE("RS_Hatch area - 4×3 rectangle", "[rs_hatch][area]")
{
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 4.0, 3.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(12.0, 1e-6));
}

TEST_CASE("RS_Hatch area - circle radius 2", "[rs_hatch][area]")
{
    // A = π r² = 4π
    std::unique_ptr<RS_Hatch> hatch(makeCircleHatch(0.0, 0.0, 2.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(4.0 * M_PI, 1e-4));
}

TEST_CASE("RS_Hatch area - concentric circles center (100,100) r=40 r=20", "[rs_hatch][area]")
{
    // net area = π (40² - 20²) = π * 1200
    std::unique_ptr<RS_Hatch> hatch(makeConcentricCircleHatch(100.0, 100.0, 40.0, 20.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(1200.0 * M_PI, 1e-3));
}

TEST_CASE("RS_Hatch centroid - concentric circles center (100,100) r=40 r=20", "[rs_hatch][centroid]")
{
    std::unique_ptr<RS_Hatch> hatch(makeConcentricCircleHatch(100.0, 100.0, 40.0, 20.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(100.0, 1e-3));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(100.0, 1e-3));
}

TEST_CASE("RS_Hatch area - annular rectangle (outer 6×6, hole 2×2)", "[rs_hatch][area]")
{
    // net area = 36 - 4 = 32
    std::unique_ptr<RS_Hatch> hatch(
        makeAnnularRectHatch(0.0, 0.0, 6.0, 6.0, 2.0, 2.0, 4.0, 4.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(32.0, 1e-5));
}

// ============================================================
// CENTROID
// ============================================================

TEST_CASE("RS_Hatch centroid - unit square", "[rs_hatch][centroid]")
{
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 1.0, 1.0));
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(0.5, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(0.5, 1e-6));
}

TEST_CASE("RS_Hatch centroid - 4×3 rectangle", "[rs_hatch][centroid]")
{
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 4.0, 3.0));
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(2.0, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(1.5, 1e-6));
}

TEST_CASE("RS_Hatch centroid - shifted rectangle (3,2)-(7,6)", "[rs_hatch][centroid]")
{
    // centroid at (5, 4)
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(3.0, 2.0, 7.0, 6.0));
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(5.0, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(4.0, 1e-6));
}

TEST_CASE("RS_Hatch centroid - circle at (2, 3)", "[rs_hatch][centroid]")
{
    std::unique_ptr<RS_Hatch> hatch(makeCircleHatch(2.0, 3.0, 1.5));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(2.0, 1e-4));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(3.0, 1e-4));
}

TEST_CASE("RS_Hatch centroid - annular rectangle symmetric about (3,3)", "[rs_hatch][centroid]")
{
    std::unique_ptr<RS_Hatch> hatch(
        makeAnnularRectHatch(0.0, 0.0, 6.0, 6.0, 2.0, 2.0, 4.0, 4.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(3.0, 1e-5));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(3.0, 1e-5));
}

// ============================================================
// SECOND MOMENT OF AREA (moment of inertia)
//
// getMomentOfInertia() returns LC_SecondMoment centred at the centroid:
//   ixx = ∬ (x − cx)² dA   (2nd moment about the vertical centroidal axis)
//   iyy = ∬ (y − cy)² dA   (2nd moment about the horizontal centroidal axis)
//   ixy = ∬ (x − cx)(y − cy) dA   (product of inertia)
// ============================================================

TEST_CASE("RS_Hatch moment of inertia - unit square", "[rs_hatch][moment]")
{
    // ixx = iyy = w³h/12 = 1/12,  ixy = 0
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 1.0, 1.0));
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    const double expected = 1.0 / 12.0;
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(expected, 1e-6));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(expected, 1e-6));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,      1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - 4×3 rectangle", "[rs_hatch][moment]")
{
    // ixx = w³h/12 = 64·3/12 = 16
    // iyy = wh³/12 = 4·27/12 = 9
    // ixy = 0  (axis-aligned rectangle)
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(0.0, 0.0, 4.0, 3.0));
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(16.0, 1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs( 9.0, 1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs( 0.0, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - same rectangle shifted by (3,2)", "[rs_hatch][moment]")
{
    // Translation does not change the centroidal moments.
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(3.0, 2.0, 7.0, 5.0));
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(16.0, 1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs( 9.0, 1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs( 0.0, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - circle radius 1 at origin", "[rs_hatch][moment]")
{
    // ixx = iyy = πr⁴/4 = π/4,  ixy = 0
    std::unique_ptr<RS_Hatch> hatch(makeCircleHatch(0.0, 0.0, 1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    const double expected = M_PI / 4.0;
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,      1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - circle radius 1 shifted to (2,3)", "[rs_hatch][moment]")
{
    // Centroidal moments are translation-invariant.
    std::unique_ptr<RS_Hatch> hatch(makeCircleHatch(2.0, 3.0, 1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    const double expected = M_PI / 4.0;
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,      1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - annular rectangle (outer 6×6, hole 2×2)", "[rs_hatch][moment]")
{
    // Both outer and hole are centred at (3, 3), so no parallel-axis shift is needed.
    //   ixx_outer = w³h/12 = 216·6/12 = 108
    //   ixx_hole  = 2³·2/12 = 4/3
    //   ixx_net   = 108 − 4/3 = 320/3  ≈ 106.6667
    // By symmetry iyy_net = ixx_net,  ixy_net = 0.
    std::unique_ptr<RS_Hatch> hatch(
        makeAnnularRectHatch(0.0, 0.0, 6.0, 6.0, 2.0, 2.0, 4.0, 4.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    const double expected = 320.0 / 3.0;
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(expected, 1e-4));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,      1e-5));
}

// ============================================================
// RIGHT TRIANGLE  (tests non-zero product of inertia ixy)
//
// Vertices: (0,0) → (b,0) → (0,h)   b=3, h=4
//   Area        = b·h / 2               =  6
//   Centroid    = (b/3, h/3)            =  (1, 4/3)
//   ixx         = b³·h / 36            =  3
//   iyy         = b·h³ / 36            =  16/3
//   ixy         = −b²·h² / 72          = −2   ← unique non-symmetric case
// ============================================================

TEST_CASE("RS_Hatch area - right triangle (3,4)", "[rs_hatch][area]")
{
    const double b = 3.0, h = 4.0;
    std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(b, h));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(b * h / 2.0, 1e-6));
}

TEST_CASE("RS_Hatch centroid - right triangle (3,4)", "[rs_hatch][centroid]")
{
    const double b = 3.0, h = 4.0;
    std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(b, h));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(b / 3.0, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(h / 3.0, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - right triangle (3,4)", "[rs_hatch][moment]")
{
    // This is the primary test for ixy ≠ 0.
    //   ixx = b³·h/36 = 27·4/36 = 3
    //   iyy = b·h³/36 =  3·64/36 = 16/3
    //   ixy = −b²·h²/72 = −9·16/72 = −2
    const double b = 3.0, h = 4.0;
    std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(b, h));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(b * b * b * h / 36.0, 1e-6));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(b * h * h * h / 36.0, 1e-6));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(-b * b * h * h / 72.0, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - right triangle translation-invariant", "[rs_hatch][moment]")
{
    // Shifting the same triangle to (5, 7) must not change the centroidal moments.
    const double b = 3.0, h = 4.0;
    const double dx = 5.0, dy = 7.0;

    auto* hatch_raw = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch_raw);
    hatch_raw->addEntity(loop);
    loop->addEntity(new RS_Line(loop, RS_Vector(dx,     dy    ), RS_Vector(dx + b, dy    )));
    loop->addEntity(new RS_Line(loop, RS_Vector(dx + b, dy    ), RS_Vector(dx,     dy + h)));
    loop->addEntity(new RS_Line(loop, RS_Vector(dx,     dy + h), RS_Vector(dx,     dy    )));
    hatch_raw->update();
    std::unique_ptr<RS_Hatch> hatch(hatch_raw);

    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(b * b * b * h / 36.0, 1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(b * h * h * h / 36.0, 1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(-b * b * h * h / 72.0, 1e-5));
}

// ============================================================
// RS_ARC BOUNDARY
//
// Half-disk (r=1): upper semicircle arc + diameter line
//   Area        = π/2
//   Centroid    = (0, 4/(3π))
//   ixx         = π/8
//   iyy         = π/8 − 8/(9π)
//   ixy         = 0
//
// Quarter-disk (r=1): first-quadrant wedge
//   Area        = π/4
//   Centroid    = (4/(3π), 4/(3π))
//   ixx = iyy   = π/16 − 4/(9π)
//   ixy         = 1/8 − 4/(9π)   (≈ −0.0165, non-zero)
// ============================================================

TEST_CASE("RS_Hatch area - half-disk r=1", "[rs_hatch][area][arc]")
{
    std::unique_ptr<RS_Hatch> hatch(makeHalfDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(M_PI / 2.0, 1e-6));
}

TEST_CASE("RS_Hatch centroid - half-disk r=1", "[rs_hatch][centroid][arc]")
{
    std::unique_ptr<RS_Hatch> hatch(makeHalfDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(0.0,               1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(4.0 / (3.0 * M_PI), 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - half-disk r=1", "[rs_hatch][moment][arc]")
{
    // ixx = π/8,   iyy = π/8 − 8/(9π),   ixy = 0
    std::unique_ptr<RS_Hatch> hatch(makeHalfDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(M_PI / 8.0,                   1e-6));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(M_PI / 8.0 - 8.0 / (9.0 * M_PI), 1e-6));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,                           1e-6));
}

TEST_CASE("RS_Hatch area - quarter-disk r=1", "[rs_hatch][area][arc]")
{
    std::unique_ptr<RS_Hatch> hatch(makeQuarterDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(M_PI / 4.0, 1e-6));
}

TEST_CASE("RS_Hatch centroid - quarter-disk r=1", "[rs_hatch][centroid][arc]")
{
    const double cy_expected = 4.0 / (3.0 * M_PI);
    std::unique_ptr<RS_Hatch> hatch(makeQuarterDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(cy_expected, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(cy_expected, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - quarter-disk r=1", "[rs_hatch][moment][arc]")
{
    // Tests non-zero centroidal ixy for an arc boundary.
    // ixx = iyy = π/16 − 4/(9π)
    // ixy       = 1/8  − 4/(9π)   (≈ −0.0165)
    const double k = 4.0 / (9.0 * M_PI);
    std::unique_ptr<RS_Hatch> hatch(makeQuarterDiskHatch(1.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(M_PI / 16.0 - k, 1e-6));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(M_PI / 16.0 - k, 1e-6));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(1.0 / 8.0   - k, 1e-6));
}

// ============================================================
// RS_ELLIPSE BOUNDARY
//
// Full ellipse (a=3, b=2, φ=0, centre=origin):
//   Area        = 6π
//   Centroid    = (0, 0)
//   ixx         = π a³ b / 4 = 27π/2
//   iyy         = π a b³ / 4 = 6π
//   ixy         = 0
//
// Full ellipse (a=3, b=2, φ=π/4, centre=origin):
//   Area        = 6π
//   Centroid    = (0, 0)
//   ixx = iyy   = 39π/4
//   ixy         = 15π/4   (positive – principal axes at ±45°)
//
// Half-ellipse arc (a=3, b=2, upper half):
//   Area        = 3π
//   Centroid    = (0,  8/(3π))
//   ixx         = 27π/4
//   iyy         = 3π − 64/(3π)
//   ixy         = 0
// ============================================================

TEST_CASE("RS_Hatch area - full ellipse a=3 b=2", "[rs_hatch][area][ellipse]")
{
    std::unique_ptr<RS_Hatch> hatch(makeFullEllipseHatch(0.0, 0.0, 3.0, 2.0, 0.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(6.0 * M_PI, 1e-6));
}

TEST_CASE("RS_Hatch centroid - full ellipse a=3 b=2 at origin", "[rs_hatch][centroid][ellipse]")
{
    std::unique_ptr<RS_Hatch> hatch(makeFullEllipseHatch(0.0, 0.0, 3.0, 2.0, 0.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(0.0, 1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(0.0, 1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - full ellipse a=3 b=2 phi=0", "[rs_hatch][moment][ellipse]")
{
    // ixx = πa³b/4 = 27π/2,  iyy = πab³/4 = 6π,  ixy = 0
    std::unique_ptr<RS_Hatch> hatch(makeFullEllipseHatch(0.0, 0.0, 3.0, 2.0, 0.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(27.0 * M_PI / 2.0, 1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs( 6.0 * M_PI,       1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs( 0.0,               1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - full ellipse a=3 b=2 phi=pi/4", "[rs_hatch][moment][ellipse]")
{
    // Rotating the ellipse by 45° yields non-zero ixy:
    //   ixx = iyy = (27π/2 + 6π)/2 = 39π/4
    //   ixy = (a²−b²)πab sin(2φ)/8 = 5·6π·(1/2)/4 = 15π/4  (positive)
    std::unique_ptr<RS_Hatch> hatch(makeFullEllipseHatch(0.0, 0.0, 3.0, 2.0, M_PI / 4.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(39.0 * M_PI / 4.0, 1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(39.0 * M_PI / 4.0, 1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(15.0 * M_PI / 4.0, 1e-5));
}

TEST_CASE("RS_Hatch area - half-ellipse arc a=3 b=2", "[rs_hatch][area][ellipse]")
{
    std::unique_ptr<RS_Hatch> hatch(makeHalfEllipseHatch(3.0, 2.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(3.0 * M_PI, 1e-6));
}

TEST_CASE("RS_Hatch centroid - half-ellipse arc a=3 b=2", "[rs_hatch][centroid][ellipse]")
{
    // cy = 4b/(3π) = 8/(3π)
    std::unique_ptr<RS_Hatch> hatch(makeHalfEllipseHatch(3.0, 2.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(0.0,                  1e-6));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(8.0 / (3.0 * M_PI),   1e-6));
}

TEST_CASE("RS_Hatch moment of inertia - half-ellipse arc a=3 b=2", "[rs_hatch][moment][ellipse]")
{
    // ixx = πa³b/8 = 27π/4
    // iyy = πab³/8 − (πab/2)(4b/(3π))² = πab³/8 − 8ab²/(9π) = 3π − 64/(3π)
    // ixy = 0
    std::unique_ptr<RS_Hatch> hatch(makeHalfEllipseHatch(3.0, 2.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(27.0 * M_PI / 4.0,         1e-5));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(3.0 * M_PI - 64.0/(3.0*M_PI), 1e-5));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,                         1e-6));
}

// ============================================================
// LC_SPLINEPOINTS BOUNDARY
//
// Closed quadratic B-spline with control points at the four cardinal
// directions on the unit circle.  The spline forms a "rounded diamond"
// shape strictly inside the unit circle.
//
//   Area        = 5/3      (exact, via Green's theorem polynomial formula)
//   Centroid    = (0, 0)   (4-fold symmetry)
//   ixx = iyy   = 31/140   (exact, via 5-point Gauss-Legendre, degree-7)
//   ixy         = 0        (4-fold symmetry)
// ============================================================

TEST_CASE("RS_Hatch area - closed spline diamond", "[rs_hatch][area][spline]")
{
    std::unique_ptr<RS_Hatch> hatch(makeClosedSplineHatch());
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE_THAT(hatch->getTotalArea(), Catch::Matchers::WithinAbs(5.0 / 3.0, 1e-9));
}

TEST_CASE("RS_Hatch centroid - closed spline diamond", "[rs_hatch][centroid][spline]")
{
    std::unique_ptr<RS_Hatch> hatch(makeClosedSplineHatch());
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const RS_Vector c = hatch->getCentroid();
    REQUIRE(c.isValid());
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(0.0, 1e-9));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(0.0, 1e-9));
}

TEST_CASE("RS_Hatch moment of inertia - closed spline diamond", "[rs_hatch][moment][spline]")
{
    // Gauss-Legendre quadrature is exact for these degree-7 integrands.
    std::unique_ptr<RS_Hatch> hatch(makeClosedSplineHatch());
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    const LC_SecondMoment m = hatch->getMomentOfInertia();
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(31.0 / 140.0, 1e-9));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(31.0 / 140.0, 1e-9));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(0.0,           1e-9));
}

// ============================================================
// SOLID FILL RENDERING TESTS
//
// These tests verify that drawSolidFill() paints pixels inside the hatch
// boundary and leaves pixels outside unpainted.
//
// Canvas: 256×256 pixels, white background.
// Mapping: screen_x = wcs_x, screen_y = 256 − wcs_y  (1:1 scale, y-flipped).
// Fill colour: black (pen set to black before drawing).
// ============================================================

TEST_CASE("RS_Hatch solid fill - rectangle interior is painted", "[rs_hatch][solidfill]")
{
    // Rectangle WCS (20,20)-(120,120).  Centre at (70,70) should be filled.
    // Points outside the rectangle should remain white.
    std::unique_ptr<RS_Hatch> hatch(makeRectHatch(20.0, 20.0, 120.0, 120.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);

    TestPainter tp;
    hatch->draw(&tp.painter);

    // Interior point — must be painted
    REQUIRE(tp.filledAt(70.0, 70.0));

    // Exterior points — must remain white
    REQUIRE_FALSE(tp.filledAt( 5.0,  5.0));   // bottom-left, far outside
    REQUIRE_FALSE(tp.filledAt(200.0, 70.0));   // right of rect
    REQUIRE_FALSE(tp.filledAt(70.0, 200.0));   // above rect
}

TEST_CASE("RS_Hatch solid fill - L-shaped polygon interior is painted", "[rs_hatch][solidfill]")
{
    // Reproduces the h4.dxf regression: 6-segment L-shaped polygon.
    // Before the fix, appendLine called moveTo per entity, producing disconnected
    // subpaths with zero area, so nothing was painted.
    //
    // Vertices (CCW): (20,50)→(80,50)→(80,30)→(60,30)→(60,10)→(20,10)→(20,50)
    // Interior point: (40, 30) — clearly inside the rectangle leg
    // Interior point: (50, 40) — inside the top bar
    // Exterior point: (70, 20) — inside the notch (cut-out region)
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    loop->addEntity(new RS_Line(loop, RS_Vector(20.0, 50.0), RS_Vector(80.0, 50.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(80.0, 50.0), RS_Vector(80.0, 30.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(80.0, 30.0), RS_Vector(60.0, 30.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(60.0, 30.0), RS_Vector(60.0, 10.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(60.0, 10.0), RS_Vector(20.0, 10.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(20.0, 10.0), RS_Vector(20.0, 50.0)));
    hatch->update();
    std::unique_ptr<RS_Hatch> owned(hatch);

    REQUIRE(owned->getUpdateError() == RS_Hatch::HATCH_OK);

    TestPainter tp;
    owned->draw(&tp.painter);

    // Both legs of the L must be filled
    REQUIRE(tp.filledAt(40.0, 30.0));   // left vertical leg
    REQUIRE(tp.filledAt(50.0, 40.0));   // top horizontal bar (above step)

    // The notch cut-out must NOT be filled
    REQUIRE_FALSE(tp.filledAt(70.0, 20.0));

    // Well outside the shape
    REQUIRE_FALSE(tp.filledAt( 5.0, 5.0));
    REQUIRE_FALSE(tp.filledAt(200.0, 200.0));
}

TEST_CASE("RS_Hatch solid fill - circle interior is painted", "[rs_hatch][solidfill]")
{
    // Circle centred at (100, 100) radius 40.
    // Centre pixel must be filled; a point well outside must not be.
    std::unique_ptr<RS_Hatch> hatch(makeCircleHatch(100.0, 100.0, 40.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);

    TestPainter tp;
    hatch->draw(&tp.painter);

    REQUIRE(tp.filledAt(100.0, 100.0));   // dead centre
    REQUIRE(tp.filledAt(110.0, 100.0));   // slightly off-centre, still inside

    REQUIRE_FALSE(tp.filledAt(100.0, 150.0));  // above the circle
    REQUIRE_FALSE(tp.filledAt(  5.0,   5.0));  // far outside
}

TEST_CASE("RS_Hatch solid fill - annular rectangle hole excluded", "[rs_hatch][solidfill]")
{
    // Outer rect (10,10)-(110,110), inner hole (40,40)-(80,80).
    // Ring region must be filled; hole and outside must not be.
    std::unique_ptr<RS_Hatch> hatch(
        makeAnnularRectHatch(10.0, 10.0, 110.0, 110.0,
                             40.0, 40.0,  80.0,  80.0));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);

    TestPainter tp;
    hatch->draw(&tp.painter);

    // Ring (between outer and hole) must be filled
    REQUIRE(tp.filledAt(20.0,  60.0));   // left strip of ring
    REQUIRE(tp.filledAt(60.0, 100.0));   // top strip of ring

    // Inside the hole must NOT be filled
    REQUIRE_FALSE(tp.filledAt(60.0, 60.0));

    // Outside the outer rect must NOT be filled
    REQUIRE_FALSE(tp.filledAt(5.0, 5.0));
    REQUIRE_FALSE(tp.filledAt(200.0, 200.0));
}

TEST_CASE("RS_Hatch solid fill - arc boundary (half-disk) interior is painted", "[rs_hatch][solidfill][arc]")
{
    // Upper half-disk: arc from (50,50) angle 0→π, radius 30, closing line.
    // Centre of the flat face at (50, 50), centroid above it.
    // Interior point (50, 65) should be inside; (50, 30) is below the flat face.
    auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    // Arc from (80,50) to (20,50) CCW (upper semicircle centred at (50,50))
    loop->addEntity(new RS_Arc(loop,
        RS_ArcData(RS_Vector(50.0, 50.0), 30.0, 0.0, M_PI, false)));
    // Close with a line from (-r,0)+(50,50)=(20,50) back to (r,0)+(50,50)=(80,50)
    loop->addEntity(new RS_Line(loop,
        RS_Vector(20.0, 50.0), RS_Vector(80.0, 50.0)));
    hatch->update();
    std::unique_ptr<RS_Hatch> owned(hatch);

    REQUIRE(owned->getUpdateError() == RS_Hatch::HATCH_OK);

    TestPainter tp;
    owned->draw(&tp.painter);

    REQUIRE(tp.filledAt(50.0, 65.0));    // inside upper half-disk

    REQUIRE_FALSE(tp.filledAt(50.0, 30.0));  // below flat edge, outside
    REQUIRE_FALSE(tp.filledAt( 5.0,  5.0));  // far outside
}

// ============================================================
// RS_FilterDXFRW::buildHatchSplineEdge — DRW_Spline → LC_SplinePoints
//
// The filter's hatch-loop reader converts every DRW_Spline boundary edge
// (DXF group code 72=4) into an LC_SplinePoints so the analytical
// pattern-trim path in lc_looputils stays on the hot path. These tests
// cover the three branches of the helper:
//   1. degree==2 fit-points-only  (pass-through into splinePoints)
//   2. degree==2 control-net      (pass-through into controlPoints)
//   3. degree==1 or degree==3     (64-point sample via RS_Spline)
// plus the degenerate-input nullptr paths.
// ============================================================

TEST_CASE("buildHatchSplineEdge: open cubic samples 64 points",
          "[rs_hatch][filter][spline]") {
  DRW_Spline s;
  s.degree = 3;
  s.flags = 0; // open, non-rational
  s.controllist.push_back(std::make_shared<DRW_Coord>(0.0, 0.0, 0.0));
  s.controllist.push_back(std::make_shared<DRW_Coord>(1.0, 1.0, 0.0));
  s.controllist.push_back(std::make_shared<DRW_Coord>(2.0, 1.0, 0.0));
  s.controllist.push_back(std::make_shared<DRW_Coord>(3.0, 0.0, 0.0));
  s.ncontrol = 4;
  // Clamped uniform open knot vector: [0,0,0,0, 1,1,1,1]
  s.knotslist = {0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
  s.nknots = 8;

  RS_EntityContainer host{nullptr, true};
  LC_SplinePoints *sp = RS_FilterDXFRW::buildHatchSplineEdge(&host, &s);
  REQUIRE(sp != nullptr);
  REQUIRE(sp->rtti() == RS2::EntitySplinePoints);
  REQUIRE_FALSE(sp->isClosed());
  REQUIRE(sp->getPoints().size() == 64);

  // Clamped B-spline: first sample must equal first control point and
  // last sample must equal last control point — endpoint invariant
  // that LoopExtractor's chain builder relies on (plan §C.1).
  const auto &pts = sp->getPoints();
  REQUIRE_THAT(pts.front().x, Catch::Matchers::WithinAbs(0.0, 1e-9));
  REQUIRE_THAT(pts.front().y, Catch::Matchers::WithinAbs(0.0, 1e-9));
  REQUIRE_THAT(pts.back().x, Catch::Matchers::WithinAbs(3.0, 1e-9));
  REQUIRE_THAT(pts.back().y, Catch::Matchers::WithinAbs(0.0, 1e-9));

  delete sp;
}

TEST_CASE("buildHatchSplineEdge: degree-2 fit-points pass through unchanged",
          "[rs_hatch][filter][spline]") {
  DRW_Spline s;
  s.degree = 2;
  s.flags = 0x1; // closed
  s.fitlist.push_back(std::make_shared<DRW_Coord>(1.0, 0.0, 0.0));
  s.fitlist.push_back(std::make_shared<DRW_Coord>(0.0, 1.0, 0.0));
  s.fitlist.push_back(std::make_shared<DRW_Coord>(-1.0, 0.0, 0.0));
  s.fitlist.push_back(std::make_shared<DRW_Coord>(0.0, -1.0, 0.0));
  s.nfit = 4;

  RS_EntityContainer host{nullptr, true};
  LC_SplinePoints *sp = RS_FilterDXFRW::buildHatchSplineEdge(&host, &s);
  REQUIRE(sp != nullptr);
  REQUIRE(sp->isClosed());
  // No sampling on this branch: 4 fit points in → 4 fit points out.
  REQUIRE(sp->getPoints().size() == 4);

  delete sp;
}

TEST_CASE(
    "buildHatchSplineEdge: closed cubic in a hatch loop has positive area",
    "[rs_hatch][filter][spline]") {
  // 8 control points on the unit circle, closed flag set. After the
  // helper samples 64 points, the resulting LC_SplinePoints quadratic
  // interpolant should enclose ~π area.
  DRW_Spline s;
  s.degree = 3;
  s.flags = 0x1; // closed
  constexpr int N = 8;
  for (int i = 0; i < N; ++i) {
    double a = 2.0 * M_PI * i / N;
    s.controllist.push_back(
        std::make_shared<DRW_Coord>(std::cos(a), std::sin(a), 0.0));
  }
  s.ncontrol = N;
  // Uniform knot vector of length ncontrol + degree + 1 = 12.
  s.knotslist = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
  s.nknots = 12;

  auto *hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
  auto *loop = new RS_EntityContainer(hatch);
  hatch->addEntity(loop);
  LC_SplinePoints *sp = RS_FilterDXFRW::buildHatchSplineEdge(loop, &s);
  REQUIRE(sp != nullptr);
  REQUIRE(sp->isClosed());
  loop->addEntity(sp);

  std::unique_ptr<RS_Hatch> owned(hatch);
  owned->update();
  REQUIRE(owned->getUpdateError() == RS_Hatch::HATCH_OK);
  // Unit-circle-ish disk area is ~π; allow wide latitude since the
  // 8-CP control polygon is itself a polygon inside the circle.
  REQUIRE(owned->getTotalArea() > 1.5);
}

TEST_CASE("buildHatchSplineEdge: degenerate input returns nullptr",
          "[rs_hatch][filter][spline]") {
  RS_EntityContainer host{nullptr, true};

  // Null pointer.
  REQUIRE(RS_FilterDXFRW::buildHatchSplineEdge(&host, nullptr) == nullptr);

  // No control points, no fit points.
  {
    DRW_Spline s;
    s.degree = 3;
    REQUIRE(RS_FilterDXFRW::buildHatchSplineEdge(&host, &s) == nullptr);
  }

  // Unsupported degree.
  {
    DRW_Spline s;
    s.degree = 5;
    s.controllist.push_back(std::make_shared<DRW_Coord>(0.0, 0.0, 0.0));
    REQUIRE(RS_FilterDXFRW::buildHatchSplineEdge(&host, &s) == nullptr);
  }
}

// Mixed boundary loop: an LC_SplinePoints quadratic arc closed by a single
// straight line. Exercises LoopExtractor's endpoint-chaining across
// heterogeneous edge types. Plan §E.2.
TEST_CASE("RS_Hatch validate - mixed line + LC_SplinePoints loop",
          "[rs_hatch][validate][spline]") {
  auto *hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
  auto *loop = new RS_EntityContainer(hatch);
  hatch->addEntity(loop);

  // Upper arc: open quadratic interpolating through 5 fit points along
  // y = 1 - x^2 between x = -1 and x = 1.  Five points keeps the spline
  // well-conditioned (the 3-point internal control fitter has a
  // degenerate-arc edge case for symmetric apex inputs).
  LC_SplinePointsData sd(/*closed*/ false, /*cut*/ false);
  sd.useControlPoints = false;
  sd.splinePoints = {
      RS_Vector(-1.0, 0.0), RS_Vector(-0.5, 0.75), RS_Vector(0.0, 1.0),
      RS_Vector(0.5, 0.75), RS_Vector(1.0, 0.0),
  };
  loop->addEntity(new LC_SplinePoints(loop, std::move(sd)));

  // Closing chord along the bottom: (1,0) → (-1,0).
  loop->addEntity(new RS_Line(loop, RS_Vector(1.0, 0.0), RS_Vector(-1.0, 0.0)));

  std::unique_ptr<RS_Hatch> owned(hatch);
  owned->update();
  REQUIRE(owned->getUpdateError() == RS_Hatch::HATCH_OK);
  REQUIRE(owned->countAllLoops() >= 1);
  REQUIRE(owned->getTotalArea() > 0.0);
}

// Solid-fill rendering test for spline-bordered hatch.
// Without the PathBuilder fix (EntitySpline → EntitySplinePoints case label),
// drawSolidFill builds an empty QPainterPath because the LC_SplinePoints
// boundary edge hits the "Unsupported entity type" default arm. This test
// fails with zero painted pixels before the fix.
TEST_CASE("RS_Hatch solid fill - LC_SplinePoints boundary paints pixels",
          "[rs_hatch][solidfill][spline]") {
  // Build the diamond fixture but enlarged to span ~120 wcs units so the
  // shape is visible on the 256×256 TestPainter canvas centred at (128,128).
  auto *hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
  auto *loop = new RS_EntityContainer(hatch);
  hatch->addEntity(loop);
  LC_SplinePointsData sd(/*closed*/ true, /*cut*/ false);
  sd.useControlPoints = true;
  sd.controlPoints = {
      RS_Vector(180.0, 128.0),
      RS_Vector(128.0, 180.0),
      RS_Vector(76.0, 128.0),
      RS_Vector(128.0, 76.0),
  };
  loop->addEntity(new LC_SplinePoints(loop, std::move(sd)));
  std::unique_ptr<RS_Hatch> owned(hatch);
  owned->update();
  REQUIRE(owned->getUpdateError() == RS_Hatch::HATCH_OK);

  TestPainter tp;
  owned->draw(&tp.painter);

  // Interior of the diamond must be painted; far corners must not.
  CHECK(tp.filledAt(128.0, 128.0)); // dead centre
  CHECK_FALSE(tp.filledAt(5.0, 5.0));
  CHECK_FALSE(tp.filledAt(250.0, 250.0));
}

// DXF round-trip with a spline-bordered hatch. Confirms libdxfrw's
// writeHatch emits the spline boundary as group code 72=4 plus the
// associated 94/73/74/95/96/40/10/20/97 codes, and the read path
// reconstitutes the boundary. Before the libdxfrw fix, writeHatch silently
// dropped spline boundaries (`//RLZ: spline boundary writeme`).
TEST_CASE("RS_FilterDXFRW: DXF round-trip preserves spline-bordered hatch",
          "[rs_hatch][filter][spline][roundtrip]") {
  // Bootstrap a minimal Qt app + RS_Settings context (RS_Graphic ctor
  // needs LC_GROUP_GUARD and RS_Settings paths initialized).
  static int qargc = 1;
  static char qarg0[] = "librecad_tests";
  static char *qargv[] = {qarg0, nullptr};
  static QCoreApplication *qapp = QCoreApplication::instance()
                                      ? QCoreApplication::instance()
                                      : new QCoreApplication(qargc, qargv);
  static bool settingsReady = [] {
    QCoreApplication::setOrganizationName("LibreCAD");
    QCoreApplication::setApplicationName("LibreCAD-tests");
    RS_Settings::init("LibreCAD", "LibreCAD-tests");
    return true;
  }();
  (void)qapp;
  (void)settingsReady;

  // Build a graphic with a single closed-quadratic LC_SplinePoints hatch.
  RS_Graphic g;
  auto *hatch = new RS_Hatch(&g, RS_HatchData(true, 1.0, 0.0, "SOLID"));
  auto *loop = new RS_EntityContainer(hatch);
  hatch->addEntity(loop);
  LC_SplinePointsData sd(/*closed*/ true, /*cut*/ false);
  sd.useControlPoints = true;
  sd.controlPoints = {
      RS_Vector(1.0, 0.0),
      RS_Vector(0.0, 1.0),
      RS_Vector(-1.0, 0.0),
      RS_Vector(0.0, -1.0),
  };
  loop->addEntity(new LC_SplinePoints(loop, std::move(sd)));
  g.addEntity(hatch);
  hatch->update();
  const double areaBefore = hatch->getTotalArea();
  REQUIRE(areaBefore > 0.0);

  // Write to a temp file then re-read into a fresh graphic.
  const auto tmpPath =
      std::filesystem::temp_directory_path() / "rs_hatch_spline_roundtrip.dxf";
  {
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(g, QString::fromStdString(tmpPath.string()),
                              RS2::FormatDXFRW));
  }
  REQUIRE(std::filesystem::file_size(tmpPath) > 0);

  RS_Graphic g2;
  {
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileImport(g2, QString::fromStdString(tmpPath.string()),
                              RS2::FormatDXFRW));
  }

  // Find the hatch anywhere in the reloaded graphic.
  RS_Hatch *reloaded = nullptr;
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{g2, RS2::ResolveAll}.entities()) {
    if (e && e->rtti() == RS2::EntityHatch && !reloaded) {
      reloaded = static_cast<RS_Hatch *>(e);
    }
  }
  REQUIRE(reloaded != nullptr);
  const double areaAfter = reloaded->getTotalArea();
  // Quadratic interpolant area is invariant to sample density — should
  // match within a few percent. Allow ±10% latitude for re-sampling
  // artifacts (the writer emits a 4-point control net; the reader
  // re-derives knots).
  REQUIRE(areaAfter > 0.0);
  REQUIRE_THAT(areaAfter, Catch::Matchers::WithinRel(areaBefore, 0.10));

  std::filesystem::remove(tmpPath);
}

// A hatch whose loop holds a polyline, as Draw Hatch copies a selected one, was
// saved with no boundary edges and dropped when the file was opened again.
TEST_CASE("RS_FilterDXFRW: DXF round-trip preserves polyline-bordered hatch",
          "[rs_hatch][filter][polyline][roundtrip]") {
  static int qargc = 1;
  static char qarg0[] = "librecad_tests";
  static char *qargv[] = {qarg0, nullptr};
  static QCoreApplication *qapp = QCoreApplication::instance()
                                      ? QCoreApplication::instance()
                                      : new QCoreApplication(qargc, qargv);
  static bool settingsReady = [] {
    QCoreApplication::setOrganizationName("LibreCAD");
    QCoreApplication::setApplicationName("LibreCAD-tests");
    RS_Settings::init("LibreCAD", "LibreCAD-tests");
    return true;
  }();
  (void)qapp;
  (void)settingsReady;

  // a 20 x 10 rectangle with a half circle for one side: line and arc edges
  RS_Graphic g;
  auto *hatch = new RS_Hatch(&g, RS_HatchData(true, 1.0, 0.0, "SOLID"));
  auto *loop = new RS_EntityContainer(hatch);
  hatch->addEntity(loop);
  auto *polyline = new RS_Polyline(loop, RS_PolylineData(RS_Vector(0.0, 0.0), RS_Vector(0.0, 0.0), true));
  polyline->addVertex(RS_Vector(0.0, 0.0));
  polyline->addVertex(RS_Vector(20.0, 0.0), 1.0);
  polyline->addVertex(RS_Vector(20.0, 10.0));
  polyline->addVertex(RS_Vector(0.0, 10.0));
  polyline->setClosed(true);
  loop->addEntity(polyline);
  g.addEntity(hatch);
  hatch->update();
  const double areaBefore = hatch->getTotalArea();
  REQUIRE(std::abs(std::abs(areaBefore - 200.0) - 12.5 * M_PI) < 1e-6);

  const auto tmpPath =
      std::filesystem::temp_directory_path() / "rs_hatch_polyline_roundtrip.dxf";
  REQUIRE(RS_FilterDXFRW{}.fileExport(g, QString::fromStdString(tmpPath.string()),
                                      RS2::FormatDXFRW));
  RS_Graphic g2;
  REQUIRE(RS_FilterDXFRW{}.fileImport(g2, QString::fromStdString(tmpPath.string()),
                                      RS2::FormatDXFRW));
  std::filesystem::remove(tmpPath);

  RS_Hatch *reloaded = nullptr;
  for (RS_Entity *e : g2) {
    if (e->rtti() == RS2::EntityHatch) {
      reloaded = static_cast<RS_Hatch *>(e);
    }
  }
  REQUIRE(reloaded != nullptr);
  CHECK_THAT(reloaded->getTotalArea(), Catch::Matchers::WithinRel(areaBefore, 1e-9));
}

// snapSplineEdgeEndpoints: a tiny float drift (5e-9) at the seam between a
// spline and a neighboring line must be snapped before LoopExtractor sees
// it; otherwise the chain breaks at ENDPOINT_TOLERANCE = 1e-8. Plan §C.1.
TEST_CASE("snapSplineEdgeEndpoints - tiny gap closes",
          "[rs_hatch][filter][spline]") {
  RS_EntityContainer host{nullptr, true};

  // Spline ends at exactly (1.0, 0.0) but the next line starts at
  // (1.0 + 5e-9, 0.0) — a sub-tolerance drift that LoopExtractor would
  // otherwise reject.
  LC_SplinePointsData sd(false, false);
  sd.splinePoints = {
      RS_Vector(-1.0, 0.0),
      RS_Vector(0.0, 0.5),
      RS_Vector(1.0, 0.0),
  };
  auto *spline = new LC_SplinePoints(&host, std::move(sd));
  host.addEntity(spline);

  const double drift = 5e-9;
  auto *line =
      new RS_Line(&host, RS_Vector(1.0 + drift, 0.0), RS_Vector(-1.0, 0.0));
  host.addEntity(line);

  REQUIRE(spline->getEndpoint().distanceTo(line->getStartpoint()) > 0.0);

  RS_FilterDXFRW::snapSplineEdgeEndpoints(&host);

  // After the snap, the seam is exactly zero.
  REQUIRE(spline->getEndpoint().distanceTo(line->getStartpoint()) == 0.0);
}

// ============================================================
// SNAP RECURSION GUARD
//
// Issue #2670: Regression for a stack-overflow crash (SIGSEGV, ~65000 frames deep).
// RS_Hatch has no getNearestPointOnEntity() of its own, so it inherits
// RS_EntityContainer::getNearestPointOnEntity(), which finds the nearest child
// via getNearestEntity() and then descends into it. But RS_Hatch overrides
// getDistanceToPoint() to report the hatch *itself* as the nearest entity when
// the cursor is inside the solid fill — so the container kept calling
// getNearestPointOnEntity() on the same hatch forever. It was hit in the wild
// by snap-on-entity while hovering inside a filled hatch.
//
// The "en != this" guard in getNearestPointOnEntity() breaks the self-
// reference. These tests must simply RETURN — a regression makes them recurse
// until the stack overflows.
// ============================================================

TEST_CASE("RS_Hatch snap - getNearestPointOnEntity inside solid fill terminates",
          "[rs_hatch][snap]")
{
    // The hatch is a child of the container (parent set at construction, as for
    // a loaded drawing), so the container recurses into it exactly as it did
    // when the crash occurred. RS_Snapper::snapOnEntity() reaches the same guard
    // from the hatch it finds nearest; lc_snappercatchtests.cpp covers that.
    RS_EntityContainer document{nullptr, true};

    auto* hatch = new RS_Hatch(&document, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(hatch);
    hatch->addEntity(loop);
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0,   0.0),   RS_Vector(100.0, 0.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(100.0, 0.0),   RS_Vector(100.0, 100.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(100.0, 100.0), RS_Vector(0.0,   100.0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(0.0,   100.0), RS_Vector(0.0,   0.0)));
    hatch->update();
    document.addEntity(hatch);   // document owns and will delete the hatch
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);

    // Dead centre of the solid fill: getDistanceToPoint() returns 0 and reports
    // the whole hatch as nearest. Reaching the assertion at all proves the
    // self-reference guard terminates the descent.
    const RS_Vector insideFill(50.0, 50.0);
    RS_Vector p = document.getNearestPointOnEntity(insideFill, true, nullptr, nullptr);

    // A solid-fill hit has no snappable child point to descend to, so the
    // result is an invalid vector (previously the call never returned).
    CHECK_FALSE(p.valid);

    // Calling directly on the hatch must likewise terminate.
    RS_Vector pHatch = hatch->getNearestPointOnEntity(insideFill, true, nullptr, nullptr);
    CHECK_FALSE(pHatch.valid);
}

namespace {

/**
 * Reuse the process-wide QApplication if some other test already built one,
 * otherwise create it. Widgets need QApplication, not just QCoreApplication.
 */
QApplication& widgetApplication()
{
    static int argc = 1;
    static char name[] = "librecad-tests";
    static char* argv[] = {name, nullptr};
    static QApplication* app = [] {
        auto* existing = qobject_cast<QApplication*>(QCoreApplication::instance());
        return existing ? existing : new QApplication(argc, argv);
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

//! Significant digits in a 'g'-formatted number, ignoring sign, point and exponent.
int significantDigits(const QString& text)
{
    const QString mantissa = text.section('e', 0, 0);
    int digits = 0;
    bool seenNonZero = false;
    for (const QChar c: mantissa) {
        if (!c.isDigit())
            continue;
        if (c != QLatin1Char('0'))
            seenNonZero = true;
        if (seenNonZero)
            ++digits;
    }
    return digits;
}

} // namespace

TEST_CASE("LC_HatchPropertiesEditingWidget shows 8 significant digits, fully visible",
          "[hatch][properties][widget]")
{
    widgetApplication();

    // Deliberately awkward extents: the area and the moments then need far more
    // than eight digits to write out in full, and the moments reach ~1e12.
    std::unique_ptr<RS_Hatch> hatch{makeRectHatch(123.456789012, 234.567890123,
                                                  2345.678901234, 3456.789012345)};
    REQUIRE(hatch->getTotalArea() > 0.0);

    LC_GraphicViewport viewport;
    LC_HatchPropertiesEditingWidget widget;
    widget.setGraphicViewport(&viewport);
    widget.setEntity(hatch.get());

    const QStringList valueFieldNames{
        QStringLiteral("leScale"), QStringLiteral("leAngle"),
        QStringLiteral("leArea"), QStringLiteral("leCentroidX"), QStringLiteral("leCentroidY"),
        QStringLiteral("leIxx"), QStringLiteral("leIyy"), QStringLiteral("leIxy"),
        QStringLiteral("leI1"), QStringLiteral("leI2"), QStringLiteral("lePrincipalAngle")};

    // Squeeze the widget well below its preferred width. Only a minimum width
    // that accounts for the text keeps the fields from being shrunk to nothing,
    // which is exactly what left the moments clipped in the dialog.
    widget.resize(200, widget.sizeHint().height());
    widget.layout()->activate();

    for (const QString& name: valueFieldNames) {
        auto* ed = widget.findChild<QLineEdit*>(name);
        INFO("field " << name.toStdString());
        REQUIRE(ed != nullptr);

        const QString text = ed->text();
        REQUIRE_FALSE(text.isEmpty());

        // 1. never more than eight significant digits
        INFO("text " << text.toStdString());
        CHECK(significantDigits(text) <= 8);

        // 2. the whole value fits, even with the layout squeezed. The frame and
        // the text margins are not usable width, so discount them: Qt's own
        // sizeHint is 17 'x' advances of text plus exactly that overhead.
        const QFontMetrics fm = ed->fontMetrics();
        const int overhead = ed->sizeHint().width() - 17 * fm.horizontalAdvance(QLatin1Char('x'));
        const int textWidth = fm.horizontalAdvance(text);
        CHECK(ed->width() - overhead >= textWidth);
        CHECK(ed->minimumWidth() - overhead >= textWidth);

        // and it is scrolled to the front, so the leading digits are the visible ones
        CHECK(ed->cursorPosition() == 0);
    }

    // The fields must also hold the widest string 8 'g' digits can produce, not
    // merely the values this particular hatch happened to yield.
    auto* widest = widget.findChild<QLineEdit*>(QStringLiteral("leIxx"));
    REQUIRE(widest != nullptr);
    widest->setText(QStringLiteral("-1.2345678e-308"));
    widget.layout()->activate();
    const QFontMetrics fm = widest->fontMetrics();
    const int overhead = widest->sizeHint().width() - 17 * fm.horizontalAdvance(QLatin1Char('x'));
    CHECK(widest->width() - overhead >= fm.horizontalAdvance(widest->text()));

    // The widths are in font units, so they must follow the font. Nothing changes
    // the font under the dialog today, but the widget should not quietly depend
    // on that: it is built before it is ever shown.
    QFont bigger = widget.font();
    bigger.setPointSize(bigger.pointSize() * 2);
    widget.setFont(bigger);
    widget.layout()->activate();
    const QFontMetrics bigFm = widest->fontMetrics();
    const int bigOverhead = widest->sizeHint().width() - 17 * bigFm.horizontalAdvance(QLatin1Char('x'));
    CHECK(widest->minimumWidth() - bigOverhead >= bigFm.horizontalAdvance(widest->text()));
}

// ============================================================
// Pattern lines across updates: another update() replaces them, and an edit
// of a clone, as the hatch dialog makes, reaches them.
// ============================================================

namespace {

// Directions of the pattern lines, in whole degrees from 0 to 179, and how many there are.
std::map<long, int> patternLineDirections(const RS_Hatch& hatch) {
    std::map<long, int> directions;
    for (const RS_Entity* en : hatch) {
        if (en->getFlag(RS2::FlagHatchChild) && en->rtti() == RS2::EntityLine) {
            const double degrees = static_cast<const RS_Line*>(en)->getAngle1() * 180.0 / M_PI;
            ++directions[std::lround(std::fmod(degrees + 360.0, 180.0)) % 180];
        }
    }
    return directions;
}

} // namespace

TEST_CASE("Hatch Properties selects an installed pattern for the edited hatch",
          "[hatch][properties][widget][issue2702]") {
    widgetApplication();
    lc::test::SourcePatterns patterns;
    REQUIRE(RS_PATTERNLIST->requestPattern("ansi31") != nullptr);
    REQUIRE(RS_PATTERNLIST->requestPattern("cross") != nullptr);
    std::unique_ptr<RS_Hatch> hatch{makeRectHatch(0., 0., 200., 200.)};
    LC_GraphicViewport viewport;
    LC_HatchPropertiesEditingWidget widget;
    widget.setGraphicViewport(&viewport);
    auto* picker = widget.findChild<QComboBox*>("cbPattern");
    auto* solid = widget.findChild<QCheckBox*>("cbSolid");
    REQUIRE(picker);
    REQUIRE(solid);

    SECTION("switching patterns replaces the lines on the clone only") {
        hatch->setPattern("ANSI31");
        hatch->setSolid(false);
        hatch->setScale(0.5);
        hatch->setAngle(M_PI / 6.);
        hatch->update();
        REQUIRE(patternLineDirections(*hatch).size() == 1);
        std::unique_ptr<RS_Entity> copy{hatch->clone()};
        auto* edited = static_cast<RS_Hatch*>(copy.get());
        widget.setEntity(edited);
        REQUIRE(picker->isEnabled());
        CHECK(picker->currentText().toLower() == "ansi31");
        CHECK(edited->getPattern() == "ANSI31");
        picker->setCurrentText("cross");
        edited->update();
        CHECK(edited->getPattern() == "cross");
        CHECK(edited->getScale() == 0.5);
        CHECK(edited->getAngle() == Catch::Approx(M_PI / 6.));
        CHECK(patternLineDirections(*edited).size() == 2);
        CHECK(hatch->getPattern() == "ANSI31");
    }

    SECTION("unchecking Solid replaces the literal SOLID pattern") {
        lc::test::SettingGuard solidSetting{RS_SETTINGS, "Draw", "HatchSolid"};
        lc::test::SettingGuard patternSetting{RS_SETTINGS, "Draw", "HatchPattern"};
        lc::test::SettingGuard scaleSetting{RS_SETTINGS, "Draw", "HatchScale"};
        lc::test::SettingGuard angleSetting{RS_SETTINGS, "Draw", "HatchAngle"};
        hatch->setScale(0.); // Reopening a solid DXF hatch without group 41.
        widget.setEntity(hatch.get());
        REQUIRE(solid->isChecked());
        CHECK_FALSE(picker->isEnabled());
        CHECK(hatch->getPattern() == "SOLID");
        solid->click();
        REQUIRE(picker->isEnabled());
        CHECK_FALSE(hatch->isSolid());
        CHECK(hatch->getPattern() == picker->currentText());
        picker->setCurrentText("cross");
        hatch->update();
        CHECK(hatch->getScale() == 1.);
        CHECK(patternLineDirections(*hatch).size() == 2);
        solid->click();
        CHECK(hatch->isSolid());
        solid->click();
        CHECK(hatch->getPattern() == "cross");
    }

    SECTION("an unnamed hatch can select the default pattern") {
        hatch->setSolid(false);
        hatch->setPattern({});
        widget.setEntity(hatch.get());
        CHECK(picker->currentIndex() == -1);
        picker->setCurrentText("ansi31");
        CHECK(hatch->getPattern() == "ansi31");
    }

    SECTION("an imported name is preserved only for the hatch it belongs to") {
        RS_Hatch imported(nullptr, RS_HatchData(false, 1., 0., "CustomPattern"));
        widget.setEntity(&imported);
        CHECK(picker->currentText() == "CustomPattern");
        CHECK(imported.getPattern() == "CustomPattern");
        widget.setEntity(hatch.get());
        CHECK(picker->findText("CustomPattern") == -1);
    }
}

TEST_CASE("RS_Hatch keeps one set of pattern lines across updates and edits", "[rs_hatch][pattern]") {
    lc::test::SourcePatterns patterns;
    RS_Hatch hatch(nullptr, RS_HatchData(false, 1.0, 0.0, "ANSI31"));
    auto* loop = new RS_EntityContainer(&hatch);
    hatch.addEntity(loop);
    loop->addEntity(new RS_Line(loop, RS_Vector(0, 0), RS_Vector(20, 0)));
    loop->addEntity(new RS_Line(loop, RS_Vector(20, 0), RS_Vector(20, 10)));
    loop->addEntity(new RS_Line(loop, RS_Vector(20, 10), RS_Vector(0, 10)));
    loop->addEntity(new RS_Line(loop, RS_Vector(0, 10), RS_Vector(0, 0)));
    hatch.update();
    const auto directions = patternLineDirections(hatch);
    REQUIRE(directions.size() == 1);
    REQUIRE(directions.count(45) == 1);
    const int lines = directions.at(45);

    hatch.update();
    CHECK(patternLineDirections(hatch).at(45) == lines);

    // the hatch dialog edits a clone, which clone() has updated, and updates it again
    const std::unique_ptr<RS_Entity> copy{hatch.clone()};
    auto* edited = static_cast<RS_Hatch*>(copy.get());
    edited->setAngle(M_PI / 2.0);
    edited->update();
    const auto turned = patternLineDirections(*edited);
    CHECK(turned.size() == 1);
    CHECK(turned.count(135) == 1);

    edited->setSolid(true);
    edited->update();
    CHECK(patternLineDirections(*edited).empty());
}

TEST_CASE("RS_Hatch moments: open control-net spline lens is a valid loop",
          "[lc-hatchfix][moments]") {
    // An open LC_SplinePoints built from a control net must report valid end
    // points, so a closing chord can land on them. Before this fix the hatch
    // was HATCH_INVALID_CONTOUR.
    RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(&hatch);
    hatch.addEntity(loop);
    LC_SplinePointsData sd(/*closed=*/false, /*cut=*/false);
    sd.useControlPoints = true;
    sd.controlPoints = {{9.0, 5.0}, {9.5, 6.2}, {10.5, 6.2}, {11.0, 5.0}};
    auto* lens = new LC_SplinePoints(loop, std::move(sd));
    loop->addEntity(lens);
    loop->addEntity(new RS_Line(loop, RS_Vector(11.0, 5.0), RS_Vector(9.0, 5.0)));
    hatch.update();
    REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE(hatch.getTotalArea() == Catch::Approx(1.6).epsilon(1e-12).margin(1e-12));
}

TEST_CASE("RS_FilterDXFRW: hatch with a degree-2 control-net spline edge is kept",
          "[lc-hatchfix][moments]") {
    // Before this fix the import of a DXF HATCH whose boundary edge is a degree-2
    // control-net SPLINE emitted "no loops generated" and deleted the hatch.
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;

    RS_Graphic g;
    REQUIRE(lc::test::importDrawing(
        g,
        std::filesystem::path(LIBRECAD_TEST_DIR) / "dxf" /
            "hatch_moments_spline_lens_10_5.dxf",
        RS2::FormatDXFRW));

    RS_Hatch* hatch = nullptr;
    int count = 0;
    for (RS_Entity* e :
         lc::LC_ContainerTraverser{g, RS2::ResolveAll}.entities()) {
        if (e && e->rtti() == RS2::EntityHatch) {
            ++count;
            if (!hatch) hatch = static_cast<RS_Hatch*>(e);
        }
    }
    REQUIRE(count == 1);
    REQUIRE(hatch != nullptr);
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    REQUIRE(hatch->getTotalArea() ==
            Catch::Approx(1.6).epsilon(1e-10).margin(1e-10));
}

TEST_CASE("RS_Hatch area: left-branch hyperbola segment (#2559)",
          "[lc-hatchfix][moments]") {
    // One hyperbola edge from phi=-0.5 to phi=1.2 with a=2, b=1, theta=25deg,
    // c=(3,-2), closed by a straight chord between its ends. On both branches
    // the enclosed region is the same, so getTotalArea() must agree. The
    // expected value is 0.945631933837233; #2559's primitive gives
    // 12.4023240632 on the left branch.
    constexpr double kExpected = 0.945631933837233;
    for (bool reversed : {false, true}) {
        const double th = 25.0 * M_PI / 180.0;
        LC_HyperbolaData d(RS_Vector(3, -2),
                           RS_Vector(2.0 * std::cos(th), 2.0 * std::sin(th)),
                           0.5, -0.5, 1.2, reversed);
        RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(&hatch);
        hatch.addEntity(loop);
        auto* hb = new LC_Hyperbola(loop, d);
        loop->addEntity(hb);
        loop->addEntity(new RS_Line(loop, hb->getEndpoint(), hb->getStartpoint()));
        hatch.update();
        INFO("reversed=" << reversed);
        REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
        REQUIRE(hatch.getTotalArea() ==
                Catch::Approx(kExpected).margin(1e-12));
    }
}


// Regression: picking a rotated pattern hatch tested the WCS click against
// the loops validate() had rotated by -angle, so a 30-degree ANSI31 hatch on
// (0,0)-(10,0)-(0,10) was unpickable at interior points and pickable just
// outside. doGetDistanceToPoint now maps the query into the loop frame with
// the stored pivot and loop angle, so picking agrees with what is drawn.

namespace {
// NOLINTBEGIN(readability-identifier-naming)
struct PickRow { double x, y; bool hit; };
// NOLINTEND(readability-identifier-naming)
} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch pick: rotated pattern hatch tests the point in the loop frame",
          "[lc-hatchfix][pick]") {
    lc::test::SourcePatterns patterns;
    const PickRow rows[] = {
        {8.0, 1.0, true},  {2.0, 9.0, false},  {1.0, 1.0, true},
        {9.5, 0.2, true},  {3.0, 3.0, true},
        {12.0, 12.0, false}, {-1.0, 5.0, false},
    };

    SECTION("rotated ANSI31 hatch (TDD)") {
        std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(
            10.0, 10.0, RS_HatchData(false, 1.0, M_PI / 6.0, "ANSI31")));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        for (const PickRow& r : rows) {
            RS_Entity* out = nullptr;
            const double d = hatch->getDistanceToPoint(RS_Vector(r.x, r.y), &out);
            INFO("q=(" << r.x << "," << r.y << ") expected hit=" << r.hit);
            REQUIRE(d == (r.hit ? 0.0 : RS_MAXDOUBLE));
            if (r.hit) REQUIRE(out == hatch.get());
        }
    }

    SECTION("solid hatch control: same answers before and after") {
        std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(10.0, 10.0));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        for (const PickRow& r : rows) {
            RS_Entity* out = nullptr;
            const double d = hatch->getDistanceToPoint(RS_Vector(r.x, r.y), &out);
            INFO("q=(" << r.x << "," << r.y << ") expected hit=" << r.hit);
            REQUIRE(d == (r.hit ? 0.0 : RS_MAXDOUBLE));
        }
    }

    SECTION("unknown pattern at pi/2: loops still rotated, picking still works") {
        std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(
            10.0, 10.0,
            RS_HatchData(false, 1.0, M_PI / 2.0,
                         QStringLiteral("LC_HATCHFIX_NO_SUCH_PATTERN"))));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_PATTERN_NOT_FOUND);
        RS_Entity* out = nullptr;
        REQUIRE(hatch->getDistanceToPoint(RS_Vector(8.0, 1.0), &out) == 0.0);
        REQUIRE(hatch->getDistanceToPoint(RS_Vector(2.0, 9.0)) == RS_MAXDOUBLE);
    }

    SECTION("moved hatch re-stores the pivot") {
        std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(
            10.0, 10.0, RS_HatchData(false, 1.0, M_PI / 6.0, "ANSI31")));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        hatch->move(RS_Vector(100.0, 50.0));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        REQUIRE(hatch->getDistanceToPoint(RS_Vector(108.0, 51.0)) == 0.0);
        REQUIRE(hatch->getDistanceToPoint(RS_Vector(102.0, 59.0)) == RS_MAXDOUBLE);
    }

    SECTION("clone of a rotated pattern hatch answers the same table") {
        std::unique_ptr<RS_Hatch> original(makeTriangleHatch(
            10.0, 10.0, RS_HatchData(false, 1.0, M_PI / 6.0, "ANSI31")));
        REQUIRE(original->getUpdateError() == RS_Hatch::HATCH_OK);
        std::unique_ptr<RS_Entity> cloned(original->clone());
        auto* hatch = dynamic_cast<RS_Hatch*>(cloned.get());
        REQUIRE(hatch != nullptr);
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        for (const PickRow& r : rows) {
            RS_Entity* out = nullptr;
            const double d = hatch->getDistanceToPoint(RS_Vector(r.x, r.y), &out);
            INFO("q=(" << r.x << "," << r.y << ") expected hit=" << r.hit);
            REQUIRE(d == (r.hit ? 0.0 : RS_MAXDOUBLE));
        }
    }
}

// --- WCS centroid and central tensor of pattern hatches --------------------
// RS_Hatch cached the frame-local centroid and central tensor without
// mapping them back through (m_pivot, m_loopAngle). A 30-deg ANSI31 right
// triangle therefore reported centroid (2.72, 4.39) and tensor
// (157.5, 398.1, -69.4) instead of the analytic WCS values (10/3, 10/3)
// and (2500/9, 2500/9, -1250/9). Pattern hatches now map centroid as a
// point and the central tensor by R(a)*M'*R(a)^T.

namespace {

// NOLINTBEGIN(readability-identifier-naming)

/** Numeric tolerance helper: area within rel * area, centroid within rel *
 *  size, tensor within rel * area * size * size. The name must not clash
 *  with a libc or POSIX symbol. */
void checkHatchMoments(const RS_Hatch& h, double area,
                       const RS_Vector& centroid,
                       const LC_SecondMoment& central,
                       double size, double rel) {
    REQUIRE_THAT(h.getTotalArea(),
                 Catch::Matchers::WithinAbs(area, rel * std::abs(area)));
    const RS_Vector c = h.getCentroid();
    REQUIRE(c.valid);
    REQUIRE_THAT(c.x, Catch::Matchers::WithinAbs(centroid.x, rel * size));
    REQUIRE_THAT(c.y, Catch::Matchers::WithinAbs(centroid.y, rel * size));
    const LC_SecondMoment m = h.getMomentOfInertia();
    const double tol = rel * std::abs(area) * size * size;
    REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(central.ixx, tol));
    REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(central.iyy, tol));
    REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(central.ixy, tol));
}

// NOLINTEND(readability-identifier-naming)

} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: ANSI31 30 deg triangle in WCS",
          "[lc-hatchfix][moments]") {
    lc::test::SourcePatterns patterns;
    std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(
        10.0, 10.0, RS_HatchData(false, 1.0, M_PI / 6.0, "ANSI31")));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    // Area 10*10/2 = 50; centroid (10/3, 10/3); ixx_c = iyy_c = 2500/9;
    // ixy_c = -1250/9. Size is the long side 10 * sqrt(2) ~= 14.14.
    checkHatchMoments(*hatch, 50.0, RS_Vector(10.0 / 3.0, 10.0 / 3.0),
                      {2500.0 / 9.0, 2500.0 / 9.0, -1250.0 / 9.0},
                      10.0 * std::sqrt(2.0), 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: missing pattern at 90 deg keeps WCS moments",
          "[lc-hatchfix][moments]") {
    lc::test::SourcePatterns patterns;
    std::unique_ptr<RS_Hatch> hatch(makeTriangleHatch(
        10.0, 10.0,
        RS_HatchData(false, 1.0, M_PI / 2.0,
                     "LC_HATCHFIX_NO_SUCH_PATTERN")));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_PATTERN_NOT_FOUND);
    checkHatchMoments(*hatch, 50.0, RS_Vector(10.0 / 3.0, 10.0 / 3.0),
                      {2500.0 / 9.0, 2500.0 / 9.0, -1250.0 / 9.0},
                      10.0 * std::sqrt(2.0), 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: pattern hatch equals the solid hatch at any angle",
          "[lc-hatchfix][moments]") {
    lc::test::SourcePatterns patterns;
    // Rectangle (0,0)-(20,10) as one loop plus RS_Circle r=2 at (14,6) as a
    // second loop (a hole). Analytical result (recomputed below): the whole
    // region has area 20*10 - pi*2*2 = 200 - 4*pi; centroid at
    // (20*10*10 - pi*4*14)/(200 - 4*pi), (20*10*5 - pi*4*6)/(200 - 4*pi).
    auto buildHatch = [](const RS_HatchData& data) {
        auto* hatch = new RS_Hatch(nullptr, data);
        auto* outer = new RS_EntityContainer(hatch);
        hatch->addEntity(outer);
        outer->addEntity(new RS_Line(outer, RS_Vector(0, 0), RS_Vector(20, 0)));
        outer->addEntity(new RS_Line(outer, RS_Vector(20, 0), RS_Vector(20, 10)));
        outer->addEntity(new RS_Line(outer, RS_Vector(20, 10), RS_Vector(0, 10)));
        outer->addEntity(new RS_Line(outer, RS_Vector(0, 10), RS_Vector(0, 0)));
        auto* hole = new RS_EntityContainer(hatch);
        hatch->addEntity(hole);
        hole->addEntity(new RS_Circle(hole, RS_CircleData(RS_Vector(14, 6), 2.0)));
        hatch->update();
        return std::unique_ptr<RS_Hatch>(hatch);
    };
    auto solid = buildHatch(RS_HatchData(true, 1.0, 0.0, "SOLID"));
    REQUIRE(solid->getUpdateError() == RS_Hatch::HATCH_OK);
    const double area = solid->getTotalArea();
    const RS_Vector centroid = solid->getCentroid();
    const LC_SecondMoment central = solid->getMomentOfInertia();
    REQUIRE(area > 0.0);
    REQUIRE(centroid.valid);

    const double angles[] = {0.0, M_PI / 6.0, 37.0 * M_PI / 180.0,
                              M_PI / 2.0, 123.0 * M_PI / 180.0};
    for (double a : angles) {
        INFO("angle " << a);
        auto h = buildHatch(RS_HatchData(false, 1.0, a, "ANSI31"));
        REQUIRE(h->getUpdateError() == RS_Hatch::HATCH_OK);
        // Hatch pattern area is invariant under rotation; solid and pattern
        // use the same boundary so their centroids and tensors agree in WCS.
        checkHatchMoments(*h, area, centroid, central, 22.4, 1e-10);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: hyperbola segment on both branches",
          "[lc-hatchfix][moments]") {
    // Same construction as #2559 (hyperbola from phi=-0.5 to phi=1.2 with
    // a=2, b=1, theta=25deg, c=(3,-2), closed by a chord). Both branches
    // have the same area 0.945631933837233 (checked above) but different
    // centroids and central tensors; the WCS answer must come from the GL
    // integrator through momentLineIntegrals, not the stale closed form.
    const double th = 25.0 * M_PI / 180.0;
    SECTION("right branch (reversed=false)") {
        LC_HyperbolaData d(RS_Vector(3, -2),
                           RS_Vector(2.0 * std::cos(th), 2.0 * std::sin(th)),
                           0.5, -0.5, 1.2, false);
        RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(&hatch);
        hatch.addEntity(loop);
        auto* hb = new LC_Hyperbola(loop, d);
        loop->addEntity(hb);
        loop->addEntity(new RS_Line(loop, hb->getEndpoint(), hb->getStartpoint()));
        hatch.update();
        REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(hatch, 0.945631933837233,
                          RS_Vector(5.18604044469351, -0.494928732544125),
                          {0.0363376945360846, 0.280534794376385,
                           0.0623564313990398},
                          5.0, 1e-10);
    }
    SECTION("left branch (reversed=true)") {
        LC_HyperbolaData d(RS_Vector(3, -2),
                           RS_Vector(2.0 * std::cos(th), 2.0 * std::sin(th)),
                           0.5, -0.5, 1.2, true);
        RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(&hatch);
        hatch.addEntity(loop);
        auto* hb = new LC_Hyperbola(loop, d);
        loop->addEntity(hb);
        loop->addEntity(new RS_Line(loop, hb->getEndpoint(), hb->getStartpoint()));
        hatch.update();
        REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(hatch, 0.945631933837233,
                          RS_Vector(0.441888806944747, -2.70716297267495),
                          {0.241047532237592, 0.0758249566748777,
                           -0.109415517914656},
                          5.0, 1e-10);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: closed spline diamond off the origin",
          "[lc-hatchfix][moments]") {
    // makeClosedSplineHatch((10, 5)): a closed quadratic B-spline diamond of
    // radius 1 centred on (10, 5). Enclosed area 5/3, central tensor is
    // isotropic with Ixx=Iyy=31/140 and Ixy=0. Before the full GL pipeline
    // the moments came out about the world origin, not the centroid, so
    // the central tensor on an off-origin diamond was wildly wrong.
    std::unique_ptr<RS_Hatch> hatch(makeClosedSplineHatch(RS_Vector(10, 5)));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    checkHatchMoments(*hatch, 5.0 / 3.0, RS_Vector(10, 5),
                      {31.0 / 140.0, 31.0 / 140.0, 0.0}, 3.0, 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: open spline lens off the origin",
          "[lc-hatchfix][moments]") {
    // Lens with the open control net (9,5),(9.5,6.2),(10.5,6.2),(11,5) and
    // a closing chord from (11, 5) back to (9, 5). Area 1.6, centroid
    // (10, 5.48); the open spline contributes to centroid/tensor through
    // the GL quadrature on each quadratic segment plus the closing chord.
    RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
    auto* loop = new RS_EntityContainer(&hatch);
    hatch.addEntity(loop);
    LC_SplinePointsData sd(/*closed=*/false, /*cut=*/false);
    sd.useControlPoints = true;
    sd.controlPoints = {{9.0, 5.0}, {9.5, 6.2}, {10.5, 6.2}, {11.0, 5.0}};
    loop->addEntity(new LC_SplinePoints(loop, std::move(sd)));
    loop->addEntity(new RS_Line(loop, RS_Vector(11.0, 5.0), RS_Vector(9.0, 5.0)));
    hatch.update();
    REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
    checkHatchMoments(hatch, 1.6, RS_Vector(10.0, 5.48),
                      {0.32, 0.157988571428571, 0.0}, 2.5, 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_FilterDXFRW: spline lens hatch fixture imports with exact moments",
          "[lc-hatchfix][moments]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    RS_Graphic g;
    REQUIRE(lc::test::importDrawing(
        g,
        std::filesystem::path(LIBRECAD_TEST_DIR) / "dxf" /
            "hatch_moments_spline_lens_10_5.dxf",
        RS2::FormatDXFRW));
    RS_Hatch* hatch = nullptr;
    int count = 0;
    for (RS_Entity* e :
         lc::LC_ContainerTraverser{g, RS2::ResolveAll}.entities()) {
        if (e && e->rtti() == RS2::EntityHatch) {
            ++count;
            if (!hatch) hatch = static_cast<RS_Hatch*>(e);
        }
    }
    REQUIRE(count == 1);
    REQUIRE(hatch != nullptr);
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    checkHatchMoments(*hatch, 1.6, RS_Vector(10.0, 5.48),
                      {0.32, 0.157988571428571, 0.0}, 2.5, 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: half-ellipse off the origin",
          "[lc-hatchfix][moments]") {
    // makeHalfEllipseHatch(3, 2, c) at c in {(0,0), (10,0), (0,5), (10,5)}:
    // area pi * 3 * 2 / 2 = 3 pi = 9.42477796076938;
    // centroid (c.x, c.y + 4 b / (3 pi)) = (c.x, c.y + 8/(3 pi));
    // Ixx_c = pi a^3 b / 8 - 0 = 27 pi / 4;
    // Iyy_c = pi a b^3 / 8 - A * (4 b / (3 pi))^2 = 3 pi - 64/(3 pi).
    // These rotate as a point and tensor; off-origin cases exercise the
    // open-arc parallel-axis-shift path that previously returned garbage
    // on an open elliptic arc whose centre was not at the origin.
    const RS_Vector centres[] = {RS_Vector(0.0, 0.0), RS_Vector(10.0, 0.0),
                                 RS_Vector(0.0, 5.0), RS_Vector(10.0, 5.0)};
    const double area = 9.42477796076938;
    const double cyOffset = 0.848826363156775;  // 4 b / (3 pi) at b = 2
    const LC_SecondMoment central{
        21.2057504117311, 2.63416705551518, 0.0};
    for (const auto& c : centres) {
        INFO("centre (" << c.x << ", " << c.y << ")");
        std::unique_ptr<RS_Hatch> hatch(makeHalfEllipseHatch(3.0, 2.0, c));
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*hatch, area, RS_Vector(c.x, c.y + cyOffset),
                           central, 7.0, 1e-10);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: rotated half-ellipse",
          "[lc-hatchfix][moments]") {
    // phi = 30 degrees, c = (10, 5): the centroid rotates about c; the tensor
    // is R(phi) * M * R(phi)^T. Oracles taken at 40 digits.
    const double phi = 30.0 * M_PI / 180.0;
    std::unique_ptr<RS_Hatch> hatch(
        makeHalfEllipseHatch(3.0, 2.0, RS_Vector(10.0, 5.0), phi));
    REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
    checkHatchMoments(*hatch, 9.42477796076938,
                       RS_Vector(9.57558681842161, 5.73510519389572),
                       {16.5628545726771, 7.27706289456916, 8.04173148749163},
                       7.0, 1e-10);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: elliptic segment forward and reversed",
          "[lc-hatchfix][moments]") {
    // a = 3, b = 2, phi = 30 deg, t in [0.3, 2.4] plus the chord
    // (end -> start). The sector area is 3.71037190005338; central tensor
    // computed by summing the per-edge momentLineIntegrals at 40 digits.
    const double phi = 30.0 * M_PI / 180.0;
    auto buildSegment = [phi](bool reversed) {
        auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(hatch);
        hatch->addEntity(loop);
        RS_EllipseData ed;
        ed.center = RS_Vector(10.0, 5.0);
        ed.majorP = RS_Vector(3.0 * std::cos(phi), 3.0 * std::sin(phi));
        ed.ratio  = 2.0 / 3.0;
        if (reversed) {
            ed.angle1 = 2.4;
            ed.angle2 = 0.3;
            ed.reversed = true;
        } else {
            ed.angle1 = 0.3;
            ed.angle2 = 2.4;
            ed.reversed = false;
        }
        loop->addEntity(new RS_Ellipse(loop, ed));
        auto* e = new RS_Ellipse(loop, ed);
        const RS_Vector start = e->getStartpoint();
        const RS_Vector end = e->getEndpoint();
        delete e;
        loop->addEntity(new RS_Line(loop, end, start));
        hatch->update();
        return std::unique_ptr<RS_Hatch>(hatch);
    };
    for (bool reversed : {false, true}) {
        INFO("reversed = " << reversed);
        auto hatch = buildSegment(reversed);
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(
            *hatch, 3.71037190005338,
            RS_Vector(9.71382018046348, 6.42025760321486),
            {4.58305237975337, 0.973245330164792, 1.74681589740704},
            7.0, 1e-9);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: polyline D-shape with a nearly flat bulge",
          "[lc-hatchfix][moments]") {
    // Vertices (0,0),0; (10,0),0; (10,5),b; (0,5),0; (0,0),0.
    // The near-flat arc on the top edge is where the closed-form Iyy was
    // wildly wrong; the Gauss-Legendre pipeline — now also for the hatch
    // area — stays stable through bulge 1e-6.
    struct Expected {
        double bulge;
        double area;
        double cy;
        double ixx;
        double iyy;
    };
    const Expected rows[] = {
        {1e-4, 50.0033333333400, 2.50016666888907, 416.683333333405,
         104.187501944547},
        {1e-5, 50.0003333333333, 2.50001666668889, 416.668333333333,
         104.168750019445},
        {1e-6, 50.0000333333333, 2.50000166666689, 416.666833333333,
         104.166875000194},
    };
    for (const Expected& row : rows) {
        INFO("bulge = " << row.bulge);
        auto* polyline = new RS_Polyline(nullptr);
        polyline->addVertex(RS_Vector(0.0, 0.0), 0.0);
        polyline->addVertex(RS_Vector(10.0, 0.0), 0.0);
        polyline->addVertex(RS_Vector(10.0, 5.0), row.bulge);
        polyline->addVertex(RS_Vector(0.0, 5.0), 0.0);
        polyline->addVertex(RS_Vector(0.0, 0.0), 0.0);
        auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(hatch);
        hatch->addEntity(loop);
        // Clone the polyline's children: the extractor treats each atomic
        // edge as a loop component (the probe does the same).
        for (RS_Entity* child : *polyline) {
            if (child != nullptr) {
                loop->addEntity(child->clone());
            }
        }
        delete polyline;
        hatch->update();
        std::unique_ptr<RS_Hatch> owner(hatch);
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*hatch, row.area, RS_Vector(5.0, row.cy),
                          {row.ixx, row.iyy, 0.0}, 10.0, 1e-9);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: pattern hatch equals the solid hatch with curved edges",
          "[lc-hatchfix][moments]") {
    lc::test::SourcePatterns patterns;
    // Boundary: rotated half-ellipse at (10, 5), phi = 30 degrees (one
    // loop with an elliptic-arc edge plus the diametric chord), with an
    // r = 0.5 circle island at (9.6, 5.7). The circle sits strictly inside
    // the half-disc (local offset (0.0036, 0.806), clearance >= 0.3 from
    // the chord and the arc). The solid and the ANSI31 pattern must agree
    // on WCS area, centroid and central tensor at every pattern angle.
    const double phi = 30.0 * M_PI / 180.0;
    const RS_Vector majorP(3.0 * std::cos(phi), 3.0 * std::sin(phi));
    auto buildHatch = [&](const RS_HatchData& data) {
        auto h = std::unique_ptr<RS_Hatch>(new RS_Hatch(nullptr, data));
        auto* loop = new RS_EntityContainer(h.get());
        h->addEntity(loop);
        RS_EllipseData ed;
        ed.center = RS_Vector(10.0, 5.0);
        ed.majorP = majorP;
        ed.ratio  = 2.0 / 3.0;
        ed.angle1 = 0.0;
        ed.angle2 = M_PI;
        ed.reversed = false;
        loop->addEntity(new RS_Ellipse(loop, ed));
        loop->addEntity(new RS_Line(loop,
            RS_Vector(10.0, 5.0) - majorP, RS_Vector(10.0, 5.0) + majorP));
        auto* island = new RS_EntityContainer(h.get());
        h->addEntity(island);
        island->addEntity(new RS_Circle(island,
            RS_CircleData{RS_Vector(9.6, 5.7), 0.5}));
        h->update();
        return h;
    };
    auto solid = buildHatch(RS_HatchData(true, 1.0, 0.0, "SOLID"));
    REQUIRE(solid->getUpdateError() == RS_Hatch::HATCH_OK);
    // Oracle: area 8.63937979737193;
    // centroid (9.57336743827812, 5.73829657515897);
    // central 16.513256532916 / 7.22691961323573 / 8.04246578862691.
    const double area = 8.63937979737193;
    const RS_Vector centroid(9.57336743827812, 5.73829657515897);
    const LC_SecondMoment central{16.513256532916, 7.22691961323573,
                                  8.04246578862691};
    checkHatchMoments(*solid, area, centroid, central, 7.0, 1e-11);

    const double angles[] = {0.0, M_PI / 6.0, 37.0 * M_PI / 180.0,
                              M_PI / 2.0, 123.0 * M_PI / 180.0};
    for (double a : angles) {
        INFO("pattern angle " << a);
        auto h = buildHatch(RS_HatchData(false, 1.0, a, "ANSI31"));
        REQUIRE(h->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*h, area, centroid, central, 7.0, 1e-11);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_FilterDXFRW: half-ellipse hatch fixtures import with exact moments",
          "[lc-hatchfix][moments]") {
    lc::test::ensureSettings();
    lc::test::QuietLog logQuiet;
    struct Row {
        const char* path;
        double area;
        RS_Vector centroid;
        LC_SecondMoment central;
    };
    const Row rows[] = {
        {"hatch_moments_half_ellipse_10_5.dxf", 9.42477796076938,
         RS_Vector(10.0, 5.84882636315678),
         {21.2057504117311, 2.63416705551518, 0.0}},
        {"hatch_moments_half_ellipse_rot30_10_5.dxf", 9.42477796076938,
         RS_Vector(9.57558681842161, 5.73510519389572),
         {16.5628545726771, 7.27706289456916, 8.04173148749163}},
    };
    for (const Row& row : rows) {
        INFO(row.path);
        RS_Graphic g;
        REQUIRE(lc::test::importDrawing(
            g, std::filesystem::path(LIBRECAD_TEST_DIR) / "dxf" / row.path,
            RS2::FormatDXFRW));
        RS_Hatch* hatch = nullptr;
        lc::LC_ContainerTraverser traverser(g, RS2::ResolveNone);
        for (RS_Entity* entity = traverser.first(); entity != nullptr;
             entity = traverser.next()) {
            if (entity->rtti() == RS2::EntityHatch) {
                hatch = static_cast<RS_Hatch*>(entity);
                break;
            }
        }
        REQUIRE(hatch != nullptr);
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*hatch, row.area, row.centroid, row.central,
                           7.0, 1e-10);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: D-shape far from the origin",
          "[lc-hatchfix][moments]") {
    // The D-shape of the near-flat-bulge test, offset by (5e5, 5e6).
    // The central tensor must be invariant under translation; before
    // routing the hatch area and raw moments through GL8 about the
    // pivot, Iyy came out negative 5e8 at bulge 1e-4.
    const RS_Vector offset(5e5, 5e6);
    struct Row {
        double bulge;
        double area;
        double cy;
        double ixx;
        double iyy;
    };
    const Row rows[] = {
        {1e-4, 50.0033333333400, 2.50016666888907, 416.683333333405,
         104.187501944547},
        {1e-5, 50.0003333333333, 2.50001666668889, 416.668333333333,
         104.168750019445},
    };
    for (const Row& row : rows) {
        INFO("bulge = " << row.bulge);
        auto* polyline = new RS_Polyline(nullptr);
        polyline->addVertex(offset + RS_Vector(0.0, 0.0), 0.0);
        polyline->addVertex(offset + RS_Vector(10.0, 0.0), 0.0);
        polyline->addVertex(offset + RS_Vector(10.0, 5.0), row.bulge);
        polyline->addVertex(offset + RS_Vector(0.0, 5.0), 0.0);
        polyline->addVertex(offset + RS_Vector(0.0, 0.0), 0.0);
        auto* hatch = new RS_Hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(hatch);
        hatch->addEntity(loop);
        for (RS_Entity* child : *polyline) {
            if (child != nullptr) {
                loop->addEntity(child->clone());
            }
        }
        delete polyline;
        hatch->update();
        std::unique_ptr<RS_Hatch> owner(hatch);
        REQUIRE(hatch->getUpdateError() == RS_Hatch::HATCH_OK);
        const RS_Vector centroid = offset + RS_Vector(5.0, row.cy);
        checkHatchMoments(*hatch, row.area, centroid,
                          {row.ixx, row.iyy, 0.0}, 10.0, 1e-9);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: invariant under move and rotate",
          "[lc-hatchfix][moments]") {
    // The hatch's area and the central tensor must be invariant under a
    // rigid translation, and the central tensor must rotate as a region
    // tensor under rigid rotation. Checked for a rotated half-ellipse (one
    // ellipse arc + chord). The move oracle is translation-invariance;
    // the rotate oracle is before.regionRotated(theta).
    const double phi = 30.0 * M_PI / 180.0;
    const RS_Vector majorP(3.0 * std::cos(phi), 3.0 * std::sin(phi));
    auto build = []() {
        auto h = std::make_unique<RS_Hatch>(nullptr,
            RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(h.get());
        h->addEntity(loop);
        const double ph = 30.0 * M_PI / 180.0;
        const RS_Vector M(3.0 * std::cos(ph), 3.0 * std::sin(ph));
        RS_EllipseData ed;
        ed.center = RS_Vector(10, 5);
        ed.majorP = M;
        ed.ratio = 2.0 / 3.0;
        ed.angle1 = 0.0;
        ed.angle2 = M_PI;
        ed.reversed = false;
        loop->addEntity(new RS_Ellipse(loop, ed));
        loop->addEntity(new RS_Line(loop, RS_Vector(10, 5) - M,
                                          RS_Vector(10, 5) + M));
        h->update();
        return h;
    };
    auto base = build();
    REQUIRE(base->getUpdateError() == RS_Hatch::HATCH_OK);
    const double baseArea = base->getTotalArea();
    const RS_Vector baseC = base->getCentroid();
    const LC_SecondMoment baseM = base->getMomentOfInertia();

    SECTION("move by (1234.5, -678.25)") {
        auto h = build();
        const RS_Vector d(1234.5, -678.25);
        h->move(d);
        h->update();
        REQUIRE(h->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*h, baseArea, baseC + d, baseM, 7.0, 1e-10);
    }
    SECTION("move by (5e5, 5e6)") {
        auto h = build();
        const RS_Vector d(5e5, 5e6);
        h->move(d);
        h->update();
        REQUIRE(h->getUpdateError() == RS_Hatch::HATCH_OK);
        checkHatchMoments(*h, baseArea, baseC + d, baseM, 7.0, 1e-9);
    }
    SECTION("rotate about (3, 4) by 0.7") {
        auto h = build();
        const RS_Vector pvt(3, 4);
        const double theta = 0.7;
        const RS_Vector av = RS_Vector::polar(1.0, theta);
        h->rotate(pvt, av);
        h->update();
        REQUIRE(h->getUpdateError() == RS_Hatch::HATCH_OK);
        RS_Vector expC = baseC;
        expC.rotate(pvt, av);
        const LC_SecondMoment expM = baseM.regionRotated(theta);
        checkHatchMoments(*h, baseArea, expC, expM, 7.0, 1e-10);
        // Principal moments avg +- sqrt(delta^2 + ixy^2) are invariant.
        const double avg0 = 0.5 * (baseM.ixx + baseM.iyy);
        const double del0 = 0.5 * (baseM.ixx - baseM.iyy);
        const double rad0 = std::hypot(del0, baseM.ixy);
        const LC_SecondMoment m = h->getMomentOfInertia();
        const double avg = 0.5 * (m.ixx + m.iyy);
        const double del = 0.5 * (m.ixx - m.iyy);
        const double rad = std::hypot(del, m.ixy);
        REQUIRE_THAT(avg, Catch::Matchers::WithinAbs(avg0, 1e-10 * std::abs(avg0)));
        REQUIRE_THAT(rad, Catch::Matchers::WithinAbs(rad0, 1e-10 * rad0));
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("RS_Hatch moments: rotated rectangle at UTM coordinates",
          "[lc-hatchfix][moments]") {
    // Rotated 10x4 rectangle: corners C + R(0.3)(+-5, +-2), traversed CCW.
    // The expected central tensor is invariant under translation; summing
    // the raw moments around the WCS origin and then subtracting A*C*C
    // leaves a catastrophic cancellation at survey-scale centres unless
    // the integrator integrates about the pivot (bbox centre).
    const double rot = 0.3;
    const double c = std::cos(rot);
    const double s = std::sin(rot);
    const double hx = 5.0;
    const double hy = 2.0;
    const RS_Vector offs[] = {
        {+hx, +hy}, {-hx, +hy}, {-hx, -hy}, {+hx, -hy}};
    const RS_Vector centres[] = {RS_Vector(5e5, 5e6), RS_Vector(3e6, 6e6)};

    for (const RS_Vector& C : centres) {
        INFO("centre = (" << C.x << ", " << C.y << ")");
        RS_Vector corners[4];
        for (int i = 0; i < 4; ++i) {
            corners[i] = RS_Vector(C.x + c * offs[i].x - s * offs[i].y,
                                   C.y + s * offs[i].x + c * offs[i].y);
        }
        // CCW walk: (+hx, +hy) -> (-hx, +hy) is a left-going top edge of
        // the un-rotated axis frame but the enclosed region is to the right
        // of travel; swap to (-,+)->(+,+)->(+,-)->(-,-) for CCW signed area.
        RS_Hatch hatch(nullptr, RS_HatchData(true, 1.0, 0.0, "SOLID"));
        auto* loop = new RS_EntityContainer(&hatch);
        hatch.addEntity(loop);
        const int order[] = {1, 0, 3, 2};
        for (int k = 0; k < 4; ++k) {
            const RS_Vector& p = corners[order[k]];
            const RS_Vector& q = corners[order[(k + 1) % 4]];
            loop->addEntity(new RS_Line(loop, p, q));
        }
        hatch.update();
        REQUIRE(hatch.getUpdateError() == RS_Hatch::HATCH_OK);
        // Area is 40 up to the input corner noise at UTM scale.
        REQUIRE_THAT(hatch.getTotalArea(),
                     Catch::Matchers::WithinAbs(40.0, 1e-6));
        const RS_Vector cg = hatch.getCentroid();
        REQUIRE(cg.valid);
        // Centroid is at C up to 1e-8.
        REQUIRE_THAT(cg.x, Catch::Matchers::WithinAbs(C.x, 1e-8));
        REQUIRE_THAT(cg.y, Catch::Matchers::WithinAbs(C.y, 1e-8));
        // Central tensor matches R(rot) * diag * R(rot)^T on a 10 x 4 box:
        //   Ixx0 = 10 * 4^3 / 12 = 10 * 64 / 12 = 53.333...
        //   Iyy0 = 4 * 10^3 / 12 = 333.333...
        //   Rotated: ixx = c^2 * Iyy0 + s^2 * Ixx0, iyy = s^2*Iyy0 + c^2*Ixx0,
        //   ixy = c*s * (Iyy0 - Ixx0). But our loop walks the rotated frame
        //   via +hx = long axis of the local x direction, so the pre-rot
        //   values are 4 * 10^3 / 12 and 10 * 4^3 / 12 as above.
        const double ixx0 = 4.0 * 10.0 * 10.0 * 10.0 / 12.0;  // 333.333...
        const double iyy0 = 10.0 * 4.0 * 4.0 * 4.0 / 12.0;    // 53.333...
        const double ixxExp = c * c * ixx0 + s * s * iyy0;
        const double iyyExp = s * s * ixx0 + c * c * iyy0;
        const double ixyExp = c * s * (ixx0 - iyy0);
        const LC_SecondMoment m = hatch.getMomentOfInertia();
        // Rel 1e-9 of A * L^2 = 40 * 10.8^2 ~ 4666 is about 4.7e-6.
        const double tol = 1e-9 * 40.0 * 10.8 * 10.8;
        REQUIRE_THAT(m.ixx, Catch::Matchers::WithinAbs(ixxExp, tol));
        REQUIRE_THAT(m.iyy, Catch::Matchers::WithinAbs(iyyExp, tol));
        REQUIRE_THAT(m.ixy, Catch::Matchers::WithinAbs(ixyExp, tol));
    }
}

