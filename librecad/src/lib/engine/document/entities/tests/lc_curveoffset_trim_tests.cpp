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

// Trimmed offsets (T2): the parts of the Direct offset nearer to the source
// than the distance are removed, the rest kept, and what cannot be decided fails.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <iomanip>
#include <memory>
#include <sstream>
#include <vector>

#include "lc_curveoffset.h"
#include "lc_curveoffsetengine.h"
#include "lc_hyperbola.h"
#include "lc_offsetresultcheck.h"
#include "lc_offsetsource.h"
#include "lc_parabola.h"
#include "lc_splinepoints.h"
#include "rs_spline.h"

using Catch::Approx;

namespace {

using Curve = std::function<bool(double, LC_CurveJet&)>;

/** Distance from p to a curve on [t0, t1]: the nearest of dense samples, refined by Newton steps. */
double distanceTo(const Curve& curve, const double t0, const double t1, const RS_Vector& p) {
    double best = t0;
    double bestDistance = RS_MAXDOUBLE;
    constexpr int samples = 400;
    for (int i = 0; i <= samples; ++i) {
        const double t = t0 + (t1 - t0) * i / samples;
        LC_CurveJet j;
        if (curve(t, j) && j.point.distanceTo(p) < bestDistance) {
            bestDistance = j.point.distanceTo(p);
            best = t;
        }
    }
    for (int k = 0; k < 20; ++k) {
        LC_CurveJet j;
        if (!curve(best, j)) {
            break;
        }
        const RS_Vector r = j.point - p;
        const double h = RS_Vector::dotP(j.first, j.first) + RS_Vector::dotP(r, j.second);
        if (!(h > 0.0)) {
            break;
        }
        best = std::clamp(best - RS_Vector::dotP(r, j.first) / h, t0, t1);
        if (curve(best, j)) {
            bestDistance = std::min(bestDistance, j.point.distanceTo(p));
        }
    }
    return bestDistance;
}

RS_Vector bezierAt(const std::array<RS_Vector, 4>& b, const double s) {
    const double r = 1.0 - s;
    return b[0] * (r * r * r) + b[1] * (3.0 * r * r * s) + b[2] * (3.0 * r * s * s) + b[3] * (s * s * s);
}

double distanceToSegment(const RS_Vector& p, const RS_Vector& a, const RS_Vector& b) {
    const RS_Vector ab = b - a;
    const double len2 = ab.squared();
    const double t = len2 > 0.0 ? std::clamp(RS_Vector::dotP(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    return p.distanceTo(a + ab * t);
}

struct Checked {
    /** The least distance from a kept point to the source. */
    double nearestKept{RS_MAXDOUBLE};
    /** The farthest a visible point of the Direct offset lies from what is kept. */
    double worstMissing{0.0};
};

/**
 * Two-way check of a Trimmed result against the source: every kept point lies
 * at least about d from the source, and every point of the exact offset whose
 * distance to the source is d (it is its own nearest) lies near a kept piece.
 * Points nearer than @p visibleFrom (by default d less a ten-thousandth) count
 * as hidden, or at a transition.
 */
Checked check(const LC_CurveOffsetGeometryResult& trimmed, const Curve& source, const double t0, const double t1,
              const double d, double visibleFrom = -1.0,
              const std::function<double(const RS_Vector&)>& sourceDistance = {}) {
    const auto distanceToSource = [&](const RS_Vector& point) {
        return sourceDistance ? sourceDistance(point) : distanceTo(source, t0, t1, point);
    };
    if (visibleFrom < 0.0) {
        visibleFrom = d * (1.0 - 1e-4);
    }
    Checked result;
    std::vector<std::pair<RS_Vector, RS_Vector>> chords;
    for (const LC_OffsetBranch& branch : trimmed.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            RS_Vector previous = piece.bezier[0];
            for (int k = 1; k <= 96; ++k) {
                const RS_Vector p = bezierAt(piece.bezier, k / 96.0);
                chords.emplace_back(previous, p);
                previous = p;
                if (k % 32 == 0) {
                    result.nearestKept = std::min(result.nearestKept, distanceToSource(p));
                }
            }
        }
    }
    constexpr int samples = 300;
    for (int i = 0; i <= samples; ++i) {
        const double t = t0 + (t1 - t0) * i / samples;
        LC_CurveJet c;
        if (!source(t, c) || !(c.first.magnitude() > 0.0)) {
            continue; // no normal, where the source stands still
        }
        const RS_Vector q = c.point + RS_Vector{-c.first.y, c.first.x} / c.first.magnitude() * trimmed.signedDistance;
        if (distanceToSource(q) < visibleFrom) {
            continue; // hidden, or at a transition
        }
        double nearest = RS_MAXDOUBLE;
        for (const auto& [a, b] : chords) {
            nearest = std::min(nearest, distanceToSegment(q, a, b));
        }
        result.worstMissing = std::max(result.worstMissing, nearest);
    }
    return result;
}

LC_CurveOffsetGeometryResult trim(const RS_Entity& source, const LC_CurveOffsetSide side, const double d) {
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, d);
    options.mode = LC_CurveOffsetMode::Trimmed;
    return LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(side, d), options,
                                               LC_CurveOffset::makeDirectSourceBudget());
}

RS_Spline unitParabola() {
    RS_SplineData data(2, false);
    data.controlPoints = {{-2, 4}, {0, -4}, {2, 4}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights.assign(3, 1.0);
    return RS_Spline(nullptr, data);
}

// A cubic with an inflection.
RS_Spline sCurve(const RS_Vector& shift = RS_Vector{0.0, 0.0}) {
    RS_SplineData data(3, false);
    data.controlPoints = {shift + RS_Vector{0, 0}, shift + RS_Vector{4, 6}, shift + RS_Vector{8, -6},
                          shift + RS_Vector{12, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights.assign(4, 1.0);
    return RS_Spline(nullptr, data);
}

Curve curveOf(const RS_Spline& s) {
    return [&s](const double t, LC_CurveJet& j) { return s.tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, j); };
}

Curve curveOf(const LC_SplinePoints& s) {
    return [&s](const double t, LC_CurveJet& j) { return s.tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, j); };
}

Curve curveOf(const LC_Hyperbola& hyperbola) {
    const LC_HyperbolaData data = hyperbola.getData();
    return [data](const double t, LC_CurveJet& jet) {
        const double a = data.majorP.magnitude();
        const double b = a * data.ratio;
        const double branch = data.reversed ? -1.0 : 1.0;
        const double angle = data.majorP.angle();
        const auto rotate = [angle](const RS_Vector& point) { return point.rotated(angle); };
        jet.point = data.center + rotate({branch * a * std::cosh(t), b * std::sinh(t)});
        jet.first = rotate({branch * a * std::sinh(t), b * std::cosh(t)});
        jet.second = rotate({branch * a * std::cosh(t), b * std::sinh(t)});
        return std::isfinite(jet.point.x) && std::isfinite(jet.point.y) &&
               std::isfinite(jet.first.x) && std::isfinite(jet.first.y) &&
               std::isfinite(jet.second.x) && std::isfinite(jet.second.y);
    };
}

} // namespace

TEST_CASE("Trimmed typed parabola offsets retain exact normals on both sides",
          "[curve-offset][trim][parabola][oracle]") {
    const std::array<LC_Parabola, 4> sources{{
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{5, 10}, RS_Vector{10, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{10, 0}, RS_Vector{5, 10}, RS_Vector{0, 0}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{4, -3}, RS_Vector{15, 3}, RS_Vector{19, -5}}}},
        LC_Parabola{nullptr, LC_ParabolaData{{RS_Vector{7, -2}, RS_Vector{5, 7.25}, RS_Vector{-5, 0.5}}}}
    }};

    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        const LC_Parabola& source = sources[sourceIndex];
        CAPTURE(sourceIndex);
        REQUIRE(source.getData().isValid());
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.25, 2.75}) {
                CAPTURE(side, distance);
                const LC_CurveOffsetGeometryResult result = trim(source, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());

                const double tolerance =
                    LC_CurveOffset::makeDirectOptions(source, distance).tolerance.requestedGeometry;
                const Checked checked = check(result, curveOf(source), 0.0, 1.0, distance);
                CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
                CHECK(checked.worstMissing <= 2.0 * tolerance);
            }
        }
    }
}

TEST_CASE("Trimmed bounded hyperbola offsets retain exact normals through the vertex cusp",
          "[curve-offset][trim][hyperbola][oracle]") {
    const LC_Hyperbola source{nullptr,
        LC_HyperbolaData{{0, 0}, {3, 0}, 1.0, -1.5, 1.5, false}};
    REQUIRE(source.isValid());
    const Curve evaluator = curveOf(source);

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        for (const double distance : {1.0, 3.0, 4.0}) {
            CAPTURE(side, distance);
            const LC_CurveOffsetGeometryResult result = trim(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            const double tolerance =
                LC_CurveOffset::makeDirectOptions(source, distance).tolerance.requestedGeometry;
            const Checked checked = check(result, evaluator, -1.5, 1.5, distance);
            CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
            CHECK(checked.worstMissing <= 2.0 * tolerance);
        }
    }
}

TEST_CASE("Trimmed hyperbola exact cusp remains bounded at translated origins",
          "[curve-offset][trim][hyperbola][cusp][large-origin][oracle]") {
    const std::array<RS_Vector, 4> origins{{{23.0, -17.0},
                                             {1e6, -1e6},
                                             {1e9, -2e9},
                                             {1e12, -2e12}}};
    for (const RS_Vector& origin : origins) {
        const bool largeOrigin = std::abs(origin.x) > 1e8 || std::abs(origin.y) > 1e8;
        const double semiMajor = largeOrigin ? 2e4 : 10.0;
        constexpr double ratio = 0.2;
        const double vertexRadius = semiMajor * ratio * ratio;
        for (const bool oppositeBranch : {false, true}) {
            const LC_Hyperbola source{nullptr,
                LC_HyperbolaData{origin,
                                 {semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
                                 ratio, -0.4, 0.8, oppositeBranch}};
            REQUIRE(source.isValid());
            const Curve evaluator = curveOf(source);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(origin.x, origin.y, oppositeBranch, side, vertexRadius);
                const double requestedTolerance = largeOrigin ? 0.05 : 0.0;
                auto options = LC_CurveOffset::makeDirectOptions(
                    source, vertexRadius, requestedTolerance);
                options.mode = LC_CurveOffsetMode::Trimmed;
                const LC_CurveOffsetGeometryResult result =
                    LC_CurveOffset::buildDirectBranches(
                        source,
                        LC_CurveOffset::makeSideRequest(side, vertexRadius),
                        options, LC_CurveOffset::makeDirectSourceBudget());
                INFO("status=" << static_cast<int>(result.status)
                               << " tolerance=" << options.tolerance.requestedGeometry
                               << " observed=" << result.maxObservedError
                               << " certified=" << result.maxCertifiedError);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const Checked checked = check(result, evaluator, -0.4, 0.8,
                                              vertexRadius);
                CHECK(checked.nearestKept >=
                      vertexRadius - 2.0 * options.tolerance.requestedGeometry);
                CHECK(checked.worstMissing <=
                      2.0 * options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("Trimmed tangent-constrained fit-point spline-points retain exact normals",
          "[curve-offset][trim][spline-points][fit-points][tangents][oracle]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-10;
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.getData().splinePoints.size() == 4);
    LC_CurveJet start;
    LC_CurveJet end;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
    const double endParameter = static_cast<double>(source.getSegmentCount());
    REQUIRE(source.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, end));
    source.getData().fitTangentsConstrained = true;
    source.getData().fitStartTangent = start.first;
    source.getData().fitEndTangent = end.first;
    REQUIRE(source.fitTangentsMatchCurve());

    for (int profileIndex = 0; profileIndex < 3; ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints profile{nullptr, source.getData()};
        if (profileIndex == 1)
            profile.revertDirection();
        else if (profileIndex == 2)
            profile.scale({0, 0}, {1.5, 0.75});
        REQUIRE(profile.fitTangentsMatchCurve());
        const double profileEnd = static_cast<double>(profile.getSegmentCount());

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.2, 0.5}) {
                CAPTURE(side, distance);
                const LC_CurveOffsetGeometryResult result = trim(profile, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double tolerance =
                    LC_CurveOffset::makeDirectOptions(profile, distance).tolerance.requestedGeometry;
                const Checked checked = check(result, curveOf(profile), 0.0, profileEnd, distance);
                CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
                CHECK(checked.worstMissing <= 2.0 * tolerance);
            }
        }
    }
}

TEST_CASE("Trimmed control-point spline-points skip a stationary span",
          "[curve-offset][trim][spline-points][stationary][oracle]") {
    LC_SplinePointsData singleSpan{false, false};
    singleSpan.useControlPoints = true;
    singleSpan.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}};
    LC_SplinePointsData multipleSpans{false, false};
    multipleSpans.useControlPoints = true;
    multipleSpans.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0},
                                   {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    LC_SplinePointsData plateau{false, false};
    plateau.useControlPoints = true;
    plateau.controlPoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1},
                             {2, 0}, {3, 1}, {3, 1}, {3, 1}, {4, 0}};
    LC_SplinePointsData leading{false, false};
    leading.useControlPoints = true;
    leading.controlPoints = {{0, 0}, {0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}};
    LC_SplinePointsData trailing{false, false};
    trailing.useControlPoints = true;
    trailing.controlPoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {3, 1}};
    const std::array<LC_SplinePointsData, 5> profiles{{
        singleSpan, multipleSpans, plateau, leading, trailing
    }};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        REQUIRE(source.getSegmentCount() > 0);
        if (profileIndex == 0) {
            LC_CurveJet stationary;
            REQUIRE(source.tryEvaluateJet(1.5, LC_CurveEvaluationSide::Interior, stationary));
            CHECK(stationary.first.magnitude() == 0.0);
        }
        const double endParameter = static_cast<double>(source.getSegmentCount());

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.2, 0.5}) {
                CAPTURE(side, distance);
                const LC_CurveOffsetGeometryResult result = trim(source, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double tolerance =
                    LC_CurveOffset::makeDirectOptions(source, distance).tolerance.requestedGeometry;
                const Checked checked = check(result, curveOf(source), 0.0, endParameter, distance);
                CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
                CHECK(checked.worstMissing <= 2.0 * tolerance);
            }
        }
    }
}

TEST_CASE("Coincident fit-point neighbors retain exact trimmed normals",
          "[curve-offset][trim][spline-points][fit-points][stationary][oracle]") {
    const auto makeProfile = [](std::vector<RS_Vector> fitPoints) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = std::move(fitPoints);
        return data;
    };
    std::array<LC_SplinePointsData, 8> profiles{{
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}}),
        makeProfile({{3, 1}, {2, 0}, {1, 1}, {1, 1}, {0, 0}}),
        makeProfile({{4, 0}, {3, 1}, {3, 1}, {2, 0}, {1, 1}, {1, 1}, {0, 0}}),
        makeProfile({{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}}),
        makeProfile({{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}}),
        makeProfile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}}),
        makeProfile({{3, 1}, {2, 0}, {1, 1}, {1, 1}, {1, 1}, {0, 0}})
    }};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        if (profileIndex == 2 || profileIndex == 3 || profileIndex == 7) {
            const std::size_t forwardIndex = profileIndex == 2 ? 0 : profileIndex == 3 ? 1 : 6;
            LC_SplinePoints forward{nullptr, profiles[forwardIndex]};
            double maxReverseError = 0.0;
            const double end = static_cast<double>(forward.getSegmentCount());
            for (int sample = 0; sample <= 100; ++sample) {
                LC_CurveJet a;
                LC_CurveJet b;
                REQUIRE(forward.tryEvaluateJet(end * sample / 100.0, LC_CurveEvaluationSide::Interior, a));
                REQUIRE(source.tryEvaluateJet(end * (100 - sample) / 100.0,
                                              LC_CurveEvaluationSide::Interior, b));
                maxReverseError = std::max(maxReverseError, a.point.distanceTo(b.point));
            }
            double maxControlReverseError = 0.0;
            REQUIRE(forward.getData().controlPoints.size() == source.getData().controlPoints.size());
            for (std::size_t i = 0; i < forward.getData().controlPoints.size(); ++i) {
                maxControlReverseError = std::max(
                    maxControlReverseError,
                    forward.getData().controlPoints[i].distanceTo(
                        source.getData().controlPoints[forward.getData().controlPoints.size() - 1 - i]));
            }
            CHECK(maxReverseError <= 1e-10);
            CHECK(maxControlReverseError <= 1e-10);
        }
        REQUIRE_FALSE(source.getData().controlPoints.empty());
        REQUIRE(LC_OffsetSourceGeometry::capture(source));
        const double endParameter = static_cast<double>(source.getSegmentCount());
        const auto sourceDistance = [&source](const RS_Vector& point) {
            return source.getDistanceToPoint(point);
        };

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.2, 0.5}) {
                CAPTURE(side, distance);
                const LC_CurveOffsetGeometryResult result = trim(source, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double tolerance =
                    LC_CurveOffset::makeDirectOptions(source, distance).tolerance.requestedGeometry;
                const Checked checked = check(result, curveOf(source), 0.0, endParameter, distance,
                                              -1.0, sourceDistance);
                CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
                CHECK(checked.worstMissing <= 2.0 * tolerance);
            }
        }
    }
}

TEST_CASE("Near-coincident distinct fit points remain distinct through trimming",
          "[curve-offset][trim][spline-points][fit-points][near-coincident][oracle]") {
    constexpr double gap = 1e-4;
    const std::array<std::vector<RS_Vector>, 2> profiles{{
        {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}},
        {{3, 1}, {2, 0}, {1 + gap, 1 + gap}, {1, 1}, {0, 0}}
    }};

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = profiles[profileIndex];
        LC_SplinePoints source{nullptr, data};
        CAPTURE(profileIndex);
        REQUIRE(source.getData().splinePoints.size() == profiles[profileIndex].size());
        REQUIRE(source.getData().splinePoints[1].distanceTo(source.getData().splinePoints[2]) > 0.0);
        REQUIRE(source.getData().controlPoints.size() >= 3);
        CHECK(std::all_of(source.getData().controlPoints.begin(), source.getData().controlPoints.end(),
                          [](const RS_Vector& point) {
                              return point.valid && std::isfinite(point.x) && std::isfinite(point.y);
                          }));

        const double endParameter = static_cast<double>(source.getSegmentCount());
        const auto sourceDistance = [&source](const RS_Vector& point) {
            return source.getDistanceToPoint(point);
        };
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.02, 0.05}) {
                CAPTURE(side, distance);
                const LC_CurveOffsetGeometryResult result = trim(source, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double tolerance =
                    LC_CurveOffset::makeDirectOptions(source, distance).tolerance.requestedGeometry;
                const Checked checked = check(result, curveOf(source), 0.0, endParameter, distance,
                                              -1.0, sourceDistance);
                CHECK(checked.nearestKept >= distance - 2.0 * tolerance);
                CHECK(checked.worstMissing <= 2.0 * tolerance);
            }
        }
    }
}

TEST_CASE("Ill-conditioned near-coincident fit points succeed accurately or refuse atomically",
          "[curve-offset][trim][spline-points][fit-points][near-coincident][conditioning]") {
    const std::array<double, 9> gaps{{1e-3, 5.1e-4, 1e-4, 5.1e-5, 1e-5, 1e-6, 1e-8, 1e-10, 1e-12}};
    for (const bool closed : {false, true}) {
        for (const double gap : gaps) {
            CAPTURE(closed, gap);
            LC_SplinePointsData data{closed, false};
            if (closed) {
                data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
            }
            else {
                data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
            }
            LC_SplinePoints source{nullptr, data};
            REQUIRE(source.getData().splinePoints.size() == data.splinePoints.size());
            REQUIRE(source.getData().splinePoints[1].distanceTo(source.getData().splinePoints[2]) > 0.0);
            const auto captured = LC_OffsetSourceGeometry::capture(source);
            const bool expectedCapture = closed ? gap >= 5.1e-4 : gap >= 5.1e-5;
            CHECK(captured.has_value() == expectedCapture);
            const double distance = std::max(gap * 10.0, 1e-8);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                CAPTURE(side, distance);
                const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                if (result.status == LC_CurveOffsetStatus::Ok) {
                    REQUIRE(captured);
                    REQUIRE_FALSE(result.branches.empty());
                    const Checked checked = check(result, curveOf(source), 0.0,
                                                  static_cast<double>(source.getSegmentCount()), distance,
                                                  -1.0, [&source](const RS_Vector& point) {
                                                      return source.getDistanceToPoint(point);
                                                  });
                    CHECK(checked.nearestKept >= distance - 2.0 * options.tolerance.requestedGeometry);
                    CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
                }
                else {
                    CHECK_FALSE(captured.has_value());
                    CHECK(result.branches.empty());
                }
            }
        }
    }
}

TEST_CASE("Fit-point conditioning admission is stable under scale and placement",
          "[curve-offset][trim][spline-points][fit-points][conditioning][transform]") {
    const std::array<double, 3> scales{{1e-4, 1.0, 1e4}};
    const std::array<RS_Vector, 3> origins{{{0, 0}, {1e3, -2e3}, {-1e7, 2e7}}};
    for (const bool closed : {false, true}) {
        const double admittedGap = closed ? 5.1e-4 : 5.1e-5;
        const double refusedGap = closed ? 1e-4 : 1e-5;
        for (const double gap : {admittedGap, refusedGap}) {
            for (std::size_t transformIndex = 0; transformIndex < scales.size(); ++transformIndex) {
                const double scale = scales[transformIndex];
                RS_Vector origin = origins[transformIndex] * scale;
                const bool reflected = transformIndex == 2;
                CAPTURE(closed, gap, scale, origin.x, origin.y, reflected);

                LC_SplinePointsData data{closed, false};
                if (closed) {
                    data.splinePoints = {{0, 0}, {10, 0}, {10 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
                }
                else {
                    data.splinePoints = {{0, 0}, {1, 1}, {1 + gap, 1 + gap}, {2, 0}, {3, 1}};
                }
                for (RS_Vector& point : data.splinePoints) {
                    point.x = origin.x + scale * point.x;
                    point.y = origin.y + scale * (reflected ? -point.y : point.y);
                }

                LC_SplinePoints source{nullptr, data};
                const bool expectedAdmitted = gap == admittedGap;
                const auto captured = LC_OffsetSourceGeometry::capture(source);
                CHECK(captured.has_value() == expectedAdmitted);

                const double distance = std::max(10.0 * gap * scale, 1e-10);
                for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                    CAPTURE(side, distance);
                    const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                    const auto result = LC_CurveOffset::buildDirectBranches(
                        source, LC_CurveOffset::makeSideRequest(side, distance), options,
                        LC_CurveOffset::makeDirectSourceBudget());
                    if (!expectedAdmitted) {
                        CHECK(result.status == LC_CurveOffsetStatus::InvalidSource);
                        CHECK(result.branches.empty());
                        continue;
                    }

                    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                    REQUIRE_FALSE(result.branches.empty());
                    const Checked checked = check(result, curveOf(source), 0.0,
                                                  static_cast<double>(source.getSegmentCount()), distance,
                                                  -1.0, [&source](const RS_Vector& point) {
                                                      return source.getDistanceToPoint(point);
                                                  });
                    CHECK(checked.nearestKept >= distance - 2.0 * options.tolerance.requestedGeometry);
                    CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
                }
            }
        }
    }
}

TEST_CASE("Fit-point conditioning is independent of short-chord placement",
          "[curve-offset][trim][spline-points][fit-points][conditioning][placement]") {
    const double openGap = 2e-4;
    const double closedGap = 2e-3;
    std::array<LC_SplinePointsData, 8> profiles;
    profiles[0] = LC_SplinePointsData{false, false};
    profiles[0].splinePoints = {{0, 0}, {openGap, 0}, {1, 1}, {2, 0}, {3, 1}};
    profiles[1] = LC_SplinePointsData{false, false};
    profiles[1].splinePoints = {{0, 0}, {1, 1}, {1 + openGap, 1 + openGap}, {2, 0}, {3, 1}};
    profiles[2] = LC_SplinePointsData{false, false};
    profiles[2].splinePoints = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3 + openGap, 1}};
    profiles[3] = profiles[1];
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].splinePoints = {{0, 0}, {closedGap, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[5] = LC_SplinePointsData{true, false};
    profiles[5].splinePoints = {{0, 0}, {10, 0}, {10 + closedGap, 0}, {13, 8}, {4, 13}, {-3, 8}};
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {13 + closedGap, 8}, {4, 13}, {-3, 8}};
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}, {0, closedGap}};
    for (std::size_t i = 0; i < 4; ++i) profiles[i].fitTolerance = 1e-8;
    for (std::size_t i = 4; i < profiles.size(); ++i) profiles[i].fitTolerance = 1e-8;
    std::reverse(profiles[3].splinePoints.begin(), profiles[3].splinePoints.end());

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        LC_SplinePoints source{nullptr, profiles[profileIndex]};
        CAPTURE(profileIndex);
        REQUIRE(LC_OffsetSourceGeometry::capture(source));
        const double gap = profileIndex < 4 ? openGap : closedGap;
        const double distance = 10.0 * gap;
        const auto sourceDistance = [&source](const RS_Vector& point) {
            return source.getDistanceToPoint(point);
        };
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side, distance);
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            const Checked checked = check(result, curveOf(source), 0.0,
                                          static_cast<double>(source.getSegmentCount()), distance,
                                          -1.0, sourceDistance);
            CHECK(checked.nearestKept >= distance - 2.0 * options.tolerance.requestedGeometry);
            CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("All-coincident fit points fail closed for trimming",
          "[curve-offset][trim][spline-points][fit-points][stationary][refusal]") {
    const RS_Spline validReference = unitParabola();
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(validReference, 0.2);
    LC_SplinePointsData degenerate{false, false};
    degenerate.splinePoints = {{1, 1}, {1, 1}, {1, 1}, {1, 1}, {1, 1}};
    LC_SplinePoints source{nullptr, degenerate};
    REQUIRE(LC_OffsetSourceGeometry::capture(source));
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.2), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status != LC_CurveOffsetStatus::Ok);
    CHECK(result.branches.empty());
}

TEST_CASE("Self-crossing closed fit-point loops trim to accurate separate branches",
          "[curve-offset][trim][spline-points][fit-points][self-intersection][oracle]") {
    std::array<LC_SplinePointsData, 5> profiles;
    profiles[0] = LC_SplinePointsData{true, false};
    profiles[0].splinePoints = {{-5, -3}, {5, 3}, {-5, 3}, {5, -3}};
    profiles[1] = profiles[0];
    for (RS_Vector& point : profiles[1].splinePoints) {
        const double reflectedY = -point.y;
        point = {-18.0 + 0.5 * (point.x * std::cos(0.41) - reflectedY * std::sin(0.41)),
                 27.0 + 0.5 * (point.x * std::sin(0.41) + reflectedY * std::cos(0.41))};
    }
    std::reverse(profiles[1].splinePoints.begin(), profiles[1].splinePoints.end());
    profiles[2] = LC_SplinePointsData{true, false};
    constexpr double starRadius = 8.0;
    constexpr double pi = 3.14159265358979323846;
    for (const std::size_t vertex : {0U, 2U, 4U, 1U, 3U}) {
        const double angle = -pi / 2.0 + 2.0 * pi * static_cast<double>(vertex) / 5.0;
        profiles[2].splinePoints.emplace_back(starRadius * std::cos(angle),
                                              starRadius * std::sin(angle));
    }
    profiles[3] = profiles[2];
    const RS_Vector repeatedStarPoint = profiles[3].splinePoints[1];
    profiles[3].splinePoints.insert(profiles[3].splinePoints.begin() + 2,
                                    repeatedStarPoint);
    profiles[4] = profiles[2];
    for (RS_Vector& point : profiles[4].splinePoints) {
        const double reflectedY = -point.y;
        point = {1.0e6 + 1.25 * (point.x * std::cos(0.73) - reflectedY * std::sin(0.73)),
                 -2.0e6 + 1.25 * (point.x * std::sin(0.73) + reflectedY * std::cos(0.73))};
    }
    std::reverse(profiles[4].splinePoints.begin(), profiles[4].splinePoints.end());

    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        const LC_SplinePoints source{nullptr, profiles[profileIndex]};
        REQUIRE(source.isClosed());
        REQUIRE(source.getSegmentCount() >= 3);
        REQUIRE(LC_OffsetSourceGeometry::capture(source));

        std::array<RS_Vector, 257> samples;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            LC_CurveJet jet;
            REQUIRE(source.tryEvaluateJet(static_cast<double>(source.getSegmentCount()) * i /
                                          static_cast<double>(samples.size() - 1),
                                          LC_CurveEvaluationSide::Interior, jet));
            samples[i] = jet.point;
            REQUIRE(samples[i].valid);
        }
        const auto orient = [](const RS_Vector& a, const RS_Vector& b, const RS_Vector& c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        bool hasProperCrossing = false;
        const std::size_t segments = samples.size() - 1;
        for (std::size_t i = 0; i < segments && !hasProperCrossing; ++i) {
            for (std::size_t j = i + 2; j < segments; ++j) {
                if (i == 0 && j + 1 == segments) continue;
                const double o1 = orient(samples[i], samples[i + 1], samples[j]);
                const double o2 = orient(samples[i], samples[i + 1], samples[j + 1]);
                const double o3 = orient(samples[j], samples[j + 1], samples[i]);
                const double o4 = orient(samples[j], samples[j + 1], samples[i + 1]);
                if (o1 * o2 < 0.0 && o3 * o4 < 0.0) {
                    hasProperCrossing = true;
                    break;
                }
            }
        }
        REQUIRE(hasProperCrossing);

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
            options.mode = LC_CurveOffsetMode::Trimmed;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, 0.25), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.branches.size() >= 2);
            const auto sourceDistance = [&source](const RS_Vector& point) {
                return source.getDistanceToPoint(point);
            };
            const Checked checked = check(result, curveOf(source), 0.0,
                                          static_cast<double>(source.getSegmentCount()), 0.25,
                                          -1.0, sourceDistance);
            CHECK(checked.nearestKept >= 0.25 - 2.0 * options.tolerance.requestedGeometry);
            CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Three-point closed fit splines trim to the requested signed distance",
          "[curve-offset][trim][spline-points][fit-points][closed][three-point][oracle]") {
    std::array<LC_SplinePointsData, 10> profiles;
    profiles[0] = LC_SplinePointsData{true, false};
    profiles[0].splinePoints = {{-4.0, -2.0}, {4.0, -2.0}, {0.0, 5.0}};
    profiles[1] = profiles[0];
    for (RS_Vector& point : profiles[1].splinePoints) {
        const double reflectedY = -point.y;
        point = {35.0 + 1.5 * (point.x * std::cos(0.63) - reflectedY * std::sin(0.63)),
                 -21.0 + 1.5 * (point.x * std::sin(0.63) + reflectedY * std::cos(0.63))};
    }
    std::reverse(profiles[1].splinePoints.begin(), profiles[1].splinePoints.end());
    profiles[2] = LC_SplinePointsData{true, false};
    constexpr double twoPi = 6.2831853071795864769;
    for (unsigned i = 0; i < 11; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 11.0;
        const double radius = 4.0 + 0.3 * std::cos(3.0 * angle) + 0.1 * std::sin(2.0 * angle);
        profiles[2].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.85 * radius * std::sin(angle));
    }
    profiles[3] = LC_SplinePointsData{true, false};
    for (unsigned i = 0; i < 13; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 13.0;
        const double radius = 4.2 + 0.25 * std::cos(4.0 * angle) - 0.12 * std::sin(3.0 * angle);
        profiles[3].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.9 * radius * std::sin(angle));
    }
    profiles[4] = LC_SplinePointsData{true, false};
    profiles[4].fitTolerance = 3e-4;
    for (unsigned i = 0; i < 14; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 14.0;
        const double radius = 4.1 + 0.22 * std::cos(5.0 * angle) + 0.09 * std::sin(3.0 * angle);
        profiles[4].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.88 * radius * std::sin(angle));
    }
    profiles[5] = LC_SplinePointsData{true, false};
    profiles[5].fitTolerance = 1e-4;
    for (unsigned i = 0; i < 15; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 15.0;
        const double radius = 4.3 + 0.18 * std::cos(5.0 * angle) + 0.14 * std::sin(3.0 * angle);
        profiles[5].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.9 * radius * std::sin(angle));
    }
    profiles[6] = LC_SplinePointsData{true, false};
    profiles[6].fitTolerance = 1e-4;
    for (unsigned i = 0; i < 32; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 32.0;
        const double radius = 5.0 + 0.15 * std::cos(5.0 * angle) + 0.06 * std::sin(7.0 * angle);
        profiles[6].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.92 * radius * std::sin(angle));
    }
    profiles[7] = LC_SplinePointsData{true, false};
    profiles[7].fitTolerance = 1e-4;
    for (unsigned i = 0; i < 64; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 64.0;
        const double radius = 5.5 + 0.12 * std::cos(7.0 * angle) + 0.05 * std::sin(13.0 * angle);
        profiles[7].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.94 * radius * std::sin(angle));
    }
    profiles[8] = LC_SplinePointsData{true, false};
    profiles[8].fitTolerance = 1e-4;
    for (unsigned i = 0; i < 128; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 128.0;
        const double radius = 6.0 + 0.1 * std::cos(5.0 * angle) + 0.04 * std::sin(9.0 * angle);
        profiles[8].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.96 * radius * std::sin(angle));
    }
    profiles[9] = LC_SplinePointsData{true, false};
    profiles[9].fitTolerance = 1e-4;
    for (unsigned i = 0; i < 256; ++i) {
        const double angle = twoPi * static_cast<double>(i) / 256.0;
        const double radius = 6.5 + 0.08 * std::cos(7.0 * angle) + 0.03 * std::sin(13.0 * angle);
        profiles[9].splinePoints.emplace_back(radius * std::cos(angle),
                                              0.97 * radius * std::sin(angle));
    }

    for (std::size_t profile = 0; profile < profiles.size(); ++profile) {
        CAPTURE(profile);
        const LC_SplinePoints source{nullptr, profiles[profile]};
        REQUIRE(source.isClosed());
        REQUIRE(source.getSegmentCount() == profiles[profile].splinePoints.size());
        REQUIRE(LC_OffsetSourceGeometry::capture(source));

        const auto sourceDistance = [&source](const RS_Vector& point) {
            return source.getDistanceToPoint(point);
        };
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            for (const double distance : {0.1, 0.25, 0.5}) {
                CAPTURE(distance);
                auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                options.mode = LC_CurveOffsetMode::Trimmed;
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const Checked checked = check(result, curveOf(source), 0.0,
                                              static_cast<double>(source.getSegmentCount()), distance,
                                              -1.0, sourceDistance);
                CHECK(checked.nearestKept >= distance - 2.0 * options.tolerance.requestedGeometry);
                CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("High-count open fit splines trim to the requested signed distance",
          "[curve-offset][trim][spline-points][fit-points][open][oracle]") {
    LC_SplinePointsData data{false, false};
    data.fitTolerance = 1e-4;
    for (unsigned i = 0; i < 256; ++i) {
        const double t = static_cast<double>(i) / 255.0;
        const double x = -8.0 + 16.0 * t;
        const double y = 1.8 * std::sin(0.42 * x) + 0.24 * std::sin(1.1 * x) + 0.04 * x;
        data.splinePoints.emplace_back(x, y);
    }

    const LC_SplinePoints source{nullptr, data};
    REQUIRE_FALSE(source.isClosed());
    REQUIRE(source.getSegmentCount() == source.getData().controlPoints.size() - 2);
    REQUIRE(LC_OffsetSourceGeometry::capture(source));
    const auto sourceDistance = [&source](const RS_Vector& point) {
        return source.getDistanceToPoint(point);
    };
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        for (const double distance : {0.1, 0.25, 0.5}) {
            CAPTURE(distance);
            auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            options.mode = LC_CurveOffsetMode::Trimmed;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            const Checked checked = check(result, curveOf(source), 0.0,
                                          static_cast<double>(source.getSegmentCount()), distance,
                                          -1.0, sourceDistance);
            CHECK(checked.nearestKept >= distance - 2.0 * options.tolerance.requestedGeometry);
            CHECK(checked.worstMissing <= 2.0 * options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Trimming removes a local loop and keeps the offset around it", "[curve-offset][trim]") {
    // Inside y = x^2 at distance 1: the swallowtail between the cusps, and the
    // two stretches from the cusps to the crossing at (0, 1.25), are nearer
    // than 1 to the parabola; what remains is one curve with a corner there.
    const RS_Spline parabola = unitParabola();
    const LC_CurveOffsetGeometryResult result = trim(parabola, LC_CurveOffsetSide::Left, 1.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(result.removedIntervals == 3);
    REQUIRE(result.branches.size() == 1);
    const std::vector<LC_OffsetCubicPiece>& pieces = result.branches.front().cubicPieces;
    const double tolerance = LC_CurveOffset::makeDirectOptions(parabola, 1.0).tolerance.requestedGeometry;
    CHECK(pieces.front().bezier[0].distanceTo(RS_Vector{-2.0 + 4.0 / std::sqrt(17.0), 4.0 + 1.0 / std::sqrt(17.0)}) <
          tolerance);
    CHECK(pieces.back().bezier[3].distanceTo(RS_Vector{2.0 - 4.0 / std::sqrt(17.0), 4.0 + 1.0 / std::sqrt(17.0)}) <
          tolerance);
    const bool cornered = std::any_of(pieces.begin(), pieces.end(), [&](const LC_OffsetCubicPiece& piece) {
        return piece.bezier[3].distanceTo(RS_Vector{0.0, 1.25}) < tolerance;
    });
    CHECK(cornered);
    const Checked checked = check(result, curveOf(parabola), 0.0, 1.0, 1.0);
    CHECK(checked.nearestKept >= 1.0 - 2.0 * tolerance);
    CHECK(checked.worstMissing <= 2.0 * tolerance);

    // the outside of the bend has nothing to remove
    const LC_CurveOffsetGeometryResult outside = trim(parabola, LC_CurveOffsetSide::Right, 1.0);
    REQUIRE(outside.status == LC_CurveOffsetStatus::Ok);
    CHECK(outside.removedIntervals == 0);
    CHECK(outside.branches.size() == 1);
}

TEST_CASE("Trimming a narrow waist leaves the two lobes as separate components", "[curve-offset][trim]") {
    // A closed peanut: inside its waist the offsets of the two sides cross each
    // other, and everything between them is nearer than d to the other side.
    RS_Spline peanut(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p :
         {RS_Vector{-24, 0}, RS_Vector{-20, 12}, RS_Vector{-10, 14}, RS_Vector{-4, 4}, RS_Vector{4, 4},
          RS_Vector{10, 14}, RS_Vector{20, 12}, RS_Vector{24, 0}, RS_Vector{20, -12}, RS_Vector{10, -14},
          RS_Vector{4, -4}, RS_Vector{-4, -4}, RS_Vector{-10, -14}, RS_Vector{-20, -12}}) {
        peanut.addControlPoint(p);
    }
    peanut.setClosed(true);
    REQUIRE(peanut.validate());
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(peanut.getParameterDomain(t0, t1));
    // half the waist's width: its upper side's lowest point near x = 0
    double halfWidth = RS_MAXDOUBLE;
    for (int i = 0; i <= 4000; ++i) {
        LC_CurveJet j;
        REQUIRE(peanut.tryEvaluateJet(t0 + (t1 - t0) * i / 4000.0, LC_CurveEvaluationSide::Interior, j));
        if (std::abs(j.point.x) < 0.5 && j.point.y > 0.0) {
            halfWidth = std::min(halfWidth, j.point.y);
        }
    }
    REQUIRE(halfWidth < 8.0);
    const double d = 1.4 * halfWidth;
    // over the top from left to right, the curve turns clockwise: inside is its right
    const LC_CurveOffsetGeometryResult result = trim(peanut, LC_CurveOffsetSide::Right, d);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(result.removedIntervals > 0);
    REQUIRE(result.branches.size() == 2);
    for (const LC_OffsetBranch& lobe : result.branches) {
        // each lobe's offset is a loop of its own, on its own side of the waist
        CHECK(lobe.cubicPieces.back().bezier[3] == lobe.cubicPieces.front().bezier[0]);
    }
    const double x0 = result.branches[0].cubicPieces.front().bezier[0].x;
    const double x1 = result.branches[1].cubicPieces.front().bezier[0].x;
    CHECK(x0 * x1 < 0.0);
    const double tolerance = LC_CurveOffset::makeDirectOptions(peanut, d).tolerance.requestedGeometry;
    const Checked checked = check(result, curveOf(peanut), t0, t1, d);
    CHECK(checked.nearestKept >= d - 2.0 * tolerance);
    CHECK(checked.worstMissing <= 2.0 * tolerance);
}

TEST_CASE("Trimming fails where it cannot decide, rather than guessing", "[curve-offset][trim]") {
    // Straight arms exactly 2d apart: their offsets lie on one line, retracing
    // each other, so which parts are hidden is not a matter of sampling.
    LC_SplinePointsData keyhole(false, false);
    keyhole.useControlPoints = true;
    keyhole.controlPoints = {{-20, 0}, {-10, 0}, {0, 0},   {10, -8}, {24, -8},
                             {24, 18}, {10, 18}, {0, 10},  {-10, 10}, {-20, 10}};
    const LC_SplinePoints source(nullptr, keyhole);
    const LC_CurveOffsetGeometryResult retraced = trim(source, LC_CurveOffsetSide::Left, 5.0);
    CHECK(retraced.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(retraced.branches.empty());
    // the outer side is decidable: that the inner offsets retrace does not bear on it
    const LC_CurveOffsetGeometryResult outer = trim(source, LC_CurveOffsetSide::Right, 5.0);
    CHECK(outer.status == LC_CurveOffsetStatus::Ok);
    CHECK(outer.removedIntervals == 0);

    // a distance budget too small to decide any point is an explicit failure
    const RS_Spline parabola = unitParabola();
    LC_CurveOffsetOptions starved = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    starved.mode = LC_CurveOffsetMode::Trimmed;
    starved.maxDistanceMapBoxes = 1;
    const LC_CurveOffsetGeometryResult undecided = LC_CurveOffset::buildDirectBranches(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), starved,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(undecided.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(undecided.branches.empty());
}

TEST_CASE("A trimmed offset materializes as its kept pieces", "[curve-offset][trim]") {
    const RS_Spline parabola = unitParabola();
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    options.mode = LC_CurveOffsetMode::Trimmed;
    const LC_CurveOffsetMaterializationResult result = LC_CurveOffset::createEntities(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.entities.empty());
    for (size_t i = 1; i < result.entities.size(); ++i) {
        CHECK(result.entities[i]->getStartpoint() == result.entities[i - 1]->getEndpoint());
    }
}

TEST_CASE("An open spline that looks closed and smooth trims far from the origin too", "[curve-offset][trim]") {
    // Its offset's two free ends meet tangentially: an end contact, not one
    // whose sides can be told apart at these coordinates.
    for (const RS_Vector& shift : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e4, -2.0e4}, RS_Vector{1.0e5, -2.0e5}}) {
        LC_SplinePointsData loop(false, false);
        loop.useControlPoints = true;
        for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{10, 0}, RS_Vector{10, 10}, RS_Vector{-10, 10},
                                   RS_Vector{-10, 0}, RS_Vector{0, 0}}) {
            loop.controlPoints.push_back(p + shift);
        }
        const LC_SplinePoints source(nullptr, loop);
        for (const double d : {0.5, 1.0, 2.0}) {
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                INFO("shift " << shift.x << " distance " << d << " side " << static_cast<int>(side));
                CHECK(trim(source, side, d).status == LC_CurveOffsetStatus::Ok);
            }
        }
    }
}

TEST_CASE("An open spline whose ends coincide trims like any other", "[curve-offset][trim]") {
    // Its two end circles are the same circle: how they meet each other does
    // not bear on the offset, which only needs where it meets them.
    LC_SplinePointsData teardrop(false, false);
    teardrop.useControlPoints = true;
    teardrop.controlPoints = {{0, 0}, {20, 10}, {20, -10}, {0, 0}};
    const LC_SplinePoints source(nullptr, teardrop);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = trim(source, side, 1.0);
        CHECK(result.status == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("An outer offset trims although the inner side stalls at the same distance", "[curve-offset][trim]") {
    // The inner offset at the apex radius is the cutter the outer side is
    // trimmed against; it stalls at the centre of curvature instead of failing.
    LC_SplinePointsData arch(false, false);
    arch.useControlPoints = true;
    arch.controlPoints = {{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}};
    const LC_SplinePoints parabola(nullptr, arch);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = trim(parabola, side, 2.5);
        CHECK(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(result.branches.size() == 1);
    }
}

TEST_CASE("An offset with nothing to trim keeps its exact ends, anywhere in the plane", "[curve-offset][trim]") {
    // The half circles ahead of an open curve's ends meet its offset only at
    // the offset's own ends, tangentially; they cut nothing there.
    for (const RS_Vector& shift : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e3, -2.0e3}, RS_Vector{1.0e6, -2.0e6}}) {
        INFO("shift " << shift.x << ", " << shift.y);
        const RS_Spline source = sCurve(shift);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            const LC_CurveOffsetGeometryResult trimmed = trim(source, side, 0.5);
            REQUIRE(trimmed.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(trimmed.branches.size() == 1);
            CHECK(trimmed.removedIntervals == 0);
            const LC_CurveOffsetGeometryResult direct = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, 0.5), LC_CurveOffset::makeDirectOptions(source, 0.5),
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
            CHECK(trimmed.branches.front().cubicPieces.front().bezier[0] ==
                  direct.branches.front().cubicPieces.front().bezier[0]);
            CHECK(trimmed.branches.front().cubicPieces.back().bezier[3] ==
                  direct.branches.front().cubicPieces.back().bezier[3]);
        }
    }
}

TEST_CASE("The outer offset trims whatever the inner side does at the same distance", "[curve-offset][trim]") {
    // The inner offset is only the cutter: where it runs is evaluated exactly,
    // and its cusps and stalls near the vertex radius are no concern.
    for (const double angle : {0.0, 7.0 * M_PI / 180.0, M_PI / 6.0}) {
        RS_Spline parabola = unitParabola();
        parabola.rotate(RS_Vector{0.0, 0.0}, angle);
        for (const double d : {0.5 - 1e-9, 0.5, 0.5 + 1e-6, 0.5 + 1e-4}) {
            INFO("angle " << angle << " distance " << d);
            const LC_CurveOffsetGeometryResult result = trim(parabola, LC_CurveOffsetSide::Right, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.branches.size() == 1);
            CHECK(result.removedIntervals == 0);
        }
    }
}

TEST_CASE("Near the radius of curvature the trimmed offset is one clean curve", "[curve-offset][trim]") {
    // Around the vertex radius 0.5 the swallowtail shrinks to nothing: stalled,
    // collapsed, or kept only where it crosses itself, and its wings, nearer
    // than the distance by less than the tolerance can show, are removed.
    for (const double angle : {0.0, M_PI / 6.0}) {
        RS_Spline parabola = unitParabola();
        parabola.rotate(RS_Vector{0.0, 0.0}, angle);
        for (const double d : {0.5 * (1.0 - 1e-9), 0.5, 0.5 * (1.0 + 1e-9), 0.5 * (1.0 + 1e-7),
                               0.5 * (1.0 + 1e-5), 0.5 * (1.0 + 1e-3), 0.51}) {
            INFO("angle " << angle << " distance " << d);
            const LC_CurveOffsetGeometryResult result = trim(parabola, LC_CurveOffsetSide::Left, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.branches.size() == 1);
            const double tolerance = LC_CurveOffset::makeDirectOptions(parabola, d).tolerance.requestedGeometry;
            const Checked checked = check(result, curveOf(parabola), 0.0, 1.0, d);
            CHECK(checked.nearestKept >= d - 2.0 * tolerance);
            CHECK(checked.worstMissing <= 2.0 * tolerance);
        }
    }
}

TEST_CASE("A cusp near an open end does not take the offset before it along", "[curve-offset][trim]") {
    // The left half of y = x^2 ends at its vertex, just past which the offset
    // at 0.501 has a cusp: the reversed tail from it to the offset's end is
    // hidden, and so is the stretch before the cusp back to where the offset
    // enters the half circle ahead of the end. The rest stays.
    RS_SplineData half(2, false);
    half.controlPoints = {{-2, 4}, {-1, 0}, {0, 0}};
    half.knotslist = {0, 0, 0, 1, 1, 1};
    half.weights.assign(3, 1.0);
    const RS_Spline source(nullptr, half);
    for (const double d : {0.501, 0.5 * (1.0 + 1e-7), 0.51}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const double tolerance = LC_CurveOffset::makeDirectOptions(source, d).tolerance.requestedGeometry;
        // between the cut and the cusp the offset is hidden by less than the
        // default band, some 3e-7: only points at the distance must be kept
        const Checked checked = check(result, curveOf(source), 0.0, 1.0, d, d * (1.0 - 1e-9));
        CHECK(checked.nearestKept >= d - 2.0 * tolerance);
        CHECK(checked.worstMissing <= 2.0 * tolerance);
    }
}

TEST_CASE("A closed curve shrunk past its largest radius of curvature leaves nothing", "[curve-offset][trim]") {
    // Inside a circle-like closed curve, deeper than any radius of curvature:
    // the offset runs against the curve everywhere, so all of it is hidden.
    RS_Spline ring(nullptr, RS_SplineData(3, false));
    for (int k = 0; k < 8; ++k) {
        const double a = k * M_PI / 4.0;
        ring.addControlPoint(RS_Vector{10.0 * std::cos(a), 10.0 * std::sin(a)});
    }
    ring.setClosed(true);
    const LC_CurveOffsetGeometryResult result = trim(ring, LC_CurveOffsetSide::Left, 20.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(result.branches.empty());
}

namespace {

/** A degree-1 spline through the points: a polyline, open or closed. */
RS_Spline polylineSpline(const std::vector<RS_Vector>& points, const bool closed = false) {
    if (closed) {
        RS_Spline spline(nullptr, RS_SplineData(1, false));
        for (const RS_Vector& p : points) {
            spline.addControlPoint(p);
        }
        spline.setClosed(true);
        return spline;
    }
    RS_SplineData data(1, false);
    data.controlPoints = points;
    data.knotslist = {0.0};
    for (size_t i = 0; i < points.size(); ++i) {
        data.knotslist.push_back(static_cast<double>(i));
    }
    data.knotslist.push_back(static_cast<double>(points.size() - 1));
    data.weights.assign(points.size(), 1.0);
    return RS_Spline(nullptr, data);
}

/** The chain of a one-branch result as its piece ends, and whether any piece is an arc. */
std::vector<RS_Vector> corners(const LC_OffsetBranch& branch, bool& arcs) {
    std::vector<RS_Vector> points{branch.cubicPieces.front().bezier[0]};
    arcs = false;
    for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
        points.push_back(piece.bezier[3]);
        arcs = arcs || piece.provenance.arcCentre.valid;
    }
    return points;
}

bool passesThrough(const std::vector<RS_Vector>& points, const RS_Vector& p, const double tolerance) {
    return std::any_of(points.begin(), points.end(), [&](const RS_Vector& v) { return v.distanceTo(p) <= tolerance; });
}

double domainEnd(const RS_Spline& spline) {
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    return t1;
}

LC_CurveOffsetMaterializationResult trimPolyline(
    const RS_Polyline& source, LC_CurveOffsetSide side, double d,
    LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget(), bool miter = false) {
    return LC_CurveOffsetInternal::createTrimmedPolylines(
        source, LC_CurveOffset::makeSideRequest(side, d), LC_CurveOffset::makeOffsetOptions(source, d), budget, miter);
}

std::vector<LC_OffsetSegment> mitered(const RS_Polyline& source, LC_CurveOffsetSide side = LC_CurveOffsetSide::Right) {
    const auto result = trimPolyline(source, side, 1., LC_CurveOffset::makeDirectSourceBudget(), true);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    const auto* offset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
    REQUIRE(offset);
    CHECK(offset->isClosed() == source.isClosed());
    CHECK(result.usage.deepEntities == offset->size());
    const auto chain = storedSegments(*offset);
    REQUIRE_FALSE(chain.empty());
    CHECK(offset->getEndpoint().distanceTo(offset->isClosed() ? chain.back().a : chain.back().b) < 1e-6);
    const auto input = storedSegments(source);
    for (const auto& s : chain)
        for (const auto& t : input) CHECK(segmentDistance(s, t) >= 1. - 1e-6);
    return chain;
}

} // namespace

TEST_CASE("Miter extends one or both ends of each shifted line, including at the seam",
          "[curve-offset][trim][polyline][exact][miter]") {
    const bool closed = GENERATE(false, true);
    const bool reverse = GENERATE(false, true);
    const double coordinate = GENERATE(0., 1e9);
    CAPTURE(closed, reverse, coordinate);
    const RS_Vector origin{coordinate, -coordinate};
    std::vector<RS_Vector> points{{0, 10}, {0, 0}, {10, 0}};
    if (closed) points.emplace_back(10, 10);
    if (reverse) std::reverse(points.begin(), points.end());
    RS_Polyline source;
    for (const auto& p : points) source.addVertex(origin + p.rotated(.37));
    source.setClosed(closed);
    source.endPolyline();
    const auto outside = reverse ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    const auto sharp = mitered(source, outside);
    REQUIRE(sharp.size() == (closed ? 4 : 2));
    CHECK(std::all_of(sharp.begin(), sharp.end(), [](const auto& s) { return !s.arc; }));
    CHECK(std::any_of(sharp.begin(), sharp.end(), [&](const auto& s) {
        return s.b.distanceTo(origin + RS_Vector{-1, -1}.rotated(.37)) < 1e-6;
    }));
    if (closed) {
        CHECK(std::abs(signedArea(sharp)) == Approx(144.0));
        const auto rounded = trimPolyline(source, outside, 1.0);
        REQUIRE(rounded.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(rounded.entities.size() == 1);
        const auto* ring = dynamic_cast<const RS_Polyline*>(rounded.entities.front().get());
        REQUIRE(ring);
        CHECK(std::abs(signedArea(storedSegments(*ring))) == Approx(140.0 + M_PI));
    }
}

TEST_CASE("Miter limit uses vertex distance and falls back to an exact round corner",
          "[curve-offset][trim][polyline][exact][miter]") {
    const double ratio = GENERATE(1.000001, 3.99, 4., 4.000005, 4.01, 100.);
    const double coordinate = GENERATE(0., 1e9);
    const double rotation = GENERATE(0., .37, 2.87);
    CAPTURE(ratio, coordinate, rotation);
    const RS_Vector corner{coordinate, -coordinate};
    const auto angle = 2.0 * std::acos(1.0 / ratio);
    RS_Polyline source;
    source.addVertex(corner + RS_Vector{-10, 0}.rotated(rotation));
    source.addVertex(corner);
    source.addVertex(corner + RS_Vector{10, 0}.rotated(rotation + angle));
    source.endPolyline();
    const auto chain = mitered(source);
    if (ratio <= 4.) {
        REQUIRE(chain.size() == 2);
        CHECK(chain.front().b.distanceTo(corner) == Approx(ratio).margin(1e-6));
    } else {
        REQUIRE(chain.size() == 3);
        CHECK(chain[1].arc);
        CHECK(chain[1].radius == Approx(1.));
        CHECK(chain[1].sweep == Approx(angle));
    }
}

TEST_CASE("Miter extends circular supports to the nearer directed intersection",
          "[curve-offset][trim][polyline][exact][miter][bulge]") {
    const bool lens = GENERATE(false, true);
    const double coordinate = GENERATE(0., 1e9);
    const RS_Vector origin{coordinate, -coordinate};
    const double angle = GENERATE(0., .37);
    const auto point = [&](const RS_Vector& p) { return origin + p.rotated(angle); };
    CAPTURE(lens, coordinate, angle);
    const double quarter = std::tan(M_PI / 8.0);
    RS_Polyline source;
    source.addVertex(point({0, lens ? 4.0 : 0.0}), lens ? quarter : 0.0);
    source.addVertex(point({4, 0}), quarter);
    if (!lens) source.addVertex(point({0, 4}));
    source.setClosed(lens);
    source.endPolyline();
    const auto chain = mitered(source);
    REQUIRE(chain.size() == 2);
    const RS_Vector tip = lens ? RS_Vector{2 + std::sqrt(8.5), 2 - std::sqrt(8.5)} :
                                 RS_Vector{std::sqrt(24.), -1};
    CHECK(std::any_of(chain.begin(), chain.end(), [&](const auto& s) { return s.b.distanceTo(point(tip)) < 1e-6; }));
    CHECK(std::count_if(chain.begin(), chain.end(), [](const auto& s) { return s.arc; }) == (lens ? 2 : 1));
    for (const auto& s : chain) {
        if (!s.arc) continue;
        CHECK(s.radius == Approx(5.));
        CHECK(s.sweep > M_PI_2);
        CHECK(s.sweep < M_PI);
    }
}

TEST_CASE("Unsafe extensions preserve just the affected round joins", "[curve-offset][trim][polyline][exact][miter]") {
    RS_Polyline source;
    SECTION("no sharp substitute for an ambiguous reversal") {
        source.addVertex({0, 0});
        source.addVertex({4, 0}, -std::tan(M_PI / 8.));
        source.addVertex({0, 4});
        source.endPolyline();
        for (bool miter : {false, true}) {
            const auto result = trimPolyline(source, LC_CurveOffsetSide::Right, 1.0,
                                             LC_CurveOffset::makeDirectSourceBudget(), miter);
            CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
            CHECK(result.entities.empty());
        }
    }
    SECTION("tip too close to the opposite end of the source") {
        for (const auto& p : std::array<RS_Vector, 6>{{{-1.55, -1.55}, {-5, -5}, {-5, 10}, {0, 10}, {0, 0}, {10, 0}}})
            source.addVertex(p);
        source.endPolyline();
        const auto chain = mitered(source);
        REQUIRE(chain.size() == 6);
        CHECK(chain[4].arc);
        CHECK(chain[4].centre.distanceTo({0, 0}) < 1e-8);
    }
    SECTION("two mutually crossing tips and an independent corner") {
        std::vector<RS_Vector> points{{-1.8, -12}, {-1.8, -1.8}, {-12, -1.8}, {-12, 10}, {-4, 10},
                                      {-4, 7}, {0, 7}, {0, 0}, {10, 0}, {10, -12}};
        const int seam = GENERATE(0, 1, 7);
        const bool reverse = GENERATE(false, true);
        CAPTURE(seam, reverse);
        std::rotate(points.begin(), points.begin() + seam, points.end());
        if (reverse) std::reverse(points.begin() + 1, points.end());
        for (const auto& p : points) source.addVertex(p);
        source.setClosed(true);
        source.endPolyline();
        const auto chain = mitered(source, reverse ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right);
        REQUIRE(chain.size() == 12);
        for (const auto& p : {RS_Vector{0, 0}, RS_Vector{-1.8, -1.8}})
            CHECK(std::any_of(chain.begin(), chain.end(), [&](const auto& s) {
                return s.arc && s.centre.distanceTo(p) < 1e-8;
            }));
        CHECK(std::any_of(chain.begin(), chain.end(), [](const auto& s) { return s.b.distanceTo({-5, 6}) < 1e-8; }));
    }
}

TEST_CASE("Clipped straight miters respect direction, clearance and work limits",
          "[curve-offset][trim][polyline][exact][miter][3500]") {
    const bool reverse = GENERATE(false, true);
    const double coordinate = GENERATE(0., 1e9);
    const RS_Vector origin{coordinate, -coordinate};
    CAPTURE(reverse, coordinate);
    const auto side = reverse ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    RS_Polyline source;
    const auto make = [&](std::vector<RS_Vector> points) {
        if (reverse) std::reverse(points.begin(), points.end());
        for (const auto& point : points) source.addVertex(origin + point.rotated(.37));
        source.endPolyline();
    };
    SECTION("two consecutive inversions cannot be resolved in traversal order") {
        make({{0, 0}, {4, 0}, {4.5, 1}, {5, 0}, {6, -.5}, {10, 1}});
        const auto chain = mitered(source, side);
        CHECK(std::any_of(chain.begin(), chain.end(), [](const auto& s) { return s.arc; }));
    }
    SECTION("one collinear continuation and one collapsed interior line") {
        const double d = 107.056;
        make({{0, 0}, {50, 20}, {90, 0}, {110, 10}, {120, 0}, {125, 20}, {130, 40}});
        const auto round = trimPolyline(source, side, d);
        REQUIRE(round.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(round.entities.size() == 1);
        const auto rounded = storedSegments(static_cast<const RS_Polyline&>(*round.entities.front()));
        CHECK(std::any_of(rounded.begin(), rounded.end(), [](const auto& s) { return s.arc; }));
        auto options = LC_CurveOffset::makeOffsetOptions(source, d);
        const auto run = [&] {
            return LC_CurveOffsetInternal::createTrimmedPolylines(source, LC_CurveOffset::makeSideRequest(side, d),
                options, LC_CurveOffset::makeDirectSourceBudget(), true);
        };
        const auto full = run();
        REQUIRE(full.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(full.entities.size() == 1);
        const auto chain = storedSegments(static_cast<const RS_Polyline&>(*full.entities.front()));
        REQUIRE(chain.size() == 5);
        for (const auto& s : chain) {
            CHECK_FALSE(s.arc);
            for (const auto& t : storedSegments(source)) CHECK(segmentDistance(s, t) >= d - 2e-6);
        }
        const auto& work = full.intersectionDiagnostics.work;
        REQUIRE(work.refinementBoxPairs == 6);
        options.maxIntersectionPairs = work.totalBoxPairs - 1;
        const auto limited = run();
        CHECK(limited.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(limited.entities.empty());
    }
}

TEST_CASE("Two short-span miters charge both checks and just the stored leaves",
          "[curve-offset][trim][polyline][exact][miter][limits]") {
    RS_Polyline source;
    for (const auto& p : std::array<RS_Vector, 4>{{{0, 8}, {0, 0}, {.01, 0}, {.01, 8}}}) source.addVertex(p);
    source.endPolyline();
    auto options = LC_CurveOffset::makeOffsetOptions(source, 1.);
    const auto run = [&] {
        return LC_CurveOffsetInternal::createTrimmedPolylines(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, 1.), options, {1024, 1, 3}, true);
    };
    const auto full = run();
    REQUIRE(full.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(full.usage.deepEntities == 3);
    const auto& work = full.intersectionDiagnostics.work;
    REQUIRE(work.refinementBoxPairs == 2);
    CHECK(work.totalBoxPairs == work.candidateBoxPairs + work.refinementBoxPairs);
    options.maxIntersectionPairs = work.totalBoxPairs - 1;
    const auto limited = run();
    CHECK(limited.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(limited.intersectionDiagnostics.work.totalBoxPairs == options.maxIntersectionPairs);
    CHECK(limited.usage.deepEntities == 0);
    CHECK(limited.entities.empty());
}

TEST_CASE("Exact trimming orients reversed corner children read-only in either drawing frame",
          "[curve-offset][trim][polyline][exact]") {
    const auto origin = GENERATE(RS_Vector{0, 0}, RS_Vector{1e9, 1e9});
    const bool reverseFirst = GENERATE(false, true);
    CAPTURE(origin, reverseFirst);
    const auto point = [&](double x, double y) { return origin + RS_Vector{x, y}; };
    RS_Polyline source;
    source.addVertex(point(0, 0));
    source.addVertex(point(10, 0));
    source.addVertex(point(10, 10));
    source.endPolyline();
    REQUIRE(source.count() == 2);
    if (reverseFirst) source.entityAt(0)->revertDirection();
    source.entityAt(1)->revertDirection();
    for (const bool outer : {false, true}) {
        CAPTURE(outer);
        const auto side = outer ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
        const auto result = trimPolyline(source, side, 1.0);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.entities.size() == 1);
        const auto* offset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
        REQUIRE(offset);
        CHECK_FALSE(offset->isClosed());
        const auto segments = storedSegments(*offset);
        REQUIRE(segments.size() == (outer ? 3 : 2));
        CHECK_FALSE(segments.front().arc);
        CHECK_FALSE(segments.back().arc);
        CHECK(offset->getStartpoint() == point(0, outer ? -1 : 1));
        CHECK(offset->getEndpoint() == point(outer ? 11 : 9, 10));
        CHECK(segments.front().a.distanceTo(offset->getStartpoint()) < 1e-8);
        CHECK(segments.back().b.distanceTo(offset->getEndpoint()) < 1e-8);
        CHECK(segments.front().b.distanceTo(segments[1].a) < 1e-8);
        if (outer) {
            const auto& join = segments[1];
            REQUIRE(join.arc);
            CHECK(join.a.distanceTo(point(10, -1)) < 1e-8);
            CHECK(join.b.distanceTo(point(11, 0)) < 1e-8);
            CHECK(join.b.distanceTo(segments.back().a) < 1e-8);
            CHECK(join.centre.distanceTo(point(10, 0)) < 1e-8);
            CHECK(join.radius == Approx(1.0));
            CHECK(join.sweep == Approx(M_PI_2));
        } else {
            CHECK(segments[1].a.distanceTo(point(9, 1)) < 1e-8);
        }
        CHECK(source.entityAt(0)->getStartpoint() == point(reverseFirst ? 10 : 0, 0));
        CHECK(source.entityAt(1)->getStartpoint().distanceTo(point(10, 10)) == 0.0);
        CHECK(source.entityAt(1)->getEndpoint().distanceTo(point(10, 0)) == 0.0);
    }
    const auto invalid = trimPolyline(source, static_cast<LC_CurveOffsetSide>(-1), 1.0);
    CHECK(invalid.status == LC_CurveOffsetStatus::InvalidRequest);
    CHECK(invalid.entities.empty());
}

TEST_CASE("Exact trimming rejects broken polyline paths without publishing a partial chain",
          "[curve-offset][trim][polyline][exact]") {
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({10, 0});
    source.addVertex({10, 10});
    source.endPolyline();
    auto* line = dynamic_cast<RS_Line*>(source.entityAt(1));
    REQUIRE(line);
    SECTION("gap") { line->moveStartpoint({10, 1}); }
    SECTION("repeated vertex") { line->moveStartpoint(line->getEndpoint()); }
    SECTION("missing closing segment") { source.setClosed(true); }
    SECTION("overlapping path") { line->moveEndpoint({5, 0}); }
    const auto result = trimPolyline(source, LC_CurveOffsetSide::Left, 1.0);
    CHECK(result.status != LC_CurveOffsetStatus::Ok);
    CHECK(result.entities.empty());
}

TEST_CASE("Exact trimming retains two semicircles but refuses an arc wrap",
          "[curve-offset][trim][polyline][exact][bulge]") {
    RS_Polyline source;
    SECTION("M-P11 circle") {
        const double sign = GENERATE(-1., 1.);
        const auto inward = sign > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
        const auto outward = sign > 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
        source.addVertex({0, 0}, sign);
        source.addVertex({4, 0}, sign);
        source.setClosed(true);
        source.endPolyline();
        const double inset = GENERATE(1., 1.9999);
        const auto result = trimPolyline(source, inward, inset);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.entities.size() == 1);
        const auto* circle = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
        REQUIRE(circle);
        CHECK(circle->isClosed());
        const auto arcs = storedSegments(*circle);
        REQUIRE(arcs.size() == 2);
        CHECK(circle->getEndpoint().distanceTo(arcs.back().a) < 1e-8);
        CHECK(arcs[0].b.distanceTo(arcs[1].a) < 1e-8);
        CHECK(arcs[1].b.distanceTo(arcs[0].a) < 1e-8);
        for (const auto& arc : arcs) {
            REQUIRE(arc.arc);
            CHECK(arc.centre.distanceTo({2, 0}) < 1e-8);
            CHECK(arc.radius == Approx(2.0 - inset));
            CHECK(arc.sweep == Approx(sign * M_PI));
        }
        const auto grown = trimPolyline(source, outward, 2.0);
        REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
        CHECK(grown.entities.size() == 1);
        for (double distance : {2.0, 3.0}) {
            const auto vanished = trimPolyline(source, inward, distance);
            CHECK(vanished.status == LC_CurveOffsetStatus::Ok);
            CHECK(vanished.entities.empty());
        }
    }
    SECTION("M-P5 semicircle between two parallel lines") {
        const bool reverse = GENERATE(false, true);
        const double y = reverse ? 4.0 : 0.0;
        const auto inward = reverse ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
        const auto outward = reverse ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
        source.addVertex({0, y});
        source.addVertex({4, y}, reverse ? -1.0 : 1.0);
        source.addVertex({4, 4 - y});
        source.addVertex({0, 4 - y});
        source.endPolyline();
        for (double d : {2., 2.0000001}) {
            const auto result = trimPolyline(source, inward, d);
            CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
            CHECK(result.entities.empty());
        }
        const auto picked = LC_CurveOffsetInternal::createTrimmedPolylines(
            source, LC_CurveOffset::makeDirectionRequest({4.5, 2}, 2.), LC_CurveOffset::makeOffsetOptions(source, 2.),
            LC_CurveOffset::makeDirectSourceBudget(), true);
        CHECK(picked.status == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(picked.entities.empty());
        CHECK(trimPolyline(source, inward, 1.999999).entities.size() == 1);
        CHECK(trimPolyline(source, outward, 2.).entities.size() == 1);
        const auto gone = trimPolyline(source, inward, 3.);
        CHECK(gone.status == LC_CurveOffsetStatus::Ok);
        CHECK(gone.entities.empty());
    }
}

TEST_CASE("Exact arc clearance is independent of a distant drawing origin",
          "[curve-offset][trim][polyline][exact][bulge]") {
    const double coordinate = GENERATE(0.0, 1e9);
    const bool tangents = GENERATE(false, true);
    CAPTURE(coordinate, tangents);
    const RS_Vector centre{coordinate, coordinate};
    constexpr double distance = 0x1p-13;
    RS_Polyline source;
    if (tangents) source.addVertex(centre + RS_Vector{-4, 4});
    source.addVertex(centre + RS_Vector{-4, 0}, 1.0);
    source.addVertex(centre + RS_Vector{4, 0});
    if (tangents) source.addVertex(centre + RS_Vector{4, 4});
    source.endPolyline();
    const auto result = trimPolyline(source, LC_CurveOffsetSide::Left, distance);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    const auto* offset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
    REQUIRE(offset);
    const auto segments = storedSegments(*offset);
    REQUIRE(segments.size() == (tangents ? 3 : 1));
    const auto& arc = segments[tangents ? 1 : 0];
    REQUIRE(arc.arc);
    CHECK(arc.centre.distanceTo(centre) < 1e-12);
    CHECK(arc.radius == Approx(4.0 - distance));
    CHECK(arc.sweep == Approx(M_PI));
    if (tangents) {
        CHECK(segments.front().b.distanceTo(arc.a) < 1e-12);
        CHECK(segments.back().a.distanceTo(arc.b) < 1e-12);
    }
}

TEST_CASE("Exact line reconstruction accounts for the last sample and box pair",
          "[curve-offset][trim][polyline][exact][limits]") {
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({10, 0});
    source.endPolyline();
    auto options = LC_CurveOffset::makeOffsetOptions(source, 1.0);
    options.maxIntersectionPairs = 1;
    const auto run = [&] {
        return LC_CurveOffsetInternal::createTrimmedPolylines(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options, {1, 1, 1});
    };
    options.maxSamples = 4; // Two for validation and two for reconstruction.
    const auto full = run();
    REQUIRE(full.status == LC_CurveOffsetStatus::Ok);
    CHECK(full.entities.size() == 1);
    CHECK(full.sampleUnits == options.maxSamples);
    CHECK(full.intersectionDiagnostics.work.totalBoxPairs == options.maxIntersectionPairs);
    --options.maxSamples;
    const auto refused = run();
    CHECK(refused.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(refused.sampleUnits == options.maxSamples + 1);
    CHECK(refused.entities.empty());
    CHECK(refused.usage.outputEntities == 0);
}

TEST_CASE("Exact trimming distinguishes total erosion from overlapping open offsets",
          "[curve-offset][trim][polyline][exact]") {
    const bool closed = GENERATE(false, true);
    const double height = closed ? 4.0 : 1.0;
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({10, 0});
    source.addVertex({10, height});
    source.addVertex({0, height});
    source.setClosed(closed);
    source.endPolyline();
    for (const double distance : (closed ? std::array{1., 2., 3.} : std::array{.4, .5, .6})) {
        CAPTURE(closed, distance);
        const auto result = trimPolyline(source, LC_CurveOffsetSide::Left, distance);
        if (!closed && distance == .5) {
            CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
        } else {
            CHECK(result.status == LC_CurveOffsetStatus::Ok);
        }
        REQUIRE(result.entities.size() == (distance < height * .5 ? 1u : 0u));
        if (result.entities.empty()) continue;
        const auto* inset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
        REQUIRE(inset);
        CHECK(inset->isClosed() == closed);
        const auto lines = storedSegments(*inset);
        REQUIRE(lines.size() == (closed ? 4u : 3u));
        if (closed) CHECK(signedArea(lines) == Approx(16.0));
        else {
            CHECK(lines.front().a.distanceTo({0, .4}) < 1e-8);
            CHECK(lines.back().b.distanceTo({0, .6}) < 1e-8);
        }
    }
}

TEST_CASE("A clockwise rectangle retains positive width just before collapse",
          "[curve-offset][trim][polyline][exact]") {
    RS_Polyline ring;
    for (const auto& p : std::array<RS_Vector, 4>{{{0, 0}, {0, 4}, {10, 4}, {10, 0}}})
        ring.addVertex(p.rotated(.37));
    ring.setClosed(true);
    ring.endPolyline();
    const auto inset = trimPolyline(ring, LC_CurveOffsetSide::Right, 1.99);
    REQUIRE(inset.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(inset.entities.size() == 1);
    const auto* thin = dynamic_cast<const RS_Polyline*>(inset.entities.front().get());
    REQUIRE(thin);
    CHECK(signedArea(storedSegments(*thin)) == Approx(-6.02 * .02));
    const auto collapsed = trimPolyline(ring, LC_CurveOffsetSide::Right, 2.0);
    CHECK(collapsed.status == LC_CurveOffsetStatus::Ok);
    CHECK(collapsed.entities.empty());
    const auto grown = trimPolyline(ring, LC_CurveOffsetSide::Left, 2.0);
    CHECK(grown.status == LC_CurveOffsetStatus::Ok);
    CHECK(grown.entities.size() == 1);
}

TEST_CASE("A trimmed polyline keeps both lobes and both clipped neck arcs across the seam",
          "[curve-offset][trim][polyline][exact][components]") {
    // M-P6. A clearance check alone would accept either lobe without the other.
    std::vector<RS_Vector> vertices{{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5},
                                    {8, 0}, {12, 0}, {12, 4}, {8, 4},
                                    {8, 2.5}, {4, 2.5}, {4, 4}, {0, 4}};
    constexpr double d = 0.6;
    const double tip = 4.0 - std::sqrt(d * d - 0.25);
    const std::array<RS_Vector, 7> lobe{{{d, d}, {4 - d, d}, {4 - d, 1.5}, {tip, 2},
                                       {4 - d, 2.5}, {4 - d, 4 - d}, {d, 4 - d}}};
    const bool reverse = GENERATE(false, true);
    const int seam = GENERATE(0, 2);
    const double angle = GENERATE(0.0, 0.37);
    const double coordinate = GENERATE(0.0, 1e9);
    CAPTURE(reverse, seam, angle, coordinate);
    const RS_Vector origin{coordinate, -coordinate};
    const double tolerance = coordinate == 0.0 ? 1e-7 : 2e-6;
    RS_Polyline source;
    std::rotate(vertices.begin(), vertices.begin() + seam, vertices.end());
    if (reverse) std::reverse(vertices.begin() + 1, vertices.end());
    for (const RS_Vector& p : vertices) source.addVertex(origin + p.rotated(angle));
    source.setClosed(true);
    source.endPolyline();
    const auto side = reverse ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
    const bool miter = GENERATE(false, true);
    CAPTURE(miter);
    const auto result = trimPolyline(source, side, d, LC_CurveOffset::makeDirectSourceBudget(), miter);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 2);
    CHECK(result.usage.outputEntities == 2);
    CHECK(result.usage.deepEntities == 14);
    int rightCount = 0;
    for (const auto& entity : result.entities) {
        const auto* polyline = dynamic_cast<const RS_Polyline*>(entity.get());
        REQUIRE(polyline);
        CHECK(polyline->getParent() == nullptr);
        CHECK(polyline->isClosed());
        auto chain = storedSegments(*polyline);
        REQUIRE(chain.size() == lobe.size());
        CHECK((reverse ? -1.0 : 1.0) * signedArea(chain) > 0.0);
        const bool right = (chain.front().a - origin).rotated(-angle).x > 6.0;
        rightCount += right;
        // Reflect the expected vertices, accounting for the resulting change in winding.
        const auto expected = [&](RS_Vector p) {
            if (right) p.x = 12.0 - p.x;
            return origin + p.rotated(angle);
        };
        if (right != reverse) {
            std::reverse(chain.begin(), chain.end());
            for (auto& segment : chain) segment = segment.reversed();
        }
        const auto first = std::find_if(chain.begin(), chain.end(), [&](const auto& segment) {
            return segment.a.distanceTo(expected(lobe.front())) < tolerance;
        });
        REQUIRE(first != chain.end());
        std::rotate(chain.begin(), first, chain.end());
        for (std::size_t i = 0; i < chain.size(); ++i) {
            CAPTURE(right, i);
            const auto& segment = chain[i];
            CHECK(segment.a.distanceTo(expected(lobe[i])) < tolerance);
            CHECK(segment.b.distanceTo(expected(lobe[(i + 1) % lobe.size()])) < tolerance);
            REQUIRE(segment.arc == (i == 2 || i == 3));
            if (segment.arc) {
                CHECK(segment.centre.distanceTo(expected({4, i == 2 ? 1.5 : 2.5})) < tolerance);
                CHECK(segment.radius == Approx(d).margin(tolerance));
                CHECK(segment.sweep == Approx((right ? 1.0 : -1.0) * std::asin(0.5 / d)).margin(tolerance));
            }
        }
    }
    CHECK(rightCount == 1);
    if (!reverse && seam == 0 && coordinate == 0.0 && angle == 0.0) {
        auto budget = LC_CurveOffset::makeDirectSourceBudget();
        budget.maxOutputEntities = 2;
        const auto pair = trimPolyline(source, side, d, budget, miter);
        CHECK(pair.status == LC_CurveOffsetStatus::Ok);
        CHECK(pair.entities.size() == 2);
        budget.maxDeepEntities = 13;
        const auto limited = trimPolyline(source, side, d, budget, miter);
        CHECK(limited.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(limited.entities.empty());
    }
}

TEST_CASE("A polyline spline offsets like a polyline: trimmed where it turns in, rounded where it turns out",
          "[curve-offset][trim][kink]") {
    // The research's reference cases (§6.2); a corner that turns away from the
    // offset gets an arc of radius d about it, as a round-joined buffer does.
    struct Case {
        const char* name;
        std::vector<RS_Vector> points;
        LC_CurveOffsetSide side;
        double d;
        RS_Vector first;
        RS_Vector last;
        std::vector<RS_Vector> through;
        bool rounded;
    };
    const std::vector<Case> cases{
        {"convex L", {{0, 0}, {10, 0}, {10, 10}}, LC_CurveOffsetSide::Right, 1.0, {0, -1}, {11, 10},
         {{10, -1}, {11, 0}}, true},
        {"concave L", {{0, 0}, {10, 0}, {10, 10}}, LC_CurveOffsetSide::Left, 1.0, {0, 1}, {9, 10}, {{9, 1}}, false},
        {"acute inside", {{0, 0}, {10, 0}, {5, 10}}, LC_CurveOffsetSide::Left, 1.0, {0, 1}, {4.105572809, 9.552786405},
         {{8.381966011, 1}}, false},
        {"chamfer vanishes", {{0, 0}, {10, 0}, {11, 1}, {11, 10}}, LC_CurveOffsetSide::Left, 2.0, {0, 2}, {9, 10},
         {{9, 2}}, false},
        {"hairpin", {{0, 0}, {10, 0}, {0, 0.5}}, LC_CurveOffsetSide::Right, 1.0, {0, -1}, {0.049937695, 1.498752},
         {{10, -1}}, true},
    };
    for (const Case& c : cases) {
        INFO(c.name);
        const RS_Spline source = polylineSpline(c.points);
        const LC_CurveOffsetGeometryResult result = trim(source, c.side, c.d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const double tolerance = LC_CurveOffset::makeDirectOptions(source, c.d).tolerance.requestedGeometry;
        bool arcs = false;
        const std::vector<RS_Vector> points = corners(result.branches.front(), arcs);
        CHECK(points.front().distanceTo(c.first) <= 1e-6);
        CHECK(points.back().distanceTo(c.last) <= 1e-6);
        for (const RS_Vector& p : c.through) {
            CHECK(passesThrough(points, p, 2.0 * tolerance));
        }
        CHECK(arcs == c.rounded);
        const Checked checked = check(result, curveOf(source), 0.0, domainEnd(source), c.d);
        CHECK(checked.nearestKept >= c.d - 2.0 * tolerance);
        CHECK(checked.worstMissing <= 2.0 * tolerance);
    }
}

TEST_CASE("The overlap at a slight inward corner is cut, although by less than the tolerance can see",
          "[curve-offset][trim][kink]") {
    // Turning 0.005 rad towards the offset: the two sides' offsets overlap by
    // about 0.0025, nearer to the source than the distance by some 3e-6 at most,
    // but they end at the corner, which the offset cannot run on through.
    const RS_Spline source = polylineSpline({{0, 0}, {10, 0}, {20, 0.05}});
    const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, 1.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() == 1);
    const double tolerance = LC_CurveOffset::makeDirectOptions(source, 1.0).tolerance.requestedGeometry;
    const Checked checked = check(result, curveOf(source), 0.0, domainEnd(source), 1.0);
    CHECK(checked.nearestKept >= 1.0 - 2.0 * tolerance);
    CHECK(checked.worstMissing <= 2.0 * tolerance);
}

TEST_CASE("A polyline spline that turns back on itself is refused, at once", "[curve-offset][trim][kink]") {
    // (0,0) -> (10,0) -> (5,0): its two sides' offsets run along each other,
    // exactly the distance from both, which trimming cannot resolve; AutoCAD
    // refuses such a source too. Its Direct offset is rounded at the turn.
    const RS_Spline source = polylineSpline({{0, 0}, {10, 0}, {5, 0}});
    const auto started = std::chrono::steady_clock::now();
    const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, 1.0);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(seconds < 1.0);

    const LC_CurveOffsetGeometryResult direct = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0),
        LC_CurveOffset::makeDirectOptions(source, 1.0), LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(direct.branches.size() == 1);
    bool arcs = false;
    const std::vector<RS_Vector> points = corners(direct.branches.front(), arcs);
    CHECK(arcs);
    CHECK(points.front().distanceTo(RS_Vector{0, 1}) <= 1e-9);
    CHECK(points.back().distanceTo(RS_Vector{5, -1}) <= 1e-9);
}

TEST_CASE("A polyline spline shrunk past its width leaves nothing", "[curve-offset][trim][kink]") {
    // an open U inwards by twice its width, and a 10 x 4 rectangle by 3 or 2 and a hair
    const LC_CurveOffsetGeometryResult u =
        trim(polylineSpline({{0, 0}, {10, 0}, {10, 1}, {0, 1}}), LC_CurveOffsetSide::Left, 2.0);
    REQUIRE(u.status == LC_CurveOffsetStatus::Ok);
    CHECK(u.branches.empty());
    const RS_Spline rectangle = polylineSpline({{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
    for (const double d : {3.0, 2.5}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult shrunk = trim(rectangle, LC_CurveOffsetSide::Left, d);
        REQUIRE(shrunk.status == LC_CurveOffsetStatus::Ok);
        CHECK(shrunk.branches.empty());
    }
}

TEST_CASE("A closed polyline spline shrinks with sharp corners and grows with round ones", "[curve-offset][trim][kink]") {
    const RS_Spline rectangle = polylineSpline({{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
    const LC_CurveOffsetGeometryResult shrunk = trim(rectangle, LC_CurveOffsetSide::Left, 1.0);
    REQUIRE(shrunk.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(shrunk.branches.size() == 1);
    CHECK(shrunk.branches.front().closed);
    const double tolerance = LC_CurveOffset::makeDirectOptions(rectangle, 1.0).tolerance.requestedGeometry;
    bool arcs = false;
    const std::vector<RS_Vector> inner = corners(shrunk.branches.front(), arcs);
    CHECK_FALSE(arcs);
    for (const RS_Vector& p : {RS_Vector{1, 1}, RS_Vector{9, 1}, RS_Vector{9, 3}, RS_Vector{1, 3}}) {
        CHECK(passesThrough(inner, p, 2.0 * tolerance));
    }

    const LC_CurveOffsetGeometryResult grown = trim(rectangle, LC_CurveOffsetSide::Right, 1.0);
    REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(grown.branches.size() == 1);
    CHECK(grown.branches.front().closed);
    const std::vector<RS_Vector> outer = corners(grown.branches.front(), arcs);
    CHECK(arcs);
    for (const RS_Vector& p : {RS_Vector{0, -1}, RS_Vector{10, -1}, RS_Vector{11, 0}, RS_Vector{11, 4},
                               RS_Vector{10, 5}, RS_Vector{0, 5}, RS_Vector{-1, 4}, RS_Vector{-1, 0}}) {
        CHECK(passesThrough(outer, p, 2.0 * tolerance));
    }
    const Checked checked = check(grown, curveOf(rectangle), 0.0, domainEnd(rectangle), 1.0);
    CHECK(checked.nearestKept >= 1.0 - 2.0 * tolerance);
}

TEST_CASE("A slot narrower than twice the distance is bridged by the grown outline", "[curve-offset][trim][kink]") {
    // Round corners about the notch's top corners meet above it.
    const RS_Spline slot =
        polylineSpline({{0, 0}, {20, 0}, {20, 10}, {11, 10}, {11, 4}, {9, 4}, {9, 10}, {0, 10}}, true);
    const LC_CurveOffsetGeometryResult grown = trim(slot, LC_CurveOffsetSide::Right, 2.0);
    REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(grown.branches.size() == 1);
    CHECK(grown.branches.front().closed);
    const double tolerance = LC_CurveOffset::makeDirectOptions(slot, 2.0).tolerance.requestedGeometry;
    bool arcs = false;
    const std::vector<RS_Vector> outline = corners(grown.branches.front(), arcs);
    // the two arcs about (9, 10) and (11, 10) cross above the notch's middle
    CHECK(passesThrough(outline, RS_Vector{10.0, 10.0 + std::sqrt(3.0)}, 2.0 * tolerance));
    for (const RS_Vector& p : outline) {
        CHECK(p.x >= -2.0 - tolerance);
        CHECK(p.x <= 22.0 + tolerance);
        CHECK(p.y >= -2.0 - tolerance);
        CHECK(p.y <= 12.0 + tolerance);
    }
    const Checked checked = check(grown, curveOf(slot), 0.0, domainEnd(slot), 2.0);
    CHECK(checked.nearestKept >= 2.0 - 2.0 * tolerance);
}

TEST_CASE("A point in a wide corner's wedge takes the corner's outer side", "[curve-offset][side][kink]") {
    // The polyline turns left by about 153 degrees at (10, 0). (11, 1) is nearest
    // to the corner, on its outside: the right, whichever one tangent says.
    const RS_Spline turn = polylineSpline({{0, 0}, {10, 0}, {0, 5}});
    const LC_OffsetSideResolution side =
        LC_CurveOffset::resolveSide(turn, RS_Vector{11.0, 1.0}, LC_CurveOffset::makeDirectOptions(turn, 1.0));
    REQUIRE(side.status == LC_CurveOffsetStatus::Ok);
    CHECK(side.side == LC_CurveOffsetSide::Right);
    CHECK(side.distance == Approx(std::sqrt(2.0)).epsilon(1e-9));
}

TEST_CASE("A convex square shrinks to its mitered region boundary", "[curve-offset][region][kink]") {
    for (const bool reversed : {false, true}) {
        CAPTURE(reversed);
        std::vector<RS_Vector> points{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
        if (reversed) {
            std::reverse(points.begin(), points.end());
        }
        const RS_Spline square = polylineSpline(points, true);
        LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(square, 1.0);
        options.mode = LC_CurveOffsetMode::RegionBoundary;
        const LC_CurveOffsetGeometryResult result = LC_CurveOffset::buildDirectBranches(
            square, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
            LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(static_cast<int>(result.status), static_cast<int>(result.intersectionDiagnostics.stage));
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const LC_OffsetBranch& boundary = result.branches.front();
        CHECK(boundary.closed);
        CHECK(boundary.cubicPieces.size() == 4);
        const std::array<RS_Vector, 4> expected{{{1, 1}, {9, 1}, {9, 9}, {1, 9}}};
        for (const LC_OffsetCubicPiece& piece : boundary.cubicPieces) {
            CHECK_FALSE(piece.provenance.arcCentre.valid);
        }
        for (const RS_Vector& corner : expected) {
            CHECK(std::any_of(boundary.cubicPieces.begin(), boundary.cubicPieces.end(), [&](const auto& piece) {
                return piece.bezier[3].distanceTo(corner) <=
                       options.tolerance.requestedGeometry + options.tolerance.nodeMerge;
            }));
        }
    }
}

namespace {

/** The largest curvature of a spline over its domain, sampled and refined. */
double largestCurvature(const RS_Spline& spline) {
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    const auto curvature = [&spline](const double t) {
        LC_CurveJet j;
        REQUIRE(spline.tryEvaluateJet(t, LC_CurveEvaluationSide::Interior, j));
        return std::abs(RS_Vector::crossP(j.first, j.second).z) / std::pow(j.first.magnitude(), 3.0);
    };
    double best = t0;
    for (int i = 0; i <= 4000; ++i) {
        const double t = t0 + (t1 - t0) * i / 4000.0;
        if (curvature(t) > curvature(best)) {
            best = t;
        }
    }
    // golden-section refinement around the best sample
    double lo = std::max(t0, best - (t1 - t0) / 4000.0);
    double hi = std::min(t1, best + (t1 - t0) / 4000.0);
    for (int k = 0; k < 100; ++k) {
        const double a = hi - 0.6180339887498949 * (hi - lo);
        const double b = lo + 0.6180339887498949 * (hi - lo);
        (curvature(a) > curvature(b) ? hi : lo) = (curvature(a) > curvature(b)) ? b : a;
    }
    return std::max(curvature(lo), curvature(best));
}

} // namespace

TEST_CASE("Around a curvature maximum on a knot the trimmed offset is one clean curve", "[curve-offset][trim]") {
    // Two parabola pieces meeting at their common vertex, the largest curvature
    // exactly on the knot, where the rounded sign of 1 - d kappa is noise.
    RS_SplineData data(2, false);
    data.controlPoints = {{-2, 4}, {-1, 0}, {1, 0}, {2, 4}};
    data.knotslist = {0, 0, 0, 1, 2, 2, 2};
    data.weights.assign(4, 1.0);
    for (const double angle : {0.0, 10.0, 20.0, 30.0, 60.0}) {
        RS_Spline source(nullptr, data);
        source.rotate(RS_Vector{0.0, 0.0}, angle * M_PI / 180.0);
        const double rho = 1.0 / largestCurvature(source);
        for (const double factor : {1.0 - 1e-9, 1.0, 1.0 + 1e-9, 1.0 + 1e-6}) {
            const double d = rho * factor;
            INFO("angle " << angle << " distance " << std::setprecision(17) << d);
            const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.branches.size() == 1);
            const double tolerance = LC_CurveOffset::makeDirectOptions(source, d).tolerance.requestedGeometry;
            const Checked checked = check(result, curveOf(source), 0.0, 2.0, d, d * (1.0 - 1e-9));
            CHECK(checked.nearestKept >= d - 2.0 * tolerance);
            CHECK(checked.worstMissing <= 2.0 * tolerance);
        }
    }
}

TEST_CASE("Near an asymmetric curvature maximum the trimmed offset is one clean curve", "[curve-offset][trim]") {
    // A cubic whose curvature rises and falls at different rates: the crossing
    // of the swallowtail's outer arms lies far from the middle of its cusps.
    RS_SplineData data(3, false);
    data.controlPoints = {{0, 0}, {6, 1}, {7, 3}, {6.5, 6}, {2, 9}};
    data.knotslist = {0, 0, 0, 0, 0.3, 1, 1, 1, 1};
    data.weights.assign(5, 1.0);
    const RS_Spline source(nullptr, data);
    const double rho = 1.0 / largestCurvature(source);
    for (const double factor : {1.0 - 1e-9, 1.0, 1.0 + 1e-9, 1.0 + 1e-6, 1.0 + 1e-4, 1.01}) {
        const double d = rho * factor;
        INFO("distance " << std::setprecision(17) << d << " factor " << factor);
        const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(result.branches.size() == 1);
        const double tolerance = LC_CurveOffset::makeDirectOptions(source, d).tolerance.requestedGeometry;
        const Checked checked = check(result, curveOf(source), 0.0, 1.0, d, d * (1.0 - 1e-9));
        CHECK(checked.nearestKept >= d - 2.0 * tolerance);
        CHECK(checked.worstMissing <= 2.0 * tolerance);
    }
}

TEST_CASE("A trimmed offset with loops stays fast and whole far from the origin", "[curve-offset][trim]") {
    // Next to a cusp the offset's arms are closer than coordinates this large
    // can tell apart; with the reversed branches dropped first, nothing asks.
    for (const RS_Vector& shift : {RS_Vector{1.0e4, -2.0e4}, RS_Vector{1.0e5, -2.0e5}, RS_Vector{1.0e6, -2.0e6}}) {
        const RS_Spline source = sCurve(shift);
        for (const double d : {1.0, 3.0, 5.0}) {
            INFO("shift " << shift.x << " distance " << d);
            const auto started = std::chrono::steady_clock::now();
            const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, d);
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK_FALSE(result.branches.empty());
            CHECK(seconds < 1.0);
            const LC_CurveOffsetGeometryResult near = trim(sCurve(), LC_CurveOffsetSide::Left, d);
            REQUIRE(near.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.branches.size() == near.branches.size());
        }
    }
}

TEST_CASE("A corner after a reversed stretch is rounded, and what the reversal hides is cut",
          "[curve-offset][trim][kink]") {
    // A line to (9, 0), a quarter circle of radius 1 about (9, 1) to (10, 1),
    // then a line to (15, 1); on the left at 3 the arc's offset runs backwards
    // (radius 1 - 3), and the corner at (10, 1) turns away: rounded about it.
    RS_SplineData data(2, false);
    data.controlPoints = {{0, 0}, {4.5, 0}, {9, 0}, {10, 0}, {10, 1}, {12.5, 1}, {15, 1}};
    data.knotslist = {0, 0, 0, 1, 1, 2, 2, 3, 3, 3};
    data.weights = {1.0, 1.0, 1.0, M_SQRT1_2, 1.0, 1.0, 1.0};
    const RS_Spline source(nullptr, data);
    const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, 3.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() == 1);
    const double tolerance = LC_CurveOffset::makeDirectOptions(source, 3.0).tolerance.requestedGeometry;
    bool arcs = false;
    const std::vector<RS_Vector> points = corners(result.branches.front(), arcs);
    CHECK(arcs);
    CHECK(points.front().distanceTo(RS_Vector{0, 3}) <= 1e-9);
    CHECK(points.back().distanceTo(RS_Vector{15, 4}) <= 1e-9);
    // y = 3 meets the round corner's circle, radius 3 about (10, 1), at x = 10 - sqrt(5)
    CHECK(passesThrough(points, RS_Vector{10.0 - std::sqrt(5.0), 3.0}, 2.0 * tolerance));
    CHECK(passesThrough(points, RS_Vector{10.0, 4.0}, 2.0 * tolerance));
    const Checked checked = check(result, curveOf(source), 0.0, 3.0, 3.0, 3.0 * (1.0 - 1e-9));
    CHECK(checked.nearestKept >= 3.0 - 2.0 * tolerance);
}

namespace {

/** The Trimmed offset of @p source as the one spline the tools add for it. */
std::unique_ptr<RS_Spline> trimmedSpline(const RS_Entity& source, const LC_CurveOffsetSide side, const double d) {
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, d);
    options.mode = LC_CurveOffsetMode::Trimmed;
    LC_CurveOffsetMaterializationResult made = LC_CurveOffset::createEntities(
        source, LC_CurveOffset::makeSideRequest(side, d), options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(made.entities.size() == 1);
    auto* spline = dynamic_cast<RS_Spline*>(made.entities.front().get());
    REQUIRE(spline != nullptr);
    made.entities.front().release();
    return std::unique_ptr<RS_Spline>(spline);
}

/** The farthest a point of @p result lies from the closed polygon through @p outline. */
double worstFromOutline(const LC_CurveOffsetGeometryResult& result, const std::vector<RS_Vector>& outline) {
    double worst = 0.0;
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            for (int k = 0; k <= 32; ++k) {
                const RS_Vector p = bezierAt(piece.bezier, k / 32.0);
                double nearest = RS_MAXDOUBLE;
                for (size_t i = 0; i < outline.size(); ++i) {
                    nearest = std::min(nearest, distanceToSegment(p, outline[i], outline[(i + 1) % outline.size()]));
                }
                worst = std::max(worst, nearest);
            }
        }
    }
    return worst;
}

} // namespace

TEST_CASE("Offsetting an offset again is the offset at the sum of the distances", "[curve-offset][trim][kink]") {
    struct Case {
        const char* name;
        std::vector<RS_Vector> points; // a polyline spline, or the S curve if empty
        bool closed;
        LC_CurveOffsetSide side;
    };
    const std::vector<Case> cases{
        {"convex L", {{0, 0}, {10, 0}, {10, 10}}, false, LC_CurveOffsetSide::Right},
        {"concave L", {{0, 0}, {10, 0}, {10, 10}}, false, LC_CurveOffsetSide::Left},
        {"grown rectangle", {{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true, LC_CurveOffsetSide::Right},
        {"S curve, left", {}, false, LC_CurveOffsetSide::Left},
        {"S curve, right", {}, false, LC_CurveOffsetSide::Right},
    };
    for (const Case& c : cases) {
        for (const RS_Vector& shift : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e5, -2.0e5}}) {
            INFO(c.name << ", shift " << shift.x << ", " << shift.y);
            std::vector<RS_Vector> points = c.points;
            for (RS_Vector& p : points) {
                p += shift;
            }
            const RS_Spline source = points.empty() ? sCurve(shift) : polylineSpline(points, c.closed);
            constexpr double d = 0.5;
            const std::unique_ptr<RS_Spline> once = trimmedSpline(source, c.side, d);
            const LC_CurveOffsetGeometryResult twice = trim(*once, c.side, d);
            REQUIRE(twice.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(twice.branches.empty());
            const double tolerance = LC_CurveOffset::makeDirectOptions(source, d).tolerance.requestedGeometry +
                                     LC_CurveOffset::makeDirectOptions(*once, d).tolerance.requestedGeometry;
            double t0 = 0.0;
            double t1 = 0.0;
            REQUIRE(source.getParameterDomain(t0, t1));
            const Checked checked = check(twice, curveOf(source), t0, t1, 2.0 * d);
            CHECK(checked.nearestKept >= 2.0 * d - 2.0 * tolerance);
            CHECK(checked.worstMissing <= 2.0 * tolerance);
        }
    }
}

TEST_CASE("A closed outline grown and shrunk back has its sharp corners again", "[curve-offset][trim][kink]") {
    // The round corners of the grown outline have radius d: shrunk by d, each
    // collapses to the corner it was drawn about, and the edges meet there.
    for (const RS_Vector& shift : {RS_Vector{0.0, 0.0}, RS_Vector{1.0e5, -2.0e5}}) {
        INFO("shift " << shift.x << ", " << shift.y);
        std::vector<RS_Vector> outline{{0, 0}, {10, 0}, {10, 4}, {0, 4}};
        for (RS_Vector& p : outline) {
            p += shift;
        }
        const RS_Spline rectangle = polylineSpline(outline, true);
        const std::unique_ptr<RS_Spline> grown = trimmedSpline(rectangle, LC_CurveOffsetSide::Right, 1.0);
        const LC_CurveOffsetGeometryResult back = trim(*grown, LC_CurveOffsetSide::Left, 1.0);
        REQUIRE(back.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(back.branches.size() == 1);
        const double tolerance = LC_CurveOffset::makeDirectOptions(rectangle, 1.0).tolerance.requestedGeometry +
                                 LC_CurveOffset::makeDirectOptions(*grown, 1.0).tolerance.requestedGeometry;
        bool arcs = false;
        const std::vector<RS_Vector> points = corners(back.branches.front(), arcs);
        CHECK_FALSE(arcs); // the grown outline has no corner to round
        CHECK(points.front().distanceTo(points.back()) <= 2.0 * tolerance);
        for (const RS_Vector& corner : outline) {
            CHECK(passesThrough(points, corner, 4.0 * tolerance));
        }
        CHECK(worstFromOutline(back, outline) <= 4.0 * tolerance);
    }
}

TEST_CASE("A closed outline shrunk and grown back has round corners", "[curve-offset][trim][kink]") {
    // The shrunk rectangle is sharp; growing it rounds its corners, as growing
    // any polyline does: the corners of the original are not recovered.
    const RS_Spline rectangle = polylineSpline({{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
    const std::unique_ptr<RS_Spline> shrunk = trimmedSpline(rectangle, LC_CurveOffsetSide::Left, 1.0);
    CHECK(shrunk->getDegree() == 1); // straight throughout
    const LC_CurveOffsetGeometryResult back = trim(*shrunk, LC_CurveOffsetSide::Right, 1.0);
    REQUIRE(back.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(back.branches.size() == 1);
    const double tolerance = LC_CurveOffset::makeDirectOptions(*shrunk, 1.0).tolerance.requestedGeometry;
    bool arcs = false;
    const std::vector<RS_Vector> points = corners(back.branches.front(), arcs);
    CHECK(arcs);
    for (const RS_Vector& p : {RS_Vector{1, 0}, RS_Vector{9, 0}, RS_Vector{10, 1}, RS_Vector{10, 3}, RS_Vector{9, 4},
                               RS_Vector{1, 4}, RS_Vector{0, 3}, RS_Vector{0, 1}}) {
        CHECK(passesThrough(points, p, 2.0 * tolerance));
    }
    const Checked checked = check(back, curveOf(*shrunk), 0.0, domainEnd(*shrunk), 1.0);
    CHECK(checked.nearestKept >= 1.0 - 2.0 * tolerance);
    CHECK(checked.worstMissing <= 2.0 * tolerance);
}

TEST_CASE("A corner only roughly an arc of radius d is trimmed at d, not taken for a point",
          "[curve-offset][trim][kink]") {
    // A line, a quarter circle of radius 1 about (10, 0) as one cubic, which
    // strays 2.7e-4 from the circle, and a line: its offset by 1 towards the
    // centre is a tangle about a thousandth across there, too wide to be a
    // stall, so it is trimmed or refused like any other.
    const double k = 4.0 / 3.0 * std::tan(M_PI / 8.0);
    RS_SplineData data(3, false);
    data.controlPoints = {{0, -1},     {10.0 / 3.0, -1}, {20.0 / 3.0, -1},  {10, -1},     {10 + k, -1},
                          {11, -k},    {11, 0},          {11, 10.0 / 3.0},  {11, 20.0 / 3.0}, {11, 10}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3};
    data.weights.assign(data.controlPoints.size(), 1.0);
    const RS_Spline source(nullptr, data);
    REQUIRE(source.validate());
    const LC_CurveOffsetGeometryResult result = trim(source, LC_CurveOffsetSide::Left, 1.0);
    INFO("status " << static_cast<int>(result.status));
    if (result.status == LC_CurveOffsetStatus::Ok) {
        // whatever is kept is still the offset; in the tangle, points nearer
        // the source than the tolerance can tell are hidden
        const double tolerance = LC_CurveOffset::makeDirectOptions(source, 1.0).tolerance.requestedGeometry;
        const Checked checked = check(result, curveOf(source), 0.0, 3.0, 1.0, 1.0 - tolerance);
        CHECK(checked.nearestKept >= 1.0 - 2.0 * tolerance);
        CHECK(checked.worstMissing <= 2.0 * tolerance);
    }
    else {
        CHECK((result.status == LC_CurveOffsetStatus::SingularOffset ||
               result.status == LC_CurveOffsetStatus::AmbiguousTopology));
    }
}

// ---------------------------------------------------------------------------
// Repeated control points: stretches that stand still, tangents that vanish
// ---------------------------------------------------------------------------
namespace {

RS_SplineData splineData(const int degree, const std::vector<RS_Vector>& points, const std::vector<double>& knots) {
    RS_SplineData data(degree, false);
    data.controlPoints = points;
    data.knotslist = knots;
    data.weights.assign(points.size(), 1.0);
    return data;
}

/**
 * Trims @p source at @p d on @p side and checks what is kept against the exact
 * offset, both ways. A point hidden by less than the tolerance counts as
 * visible: where the offset crosses itself at a shallow angle, one hidden by
 * a ten-thousandth of d can lie far from the crossing.
 */
LC_CurveOffsetGeometryResult checkedTrim(const RS_Spline& source, const LC_CurveOffsetSide side, const double d) {
    const LC_CurveOffsetGeometryResult result = trim(source, side, d);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(result.branches.empty());
    const double tolerance = LC_CurveOffset::makeDirectOptions(source, d).tolerance.requestedGeometry;
    const Checked checked = check(result, curveOf(source), 0.0, domainEnd(source), d, d - tolerance);
    CHECK(checked.nearestKept >= d - 2.0 * tolerance);
    CHECK(checked.worstMissing <= 2.0 * tolerance);
    return result;
}

/** Whether two results pass through the same corners, each within @p tolerance of the other's. */
bool sameCorners(const LC_CurveOffsetGeometryResult& a, const LC_CurveOffsetGeometryResult& b, const double tolerance) {
    if (a.branches.size() != b.branches.size()) {
        return false;
    }
    for (size_t i = 0; i < a.branches.size(); ++i) {
        bool arcsA = false;
        bool arcsB = false;
        const std::vector<RS_Vector> pa = corners(a.branches[i], arcsA);
        const std::vector<RS_Vector> pb = corners(b.branches[i], arcsB);
        if (arcsA != arcsB || a.branches[i].closed != b.branches[i].closed) {
            return false;
        }
        for (const auto& [from, to] : {std::pair{&pa, &pb}, std::pair{&pb, &pa}}) {
            for (const RS_Vector& p : *from) {
                if (!passesThrough(*to, p, tolerance)) {
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace

TEST_CASE("A cubic with a doubled control point trims through it along the tangent's limit",
          "[curve-offset][trim][singular]") {
    // Bezier pieces meeting at (3, 1), the second one's first handle doubled
    // onto the join: the tangent vanishes there and tends to (1, 0) from both
    // sides. Past the join the curve bends right ever more sharply: inside
    // that bend the offset turns back at the join and again past it, and the
    // loop between is trimmed away.
    const RS_Spline doubled(nullptr, splineData(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 1}, {4, 1}, {5, 0}},
                                                {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2}));
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult result = checkedTrim(doubled, side, d);
            CHECK(result.branches.size() == 1);
            CHECK(result.removedIntervals == (side == LC_CurveOffsetSide::Left ? 0u : 3u));
        }
    }

    // turning left by 45 degrees where the doubled handle leaves towards (4, 2):
    // a corner, rounded outside and cut inside
    const RS_Spline cornered(nullptr, splineData(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 1}, {4, 2}, {5, 1}},
                                                 {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2}));
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = checkedTrim(cornered, side, 0.25);
        REQUIRE(result.branches.size() == 1);
        bool arcs = false;
        corners(result.branches.front(), arcs);
        CHECK(arcs == (side == LC_CurveOffsetSide::Right));
    }
}

TEST_CASE("Where the tangent vanishes on both sides of a corner, the curl before it is trimmed at its arc",
          "[curve-offset][trim][singular][kink]") {
    // The curve runs into (0, 0) with both handles there, and on along the x
    // axis: its tangent vanishes on both sides of the corner, a left turn.
    // Just before it the curve curls into the corner, too tightly for its
    // offset outside, which turns back short of the corner's arc; the arc
    // passes the end of the offset before the curl within 4e-8, touching
    // rather than crossing it, and the two are joined there.
    const RS_Spline curled(nullptr, splineData(3, {{-6, 0}, {-3, 7}, {0, 0}, {0, 0}, {0, 0}, {1, 0}, {6, 0}},
                                               {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2}));
    const LC_CurveOffsetGeometryResult result = checkedTrim(curled, LC_CurveOffsetSide::Right, 0.5);
    REQUIRE(result.branches.size() == 1);
    bool arcs = false;
    corners(result.branches.front(), arcs);
    CHECK(arcs);
    CHECK(LC_CurveOffset::materializeBranches(curled, result, LC_CurveOffset::makeOffsetOptions(curled, 0.5),
                                              LC_CurveOffset::makeDirectSourceBudget())
              .status == LC_CurveOffsetStatus::Ok);
    checkedTrim(curled, LC_CurveOffsetSide::Left, 0.5);
}

TEST_CASE("A repeated vertex of a polyline spline trims like the polyline", "[curve-offset][trim][singular]") {
    const RS_Spline repeated(nullptr, splineData(1, {{0, 0}, {5, 0}, {5, 0}, {5, 5}}, {0, 0, 1, 2, 3, 3}));
    const RS_Spline plain = polylineSpline({{0, 0}, {5, 0}, {5, 5}});
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult a = checkedTrim(repeated, side, d);
            const LC_CurveOffsetGeometryResult b = trim(plain, side, d);
            REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
            CHECK(sameCorners(a, b, 1e-9));
        }
    }
    // inside the corner the two sides meet at (5 - d, d)
    bool arcs = false;
    CHECK(passesThrough(corners(trim(repeated, LC_CurveOffsetSide::Left, 1.0).branches.front(), arcs),
                        RS_Vector{4.0, 1.0}, 1e-6));

    // A closed polyline spline whose corner (10, 0) is repeated, and one that
    // repeats its first point at its end, grow and shrink like the rectangle.
    const RS_Spline rectangle = polylineSpline({{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
    const RS_Spline twice = polylineSpline({{0, 0}, {10, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
    const RS_Spline back = polylineSpline({{0, 0}, {10, 0}, {10, 4}, {0, 4}, {0, 0}}, true);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult expected = trim(rectangle, side, 1.0);
        REQUIRE(expected.status == LC_CurveOffsetStatus::Ok);
        for (const RS_Spline* source : {&twice, &back}) {
            const LC_CurveOffsetGeometryResult result = checkedTrim(*source, side, 1.0);
            REQUIRE(result.branches.size() == 1);
            CHECK(result.branches.front().closed);
            CHECK(sameCorners(result, expected, 1e-9));
        }
    }
}

TEST_CASE("A knot interval over which a spline stands still trims as if it were not there",
          "[curve-offset][trim][singular]") {
    // The middle Bezier piece is the point (3, 0), through which the curve
    // runs on along (1, -1) as it does without that piece.
    const RS_Spline still(nullptr,
                          splineData(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {3, 0}, {3, 0}, {3, 0}, {4, -1}, {5, -1}, {6, 0}},
                                     {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3}));
    const RS_Spline without(nullptr, splineData(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {4, -1}, {5, -1}, {6, 0}},
                                                {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2}));
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult a = checkedTrim(still, side, d);
            const LC_CurveOffsetGeometryResult b = trim(without, side, d);
            REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(a.branches.size() == b.branches.size());
            CHECK(a.removedIntervals == b.removedIntervals);
            CHECK(a.branches.front().cubicPieces.front().bezier[0] == b.branches.front().cubicPieces.front().bezier[0]);
            CHECK(a.branches.back().cubicPieces.back().bezier[3] == b.branches.back().cubicPieces.back().bezier[3]);
        }
    }

    // A uniform cubic whose middle four control points coincide: it stands
    // still over [2, 3], and runs straight into (4, 0) and out of it, turning
    // left by 90 degrees; outside it is rounded, inside the sides are cut
    // where they meet, at (4, 0) + (0, d sqrt 2).
    const RS_Spline uniform(nullptr, splineData(3, {{0, 0}, {2, 2}, {4, 0}, {4, 0}, {4, 0}, {4, 0}, {6, 2}, {8, 0}},
                                                {0, 0, 0, 0, 1, 2, 3, 4, 5, 5, 5, 5}));
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = checkedTrim(uniform, side, 0.5);
        REQUIRE(result.branches.size() == 1);
        bool arcs = false;
        const std::vector<RS_Vector> points = corners(result.branches.front(), arcs);
        CHECK(arcs == (side == LC_CurveOffsetSide::Right));
        if (side == LC_CurveOffsetSide::Left) {
            CHECK(passesThrough(points, RS_Vector{4.0, 0.5 * std::sqrt(2.0)}, 1e-6));
        }
    }

    // A quadratic spline through doubled control point (2, 2): its segments
    // either side are straight, their tangents vanishing at (2, 2), where the
    // curve turns right by 90 degrees.
    LC_SplinePointsData points(false, false);
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {2, 2}, {2, 2}, {4, 0}, {6, 2}};
    const LC_SplinePoints quadratic(nullptr, points);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("quadratic, side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = trim(quadratic, side, 0.25);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        const double tolerance = LC_CurveOffset::makeDirectOptions(quadratic, 0.25).tolerance.requestedGeometry;
        const Checked checked = check(result, curveOf(quadratic), 0.0, 3.0, 0.25);
        CHECK(checked.nearestKept >= 0.25 - 2.0 * tolerance);
        CHECK(checked.worstMissing <= 2.0 * tolerance);
    }
}
TEST_CASE("The drawing tools offset splines with repeated control points", "[curve-offset][trim][singular]") {
    // createOffset(), what Modify Offset and the parallels call: Trimmed, then materialized
    const std::vector<RS_SplineData> sources{
        splineData(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 1}, {4, 1}, {5, 0}}, {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2}),
        splineData(1, {{0, 0}, {5, 0}, {5, 0}, {5, 5}}, {0, 0, 1, 2, 3, 3}),
        splineData(3, {{0, 0}, {2, 2}, {4, 0}, {4, 0}, {4, 0}, {4, 0}, {6, 2}, {8, 0}},
                   {0, 0, 0, 0, 1, 2, 3, 4, 5, 5, 5, 5}),
    };
    for (const RS_SplineData& data : sources) {
        const RS_Spline source(nullptr, data);
        for (const RS_Vector& side : {RS_Vector{2.0, 3.0}, RS_Vector{2.0, -3.0}}) {
            INFO("degree " << data.degree << " towards " << side.x << ", " << side.y);
            const std::vector<RS_Entity*> offset = source.createOffset(side, 0.5);
            CHECK_FALSE(offset.empty());
            for (RS_Entity* entity : offset) {
                delete entity;
            }
        }
    }
}
