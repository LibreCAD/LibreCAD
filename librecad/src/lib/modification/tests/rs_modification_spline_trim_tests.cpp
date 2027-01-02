/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trim and divide against an RS_Spline use the curve, not the display chords.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include <QtAlgorithms>

#include "lc_division.h"
#include "lc_parabola.h"
#include "rs_arc.h"
#include "rs_constructionline.h"
#include "rs_entitycontainer.h"
#include "rs_information.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_modification.h"
#include "rs_spline.h"
#include "lc_splinepoints.h"

using Catch::Approx;

namespace {

RS_Vector cubicPoint(const double t) {
    const double u = 1.0 - t;
    const double x = 6.0 * u * t * t + 2.0 * t * t * t;
    const double y = 6.0 * u * u * t + 6.0 * u * t * t;
    return {x, y};
}

double curveResidual(const RS_Vector& hit) {
    // A 20000-step sample of this cubic can sit about 2.5e-5 from a point that
    // is already on the curve. Refine the nearest parameter before measuring.
    double bestT = 0.0;
    double best = 1e9;
    constexpr int samples = 2000;
    for (int i = 0; i <= samples; ++i) {
        const double t = static_cast<double>(i) / samples;
        const double distance = cubicPoint(t).distanceTo(hit);
        if (distance < best) {
            best = distance;
            bestT = t;
        }
    }
    double lo = std::max(0.0, bestT - 1.0 / samples);
    double hi = std::min(1.0, bestT + 1.0 / samples);
    for (int i = 0; i < 60; ++i) {
        const double left = lo + (hi - lo) / 3.0;
        const double right = hi - (hi - lo) / 3.0;
        if (cubicPoint(left).distanceTo(hit) < cubicPoint(right).distanceTo(hit)) {
            hi = right;
        } else {
            lo = left;
        }
    }
    return cubicPoint(0.5 * (lo + hi)).distanceTo(hit);
}

RS_Spline cubicSpline() {
    RS_SplineData data(3, false);
    data.controlPoints = {{0, 0}, {0, 2}, {2, 2}, {2, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights = {1, 1, 1, 1};
    RS_Spline spline(nullptr, data);
    spline.update();
    return spline;
}

std::vector<RS_Vector> analyticHits() {
    const double disc = std::sqrt(0.2);
    const double t0 = (1.0 - disc) / 2.0;
    const double t1 = (1.0 + disc) / 2.0;
    std::vector<RS_Vector> hits{cubicPoint(t0), cubicPoint(t1)};
    std::sort(hits.begin(), hits.end(), [](const RS_Vector& a, const RS_Vector& b) {
        return a.x < b.x;
    });
    return hits;
}

} // namespace

TEST_CASE("Trimming a line against a cubic spline uses the curve intersection",
          "[rs_modification][trim][spline-trim]") {
    RS_Spline spline = cubicSpline();
    RS_Line line{nullptr, RS_Vector{-1.0, 1.2}, RS_Vector{3.0, 1.2}};
    const auto expected = analyticHits();

    LC_DocumentModificationBatch ctx;
    const LC_TrimResult result = RS_Modification::trim(RS_Vector{2.5, 1.2}, &line,
                                                       RS_Vector{1.0, 1.2}, &spline,
                                                       false, ctx);
    REQUIRE(result.trimmed1 != nullptr);
    const RS_Vector end = result.trimmed1->getEndpoint();
    const RS_Vector start = result.trimmed1->getStartpoint();
    const RS_Vector trimmed = end.distanceTo(expected[1]) < start.distanceTo(expected[1]) ? end : start;
    CHECK(trimmed.distanceTo(expected[1]) <= 1e-6);
    CHECK(curveResidual(trimmed) <= 1e-6);
    CHECK(spline.isPointOnEntity(trimmed, 1e-6));
    // The display chord crosses y=1.2 near x=1.62510, about 7.5e-4 off the curve.
    CHECK(std::abs(trimmed.x - 1.6251041666666666) > 5e-4);

    qDeleteAll(ctx.entitiesToAdd);
}

TEST_CASE("Dividing a line against a cubic spline collects the curve intersections",
          "[lc_division][spline-trim]") {
    RS_Spline spline = cubicSpline();
    RS_EntityContainer drawing;
    drawing.addEntity(spline.clone());
    RS_Line line{nullptr, RS_Vector{-1.0, 1.2}, RS_Vector{3.0, 1.2}};
    LC_Division division{&drawing};
    QVector<RS_Vector> hits = division.collectAllIntersectionsWithEntity(&line);
    std::vector<RS_Vector> points;
    for (const RS_Vector& hit : hits) {
        if (hit.valid) {
            points.push_back(hit);
        }
    }
    std::sort(points.begin(), points.end(), [](const RS_Vector& a, const RS_Vector& b) {
        return a.x < b.x;
    });
    const auto expected = analyticHits();
    REQUIRE(points.size() == expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        CHECK(points[i].distanceTo(expected[i]) <= 1e-6);
        CHECK(curveResidual(points[i]) <= 1e-6);
    }
}

TEST_CASE("A closed spline intersects a line on the curve",
          "[RS_Spline][intersection][spline-trim]") {
    RS_SplineData closedData(2, true);
    closedData.controlPoints = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    closedData.weights = {1, 1, 1, 1};
    RS_Spline closed(nullptr, closedData);
    closed.update();
    RS_Line line{nullptr, RS_Vector{-1.0, 1.0}, RS_Vector{3.0, 1.0}};
    CHECK(closed.usesCurveIntersection(&line));
    const RS_VectorSolutions hits = RS_Information::getIntersection(&closed, &line, true);
    REQUIRE(hits.size() == 2);
    std::vector<RS_Vector> points;
    for (const RS_Vector& hit : hits) {
        if (hit.valid) {
            points.push_back(hit);
        }
    }
    std::sort(points.begin(), points.end(), [](const RS_Vector& a, const RS_Vector& b) {
        return a.x < b.x;
    });
    REQUIRE(points.size() == 2);
    CHECK(points[0].distanceTo(RS_Vector{0.0, 1.0}) <= 1e-6);
    CHECK(points[1].distanceTo(RS_Vector{2.0, 1.0}) <= 1e-6);
    CHECK(closed.isPointOnEntity(points[0], 1e-6));
    CHECK(closed.isPointOnEntity(points[1], 1e-6));

    RS_EntityContainer drawing;
    drawing.addEntity(closed.clone());
    LC_Division division{&drawing};
    QVector<RS_Vector> divided = division.collectAllIntersectionsWithEntity(&line);
    std::vector<RS_Vector> dividedPoints;
    for (const RS_Vector& hit : divided) {
        if (hit.valid) {
            dividedPoints.push_back(hit);
        }
    }
    std::sort(dividedPoints.begin(), dividedPoints.end(), [](const RS_Vector& a, const RS_Vector& b) {
        return a.x < b.x;
    });
    REQUIRE(dividedPoints.size() == 2);
    CHECK(dividedPoints[0].distanceTo(RS_Vector{0.0, 1.0}) <= 1e-6);
    CHECK(dividedPoints[1].distanceTo(RS_Vector{2.0, 1.0}) <= 1e-6);

    LC_DocumentModificationBatch ctx;
    const LC_TrimResult trimmed = RS_Modification::trim(RS_Vector{2.5, 1.0}, &line,
                                                        RS_Vector{1.0, 1.0}, &closed,
                                                        false, ctx);
    REQUIRE(trimmed.trimmed1 != nullptr);
    const RS_Vector end = trimmed.trimmed1->getEndpoint();
    const RS_Vector start = trimmed.trimmed1->getStartpoint();
    const RS_Vector cut = end.distanceTo(RS_Vector{2.0, 1.0}) < start.distanceTo(RS_Vector{2.0, 1.0})
        ? end : start;
    CHECK(cut.distanceTo(RS_Vector{2.0, 1.0}) <= 1e-6);
    CHECK(closed.isPointOnEntity(cut, 1e-6));
    qDeleteAll(ctx.entitiesToAdd);
}

TEST_CASE("A spline meets a spline-points curve and a bounded arc on the curve",
          "[RS_Spline][intersection][spline-trim][lc_division]") {
    RS_Spline open = cubicSpline();
    LC_SplinePointsData pointsData{false, false};
    pointsData.useControlPoints = true;
    pointsData.controlPoints = {{-1, 1.2}, {3, 1.2}};
    LC_SplinePoints points(nullptr, pointsData);
    points.update();
    CHECK(open.usesCurveIntersection(&points));
    const RS_VectorSolutions pairHits = RS_Information::getIntersection(&open, &points, true);
    const auto expected = analyticHits();
    REQUIRE(pairHits.size() == expected.size());
    for (const RS_Vector& hit : expected) {
        double best = 1e9;
        for (const RS_Vector& published : pairHits) {
            best = std::min(best, published.distanceTo(hit));
        }
        CHECK(best <= 1e-6);
        CHECK(points.isPointOnEntity(hit, 1e-6));
    }
    CHECK(RS_Information::getIntersection(&points, &open, true).size() == expected.size());

    RS_EntityContainer drawing;
    drawing.addEntity(open.clone());
    LC_Division division{&drawing};
    QVector<RS_Vector> divided = division.collectAllIntersectionsWithEntity(&points);
    REQUIRE(divided.size() == static_cast<int>(expected.size()));

    RS_SplineData peakData(2, false);
    peakData.controlPoints = {{0, 0}, {1, 2}, {2, 0}};
    peakData.knotslist = {0, 0, 0, 1, 1, 1};
    peakData.weights = {1, 1, 1};
    RS_Spline peak(nullptr, peakData);
    peak.update();
    const RS_Arc arc(RS_ArcData({1, 0}, 1.0, 0.0, std::acos(-1.0), false));
    CHECK(peak.usesCurveIntersection(&arc));
    const RS_VectorSolutions arcHits = RS_Information::getIntersection(&peak, &arc, true);
    REQUIRE(arcHits.size() == 3);
    double peakDistance = 1e9;
    for (const RS_Vector& hit : arcHits) {
        peakDistance = std::min(peakDistance, hit.distanceTo(RS_Vector{1.0, 1.0}));
    }
    CHECK(peakDistance <= 1e-6);
    CHECK(peak.isPointOnEntity(RS_Vector{1.0, 1.0}, 1e-6));

    RS_EntityContainer arcDrawing;
    arcDrawing.addEntity(peak.clone());
    LC_Division arcDivision{&arcDrawing};
    QVector<RS_Vector> arcDivided = arcDivision.collectAllIntersectionsWithEntity(&arc);
    REQUIRE(arcDivided.size() == 3);
    bool sawPeak = false;
    for (const RS_Vector& hit : arcDivided) {
        if (hit.distanceTo(RS_Vector{1.0, 1.0}) <= 1e-6) {
            sawPeak = true;
        }
    }
    CHECK(sawPeak);

    const LC_ParabolaData parabolaData({RS_Vector{-1, 0.25}, RS_Vector{0, -0.25}, RS_Vector{1, 0.25}});
    REQUIRE(parabolaData.isValid());
    const LC_Parabola parabola(nullptr, parabolaData);
    RS_SplineData chordData(2, false);
    chordData.controlPoints = {{-2, 0.1}, {0, 0.1}, {2, 0.1}};
    chordData.knotslist = {0, 0, 0, 1, 1, 1};
    chordData.weights = {1, 1, 1};
    RS_Spline chord(nullptr, chordData);
    chord.update();
    CHECK(chord.usesCurveIntersection(&parabola));
    const RS_VectorSolutions parabolaHits = RS_Information::getIntersection(&chord, &parabola, true);
    REQUIRE(parabolaHits.size() == 2);
    RS_EntityContainer parabolaDrawing;
    parabolaDrawing.addEntity(chord.clone());
    LC_Division parabolaDivision{&parabolaDrawing};
    CHECK(parabolaDivision.collectAllIntersectionsWithEntity(&parabola).size() == 2);

    RS_Spline cubic = cubicSpline();
    const RS_ConstructionLine construction(nullptr, RS_ConstructionLineData({-1, 1.2}, {3, 1.2}));
    CHECK(cubic.usesCurveIntersection(&construction));
    const RS_VectorSolutions constructionHits = RS_Information::getIntersection(&cubic, &construction, true);
    REQUIRE(constructionHits.size() == 2);
    RS_EntityContainer constructionDrawing;
    constructionDrawing.addEntity(cubic.clone());
    LC_Division constructionDivision{&constructionDrawing};
    const QVector<RS_Vector> constructionDivided = constructionDivision.collectAllIntersectionsWithEntity(&construction);
    REQUIRE(constructionDivided.size() == 2);
    for (const RS_Vector& hit : constructionDivided) {
        CHECK(cubic.isPointOnEntity(hit, 1e-6));
        CHECK(construction.isPointOnEntity(hit, 1e-6));
        CHECK(hit.y == Approx(1.2).margin(1e-6));
    }

    RS_Polyline polyline(nullptr);
    polyline.addVertex(RS_Vector{-1, 1.2});
    polyline.addVertex(RS_Vector{3, 1.2});
    CHECK(cubic.usesCurveIntersection(&polyline));
    const RS_VectorSolutions polylineHits = RS_Information::getIntersection(&cubic, &polyline, true);
    REQUIRE(polylineHits.size() == 2);
    RS_EntityContainer polylineDrawing;
    polylineDrawing.addEntity(cubic.clone());
    LC_Division polylineDivision{&polylineDrawing};
    const QVector<RS_Vector> polylineDivided = polylineDivision.collectAllIntersectionsWithEntity(&polyline);
    REQUIRE(polylineDivided.size() == 2);
    for (const RS_Vector& hit : polylineDivided) {
        CHECK(cubic.isPointOnEntity(hit, 1e-6));
        CHECK(polyline.isPointOnEntity(hit, 1e-6));
        CHECK(hit.y == Approx(1.2).margin(1e-6));
        // The display chord crosses y=1.2 near x=1.62510, about 1e-3 off the curve.
        CHECK(std::abs(hit.x - 1.6251041666666666) > 5e-4);
    }
}
