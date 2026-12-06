/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 sand1024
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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */
// File: rs_spline_tests.cpp

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include <algorithm>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "lc_splinehelper.h"
#include "lc_scaledtolerance.h"
#include "lc_offsetcurvetransform.h"
#include "lc_splinepoints.h"
#include "lc_filtertestsupport.h"
#include "lc_selectedset.h"
#include "lc_selectedsetlistener.h"
#include "rs_debug.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_math.h"
#include "rs_modification.h"
#include "rs_line.h"
#include "rs_spline.h"
#include "rs_vector.h"

using Catch::Approx;

namespace {
    bool compareVector(const RS_Vector& va, const RS_Vector& vb, double tol = 1e-4) {
        return va.distanceTo(vb) <= tol;
    }
    bool sameDoubleBits(const double& a, const double& b) {
        return std::memcmp(&a, &b, sizeof(double)) == 0;
    }
    bool samePointBits(const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameDoubleBits(a.x, b.x) &&
               sameDoubleBits(a.y, b.y) && sameDoubleBits(a.z, b.z);
    }
    bool samePointsBits(const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (!samePointBits(a[i], b[i])) return false;
        }
        return true;
    }
    bool sameDoublesBits(const std::vector<double>& a, const std::vector<double>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (!sameDoubleBits(a[i], b[i])) return false;
        }
        return true;
    }
    bool sameSplineDataBits(const RS_SplineData& a, const RS_SplineData& b) {
        return samePointsBits(a.controlPoints, b.controlPoints) &&
               sameDoublesBits(a.knotslist, b.knotslist) &&
               sameDoublesBits(a.weights, b.weights) &&
               samePointsBits(a.fitPoints, b.fitPoints) &&
               sameDoubleBits(a.fitTolerance, b.fitTolerance) &&
               a.fitTangentsConstrained == b.fitTangentsConstrained &&
               samePointBits(a.fitStartTangent, b.fitStartTangent) &&
               samePointBits(a.fitEndTangent, b.fitEndTangent) &&
               a.degree == b.degree && a.type == b.type &&
               a.savedOpenType == b.savedOpenType &&
               sameDoublesBits(a.savedOpenKnots, b.savedOpenKnots) &&
               a.m_closedFlag == b.m_closedFlag &&
               a.m_periodicFlag == b.m_periodicFlag;
    }

    RS_SplineData makeCanonicalWrappedData() {
        RS_SplineData data{3, true};
        data.controlPoints = {{0., 0.}, {2., 1.}, {3., 4.}, {1., 5.},
                              {-1., 3.}, {0., 0.}, {2., 1.}, {3., 4.}};
        data.weights = {1., 2., 1.5, .75, 1.25, 1., 2., 1.5};
        data.knotslist = {0., 1., 2., 3., 4., 5., 6., 7., 8., 9., 10., 11.};
        data.fitPoints = {{0., 0.}, {2., 1.}, {3., 4.}, {1., 5.}, {-1., 3.}};
        data.fitTolerance = 2.5e-7;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1., 2.};
        data.fitEndTangent = {-2., 1.};
        return data;
    }

    RS_SplineData makeNoncanonicalWrappedData() {
        RS_SplineData data{3, true};
        data.controlPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.},
                              {12., 2.}, {0., 0.}, {2., 4.}, {5., 3.}};
        data.weights = {1., 2., 1.5, .75, 1.25, 1., 2., 1.5};
        data.knotslist = {0., 1., 2., 3., 4., 4., 7., 9., 11., 13., 15., 17.};
        data.fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}};
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1., 0.};
        data.fitEndTangent = {0., 1.};
        return data;
    }
}

TEST_CASE("RS_Spline Basic Functionality", "[RS_Spline]")
{
    RS_SplineData splineData(3, false);
    RS_Spline spline(nullptr, splineData);

    SECTION("Construction and Getters")
    {
        REQUIRE(spline.getDegree() == 3);
        REQUIRE(!spline.isClosed());
        REQUIRE(spline.getNumberOfControlPoints() == 0);
        REQUIRE(spline.getNumberOfKnots() == 0);
    }

    SECTION("Set Degree")
    {
        spline.setDegree(2);
        REQUIRE(spline.getDegree() == 2);
        spline.setDegree(4);
        REQUIRE(spline.getDegree() == 4);

        REQUIRE_THROWS_AS(spline.setDegree(0), std::invalid_argument);
        REQUIRE_THROWS_AS(spline.setDegree(RS_Spline::MaxSupportedDegree + 1),
                          std::invalid_argument);
    }
}

namespace {
    std::unique_ptr<RS_Spline> makeCubic(const bool closed) {
        auto spline = std::make_unique<RS_Spline>(nullptr, RS_SplineData(3, false));
        for (const RS_Vector& p : {RS_Vector(0., 0.), RS_Vector(10., 20.), RS_Vector(20., -20.), RS_Vector(30., 0.), RS_Vector(40., 15.)}) {
            spline->addControlPoint(p);
        }
        if (closed) {
            spline->setClosed(true);
            spline->update();
        }
        return spline;
    }

    // the lines the spline is drawn and hit-tested by match a fresh rebuild from its data
    void requireRebuilt(RS_Spline& spline) {
        const std::unique_ptr<RS_Spline> rebuilt{static_cast<RS_Spline*>(spline.clone())};
        rebuilt->update();
        REQUIRE(spline.count() > 0);
        REQUIRE(spline.count() == rebuilt->count());
        for (unsigned index = 0; index < spline.count(); ++index) {
            CHECK(compareVector(spline.entityAt(index)->getStartpoint(),
                               rebuilt->entityAt(index)->getStartpoint(), 1e-9));
            CHECK(compareVector(spline.entityAt(index)->getEndpoint(),
                               rebuilt->entityAt(index)->getEndpoint(), 1e-9));
        }
        CHECK(compareVector(spline.getMin(), rebuilt->getMin(), 1e-9));
        CHECK(compareVector(spline.getMax(), rebuilt->getMax(), 1e-9));
    }

    void requireEvaluationsMatchFreshRebuild(const RS_Spline& spline) {
        RS_Spline rebuilt{nullptr, spline.getData()};
        double start = 0.0;
        double end = 0.0;
        REQUIRE(spline.getParameterDomain(start, end));
        std::vector<double> samples{start, end, start + (end - start) * 0.5};
        for (const double knot : spline.getData().knotslist) {
            if (!(knot > start && knot < end)) continue;
            samples.push_back(std::nextafter(knot, -INFINITY));
            samples.push_back(knot);
            samples.push_back(std::nextafter(knot, INFINITY));
        }
        std::sort(samples.begin(), samples.end());
        samples.erase(std::unique(samples.begin(), samples.end()), samples.end());
        for (const double parameter : samples) {
            const RS_Vector actual = spline.getPointAt(parameter);
            const RS_Vector expected = rebuilt.getPointAt(parameter);
            CHECK(actual.valid == expected.valid);
            if (actual.valid && expected.valid) {
                CHECK(compareVector(actual, expected, 1e-10));
            }
        }
    }
}

TEST_CASE("RS_Spline transforms rebuild the lines it is drawn with", "[RS_Spline]")
{
    const std::unique_ptr<RS_Spline> spline = makeCubic(false);

    spline->move(RS_Vector(1000., 0.));
    requireRebuilt(*spline);
    // a clamped spline starts at its first control point
    CHECK(compareVector(spline->entityAt(0)->getStartpoint(), RS_Vector(1000., 0.), 1e-9));

    spline->rotate(RS_Vector(5., 5.), 0.7);
    requireRebuilt(*spline);
    spline->scale(RS_Vector(3., 4.), RS_Vector(2., 0.5));
    requireRebuilt(*spline);
    spline->mirror(RS_Vector(0., 0.), RS_Vector(1., 1.));
    requireRebuilt(*spline);
    spline->shear(0.3);
    requireRebuilt(*spline);
}

TEST_CASE("Spline transforms snapshot arguments that alias their own geometry",
          "[RS_Spline][alias-transform]")
{
    RS_Spline actual(nullptr, RS_SplineData(3, false));
    actual.setFitPoints({{0., 0.}, {0., 1.}, {5., 3.}, {8., 0.}});
    REQUIRE(actual.validate());
    actual.getData().fitTangentsConstrained = true;
    actual.getData().fitStartTangent = {0., 1.};
    actual.getData().fitEndTangent = {1., 0.};
    std::unique_ptr<RS_Spline> expected{static_cast<RS_Spline*>(actual.clone())};
    const RS_Vector control = actual.getData().controlPoints[1];
    const RS_Vector fit = actual.getData().fitPoints[1];

    SECTION("Translation offset aliases a control") {
        actual.move(actual.getData().controlPoints[1]);
        expected->move(control);
    }
    SECTION("Rotation vector aliases a fit point") {
        actual.rotate(actual.getData().controlPoints[1], actual.getData().fitPoints[1]);
        expected->rotate(control, fit);
    }
    SECTION("Rotation vector aliases a tangent") {
        const RS_Vector tangent = actual.getData().fitStartTangent;
        actual.rotate({0., 0.}, actual.getData().fitStartTangent);
        expected->rotate({0., 0.}, tangent);
    }
    SECTION("Scalar rotation center aliases a control") {
        actual.rotate(actual.getData().controlPoints[1], .4);
        expected->rotate(control, .4);
    }
    SECTION("Scale factor aliases a control") {
        actual.scale(actual.getData().fitPoints[1], actual.getData().controlPoints[1]);
        expected->scale(fit, control);
    }
    SECTION("Mirror axis aliases points") {
        actual.mirror(actual.getData().controlPoints[1], actual.getData().fitPoints[1]);
        expected->mirror(control, fit);
    }
    const auto check = [](const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
        REQUIRE(a.size() == b.size());
        for (std::size_t i = 0; i < a.size(); ++i) {
            CHECK(a[i].x == b[i].x);
            CHECK(a[i].y == b[i].y);
            CHECK(a[i].z == b[i].z);
            CHECK(a[i].valid == b[i].valid);
        }
    };
    check(actual.getData().controlPoints, expected->getData().controlPoints);
    check(actual.getData().fitPoints, expected->getData().fitPoints);
    CHECK(actual.getData().fitTangentsConstrained == expected->getData().fitTangentsConstrained);
    CHECK(actual.getData().fitStartTangent.x == expected->getData().fitStartTangent.x);
    CHECK(actual.getData().fitStartTangent.y == expected->getData().fitStartTangent.y);
    CHECK(actual.getData().fitEndTangent.x == expected->getData().fitEndTangent.x);
    CHECK(actual.getData().fitEndTangent.y == expected->getData().fitEndTangent.y);
}

TEST_CASE("RS_Spline mirror preserves wrapped fit data and reflects its locus",
          "[RS_Spline][mirror][wrapped]") {
    const auto reflectAcrossXAxis = [](const RS_Vector& point) {
        return RS_Vector{point.x, -point.y, point.z};
    };
    const auto checkMirror = [&](const RS_SplineData& data, const bool closed,
                                 const bool requireContinuousSeam) {
        RS_Spline source{nullptr, data};
        RS_Spline mirrored{nullptr, data};
        REQUIRE(source.validate());
        REQUIRE(source.count() > 0);
        REQUIRE(source.isClosed() == closed);

        const RS_SplineData before = source.getData();
        const RS_Vector beforeMin = source.getMin();
        const RS_Vector beforeMax = source.getMax();
        double start = 0.0;
        double end = 0.0;
        REQUIRE(source.getParameterDomain(start, end));
        REQUIRE(start < end);

        mirrored.mirror({0.0, 0.0}, {1.0, 0.0});

        REQUIRE(mirrored.validate());
        CHECK(mirrored.isClosed() == source.isClosed());
        CHECK(mirrored.getData().degree == before.degree);
        CHECK(mirrored.getData().type == before.type);
        CHECK(mirrored.getData().savedOpenType == before.savedOpenType);
        CHECK(mirrored.getData().m_closedFlag == before.m_closedFlag);
        CHECK(mirrored.getData().m_periodicFlag == before.m_periodicFlag);
        CHECK(sameDoublesBits(mirrored.getData().knotslist, before.knotslist));
        CHECK(sameDoublesBits(mirrored.getData().savedOpenKnots,
                              before.savedOpenKnots));
        CHECK(sameDoublesBits(mirrored.getData().weights, before.weights));
        CHECK(mirrored.getData().fitTangentsConstrained ==
              before.fitTangentsConstrained);
        CHECK(sameDoubleBits(mirrored.getData().fitTolerance,
                             before.fitTolerance));
        CHECK(compareVector(mirrored.getMin(),
                            {beforeMin.x, -beforeMax.y, beforeMin.z}, 1e-9));
        CHECK(compareVector(mirrored.getMax(),
                            {beforeMax.x, -beforeMin.y, beforeMax.z}, 1e-9));

        REQUIRE(mirrored.getData().controlPoints.size() ==
                before.controlPoints.size());
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(compareVector(mirrored.getData().controlPoints[i],
                                reflectAcrossXAxis(before.controlPoints[i]),
                                1e-12));
        }
        REQUIRE(mirrored.getData().fitPoints.size() == before.fitPoints.size());
        for (size_t i = 0; i < before.fitPoints.size(); ++i) {
            CHECK(compareVector(mirrored.getData().fitPoints[i],
                                reflectAcrossXAxis(before.fitPoints[i]), 1e-12));
        }
        CHECK(compareVector(mirrored.getData().fitStartTangent,
                            reflectAcrossXAxis(before.fitStartTangent), 1e-12));
        CHECK(compareVector(mirrored.getData().fitEndTangent,
                            reflectAcrossXAxis(before.fitEndTangent), 1e-12));

        if (closed) {
            const size_t degree = before.degree;
            REQUIRE(before.controlPoints.size() > 2 * degree);
            for (size_t i = 0; i < degree; ++i) {
                CHECK(samePointBits(mirrored.getData().controlPoints[i],
                                    mirrored.getData().controlPoints[
                                        mirrored.getData().controlPoints.size() -
                                        degree + i]));
            }
        }

        double mirroredStart = 0.0;
        double mirroredEnd = 0.0;
        REQUIRE(mirrored.getParameterDomain(mirroredStart, mirroredEnd));
        CHECK(sameDoubleBits(mirroredStart, start));
        CHECK(sameDoubleBits(mirroredEnd, end));

        std::vector<double> samples{start, end};
        for (size_t i = 0; i + 1 < before.knotslist.size(); ++i) {
            const double left = std::max(start, before.knotslist[i]);
            const double right = std::min(end, before.knotslist[i + 1]);
            if (right <= left) {
                continue;
            }
            samples.push_back(std::nextafter(left, right));
            samples.push_back((left + right) * 0.5);
            samples.push_back(std::nextafter(right, left));

            LC_CurveJet sourceJet;
            LC_CurveJet mirroredJet;
            const double middle = (left + right) * 0.5;
            REQUIRE(source.tryEvaluateJet(middle,
                                          LC_CurveEvaluationSide::Interior,
                                          sourceJet));
            REQUIRE(mirrored.tryEvaluateJet(middle,
                                            LC_CurveEvaluationSide::Interior,
                                            mirroredJet));
            CHECK(compareVector(mirroredJet.first,
                                reflectAcrossXAxis(sourceJet.first),
                                1e-8 * std::max(1.0, sourceJet.first.magnitude())));
        }
        for (size_t i = 1; i < before.knotslist.size(); ++i) {
            const double knot = before.knotslist[i];
            if (knot == before.knotslist[i - 1] && knot > start && knot < end) {
                samples.push_back(std::nextafter(knot, start));
                samples.push_back(std::nextafter(knot, end));
            }
        }

        for (const double parameter : samples) {
            const RS_Vector originalPoint = source.getPointAt(parameter);
            const RS_Vector mirroredPoint = mirrored.getPointAt(parameter);
            INFO("parameter " << parameter);
            REQUIRE(originalPoint.valid);
            REQUIRE(mirroredPoint.valid);
            CHECK(compareVector(mirroredPoint,
                                reflectAcrossXAxis(originalPoint), 1e-9));
        }

        if (closed) {
            const RS_Vector sourceSeamStart = source.getPointAt(start);
            const RS_Vector sourceSeamEnd = source.getPointAt(end);
            const RS_Vector mirrorSeamStart = mirrored.getPointAt(start);
            const RS_Vector mirrorSeamEnd = mirrored.getPointAt(end);
            REQUIRE(sourceSeamStart.valid);
            REQUIRE(sourceSeamEnd.valid);
            REQUIRE(mirrorSeamStart.valid);
            REQUIRE(mirrorSeamEnd.valid);
            const double sourceGap =
                sourceSeamStart.distanceTo(sourceSeamEnd);
            const double mirroredGap =
                mirrorSeamStart.distanceTo(mirrorSeamEnd);
            INFO("closed seam interval [" << start << ", " << end
                 << "]: source gap=" << sourceGap
                 << ", mirrored gap=" << mirroredGap);
            if (requireContinuousSeam) {
                CHECK(sourceGap <= 1e-9);
                CHECK(mirroredGap <= 1e-9);
            } else {
                CHECK(mirroredGap == Approx(sourceGap).margin(1e-9));
            }
        }

        requireRebuilt(mirrored);
        REQUIRE(mirrored.count() == source.count());
        for (unsigned i = 0; i < source.count(); ++i) {
            CHECK(compareVector(mirrored.entityAt(i)->getStartpoint(),
                                reflectAcrossXAxis(
                                    source.entityAt(i)->getStartpoint()),
                                1e-9));
            CHECK(compareVector(mirrored.entityAt(i)->getEndpoint(),
                                reflectAcrossXAxis(
                                    source.entityAt(i)->getEndpoint()),
                                1e-9));
        }
    };

    SECTION("wrapped rational fit retains aliases and constrained tangents") {
        const RS_SplineData data = makeCanonicalWrappedData();
        REQUIRE(data.fitTangentsConstrained);
        REQUIRE_FALSE(data.weights.empty());
        checkMirror(data, true, true);
    }

    SECTION("wrapped repeated-knot fit preserves both one-sided loci") {
        const RS_SplineData data = makeNoncanonicalWrappedData();
        REQUIRE(data.fitTangentsConstrained);
        REQUIRE_FALSE(data.weights.empty());
        checkMirror(data, true, false);
    }

    SECTION("open spline retains source closed and periodic flags") {
        const std::unique_ptr<RS_Spline> open = makeCubic(false);
        RS_SplineData data = open->getData();
        data.savedOpenType = data.type;
        data.savedOpenKnots = data.knotslist;
        data.m_closedFlag = true;
        data.m_periodicFlag = true;
        CHECK(data.type == RS_SplineData::SplineType::ClampedOpen);
        checkMirror(data, false, false);
    }
}

TEST_CASE("Unchanged controls and transforms preserve spline fit definitions", "[RS_Spline][fit-points]")
{
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}});
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().fitPoints.size() == 4);
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};
    spline.setControlPoint(1, spline.getData().controlPoints[1]);
    spline.moveRef(spline.getData().controlPoints[1], {0., 0.});
    spline.move({0.1, 0.2});
    spline.rotate({0., 0.}, 0.1);
    spline.scale({0., 0.}, {2., 3.});
    CHECK(spline.getData().fitPoints.size() == 4);
    CHECK(spline.getData().fitTangentsConstrained);
}

TEST_CASE("Control-net edits invalidate stale spline fit definitions", "[RS_Spline][fit-points]")
{
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}});
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().fitPoints.size() == 4);
    // A constrained fit definition must be invalidated along with fit points.
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};

    std::unique_ptr<RS_Spline> undo{static_cast<RS_Spline*>(spline.clone())};
    SECTION("Small control-point edit") {
        spline.setControlPoint(1, spline.getData().controlPoints[1] + RS_Vector{1e-10, 0.});
    }
    SECTION("One ULP control edit") {
        RS_Vector value = spline.getData().controlPoints[1];
        value.x = std::nextafter(value.x, std::numeric_limits<double>::infinity());
        spline.setControlPoint(1, value);
    }
    SECTION("Signed-zero control edit") {
        RS_Vector value = spline.getData().controlPoints.front();
        REQUIRE(value.x == 0.);
        value.x = std::signbit(value.x) ? 0. : -0.;
        spline.setControlPoint(0, value);
    }
    SECTION("Grip edit") {
        spline.moveRef(spline.getData().controlPoints[1], {1e-10, 0.});
    }
    SECTION("Move ref with aliased arguments") {
        const RS_Vector expected = spline.getData().controlPoints[1] + spline.getData().fitPoints[1];
        spline.moveRef(spline.getData().controlPoints[1], spline.getData().fitPoints[1]);
        CHECK(spline.getData().controlPoints[1].x == expected.x);
        CHECK(spline.getData().controlPoints[1].y == expected.y);
    }
    SECTION("Aliased reference remains fixed when several controls match") {
        spline.getData().controlPoints[1] = spline.getData().controlPoints[0] + RS_Vector{1e-5, 0.};
        const RS_Vector expected0 = spline.getData().controlPoints[0] + RS_Vector{1., 2.};
        const RS_Vector expected1 = spline.getData().controlPoints[1] + RS_Vector{1., 2.};
        spline.moveRef(spline.getData().controlPoints[0], {1., 2.});
        CHECK(spline.getData().controlPoints[0].x == expected0.x);
        CHECK(spline.getData().controlPoints[0].y == expected0.y);
        CHECK(spline.getData().controlPoints[1].x == expected1.x);
        CHECK(spline.getData().controlPoints[1].y == expected1.y);
    }
    SECTION("Control argument aliases a fit point") {
        const RS_Vector expected = spline.getData().fitPoints[1];
        spline.setControlPoint(1, spline.getData().fitPoints[1]);
        CHECK(spline.getData().controlPoints[1].x == expected.x);
        CHECK(spline.getData().controlPoints[1].y == expected.y);
    }
    CHECK(spline.getData().fitPoints.empty());
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
    CHECK(undo->getData().fitPoints.size() == 4);
    CHECK(undo->getData().fitTangentsConstrained);
}

TEST_CASE("Weight and knot edits invalidate only changed fit definitions", "[RS_Spline][fit-points]")
{
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().fitPoints.size() == 5);
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};
    const auto oldWeights = spline.getData().weights;
    const auto oldKnots = spline.getData().knotslist;
    spline.setWeight(1, oldWeights[1]);
    spline.setWeights(spline.getData().weights); // aliased no-op
    spline.setKnotVector(spline.getData().knotslist); // aliased no-op
    REQUIRE(spline.getData().fitPoints.size() == 5);
    REQUIRE(spline.getData().fitTangentsConstrained);

    SECTION("one-ULP weight setter") {
        spline.setWeight(1, std::nextafter(oldWeights[1], INFINITY));
        CHECK(spline.getData().weights[1] != oldWeights[1]);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
    }
    SECTION("one-ULP weight vector") {
        auto weights = oldWeights;
        weights[1] = std::nextafter(weights[1], INFINITY);
        spline.setWeights(weights);
        CHECK(spline.getData().weights == weights);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
    }
    SECTION("one-ULP interior knot vector") {
        auto knots = oldKnots;
        knots[4] = std::nextafter(knots[4], INFINITY);
        spline.setKnotVector(knots);
        CHECK(spline.getData().knotslist == knots);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
    }
    SECTION("rejected knot vector keeps both original data and fit intent") {
        auto knots = oldKnots;
        knots[4] = std::numeric_limits<double>::quiet_NaN();
        spline.setKnotVector(knots);
        CHECK(spline.getData().knotslist == oldKnots);
        CHECK(spline.getData().fitPoints.size() == 5);
        CHECK(spline.getData().fitTangentsConstrained);
        knots = oldKnots;
        knots.resize(3); // sorted but invalid layout
        spline.setKnotVector(knots);
        CHECK(spline.getData().knotslist == oldKnots);
        CHECK(spline.getData().fitPoints.size() == 5);
        CHECK(spline.getData().fitTangentsConstrained);
    }
}

TEST_CASE("Single knot no-op preserves a clamped fit spline", "[RS_Spline][fit-points]") {
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};
    const auto knots = spline.getData().knotslist;
    const auto original = spline.getData();
    const auto before = spline.getPointAt(knots[4]);
    REQUIRE(before.valid);
    REQUIRE(spline.count() > 0);
    spline.clear();
    REQUIRE(spline.count() == 0);

    SECTION("first clamped knot") { spline.setKnot(0, knots[0]); }
    SECTION("interior knot") { spline.setKnot(4, knots[4]); }
    SECTION("last clamped knot") { spline.setKnot(knots.size() - 1, knots.back()); }

    CHECK(spline.validate());
    CHECK(sameDoublesBits(spline.getData().knotslist, original.knotslist));
    CHECK(sameDoublesBits(spline.getData().weights, original.weights));
    CHECK(samePointsBits(spline.getData().controlPoints, original.controlPoints));
    CHECK(samePointsBits(spline.getData().fitPoints, original.fitPoints));
    CHECK(spline.getData().fitTangentsConstrained == original.fitTangentsConstrained);
    CHECK(samePointBits(spline.getData().fitStartTangent, original.fitStartTangent));
    CHECK(samePointBits(spline.getData().fitEndTangent, original.fitEndTangent));
    const auto after = spline.getPointAt(knots[4]);
    CHECK(after.valid);
    CHECK(after.x == before.x);
    CHECK(after.y == before.y);
    CHECK(spline.count() > 0); // no-op still rebuilds the display
}

TEST_CASE("Out-of-range single knot setter leaves spline and display untouched", "[RS_Spline]") {
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    spline.getData().fitTangentsConstrained = true;
    const auto knots = spline.getData().knotslist;
    spline.clear();
    spline.setKnot(knots.size(), 1.);
    CHECK(spline.getData().knotslist == knots);
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(spline.count() == 0);
}

TEST_CASE("Changed open knot edits validate atomically and invalidate fit data",
          "[RS_Spline][fit-points][knots]") {
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};

    const auto original = spline.getData();
    constexpr size_t interior = 4;

    SECTION("a valid one ULP interior edit commits once") {
        const double replacement =
            std::nextafter(original.knotslist[interior], INFINITY);
        spline.clear();
        spline.setKnot(interior, replacement);

        REQUIRE(spline.validate());
        CHECK(sameDoubleBits(spline.getData().knotslist[interior], replacement));
        for (size_t index = 0; index < original.knotslist.size(); ++index) {
            if (index == interior) continue;
            CHECK(sameDoubleBits(spline.getData().knotslist[index],
                                 original.knotslist[index]));
        }
        CHECK(samePointsBits(spline.getData().controlPoints,
                             original.controlPoints));
        CHECK(sameDoublesBits(spline.getData().weights, original.weights));
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
        CHECK(spline.count() > 0);
    }

    SECTION("a nonfinite edit preserves all state and display") {
        spline.clear();
        const auto before = spline.getData();
        const double replacement = std::numeric_limits<double>::quiet_NaN();
        spline.setKnot(interior, replacement);

        CHECK(sameDoublesBits(spline.getData().knotslist, before.knotslist));
        CHECK(sameDoublesBits(spline.getData().weights, before.weights));
        CHECK(samePointsBits(spline.getData().controlPoints,
                             before.controlPoints));
        CHECK(samePointsBits(spline.getData().fitPoints, before.fitPoints));
        CHECK(spline.getData().fitTangentsConstrained ==
              before.fitTangentsConstrained);
        CHECK(samePointBits(spline.getData().fitStartTangent,
                            before.fitStartTangent));
        CHECK(samePointBits(spline.getData().fitEndTangent,
                            before.fitEndTangent));
        CHECK(spline.count() == 0);
    }

    SECTION("an unsorted edit preserves all state and display") {
        spline.clear();
        const auto before = spline.getData();
        spline.setKnot(interior, -1.0);

        CHECK(sameDoublesBits(spline.getData().knotslist, before.knotslist));
        CHECK(sameDoublesBits(spline.getData().weights, before.weights));
        CHECK(samePointsBits(spline.getData().controlPoints,
                             before.controlPoints));
        CHECK(samePointsBits(spline.getData().fitPoints, before.fitPoints));
        CHECK(spline.getData().fitTangentsConstrained ==
              before.fitTangentsConstrained);
        CHECK(spline.count() == 0);
    }

    SECTION("an invalid repeated endpoint preserves all state and display") {
        spline.clear();
        const auto before = spline.getData();
        spline.setKnot(interior, original.knotslist.back());

        CHECK(sameDoublesBits(spline.getData().knotslist, before.knotslist));
        CHECK(sameDoublesBits(spline.getData().weights, before.weights));
        CHECK(samePointsBits(spline.getData().controlPoints,
                             before.controlPoints));
        CHECK(samePointsBits(spline.getData().fitPoints, before.fitPoints));
        CHECK(spline.getData().fitTangentsConstrained ==
              before.fitTangentsConstrained);
        CHECK(spline.count() == 0);
    }
}

TEST_CASE("Single knot no-op preserves exact floating-point representations", "[RS_Spline][fit-points][knot-bits]") {
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = {1., 0.};
    spline.getData().fitEndTangent = {0., 1.};

    size_t index = 0;
    SECTION("negative zero") {
        spline.getData().knotslist[index] = -0.0;
        REQUIRE(std::signbit(spline.getData().knotslist[index]));
    }
    SECTION("quiet NaN") {
        index = 4;
        spline.getData().knotslist[index] = std::numeric_limits<double>::quiet_NaN();
    }
    SECTION("positive infinity") {
        index = 4;
        spline.getData().knotslist[index] = std::numeric_limits<double>::infinity();
    }
    const auto original = spline.getData();
    spline.setKnot(index, spline.getData().knotslist[index]);
    CHECK(sameDoublesBits(spline.getData().knotslist, original.knotslist));
    CHECK(sameDoublesBits(spline.getData().weights, original.weights));
    CHECK(samePointsBits(spline.getData().controlPoints, original.controlPoints));
    CHECK(samePointsBits(spline.getData().fitPoints, original.fitPoints));
    CHECK(spline.getData().fitTangentsConstrained == original.fitTangentsConstrained);
    CHECK(samePointBits(spline.getData().fitStartTangent, original.fitStartTangent));
    CHECK(samePointBits(spline.getData().fitEndTangent, original.fitEndTangent));
}

TEST_CASE("Different signed zero is not a bit-identical knot no-op", "[RS_Spline][knot-bits]") {
    RS_Spline spline(nullptr, RS_SplineData(3, false));
    spline.setFitPoints({{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}});
    REQUIRE(spline.validate());
    spline.getData().knotslist[0] = -0.0;
    spline.getData().fitTangentsConstrained = true;
    spline.setKnot(0, 0.0);
    CHECK_FALSE(std::signbit(spline.getData().knotslist[0]));
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
}

TEST_CASE("Wrapped spline no-op setters preserve its original knot and weight tails",
          "[RS_Spline][fit-points][nonuniform]") {
    RS_SplineData data(3, true);
    data.controlPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.},
                          {0., 0.}, {2., 4.}, {5., 3.}};
    data.controlPoints[5].x = std::nextafter(0.0, 1.0);
    data.weights.assign(8, 1.0);
    data.weights[5] = std::nextafter(1.0, INFINITY);
    data.knotslist = {0., 1., 2., 3., 4., 5., 7., 9., 11., 13., 15., 17.};
    data.fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1., 0.};
    data.fitEndTangent = {0., 1.};
    RS_Spline spline(nullptr, data);
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().knotslist == data.knotslist);
    REQUIRE(spline.getData().weights == data.weights);
    REQUIRE(spline.getData().controlPoints[5].x == data.controlPoints[5].x);
    const auto original = spline.getData();
    const RS_Vector before = spline.getPointAt(8.5);
    REQUIRE(before.valid);

    SECTION("single first knot matches bitwise") {
        spline.setKnot(0, spline.getData().knotslist[0]);
    }
    SECTION("single interior knot matches bitwise") {
        spline.setKnot(4, spline.getData().knotslist[4]);
    }
    SECTION("single wrapped-tail knot matches bitwise") {
        const auto last = spline.getData().knotslist.size() - 1;
        spline.setKnot(last, spline.getData().knotslist[last]);
    }
    SECTION("full knot vector aliases existing nonuniform wrapped data") {
        spline.setKnotVector(spline.getData().knotslist);
    }
    SECTION("single weight matches bitwise") {
        spline.setWeight(0, spline.getData().weights[0]);
    }
    SECTION("full weight vector aliases existing wrapped data") {
        spline.setWeights(spline.getData().weights);
    }
    SECTION("control point matches bitwise") {
        spline.setControlPoint(0, spline.getData().controlPoints[0]);
    }
    SECTION("zero grip move") {
        spline.moveRef(spline.getData().controlPoints[0], {0., 0.});
    }
    SECTION("invalid knot vector is rejected") {
        auto invalid = data.knotslist;
        invalid.resize(3);
        spline.setKnotVector(invalid);
    }
    CHECK(spline.validate());
    CHECK(sameDoublesBits(spline.getData().knotslist, original.knotslist));
    CHECK(sameDoublesBits(spline.getData().weights, original.weights));
    CHECK(samePointsBits(spline.getData().controlPoints, original.controlPoints));
    CHECK(samePointsBits(spline.getData().fitPoints, original.fitPoints));
    CHECK(spline.getData().fitTangentsConstrained == original.fitTangentsConstrained);
    CHECK(samePointBits(spline.getData().fitStartTangent, original.fitStartTangent));
    CHECK(samePointBits(spline.getData().fitEndTangent, original.fitEndTangent));
    const RS_Vector after = spline.getPointAt(8.5);
    CHECK(after.x == before.x);
    CHECK(after.y == before.y);
}

TEST_CASE("Changed wrapped knot edits preserve stored indexing and periodic aliases",
          "[RS_Spline][fit-points][knots][wrapped]") {
    const auto original = makeCanonicalWrappedData();
    RS_Spline spline{nullptr, original};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);

    SECTION("first stored knot translates its periodic copies") {
        constexpr size_t edited = 0;
        const double replacement = -0.25;
        spline.setKnot(edited, replacement);

        REQUIRE(spline.validate());
        CHECK(spline.getData().knotslist[0] == replacement);
        CHECK(spline.getData().knotslist[5] == 4.75);
        CHECK(spline.getData().knotslist[10] == 9.75);
        CHECK(spline.getData().knotslist[1] == original.knotslist[1]);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
        CHECK(spline.getData().fitTolerance == original.fitTolerance);
        CHECK(spline.count() > 0);
        requireRebuilt(spline);
        requireEvaluationsMatchFreshRebuild(spline);
    }

    SECTION("interior one-ULP edit is copied to the matching period") {
        constexpr size_t edited = 4;
        const double replacement = std::nextafter(original.knotslist[edited], INFINITY);
        const double delta = replacement - original.knotslist[edited];
        spline.setKnot(edited, replacement);

        REQUIRE(spline.validate());
        CHECK(sameDoubleBits(spline.getData().knotslist[edited], replacement));
        CHECK(spline.getData().knotslist[9] == original.knotslist[9] + delta);
        CHECK(spline.getData().knotslist[3] == original.knotslist[3]);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
        CHECK(spline.count() > 0);
        requireRebuilt(spline);
        requireEvaluationsMatchFreshRebuild(spline);
    }

    SECTION("wrapped-tail stored index updates its interior-period aliases") {
        constexpr size_t edited = 11;
        const double replacement = 11.25;
        spline.setKnot(edited, replacement);

        REQUIRE(spline.validate());
        CHECK(spline.getData().knotslist[11] == replacement);
        CHECK(spline.getData().knotslist[1] == 1.25);
        CHECK(spline.getData().knotslist[6] == 6.25);
        CHECK(spline.getData().knotslist[0] == original.knotslist[0]);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
        CHECK(spline.count() > 0);
        requireRebuilt(spline);
        requireEvaluationsMatchFreshRebuild(spline);
    }

    SECTION("a later period-boundary edit adjusts each following period") {
        spline.setKnot(10, 10.5);

        REQUIRE(spline.validate());
        CHECK(spline.getData().knotslist[5] == 5.25);
        CHECK(spline.getData().knotslist[10] == 10.5);
        CHECK(spline.getData().knotslist[11] == 11.5);
        CHECK(spline.getData().fitPoints.empty());
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
        CHECK(spline.count() > 0);
        requireRebuilt(spline);
        requireEvaluationsMatchFreshRebuild(spline);
    }

    SECTION("a signed-zero change is a real edit and keeps the periodic vector") {
        auto signedZeroData = original;
        signedZeroData.knotslist[0] = -0.0;
        RS_Spline signedZeroSpline{nullptr, signedZeroData};
        REQUIRE(signedZeroSpline.validate());
        REQUIRE(std::signbit(signedZeroSpline.getData().knotslist[0]));

        signedZeroSpline.setKnot(0, 0.0);

        REQUIRE(signedZeroSpline.validate());
        CHECK_FALSE(std::signbit(signedZeroSpline.getData().knotslist[0]));
        CHECK(signedZeroSpline.getData().knotslist[5] == 5.0);
        CHECK(signedZeroSpline.getData().fitPoints.empty());
        CHECK_FALSE(signedZeroSpline.getData().fitTangentsConstrained);
        requireRebuilt(signedZeroSpline);
        requireEvaluationsMatchFreshRebuild(signedZeroSpline);
    }
}

TEST_CASE("Changed noncanonical wrapped tail knot retains layout after display clear",
          "[RS_Spline][fit-points][knots][wrapped][nonuniform]") {
    const auto data = makeNoncanonicalWrappedData();
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(std::is_sorted(data.knotslist.begin(), data.knotslist.end()));
    REQUIRE(spline.count() > 0);

    constexpr size_t edited = 10;
    const double replacement = 15.25;
    spline.clear();
    CHECK(spline.count() == 0);
    spline.setKnot(edited, replacement);

    REQUIRE(spline.validate());
    CHECK(spline.getData().knotslist[edited] == replacement);
    CHECK(samePointsBits(spline.getData().controlPoints, data.controlPoints));
    CHECK(sameDoublesBits(spline.getData().weights, data.weights));
    for (size_t index = 0; index < data.knotslist.size(); ++index) {
        if (index == edited) continue;
        CHECK(sameDoubleBits(spline.getData().knotslist[index], data.knotslist[index]));
    }
    CHECK(spline.getData().fitPoints.empty());
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
    CHECK(spline.count() > 0);
    requireRebuilt(spline);
    // The valid edit rebuilds display state from its staged candidate.
    requireEvaluationsMatchFreshRebuild(spline);
}

TEST_CASE("Changed wrapped repeated knot keeps multiplicity without normalization",
          "[RS_Spline][fit-points][knots][wrapped][nonuniform]") {
    const auto data = makeNoncanonicalWrappedData();
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);

    spline.setKnot(5, 4.25);

    REQUIRE(spline.validate());
    CHECK(spline.getData().knotslist[4] == 4.0);
    CHECK(spline.getData().knotslist[5] == 4.25);
    CHECK(spline.getData().knotslist[6] == 7.0);
    CHECK(spline.getData().fitPoints.empty());
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
    CHECK(spline.count() > 0);
    requireRebuilt(spline);
    requireEvaluationsMatchFreshRebuild(spline);
}

TEST_CASE("Invalid changed wrapped knot edits leave complete state and display untouched",
          "[RS_Spline][fit-points][knots][wrapped]") {
    const auto original = makeCanonicalWrappedData();
    RS_Spline spline{nullptr, original};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);

    double replacement = std::numeric_limits<double>::quiet_NaN();
    size_t edited = 4;
    SECTION("nonfinite value") {
        replacement = std::numeric_limits<double>::quiet_NaN();
    }
    SECTION("infinite value") {
        replacement = std::numeric_limits<double>::infinity();
    }
    SECTION("descending value") {
        replacement = -1.0;
    }

    const auto before = spline.getData();
    const unsigned beforeCount = spline.count();
    const RS_Entity* firstChild = spline.entityAt(0);
    const RS_Vector beforeMin = spline.getMin();
    const RS_Vector beforeMax = spline.getMax();
    const RS_Vector beforeStart = spline.entityAt(0)->getStartpoint();
    const RS_Vector beforeEnd = spline.entityAt(beforeCount - 1)->getEndpoint();

    spline.setKnot(edited, replacement);

    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.count() == beforeCount);
    CHECK(spline.entityAt(0) == firstChild);
    CHECK(samePointBits(spline.getMin(), beforeMin));
    CHECK(samePointBits(spline.getMax(), beforeMax));
    CHECK(samePointBits(spline.entityAt(0)->getStartpoint(), beforeStart));
    CHECK(samePointBits(spline.entityAt(spline.count() - 1)->getEndpoint(), beforeEnd));
}

TEST_CASE("Excess wrapped knot multiplicity is rejected transactionally",
          "[RS_Spline][fit-points][knots][wrapped][nonuniform]") {
    RS_SplineData data{3, true};
    data.controlPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.},
                          {0., 0.}, {2., 4.}, {5., 3.}};
    data.weights.assign(data.controlPoints.size(), 1.0);
    data.knotslist = {0., 1., 2., 3., 3., 3., 3., 4., 5., 6., 7., 8.};
    data.fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1., 0.};
    data.fitEndTangent = {0., 1.};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());

    const auto before = spline.getData();
    const unsigned beforeCount = spline.count();
    const RS_Entity* firstChild = beforeCount > 0 ? spline.entityAt(0) : nullptr;
    const RS_Vector beforeMin = spline.getMin();
    const RS_Vector beforeMax = spline.getMax();
    spline.setKnot(2, 3.0); // creates a run of five equal knots (degree + 2)

    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.count() == beforeCount);
    CHECK(spline.entityAt(0) == firstChild);
    CHECK(samePointBits(spline.getMin(), beforeMin));
    CHECK(samePointBits(spline.getMax(), beforeMax));
}

TEST_CASE("Changed knot edit refuses an already malformed wrapped layout",
          "[RS_Spline][fit-points][knots][wrapped]") {
    auto data = makeCanonicalWrappedData();
    data.knotslist.pop_back();
    RS_Spline spline{nullptr, data};
    REQUIRE_FALSE(spline.validate());
    const auto before = spline.getData();
    const unsigned beforeCount = spline.count();

    spline.setKnot(4, 4.25);

    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.count() == beforeCount);
}

TEST_CASE("RS_Spline transforms fit tangent vectors without translating them", "[RS_Spline]")
{
    RS_SplineData data{1, false};
    data.controlPoints = {{0.0, 0.0}, {4.0, 2.0}};
    data.knotslist = {0.0, 0.0, 1.0, 1.0};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1.0, 2.0, 0.0};
    data.fitEndTangent = {-2.0, 3.0, 0.0};
    RS_Spline spline{nullptr, data};

    spline.move({10.0, -7.0});
    CHECK(spline.getData().fitStartTangent.x == 1.0);
    CHECK(spline.getData().fitStartTangent.y == 2.0);

    spline.rotate({3.0, 4.0}, M_PI_2);
    CHECK(std::abs(spline.getData().fitStartTangent.x + 2.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y - 1.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.x + 3.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.y + 2.0) < 1e-12);

    spline.scale({100.0, 100.0}, {2.0, 3.0});
    CHECK(std::abs(spline.getData().fitStartTangent.x + 4.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y - 3.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.x + 6.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.y + 6.0) < 1e-12);

    spline.mirror({0.0, 0.0}, {1.0, 0.0});
    CHECK(std::abs(spline.getData().fitStartTangent.x + 4.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y + 3.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.x + 6.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.y - 6.0) < 1e-12);

    spline.shear(0.5);
    CHECK(std::abs(spline.getData().fitStartTangent.x + 5.5) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.x + 3.0) < 1e-12);

    spline.revertDirection();
    CHECK(std::abs(spline.getData().fitStartTangent.x - 3.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y + 6.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.x - 5.5) < 1e-12);
    CHECK(std::abs(spline.getData().fitEndTangent.y - 3.0) < 1e-12);
    CHECK(spline.getData().fitTangentsConstrained);

    spline.setControlPoint(0, {20.0, 20.0});
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
    CHECK(spline.getData().fitStartTangent.magnitude() == 0.0);
    CHECK(spline.getData().fitEndTangent.magnitude() == 0.0);
}

TEST_CASE("RS_Spline::setDegree keeps the spline drawable", "[RS_Spline]")
{
    for (const bool closed : {false, true}) {
        for (const int degree : {2, 1, 3}) {
            const std::unique_ptr<RS_Spline> spline = makeCubic(closed);
            REQUIRE(spline->count() > 0);
            spline->setDegree(degree);
            INFO("closed " << closed << ", degree " << degree);
            CHECK(spline->getDegree() == static_cast<size_t>(degree));
            CHECK(spline->isClosed() == closed);
            CHECK(spline->getNumberOfControlPoints() == 5);
            requireRebuilt(*spline);
        }
    }
}

TEST_CASE("LC_SplinePoints offset keeps a usable spline", "[LC_SplinePoints]")
{
    LC_SplinePointsData data(false, false);
    data.splinePoints = {RS_Vector(0., 0.), RS_Vector(10., 10.), RS_Vector(20., 0.), RS_Vector(30., 10.)};
    LC_SplinePoints spline(nullptr, data);
    spline.update();

    spline.offset(RS_Vector(15., 20.), 5.);

    CHECK(spline.getData().controlPoints.size() == 4);
    CHECK(spline.getMin().valid);
    CHECK(spline.getMax().valid);
    CHECK(spline.getLength() > 0.);
    CHECK(spline.getStartpoint().distanceTo(RS_Vector(0., 0.)) == Approx(5.).margin(1e-6));
}

TEST_CASE("LC_SplinePoints length with fewer than four control points", "[LC_SplinePoints]")
{
    LC_SplinePointsData data(false, false);
    data.useControlPoints = true;
    data.controlPoints = {RS_Vector(0., 0.), RS_Vector(10., 20.), RS_Vector(20., 0.)};
    LC_SplinePoints spline(nullptr, data);
    spline.update();

    // a quadratic Bezier is longer than its chord and shorter than its control polygon
    CHECK(spline.getLength() > 20.);
    CHECK(spline.getLength() < 2. * std::hypot(10., 20.));
}


TEST_CASE("RS_Spline grips move its control points", "[RS_Spline]")
{
    // The reference points are the control points. The nearest one used to come from the ends of the
    // drawn lines, and moving a reference point moved only those ends, until the next rebuild.
    for (const bool closed : {false, true}) {
        INFO((closed ? "closed" : "open"));
        const std::unique_ptr<RS_Spline> spline = makeCubic(closed);
        const std::vector<RS_Vector> before = spline->getControlPoints();
        REQUIRE(before.size() == 5);
        // an inner control point lies off the drawn curve
        const RS_Vector inner = before[2];

        CHECK(compareVector(spline->getNearestRef(inner + RS_Vector(0.5, -0.5)), inner, 1e-9));
        // setSelected() is for the document; the selection flag is what getNearestSelectedRef() reads
        spline->setFlag(RS2::FlagSelected);
        CHECK(compareVector(spline->getNearestSelectedRef(inner + RS_Vector(0.5, -0.5)), inner, 1e-9));

        const RS_Vector offset(3., -4.);
        spline->moveRef(inner, offset);

        const std::vector<RS_Vector> after = spline->getControlPoints();
        REQUIRE(after.size() == before.size());
        for (size_t i = 0; i < after.size(); ++i) {
            CHECK(compareVector(after[i], i == 2 ? inner + offset : before[i], 1e-9));
        }
        requireRebuilt(*spline);
    }
}

TEST_CASE("Non-uniform knot vectors - validation and type handling", "[RS_Spline][nonuniform]")
{
    SECTION("ClampedOpen non-uniform knots - valid")
    {
        RS_SplineData d(3, false);
        d.type = RS_SplineData::SplineType::ClampedOpen;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(10,20), RS_Vector(30,30), RS_Vector(50,20), RS_Vector(60,0), RS_Vector(70,10), RS_Vector(80,0)
        };
        d.weights = {1.0, 2.0, 1.5, 1.0, 1.0, 1.2, 1.0};

        d.knotslist = {0.0, 0.0, 0.0, 0.0, 8.0, 25.0, 55.0, 100.0, 100.0, 100.0, 100.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == true);
        REQUIRE(s.isClosed() == false);
        REQUIRE(s.getDegree() == 3);
        REQUIRE(s.getNumberOfControlPoints() == 7);
    }

    SECTION("ClampedOpen non-uniform - invalid (wrong end multiplicity)")
    {
        RS_SplineData d(3, false);
        d.type = RS_SplineData::SplineType::ClampedOpen;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(10,20), RS_Vector(30,30), RS_Vector(50,20), RS_Vector(60,0), RS_Vector(70,10), RS_Vector(80,0)
        };
        d.weights = {1.0, 2.0, 1.5, 1.0, 1.0, 1.2, 1.0};

        // Note: end multiplicity is only 3 instead of 4 → invalid for ClampedOpen
        d.knotslist = {0.0, 0.0, 0.0, 0.0, 8.0, 25.0, 55.0, 90.0, 100.0, 100.0, 100.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == false);
    }

    SECTION("Standard (open non-clamped non-uniform) - valid")
    {
        RS_SplineData d(3, false);
        d.type = RS_SplineData::SplineType::Standard;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(15,25), RS_Vector(40,35), RS_Vector(80,0)
        };
        d.weights.assign(4, 1.0);
        d.knotslist = {0.0, 12.0, 35.0, 60.0, 100.0, 140.0, 180.0, 220.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == true);
    }

    SECTION("Standard non-uniform - invalid (accidental clamping at start)")
    {
        RS_SplineData d(3, false);
        d.type = RS_SplineData::SplineType::Standard;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(15,25), RS_Vector(40,35), RS_Vector(80,0)
        };
        d.weights.assign(4, 1.0);
        d.knotslist = {0.0, 0.0, 0.0, 0.0, 20.0, 50.0, 100.0, 150.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == false);
    }

    SECTION("WrappedClosed non-uniform knots - valid")
    {
        RS_SplineData d(3, true);
        d.type = RS_SplineData::SplineType::WrappedClosed;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(15,25), RS_Vector(40,35), RS_Vector(70,20), RS_Vector(80,0),
            RS_Vector(0,0), RS_Vector(15,25), RS_Vector(40,35)
        };
        d.weights = {1.0, 1.5, 2.0, 1.5, 1.0, 1.0, 1.5, 2.0};
        d.knotslist = {0.0, 12.0, 35.0, 60.0, 100.0, 140.0, 180.0, 220.0, 260.0, 290.0, 320.0, 350.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == true);
        REQUIRE(s.isClosed() == true);
        REQUIRE(s.hasWrappedControlPoints() == true);
    }

    SECTION("WrappedClosed non-uniform - invalid (clamped-style ends)")
    {
        RS_SplineData d(3, true);
        d.type = RS_SplineData::SplineType::WrappedClosed;
        d.controlPoints.resize(8);
        d.weights.assign(8, 1.0);
        d.knotslist = {0.0, 0.0, 0.0, 0.0, 20.0, 50.0, 100.0, 150.0, 150.0, 150.0, 150.0};

        RS_Spline s(nullptr, d);
        REQUIRE(s.validate() == false);
    }

    SECTION("WrappedClosed non-uniform - valid (missing wrapped control points)")
    {
        RS_SplineData d(3, true);
        d.type = RS_SplineData::SplineType::WrappedClosed;
        d.controlPoints = {
            RS_Vector(0,0), RS_Vector(10,10), RS_Vector(20,10), RS_Vector(30,10), RS_Vector(40,0),
            RS_Vector(99,99), RS_Vector(99,99), RS_Vector(99,99)
        };
        d.weights.assign(8, 1.0);
        d.knotslist = {0.0, 10.0, 20.0, 35.0, 55.0, 80.0, 110.0, 140.0, 170.0, 200.0, 230.0, 260.0};

        // contor will add control point wrapping
        RS_Spline s(nullptr, d);
        REQUIRE(s.validate());
    }
}

TEST_CASE("RS_Spline::setKnotVector preserves repeated knots and rejects invalid input",
          "[RS_Spline][nonuniform][knots]") {
    RS_SplineData data{3, false};
    data.controlPoints = {{0, 0}, {10, 15}, {20, -5}, {30, 20}, {40, 0}, {50, 10}};
    data.weights.assign(data.controlPoints.size(), 1.0);
    RS_Spline spline{nullptr, data};

    const std::vector<double> repeatedKnots{
        0, 0, 0, 0, 1, 1, 2, 2, 2, 2};
    spline.setKnotVector(repeatedKnots);
    CHECK(spline.validate());
    CHECK(spline.getData().knotslist == repeatedKnots);

    auto descendingKnots = repeatedKnots;
    descendingKnots[5] = 0.5;
    spline.setKnotVector(descendingKnots);
    CHECK(spline.validate());
    CHECK(spline.getData().knotslist == repeatedKnots);

    auto nonFiniteKnots = repeatedKnots;
    nonFiniteKnots[4] = std::numeric_limits<double>::infinity();
    spline.setKnotVector(nonFiniteKnots);
    CHECK(spline.validate());
    CHECK(spline.getData().knotslist == repeatedKnots);
}

// Regression: setFitPoints with num == p+1 (single Bezier patch) used to
// short-circuit before solving the interior system, leaving interior control
// points as RS_Vector(false) (which read back as (0,0)).
//
// Reproduces the bug seen in ~/doc/dwg/Pool_Detail.dwg where a degree-3
// scenario-2 spline with 4 fit points rendered with control-point list
// [(223.754,152.933), (0,0), (0,0), (221.427,150.761)].
TEST_CASE("RS_Spline::setFitPoints fills interior CPs for num == p+1",
          "[RS_Spline][regression][fitpoints]") {
  SECTION("Pool_Detail.dwg cubic, 4 fit points") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{223.754, 152.933},
                                  {221.937, 153.336},
                                  {221.244, 152.653},
                                  {221.427, 150.761}};
    spline.setFitPoints(fps);

    REQUIRE(spline.getNumberOfControlPoints() == 4);
    const auto &cps = spline.getData().controlPoints;

    // Endpoints: must equal the first/last fit points.
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));

    // Interior: must be valid (was the bug — left as RS_Vector(false))
    // and must lie within a reasonable bounding box of the fit points.
    for (size_t i = 1; i + 1 < cps.size(); ++i) {
      REQUIRE(cps[i].valid);
      REQUIRE(std::abs(cps[i].x) > 1.0); // definitely not (0, 0)
      REQUIRE(std::abs(cps[i].y) > 1.0);
    }

    // Spline must actually pass through every fit point.
    for (const auto &fp : fps) {
      const RS_Vector nearest = spline.getNearestPointOnEntity(fp, true);
      REQUIRE(compareVector(nearest, fp, 1e-3));
    }
  }

  SECTION("Quadratic, 3 fit points (num == p+1)") {
    RS_SplineData d(2, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}};
    REQUIRE(spline.trySetFitPoints(fps, false));

    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 3);
    REQUIRE(cps[1].valid);
    // Equal chord lengths place the middle fit sample at t=0.5. Solve the
    // quadratic Bezier equation independently for its only interior control.
    CHECK(compareVector(cps[1], RS_Vector(5.0, 20.0), 1e-12));
    CHECK(compareVector(spline.getPointAt(0.5), fps[1], 1e-12));
  }

  // Degenerate inputs: degree higher than num-1.  Without the
  // degree-clamping in setFitPoints, the basis-function loop indexes
  // A[row][idx-1] past sys=num-2 and corrupts memory / segfaults.
  SECTION("Cubic, 3 fit points (num == p) — degree clamped to 2") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}};
    REQUIRE(spline.trySetFitPoints(fps, false));

    // Degree must have been lowered so the spline is well-formed.
    REQUIRE(spline.getDegree() == 2);
    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 3);
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));
    REQUIRE(cps[1].valid);
    CHECK(compareVector(cps[1], RS_Vector(5.0, 20.0), 1e-12));
    CHECK(compareVector(spline.getPointAt(0.5), fps[1], 1e-12));
  }

  SECTION("Cubic, 2 fit points (num < p) — degree clamped to 1") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {10.0, 5.0}};
    spline.setFitPoints(fps);

    REQUIRE(spline.getDegree() == 1);
    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 2);
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));
  }

  SECTION("Two identical fit points produce a valid constant curve") {
    RS_Spline spline(nullptr, RS_SplineData{3, false});
    const RS_Vector point{7.0, -3.0};
    REQUIRE(spline.trySetFitPoints({point, point}, false));
    REQUIRE(spline.getDegree() == 1);
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().controlPoints.size() == 2);
    CHECK(compareVector(spline.getData().controlPoints[0], point, 0.0));
    CHECK(compareVector(spline.getData().controlPoints[1], point, 0.0));
    CHECK(compareVector(spline.getPointAt(0.37), point, 1e-12));
    CHECK(spline.hasCurrentFitDefinition());
  }
}

TEST_CASE("RS_Spline::setFitPoints refuses singular interpolation atomically",
          "[RS_Spline][fitpoints][transaction]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  spline.setFitPoints({{0.0, 0.0}, {2.0, 4.0}, {5.0, 3.0}, {8.0, 0.0}});
  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  // The second-order centripetal term still assigns identical parameters to
  // the two repeated interior points, making the cubic interpolation matrix
  // singular. No part of this candidate may replace the live spline.
  CHECK_FALSE(spline.trySetFitPoints({{0.0, 0.0}, {1.0, 0.0}, {1.0, 0.0},
                                      {1.0, 0.0}, {2.0, 0.0}}));

  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }

}

TEST_CASE("RS_Spline fit-point budget accepts its boundary and refuses atomically",
          "[RS_Spline][fitpoints][budget]") {
  using Budget = RS_SplineFitBudget;
  CHECK(Budget::allows(Budget::MaxPointCount, Budget::MaxSystemSize));
  CHECK_FALSE(Budget::allows(Budget::MaxPointCount + 1, 1));
  CHECK_FALSE(Budget::allows(Budget::MaxPointCount,
                             Budget::MaxSystemSize + 1));
  CHECK_FALSE(Budget::allows(std::numeric_limits<size_t>::max(),
                             std::numeric_limits<size_t>::max()));

  std::vector<RS_Vector> boundaryPoints;
  boundaryPoints.reserve(Budget::MaxPointCount);
  for (size_t i = 0; i < Budget::MaxPointCount; ++i) {
    const double x = static_cast<double>(i);
    boundaryPoints.emplace_back(x, std::sin(x * 0.03));
  }

  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.trySetFitPoints(boundaryPoints));
  REQUIRE(spline.validate());
  CHECK(spline.getData().fitPoints.size() == Budget::MaxPointCount);
  CHECK(spline.getData().controlPoints.size() == Budget::MaxPointCount);
  REQUIRE(spline.count() > 0);

  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  auto oversizedPoints = boundaryPoints;
  oversizedPoints.emplace_back(static_cast<double>(Budget::MaxPointCount),
                               std::sin(Budget::MaxPointCount * 0.03));
  CHECK_FALSE(spline.trySetFitPoints(oversizedPoints));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }

  RS_Spline tangentSpline{nullptr, RS_SplineData{3, false}};
  REQUIRE(tangentSpline.setFitPointsWithTangents(
      boundaryPoints, {1.0, 0.0}, {1.0, 0.0}));
  REQUIRE(tangentSpline.validate());
  CHECK(tangentSpline.getData().fitPoints.size() == Budget::MaxPointCount);
  const RS_SplineData tangentBefore = tangentSpline.getData();
  const RS_Vector tangentMinBefore = tangentSpline.getMin();
  const RS_Vector tangentMaxBefore = tangentSpline.getMax();
  std::vector<const RS_Entity*> tangentChildrenBefore;
  for (int i = 0; i < tangentSpline.count(); ++i) {
    tangentChildrenBefore.push_back(tangentSpline.entityAt(i));
  }

  CHECK_FALSE(tangentSpline.setFitPointsWithTangents(
      oversizedPoints, {1.0, 0.0}, {1.0, 0.0}));
  CHECK(sameSplineDataBits(tangentSpline.getData(), tangentBefore));
  CHECK(samePointBits(tangentSpline.getMin(), tangentMinBefore));
  CHECK(samePointBits(tangentSpline.getMax(), tangentMaxBefore));
  REQUIRE(tangentSpline.count() ==
          static_cast<int>(tangentChildrenBefore.size()));
  for (int i = 0; i < tangentSpline.count(); ++i) {
    CHECK(tangentSpline.entityAt(i) ==
          tangentChildrenBefore[static_cast<size_t>(i)]);
  }
}

TEST_CASE("RS_Spline fit-point interpolation honors endpoint tangents",
          "[RS_Spline][fitpoints][tangents]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  const RS_Vector startTangent{2.0, 1.0};
  const RS_Vector endTangent{1.0, -3.0};

  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, startTangent, endTangent));
  REQUIRE(spline.validate());
  CHECK(spline.getData().fitTangentsConstrained);
  CHECK(spline.getData().fitStartTangent == startTangent);
  CHECK(spline.getData().fitEndTangent == endTangent);
  CHECK(spline.getData().fitPoints == fitPoints);

  LC_CurveJet startJet;
  LC_CurveJet endJet;
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(compareVector(startJet.point, fitPoints.front(), 1e-9));
  CHECK(compareVector(endJet.point, fitPoints.back(), 1e-9));
  CHECK(compareVector(startJet.first, startTangent / startTangent.magnitude(),
                      1e-8));
  CHECK(compareVector(endJet.first, endTangent / endTangent.magnitude(), 1e-8));
  for (const RS_Vector &fitPoint : fitPoints) {
    CHECK(compareVector(spline.getNearestPointOnEntity(fitPoint, true), fitPoint,
                        1e-7));
  }
}

TEST_CASE("RS_Spline validates constrained tangent metadata against its curve",
          "[RS_Spline][fitpoints][tangents][consistency]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, {2.0, 1.0}, {1.0, -3.0}));
  CHECK(spline.fitTangentsMatchCurve());

  RS_SplineData misplacedFit = spline.getData();
  misplacedFit.fitPoints[1].y += 1.0;
  RS_Spline badFit{nullptr, misplacedFit};
  CHECK_FALSE(badFit.fitTangentsMatchCurve());

  RS_SplineData opposingTangent = spline.getData();
  opposingTangent.fitStartTangent *= -1.0;
  RS_Spline badTangent{nullptr, opposingTangent};
  CHECK_FALSE(badTangent.fitTangentsMatchCurve());

  RS_SplineData rational = spline.getData();
  rational.weights[1] = 0.75;
  rational.weights[2] = 0.8;
  rational.fitPoints.clear();
  rational.fitTolerance = 1e-2;
  RS_Spline rationalCurve{nullptr, rational};
  for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
    LC_CurveJet jet;
    REQUIRE(rationalCurve.tryEvaluateJet(parameter,
                                         parameter == 1.0
                                             ? LC_CurveEvaluationSide::Left
                                             : LC_CurveEvaluationSide::Right,
                                         jet));
    rational.fitPoints.push_back(jet.point);
  }
  rational.fitStartTangent = rational.controlPoints[1] - rational.controlPoints[0];
  rational.fitEndTangent = rational.controlPoints.back() -
                           rational.controlPoints[rational.controlPoints.size() - 2];
  RS_Spline consistentRational{nullptr, rational};
  CHECK(consistentRational.validate());
  LC_CurveJet rationalStartJet;
  LC_CurveJet rationalEndJet;
  REQUIRE(consistentRational.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                            rationalStartJet));
  REQUIRE(consistentRational.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left,
                                           rationalEndJet));
  CHECK((rationalStartJet.first / rationalStartJet.first.magnitude()) ==
        (rational.fitStartTangent / rational.fitStartTangent.magnitude()));
  CHECK((rationalEndJet.first / rationalEndJet.first.magnitude()) ==
        (rational.fitEndTangent / rational.fitEndTangent.magnitude()));
  double maxFitResidual = 0.0;
  for (const auto& point : rational.fitPoints) {
    maxFitResidual = std::max(maxFitResidual,
        consistentRational.getNearestPointOnEntity(point, true).distanceTo(point));
  }
  INFO("rational fit residual=" << maxFitResidual);
  CHECK(maxFitResidual <= rational.fitTolerance);
  CHECK(consistentRational.fitTangentsMatchCurve());

  rational.fitEndTangent *= -1.0;
  RS_Spline inconsistentRational{nullptr, rational};
  CHECK_FALSE(inconsistentRational.fitTangentsMatchCurve());

  rational.fitEndTangent *= -1.0;
  rational.weights[2] = std::numeric_limits<double>::quiet_NaN();
  RS_Spline invalidWeight{nullptr, rational};
  CHECK_FALSE(invalidWeight.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent metadata verification respects the fit-point budget",
          "[RS_Spline][fitpoints][tangents][budget]") {
  using Budget = RS_SplineFitBudget;
  RS_SplineData boundary{1, false};
  boundary.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  boundary.knotslist = {0.0, 0.0, 1.0, 1.0};
  boundary.weights = {1.0, 1.0};
  boundary.fitPoints.reserve(Budget::MaxPointCount);
  for (std::size_t index = 0; index < Budget::MaxPointCount; ++index) {
    boundary.fitPoints.emplace_back(
        4.0 * static_cast<double>(index) /
            static_cast<double>(Budget::MaxPointCount - 1),
        0.0);
  }
  boundary.fitTangentsConstrained = true;
  boundary.fitTolerance = 1e-12;
  boundary.fitStartTangent = {1.0, 0.0};
  boundary.fitEndTangent = {1.0, 0.0};

  RS_Spline accepted{nullptr, boundary};
  REQUIRE(accepted.validate());
  CHECK(accepted.fitTangentsMatchCurve());

  RS_SplineData oversized = boundary;
  oversized.fitPoints.emplace_back(2.0, 0.0);
  REQUIRE(oversized.fitPoints.size() == Budget::MaxPointCount + 1);
  RS_Spline refused{nullptr, oversized};
  REQUIRE(refused.validate());
  const auto geometryBefore = RS_Spline::geometryFingerprint(refused.getData());
  const auto countBefore = refused.count();
  CHECK_FALSE(refused.fitTangentsMatchCurve());
  CHECK(RS_Spline::geometryFingerprint(refused.getData()) == geometryBefore);
  CHECK(refused.count() == countBefore);
  CHECK(sameSplineDataBits(refused.getData(), oversized));
}

TEST_CASE("RS_Spline tangent verification is independent of display children",
          "[RS_Spline][fitpoints][tangents][budget][display]") {
  struct RestoreDebugLevel {
    RS_Debug::RS_DebugLevel level;
    ~RestoreDebugLevel() { RS_DEBUG->setLevel(level); }
  } restoreDebugLevel{RS_DEBUG->getLevel()};
  RS_DEBUG->setLevel(RS_Debug::D_WARNING);
  RS_SplineData data{1, false};
  data.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.knotslist = {0.0, 0.0, 1.0, 1.0};
  data.weights = {1.0, 1.0};
  data.fitPoints.assign(RS_SplineFitBudget::MaxPointCount, {2.0, 0.0});
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-12;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  RS_Spline spline{nullptr, data};
  spline.setAutoUpdateBorders(false);
  spline.clear();
  constexpr std::size_t displayLimit = 4096;
  for (std::size_t i = 0; i < displayLimit; ++i) {
    spline.addEntity(new RS_Line(&spline, {0.0, 0.0}, {4.0, 0.0}));
  }
  REQUIRE(spline.count() == displayLimit);
  REQUIRE(spline.validate());
  CHECK(spline.fitTangentsMatchCurve());

  spline.addEntity(new RS_Line(&spline, {0.0, 0.0}, {4.0, 0.0}));
  REQUIRE(spline.count() == displayLimit + 1);
  const auto before = spline.getData();
  const auto minBefore = spline.getMin();
  const auto maxBefore = spline.getMax();
  const auto* firstBefore = spline.entityAt(0);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == displayLimit + 1);
  CHECK(spline.entityAt(0) == firstBefore);
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));

  spline.clear();
  spline.addEntity(new RS_Spline(&spline, data));
  REQUIRE(spline.count() == 1);
  const auto* nestedBefore = spline.entityAt(0);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == 1);
  CHECK(spline.entityAt(0) == nestedBefore);
  CHECK(sameSplineDataBits(spline.getData(), before));

  spline.clear();
  auto* hiddenLine = new RS_Line(&spline, {0.0, 9.0}, {4.0, 9.0});
  spline.addEntity(hiddenLine);
  hiddenLine->setVisible(false);
  hiddenLine->setFlag(RS2::FlagDeleted);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == 1);
  CHECK(spline.entityAt(0) == hiddenLine);
  spline.clear();
  CHECK(spline.fitTangentsMatchCurve());
  spline.setVisible(false);
  CHECK(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent verification rejects nonfinite interior knots",
          "[RS_Spline][fitpoints][tangents][budget][knots]") {
  RS_SplineData data{1, false};
  data.knotslist.push_back(0.0);
  for (int i = 0; i < 16; ++i) {
    data.controlPoints.emplace_back(i, 0.0);
    data.knotslist.push_back(i);
  }
  data.knotslist.push_back(15.0);
  data.weights.assign(data.controlPoints.size(), 1.0);
  data.fitPoints = {{0.0, 0.0}, {15.0, 0.0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-10;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  const double invalidValues[] = {std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity(),
                                  -std::numeric_limits<double>::infinity()};
  for (const double invalid : invalidValues) {
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());
    // The cached display remains from the finite spline. Neither it nor the
    // endpoint jets can certify a mutated interior knot vector.
    spline.getData().knotslist[7] = invalid;
    const auto before = spline.getData();
    const auto minBefore = spline.getMin();
    const auto maxBefore = spline.getMax();
    const auto childCount = spline.count();
    const auto* firstChild = spline.entityAt(0);
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(samePointBits(spline.getMin(), minBefore));
    CHECK(samePointBits(spline.getMax(), maxBefore));
    CHECK(spline.count() == childCount);
    CHECK(spline.entityAt(0) == firstChild);
  }
}

TEST_CASE("RS_Spline tangent verification refuses malformed knot and weight counts",
          "[RS_Spline][fitpoints][tangents][budget][shape]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.knotslist = {0.0, 0.0, 1.0, 1.0};
  data.weights = {1.0, 1.0};
  data.fitPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-10;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  for (const int mutation : {0, 1, 2, 3}) {
    INFO("mutation=" << mutation);
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());
    // Alter data directly so the original display lines and bounds remain.
    if (mutation == 0) spline.getData().knotslist.clear();
    if (mutation == 1) spline.getData().knotslist.resize(65536, 1.0);
    if (mutation == 2) spline.getData().weights.clear();
    if (mutation == 3) spline.getData().weights.resize(65536, 1.0);
    const auto before = spline.getData();
    const auto minBefore = spline.getMin();
    const auto maxBefore = spline.getMax();
    const auto childCount = spline.count();
    const auto* firstChild = spline.entityAt(0);
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(samePointBits(spline.getMin(), minBefore));
    CHECK(samePointBits(spline.getMax(), maxBefore));
    CHECK(spline.count() == childCount);
    CHECK(spline.entityAt(0) == firstChild);
  }
}

TEST_CASE("RS_Spline validates rational quadratic tangent metadata",
          "[RS_Spline][fitpoints][tangents][rational][quadratic]") {
  RS_SplineData data{2, false};
  data.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
  data.knotslist = {0, 0, 0, 1, 1, 1};
  data.weights = {1.0, 0.7, 1.0};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-2;
  data.fitStartTangent = {2, 3};
  data.fitEndTangent = {3, -3};
  RS_Spline evaluator{nullptr, data};
  for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
    LC_CurveJet jet;
    REQUIRE(evaluator.tryEvaluateJet(parameter,
        parameter == 1.0 ? LC_CurveEvaluationSide::Left
                         : LC_CurveEvaluationSide::Right, jet));
    data.fitPoints.push_back(jet.point);
  }

  RS_Spline matched{nullptr, data};
  CHECK(matched.validate());
  CHECK(matched.fitTangentsMatchCurve());
  data.fitEndTangent *= -1.0;
  RS_Spline opposing{nullptr, data};
  CHECK_FALSE(opposing.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline validates degree-one tangent metadata",
          "[RS_Spline][fitpoints][tangents][linear]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0, 0}, {4, 0}};
  data.knotslist = {0, 0, 1, 1};
  data.weights = {1.0, 0.5};
  data.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-8;
  data.fitStartTangent = {1, 0};
  data.fitEndTangent = {3, 0};

  RS_Spline matched{nullptr, data};
  CHECK(matched.validate());
  CHECK(matched.fitTangentsMatchCurve());

  data.fitEndTangent = {-1, 0};
  RS_Spline opposing{nullptr, data};
  CHECK_FALSE(opposing.fitTangentsMatchCurve());

  data.fitEndTangent = {1, 0};
  data.fitPoints[1].y = 1e-3;
  RS_Spline misplacedFit{nullptr, data};
  CHECK_FALSE(misplacedFit.fitTangentsMatchCurve());

  data = RS_SplineData{1, false};
  data.controlPoints = {{0, 0}, {4, 2}};
  data.knotslist = {0, 0, 1, 1};
  data.weights = {1.0, 0.5};
  data.fitPoints = {{0, 0}, {4, 2}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-8;
  data.fitStartTangent = {2, 1};
  RS_Spline oneEnded{nullptr, data};
  REQUIRE(oneEnded.fitTangentsMatchCurve());

  oneEnded.rotate({0, 0}, 0.37);
  oneEnded.scale({0, 0}, {2.0, 0.5});
  CHECK(oneEnded.fitTangentsMatchCurve());
  oneEnded.revertDirection();
  CHECK(oneEnded.fitTangentsMatchCurve());
  CHECK(oneEnded.getData().fitStartTangent.magnitude() == 0.0);
  CHECK(oneEnded.getData().fitEndTangent.x < 0.0);
}

TEST_CASE("RS_Spline fit interpolation uses a natural unconstrained end",
          "[RS_Spline][fitpoints][tangents]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  for (const bool constrainStart : {true, false}) {
    const RS_Vector requested{2.0, -1.0};
    const RS_Vector absent{0.0, 0.0};
    const RS_Vector start = constrainStart ? requested : absent;
    const RS_Vector end = constrainStart ? absent : requested;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents(fitPoints, start, end));
    REQUIRE(spline.validate());
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(spline.getData().fitStartTangent == start);
    CHECK(spline.getData().fitEndTangent == end);

    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                  startJet));
    REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
    const RS_Vector unit = requested / requested.magnitude();
    if (constrainStart) {
      CHECK(compareVector(startJet.first, unit, 1e-8));
      CHECK(endJet.second.magnitude() < 1e-8);
    } else {
      CHECK(startJet.second.magnitude() < 1e-8);
      CHECK(compareVector(endJet.first, unit, 1e-8));
    }
    for (const RS_Vector &fitPoint : fitPoints) {
      CHECK(compareVector(spline.getNearestPointOnEntity(fitPoint, true),
                          fitPoint, 1e-7));
    }
  }

  for (const bool constrainStart : {true, false}) {
    const RS_Vector requested{0.0, 3.0};
    const RS_Vector absent{0.0, 0.0};
    const RS_Vector start = constrainStart ? requested : absent;
    const RS_Vector end = constrainStart ? absent : requested;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents({{0.0, 0.0}, {4.0, 2.0}}, start, end));
    REQUIRE(spline.validate());
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
    const RS_Vector unit = requested / requested.magnitude();
    if (constrainStart) {
      CHECK(compareVector(startJet.first, unit, 1e-8));
      CHECK(endJet.second.magnitude() < 1e-8);
    } else {
      CHECK(startJet.second.magnitude() < 1e-8);
      CHECK(compareVector(endJet.first, unit, 1e-8));
    }
  }
}

TEST_CASE("RS_Spline constrained fit directions survive transforms and reversal",
          "[RS_Spline][fitpoints][tangents][transform]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  const RS_Vector requestedStart{2.0, -1.0};
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, requestedStart, {0.0, 0.0}));

  constexpr double angle = 0.37;
  RS_Vector expectedTangent = requestedStart;
  expectedTangent.rotate({std::cos(angle), std::sin(angle)});
  spline.rotate({0.0, 0.0}, angle);
  expectedTangent = {2.0 * expectedTangent.x, 3.0 * expectedTangent.y};
  spline.scale({0.0, 0.0}, {2.0, 3.0});

  LC_CurveJet startJet;
  LC_CurveJet endJet;
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(compareVector(startJet.first / startJet.first.magnitude(),
                      expectedTangent / expectedTangent.magnitude(), 1e-8));
  CHECK(endJet.second.magnitude() < 1e-7);
  CHECK(spline.getData().fitStartTangent.distanceTo(expectedTangent) < 1e-12);
  CHECK(spline.getData().fitEndTangent.magnitude() == 0.0);
  for (const auto& point : spline.getData().fitPoints)
    CHECK(compareVector(spline.getNearestPointOnEntity(point, true), point, 1e-7));

  spline.revertDirection();
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(startJet.second.magnitude() < 1e-7);
  CHECK(compareVector(endJet.first / endJet.first.magnitude(),
                      -expectedTangent / expectedTangent.magnitude(), 1e-8));
  CHECK(spline.getData().fitStartTangent.magnitude() == 0.0);
  CHECK(spline.getData().fitEndTangent.distanceTo(-expectedTangent) < 1e-12);
  const RS_Vector transformedLast = fitPoints.back().rotated({std::cos(angle), std::sin(angle)});
  CHECK(spline.getData().fitPoints.front().distanceTo(
            RS_Vector{2.0 * transformedLast.x, 3.0 * transformedLast.y}) < 1e-7);
}

TEST_CASE("RS_Spline tangent interpolation is stable at large coordinates and short spans",
          "[RS_Spline][fitpoints][tangents][conditioning]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {1.0e-6, 2.0e-6}, {2.0, 1.0}, {4.0, 0.0}};
  const RS_Vector offset{1.0e8, -1.0e8};
  std::vector<RS_Vector> translatedFitPoints;
  for (const auto& point : fitPoints) translatedFitPoints.push_back(point + offset);

  RS_Spline local{nullptr, RS_SplineData{3, false}};
  RS_Spline translated{nullptr, RS_SplineData{3, false}};
  REQUIRE(local.setFitPointsWithTangents(fitPoints, {1.0, 0.25}, {0.0, 0.0}));
  REQUIRE(translated.setFitPointsWithTangents(translatedFitPoints, {1.0, 0.25}, {0.0, 0.0}));
  REQUIRE(local.validate());
  REQUIRE(translated.validate());
  REQUIRE(local.getData().controlPoints.size() == translated.getData().controlPoints.size());
  for (std::size_t i = 0; i < local.getData().controlPoints.size(); ++i) {
    CHECK((translated.getData().controlPoints[i] - local.getData().controlPoints[i])
              .distanceTo(offset) < 1e-4);
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation preserves a tiny local curve at a high origin",
          "[RS_Spline][fitpoints][conditioning]") {
  const std::vector<RS_Vector> localFitPoints{{0.0, 0.0}, {-36.0, -124.0},
                                               {2.0, 132.0}};
  const RS_Vector origin{1.0e16, -1.0e16};
  std::vector<RS_Vector> translatedFitPoints;
  for (const RS_Vector& point : localFitPoints) {
    translatedFitPoints.push_back(point + origin);
  }

  RS_Spline local{nullptr, RS_SplineData{3, false}};
  RS_Spline translated{nullptr, RS_SplineData{3, false}};
  REQUIRE(local.trySetFitPoints(localFitPoints, false));
  REQUIRE(translated.trySetFitPoints(translatedFitPoints, false));
  REQUIRE(local.getDegree() == 2);
  REQUIRE(translated.getDegree() == 2);
  REQUIRE(local.getData().controlPoints.size() == 3);
  REQUIRE(translated.getData().controlPoints.size() == 3);

  // Three fit points produce one quadratic Bezier span. With chord-length
  // parameters, the middle fit point must lie on that span at t = d0 / (d0+d1).
  const double firstChord = localFitPoints[0].distanceTo(localFitPoints[1]);
  const double secondChord = localFitPoints[1].distanceTo(localFitPoints[2]);
  const double parameter = firstChord / (firstChord + secondChord);
  const auto quadraticBezierAt = [parameter](const RS_SplineData& data,
                                              const RS_Vector& localOrigin) {
    const double remaining = 1.0 - parameter;
    return (data.controlPoints[0] - localOrigin) * (remaining * remaining) +
           (data.controlPoints[1] - localOrigin) *
               (2.0 * remaining * parameter) +
           (data.controlPoints[2] - localOrigin) *
               (parameter * parameter) +
           localOrigin;
  };

  const RS_Vector localCurvePoint =
      quadraticBezierAt(local.getData(), RS_Vector{0.0, 0.0});
  const RS_Vector translatedCurvePoint =
      quadraticBezierAt(translated.getData(), origin);
  CAPTURE(parameter, localCurvePoint.x, localCurvePoint.y,
          translatedCurvePoint.x, translatedCurvePoint.y,
          translatedFitPoints[1].x, translatedFitPoints[1].y);
  CHECK(localCurvePoint.distanceTo(localFitPoints[1]) < 1e-12);
  CHECK(translatedCurvePoint.distanceTo(translatedFitPoints[1]) < 1.5);
  for (std::size_t i = 0; i < local.getData().controlPoints.size(); ++i) {
    CHECK((translated.getData().controlPoints[i] - origin)
              .distanceTo(local.getData().controlPoints[i]) < 2.0);
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation matches fractional chord parameters across scales",
          "[RS_Spline][fitpoints][conditioning][fractional]") {
  const std::vector<RS_Vector> baseFitPoints{{0.0, 0.0}, {2.0, 0.0},
                                              {4.0, 0.001}, {6.0, 0.003}};
  std::vector<double> parameters{0.0};
  for (size_t i = 1; i < baseFitPoints.size(); ++i) {
    double step = std::sqrt(baseFitPoints[i].distanceTo(baseFitPoints[i - 1]));
    if (i >= 2) {
      const double secondDifference =
          ((baseFitPoints[i] - baseFitPoints[i - 1]) -
           (baseFitPoints[i - 1] - baseFitPoints[i - 2]))
              .magnitude();
      if (secondDifference > 0.0) {
        step += 2.9 * std::sqrt(secondDifference);
      }
    }
    parameters.push_back(parameters.back() + step);
  }
  const double parameterTotal = parameters.back();
  for (double& parameter : parameters) {
    parameter /= parameterTotal;
  }
  const double t1 = parameters[1];
  const double t2 = parameters[2];

  // Independent cubic Bezier inversion: the 4 fit points define one span,
  // and the two internal control points follow from a 2x2 linear system.
  const auto coefficients = [](const double t) {
    const double s = 1.0 - t;
    return std::pair{3.0 * s * s * t, 3.0 * s * t * t};
  };
  const auto [a1, b1] = coefficients(t1);
  const auto [a2, b2] = coefficients(t2);
  const auto residual = [&baseFitPoints](const double t,
                                         const RS_Vector& fitPoint) {
    const double s = 1.0 - t;
    return fitPoint - baseFitPoints.front() * (s * s * s) -
           baseFitPoints.back() * (t * t * t);
  };
  const RS_Vector r1 = residual(t1, baseFitPoints[1]);
  const RS_Vector r2 = residual(t2, baseFitPoints[2]);
  const double determinant = a1 * b2 - a2 * b1;
  REQUIRE(std::abs(determinant) > 0.01);
  const RS_Vector expectedC1 = (r1 * b2 - r2 * b1) / determinant;
  const RS_Vector expectedC2 = (r2 * a1 - r1 * a2) / determinant;

  for (const double scale : {1.0e-9, 1.0, 1.0e9}) {
    CAPTURE(scale, t1, t2, expectedC1.x, expectedC1.y,
            expectedC2.x, expectedC2.y);
    std::vector<RS_Vector> fitPoints;
    for (const RS_Vector& point : baseFitPoints) {
      fitPoints.push_back(point * scale);
    }

    RS_Spline spline(nullptr, RS_SplineData{3, false});
    REQUIRE(spline.trySetFitPoints(fitPoints, true));
    REQUIRE(spline.getDegree() == 3);
    REQUIRE(spline.getData().controlPoints.size() == 4);
    const double tolerance =
        128.0 * std::numeric_limits<double>::epsilon() * scale;
    CHECK((spline.getData().controlPoints[1] - expectedC1 * scale)
              .magnitude() <= tolerance);
    CHECK((spline.getData().controlPoints[2] - expectedC2 * scale)
              .magnitude() <= tolerance);
    for (size_t i = 0; i < fitPoints.size(); ++i) {
      const double parameter = i == 0 ? 0.0 : i == 1 ? t1 : i == 2 ? t2 : 1.0;
      CHECK((spline.getPointAt(parameter) - fitPoints[i]).magnitude() <=
            tolerance);
    }
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation refuses nonfinite and overflowing inputs atomically",
          "[RS_Spline][fitpoints][conditioning][transaction]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.trySetFitPoints(
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, 3.0}, {8.0, 0.0}}));
  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  CHECK_FALSE(spline.trySetFitPoints(
      {{0.0, 0.0},
       {std::numeric_limits<double>::infinity(), 1.0}}));
  CHECK_FALSE(spline.trySetFitPoints(
      {{std::numeric_limits<double>::max(), 0.0},
       {-std::numeric_limits<double>::max(), 1.0}}));

  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }
}

TEST_CASE("RS_Spline tangent interpolation covers representable short-span grid",
          "[RS_Spline][fitpoints][tangents][conditioning][matrix]") {
  for (const double firstSpan : {1.0e-4, 1.0e-6, 1.0e-8}) {
    for (const RS_Vector offset : {RS_Vector{0.0, 0.0},
                                   RS_Vector{1.0e8, -1.0e8}}) {
      CAPTURE(firstSpan, offset.x, offset.y);
      std::vector<RS_Vector> fitPoints{
          offset,
          offset + RS_Vector{firstSpan, firstSpan * 0.25},
          offset + RS_Vector{2.0, 1.0},
          offset + RS_Vector{4.0, 0.0}};
      REQUIRE(fitPoints.front().distanceTo(fitPoints[1]) > 0.0);

      RS_Spline spline{nullptr, RS_SplineData{3, false}};
      REQUIRE(spline.setFitPointsWithTangents(
          fitPoints, {1.0, 0.25}, {0.0, 0.0}));
      REQUIRE(spline.validate());
      LC_CurveJet startJet;
      LC_CurveJet endJet;
      REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                    startJet));
      REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left,
                                    endJet));
      const RS_Vector expectedDirection{1.0 / std::sqrt(1.0625),
                                        0.25 / std::sqrt(1.0625)};
      const RS_Vector actualDirection =
          startJet.first / startJet.first.magnitude();
      const double tangentHandle =
          spline.getData().controlPoints[1].distanceTo(
              spline.getData().controlPoints[0]);
      const double coordinateScale = std::max(
          {1.0, std::abs(offset.x), std::abs(offset.y)});
      const double directionTolerance = std::max(
          1e-7, 8.0 * std::numeric_limits<double>::epsilon() * coordinateScale /
                    tangentHandle);
      const double directionError = actualDirection.distanceTo(expectedDirection);
      CAPTURE(directionTolerance, directionError);
      CHECK(directionError <= directionTolerance);
      CHECK(endJet.second.magnitude() < 1e-6);
      for (const RS_Vector& fitPoint : fitPoints) {
        CHECK(spline.getNearestPointOnEntity(fitPoint, true)
                  .distanceTo(fitPoint) < 1e-5);
      }
    }
  }
}

TEST_CASE("RS_Spline tangent interpolation rejects unsupported inputs atomically",
          "[RS_Spline][fitpoints][tangents]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  spline.setFitPoints({{0.0, 0.0}, {1.0, 2.0}, {3.0, 0.0}});
  const RS_SplineData before = spline.getData();

  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}}, {}, {}));
  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}}, {1.0e308, 1.0e308}, {}));
  CHECK(spline.getData().controlPoints == before.controlPoints);
  CHECK(spline.getData().knotslist == before.knotslist);
  CHECK(spline.getData().fitPoints == before.fitPoints);
  CHECK_FALSE(spline.getData().fitTangentsConstrained);

  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}, {1.0, 2.0}}, {1.0, 0.0}, {0.0, 1.0}));
  CHECK(spline.getData().controlPoints == before.controlPoints);
  CHECK(spline.getData().knotslist == before.knotslist);
  CHECK(spline.getData().fitPoints == before.fitPoints);
}

// ---------------------------------------------------------------------------
// Checked jet evaluation (tryEvaluateJet). Analytic fixtures are the oracle;
// central differences are only a secondary check away from knots.
// ---------------------------------------------------------------------------
namespace {
RS_Spline makeSpline(const size_t degree, const std::vector<RS_Vector>& controls,
                     const std::vector<double>& knots, std::vector<double> weights = {}) {
    RS_SplineData data(static_cast<int>(degree), false);
    data.controlPoints = controls;
    data.knotslist = knots;
    data.weights = weights.empty() ? std::vector<double>(controls.size(), 1.0) : std::move(weights);
    return RS_Spline(nullptr, data);
}

LC_CurveJet jetAt(const RS_Spline& spline, const double t,
                  const LC_CurveEvaluationSide side = LC_CurveEvaluationSide::Interior) {
    LC_CurveJet jet;
    REQUIRE(spline.tryEvaluateJet(t, side, jet));
    return jet;
}

// The cubic Bezier the review of the old evaluator used: it returned NaN
// derivatives for it at every parameter.
const std::vector<RS_Vector> g_bezier{{0.0, 0.0}, {1.0, 3.0}, {2.0, -3.0}, {3.0, 0.0}};

RS_Vector bezierPoint(const double t) {
    const double s = 1.0 - t;
    return g_bezier[0] * (s * s * s) + g_bezier[1] * (3.0 * s * s * t) +
           g_bezier[2] * (3.0 * s * t * t) + g_bezier[3] * (t * t * t);
}
RS_Vector bezierFirst(const double t) {
    const double s = 1.0 - t;
    return ((g_bezier[1] - g_bezier[0]) * (s * s) + (g_bezier[2] - g_bezier[1]) * (2.0 * s * t) +
            (g_bezier[3] - g_bezier[2]) * (t * t)) * 3.0;
}
RS_Vector bezierSecond(const double t) {
    return ((g_bezier[2] - g_bezier[1] * 2.0 + g_bezier[0]) * (1.0 - t) +
            (g_bezier[3] - g_bezier[2] * 2.0 + g_bezier[1]) * t) * 6.0;
}
} // namespace

TEST_CASE("RS_Spline::tryEvaluateJet matches a cubic Bezier exactly", "[spline][jet]") {
    const RS_Spline spline = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    for (const double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const LC_CurveJet jet = jetAt(spline, t);
        CHECK(compareVector(jet.point, bezierPoint(t), 1e-12));
        CHECK(compareVector(jet.first, bezierFirst(t), 1e-12));
        CHECK(compareVector(jet.second, bezierSecond(t), 1e-12));
    }
    // the values the old evaluator reported as NaN
    const LC_CurveJet quarter = jetAt(spline, 0.25);
    CHECK(compareVector(quarter.first, RS_Vector{3.0, -1.125}, 1e-12));
    CHECK(compareVector(quarter.second, RS_Vector{0.0, -27.0}, 1e-12));
}

TEST_CASE("RS_Spline::tryEvaluateJet on a degree-1 line", "[spline][jet]") {
    const RS_Spline line = makeSpline(1, {{1.0, 2.0}, {4.0, 6.0}}, {0, 0, 2, 2});
    const LC_CurveJet jet = jetAt(line, 0.5);
    CHECK(compareVector(jet.point, RS_Vector{1.75, 3.0}, 1e-12));
    CHECK(compareVector(jet.first, RS_Vector{1.5, 2.0}, 1e-12)); // (P1 - P0) / knot span 2
    CHECK(compareVector(jet.second, RS_Vector{0.0, 0.0}, 1e-12));
}

TEST_CASE("RS_Spline::tryEvaluateJet on a rational quarter circle", "[spline][jet]") {
    const double w = std::sqrt(0.5);
    const RS_Spline arc = makeSpline(2, {{1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}},
                                     {0, 0, 0, 1, 1, 1}, {1.0, w, 1.0});
    // End derivatives of a rational quadratic: C'(0) = 2 w1/w0 (P1 - P0).
    CHECK(compareVector(jetAt(arc, 0.0).first, RS_Vector{0.0, 2.0 * w}, 1e-12));
    CHECK(compareVector(jetAt(arc, 1.0).first, RS_Vector{-2.0 * w, 0.0}, 1e-12));
    for (const double t : {0.0, 0.1, 0.37, 0.5, 0.81, 1.0}) {
        const LC_CurveJet jet = jetAt(arc, t);
        CHECK(jet.point.magnitude() == Approx(1.0).margin(1e-12));
        // tangent perpendicular to the radius, curvature exactly 1 (counter-clockwise)
        CHECK(RS_Vector::dotP(jet.point, jet.first) == Approx(0.0).margin(1e-12));
        const double speed = jet.first.magnitude();
        const double cross = jet.first.x * jet.second.y - jet.first.y * jet.second.x;
        CHECK(cross / (speed * speed * speed) == Approx(1.0).margin(1e-10));
    }
}

TEST_CASE("RS_Spline::tryEvaluateJet takes one-sided limits at a repeated knot", "[spline][jet]") {
    // Two cubic Bezier pieces joined with a kink at t = 1 (knot multiplicity 3).
    const std::vector<RS_Vector> controls{{0, 0}, {1, 1}, {2, 1}, {3, 0}, {4, 2}, {5, 2}, {6, 0}};
    const RS_Spline spline = makeSpline(3, controls, {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    const LC_CurveJet left = jetAt(spline, 1.0, LC_CurveEvaluationSide::Left);
    const LC_CurveJet right = jetAt(spline, 1.0, LC_CurveEvaluationSide::Right);
    CHECK(compareVector(left.point, controls[3], 1e-12));
    CHECK(compareVector(right.point, controls[3], 1e-12));
    CHECK(compareVector(left.first, (controls[3] - controls[2]) * 3.0, 1e-12));
    CHECK(compareVector(right.first, (controls[4] - controls[3]) * 3.0, 1e-12));
    CHECK(compareVector(left.second, (controls[3] - controls[2] * 2.0 + controls[1]) * 6.0, 1e-12));
    CHECK(compareVector(right.second, (controls[5] - controls[4] * 2.0 + controls[3]) * 6.0, 1e-12));
    // Interior at an interior knot is the right limit.
    CHECK(compareVector(jetAt(spline, 1.0).first, right.first, 1e-12));
    CHECK(spline.getBreakParameters() == std::vector<double>{0.0, 1.0, 2.0});
}

TEST_CASE("RS_Spline::tryEvaluateJet agrees with central differences on non-uniform knots",
          "[spline][jet]") {
    const RS_Spline spline = makeSpline(
        3, {{0, 0}, {1, 2}, {3, 3}, {4, 1}, {6, 2}, {7, 0}}, {0, 0, 0, 0, 0.3, 1.2, 2, 2, 2, 2},
        {1.0, 0.7, 1.4, 1.0, 0.9, 1.0});
    const double h = 1e-5;
    for (const double t : {0.1, 0.55, 0.9, 1.6, 1.9}) {
        const LC_CurveJet jet = jetAt(spline, t);
        const LC_CurveJet before = jetAt(spline, t - h);
        const LC_CurveJet after = jetAt(spline, t + h);
        CHECK(compareVector(jet.first, (after.point - before.point) / (2.0 * h), 1e-6));
        CHECK(compareVector(jet.second, (after.first - before.first) / (2.0 * h), 1e-5));
        CHECK(compareVector(jet.point, spline.getPointAt(t), 1e-9));
    }
}

TEST_CASE("RS_Spline::tryEvaluateJet reports failure instead of a zero vector", "[spline][jet]") {
    const RS_Spline spline = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    LC_CurveJet jet;
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    CHECK(t0 == 0.0);
    CHECK(t1 == 1.0);

    CHECK_FALSE(spline.tryEvaluateJet(-0.1, LC_CurveEvaluationSide::Interior, jet));
    CHECK_FALSE(jet.point.valid);
    CHECK_FALSE(spline.tryEvaluateJet(1.1, LC_CurveEvaluationSide::Interior, jet));
    CHECK_FALSE(spline.tryEvaluateJet(std::nan(""), LC_CurveEvaluationSide::Interior, jet));
    CHECK_FALSE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Left, jet));
    CHECK_FALSE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Right, jet));
    CHECK(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, jet));

    RS_Spline zeroWeight = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1}, {1.0, 0.0, 1.0, 1.0});
    CHECK_FALSE(zeroWeight.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));

    RS_Spline shortKnots = makeSpline(3, g_bezier, {0, 0, 0, 1, 1, 1});
    CHECK_FALSE(shortKnots.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
    CHECK_FALSE(shortKnots.getParameterDomain(t0, t1));
    CHECK(shortKnots.getBreakParameters().empty());

    RS_Spline infinite = makeSpline(3, {{0, 0}, {1, 3}, {INFINITY, -3}, {3, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    CHECK_FALSE(infinite.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
}

// ---------------------------------------------------------------------------
// Repaired legacy paths. These changed shipping behaviour: open splines now
// report their endpoints (they reported none), and the derivative-based helpers
// report values instead of NaN.
// ---------------------------------------------------------------------------
TEST_CASE("RS_Spline open endpoints are the curve ends; closed has none", "[spline][jet]") {
    const RS_Spline open = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    CHECK(compareVector(open.getStartpoint(), g_bezier.front(), 1e-12));
    CHECK(compareVector(open.getEndpoint(), g_bezier.back(), 1e-12));

    double dist = 0.0;
    CHECK(compareVector(open.getNearestEndpoint(RS_Vector{2.9, 0.2}, nullptr, &dist), g_bezier.back(), 1e-12));
    CHECK(dist == Approx(RS_Vector{2.9, 0.2}.distanceTo(g_bezier.back())));

    RS_SplineData closedData(3, true);
    closedData.controlPoints = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    closedData.weights = std::vector<double>(closedData.controlPoints.size(), 1.0);
    RS_Spline closed(nullptr, closedData);
    closed.changeType(RS_SplineData::SplineType::WrappedClosed);
    CHECK_FALSE(closed.getStartpoint().valid);
    CHECK_FALSE(closed.getEndpoint().valid);
    CHECK_FALSE(closed.getNearestEndpoint(RS_Vector{0, 0}, nullptr, &dist).valid);
}

TEST_CASE("RS_Spline endpoints include its corners, not its smooth joints", "[spline][jet][RS_Spline]") {
    // a polyline as a degree-1 spline: every vertex where it turns is a corner
    const RS_Spline polyline = makeSpline(1, {{0, 0}, {4, 0}, {4, 3}, {6, 3}}, {0, 0, 1, 2, 3, 3});
    double dist = 0.0;
    CHECK(compareVector(polyline.getNearestEndpoint(RS_Vector{3.8, 0.3}, nullptr, &dist), RS_Vector{4, 0}, 1e-12));
    CHECK(dist == Approx(RS_Vector{3.8, 0.3}.distanceTo(RS_Vector{4, 0})));
    CHECK(compareVector(polyline.getNearestEndpoint(RS_Vector{4.1, 2.8}), RS_Vector{4, 3}, 1e-12));
    CHECK(compareVector(polyline.getNearestEndpoint(RS_Vector{5.9, 3.2}), RS_Vector{6, 3}, 1e-12));
    // a vertex on a straight run is no corner
    const RS_Spline straight = makeSpline(1, {{0, 0}, {2, 0}, {5, 0}}, {0, 0, 1, 2, 2});
    CHECK(compareVector(straight.getNearestEndpoint(RS_Vector{2, 0.1}), RS_Vector{0, 0}, 1e-12));

    // two cubic pieces at a knot of multiplicity 3: a corner where the tangent turns
    const RS_Spline cornered =
        makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {4, 1}, {5, 1}, {6, 0}}, {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    CHECK(compareVector(cornered.getNearestEndpoint(RS_Vector{3.1, 0.2}), RS_Vector{3, 0}, 1e-12));
    // and none where the handles line up
    const RS_Spline smooth =
        makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}, {6, 0}}, {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    CHECK(compareVector(smooth.getNearestEndpoint(RS_Vector{3.0, 1.1}), RS_Vector{0, 0}, 1e-12));
}

TEST_CASE("RS_Spline::findDerivativeZeros finds two roots in one knot span", "[spline][jet]") {
    // y'(t) = 9 (6t^2 - 6t + 1): roots 1/2 -+ sqrt(3)/6. x'(t) = 3 has none.
    const RS_Spline spline = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    const std::vector<double> yZeros = spline.findDerivativeZeros(false);
    REQUIRE(yZeros.size() == 2);
    CHECK(yZeros[0] == Approx(0.5 - std::sqrt(3.0) / 6.0).margin(1e-10));
    CHECK(yZeros[1] == Approx(0.5 + std::sqrt(3.0) / 6.0).margin(1e-10));
    // A component without roots reports none, not a span midpoint.
    CHECK(spline.findDerivativeZeros(true).empty());
}

TEST_CASE("RS_Spline::calculateTightBorders bounds the curve, not its control polygon",
          "[spline][jet]") {
    RS_Spline spline = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    spline.calculateTightBorders();
    // y(t) = 9 t (1-t) (1-2t) peaks at +-sqrt(3)/2 inside the control hull [-3, 3].
    const double peak = std::sqrt(3.0) / 2.0;
    CHECK(spline.getMin().x == Approx(0.0).margin(1e-10));
    CHECK(spline.getMax().x == Approx(3.0).margin(1e-10));
    CHECK(spline.getMin().y == Approx(-peak).margin(1e-9));
    CHECK(spline.getMax().y == Approx(peak).margin(1e-9));
}

TEST_CASE("RS_Spline::calculateTightBorders finds an extreme at a closed spline's seam", "[spline][jet]") {
    // The seam is the highest point, y = 7/3, but y' there is a rounding error
    // either side of zero rather than zero, so no end interval brackets it.
    RS_SplineData data(3, true);
    data.type = RS_SplineData::SplineType::WrappedClosed;
    data.controlPoints = {{-4, 1}, {-4, 3}, {3, 1}, {4, -1}, {-5, -3}, {-2, 1}, {3, -3}, {-4, 1}, {-4, 3}, {3, 1}};
    data.weights.assign(data.controlPoints.size(), 1.0);
    for (int k = 0; k < 14; ++k) {
        data.knotslist.push_back(0.1 * k);
    }
    RS_Spline spline(nullptr, data);
    REQUIRE(spline.validate());
    spline.calculateTightBorders();
    CHECK(spline.getMax().y == Approx(7.0 / 3.0).margin(1e-9));
}

TEST_CASE("RS_Spline evaluates uniformly tiny weights as the same curve", "[spline][jet]") {
    // Scaling every weight leaves a rational curve unchanged; a denominator below
    // RS_TOLERANCE used to be skipped, shrinking the curve onto the origin.
    RS_SplineData data(3, false);
    data.controlPoints = g_bezier;
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights.assign(4, 1e-11);
    const RS_Spline spline(nullptr, data);
    LC_CurveJet jet;
    REQUIRE(spline.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
    CHECK(jet.point.distanceTo(RS_Vector{1.5, 0.0}) < 1e-12);
    CHECK(spline.getEndpoint().distanceTo(RS_Vector{3.0, 0.0}) < 1e-12);
}

TEST_CASE("RS_Spline::getPointAt reports a failure as an invalid point", "[spline][jet]") {
    const RS_Spline spline = makeSpline(3, g_bezier, {0, 0, 0, 0, 1, 1, 1, 1});
    CHECK(compareVector(spline.getPointAt(0.25), bezierPoint(0.25), 1e-12));
    CHECK_FALSE(spline.getPointAt(2.0).valid);
}

TEST_CASE("RS_Spline::revertDirection keeps a valid curve, traversed backwards", "[spline][jet][RS_Spline]") {
    // It used to reverse the knot vector and only shift it, leaving it
    // decreasing: the reversed spline failed validation and was no longer drawn.
    RS_Spline forward = makeSpline(3, {{0, 0}, {1, 2}, {3, 3}, {4, 1}, {6, 2}, {7, 0}},
                                   {0, 0, 0, 0, 0.3, 1.2, 2, 2, 2, 2}, {1.0, 0.7, 1.4, 1.0, 0.9, 1.0});
    RS_Spline reversed = makeSpline(3, {{0, 0}, {1, 2}, {3, 3}, {4, 1}, {6, 2}, {7, 0}},
                                    {0, 0, 0, 0, 0.3, 1.2, 2, 2, 2, 2}, {1.0, 0.7, 1.4, 1.0, 0.9, 1.0});
    reversed.revertDirection();
    REQUIRE(reversed.validate());
    CHECK(reversed.count() > 0); // drawn
    CHECK(compareVector(reversed.getStartpoint(), forward.getEndpoint(), 1e-12));
    CHECK(compareVector(reversed.getEndpoint(), forward.getStartpoint(), 1e-12));
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(forward.getParameterDomain(t0, t1));
    for (const double t : {0.1, 0.55, 1.2, 1.6}) {
        const LC_CurveJet a = jetAt(forward, t);
        const LC_CurveJet b = jetAt(reversed, t0 + t1 - t, LC_CurveEvaluationSide::Left);
        CHECK(compareVector(a.point, b.point, 1e-12));
        CHECK(compareVector(a.first, -b.first, 1e-10));
        CHECK(compareVector(a.second, b.second, 1e-9));
    }

    // a closed spline stays closed and wrapped
    RS_Spline closed(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50},
                               RS_Vector{-15, 25}}) {
        closed.addControlPoint(p);
    }
    closed.setClosed(true);
    REQUIRE(closed.validate());
    REQUIRE(closed.getParameterDomain(t0, t1));
    std::vector<RS_Vector> onCurve;
    for (int i = 0; i < 8; ++i) {
        onCurve.push_back(closed.getPointAt(t0 + (t1 - t0) * (i + 0.5) / 8.0));
        REQUIRE(onCurve.back().valid);
    }
    closed.revertDirection();
    REQUIRE(closed.validate());
    CHECK(closed.isClosed());
    CHECK(closed.hasWrappedControlPoints());
    // still the same shape: every former curve point lies on the reversed curve
    REQUIRE(closed.getParameterDomain(t0, t1));
    for (const RS_Vector& p : onCurve) {
        double nearest = RS_MAXDOUBLE;
        for (int i = 0; i <= 4000; ++i) {
            nearest = std::min(nearest, closed.getPointAt(t0 + (t1 - t0) * i / 4000.0).distanceTo(p));
        }
        CHECK(nearest < 0.05);
    }
}

TEST_CASE("RS_Spline snaps to middle points and distances along it", "[spline][jet][RS_Spline]") {
    // Offsets of spline sources are RS_Splines; like the LC_SplinePoints they
    // replace in Draw > Parallel, they must offer middle and distance snaps.
    const RS_Spline line = makeSpline(1, {{0.0, 0.0}, {10.0, 0.0}}, {0, 0, 1, 1});
    double dist = 0.0;
    CHECK(compareVector(line.getNearestMiddle(RS_Vector{4.0, 1.0}, &dist, 1), RS_Vector{5.0, 0.0}, 1e-9));
    CHECK(dist == Approx(std::hypot(1.0, 1.0)));
    CHECK(compareVector(line.getNearestMiddle(RS_Vector{1.0, 0.0}, &dist, 3), RS_Vector{2.5, 0.0}, 1e-9));
    CHECK(compareVector(line.getNearestDist(2.0, RS_Vector{1.0, 0.0}, &dist), RS_Vector{2.0, 0.0}, 1e-9));
    CHECK(compareVector(line.getNearestDist(2.0, RS_Vector{9.0, 0.0}, &dist), RS_Vector{8.0, 0.0}, 1e-9));
    CHECK_FALSE(line.getNearestDist(11.0, RS_Vector{1.0, 0.0}, &dist).valid);

    // a rational arc is not parameterized by arc length: its middle is the true 45 degree point
    const double w = std::sqrt(0.5);
    const RS_Spline arc = makeSpline(2, {{10.0, 0.0}, {10.0, 10.0}, {0.0, 10.0}}, {0, 0, 0, 1, 1, 1}, {1.0, w, 1.0});
    CHECK(compareVector(arc.getNearestMiddle(RS_Vector{8.0, 8.0}, &dist, 1), RS_Vector{10.0 * w, 10.0 * w}, 1e-6));
    const double quarter = M_PI * 10.0 / 2.0;
    const RS_Vector third = arc.getNearestDist(quarter / 3.0, RS_Vector{10.0, 0.0}, &dist);
    CHECK(compareVector(third, RS_Vector{10.0 * std::cos(M_PI / 6.0), 10.0 * std::sin(M_PI / 6.0)}, 1e-6));

    RS_Spline closed(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50}}) {
        closed.addControlPoint(p);
    }
    closed.setClosed(true);
    CHECK_FALSE(closed.getNearestMiddle(RS_Vector{0, 0}, &dist, 1).valid);
    CHECK_FALSE(closed.getNearestDist(1.0, RS_Vector{0, 0}, &dist).valid);
}

TEST_CASE("RS_Spline::tryStroke bounds each chord by the second derivative", "[spline][jet][RS_Spline]") {
    // degree 1: no second derivative, so the vertices are the control points
    RS_SplineData polygon(1, false);
    polygon.controlPoints = {{0, 0}, {3, 1}, {5, -2}, {9, 4}};
    polygon.knotslist = {0, 0, 1, 2, 3, 3};
    polygon.weights.assign(4, 1.0);
    std::vector<std::vector<RS_Vector>> components;
    REQUIRE(RS_Spline(nullptr, polygon).tryStroke(1e-3, 100, components));
    REQUIRE(components.size() == 1);
    const auto& vertices = components.front();
    REQUIRE(vertices.size() == 4);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(vertices[i].distanceTo(polygon.controlPoints[i]) < 1e-12);
    }

    // a parabola arc, C(t) = (2t, 4t^2) on [0, 1], that is y = x^2: |C''| = 8
    // everywhere, so a chord of parameter length h strays at most h^2 / 8 * 8 = h^2;
    // its vertices lie on the curve
    RS_SplineData parabola(2, false);
    parabola.controlPoints = {{0, 0}, {1, 0}, {2, 4}};
    parabola.knotslist = {0, 0, 0, 1, 1, 1};
    parabola.weights.assign(3, 1.0);
    const RS_Spline arc(nullptr, parabola);
    const double tolerance = 1e-3;
    REQUIRE(arc.tryStroke(tolerance, 1000, components));
    REQUIRE(components.size() == 1);
    CHECK(components.front().size() > 2);
    const auto& arcVertices = components.front();
    for (size_t i = 1; i < arcVertices.size(); ++i) {
        CHECK(std::abs(arcVertices[i].y - arcVertices[i].x * arcVertices[i].x) < 1e-12);
        const double h = (arcVertices[i].x - arcVertices[i - 1].x) / 2.0; // in parameter
        CHECK(h * h <= tolerance);
    }

    // past the vertex limit, or with no usable tolerance: nothing
    CHECK_FALSE(arc.tryStroke(tolerance, 3, components));
    CHECK(components.empty());
    CHECK_FALSE(arc.tryStroke(0.0, 1000, components));
    CHECK_FALSE(arc.tryStroke(std::nan(""), 1000, components));
}

TEST_CASE("RS_Spline::tryStroke starts a span after a break at its own point", "[spline][jet][RS_Spline]") {
    // a knot of multiplicity degree + 1 in the middle: two unconnected lines
    RS_SplineData broken(1, false);
    broken.controlPoints = {{0, 0}, {4, 0}, {4, 3}, {8, 3}};
    broken.knotslist = {0, 0, 1, 1, 2, 2};
    broken.weights.assign(4, 1.0);
    const RS_Spline spline(nullptr, broken);
    REQUIRE(spline.validate());
    std::vector<std::vector<RS_Vector>> components;
    REQUIRE(spline.tryStroke(1e-3, 100, components));
    REQUIRE(components.size() == 2);
    REQUIRE(components[0].size() == 2);
    REQUIRE(components[1].size() == 2);
    CHECK(components[0].back().distanceTo(RS_Vector{4, 0}) < 1e-12);
    CHECK(components[1].front().distanceTo(RS_Vector{4, 3}) < 1e-12);
}

TEST_CASE("RS_Spline stroke preserves sub-tolerance knot breaks", "[spline][jet][stroke-small-gap][RS_Spline]") {
    // A full-multiplicity interior knot joins two independently defined spans.
    // Even a gap smaller than RS_TOLERANCE must not become a drawn chord.
    for (const double gap : {5.0e-11, -5.0e-11}) {
        RS_SplineData data(1, false);
        data.controlPoints = {{0, 0}, {1, 0}, {1, gap}, {2, gap}};
        data.knotslist = {0, 0, 1, 1, 2, 2};
        data.weights = {1, 1, 1, 1};
        RS_Spline spline(nullptr, data);
        REQUIRE(spline.validate());
        REQUIRE(spline.count() > 0);
        for (const RS_Entity *segment : spline) {
            REQUIRE(segment != nullptr);
            const double startY = segment->getStartpoint().y;
            const double endY = segment->getEndpoint().y;
            CHECK(((startY == 0.0 && endY == 0.0) ||
                   (startY == gap && endY == gap)));
        }
        std::vector<std::vector<RS_Vector>> components;
        REQUIRE(spline.tryStroke(1e-4, 100, components));
        REQUIRE(components.size() == 2);
        CHECK(components[0].back().y == 0.0);
        CHECK(components[1].front().y == gap);
        CHECK_FALSE(spline.tryStroke(1e-4, 3, components));
        CHECK(components.empty());

        // Full multiplicity can also describe a continuous join, including
        // when the adjacent endpoints are exactly equal.
        data.controlPoints[2] = data.controlPoints[1];
        RS_Spline continuous(nullptr, data);
        REQUIRE(continuous.tryStroke(1e-4, 100, components));
        REQUIRE(components.size() == 1);
    }
}

TEST_CASE("RS_Spline stroke distinguishes full-multiplicity rational joins", "[spline][jet][stroke-small-gap][RS_Spline]") {
    RS_SplineData data(2, false);
    data.controlPoints = {{-1, 0}, {-0.5, 0}, {0, 0},
                          {0, 5.0e-11}, {0.5, 5.0e-11}, {1, 5.0e-11}};
    data.knotslist = {0, 0, 0, 1, 1, 1, 2, 2, 2};
    data.weights = {1, 1, 1, 2, 2, 2};
    std::vector<std::vector<RS_Vector>> components;
    RS_Spline broken(nullptr, data);
    REQUIRE(broken.validate());
    REQUIRE(broken.tryStroke(1e-3, 1000, components));
    REQUIRE(components.size() == 2);
    CHECK(components[0].back().y == 0.0);
    CHECK(components[1].front().y == 5.0e-11);

    data.controlPoints[3] = data.controlPoints[2];
    RS_Spline continuous(nullptr, data);
    REQUIRE(continuous.tryStroke(1e-3, 1000, components));
    CHECK(components.size() == 1);
}

TEST_CASE("RS_Spline stroke finds a later break", "[spline][jet][stroke-small-gap][RS_Spline]") {
    RS_SplineData data(2, false);
    data.controlPoints = {{-2, 0}, {-1, 0}, {0, 0}, {1, 0},
                          {1, 5.0e-11}, {2, 5.0e-11}, {3, 5.0e-11}};
    data.knotslist = {0, 0, 0, 1, 2, 2, 2, 3, 3, 3};
    data.weights = {1, 1, 1, 1, 2, 2, 2};
    RS_Spline spline(nullptr, data);
    REQUIRE(spline.validate());
    std::vector<std::vector<RS_Vector>> components;
    REQUIRE(spline.tryStroke(1e-3, 1000, components));
    REQUIRE(components.size() == 2);
    CHECK(components[0].back().x == 1.0);
    CHECK(components[0].back().y == 0.0);
    CHECK(components[1].front().x == 1.0);
    CHECK(components[1].front().y == 5.0e-11);
}

TEST_CASE("RS_Spline display and hit testing preserve discontinuities",
          "[spline][display-break][RS_Spline]") {
    RS_SplineData broken(1, false);
    broken.controlPoints = {{0, 0}, {4, 0}, {4, 3}, {8, 3}};
    broken.knotslist = {0, 0, 1, 1, 2, 2};
    broken.weights.assign(4, 1.0);
    RS_Spline discontinuous(nullptr, broken);
    REQUIRE(discontinuous.validate());

    CHECK(discontinuous.count() == 32);
    for (unsigned i = 0; i < discontinuous.count(); ++i) {
        const RS_Entity* segment = discontinuous.entityAt(static_cast<int>(i));
        REQUIRE(segment != nullptr);
        const double startY = segment->getStartpoint().y;
        const double endY = segment->getEndpoint().y;
        CHECK(((std::abs(startY) < 1e-12 && std::abs(endY) < 1e-12) ||
               (std::abs(startY - 3.0) < 1e-12 && std::abs(endY - 3.0) < 1e-12)));
    }

    double distance = 0.0;
    const RS_Vector gapPoint = discontinuous.getNearestPointOnEntity({4, 1.5}, true, &distance);
    CHECK(gapPoint.valid);
    CHECK(distance == Approx(1.5).margin(1e-12));

    RS_SplineData continuous(1, false);
    continuous.controlPoints = {{0, 0}, {4, 0}, {4, 0}, {8, 0}};
    continuous.knotslist = {0, 0, 1, 1, 2, 2};
    continuous.weights.assign(4, 1.0);
    RS_Spline repeated(nullptr, continuous);
    REQUIRE(repeated.validate());
    CHECK(repeated.count() == 32);
    for (unsigned i = 0; i < repeated.count(); ++i) {
        const RS_Entity* segment = repeated.entityAt(static_cast<int>(i));
        REQUIRE(segment != nullptr);
        CHECK(std::abs(segment->getStartpoint().y) < 1e-12);
        CHECK(std::abs(segment->getEndpoint().y) < 1e-12);
    }

    const std::unique_ptr<RS_Spline> closed = makeCubic(true);
    REQUIRE(closed->validate());
    REQUIRE(closed->count() > 0);
    CHECK(closed->entityAt(0)->getStartpoint().distanceTo(
              closed->entityAt(static_cast<int>(closed->count() - 1))->getEndpoint()) < 1e-8);
}

namespace {
    RS_SplineData disconnectedLineComponents(const std::size_t componentCount) {
        RS_SplineData data(1, false);
        data.controlPoints.reserve(2 * componentCount);
        data.weights.assign(2 * componentCount, 1.0);
        data.knotslist.reserve(2 * componentCount + 2);
        for (std::size_t i = 0; i < componentCount; ++i) {
            const double x = 4.0 * static_cast<double>(i);
            const double y = 3.0 * static_cast<double>(i);
            data.controlPoints.emplace_back(x, y);
            data.controlPoints.emplace_back(x + 1.0, y);
            data.knotslist.push_back(static_cast<double>(i));
            data.knotslist.push_back(static_cast<double>(i));
        }
        data.knotslist.push_back(static_cast<double>(componentCount));
        data.knotslist.push_back(static_cast<double>(componentCount));
        return data;
    }
}

TEST_CASE("RS_Spline display component budget is bounded",
          "[spline][display-break][RS_Spline]") {
    RS_Spline atLimit(nullptr, disconnectedLineComponents(4096));
    REQUIRE(atLimit.validate());
    CHECK(atLimit.count() == 4096);
    const auto atLimitBound = RS_Spline::displayEntityUpperBound(atLimit.getData());
    REQUIRE(atLimitBound.has_value());
    CHECK(*atLimitBound >= atLimit.count());

    RS_Spline overLimit(nullptr, disconnectedLineComponents(4097));
    REQUIRE(overLimit.validate());
    CHECK(overLimit.count() == 0);
    const auto overLimitBound = RS_Spline::displayEntityUpperBound(overLimit.getData());
    REQUIRE(overLimitBound.has_value());
    CHECK(*overLimitBound >= overLimit.count());
    CHECK_FALSE(overLimit.getNearestPointOnEntity({4, 1.5}, true).valid);
}

namespace {
    // A Standard spline with a repeated inner knot where the periodic knot vector made from its knots
    // ends: closing it gives two equal last knots, which validate() rejects.
    RS_SplineData repeatedKnotSpline() {
        RS_SplineData data(3, false);
        data.type = RS_SplineData::SplineType::Standard;
        data.controlPoints = {{0., 0.}, {10., 20.}, {20., -20.}, {30., 0.}, {40., 15.}, {50., -5.}};
        data.weights.assign(data.controlPoints.size(), 1.);
        data.knotslist = {0., 1., 2., 3., 4., 5., 5., 6., 7., 8.};
        return data;
    }
}

TEST_CASE("RS_Spline stays drawn when a type change would make it invalid", "[RS_Spline]")
{
    const RS_SplineData data = repeatedKnotSpline();

    SECTION("setClosed")
    {
        RS_Spline spline(nullptr, data);
        REQUIRE(spline.validate());
        REQUIRE(spline.count() > 0);
        spline.setClosed(true);
        CHECK(spline.validate());
        CHECK(spline.count() > 0);
        CHECK_FALSE(spline.isClosed());
        CHECK(spline.getData().knotslist == data.knotslist);
        CHECK(spline.getData().controlPoints.size() == data.controlPoints.size());
    }

    SECTION("changeType")
    {
        RS_Spline spline(nullptr, data);
        spline.changeType(RS_SplineData::SplineType::WrappedClosed);
        spline.update();
        CHECK(spline.getData().type == RS_SplineData::SplineType::Standard);
        CHECK(spline.validate());
        CHECK(spline.count() > 0);
    }
}

TEST_CASE("RS_Spline keeps its type when the data cannot be converted", "[RS_Spline]")
{
    // no knot vector, which LC_SplineHelper refuses to convert: setting WrappedClosed anyway gave
    // control points that are not wrapped
    RS_SplineData data = repeatedKnotSpline();
    data.knotslist.clear();
    RS_Spline spline(nullptr, data);
    spline.changeType(RS_SplineData::SplineType::WrappedClosed);
    CHECK(spline.getData().type == RS_SplineData::SplineType::Standard);
    CHECK_FALSE(spline.isClosed());
    CHECK(spline.getData().controlPoints.size() == data.controlPoints.size());
}

TEST_CASE("RS_Vector mirror degenerate sentinels are isolated per thread",
          "[RS_Spline][mirror]") {
    std::mutex callMutex;
    std::mutex stateMutex;
    std::condition_variable stateChanged;
    const RS_Vector* results[2] = {nullptr, nullptr};
    int ready = 0;
    bool release = false;

    const auto mirrorDegenerateAxis = [&](const size_t index) {
        RS_Vector point{3.0, 4.0};
        {
            // Serialize the calls so the pre-fix shared static is not raced;
            // the returned objects remain alive while the main thread checks
            // whether each thread received its own sentinel.
            std::lock_guard<std::mutex> callLock(callMutex);
            results[index] = &point.mirror({0.0, 0.0}, {0.0, 0.0});
        }
        std::unique_lock<std::mutex> stateLock(stateMutex);
        ++ready;
        stateChanged.notify_all();
        stateChanged.wait(stateLock, [&] { return release; });
    };

    std::thread first(mirrorDegenerateAxis, 0);
    std::thread second(mirrorDegenerateAxis, 1);
    {
        std::unique_lock<std::mutex> stateLock(stateMutex);
        stateChanged.wait(stateLock, [&] { return ready == 2; });
        CHECK(results[0] != nullptr);
        CHECK(results[1] != nullptr);
        CHECK(results[0] != results[1]);
        if (results[0] != nullptr) CHECK_FALSE(results[0]->valid);
        if (results[1] != nullptr) CHECK_FALSE(results[1]->valid);
        release = true;
        stateChanged.notify_all();
    }
    first.join();
    second.join();
}

TEST_CASE("Wrapped spline construction preserves mismatched weight data without wrapping",
          "[RS_Spline][wrapped][malformed-weights]") {
    const RS_SplineData wrapped = makeCanonicalWrappedData();
    RS_SplineData unwrapped = wrapped;
    unwrapped.controlPoints.resize(unwrapped.controlPoints.size() - unwrapped.degree);
    unwrapped.weights.resize(unwrapped.weights.size() - unwrapped.degree);
    unwrapped.knotslist.resize(unwrapped.controlPoints.size() + unwrapped.degree + 1);

    for (const RS_SplineData& base : {wrapped, unwrapped}) {
        for (int variant = 0; variant != 3; ++variant) {
            RS_SplineData malformed = base;
            if (variant == 0) malformed.weights.clear();
            if (variant == 1) malformed.weights.pop_back();
            if (variant == 2) malformed.weights.push_back(1.0);

            RS_Spline spline(nullptr, malformed);
            CHECK(sameSplineDataBits(spline.getData(), malformed));
            CHECK_FALSE(spline.validate());
            CHECK_FALSE(spline.hasWrappedControlPoints());
            CHECK(spline.getUnwrappedWeights().empty());
            CHECK(spline.getWeights().empty());
            CHECK(spline.count() == 0);
            spline.addWrapping();
            CHECK(sameSplineDataBits(spline.getData(), malformed));
            spline.removeWrapping();
            CHECK(sameSplineDataBits(spline.getData(), malformed));
            spline.updateControlAndWeightWrapping();
            CHECK(sameSplineDataBits(spline.getData(), malformed));
            RS_SplineData direct = malformed;
            LC_SplineHelper::addWrapping(direct);
            CHECK(sameSplineDataBits(direct, malformed));
        }
    }

    RS_Spline alreadyWrapped(nullptr, wrapped);
    REQUIRE(alreadyWrapped.validate());
    CHECK(sameSplineDataBits(alreadyWrapped.getData(), wrapped));
    RS_Spline newlyWrapped(nullptr, unwrapped);
    REQUIRE(newlyWrapped.validate());
    CHECK(newlyWrapped.hasWrappedControlPoints());
    CHECK(newlyWrapped.getUnwrappedWeights() == unwrapped.weights);

    RS_SplineData extreme = unwrapped;
    extreme.degree = std::numeric_limits<decltype(extreme.degree)>::max();
    const RS_SplineData before = extreme;
    LC_SplineHelper::addWrapping(extreme);
    CHECK(sameSplineDataBits(extreme, before));
    RS_Spline extremeSpline(nullptr, extreme);
    CHECK(sameSplineDataBits(extremeSpline.getData(), before));
    CHECK_FALSE(extremeSpline.validate());
}


TEST_CASE("Spline XY scaling transports fit tolerance without rebinding stale intent",
          "[RS_Spline][fitpoints][scale-tolerance]") {
    using Exact = boost::multiprecision::cpp_rational;
    const auto makeData = [] {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
        data.fitTolerance = .1;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1, 0};
        data.fitEndTangent = {1, 0};
        return data;
    };
    const auto checkOutward = [](double value, double factor, double result) {
        const Exact exact = Exact(value) * Exact(factor);
        REQUIRE(std::isfinite(result));
        REQUIRE(result > 0.0);
        CHECK(Exact(result) >= exact);
        CHECK(Exact(std::nextafter(result, 0.0)) < exact);
    };
    for (const bool stale : {false, true}) {
        for (const double xFactor : {10.0, -10.0}) {
            INFO("stale=" << stale << ", x factor=" << xFactor);
            RS_Spline spline(nullptr, makeData());
            REQUIRE(spline.validate());
            REQUIRE(spline.hasCurrentFitDefinition());
            REQUIRE(spline.fitTangentsMatchCurve());
            if (stale) {
                spline.getData().fitPoints[1].y = .06;
                REQUIRE_FALSE(spline.hasCurrentFitDefinition());
            }
            const auto before = spline.getData();
            REQUIRE(spline.tryScale({0, 0}, {xFactor, 10}));
            const auto& actual = spline.getData();
            CHECK(spline.hasCurrentFitDefinition() == !stale);
            checkOutward(before.fitTolerance, 10.0, actual.fitTolerance);
            CHECK(actual.controlPoints[1].x == 2 * xFactor);
            CHECK(actual.fitPoints[1].x == xFactor);
            CHECK(actual.fitPoints[1].y == before.fitPoints[1].y * 10.0);
            CHECK(actual.fitStartTangent.x == xFactor);
            CHECK(actual.fitEndTangent.x == xFactor);
            CHECK(spline.fitTangentsMatchCurve());
        }
    }
    SECTION("representable tiny scale") {
        RS_Spline spline(nullptr, makeData());
        spline.scale({0, 0}, {1e-100, 1e-100});
        CHECK(spline.hasCurrentFitDefinition());
        checkOutward(.1, 1e-100, spline.getData().fitTolerance);
        CHECK(spline.getData().controlPoints[1].x == 2e-100);
    }
    SECTION("unrepresentable tolerance refuses without publication") {
        for (const bool overflow : {false, true}) {
            auto data = makeData();
            data.fitTolerance = overflow ? std::numeric_limits<double>::max()
                                         : std::numeric_limits<double>::denorm_min();
            RS_Spline spline(nullptr, data);
            REQUIRE(spline.hasCurrentFitDefinition());
            const auto before = spline.getData();
            const auto low = spline.getMin(), high = spline.getMax();
            const auto count = spline.count();
            std::vector<const RS_Entity*> children(spline.begin(), spline.end());
            const double factor = overflow ? 2.0 : .25;
            CHECK_FALSE(spline.tryScale({0, 0}, {factor, factor}));
            spline.scale({0, 0}, {factor, factor});
            CHECK(sameSplineDataBits(spline.getData(), before));
            CHECK(spline.hasCurrentFitDefinition());
            CHECK(samePointBits(spline.getMin(), low));
            CHECK(samePointBits(spline.getMax(), high));
            CHECK(spline.count() == count);
            CHECK(std::vector<const RS_Entity*>(spline.begin(), spline.end()) == children);
        }
    }
    SECTION("inert or invalid tolerances retain legacy behavior") {
        for (const int kind : {0, 1, 2, 3, 4}) {
            auto data = makeData();
            if (kind == 0) { data.fitPoints.clear(); data.fitTangentsConstrained = false; }
            if (kind == 1) data.fitTolerance = 0.0;
            if (kind == 2) data.fitTolerance = -1.0;
            if (kind == 3) data.fitTolerance = std::numeric_limits<double>::quiet_NaN();
            if (kind == 4) data.fitTolerance = std::numeric_limits<double>::infinity();
            RS_Spline spline(nullptr, data);
            const auto before = spline.getData();
            spline.scale({0, 0}, {2, 2});
            CHECK(sameDoubleBits(spline.getData().fitTolerance, before.fitTolerance));
            CHECK(spline.getData().controlPoints[1].x == 4.0);
        }
    }
    SECTION("inverse scale cannot revive stale binding") {
        RS_Spline spline(nullptr, makeData());
        REQUIRE(spline.hasCurrentFitDefinition());
        const auto original = spline.getData();
        auto& stale = spline.getData();
        for (auto& p : stale.controlPoints) p.scale(.5);
        for (auto& p : stale.fitPoints) p.scale(.5);
        stale.fitStartTangent.scale(.5);
        stale.fitEndTangent.scale(.5);
        stale.fitTolerance *= .5;
        REQUIRE_FALSE(spline.hasCurrentFitDefinition());
        spline.scale({0, 0}, {2, 2});
        CHECK(sameSplineDataBits(spline.getData(), original));
        CHECK_FALSE(spline.hasCurrentFitDefinition());
    }
    SECTION("nonuniform scale uses its largest absolute XY factor") {
        for (const RS_Vector factor : {RS_Vector{2, 0.5}, RS_Vector{0.5, 10},
                                       RS_Vector{-0.5, -10}, RS_Vector{0, 2},
                                       RS_Vector{2, 0}, RS_Vector{0.5, 0}}) {
            INFO("factor=" << factor.x << ", " << factor.y);
            for (const bool stale : {false, true}) {
                RS_Spline spline(nullptr, makeData());
                if (stale) {
                    spline.getData().fitPoints[1].y = .06;
                    REQUIRE_FALSE(spline.hasCurrentFitDefinition());
                }
                const auto before = spline.getData();
                REQUIRE(spline.tryScale({0, 0}, factor));
                const auto& actual = spline.getData();
                CHECK(spline.hasCurrentFitDefinition() == !stale);
                checkOutward(before.fitTolerance,
                             std::max(std::abs(factor.x), std::abs(factor.y)),
                             actual.fitTolerance);
                CHECK(actual.controlPoints[1].x == 2 * factor.x);
                CHECK(actual.fitPoints[1].y == before.fitPoints[1].y * factor.y);
                CHECK(actual.fitStartTangent.x == factor.x);
                if (factor.x != 0 && factor.y != 0)
                    CHECK(spline.fitTangentsMatchCurve());
            }
        }
    }
    SECTION("nonuniform unrepresentable tolerance refuses without publication") {
        for (const bool overflow : {false, true}) {
            auto data = makeData();
            data.fitTolerance = overflow ? std::numeric_limits<double>::max() / 3.0
                                         : std::numeric_limits<double>::denorm_min();
            RS_Spline spline(nullptr, data);
            const auto before = spline.getData();
            const auto low = spline.getMin(), high = spline.getMax();
            const auto count = spline.count();
            std::vector<const RS_Entity*> children(spline.begin(), spline.end());
            const RS_Vector factor = overflow ? RS_Vector{2, 4} : RS_Vector{.25, .125};
            CHECK_FALSE(spline.tryScale({0, 0}, factor));
            CHECK(sameSplineDataBits(spline.getData(), before));
            CHECK(spline.hasCurrentFitDefinition());
            CHECK(samePointBits(spline.getMin(), low));
            CHECK(samePointBits(spline.getMax(), high));
            CHECK(spline.count() == count);
            CHECK(std::vector<const RS_Entity*>(spline.begin(), spline.end()) == children);
        }
    }
    SECTION("zero scale retains existing tolerance") {
        RS_Spline spline(nullptr, makeData());
        const auto tolerance = spline.getData().fitTolerance;
        spline.scale({0, 0}, {0, 0});
        CHECK(sameDoubleBits(spline.getData().fitTolerance, tolerance));
        CHECK(spline.getData().controlPoints[1].x == 0.0);
    }
    SECTION("identity preserves exact metadata") {
        RS_Spline spline(nullptr, makeData());
        const auto before = spline.getData();
        spline.scale({0, 0}, {1, 1});
        CHECK(sameSplineDataBits(spline.getData(), before));
        CHECK(spline.hasCurrentFitDefinition());
    }
}

TEST_CASE("Spline transforms cannot revive a stale fit binding",
          "[RS_Spline][fitpoints][transform-freshness]") {
    const auto makeOpenData = [] {
        RS_SplineData data{2, false};
        data.controlPoints = {{0, 1}, {2, 3}, {4, 5}};
        data.weights = {1, 2, 1};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.fitPoints = {{1, 1}, {3, 3}};
        data.fitTolerance = 0.125;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1, 2};
        data.fitEndTangent = {3, 4};
        data.savedOpenKnots = {0, 0, 0, 1, 1, 1};
        return data;
    };
    const auto exercise = [](const RS_SplineData& data, const auto& inverse,
                             const auto& transform, bool transportsTolerance = false) {
        for (const bool stale : {false, true}) {
            INFO("stale=" << stale);
            RS_Spline spline(nullptr, data);
            REQUIRE(spline.validate());
            REQUIRE(spline.hasCurrentFitDefinition());
            const RS_SplineData original = spline.getData();
            if (stale) {
                inverse(spline.getData());
                REQUIRE_FALSE(spline.hasCurrentFitDefinition());
            }
            transform(spline);
            if (stale) {
                RS_SplineData expected = original;
                if (transportsTolerance) {
                    CHECK(spline.getData().fitTolerance > original.fitTolerance);
                    expected.fitTolerance = spline.getData().fitTolerance;
                }
                CHECK(sameSplineDataBits(spline.getData(), expected));
                CHECK_FALSE(spline.hasCurrentFitDefinition());
            } else {
                CHECK(spline.hasCurrentFitDefinition());
            }
        }
    };
    const auto points = [](RS_SplineData& data, const auto& operation) {
        for (auto& point : data.controlPoints) operation(point);
        for (auto& point : data.fitPoints) operation(point);
    };
    const auto vectors = [&](RS_SplineData& data, const auto& operation) {
        points(data, operation);
        operation(data.fitStartTangent);
        operation(data.fitEndTangent);
    };
    const RS_SplineData open = makeOpenData();
    SECTION("move") {
        exercise(open, [&](RS_SplineData& data) {
            points(data, [](RS_Vector& point) { point -= RS_Vector{8, 4}; });
        }, [](RS_Spline& spline) { spline.move({8, 4}); });
    }
    SECTION("vector rotation") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { point.rotate(RS_Vector{0, -1}); });
        }, [](RS_Spline& spline) { spline.rotate({0, 0}, RS_Vector{0, 1}); });
    }
    SECTION("shear") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { point.shear(-0.5); });
        }, [](RS_Spline& spline) { spline.shear(0.5); }, true);
    }
    SECTION("mirror") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { std::swap(point.x, point.y); });
        }, [](RS_Spline& spline) { spline.mirror({0, 0}, {1, 1}); });
    }
    const auto reverseData = [](RS_SplineData& data) {
        const auto reverseKnots = [](std::vector<double>& knots) {
            if (knots.empty()) return;
            const double sum = knots.front() + knots.back();
            std::reverse(knots.begin(), knots.end());
            for (double& knot : knots) knot = sum - knot;
        };
        std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        std::reverse(data.weights.begin(), data.weights.end());
        std::reverse(data.fitPoints.begin(), data.fitPoints.end());
        std::swap(data.fitStartTangent, data.fitEndTangent);
        data.fitStartTangent *= -1.0;
        data.fitEndTangent *= -1.0;
        reverseKnots(data.knotslist);
        reverseKnots(data.savedOpenKnots);
    };
    SECTION("reverse open") {
        exercise(open, reverseData, [](RS_Spline& spline) { spline.revertDirection(); });
    }
    SECTION("reverse wrapped") {
        RS_SplineData wrapped = makeCanonicalWrappedData();
        wrapped.fitPoints = {{1, 1}, {2, 3}, {4, 5}};
        wrapped.fitTangentsConstrained = true;
        wrapped.fitStartTangent = {1, 2};
        wrapped.fitEndTangent = {3, 4};
        wrapped.savedOpenKnots = {0, 0, 0, 1, 1, 1};
        exercise(wrapped, reverseData, [](RS_Spline& spline) { spline.revertDirection(); });
    }
}

TEST_CASE("RS_Spline tangent verification detects a stale display after direct net mutation",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{3, false};
  data.controlPoints = {{0,0}, {1,0}, {2,0}, {3,0}, {4,0}, {5,0}};
  data.knotslist = {0,0,0,0, 1.0/3.0,2.0/3.0, 1,1,1,1};
  data.weights = {1,1,1,1,1,1};
  data.fitPoints = {{0,0}, {2.5,0}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  REQUIRE(spline.fitTangentsMatchCurve());
  REQUIRE(spline.count() > 0);
  const auto* firstChild = spline.entityAt(0);
  spline.getData().controlPoints[2].y = 10;
  LC_CurveJet jet;
  REQUIRE(spline.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
  REQUIRE(jet.point.y > 1.0);
  CHECK(spline.entityAt(0) == firstChild);
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent verification ignores an injected display line",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {5,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = {{0,0}, {2.5,10}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  REQUIRE_FALSE(spline.fitTangentsMatchCurve());
  spline.addEntity(new RS_Line(&spline, {2,10}, {3,10}));
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline validates a current fit with a stale display",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {5,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = {{0,0}, {2.5,0}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.fitTangentsMatchCurve());
  REQUIRE(spline.count() > 0);
  const auto* child = spline.entityAt(0);
  for (auto& point : spline.getData().controlPoints) point.y = 2;
  for (auto& point : spline.getData().fitPoints) point.y = 2;
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.entityAt(0) == child);
}

TEST_CASE("RS_Spline fit verification uses the curve rather than display snap semantics",
          "[RS_Spline][fitpoints][tangents][stale-display][segment-semantics]") {
  const auto makeData = [](double length, double tolerance) {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {length,0}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{0,0}, {length,0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = tolerance;
    data.fitStartTangent = {1,0};
    data.fitEndTangent = {1,0};
    return data;
  };
  SECTION("projection beyond the endpoint cannot establish a curve match") {
    RS_Spline spline{nullptr, makeData(5.0, 1e-14)};
    REQUIRE(spline.count() > 0);
    const auto* line = dynamic_cast<const RS_Line*>(spline.entityAt(0));
    REQUIRE(line);
    const double segmentLength = line->getStartpoint().distanceTo(line->getEndpoint());
    const double offset = segmentLength * RS_TOLERANCE * 0.5;
    REQUIRE(offset > 128.0 * std::numeric_limits<double>::epsilon() * 5.0);
    const RS_Vector probe{-offset, 0};
    CHECK(line->getNearestPointOnEntity(probe, true).distanceTo(probe) < offset * 0.01);
    spline.getData().fitPoints.front() = probe;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("very short curves do not inherit the display midpoint fallback") {
    RS_Spline spline{nullptr, makeData(1e-9, 1e-13)};
    REQUIRE(spline.count() > 0);
    const auto* line = dynamic_cast<const RS_Line*>(spline.entityAt(0));
    REQUIRE(line);
    REQUIRE(line->getStartpoint().distanceTo(line->getEndpoint()) < std::sqrt(RS_TOLERANCE2));
    CHECK(line->getNearestPointOnEntity({0,0}, true).x == Approx(line->getMiddlePoint().x));
    CHECK(spline.fitTangentsMatchCurve());
  }
}


TEST_CASE("RS_Spline fit verification rejects a chord-only hit and accepts curve points",
          "[RS_Spline][fitpoints][tangents][certificate]") {
  RS_SplineData data{3, false};
  data.controlPoints = {{0,0}, {0.25,0.5}, {0.75,0.5}, {1,0}};
  data.knotslist = {0,0,0,0,1,1,1,1};
  data.weights = {1,1,1,1};
  data.fitPoints = {{0,0}, {1583.0/131072.0, 93.0/4096.0}, {1,0}};
  data.fitTangentsConstrained = true;
  data.fitStartTangent = {1,2};
  data.fitEndTangent = {1,-2};
  data.fitTolerance = 1e-10;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  const auto before = spline.getData();
  const auto* child = spline.entityAt(0);
  // The middle point lies on a display chord, but independently has distance
  // at least (3/262144)/sqrt(5) from this whole cubic.
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);

  LC_CurveJet jet;
  REQUIRE(spline.tryEvaluateJet(0.2718281828459045,
                                LC_CurveEvaluationSide::Interior, jet));
  spline.getData().fitPoints[1] = jet.point;
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitPoints[1].y += 1e-4;
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline interval bounds preserve weight-scale invariance",
          "[RS_Spline][fitpoints][tangents][certificate][weights]") {
  for (const double weight : {0.5, 1.0, 2.0}) {
    INFO("uniform weight=" << weight);
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1};
    data.weights = {weight, weight};
    data.fitPoints = {{0,0}, {1,0}, {2,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-10;
    RS_Spline spline{nullptr, data};
    LC_CurveJetBounds bounds;
    REQUIRE(spline.tryBoundJet(0.4, 0.6, bounds));
    CHECK(bounds.x.contains(1.0));
    CHECK(bounds.y.contains(0.0));
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1] = {3,0};
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  RS_SplineData rational{1, false};
  rational.controlPoints = {{0,0}, {2,0}};
  rational.knotslist = {0,0,1,1};
  rational.weights = {0.5, 2};
  RS_Spline spline{nullptr, rational};
  LC_CurveJetBounds bounds;
  REQUIRE(spline.tryBoundJet(0.4, 0.6, bounds));
  CHECK(bounds.x.contains(1.6)); // C(0.5) = 2 * 2 / (0.5 + 2)
  CHECK(bounds.y.contains(0.0));
}

TEST_CASE("RS_Spline certificate handles rational spans, breaks and high origins",
          "[RS_Spline][fitpoints][tangents][certificate][coverage]") {
  SECTION("unequal rational weights and non-knot fit points") {
    RS_SplineData data{3, false};
    data.controlPoints = {{0,0}, {1,2}, {3,2}, {4,0}};
    data.knotslist = {0,0,0,0,1,1,1,1};
    data.weights = {0.01,1,4,0.5};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1,2};
    data.fitEndTangent = {1,-2};
    data.fitTolerance = 1e-8;
    RS_Spline spline{nullptr, data};
    for (const double t : {0.0, 0.17, 0.6, 1.0}) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(t, t == 1.0 ? LC_CurveEvaluationSide::Left :
                                                  LC_CurveEvaluationSide::Right, jet));
      spline.getData().fitPoints.push_back(jet.point);
    }
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].y += 0.1;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("a full-multiplicity knot does not connect the gap") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}, {10,0}, {11,0}};
    data.knotslist = {0,0,1,1,2,2};
    data.weights = {1,1,1,1};
    data.fitPoints = {{0,0}, {10.5,0}, {11,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-8;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1] = {5,0};
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("small accepted z coordinates participate in curve distance") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0,0}, {4,0,1e-11}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{0,0,0}, {2,0,5e-12}, {4,0,1e-11}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-13;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].z = 3e-11;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    spline.getData().controlPoints[1].z = 0;
    spline.getData().fitPoints = {{0,0,0}, {2,0,1e-11}, {4,0,0}};
    CHECK_FALSE(spline.fitTangentsMatchCurve());

    spline.getData().controlPoints[1].z = 8e-11;
    spline.getData().weights = {1,4};
    spline.getData().fitPoints = {{0,0,0}, {3.2,0,6.4e-11}, {4,0,8e-11}};
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].z = 2e-11;
    CHECK_FALSE(spline.fitTangentsMatchCurve());

    spline.getData().controlPoints[1].z = 0;
    spline.getData().weights = {1,1};
    spline.getData().fitTolerance = 1e-12;
    spline.getData().fitPoints = {{0,0,0}, {2,8e-13,8e-13}, {4,0,0}};
    // Each individual deviation is below tolerance, but their 3D norm is not.
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("large drawing coordinates use the documented effective tolerance") {
    const double origin = 1e12;
    RS_SplineData data{1, false};
    data.controlPoints = {{origin,origin}, {origin+4,origin}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{origin,origin}, {origin+2,origin+0.01}, {origin+4,origin}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-5;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    // The representation floor is about 0.0284 here, above fitTolerance.
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].y = origin + 1.0;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
}

TEST_CASE("RS_Spline verifies constant spans at exact tolerance boundaries",
          "[RS_Spline][fitpoints][tangents][certificate][constant-span]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {0,0}, {0,0}, {1,0}};
  data.knotslist = {0,0,1,1,2,2};
  // Unequal positive weights still describe the same constant first span.
  data.weights = {0.5,2,1,1};
  data.fitPoints = {{0,1e-8}, {1,0}};
  data.fitTangentsConstrained = true;
  data.fitStartTangent = {0,0};
  data.fitEndTangent = {1,0};
  data.fitTolerance = 1e-8;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  const auto* child = spline.entityAt(0);
  SECTION("exact and adjacent XY distances") {
    const auto original = spline.getData();
    CHECK(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), original));
    CHECK(spline.entityAt(0) == child);
    spline.getData().fitPoints[0].y = std::nextafter(data.fitTolerance, 0.0);
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[0].y = std::nextafter(data.fitTolerance,
        std::numeric_limits<double>::infinity());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == child);
  }
  SECTION("exact and adjacent Z distances") {
    spline.getData().fitTolerance = 1e-11;
    spline.getData().fitPoints[0] = {0,0,1e-11};
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[0].z = std::nextafter(1e-11,
        std::numeric_limits<double>::infinity());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == child);
  }
}

TEST_CASE("RS_Spline compares tiny tangent directions as unit vectors",
          "[RS_Spline][fitpoints][tangents][certificate][tiny-direction]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1e-11,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTangentsConstrained = true;
  data.fitStartTangent = data.fitEndTangent = {1e-11,0};
  data.fitTolerance = 1e-13;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitStartTangent = {-1e-11,0};
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  spline.getData().fitStartTangent = {1,0};
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitEndTangent = {-1e-11,0};
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  spline.getData().fitEndTangent = {1,0};
  CHECK(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline data-only fit verification bounds current-net work",
          "[RS_Spline][fitpoints][tangents][stale-display][net-budget]") {
  struct RestoreDebugLevel { RS_Debug::RS_DebugLevel level; ~RestoreDebugLevel() { RS_DEBUG->setLevel(level); } } restore{RS_DEBUG->getLevel()};
  RS_DEBUG->setLevel(RS_Debug::D_WARNING);
  auto dataFor = [](std::size_t spans, std::size_t degree) {
    RS_SplineData data{static_cast<int>(degree), false};
    const std::size_t order = degree + 1;
    for (std::size_t span = 0; span < spans; ++span)
      for (std::size_t i = 0; i < order; ++i) {
        data.controlPoints.emplace_back(static_cast<double>(span) + static_cast<double>(i) / degree, 0.0);
        data.weights.push_back(1.0);
      }
    for (std::size_t knot = 0; knot <= spans; ++knot)
      for (std::size_t i = 0; i < order; ++i) data.knotslist.push_back(static_cast<double>(knot));
    data.fitPoints = {{0,0}, {static_cast<double>(spans),0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-6;
    return data;
  };
  RS_Spline spline{nullptr, dataFor(1, 3)};
  const auto* oldChild = spline.entityAt(0);
  SECTION("maximum control and segment budget") {
    spline.getData() = dataFor(4096, 3);
    REQUIRE(spline.getData().controlPoints.size() == 16384);
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
    spline.getData().controlPoints.emplace_back(4096, 0);
    spline.getData().weights.push_back(1.0);
    spline.getData().knotslist.insert(spline.getData().knotslist.end() - 4, 4095.5);
    REQUIRE(spline.getData().controlPoints.size() == 16385);
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("over-budget spans yield no approximation") {
    RS_SplineData many{1, false};
    for (std::size_t i = 0; i <= 4097; ++i) { many.controlPoints.emplace_back(static_cast<double>(i), 0.0); many.weights.push_back(1.0); }
    many.knotslist.push_back(0.0);
    for (std::size_t i = 0; i <= 4097; ++i) many.knotslist.push_back(static_cast<double>(i));
    many.knotslist.push_back(4097.0);
    many.fitPoints = {{0,0}, {4097,0}};
    many.fitTangentsConstrained = true;
    many.fitStartTangent = many.fitEndTangent = RS_Vector{1,0};
    many.fitTolerance = 1e-6;
    spline.getData() = std::move(many);
    REQUIRE(spline.getData().controlPoints.size() < 8192);
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("point and span product exceeds interval work budget") {
    spline.getData() = dataFor(513, 1);
    spline.getData().fitPoints.assign(RS_SplineFitBudget::MaxPointCount, {0,0});
    const auto before = spline.getData();
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("nonfinite controls preserve display") {
    spline.getData().controlPoints[2].x = std::numeric_limits<double>::infinity();
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
}

TEST_CASE("RS_Spline fit verification handles extreme rational curvature without unsafe conversion",
          "[RS_Spline][fitpoints][tangents][stale-display][extreme]") {
  RS_SplineData seed{1, false};
  seed.controlPoints = {{0,0}, {2,0}};
  seed.knotslist = {0,0,1,1};
  seed.weights = {1,1};
  RS_Spline spline{nullptr, seed};
  REQUIRE(spline.count() > 0);
  const auto* oldChild = spline.entityAt(0);
  for (double weight : {1e-8, 1e-12, 1e-14, 1e-16}) {
    INFO("weight=" << weight);
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {1,100}, {2,0}};
    data.knotslist = {0,0,0,1,1,1};
    data.weights = {1, weight, 1};
    data.fitPoints = {{0,0}, {2,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1,100};
    data.fitEndTangent = {1,-100};
    data.fitTolerance = 1e-3;
    spline.getData() = data;
    REQUIRE(spline.validate());
    LC_CurveJet jet;
    REQUIRE(spline.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
    CHECK(std::isfinite(jet.point.x));
    CHECK(std::isfinite(jet.point.y));
    CHECK_NOTHROW(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), data));
    CHECK(spline.entityAt(0) == oldChild);
  }
}
TEST_CASE("RS_Spline uniform weight scaling preserves analytic jet and product bounds",
          "[RS_Spline][bounds][weight-products]") {
  // This Bezier curve is exactly C(t) = (3t, 3t^2). Its first three
  // derivatives and both offset-product quantities below are independent of
  // the spline evaluator and of a common positive scaling of all weights.
  for (const double weight : {1e-100, 0.5, 1.0, 2.0, 1e100}) {
    INFO("uniform weight=" << weight);
    RS_SplineData data{3, false};
    data.controlPoints = {{0,0}, {1,0}, {2,1}, {3,3}};
    data.knotslist = {0,0,0,0,1,1,1,1};
    data.weights = {weight, weight, weight, weight};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    LC_CurveJetBounds bounds;
    REQUIRE(spline.tryBoundJet(0.25, 0.75, bounds, true));
    REQUIRE(bounds.speedSquaredProduct.isPositive());
    REQUIRE(bounds.crossProduct.isPositive());
    for (const double t : {0.25, 0.5, 0.75}) {
      INFO("t=" << t);
      CHECK(bounds.x.contains(3.0 * t));
      CHECK(bounds.y.contains(3.0 * t * t));
      CHECK(bounds.dx.contains(3.0));
      CHECK(bounds.dy.contains(6.0 * t));
      CHECK(bounds.ddx.contains(0.0));
      CHECK(bounds.ddy.contains(6.0));
      CHECK(bounds.dddx.contains(0.0));
      CHECK(bounds.dddy.contains(0.0));
      const double speedSquared = 9.0 + 36.0 * t * t;
      CHECK(bounds.speedSquaredProduct.contains(speedSquared));
      CHECK(bounds.crossProduct.contains(18.0));
      CHECK(bounds.speedSquared().contains(speedSquared));
      CHECK(bounds.cross().contains(18.0));
    }
  }
}

TEST_CASE("RS_Spline bounds include retained visible display and control net",
          "[RS_Spline][bounds][cached-display]") {
  RS_SplineData data{2, false};
  data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
  data.knotslist = {0, 0, 0, 1, 1, 1};
  data.weights = {1, 1, 1};
  RS_EntityContainer parent(nullptr);
  auto* spline = new RS_Spline(&parent, data);
  parent.addEntity(spline);
  spline->clear();
  auto* visible = new RS_Line(spline, {40, 50}, {42, 51});
  spline->addEntity(visible);
  auto* hidden = new RS_Line(spline, {-500, -500}, {-400, -400});
  hidden->setVisible(false);
  spline->addEntity(hidden);
  parent.calculateBorders();
  CHECK(spline->getMin().distanceTo({1, 2}) < 1e-12);
  CHECK(spline->getMax().distanceTo({42, 51}) < 1e-12);
  CHECK(parent.getMin().distanceTo({1, 2}) < 1e-12);
  CHECK(parent.getMax().distanceTo({42, 51}) < 1e-12);
  CHECK(spline->entityAt(0) == visible);
  CHECK(spline->entityAt(1) == hidden);

  // A temporarily empty net can still retain visible drawing children.
  spline->getData().controlPoints.clear();
  parent.calculateBorders();
  CHECK(spline->getMin().distanceTo({40, 50}) < 1e-12);
  CHECK(spline->getMax().distanceTo({42, 51}) < 1e-12);
  CHECK(parent.getMin().distanceTo({40, 50}) < 1e-12);
  CHECK(parent.getMax().distanceTo({42, 51}) < 1e-12);
}

TEST_CASE("Spline bounds avoid stale detached layers and respect attached frozen layers",
          "[RS_Spline][bounds][cached-display][layer]") {
  RS_SplineData data{2, false};
  data.controlPoints = {{1, 2}, {2, 4}, {4, 2}};
  data.knotslist = {0, 0, 0, 1, 1, 1};
  data.weights = {1, 1, 1};
  SECTION("a detached retained line may hold a stale layer pointer") {
    RS_Spline spline(nullptr, data);
    spline.clear();
    auto* line = new RS_Line(&spline, {40, 50}, {42, 51});
    auto layer = std::make_unique<RS_Layer>("temporary");
    line->setLayer(layer.get());
    spline.addEntity(line);
    layer.reset();
    spline.calculateBorders();
    CHECK(spline.getMin().distanceTo({1, 2}) < 1e-12);
    CHECK(spline.getMax().distanceTo({42, 51}) < 1e-12);
    // Do not leave a dangling pointer for unrelated destructor behavior.
    line->setLayer(nullptr);
  }
  SECTION("a line on a frozen layer in a graphic is excluded") {
    REQUIRE(lc::test::ensureSettings());
    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* layer = new RS_Layer("frozen");
    graphic.addLayer(layer);
    layer->freeze(true);
    auto* spline = new RS_Spline(&graphic, data);
    graphic.addEntity(spline);
    spline->clear();
    auto* line = new RS_Line(spline, {40, 50}, {42, 51});
    line->setLayer(layer);
    spline->addEntity(line);
    spline->calculateBorders();
    CHECK(spline->getMin().distanceTo({1, 2}) < 1e-12);
    CHECK(spline->getMax().distanceTo({4, 4}) < 1e-12);
  }
}

TEST_CASE("Spline rotation transports fit tolerance outward and refuses atomically",
          "[RS_Spline][fitpoints][rotation-tolerance]") {
  using Exact = boost::multiprecision::cpp_rational;
  const auto encloses = [](double q, double tolerance, double a, double b) {
    const Exact x{q}, t{tolerance}, aa{a}, bb{b};
    const Exact norm2 = aa*aa + bb*bb;
    return x*x >= t*t*(norm2 > 1 ? norm2 : Exact{1});
  };
  for (const double tolerance : {0.5, 1e-200, std::numeric_limits<double>::denorm_min()}) {
    for (const auto v : {RS_Vector{3,4}, RS_Vector{0.5,0}, RS_Vector{0,0},
                         RS_Vector{-3,-4}, RS_Vector{std::nextafter(1.0, 2.0),0}}) {
      double result = tolerance;
      REQUIRE(LC_ScaledTolerance::rotationToleranceOutward(result, v.x, v.y));
      CHECK(encloses(result, tolerance, v.x, v.y));
      CHECK_FALSE(encloses(std::nextafter(result, 0.0), tolerance, v.x, v.y));
    }
  }
  double overflow = std::numeric_limits<double>::max();
  CHECK_FALSE(LC_ScaledTolerance::rotationToleranceOutward(overflow, 3, 4));
  CHECK(overflow == std::numeric_limits<double>::max());

  RS_SplineData data{2, false};
  data.controlPoints = {{0,0}, {1,2}, {3,0}};
  data.knotslist = {0,0,0,1,1,1};
  data.weights = {1,1,1};
  data.fitPoints = {{0,0}, {3,0}};
  data.fitTolerance = 0.5;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.hasCurrentFitDefinition());
  spline.getData().controlPoints[0].x = -0.0;
  const auto identity = spline.getData();
  const auto* child = spline.entityAt(0);
  REQUIRE(spline.tryRotate({0,0}, -0.0));
  CHECK(sameSplineDataBits(spline.getData(), identity));
  CHECK(spline.entityAt(0) == child);
  CHECK_FALSE(spline.hasCurrentFitDefinition());
  spline.getData().controlPoints[0].x = 0.0;
  REQUIRE(spline.tryRotate({0,0}, RS_Vector{3,4}));
  CHECK(spline.getData().fitTolerance == 2.5);
  CHECK(spline.getData().controlPoints[1].distanceTo({-5,10}) < 1e-12);

  spline.getData().fitTolerance = std::numeric_limits<double>::max();
  const auto before = spline.getData();
  child = spline.entityAt(0);
  const auto minimum = spline.getMin(), maximum = spline.getMax();
  CHECK_FALSE(spline.tryRotate({0,0}, RS_Vector{3,4}));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);
  CHECK(samePointBits(spline.getMin(), minimum));
  CHECK(samePointBits(spline.getMax(), maximum));
  CHECK_FALSE(spline.tryRotate({0,0}, std::numeric_limits<double>::infinity()));
}

TEST_CASE("Spline shear transports fit tolerance by an outward operator norm",
          "[RS_Spline][fitpoints][shear-tolerance]") {
  using Exact = boost::multiprecision::cpp_rational;
  const auto encloses = [](double q, double tolerance, double factor) {
    const Exact x{q}, t{tolerance}, k{factor};
    const Exact x2 = x*x, t2 = t*t, k2 = k*k;
    return x2 >= t2*(1+k2) && (x2-t2)*(x2-t2*(1+k2)) >= t2*t2*k2;
  };
  for (const double tolerance : {0.5, 1e-200, std::numeric_limits<double>::denorm_min()}) {
    for (const double factor : {0.0, 0.25, 1.0, -1.5, 1e150}) {
      INFO("tolerance=" << tolerance << ", shear=" << factor);
      double result = tolerance;
      REQUIRE(LC_ScaledTolerance::shearToleranceOutward(result, factor));
      CHECK(encloses(result, tolerance, factor));
      CHECK_FALSE(encloses(std::nextafter(result, 0.0), tolerance, factor));
    }
  }
  double overflow = std::numeric_limits<double>::max();
  CHECK_FALSE(LC_ScaledTolerance::shearToleranceOutward(overflow, 1.0));
  CHECK(overflow == std::numeric_limits<double>::max());
  double invalid = 1.0;
  CHECK_FALSE(LC_ScaledTolerance::shearToleranceOutward(invalid,
      std::numeric_limits<double>::infinity()));
  CHECK(invalid == 1.0);

  RS_SplineData data{2, false};
  data.controlPoints = {{0,0}, {1,2}, {3,0}};
  data.knotslist = {0,0,0,1,1,1};
  data.weights = {1,1,1};
  data.fitPoints = {{0,0}, {3,0}};
  data.fitTolerance = 0.5;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.hasCurrentFitDefinition());
  const auto unchanged = spline.getData();
  const auto* originalChild = spline.entityAt(0);
  const auto originalMin = spline.getMin(), originalMax = spline.getMax();
  REQUIRE(spline.tryShear(-0.0));
  CHECK(sameSplineDataBits(spline.getData(), unchanged));
  CHECK(spline.entityAt(0) == originalChild);
  CHECK(samePointBits(spline.getMin(), originalMin));
  CHECK(samePointBits(spline.getMax(), originalMax));
  REQUIRE(spline.tryShear(1.5)); // ||[[1,1.5],[0,1]]|| = 2 exactly
  CHECK(spline.getData().fitTolerance == 1.0);
  CHECK(spline.getData().controlPoints[1].distanceTo({4,2}) < 1e-12);
  CHECK(spline.hasCurrentFitDefinition());

  spline.getData().fitTolerance = std::numeric_limits<double>::max();
  const auto before = spline.getData();
  const auto* child = spline.entityAt(0);
  const auto minimum = spline.getMin(), maximum = spline.getMax();
  CHECK_FALSE(spline.tryShear(1.0));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);
  CHECK(samePointBits(spline.getMin(), minimum));
  CHECK(samePointBits(spline.getMax(), maximum));
  CHECK_FALSE(spline.tryShear(std::numeric_limits<double>::infinity()));
  CHECK(sameSplineDataBits(spline.getData(), before));
}

TEST_CASE("Staged shear propagates spline tolerance refusal through owned groups",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = std::numeric_limits<double>::max();
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line);
  source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  const auto result = tx::prepare(source, {tx::Step::shear(1.0)});
  CHECK_FALSE(result);
  CHECK(result.refusal == tx::Refusal::InvalidResult);
  CHECK_FALSE(result.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
}

TEST_CASE("Spline move preflights overflow and preserves aliased offsets",
          "[RS_Spline][move][staging]") {
  SECTION("overflow and invalid offset leave source and display unchanged") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1e308,1}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = {{0,0}, {1e308,1}};
    data.fitStartTangent = {1,2}; data.fitEndTangent = {2,3};
    data.fitTangentsConstrained = true; data.fitTolerance = .25;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto* child = spline.entityAt(0);
    const auto minimum = spline.getMin(), maximum = spline.getMax();
    CHECK_FALSE(spline.tryMove({1e308,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.entityAt(0) == child);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximum));
    CHECK_FALSE(spline.tryMove({NAN,0}));
    spline.move({1e308,0});
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.entityAt(0) == child);
  }
  SECTION("a finite translation cannot collapse a nonconstant net") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = data.controlPoints;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto* child = spline.entityAt(0);
    CHECK_FALSE(spline.tryMove({1e16,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.entityAt(0) == child);
    spline.move({1e16,0});
    CHECK(sameSplineDataBits(spline.getData(), before));
    // A genuinely constant input remains a valid move.
    data.controlPoints = {{0,0}, {0,0}};
    data.fitPoints = data.controlPoints;
    RS_Spline constant{nullptr, data};
    CHECK(constant.tryMove({1e16,0}));
    CHECK(constant.getData().controlPoints[0].x == 1e16);
  }
  SECTION("partial control or fit point collapse refuses atomically") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}, {8,0}};
    data.knotslist = {0,0,.5,1,1}; data.weights = {1,1,1};
    const RS_Vector shift{1e16, 0};
    REQUIRE(data.controlPoints[0].x + shift.x == data.controlPoints[1].x + shift.x);
    REQUIRE(data.controlPoints[1].x + shift.x != data.controlPoints[2].x + shift.x);
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    const auto before = spline.getData();
    const auto* child = spline.first();
    const auto minimum = spline.getMin(), maximum = spline.getMax();
    CHECK_FALSE(spline.tryMove(shift));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.first() == child);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximum));

    // Distinct fit samples can collapse even when every control pair survives.
    data.controlPoints = {{0,0}, {4,0}, {8,0}};
    data.fitPoints = {{0,0}, {1,0}, {8,0}};
    RS_Spline fit{nullptr, data};
    REQUIRE(fit.hasCurrentFitDefinition());
    const auto fitBefore = fit.getData();
    const auto* fitChild = fit.first();
    CHECK_FALSE(fit.tryMove(shift));
    CHECK(sameSplineDataBits(fit.getData(), fitBefore));
    CHECK(fit.hasCurrentFitDefinition());
    CHECK(fit.first() == fitChild);
  }
  SECTION("already repeated weighted controls remain movable") {
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {0,0}, {4,0}, {8,0}, {12,0}};
    data.knotslist = {0,0,0,.5,.5,1,1,1}; data.weights = {1,2,1,3,1};
    data.fitPoints = {{0,0}, {0,0}, {4,0}, {8,0}, {12,0}};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    REQUIRE(spline.hasCurrentFitDefinition());
    CHECK(spline.tryMove({1e16,0}));
    CHECK(spline.getData().controlPoints[0].x == 1e16);
    CHECK(spline.getData().controlPoints[1].x == 1e16);
    CHECK(spline.getData().controlPoints[2].x == 1e16 + 4);
    CHECK(spline.hasCurrentFitDefinition());
  }
  SECTION("finite coordinates that lose display refuse without mutation") {
    const double maximum = std::numeric_limits<double>::max();
    RS_SplineData data{2, false};
    for (int i = 0; i != 3; ++i) {
      data.controlPoints.emplace_back(maximum * (-0.3 + 0.5 * i / 2), (i % 2) * maximum * .01);
      data.weights.push_back(1.);
    }
    data.knotslist = {0,0,0,1,1,1};
    data.fitPoints = {data.controlPoints.front(), data.controlPoints.back()};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.count() > 0);
    REQUIRE(spline.hasCurrentFitDefinition());
    const auto before = spline.getData();
    const auto minimum = spline.getMin(), maximumBounds = spline.getMax();
    const auto first = spline.first();
    const auto count = spline.count();
    const RS_Vector shift{-0.4 * maximum, 0};
    for (const auto &point : data.controlPoints) REQUIRE(std::isfinite(point.x + shift.x));
    CHECK_FALSE(spline.tryMove(shift));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.hasCurrentFitDefinition());
    CHECK(spline.count() == count);
    CHECK(spline.first() == first);
    CHECK(samePointBits(spline.getMin(), minimum));
    CHECK(samePointBits(spline.getMax(), maximumBounds));
  }
  SECTION("borrowed display refuses without changing its owner or children") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.count() > 0);
    const auto before = spline.getData();
    const auto *child = spline.first();
    spline.setOwner(false);
    CHECK_FALSE(spline.tryMove({0,0}));
    CHECK_FALSE(spline.tryMove({1,2}));
    CHECK_FALSE(spline.isOwner());
    CHECK(spline.first() == child);
    CHECK(sameSplineDataBits(spline.getData(), before));
    spline.setOwner(true); // Restore ownership for cleanup.
  }
  SECTION("identity still refuses a corrupt displayed spline") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.count() > 0);
    spline.getData().knotslist.clear();
    const auto before = spline.getData();
    const auto* first = spline.first();
    CHECK_FALSE(spline.tryMove({0,0}));
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.first() == first);
  }
  SECTION("the displacement can alias the first stored control point") {
    RS_SplineData data{1, false};
    data.controlPoints = {{2,3}, {4,5}};
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    data.fitPoints = {{2,3}, {4,5}}; data.fitTolerance = .25;
    data.fitTangentsConstrained = true; data.fitStartTangent = {1,2}; data.fitEndTangent = {3,4};
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.tryMove(spline.getData().controlPoints.front()));
    CHECK(spline.getData().controlPoints[0] == RS_Vector(4,6));
    CHECK(spline.getData().controlPoints[1] == RS_Vector(6,8));
    CHECK(spline.getData().fitPoints[0] == RS_Vector(4,6));
    CHECK(spline.getData().fitPoints[1] == RS_Vector(6,8));
    CHECK(spline.getData().fitStartTangent == data.fitStartTangent);
    CHECK(spline.getData().fitEndTangent == data.fitEndTangent);
    CHECK(spline.getData().fitTolerance == data.fitTolerance);
    CHECK(spline.hasCurrentFitDefinition());
  }
}

TEST_CASE("A zero spline move retains the selected display without notification",
          "[RS_Spline][move][staging][identity]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    int calls = 0;
    void selectionChanged() override { ++calls; }
  };
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1}, {3,1}};
  data.fitPoints = data.controlPoints;
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data);
  graphic.addEntity(spline);
  REQUIRE(spline->count() > 0);
  REQUIRE(spline->hasCurrentFitDefinition());
  auto* first = spline->first();
  graphic.select(QList<RS_Entity *>{first}, true);
  REQUIRE_FALSE(graphic.getSelection()->isEmpty());
  Observer observer;
  graphic.getSelection()->addListener(&observer);
  const auto before = spline->getData();
  const auto minimum = spline->getMin(), maximum = spline->getMax();
  CHECK(spline->tryMove({0.0, -0.0, 0.0}));
  graphic.getSelection()->removeListener(&observer);
  CHECK(observer.calls == 0);
  CHECK(spline->first() == first);
  CHECK_FALSE(graphic.getSelection()->isEmpty());
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(spline->hasCurrentFitDefinition());
  CHECK(samePointBits(spline->getMin(), minimum));
  CHECK(samePointBits(spline->getMax(), maximum));
}

TEST_CASE("Spline move publishes complete geometry before selection callbacks",
          "[RS_Spline][move][staging][callback]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    RS_Spline *spline = nullptr;
    RS_Graphic *graphic = nullptr;
    bool mutate = false;
    bool complete = false;
    int calls = 0;
    void selectionChanged() override {
      ++calls;
      complete = spline->getData().controlPoints.front() == RS_Vector(2, 3) &&
                 spline->count() > 0 && graphic->getSelection()->isEmpty();
      if (mutate) spline->getData().fitPoints.back().x += 7.;
    }
  };
  for (const bool mutate : {false, true}) {
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_SplineData data{1, false};
    data.controlPoints = {{1,1}, {3,1}};
    data.fitPoints = data.controlPoints;
    data.knotslist = {0,0,1,1}; data.weights = {1,1};
    auto *spline = new RS_Spline(&graphic, data);
    graphic.addEntity(spline);
    REQUIRE(spline->count() > 0);
    REQUIRE(spline->hasCurrentFitDefinition());
    graphic.select(QList<RS_Entity *>{spline->first()}, true);
    REQUIRE_FALSE(graphic.getSelection()->isEmpty());
    Observer observer;
    observer.spline = spline; observer.graphic = &graphic; observer.mutate = mutate;
    graphic.getSelection()->addListener(&observer);
    const bool moved = spline->tryMove({1,2});
    graphic.getSelection()->removeListener(&observer);
    REQUIRE(moved);
    CHECK(observer.calls == 1);
    CHECK(observer.complete);
    CHECK(graphic.getSelection()->isEmpty());
    CHECK(spline->hasCurrentFitDefinition() == !mutate);
    CHECK(spline->getData().controlPoints.back() == RS_Vector(4,3));
    CHECK(spline->getData().fitPoints.back() == RS_Vector(mutate ? 11 : 4, 3));
  }
}

TEST_CASE("Spline move tolerates source deletion by a selection callback",
          "[RS_Spline][move][staging][callback][lifetime]") {
  REQUIRE(lc::test::ensureSettings());
  struct Observer final : LC_SelectedSetListener {
    RS_Spline *spline = nullptr;
    RS_Graphic *graphic = nullptr;
    bool removed = false;
    int calls = 0;
    void selectionChanged() override {
      ++calls;
      removed = graphic->removeEntity(spline);
      spline = nullptr;
    }
  };
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1}, {3,1}};
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data);
  graphic.addEntity(spline);
  REQUIRE(spline->count() > 0);
  graphic.select(QList<RS_Entity *>{spline->first()}, true);
  Observer observer;
  observer.spline = spline; observer.graphic = &graphic;
  graphic.getSelection()->addListener(&observer);
  const bool moved = spline->tryMove({1,2});
  graphic.getSelection()->removeListener(&observer);
  CHECK(moved);
  CHECK(observer.calls == 1);
  CHECK(observer.removed);
  CHECK(graphic.count() == 0);
  CHECK(graphic.getSelection()->isEmpty());
}

TEST_CASE("Staged spline move refusal preserves the source and sibling",
          "[RS_Spline][move][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1e308,1}};
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line); source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  auto rejected = tx::prepare(source, {tx::Step::move({1e308,0})});
  CHECK_FALSE(rejected); CHECK_FALSE(rejected.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
  struct Access final : RS_Modification { using RS_Modification::getTransformedClone; };
  const std::unique_ptr<RS_Entity> modified{Access::getTransformedClone(
      false, spline, {tx::Step::move({1e308,0})}, false)};
  CHECK_FALSE(modified);
  CHECK(sameSplineDataBits(spline->getData(), before));

  RS_SplineData shortData{1, false};
  shortData.controlPoints = {{0,0}, {1,0}, {8,0}};
  shortData.knotslist = {0,0,.5,1,1}; shortData.weights = {1,1,1};
  RS_EntityContainer shortGroup{nullptr};
  auto* shortLine = new RS_Line(&shortGroup, {0,1}, {1,1});
  auto* shortSpline = new RS_Spline(&shortGroup, shortData);
  shortGroup.addEntity(shortLine); shortGroup.addEntity(shortSpline);
  const auto shortBefore = shortSpline->getData();
  const auto lineBefore = shortLine->getStartpoint();
  auto collapsed = tx::prepare(shortGroup, {tx::Step::move({1e16,0})});
  CHECK_FALSE(collapsed); CHECK_FALSE(collapsed.entity);
  CHECK(sameSplineDataBits(shortSpline->getData(), shortBefore));
  CHECK(samePointBits(shortLine->getStartpoint(), lineBefore));
}

TEST_CASE("Staged rotation propagates spline refusal through owned groups",
          "[RS_Spline][fitpoints][rotation-tolerance][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = 0.5;
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line);
  source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  const auto result = tx::prepare(source, {tx::Step::rotate(
      {std::numeric_limits<double>::max(), 0}, 3.141592653589793)});
  CHECK_FALSE(result);
  CHECK_FALSE(result.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
}

TEST_CASE("Modification staging reports ordinary spline shear refusal",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  struct Access final : RS_Modification {
    using RS_Modification::getTransformedClone;
  };
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = std::numeric_limits<double>::max();
  RS_Spline source{nullptr, data};
  const auto before = source.getData();
  std::unique_ptr<RS_Entity> refused{Access::getTransformedClone(false, &source, {tx::Step::shear(1.0)})};
  CHECK_FALSE(refused);
  CHECK(sameSplineDataBits(source.getData(), before));
  source.getData().fitTolerance = 0.5;
  std::unique_ptr<RS_Entity> accepted{Access::getTransformedClone(false, &source, {tx::Step::shear(1.5)})};
  auto* spline = dynamic_cast<RS_Spline*>(accepted.get());
  REQUIRE(spline);
  CHECK(spline->getData().fitTolerance == 1.0);
  CHECK(spline->getData().controlPoints.back().distanceTo({2.5,1}) < 1e-12);
}

TEST_CASE("Staged shear respects specialized container overrides",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  struct CustomGroup final : RS_EntityContainer {
    using RS_EntityContainer::RS_EntityContainer;
    bool called = false;
    RS_Entity& shear(double) override { called = true; return *this; }
  };
  CustomGroup empty{nullptr};
  REQUIRE(LC_OffsetCurveTransform::shearStagedEntity(empty, 1.0));
  CHECK(empty.called);

  CustomGroup withSpline{nullptr};
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  auto* spline = new RS_Spline(&withSpline, data);
  withSpline.addEntity(spline);
  const auto before = spline->getData();
  CHECK_FALSE(LC_OffsetCurveTransform::shearStagedEntity(withSpline, 1.0));
  CHECK_FALSE(withSpline.called);
  CHECK(sameSplineDataBits(spline->getData(), before));
}
TEST_CASE("Staged shear never bypasses a custom spline override",
          "[RS_Spline][fitpoints][shear-tolerance][custom-subclass]") {
  struct CustomSpline final : RS_Spline {
    using RS_Spline::RS_Spline;
    CustomSpline(const CustomSpline& other) : RS_Spline(other), calls(other.calls) {}
    RS_Entity* clone() const override { return new CustomSpline(*this); }
    RS_Entity& shear(double k) override {
      ++calls;
      return RS_Spline::shear(2 * k);
    }
    int calls = 0;
  };
  struct Access final : RS_Modification {
    using RS_Modification::getTransformedClone;
  };
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  for (const bool nested : {false, true}) {
    INFO("custom spline nested=" << nested);
    RS_EntityContainer root;
    CustomSpline direct{nullptr, data};
    CustomSpline* source = &direct;
    if (nested) {
      source = new CustomSpline(&root, data);
      root.addEntity(source);
    }
    const auto original = source->getData();
    const RS_Entity* entity = nested ? static_cast<const RS_Entity*>(&root)
                                     : static_cast<const RS_Entity*>(source);
    REQUIRE_FALSE(tx::needsStaging(*entity));
    std::unique_ptr<RS_Entity> made{Access::getTransformedClone(false, entity,
        {tx::Step::shear(0.5)})};
    // Unknown subtype semantics may be refused. If accepted, the subtype's
    // override must run on the clone and define its transformed geometry.
    if (made) {
      const auto* custom = nested
          ? dynamic_cast<const CustomSpline*>(static_cast<const RS_EntityContainer*>(made.get())->entityAt(0))
          : dynamic_cast<const CustomSpline*>(made.get());
      REQUIRE(custom);
      CHECK(custom->calls == 1);
      CHECK(custom->getData().controlPoints.back().distanceTo({2,1}) < 1e-12);
    }
    CHECK(source->calls == 0);
    CHECK(sameSplineDataBits(source->getData(), original));
  }
}

TEST_CASE("Spline publishes definition before retiring display children",
          "[RS_Spline][move][staging][retirement]") {
  struct ObserverLine final : RS_Line {
    RS_Spline *owner;
    bool &called;
    bool &complete;
    ObserverLine(RS_Spline *spline, bool &wasCalled, bool &wasComplete)
        : RS_Line(spline, RS_LineData{{1,1},{3,1}}), owner(spline), called(wasCalled), complete(wasComplete) {}
    ~ObserverLine() override {
      called = true;
      complete = owner->getData().controlPoints.front() == RS_Vector(2,3) &&
                 owner->getData().controlPoints.back() == RS_Vector(4,3) &&
                 owner->count() > 0 && owner->getMin() == RS_Vector(2,3) &&
                 owner->getMax() == RS_Vector(4,3) && owner->hasCurrentFitDefinition();
    }
  };
  REQUIRE(lc::test::ensureSettings());
  RS_Graphic graphic;
  graphic.initForNewDocument();
  RS_SplineData data{1, false};
  data.controlPoints = {{1,1},{3,1}}; data.fitPoints = data.controlPoints;
  data.knotslist = {0,0,1,1}; data.weights = {1,1};
  auto *spline = new RS_Spline(&graphic, data); graphic.addEntity(spline);
  spline->clear();
  bool called = false, complete = false;
  spline->addEntity(new ObserverLine(spline, called, complete));
  REQUIRE(spline->tryMove({1,2}));
  CHECK(called);
  CHECK(complete);
}

TEST_CASE("Retired spline display can remove the published source",
          "[RS_Spline][move][staging][retirement][lifetime]") {
  struct RemovingLine final : RS_Line {
    RS_Graphic *document;
    RS_Spline *owner;
    bool &removed;
    RemovingLine(RS_Graphic *graphic, RS_Spline *spline, bool &wasRemoved)
        : RS_Line(spline, RS_LineData{{1,1},{3,1}}), document(graphic), owner(spline), removed(wasRemoved) {}
    ~RemovingLine() override { removed = document->removeEntity(owner); }
  };
  struct Observer final : LC_SelectedSetListener {
    RS_Graphic *document = nullptr;
    int calls = 0;
    bool complete = false;
    void selectionChanged() override {
      ++calls;
      complete = document->count() == 0 && document->getSelection()->isEmpty();
    }
  };
  REQUIRE(lc::test::ensureSettings());
  RS_Graphic graphic; graphic.initForNewDocument();
  RS_SplineData data{1, false}; data.controlPoints={{1,1},{3,1}};
  data.knotslist={0,0,1,1}; data.weights={1,1};
  auto *spline=new RS_Spline(&graphic,data); graphic.addEntity(spline); spline->clear();
  bool removed=false;
  auto *old=new RemovingLine(&graphic,spline,removed); spline->addEntity(old);
  graphic.select(QList<RS_Entity*>{old}, true);
  Observer observer; observer.document=&graphic; graphic.getSelection()->addListener(&observer);
  const bool moved=spline->tryMove({1,2});
  graphic.getSelection()->removeListener(&observer);
  CHECK(moved); CHECK(removed); CHECK(graphic.count()==0);
  CHECK(observer.calls==1); CHECK(observer.complete);
}

TEST_CASE("Staged spline edits publish fields before display retirement",
          "[RS_Spline][staging][retirement][edits]") {
  struct ObservedLine final : RS_Line {
    RS_Spline &owner; bool &called; bool &complete; bool fit;
    ObservedLine(RS_Spline &spline, bool &wasCalled, bool &wasComplete, bool fitEdit,
                 const RS_Vector& start={1,1}, const RS_Vector& end={3,1})
        : RS_Line(&spline, RS_LineData{start,end}), owner(spline),
          called(wasCalled), complete(wasComplete), fit(fitEdit) {}
    ~ObservedLine() override {
      called=true;
      complete=owner.count()>0 && (fit
          ? owner.getData().fitPoints.size()==2 && owner.getData().fitPoints.front()==RS_Vector(2,3) &&
            owner.hasCurrentFitDefinition()
          : owner.getData().knotslist.front()==-0.25 && owner.getData().fitPoints.empty());
    }
  };
  REQUIRE(lc::test::ensureSettings());
  bool called=false, complete=false;
  SECTION("fit points") {
    RS_SplineData data{1,false}; data.controlPoints={{1,1},{3,1}};
    data.knotslist={0,0,1,1}; data.weights={1,1};
    RS_Spline spline(nullptr,data); spline.clear();
    spline.addEntity(new ObservedLine(spline,called,complete,true));
    REQUIRE(spline.trySetFitPoints({{2,3},{5,4}}));
    CHECK(called); CHECK(complete);
  }
  SECTION("wrapped knots") {
    RS_Spline spline(nullptr,makeCanonicalWrappedData());
    REQUIRE(spline.validate()); REQUIRE(spline.count()>0);
    const auto start=spline.first()->getStartpoint();
    const auto end=spline.last()->getEndpoint();
    spline.clear();
    spline.addEntity(new ObservedLine(spline,called,complete,false,start,end));
    spline.setKnot(0,-0.25);
    CHECK(called); CHECK(complete);
  }
}
