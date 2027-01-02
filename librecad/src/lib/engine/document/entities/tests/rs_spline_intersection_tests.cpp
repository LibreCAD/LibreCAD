/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Analytic RS_Spline intersections: count, residual, domain and distinct roots.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "lc_hyperbola.h"
#include "lc_parabola.h"
#include "lc_splinebuilders.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_constructionline.h"
#include "rs_ellipse.h"
#include "rs_information.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_spline.h"

using Catch::Approx;

namespace {

std::vector<RS_Vector> distinctHits(const RS_VectorSolutions& hits) {
    std::vector<RS_Vector> points;
    for (const RS_Vector& hit : hits) {
        if (!hit.valid) {
            continue;
        }
        const bool duplicate = std::any_of(points.begin(), points.end(), [&](const RS_Vector& kept) {
            return kept.distanceTo(hit) <= 1e-8 * std::max({1.0, std::abs(hit.x), std::abs(hit.y)});
        });
        if (!duplicate) {
            points.push_back(hit);
        }
    }
    std::sort(points.begin(), points.end(), [](const RS_Vector& a, const RS_Vector& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    return points;
}

RS_Spline quadraticPeak(const RS_Vector& shift = {}, const double scale = 1.0) {
    RS_Spline spline = makeSpline(2, {
        RS_Vector(0, 0) * scale + shift,
        RS_Vector(1, 2) * scale + shift,
        RS_Vector(2, 0) * scale + shift
    }, {0, 0, 0, 1, 1, 1});
    spline.update();
    return spline;
}

void requireResidual(const RS_Spline& spline, const RS_Entity& other, const RS_Vector& hit,
                     const double margin) {
    REQUIRE(hit.valid);
    CHECK(spline.isPointOnEntity(hit, margin));
    CHECK(other.isPointOnEntity(hit, margin));
    double t0 = 0;
    double t1 = 0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    CHECK(t1 > t0);
}

void requirePublished(const RS_Spline& spline, const RS_Entity& other,
                      const std::vector<RS_Vector>& expected, const double margin) {
    const auto direct = distinctHits(spline.getIntersection(&other));
    const auto published = distinctHits(RS_Information::getIntersection(&spline, &other, true));
    const auto reversed = distinctHits(RS_Information::getIntersection(&other, &spline, true));
    if (direct.size() != expected.size()) {
        for (const RS_Vector& hit : direct) {
            UNSCOPED_INFO("direct hit " << hit.x << " " << hit.y);
        }
    }
    REQUIRE(direct.size() == expected.size());
    REQUIRE(published.size() == expected.size());
    REQUIRE(reversed.size() == expected.size());
    REQUIRE(spline.getIntersection(&other).size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        CHECK(direct[i].x == Approx(expected[i].x).margin(margin));
        CHECK(direct[i].y == Approx(expected[i].y).margin(margin));
        CHECK(published[i].distanceTo(expected[i]) <= margin);
        CHECK(reversed[i].distanceTo(expected[i]) <= margin);
        requireResidual(spline, other, direct[i], margin);
    }
}

} // namespace

TEST_CASE("Quadratic spline line intersections keep tangents and shallow secants",
          "[RS_Spline][intersection][spline-intersect]") {
    const RS_Spline spline = quadraticPeak();
    const RS_Line tangent(RS_Vector(-1, 1), RS_Vector(3, 1));
    requirePublished(spline, tangent, {RS_Vector(1, 1)}, 1e-7);

    const RS_Line shallow(RS_Vector(-1, 1.0 - 1e-4), RS_Vector(3, 1.0 - 1e-4));
    const double height = 1.0 - 1e-4;
    const double root = std::sqrt(1.0 - height);
    const double left = 0.5 * (1.0 - root);
    const double right = 0.5 * (1.0 + root);
    requirePublished(spline, shallow,
                     {RS_Vector(2.0 * left, height), RS_Vector(2.0 * right, height)}, 1e-7);

    const RS_Line exterior(RS_Vector(-1, 1.1), RS_Vector(3, 1.1));
    requirePublished(spline, exterior, {}, 1e-7);

    const RS_Line reversed(RS_Vector(3, 1), RS_Vector(-1, 1));
    requirePublished(spline, reversed, {RS_Vector(1, 1)}, 1e-7);
}

TEST_CASE("Quadratic spline intersections survive scale and translation",
          "[RS_Spline][intersection][spline-intersect]") {
    const RS_Vector shift(1e6, -2e6);
    const RS_Spline moved = quadraticPeak(shift, 1.0);
    const RS_Line line(RS_Vector(-1, 1) + shift, RS_Vector(3, 1) + shift);
    requirePublished(moved, line, {RS_Vector(1, 1) + shift}, 1e-5);

    const RS_Spline scaled = quadraticPeak({}, 1e3);
    const RS_Line scaledLine(RS_Vector(-1e3, 1e3), RS_Vector(3e3, 1e3));
    requirePublished(scaled, scaledLine, {RS_Vector(1e3, 1e3)}, 1e-4);

    const RS_Circle circle(RS_CircleData(RS_Vector(1, 0) + shift, 1.0));
    requirePublished(moved, circle,
                     {RS_Vector(0, 0) + shift, RS_Vector(1, 1) + shift, RS_Vector(2, 0) + shift},
                     1e-5);
}

TEST_CASE("Quadratic spline conic intersections publish each distinct root once",
          "[RS_Spline][intersection][spline-intersect]") {
    const RS_Spline spline = quadraticPeak();
    const RS_Circle circle(RS_CircleData({1, 0}, 1.0));
    requirePublished(spline, circle, {RS_Vector(0, 0), RS_Vector(1, 1), RS_Vector(2, 0)}, 1e-7);

    const RS_Circle shallow(RS_CircleData({1, 0}, 1.0 - 1e-4));
    const auto shallowHits = distinctHits(spline.getIntersection(&shallow));
    REQUIRE(shallowHits.size() == 4);
    for (const RS_Vector& hit : shallowHits) {
        requireResidual(spline, shallow, hit, 1e-7);
    }
    CHECK(RS_Information::getIntersection(&spline, &shallow, true).size() == 4);

    const RS_Circle exterior(RS_CircleData({1, 0}, 0.5));
    requirePublished(spline, exterior, {}, 1e-7);

    const RS_Ellipse ellipse(nullptr, RS_EllipseData{{1, 0}, {2, 0}, 0.5, 0, 0, false});
    requirePublished(spline, ellipse, {RS_Vector(1, 1)}, 1e-7);

    const RS_Ellipse shallowEllipse(nullptr, RS_EllipseData{{1, 0}, {2, 0}, (1.0 - 1e-4) / 2.0, 0, 0, false});
    const auto ellipseHits = distinctHits(spline.getIntersection(&shallowEllipse));
    REQUIRE(ellipseHits.size() == 2);
    for (const RS_Vector& hit : ellipseHits) {
        requireResidual(spline, shallowEllipse, hit, 1e-6);
    }

    const RS_Arc arc(RS_ArcData({1, 0}, 1.0, 0.0, std::acos(-1.0), false));
    requirePublished(spline, arc, {RS_Vector(0, 0), RS_Vector(1, 1), RS_Vector(2, 0)}, 1e-7);
    const RS_Arc lower(RS_ArcData({1, 0}, 1.0, std::acos(-1.0), 2.0 * std::acos(-1.0), false));
    requirePublished(spline, lower, {RS_Vector(0, 0), RS_Vector(2, 0)}, 1e-7);

    const RS_Ellipse ellipticArc(nullptr, RS_EllipseData{{1, 0}, {2, 0}, 0.5, 0.0, std::acos(-1.0), false});
    requirePublished(spline, ellipticArc, {RS_Vector(1, 1)}, 1e-7);
    const RS_Ellipse lowerEllipse(nullptr, RS_EllipseData{{1, 0}, {2, 0}, 0.5, std::acos(-1.0), 2.0 * std::acos(-1.0), false});
    requirePublished(spline, lowerEllipse, {}, 1e-7);
}

TEST_CASE("A spline intersects a spline-points curve on the shared locus",
          "[RS_Spline][intersection][spline-intersect]") {
    RS_Spline cubic = makeSpline(3, {{0, 0}, {0, 2}, {2, 2}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    cubic.update();

    LC_SplinePointsData lineData{false, false};
    lineData.useControlPoints = true;
    lineData.controlPoints = {{-1, 1.2}, {3, 1.2}};
    LC_SplinePoints line(nullptr, lineData);
    line.update();
    const double disc = std::sqrt(0.2);
    const auto cubicPoint = [](const double t) {
        const double u = 1.0 - t;
        return RS_Vector(6.0 * u * t * t + 2.0 * t * t * t, 6.0 * u * u * t + 6.0 * u * t * t);
    };
    requirePublished(cubic, line, {cubicPoint((1.0 - disc) / 2.0), cubicPoint((1.0 + disc) / 2.0)}, 1e-6);
    const auto sortedHits = [](RS_VectorSolutions hits) {
        std::vector<RS_Vector> points;
        for (const RS_Vector& hit : hits) {
            if (hit.valid) {
                points.push_back(hit);
            }
        }
        std::sort(points.begin(), points.end(), [](const RS_Vector& a, const RS_Vector& b) {
            return a.x < b.x || (a.x == b.x && a.y < b.y);
        });
        return points;
    };
    const auto direct = sortedHits(LC_SplinePoints::getIntersection(&line, &cubic));
    const auto directReversed = sortedHits(LC_SplinePoints::getIntersection(&cubic, &line));
    REQUIRE(direct.size() == 2);
    REQUIRE(directReversed.size() == 2);
    CHECK(direct[0].distanceTo(cubicPoint((1.0 - disc) / 2.0)) <= 1e-6);
    CHECK(direct[1].distanceTo(cubicPoint((1.0 + disc) / 2.0)) <= 1e-6);
    CHECK(directReversed[0].distanceTo(direct[0]) <= 1e-8);
    CHECK(directReversed[1].distanceTo(direct[1]) <= 1e-8);

    LC_SplinePointsData missData{false, false};
    missData.useControlPoints = true;
    missData.controlPoints = {{-1, 3}, {3, 3}};
    LC_SplinePoints miss(nullptr, missData);
    miss.update();
    requirePublished(cubic, miss, {}, 1e-6);
    CHECK(LC_SplinePoints::getIntersection(&miss, &cubic).empty());
    CHECK(LC_SplinePoints::getIntersection(&cubic, &miss).empty());

    const RS_Spline peak = quadraticPeak();
    LC_SplinePointsData tangentData{false, false};
    tangentData.useControlPoints = true;
    tangentData.controlPoints = {{0, 1}, {1, 1}, {2, 1}};
    LC_SplinePoints tangent(nullptr, tangentData);
    tangent.update();
    requirePublished(peak, tangent, {RS_Vector(1, 1)}, 1e-6);
}

TEST_CASE("Nested quadratic spline pairs recover the shared tangent",
          "[RS_Spline][intersection][spline-intersect]") {
    RS_Spline first = quadraticPeak();
    RS_Spline second = makeSpline(2, {{0, 1}, {1, 1}, {2, 1}}, {0, 0, 0, 1, 1, 1});
    second.update();
    requirePublished(first, second, {RS_Vector(1, 1)}, 1e-6);

    RS_Spline chord = makeSpline(2, {{0, 0}, {1, 0}, {2, 0}}, {0, 0, 0, 1, 1, 1});
    chord.update();
    const auto ends = distinctHits(first.getIntersection(&chord));
    REQUIRE(ends.size() == 2);
    CHECK(ends[0].distanceTo(RS_Vector(0, 0)) <= 1e-6);
    CHECK(ends[1].distanceTo(RS_Vector(2, 0)) <= 1e-6);

    RS_Spline multi = makeSpline(2, {{0, 0}, {1, 2}, {2, 0}, {3, 2}, {4, 0}},
                                 {0, 0, 0, 1, 2, 3, 3, 3});
    multi.update();
    const RS_Line peaks(RS_Vector(-1, 1), RS_Vector(5, 1));
    requirePublished(multi, peaks, {
        RS_Vector(0.6111111111111112, 1),
        RS_Vector(1.5, 1),
        RS_Vector(2.5, 1),
        RS_Vector(3.388888888888889, 1)
    }, 1e-6);
}

TEST_CASE("Cubic spline line intersection matches an independent sample",
          "[RS_Spline][intersection][spline-intersect]") {
    RS_Spline cubic = makeSpline(3, {{0, 0}, {0, 2}, {2, 2}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    cubic.update();
    const RS_Line line(RS_Vector(-1, 1), RS_Vector(3, 1));
    const auto hits = distinctHits(cubic.getIntersection(&line));
    REQUIRE(hits.size() == 2);
    for (const RS_Vector& hit : hits) {
        requireResidual(cubic, line, hit, 1e-6);
        CHECK(hit.y == Approx(1.0).margin(1e-6));
    }
    CHECK(RS_Information::getIntersection(&cubic, &line, true).size() == 2);
}

TEST_CASE("A spline intersects an infinite construction line on the curve",
          "[RS_Spline][intersection][spline-intersect]") {
    RS_Spline cubic = makeSpline(3, {{0, 0}, {0, 2}, {2, 2}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    cubic.update();
    const RS_Vector first(0.37390096630005892, 1.2);
    const RS_Vector second(1.626099033699941, 1.2);

    const RS_ConstructionLine crossing(nullptr, RS_ConstructionLineData({-1, 1.2}, {3, 1.2}));
    requirePublished(cubic, crossing, {first, second}, 1e-6);

    // The defining points sit between the two crossings. A finite line on
    // that span misses the curve, and the construction line still meets it.
    const RS_Line shortLine(RS_Vector(0.8, 1.2), RS_Vector(1.2, 1.2));
    CHECK(RS_Information::getIntersection(&cubic, &shortLine, true).empty());
    const RS_ConstructionLine shortSpan(nullptr, RS_ConstructionLineData({0.8, 1.2}, {1.2, 1.2}));
    requirePublished(cubic, shortSpan, {first, second}, 1e-6);

    const RS_ConstructionLine exterior(nullptr, RS_ConstructionLineData({-1, 1.6}, {3, 1.6}));
    requirePublished(cubic, exterior, {}, 1e-6);

    const RS_ConstructionLine degenerate(nullptr, RS_ConstructionLineData({1, 1.2}, {1, 1.2}));
    CHECK_FALSE(cubic.usesCurveIntersection(&degenerate));
    CHECK(cubic.getIntersection(&degenerate).empty());
}

TEST_CASE("A spline intersects a polyline container on the child curve",
          "[RS_Spline][intersection][spline-intersect]") {
    RS_Spline cubic = makeSpline(3, {{0, 0}, {0, 2}, {2, 2}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    cubic.update();
    const RS_Vector first(0.37390096630005892, 1.2);
    const RS_Vector second(1.626099033699941, 1.2);

    RS_Polyline crossing(nullptr);
    crossing.addVertex(RS_Vector{-1, 1.2});
    crossing.addVertex(RS_Vector{3, 1.2});
    CHECK(cubic.usesCurveIntersection(&crossing));
    requirePublished(cubic, crossing, {first, second}, 1e-6);

    const RS_Line upright(RS_Vector(first.x, 0.0), RS_Vector(first.x, 2.0));
    const auto lineHits = distinctHits(RS_Information::getIntersection(&upright, &crossing, true));
    REQUIRE(lineHits.size() == 1);
    CHECK(lineHits[0].distanceTo(first) <= 1e-6);

    RS_Polyline exterior(nullptr);
    exterior.addVertex(RS_Vector{-1, 1.6});
    exterior.addVertex(RS_Vector{3, 1.6});
    requirePublished(cubic, exterior, {}, 1e-6);

    const RS_Polyline empty(nullptr);
    CHECK_FALSE(cubic.usesCurveIntersection(&empty));
    CHECK(RS_Information::getIntersection(&cubic, &empty, true).empty());
}

TEST_CASE("A spline intersects a finite parabola or hyperbola on the span",
          "[RS_Spline][intersection][spline-intersect]") {
    const LC_ParabolaData parabolaData({RS_Vector{-1, 0.25}, RS_Vector{0, -0.25}, RS_Vector{1, 0.25}});
    REQUIRE(parabolaData.isValid());
    const LC_Parabola parabola(nullptr, parabolaData);

    RS_Spline chord = makeSpline(2, {{-2, 0.1}, {0, 0.1}, {2, 0.1}}, {0, 0, 0, 1, 1, 1});
    chord.update();
    const double abscissa = std::sqrt(0.4);
    requirePublished(chord, parabola, {RS_Vector(-abscissa, 0.1), RS_Vector(abscissa, 0.1)}, 1e-6);

    RS_Spline exterior = makeSpline(2, {{-2, 0.3}, {0, 0.3}, {2, 0.3}}, {0, 0, 0, 1, 1, 1});
    exterior.update();
    requirePublished(exterior, parabola, {}, 1e-6);

    const RS_Spline peak = quadraticPeak();
    requirePublished(peak, parabola, {RS_Vector(0, 0)}, 1e-6);
    CHECK_FALSE(parabola.isPointOnEntity(RS_Vector(1.6, 0.64), 1e-6));

    RS_Spline cubic = makeSpline(3, {{0, 0}, {0, 2}, {2, 2}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    cubic.update();
    requirePublished(cubic, parabola, {RS_Vector(0, 0)}, 1e-6);
    CHECK_FALSE(parabola.isPointOnEntity(RS_Vector(1.8445420032585624, 0.8505838004462785), 1e-6));

    const LC_Hyperbola hyperbola(nullptr, LC_HyperbolaData({0, 0}, {2, 0}, 0.5, -1.0, 1.0, false));
    REQUIRE(hyperbola.isValid());
    RS_Spline cross = makeSpline(2, {{2, 0.75}, {3, 0.75}, {4, 0.75}}, {0, 0, 0, 1, 1, 1});
    cross.update();
    requirePublished(cross, hyperbola, {RS_Vector(2.5, 0.75)}, 1e-6);

    RS_Spline left = makeSpline(2, {{-4, 0.75}, {-3, 0.75}, {-2, 0.75}}, {0, 0, 0, 1, 1, 1});
    left.update();
    requirePublished(left, hyperbola, {}, 1e-6);

    RS_SplineData closedData(2, true);
    closedData.controlPoints = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    closedData.weights = {1, 1, 1, 1};
    RS_Spline closed(nullptr, closedData);
    closed.update();
    const auto closedHits = distinctHits(closed.getIntersection(&parabola));
    REQUIRE(closedHits.size() == 2);
    for (const RS_Vector& hit : closedHits) {
        requireResidual(closed, parabola, hit, 1e-6);
        CHECK(std::abs(hit.x) == Approx(0.983305).margin(1e-5));
    }
    CHECK(RS_Information::getIntersection(&closed, &parabola, true).size() == 2);
}
