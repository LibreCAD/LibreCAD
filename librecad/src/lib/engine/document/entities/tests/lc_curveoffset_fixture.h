/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_CURVEOFFSET_FIXTURE_H
#define LC_CURVEOFFSET_FIXTURE_H

// Shared fixtures of the lc_curveoffset_tests* test files.

/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <iomanip>
#include <limits>
#include <vector>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include "lc_curveoffset.h"
#include "lc_curveoffsetinternal.h"
#include "lc_hyperbola.h"
#include "lc_offsetresultcheck.h"
#include "lc_offsetsource.h"
#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "drw_base.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_line.h"
#include "rs_polyline.h"
#include "rs_spline.h"

using Catch::Approx;

namespace {

RS_Spline makeSpline(const size_t degree, const std::vector<RS_Vector>& controls,
                     const std::vector<double>& knots, std::vector<double> weights = {}) {
    RS_SplineData data(static_cast<int>(degree), false);
    data.controlPoints = controls;
    data.knotslist = knots;
    data.weights = weights.empty() ? std::vector<double>(controls.size(), 1.0) : std::move(weights);
    return RS_Spline(nullptr, data);
}

LC_SplinePoints fromControlPoints(const std::vector<RS_Vector>& controls, const bool closed = false) {
    LC_SplinePointsData data(closed, false);
    data.useControlPoints = true;
    data.controlPoints = controls;
    return LC_SplinePoints(nullptr, data);
}

RS_Spline quarterCircle(const RS_Vector& center = RS_Vector{0.0, 0.0}, const double r = 1.0) {
    return makeSpline(2, {center + RS_Vector{r, 0.0}, center + RS_Vector{r, r}, center + RS_Vector{0.0, r}},
                      {0, 0, 0, 1, 1, 1}, {1.0, std::sqrt(0.5), 1.0});
}

// A cubic with an inflection.
RS_Spline sCurve(const RS_Vector& shift = RS_Vector{0.0, 0.0}) {
    return makeSpline(3, {shift + RS_Vector{0, 0}, shift + RS_Vector{4, 6}, shift + RS_Vector{8, -6},
                          shift + RS_Vector{12, 0}},
                      {0, 0, 0, 0, 1, 1, 1, 1});
}

LC_CurveOffsetGeometryResult offsetToSide(const RS_Entity& source, const LC_CurveOffsetSide side,
                                          const double distance) {
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
    return LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(side, distance), options,
                                               LC_CurveOffset::makeDirectSourceBudget());
}

LC_CurveOffsetGeometryResult offsetTowards(const RS_Entity& source, const RS_Vector& point, const double distance) {
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
    return LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeDirectionRequest(point, distance),
                                               options, LC_CurveOffset::makeDirectSourceBudget());
}

using EvalFn = std::function<bool(double, LC_CurveEvaluationSide, LC_CurveJet&)>;

EvalFn evaluator(const RS_Spline& s) {
    return [&s](double t, LC_CurveEvaluationSide side, LC_CurveJet& jet) { return s.tryEvaluateJet(t, side, jet); };
}

EvalFn evaluator(const LC_SplinePoints& s) {
    return [&s](double t, LC_CurveEvaluationSide side, LC_CurveJet& jet) { return s.tryEvaluateJet(t, side, jet); };
}

RS_Vector bezierAt(const std::array<RS_Vector, 4>& b, const double s) {
    const double r = 1.0 - s;
    return b[0] * (r * r * r) + b[1] * (3.0 * r * r * s) + b[2] * (3.0 * r * s * s) + b[3] * (s * s * s);
}

/** The exact offset C + d N at t. */
RS_Vector exactOffset(const EvalFn& eval, const double t, const LC_CurveEvaluationSide side, const double d) {
    LC_CurveJet c;
    REQUIRE(eval(t, side, c));
    return c.point + RS_Vector{-c.first.y, c.first.x} / c.first.magnitude() * d;
}

/**
 * The largest distance between the pieces and the exact offset C + d N at the
 * same source parameter, at samples the fitter never used, and between a round
 * corner's arc and its circle of radius |d| about the corner; also checks the
 * pieces are contiguous and follow the source parameter, and that each branch
 * starts where the previous one ends (at a cusp), unless that one ends at a
 * corner that turns towards the offset. A stall, or a stretch of the source
 * that stands still, may leave a gap in the parameter, over which the exact
 * offset, from either side of the gap, moves no more than @p stall; a round
 * corner may span a gap of any size.
 */
double maxDeviation(const LC_CurveOffsetGeometryResult& result, const EvalFn& eval,
                    const double stall = 0.0, const double closedDomainEnd = 0.0) {
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    double worst = 0.0;
    double previousT1 = result.branches.front().cubicPieces.front().provenance.sourceT0;
    const LC_OffsetCubicPiece* previous = nullptr;
    const LC_OffsetBranch* before = nullptr;
    bool corner = false; // since the last piece that follows the source
    for (const LC_OffsetBranch& branch : result.branches) {
    REQUIRE_FALSE(branch.cubicPieces.empty());
    const bool overlap = before != nullptr && before->endEnd == LC_OffsetBranchEnd::Kink;
    corner = corner || overlap;
    for (size_t i = 0; i < branch.cubicPieces.size(); ++i) {
        const LC_OffsetCubicPiece& piece = branch.cubicPieces[i];
        const auto& p = piece.provenance;
        CHECK(p.signedDistance == result.signedDistance);
        if (previous != nullptr && !(overlap && i == 0)) {
            CHECK(piece.bezier[0] == previous->bezier[3]);
        }
        previous = &piece;
        if (p.arcCentre.valid) {
            for (int k = 0; k <= 37; ++k) {
                const double r = bezierAt(piece.bezier, k / 37.0).distanceTo(p.arcCentre);
                worst = std::max(worst, std::abs(r - std::abs(p.signedDistance)));
            }
            corner = true;
            continue;
        }
        CHECK(p.sourceT0 < p.sourceT1);
        const bool closesDomain = closedDomainEnd > 0.0 && previousT1 == closedDomainEnd && p.sourceT0 == 0.0;
        if (closesDomain) {
            CHECK(exactOffset(eval, previousT1, LC_CurveEvaluationSide::Left, p.signedDistance)
                      .distanceTo(exactOffset(eval, 0.0, LC_CurveEvaluationSide::Right,
                                              p.signedDistance)) <= stall);
            previousT1 = 0.0;
        } else if (p.sourceT0 != previousT1) {
            CHECK(p.sourceT0 > previousT1);
            if (!corner) {
                CHECK(exactOffset(eval, previousT1, LC_CurveEvaluationSide::Left, p.signedDistance)
                          .distanceTo(exactOffset(eval, p.sourceT0, LC_CurveEvaluationSide::Right,
                                                  p.signedDistance)) <= stall);
            }
        }
        corner = false;
        previousT1 = p.sourceT1;
        for (int k = 0; k <= 37; ++k) {
            const double s = k / 37.0;
            const double t = p.sourceT0 + s * (p.sourceT1 - p.sourceT0);
            LC_CurveJet c;
            const auto side = (k == 0) ? LC_CurveEvaluationSide::Right
                              : (k == 37) ? LC_CurveEvaluationSide::Left
                                          : LC_CurveEvaluationSide::Interior;
            REQUIRE(eval(t, side, c));
            const RS_Vector n = RS_Vector{-c.first.y, c.first.x} / c.first.magnitude();
            const RS_Vector exact = c.point + n * p.signedDistance;
            worst = std::max(worst, bezierAt(piece.bezier, s).distanceTo(exact));
        }
    }
    before = &branch;
    }
    return worst;
}

} // namespace

// ---------------------------------------------------------------------------
// Materialization (D1b)
// ---------------------------------------------------------------------------
namespace {
LC_CurveOffsetMaterializationResult materialize(const RS_Entity& source, const LC_CurveOffsetSide side,
                                                const double distance,
                                                const LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget()) {
    return LC_CurveOffset::createEntities(source, LC_CurveOffset::makeSideRequest(side, distance),
                                          LC_CurveOffset::makeDirectOptions(source, distance), budget);
}
} // namespace

// ---------------------------------------------------------------------------
// Cusp branches (D2)
// ---------------------------------------------------------------------------
namespace {
/** y = x^2 on [-2, 2], at x = 4t - 2: radius of curvature (1 + 4x^2)^(3/2) / 2, 0.5 at the vertex. */
RS_Spline unitParabola() {
    return makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1});
}

/** Where the radius of y = x^2 equals d, as parameters of unitParabola(): its cusps inside. */
std::array<double, 2> parabolaCusps(const double d) {
    const double x = std::sqrt((std::cbrt(4.0 * d * d) - 1.0) / 4.0);
    return {(2.0 - x) / 4.0, (2.0 + x) / 4.0};
}
} // namespace

namespace {
/** A branch of one straight cubic piece from @p from to @p to. */
LC_OffsetBranch straightBranch(const RS_Vector& from, const RS_Vector& to, const bool reversed,
                               const LC_OffsetBranchEnd startEnd, const LC_OffsetBranchEnd endEnd) {
    LC_OffsetCubicPiece piece;
    piece.bezier = {from, from + (to - from) / 3.0, from + (to - from) * (2.0 / 3.0), to};
    LC_OffsetBranch branch;
    branch.cubicPieces.push_back(piece);
    branch.reversed = reversed;
    branch.startEnd = startEnd;
    branch.endEnd = endEnd;
    return branch;
}
} // namespace

// ---------------------------------------------------------------------------
// Hyperbolas
// ---------------------------------------------------------------------------
namespace {
/**
 * A hyperbola's exact jet, written here from its definition rather than taken
 * from the engine's adapter: centre + R (s a cosh t, b sinh t), R the rotation
 * onto the major axis, s = -1 on the left branch.
 */
EvalFn hyperbolaEvaluator(const LC_HyperbolaData& d) {
    return [d](const double t, LC_CurveEvaluationSide, LC_CurveJet& jet) {
        const double a = d.majorP.magnitude();
        const double b = a * d.ratio;
        const double s = d.reversed ? -1.0 : 1.0;
        const double angle = d.majorP.angle();
        const auto world = [&](const double x, const double y) { return RS_Vector{x, y}.rotated(angle); };
        jet.point = d.center + world(s * a * std::cosh(t), b * std::sinh(t));
        jet.first = world(s * a * std::sinh(t), b * std::cosh(t));
        jet.second = world(s * a * std::cosh(t), b * std::sinh(t));
        return true;
    };
}
} // namespace

// ---------------------------------------------------------------------------
// Repeated control points: stretches that stand still, tangents that vanish
// ---------------------------------------------------------------------------
namespace {

/** Whether a piece of the result ends within @p tolerance of @p p, and whether any piece is a round corner. */
bool endsNear(const LC_CurveOffsetGeometryResult& result, const RS_Vector& p, const double tolerance, bool& arcs) {
    bool near = false;
    arcs = false;
    for (const LC_OffsetBranch& branch : result.branches) {
        near = near || branch.cubicPieces.front().bezier[0].distanceTo(p) <= tolerance;
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            near = near || piece.bezier[3].distanceTo(p) <= tolerance;
            arcs = arcs || piece.provenance.arcCentre.valid;
        }
    }
    return near;
}

/** No piece follows the source inside (@p t0, @p t1), where it stands still. */
bool skips(const LC_CurveOffsetGeometryResult& result, const double t0, const double t1) {
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            const LC_OffsetBranchProvenance& p = piece.provenance;
            if (!p.arcCentre.valid && std::max(p.sourceT0, p.sourceT1) > t0 && std::min(p.sourceT0, p.sourceT1) < t1) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

namespace {
/** The least radius of curvature of @p s over the source stretch [lo, hi]. */
double minRadiusOfCurvature(const LC_SplinePoints& s, const double lo, const double hi, const int samples) {
    double best = RS_MAXDOUBLE;
    for (int i = 0; i <= samples; ++i) {
        const double t = lo + (hi - lo) * i / samples;
        LC_CurveJet j;
        if (!s.tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, j)) {
            continue;
        }
        const double speed = j.first.magnitude();
        const double turn = std::abs(j.first.x * j.second.y - j.first.y * j.second.x);
        if (turn > 0.0) {
            best = std::min(best, speed * speed * speed / turn);
        }
    }
    return best;
}
} // namespace

#endif
