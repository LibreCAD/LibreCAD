/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_SPLINE_TEST_FIXTURE_H
#define LC_SPLINE_TEST_FIXTURE_H

// Shared fixtures of the rs_spline_tests* test files.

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

#endif
