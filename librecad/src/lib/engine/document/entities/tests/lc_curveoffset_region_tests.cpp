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

// Region boundaries (R1): the region a closed source encloses under a fill
// rule, grown or shrunk by a disk, as closed cycles with the result on the left.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "lc_curveoffset.h"
#include "lc_offsetresultcheck.h"
#include "rs_polyline.h"
#include "rs_spline.h"

namespace {

RS_Spline closedSpline(const std::vector<RS_Vector>& controls) {
    RS_Spline built(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : controls) {
        built.addControlPoint(p);
    }
    built.setClosed(true);
    return RS_Spline(nullptr, built.getData()); // never a copy of the container
}

RS_Vector bezierAt(const std::array<RS_Vector, 4>& b, const double s) {
    const double r = 1.0 - s;
    return b[0] * (r * r * r) + b[1] * (3.0 * r * r * s) + b[2] * (3.0 * r * s * s) + b[3] * (s * s * s);
}

/** Dense samples of the closed source, as a polygon. */
std::vector<RS_Vector> polygonOf(const RS_Spline& s, const int samples = 1500) {
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(s.getParameterDomain(t0, t1));
    std::vector<RS_Vector> points;
    for (int i = 0; i < samples; ++i) {
        LC_CurveJet j;
        REQUIRE(s.tryEvaluateJet(t0 + (t1 - t0) * i / samples, LC_CurveEvaluationSide::Interior, j));
        points.push_back(j.point);
    }
    return points;
}

std::vector<RS_Vector> polygonOf(const RS_Polyline& polyline, const int arcSamples = 512) {
    std::vector<RS_Vector> points;
    const std::vector<LC_OffsetSegment> segments = storedSegments(polyline);
    REQUIRE_FALSE(segments.empty());
    for (const LC_OffsetSegment& segment : segments) {
        if (segment.arc) {
            for (int i = 0; i < arcSamples; ++i) {
                points.push_back(segment.pointAt(static_cast<double>(i) / arcSamples));
            }
        } else {
            points.push_back(segment.a);
        }
    }
    return points;
}

int winding(const std::vector<RS_Vector>& polygon, const RS_Vector& p) {
    double turn = 0.0;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const RS_Vector u = polygon[i] - p;
        const RS_Vector v = polygon[(i + 1) % polygon.size()] - p;
        turn += std::atan2(u.x * v.y - u.y * v.x, u.x * v.x + u.y * v.y);
    }
    return static_cast<int>(std::lround(turn / (2.0 * M_PI)));
}

double distanceToSegment(const RS_Vector& p, const RS_Vector& a, const RS_Vector& b) {
    const RS_Vector ab = b - a;
    const double len2 = ab.squared();
    const double t = len2 > 0.0 ? std::clamp(RS_Vector::dotP(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    return p.distanceTo(a + ab * t);
}

bool includedBy(const int w, const LC_CurveFillRule rule) {
    return rule == LC_CurveFillRule::EvenOdd ? (w % 2 != 0) : (w != 0);
}

/** The polygon edges between faces that differ under the fill rule: the region's boundary. */
std::vector<std::pair<RS_Vector, RS_Vector>> regionEdges(const std::vector<RS_Vector>& polygon,
                                                         const LC_CurveFillRule rule) {
    std::vector<std::pair<RS_Vector, RS_Vector>> edges;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const RS_Vector a = polygon[i];
        const RS_Vector b = polygon[(i + 1) % polygon.size()];
        const RS_Vector mid = (a + b) * 0.5;
        const RS_Vector n = RS_Vector{-(b - a).y, (b - a).x} / (b - a).magnitude() * 1e-4;
        if (includedBy(winding(polygon, mid + n), rule) != includedBy(winding(polygon, mid - n), rule)) {
            edges.emplace_back(a, b);
        }
    }
    return edges;
}

struct CycleCheck {
    /** Largest | distance to the region's boundary - d | over the output. */
    double worstDistance{0.0};
    RS_Vector worstPoint;
    /** Output points on the wrong side of the region (inside when growing, outside when shrinking). */
    int wrongSide{0};
    /** Signed areas of the cycles, positive counter-clockwise. */
    std::vector<double> areas;
    bool closed{true};
};

CycleCheck checkCycles(const LC_CurveOffsetGeometryResult& result, const std::vector<RS_Vector>& polygon,
                       const LC_CurveFillRule rule, const double d, const bool grow,
                       const bool everySourceEdgeIsBoundary = false) {
    std::vector<std::pair<RS_Vector, RS_Vector>> edges = regionEdges(polygon, rule);
    if (everySourceEdgeIsBoundary) {
        edges.clear();
        for (size_t i = 0; i < polygon.size(); ++i) {
            edges.emplace_back(polygon[i], polygon[(i + 1) % polygon.size()]);
        }
    }
    CycleCheck check;
    for (const LC_OffsetBranch& cycle : result.branches) {
        check.closed = check.closed && cycle.closed &&
                       cycle.cubicPieces.back().bezier[3] == cycle.cubicPieces.front().bezier[0];
        std::vector<RS_Vector> points;
        for (const LC_OffsetCubicPiece& piece : cycle.cubicPieces) {
            for (int k = 0; k < 8; ++k) {
                points.push_back(bezierAt(piece.bezier, k / 8.0));
            }
        }
        const RS_Vector areaOrigin = points.front();
        double area = 0.0;
        for (size_t i = 0; i < points.size(); ++i) {
            const RS_Vector a = points[i] - areaOrigin;
            const RS_Vector b = points[(i + 1) % points.size()] - areaOrigin;
            area += 0.5 * (a.x * b.y - a.y * b.x);
        }
        check.areas.push_back(area);
        for (size_t i = 0; i < points.size(); i += 3) {
            double nearest = RS_MAXDOUBLE;
            for (const auto& [a, b] : edges) {
                nearest = std::min(nearest, distanceToSegment(points[i], a, b));
            }
            if (std::abs(nearest - d) > check.worstDistance) {
                check.worstDistance = std::abs(nearest - d);
                check.worstPoint = points[i];
            }
            if (includedBy(winding(polygon, points[i]), rule) == grow) {
                ++check.wrongSide;
            }
        }
    }
    return check;
}

LC_CurveOffsetGeometryResult region(const RS_Spline& source, const double d, const bool grow,
                                    const LC_CurveFillRule rule = LC_CurveFillRule::NonZero) {
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, d);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    options.fillRule = rule;
    return LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, d),
        options, LC_CurveOffset::makeDirectSourceBudget());
}

// A ring that crosses nothing, a bow tie whose lobes wind +1 and -1 about their
// waist at the origin, and a limacon whose inner loop is wound twice.
const std::vector<RS_Vector> g_ring{{0, 0}, {40, -10}, {60, 30}, {20, 50}, {-15, 25}};
const std::vector<RS_Vector> g_bowTie{{20, 10}, {20, -10}, {-20, 10}, {-20, -10}};
const std::vector<RS_Vector> g_bowTieNoded{{20, 10}, {20, -10}, {0, 0}, {-20, 10}, {-20, -10}, {0, 0}};

std::vector<RS_Vector> limacon() {
    std::vector<RS_Vector> points;
    for (int k = 0; k < 16; ++k) {
        const double a = 2.0 * M_PI * k / 16.0;
        const double r = 10.0 + 22.0 * std::cos(a);
        points.emplace_back(r * std::cos(a), r * std::sin(a));
    }
    return points;
}

// Recheck the actual returned entities. Clamped splines may close geometrically.
void checkRegionEntities(const RS_Polyline& source, const LC_CurveOffsetGeometryResult& geometry,
                         const LC_CurveOffsetOptions& options) {
    const auto result = LC_CurveOffset::materializeBranches(
        source, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == geometry.status);
    REQUIRE(result.entities.size() == geometry.branches.size());
    if (result.status != LC_CurveOffsetStatus::Ok) return;
    CHECK(result.validationLevel == LC_OffsetValidationLevel::SampledBidirectional);
    for (const auto& entity : result.entities) {
        REQUIRE(entity);
        CHECK(entity->getStartpoint().distanceTo(entity->getEndpoint()) <= options.tolerance.requestedGeometry);
    }
}

void checkRegionPick(const RS_Polyline& source, const LC_CurveOffsetGeometryResult& explicitSide,
                     const LC_CurveOffsetOptions& options, const RS_Vector& point) {
    const auto request = LC_CurveOffset::makeDirectionRequest(point, std::abs(explicitSide.signedDistance));
    const auto pick = LC_CurveOffset::resolveRegionSide(source, request, options);
    REQUIRE(pick.status == LC_CurveOffsetStatus::Ok);
    CHECK(pick.side == (explicitSide.signedDistance > 0 ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left));
    const auto chosen = LC_CurveOffset::buildDirectBranches(
        source, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(chosen.status == explicitSide.status);
    CHECK(chosen.signedDistance == explicitSide.signedDistance);
    CHECK(chosen.branches.size() == explicitSide.branches.size());
    checkRegionEntities(source, chosen, options);
}

} // namespace

TEST_CASE("A simple region grows and shrinks to one cycle each", "[curve-offset][region]") {
    const RS_Spline ring = closedSpline(g_ring);
    const std::vector<RS_Vector> polygon = polygonOf(ring);
    for (const bool grow : {true, false}) {
        INFO((grow ? "grow" : "shrink"));
        const LC_CurveOffsetGeometryResult result = region(ring, 2.0, grow);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, 2.0, grow);
        CHECK(check.closed);
        CHECK(check.worstDistance < 0.02); // against a 1500-point polygon of the source
        CHECK(check.wrongSide == 0);
        CHECK(check.areas.front() > 0.0); // the result on the left
    }
}

TEST_CASE("Rounded polyline regions grow and shrink along curved boundaries", "[curve-offset][region][polyline][curved-boundary]") {
    constexpr double quarterBulge = 0.4142135623730950488;
    constexpr double distance = 0.2;
    RS_Polyline source;
    source.addVertex({0, 1}, quarterBulge);
    source.addVertex({1, 0});
    source.addVertex({3, 0}, quarterBulge);
    source.addVertex({4, 1});
    source.addVertex({4, 3}, quarterBulge);
    source.addVertex({3, 4});
    source.addVertex({1, 4}, quarterBulge);
    source.addVertex({0, 3});
    source.setClosed(true);
    source.endPolyline();

    const std::vector<RS_Vector> polygon = polygonOf(source, 2048);
    for (const bool grow : {true, false}) {
        CAPTURE(grow);
        LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
        options.mode = LC_CurveOffsetMode::RegionBoundary;
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(static_cast<int>(result.status), result.sourceIntersections,
                result.intersectionDiagnostics.status, result.intersectionDiagnostics.failureDepth);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        checkRegionPick(source, result, options, {grow ? 10.0 : 2.0, 2.0});
        const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, distance, grow);
        CHECK(check.closed);
        CHECK(check.worstDistance < 1e-5);
        CHECK(check.wrongSide == 0);
        REQUIRE(check.areas.size() == 1);
        CHECK(check.areas.front() > 0.0);
    }
}

TEST_CASE("Area picks follow a major arc on either side of its chord",
          "[curve-offset][region][polyline][side][curved-boundary]") {
    const double sign = GENERATE(1.0, -1.0);
    const bool grow = GENERATE(false, true);
    CAPTURE(sign, grow);
    RS_Polyline source;
    source.addVertex({0, 0}, sign * 2);
    source.addVertex({10, 0});
    source.addVertex({5, sign});
    source.setClosed(true);
    source.endPolyline();
    auto options = LC_CurveOffset::makeDirectOptions(source, .2);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto side = grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(side, .2), options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() == 1);
    checkRegionPick(source, result, options, {5, sign * (grow ? 4.0 : -5.0)});
    const auto check = checkCycles(result, polygonOf(source, 256), options.fillRule, .2, grow);
    CHECK(check.closed);
    CHECK(check.areas.front() > 0);
    CHECK(check.worstDistance < .001);
    CHECK(check.wrongSide == 0);
}

TEST_CASE("Large-origin rotated rounded polyline regions retain their boundary",
          "[curve-offset][region][polyline][curved-boundary][large-origin]") {
    constexpr double quarterBulge = 0.4142135623730950488;
    constexpr double distance = 0.2;
    constexpr double angle = 0.37;
    for (const double coordinate : {1e6, 1e9}) {
        CAPTURE(coordinate);
        const RS_Vector origin{coordinate, -coordinate};
        const RS_Vector xAxis{std::cos(angle), std::sin(angle)};
        const RS_Vector yAxis{-xAxis.y, xAxis.x};
        const auto transform = [&](const RS_Vector& point) {
            return origin + xAxis * point.x + yAxis * point.y;
        };
        RS_Polyline source;
        source.addVertex(transform({0, 1}), quarterBulge);
        source.addVertex(transform({1, 0}));
        source.addVertex(transform({3, 0}), quarterBulge);
        source.addVertex(transform({4, 1}));
        source.addVertex(transform({4, 3}), quarterBulge);
        source.addVertex(transform({3, 4}));
        source.addVertex(transform({1, 4}), quarterBulge);
        source.addVertex(transform({0, 3}));
        source.setClosed(true);
        source.endPolyline();

        const std::vector<RS_Vector> polygon = polygonOf(source, 2048);
        for (const bool grow : {true, false}) {
            CAPTURE(grow);
            LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
            options.mode = LC_CurveOffsetMode::RegionBoundary;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(
                            grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, distance),
                options, LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(static_cast<int>(result.status), result.sourceIntersections,
                    result.intersectionDiagnostics.status, result.intersectionDiagnostics.failureDepth,
                    static_cast<int>(result.intersectionDiagnostics.failureSite),
                    static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure),
                    result.intersectionDiagnostics.cycleAssemblyEndpointGap,
                    result.intersectionDiagnostics.cycleAssemblyOpenSourceSpan,
                    result.intersectionDiagnostics.cycleAssemblyNearestSourceSpan,
                    result.intersectionDiagnostics.cycleAssemblyOpenEnd.x,
                    result.intersectionDiagnostics.cycleAssemblyOpenEnd.y,
                    result.intersectionDiagnostics.cycleAssemblyNearestStart.x,
                    result.intersectionDiagnostics.cycleAssemblyNearestStart.y);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.branches.size() == 1);
            checkRegionEntities(source, result, options);
            const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, distance, grow);
            CHECK(check.closed);
            CHECK(check.worstDistance < 1e-5);
            CHECK(check.wrongSide == 0);
            REQUIRE(check.areas.size() == 1);
            CHECK(check.areas.front() > 0.0);
        }
    }
}

TEST_CASE("A bow tie shrinks into its two lobes and grows into one region", "[curve-offset][region]") {
    const RS_Spline bowTie = closedSpline(g_bowTie);
    const std::vector<RS_Vector> polygon = polygonOf(bowTie);
    for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        const LC_CurveOffsetGeometryResult shrunk = region(bowTie, 1.0, false, rule);
        REQUIRE(shrunk.status == LC_CurveOffsetStatus::Ok);
        CHECK(shrunk.sourceIntersections == 1);
        REQUIRE(shrunk.branches.size() == 2);
        const CycleCheck in = checkCycles(shrunk, polygon, rule, 1.0, false);
        CHECK(in.closed);
        CHECK(in.worstDistance < 0.02);
        CHECK(in.wrongSide == 0);
        for (const double area : in.areas) {
            CHECK(area > 0.0);
        }

        const LC_CurveOffsetGeometryResult grown = region(bowTie, 1.0, true, rule);
        REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(grown.branches.size() == 1);
        const CycleCheck out = checkCycles(grown, polygon, rule, 1.0, true);
        CHECK(out.closed);
        CHECK(out.worstDistance < 0.02);
        CHECK(out.wrongSide == 0);
        CHECK(out.areas.front() > 0.0);
    }
}

TEST_CASE("Self-crossing polyline regions grow and erode under both fill rules",
          "[curve-offset][region][polyline][self-crossing]") {
    struct Transform {
        const char* name;
        double scale;
        double angle;
        bool reflectX;
        RS_Vector translation;
        bool reverse;
    };
    const std::vector<Transform> transforms{
        {"identity", 1.0, 0.0, false, {0, 0}, false},
        {"rotated translated reverse", 3.0, 0.63, false, {100000, -250000}, true},
        {"reflected scaled", 0.4, -0.3, true, {-100000, 200000}, false},
        {"rotated high-origin reverse", 1000.0, 0.63, false, {1e9, -2e9}, true},
    };
    for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        for (const Transform& transform : transforms) {
            const auto apply = [&](const RS_Vector& point) {
                const double x = transform.scale * (transform.reflectX ? -point.x : point.x);
                const double y = transform.scale * point.y;
                const double cosine = std::cos(transform.angle);
                const double sine = std::sin(transform.angle);
                return RS_Vector{transform.translation.x + cosine * x - sine * y,
                                 transform.translation.y + sine * x + cosine * y};
            };
            std::vector<RS_Vector> sourcePoints;
            std::vector<RS_Vector> referencePoints;
            sourcePoints.reserve(g_bowTie.size());
            referencePoints.reserve(g_bowTieNoded.size());
            for (const RS_Vector& point : g_bowTie) sourcePoints.push_back(apply(point));
            for (const RS_Vector& point : g_bowTieNoded) referencePoints.push_back(apply(point));
            if (transform.reverse) {
                std::reverse(sourcePoints.begin(), sourcePoints.end());
                std::reverse(referencePoints.begin(), referencePoints.end());
            }
            RS_Polyline source;
            for (const RS_Vector& point : sourcePoints) source.addVertex(point);
            source.setClosed(true);
            source.endPolyline();

            const double distance = transform.scale;
            for (const bool grow : {true, false}) {
                LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                options.fillRule = rule;
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source,
                    LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                                    distance),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(transform.name, rule, grow, static_cast<int>(result.status),
                        static_cast<int>(result.intersectionDiagnostics.status),
                        static_cast<int>(result.intersectionDiagnostics.failureSite),
                        static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure),
                        result.intersectionDiagnostics.cycleAssemblyEndpointGap,
                        result.intersectionDiagnostics.cycleAssemblyOpenEnd,
                        result.intersectionDiagnostics.cycleAssemblyNearestStart,
                        result.intersectionDiagnostics.failureDomain.segmentA,
                        result.intersectionDiagnostics.failureDomain.segmentB,
                        result.intersectionDiagnostics.failureDepth);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(result.sourceIntersections == 1);
                REQUIRE(result.branches.size() == (grow ? 1u : 2u));
                checkRegionPick(source, result, options, apply({grow ? 30.0 : 15.0, 0}));
                const CycleCheck check = checkCycles(result, referencePoints, rule, distance, grow);
                CAPTURE(check.worstDistance, check.worstPoint, check.wrongSide, check.areas);
                CHECK(check.closed);
                CHECK(check.worstDistance < 0.02 * transform.scale);
                CHECK(check.wrongSide == 0);
                REQUIRE(check.areas.size() == result.branches.size());
                for (const double area : check.areas) CHECK(area > 0.0);
            }
        }
    }
}

TEST_CASE("Five-crossing straight polyline regions grow and erode under both fill rules",
          "[curve-offset][region][polyline][self-crossing][multi-crossing]") {
    std::vector<RS_Vector> points;
    for (const int index : {0, 2, 4, 1, 3}) {
        const double angle = -0.5 * M_PI + 2.0 * M_PI * index / 5.0;
        points.emplace_back(10.0 * std::cos(angle), 10.0 * std::sin(angle));
    }

    std::vector<std::vector<std::pair<double, RS_Vector>>> cuts(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        cuts[i].emplace_back(0.0, points[i]);
        cuts[i].emplace_back(1.0, points[(i + 1) % points.size()]);
    }
    const auto cross = [](const RS_Vector& a, const RS_Vector& b) { return a.x * b.y - a.y * b.x; };
    for (std::size_t i = 0; i < points.size(); ++i) {
        for (std::size_t j = i + 1; j < points.size(); ++j) {
            if ((i + 1) % points.size() == j || (j + 1) % points.size() == i) continue;
            const RS_Vector a = points[i];
            const RS_Vector b = points[(i + 1) % points.size()];
            const RS_Vector c = points[j];
            const RS_Vector d = points[(j + 1) % points.size()];
            const RS_Vector r = b - a;
            const RS_Vector s = d - c;
            const double denominator = cross(r, s);
            REQUIRE(denominator != 0.0);
            const double t = cross(c - a, s) / denominator;
            const double u = cross(c - a, r) / denominator;
            if (t > 0.0 && t < 1.0 && u > 0.0 && u < 1.0) {
                const RS_Vector point = a + r * t;
                cuts[i].emplace_back(t, point);
                cuts[j].emplace_back(u, point);
            }
        }
    }
    std::vector<RS_Vector> nodedReference;
    for (auto& edgeCuts : cuts) {
        std::sort(edgeCuts.begin(), edgeCuts.end(), [](const auto& a, const auto& b) {
            return a.first < b.first;
        });
        for (std::size_t i = 0; i + 1 < edgeCuts.size(); ++i) nodedReference.push_back(edgeCuts[i].second);
    }

    struct Frame {
        const char* name;
        double scale;
        double angle;
        RS_Vector origin;
        bool reverse;
        double requestedTolerance;
    };
    for (const Frame& frame : {
             Frame{"unit origin", 1.0, 0.0, {0, 0}, false, 0.0},
             Frame{"unit reverse", 1.0, 0.0, {0, 0}, true, 0.0},
             Frame{"high-origin reverse", 1.0, 0.0, {1e9, -2e9}, true, 5e-5}}) {
        const double cosine = std::cos(frame.angle);
        const double sine = std::sin(frame.angle);
        const auto transform = [&](const RS_Vector& point) {
            return frame.origin + RS_Vector{frame.scale * (cosine * point.x - sine * point.y),
                                             frame.scale * (sine * point.x + cosine * point.y)};
        };
        std::vector<RS_Vector> sourcePoints;
        std::vector<RS_Vector> reference;
        sourcePoints.reserve(points.size());
        reference.reserve(nodedReference.size());
        for (const RS_Vector& point : points) sourcePoints.push_back(transform(point));
        for (const RS_Vector& point : nodedReference) reference.push_back(transform(point));
        if (frame.reverse) {
            std::reverse(sourcePoints.begin(), sourcePoints.end());
            std::reverse(reference.begin(), reference.end());
        }

        RS_Polyline source;
        for (const RS_Vector& point : sourcePoints) source.addVertex(point);
        source.setClosed(true);
        source.endPolyline();
        const QList<RS_Vector> originalVertices = source.getVertexes();
        const double distance = 0.2 * frame.scale;
        for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
            for (const bool grow : {true, false}) {
                CAPTURE(frame.name, rule, grow);
                auto options = LC_CurveOffset::makeDirectOptions(
                    source, distance, frame.requestedTolerance);
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                options.fillRule = rule;
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source,
                    LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                                    distance),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(static_cast<int>(result.status), result.sourceIntersections,
                        static_cast<int>(result.intersectionDiagnostics.status),
                        static_cast<int>(result.intersectionDiagnostics.failureSite),
                        static_cast<int>(result.intersectionDiagnostics.cycleAssemblyFailure),
                        result.intersectionDiagnostics.regionArrangementWork.exactPrimitiveNoding,
                        result.intersectionDiagnostics.regionArrangementWork.intervalFallback,
                        result.intersectionDiagnostics.regionArrangementWork.intervalSolver.totalBoxPairs,
                        result.intersectionDiagnostics.regionArrangementWork.intervalSolver.generatedItems,
                        result.intersectionDiagnostics.failureDomain.segmentA,
                        result.intersectionDiagnostics.failureDomain.segmentB,
                        result.intersectionDiagnostics.failureDepth);
                if (frame.requestedTolerance > 0.0 && result.status != LC_CurveOffsetStatus::Ok) {
                    CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
                    CHECK(result.sourceIntersections == 5);
                    CHECK(result.intersectionDiagnostics.failureSite ==
                          LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::CandidateArrangement);
                    CHECK(result.intersectionDiagnostics.status == LC_IntersectionStatus::AmbiguousTopology);
                    CHECK(result.branches.empty());
                    continue;
                }
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(result.sourceIntersections == 5);
                const std::size_t expectedCycles = rule == LC_CurveFillRule::NonZero ? 1u : grow ? 2u : 5u;
                REQUIRE(result.branches.size() == expectedCycles);

                if (frame.requestedTolerance == 0.0) {
                    // The star winds twice about its centre. Only NonZero fills it.
                    const bool centre = grow == (rule == LC_CurveFillRule::EvenOdd);
                    checkRegionPick(source, result, options, centre ? frame.origin : transform({0, grow ? 15.0 : -8.0}));
                }

                const CycleCheck check = checkCycles(result, reference, rule, distance, grow);
                CAPTURE(check.worstDistance, check.worstPoint, check.wrongSide, check.areas);
                CHECK(check.closed);
                CHECK(check.worstDistance < 0.02 * frame.scale);
                CHECK(check.wrongSide == 0);
                REQUIRE(check.areas.size() == result.branches.size());
                const auto positive = std::count_if(check.areas.begin(), check.areas.end(),
                                                    [](const double area) { return area > 0.0; });
                const auto negative = std::count_if(check.areas.begin(), check.areas.end(),
                                                    [](const double area) { return area < 0.0; });
                CHECK(positive == (rule == LC_CurveFillRule::EvenOdd && !grow ? 5 : 1));
                CHECK(negative == (rule == LC_CurveFillRule::EvenOdd && grow ? 1 : 0));
            }
        }
        REQUIRE(source.getVertexes().size() == originalVertices.size());
        for (int i = 0; i < originalVertices.size(); ++i) {
            CHECK(source.getVertex(i).distanceTo(originalVertices[i]) == 0.0);
        }
    }
}

TEST_CASE("Mixed line and arc bow-tie regions use exact arc noding",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge]") {
    RS_Polyline source;
    source.addVertex({20, 10});
    source.addVertex({20, -10}, -0.5);
    source.addVertex({-20, 10});
    source.addVertex({-20, -10});
    source.setClosed(true);
    source.endPolyline();
    const QList<RS_Vector> originalVertices = source.getVertexes();
    const std::vector<RS_Vector> polygon = polygonOf(source);

    for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        for (const bool grow : {true, false}) {
            auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
            options.mode = LC_CurveOffsetMode::RegionBoundary;
            options.fillRule = rule;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(
                            grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, 0.5),
                options, LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(grow, static_cast<int>(rule), static_cast<int>(result.status), result.sourceIntersections,
                    result.branches.size(), static_cast<int>(result.intersectionDiagnostics.stage),
                    static_cast<int>(result.intersectionDiagnostics.status),
                    result.intersectionDiagnostics.failureDomain.segmentA,
                    result.intersectionDiagnostics.failureDomain.segmentB,
                    result.intersectionDiagnostics.failureDepth);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.sourceIntersections == 1);
            if (grow) CHECK(result.branches.size() == 1);
            else CHECK(result.branches.size() == 2);
            checkRegionPick(source, result, options, {grow ? 40.0 : 19.0, 0});
            const CycleCheck check = checkCycles(result, polygon, rule, 0.5, grow, true);
            CHECK(check.closed);
            CHECK(check.worstDistance < 0.04);
            CHECK(check.wrongSide == 0);
            for (const double area : check.areas) {
                CHECK(area > 0.0);
            }
            CHECK(source.getVertexes().size() == originalVertices.size());
            for (int i = 0; i < originalVertices.size(); ++i) {
                CHECK(source.getVertex(i).distanceTo(originalVertices[i]) == 0.0);
            }
        }
    }
}

TEST_CASE("Positive-bulge bow-tie mixed-frame successes are independently checked",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge]") {
    for (const int frame : {0, 1, 2, 3}) {
        RS_Polyline source;
        source.addVertex({20, 10});
        source.addVertex({20, -10}, 0.5);
        source.addVertex({-20, 10});
        source.addVertex({-20, -10});
        source.setClosed(true);
        source.endPolyline();
        if (frame == 1 || frame == 3)
            source.rotate({0, 0}, M_PI / 7.0);
        if (frame == 2 || frame == 3)
            source.move({123.25, -2000000.5});
        const QList<RS_Vector> originalVertices = source.getVertexes();
        const std::vector<RS_Vector> polygon = polygonOf(source);

        for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
            for (const bool grow : {false, true}) {
                auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                options.fillRule = rule;
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(
                                grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, 0.5),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(frame, grow, static_cast<int>(rule), static_cast<int>(result.status),
                        static_cast<int>(result.intersectionDiagnostics.failureSite),
                        static_cast<int>(result.intersectionDiagnostics.stage),
                        static_cast<int>(result.intersectionDiagnostics.status),
                        result.intersectionDiagnostics.failureDomain.segmentA,
                        result.intersectionDiagnostics.failureDomain.segmentB);
                CHECK(result.intersectionDiagnostics.failureSite ==
                      LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::None);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.branches.size() == (grow ? 1u : 2u));
                if (frame == 0) checkRegionPick(source, result, options, {grow ? 40.0 : 19.0, 0});
                else checkRegionEntities(source, result, options);
                const CycleCheck check = checkCycles(result, polygon, rule, 0.5, grow, true);
                CHECK(check.closed);
                CHECK(check.worstDistance < 0.04);
                CHECK(check.wrongSide == 0);
                REQUIRE(check.areas.size() == result.branches.size());
                for (const double area : check.areas) CHECK(area > 0.0);
                CHECK(source.getVertexes().size() == originalVertices.size());
                for (int i = 0; i < originalVertices.size(); ++i) {
                    CHECK(source.getVertex(i).distanceTo(originalVertices[i]) == 0.0);
                }
            }
        }
    }
}

TEST_CASE("Rotated mixed-bulge endpoint recovery respects the intersection work budget",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge][budget]") {
    RS_Polyline source;
    source.addVertex({20, 10});
    source.addVertex({20, -10}, 0.5);
    source.addVertex({-20, 10});
    source.addVertex({-20, -10});
    source.setClosed(true);
    source.endPolyline();
    source.rotate({0, 0}, M_PI / 7.0);
    const std::vector<RS_Vector> polygon = polygonOf(source);

    std::vector<std::size_t> limits{1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024};
    const auto defaultOptions = LC_CurveOffset::makeDirectOptions(source, 0.5);
    limits.push_back(defaultOptions.maxIntersectionPairs);
    std::sort(limits.begin(), limits.end());
    limits.erase(std::unique(limits.begin(), limits.end()), limits.end());

    std::size_t fallbackCells = 0;
    for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        std::size_t successfulLimits = 0;
        for (const std::size_t limit : limits) {
            CAPTURE(static_cast<int>(rule), limit);
            auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
            options.mode = LC_CurveOffsetMode::RegionBoundary;
            options.fillRule = rule;
            options.maxIntersectionPairs = limit;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5),
                options, LC_CurveOffset::makeDirectSourceBudget());

            const auto& phases = result.intersectionDiagnostics.regionArrangementWork;
            if (phases.evaluated) {
                CHECK(phases.exact.totalBoxPairs + phases.intervalSolver.totalBoxPairs ==
                      result.intersectionDiagnostics.work.totalBoxPairs);
                CHECK(phases.exact.generatedItems + phases.intervalSolver.generatedItems ==
                      result.intersectionDiagnostics.work.generatedItems);
                CHECK((phases.exactPrimitiveNoding || !phases.intervalFallback));
                if (phases.intervalFallback) ++fallbackCells;
            }
            CHECK(result.intersectionDiagnostics.work.totalBoxPairs +
                      result.intersectionDiagnostics.nodeMatchComparisons <= limit);
            CHECK(result.intersectionDiagnostics.work.generatedItems <= 65536);
            if (result.status == LC_CurveOffsetStatus::Ok) {
                ++successfulLimits;
                REQUIRE(result.branches.size() == 2);
                const CycleCheck check = checkCycles(
                    result, polygon, rule, 0.5, false, true);
                CHECK(check.closed);
                CHECK(check.worstDistance < 0.04);
                CHECK(check.wrongSide == 0);
            } else {
                CHECK((result.status == LC_CurveOffsetStatus::LimitExceeded ||
                       result.status == LC_CurveOffsetStatus::AmbiguousTopology));
                CHECK(result.branches.empty());
            }
        }
        CHECK(successfulLimits > 0);
    }
    CAPTURE(fallbackCells);
    CHECK(fallbackCells == 0);
}

TEST_CASE("Negative-bulge RegionBoundary obeys the shared intersection work cap",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge][budget]") {
    for (const int frame : {0, 1, 2, 3}) {
        RS_Polyline source;
        source.addVertex({20, 10});
        source.addVertex({20, -10}, -0.5);
        source.addVertex({-20, 10});
        source.addVertex({-20, -10});
        source.setClosed(true);
        source.endPolyline();
        if (frame == 1 || frame == 3)
            source.rotate({0, 0}, M_PI / 7.0);
        if (frame == 2 || frame == 3)
            source.move({123.25, -2000000.5});
        const std::vector<RS_Vector> polygon = polygonOf(source);

        const auto defaultOptions = LC_CurveOffset::makeDirectOptions(source, 0.5);
        const std::vector<std::size_t> limits{1, 16, 256, defaultOptions.maxIntersectionPairs};
        for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
            for (const bool grow : {false, true}) {
                for (const std::size_t limit : limits) {
                    CAPTURE(frame, grow, static_cast<int>(rule), limit);
                    auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
                    options.mode = LC_CurveOffsetMode::RegionBoundary;
                    options.fillRule = rule;
                    options.maxIntersectionPairs = limit;
                    const auto result = LC_CurveOffset::buildDirectBranches(
                        source, LC_CurveOffset::makeSideRequest(
                                    grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, 0.5),
                        options, LC_CurveOffset::makeDirectSourceBudget());

                    const auto& phases = result.intersectionDiagnostics.regionArrangementWork;
                    if (phases.evaluated) {
                        CHECK(phases.exact.totalBoxPairs + phases.intervalSolver.totalBoxPairs ==
                              result.intersectionDiagnostics.work.totalBoxPairs);
                        CHECK(phases.exact.generatedItems + phases.intervalSolver.generatedItems ==
                              result.intersectionDiagnostics.work.generatedItems);
                        CHECK((phases.exactPrimitiveNoding || !phases.intervalFallback));
                    }
                    CHECK(result.intersectionDiagnostics.work.totalBoxPairs +
                              result.intersectionDiagnostics.nodeMatchComparisons <= limit);
                    CHECK(result.intersectionDiagnostics.work.generatedItems <= 65536);
                    if (result.status == LC_CurveOffsetStatus::Ok) {
                        REQUIRE(result.branches.size() == (grow ? 1u : 2u));
                        const CycleCheck check = checkCycles(result, polygon, rule, 0.5, grow, true);
                        CHECK(check.closed);
                        CHECK(check.worstDistance < 0.04);
                        CHECK(check.wrongSide == 0);
                    } else {
                        CHECK((result.status == LC_CurveOffsetStatus::LimitExceeded ||
                               result.status == LC_CurveOffsetStatus::AmbiguousTopology));
                        CHECK(result.branches.empty());
                    }
                }
            }
        }
    }
}

TEST_CASE("Positive-bulge RegionBoundary obeys the shared work cap across frames",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge][budget]") {
    for (const int frame : {0, 1, 2, 3}) {
        RS_Polyline source;
        source.addVertex({20, 10});
        source.addVertex({20, -10}, 0.5);
        source.addVertex({-20, 10});
        source.addVertex({-20, -10});
        source.setClosed(true);
        source.endPolyline();
        if (frame == 1 || frame == 3)
            source.rotate({0, 0}, M_PI / 7.0);
        if (frame == 2 || frame == 3)
            source.move({123.25, -2000000.5});
        const std::vector<RS_Vector> polygon = polygonOf(source);

        const auto defaultOptions = LC_CurveOffset::makeDirectOptions(source, 0.5);
        const std::vector<std::size_t> limits{1, 64, defaultOptions.maxIntersectionPairs};
        for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
            for (const bool grow : {false, true}) {
                for (const std::size_t limit : limits) {
                    CAPTURE(frame, grow, static_cast<int>(rule), limit);
                    auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
                    options.mode = LC_CurveOffsetMode::RegionBoundary;
                    options.fillRule = rule;
                    options.maxIntersectionPairs = limit;
                    const auto result = LC_CurveOffset::buildDirectBranches(
                        source, LC_CurveOffset::makeSideRequest(
                                    grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, 0.5),
                        options, LC_CurveOffset::makeDirectSourceBudget());

                    const auto& phases = result.intersectionDiagnostics.regionArrangementWork;
                    if (phases.evaluated) {
                        CHECK(phases.exact.totalBoxPairs + phases.intervalSolver.totalBoxPairs ==
                              result.intersectionDiagnostics.work.totalBoxPairs);
                        CHECK(phases.exact.generatedItems + phases.intervalSolver.generatedItems ==
                              result.intersectionDiagnostics.work.generatedItems);
                        CHECK((phases.exactPrimitiveNoding || !phases.intervalFallback));
                    }
                    CHECK(result.intersectionDiagnostics.work.totalBoxPairs +
                              result.intersectionDiagnostics.nodeMatchComparisons <= limit);
                    CHECK(result.intersectionDiagnostics.work.generatedItems <= 65536);
                    if (result.status == LC_CurveOffsetStatus::Ok) {
                        REQUIRE(result.branches.size() == (grow ? 1u : 2u));
                        const CycleCheck check = checkCycles(result, polygon, rule, 0.5, grow, true);
                        CHECK(check.closed);
                        CHECK(check.worstDistance < 0.04);
                        CHECK(check.wrongSide == 0);
                    } else {
                        CHECK((result.status == LC_CurveOffsetStatus::LimitExceeded ||
                               result.status == LC_CurveOffsetStatus::AmbiguousTopology));
                        CHECK(result.branches.empty());
                    }
                }
            }
        }
    }
}

TEST_CASE("Negative-bulge bow-tie frames return checked cycles or atomic refusals",
          "[curve-offset][region][polyline][self-crossing][mixed-bulge]") {
    for (const int frame : {0, 1, 2, 3}) {
        RS_Polyline source;
        source.addVertex({20, 10});
        source.addVertex({20, -10}, -0.5);
        source.addVertex({-20, 10});
        source.addVertex({-20, -10});
        source.setClosed(true);
        source.endPolyline();
        if (frame == 1 || frame == 3)
            source.rotate({0, 0}, M_PI / 7.0);
        if (frame == 2 || frame == 3)
            source.move({123.25, -2000000.5});
        const QList<RS_Vector> originalVertices = source.getVertexes();
        const std::vector<RS_Vector> polygon = polygonOf(source);

        for (const LC_CurveFillRule rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
            for (const bool grow : {false, true}) {
                auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                options.fillRule = rule;
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(
                                grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, 0.5),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(frame, grow, static_cast<int>(rule), static_cast<int>(result.status),
                        static_cast<int>(result.intersectionDiagnostics.failureSite),
                        static_cast<int>(result.intersectionDiagnostics.stage),
                        static_cast<int>(result.intersectionDiagnostics.status),
                        result.intersectionDiagnostics.failureDomain.segmentA,
                        result.intersectionDiagnostics.failureDomain.segmentB);
                CHECK(result.status == LC_CurveOffsetStatus::Ok);
                if (result.status == LC_CurveOffsetStatus::Ok) {
                    CHECK(result.intersectionDiagnostics.failureSite ==
                          LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::None);
                    REQUIRE(result.branches.size() == (grow ? 1u : 2u));
                    checkRegionEntities(source, result, options);
                    const CycleCheck check = checkCycles(result, polygon, rule, 0.5, grow, true);
                    CHECK(check.closed);
                    CHECK(check.worstDistance < 0.04);
                    CHECK(check.wrongSide == 0);
                    REQUIRE(check.areas.size() == result.branches.size());
                    for (const double area : check.areas) CHECK(area > 0.0);
                } else {
                    CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
                    CHECK(result.intersectionDiagnostics.failureSite !=
                          LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite::None);
                    CHECK(result.branches.empty());
                }
                CHECK(source.getVertexes().size() == originalVertices.size());
                for (int i = 0; i < originalVertices.size(); ++i) {
                    CHECK(source.getVertex(i).distanceTo(originalVertices[i]) == 0.0);
                }
            }
        }
    }
}

TEST_CASE("The fill rule decides whether a doubly wound lobe is a hole", "[curve-offset][region]") {
    const RS_Spline source = closedSpline(limacon());
    const std::vector<RS_Vector> polygon = polygonOf(source);
    REQUIRE(winding(polygon, RS_Vector{3.0, 0.0}) == 2); // inside the inner loop

    // NonZero: the inner loop is part of the region, which grows to its outline alone
    const LC_CurveOffsetGeometryResult nonZero = region(source, 1.0, true, LC_CurveFillRule::NonZero);
    REQUIRE(nonZero.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(nonZero.branches.size() == 1);
    const CycleCheck solid = checkCycles(nonZero, polygon, LC_CurveFillRule::NonZero, 1.0, true);
    CHECK(solid.closed);
    CHECK(solid.worstDistance < 0.02);
    CHECK(solid.wrongSide == 0);

    // EvenOdd: the inner loop is a hole, whose boundary runs clockwise and shrinks as the region grows
    const LC_CurveOffsetGeometryResult evenOdd = region(source, 1.0, true, LC_CurveFillRule::EvenOdd);
    REQUIRE(evenOdd.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(evenOdd.branches.size() == 2);
    const CycleCheck holed = checkCycles(evenOdd, polygon, LC_CurveFillRule::EvenOdd, 1.0, true);
    CHECK(holed.closed);
    CHECK(holed.worstDistance < 0.02);
    CHECK(holed.wrongSide == 0);
    const auto [smaller, larger] = std::minmax_element(holed.areas.begin(), holed.areas.end(),
                                                       [](double l, double r) { return std::abs(l) < std::abs(r); });
    CHECK(*smaller < 0.0);
    CHECK(*larger > 0.0);
}

TEST_CASE("A region does not depend on the direction of its source", "[curve-offset][region]") {
    std::vector<RS_Vector> reversed = g_bowTie;
    std::reverse(reversed.begin(), reversed.end());
    const RS_Spline forward = closedSpline(g_bowTie);
    const RS_Spline backward = closedSpline(reversed);
    for (const bool grow : {true, false}) {
        const LC_CurveOffsetGeometryResult a = region(forward, 1.0, grow);
        const LC_CurveOffsetGeometryResult b = region(backward, 1.0, grow);
        REQUIRE(a.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(a.branches.size() == b.branches.size());
        const CycleCheck ca = checkCycles(a, polygonOf(forward), LC_CurveFillRule::NonZero, 1.0, grow);
        const CycleCheck cb = checkCycles(b, polygonOf(backward), LC_CurveFillRule::NonZero, 1.0, grow);
        // the same cycles, both counter-clockwise around what they bound
        std::vector<double> areasA = ca.areas;
        std::vector<double> areasB = cb.areas;
        std::sort(areasA.begin(), areasA.end());
        std::sort(areasB.begin(), areasB.end());
        for (size_t i = 0; i < areasA.size(); ++i) {
            CHECK(std::abs(areasA[i] - areasB[i]) < 1e-3 * std::abs(areasA[i]));
        }
    }
}

TEST_CASE("A pinched or tiny region gives cycles or an explicit ambiguity", "[curve-offset][region]") {
    // Shrinking a peanut by exactly half its waist pinches it to a point; a
    // bow tie with one tiny lobe has a face barely larger than the tolerance.
    const RS_Spline peanut = closedSpline({{-24, 0}, {-20, 12}, {-10, 14}, {-4, 4}, {4, 4}, {10, 14}, {20, 12},
                                           {24, 0}, {20, -12}, {10, -14}, {4, -4}, {-4, -4}, {-10, -14},
                                           {-20, -12}});
    const std::vector<RS_Vector> peanutPolygon = polygonOf(peanut);
    double halfWidth = RS_MAXDOUBLE;
    for (const RS_Vector& p : peanutPolygon) {
        if (std::abs(p.x) < 0.5 && p.y > 0.0) {
            halfWidth = std::min(halfWidth, p.y);
        }
    }
    const RS_Spline tinyLobe = closedSpline({{20, 10}, {20, -10}, {-1, 0.5}, {-1, -0.5}});
    struct Case {
        const RS_Spline* source;
        double d;
        bool grow;
    };
    for (const Case& c : {Case{&peanut, halfWidth, false}, Case{&tinyLobe, 0.5, true}, Case{&tinyLobe, 0.05, false}}) {
        const LC_CurveOffsetGeometryResult result = region(*c.source, c.d, c.grow);
        INFO("distance " << c.d << (c.grow ? " grow" : " shrink"));
        CHECK((result.status == LC_CurveOffsetStatus::Ok || result.status == LC_CurveOffsetStatus::AmbiguousTopology));
        if (result.status == LC_CurveOffsetStatus::Ok) {
            const CycleCheck check =
                checkCycles(result, polygonOf(*c.source), LC_CurveFillRule::NonZero, c.d, c.grow);
            CHECK(check.closed);
            CHECK(check.wrongSide == 0);
        }
        else {
            CHECK(result.branches.empty());
        }
    }
}

TEST_CASE("Region cycles materialize, their corner arcs as circles", "[curve-offset][region]") {
    // At a crossing opposite sectors are equal, so a region covering two of the
    // four needs no arc; one covering three, as the limacon's under NonZero,
    // has a reflex corner there, which shrinking rounds with an arc.
    const RS_Spline source = closedSpline(limacon());
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, 1.0);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(geometry.branches.size() == 1);
    size_t arcs = 0;
    for (const LC_OffsetCubicPiece& piece : geometry.branches.front().cubicPieces) {
        if (piece.provenance.arcCentre.valid) {
            ++arcs;
            CHECK(bezierAt(piece.bezier, 0.5).distanceTo(piece.provenance.arcCentre) ==
                  Catch::Approx(1.0).margin(1e-6));
        }
    }
    CHECK(arcs > 0);
    const CycleCheck check = checkCycles(geometry, polygonOf(source), LC_CurveFillRule::NonZero, 1.0, false);
    CHECK(check.closed);
    CHECK(check.worstDistance < 0.02);
    CHECK(check.wrongSide == 0);
    CHECK(check.areas.front() > 0.0);

    const LC_CurveOffsetMaterializationResult entities =
        LC_CurveOffset::materializeBranches(source, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(entities.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(entities.entities.empty());
    CHECK(entities.entities.back()->getEndpoint() == entities.entities.front()->getStartpoint());
    for (size_t i = 1; i < entities.entities.size(); ++i) {
        CHECK(entities.entities[i]->getStartpoint() == entities.entities[i - 1]->getEndpoint());
    }
}

TEST_CASE("A crossing inside the region gets no corner arc", "[curve-offset][region]") {
    // A rosette winding three times: its inner crossing has windings 1, 2, 2
    // and 3 around it, all in the NonZero region, some 8.6 inside its boundary.
    std::vector<RS_Vector> controls;
    for (int k = 0; k < 36; ++k) {
        const double a = k * M_PI / 6.0;
        const double r = 30.0 + 6.0 * std::cos(a / 3.0);
        controls.emplace_back(r * std::cos(a), r * std::sin(a));
    }
    const RS_Spline rosette = closedSpline(controls);
    const std::vector<RS_Vector> polygon = polygonOf(rosette);
    // the node deeper than twice the distance, and between once and twice it
    for (const double d : {2.0, 5.0}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult result = region(rosette, d, false);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, d, false);
        CHECK(check.closed);
        CHECK(check.worstDistance < 0.02);
        CHECK(check.wrongSide == 0);
        CHECK(check.areas.front() > 0.0);
    }
}

TEST_CASE("A closed spline whose last span is straight grows and shrinks", "[curve-offset][region]") {
    // The span ending at the seam is the segment (10, 0)-(20, 0): the offset's
    // first and last pieces meet at the seam, a join rather than a contact.
    const RS_Spline source = closedSpline({{10, 0}, {20, 0}, {30, 0}, {40, 15}, {20, 30}, {-10, 15}, {0, 0}});
    const std::vector<RS_Vector> polygon = polygonOf(source);
    for (const bool grow : {true, false}) {
        INFO((grow ? "grow" : "shrink"));
        const LC_CurveOffsetGeometryResult result = region(source, 2.0, grow);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, 2.0, grow);
        CHECK(check.closed);
        CHECK(check.worstDistance < 0.02);
        CHECK(check.wrongSide == 0);
    }
}

TEST_CASE("Region pieces name the source span their parameters lie in", "[curve-offset][region]") {
    const RS_Spline bowTie = closedSpline(g_bowTie);
    const std::vector<double> breaks = bowTie.getBreakParameters();
    for (const bool grow : {true, false}) {
        const LC_CurveOffsetGeometryResult result = region(bowTie, 1.0, grow);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        for (const LC_OffsetBranch& cycle : result.branches) {
            for (const LC_OffsetCubicPiece& piece : cycle.cubicPieces) {
                const LC_OffsetBranchProvenance& p = piece.provenance;
                if (p.arcCentre.valid) {
                    continue;
                }
                REQUIRE(p.sourceSpan + 1 < breaks.size());
                CHECK(std::min(p.sourceT0, p.sourceT1) >= breaks[p.sourceSpan]);
                CHECK(std::max(p.sourceT0, p.sourceT1) <= breaks[p.sourceSpan + 1]);
            }
        }
    }
}

TEST_CASE("A direction point grows from outside, shrinks from inside, and on the curve has no side",
          "[curve-offset][region]") {
    const RS_Spline ring = closedSpline(g_ring);
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(ring.getParameterDomain(t0, t1));
    LC_CurveJet j;
    REQUIRE(ring.tryEvaluateJet(t0 + 0.37 * (t1 - t0), LC_CurveEvaluationSide::Interior, j));
    // the ring turns counter-clockwise: outside is to the right
    const RS_Vector outward = RS_Vector{j.first.y, -j.first.x} / j.first.magnitude();
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(ring, 2.0);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto towards = [&](const RS_Vector& point) {
        return LC_CurveOffset::buildDirectBranches(ring, LC_CurveOffset::makeDirectionRequest(point, 2.0), options,
                                                   LC_CurveOffset::makeDirectSourceBudget());
    };
    const LC_CurveOffsetGeometryResult out = towards(j.point + outward * 1.0);
    REQUIRE(out.status == LC_CurveOffsetStatus::Ok);
    CHECK(out.signedDistance > 0.0);
    const LC_CurveOffsetGeometryResult in = towards(j.point - outward * 1.0);
    REQUIRE(in.status == LC_CurveOffsetStatus::Ok);
    CHECK(in.signedDistance < 0.0);
    CHECK(towards(j.point + outward * 1e-9).status == LC_CurveOffsetStatus::AmbiguousSide);
}

TEST_CASE("A boundary fragment across the seam is one stretch of the source", "[curve-offset][region]") {
    // Knots in tenths: shifting a parameter past the seam by the domain's
    // length must still land on the source's knots.
    RS_SplineData tenths(3, true);
    tenths.type = RS_SplineData::SplineType::WrappedClosed;
    tenths.controlPoints = {{20, -10}, {-20, 10}, {-20, -10}, {20, 10}, {20, -10}, {-20, 10}, {-20, -10}};
    tenths.weights.assign(tenths.controlPoints.size(), 1.0);
    for (int k = 0; k <= 10; ++k) {
        tenths.knotslist.push_back(k / 10.0);
    }
    const RS_Spline bowTie(nullptr, tenths);
    REQUIRE(bowTie.validate());
    // A bow tie whose span before the seam is straight: its seam fragment
    // joins a straight stretch to a curved one.
    const RS_Spline straightSeam =
        closedSpline({{-20, 10.0 / 3.0}, {-20, -10.0 / 3.0}, {-20, -10}, {20, 10}, {20, -10}, {-20, 10}});
    for (const RS_Spline* source : {&bowTie, &straightSeam}) {
        const std::vector<RS_Vector> polygon = polygonOf(*source);
        for (const bool grow : {true, false}) {
            INFO((source == &bowTie ? "tenths" : "straight seam") << (grow ? " grow" : " shrink"));
            const LC_CurveOffsetGeometryResult result = region(*source, 1.0, grow);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(result.sourceIntersections == 1);
            REQUIRE_FALSE(result.branches.empty());
            const CycleCheck check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, 1.0, grow);
            CHECK(check.closed);
            CHECK(check.worstDistance < 0.02);
            CHECK(check.wrongSide == 0);
        }
    }
}

TEST_CASE("A single interior cut wraps through the smooth seam", "[curve-offset][region][seam]") {
    RS_SplineData data(3, true);
    data.type = RS_SplineData::SplineType::WrappedClosed;
    data.controlPoints = {{6, 4}, {0, 4}, {0, 0}, {0, -4}, {6, -4}, {6, 0}, {6, 4}, {0, 4}, {0, 0}};
    data.weights.assign(data.controlPoints.size(), 1.);
    data.knotslist = {-3, -2, -1, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3};
    const RS_Spline source(nullptr, data);
    REQUIRE(source.validate());
    REQUIRE(source.getBreakParameters().size() == 3);
    const auto polygon = polygonOf(source);
    for (bool grow : {false, true}) {
        const auto result = region(source, .1, grow);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const auto check = checkCycles(result, polygon, LC_CurveFillRule::NonZero, .1, grow);
        CHECK(check.closed);
        CHECK(check.wrongSide == 0);
        CHECK(check.worstDistance < .002);
    }
}

TEST_CASE("A high-segment convex polyline has an exact inward region boundary", "[curve-offset][region][high-segment]") {
    constexpr unsigned segmentCount = 256;
    constexpr double radius = 10.0;
    constexpr double distance = 0.15;
    for (const bool reverse : {false, true}) {
        RS_Polyline source;
        std::vector<RS_Vector> vertices;
        for (unsigned i = 0; i < segmentCount; ++i) {
            const unsigned index = reverse ? segmentCount - i : i;
            const double angle = 2.0 * M_PI * static_cast<double>(index % segmentCount) / segmentCount;
            const RS_Vector point{radius * std::cos(angle), radius * std::sin(angle)};
            source.addVertex(point);
            vertices.push_back(point);
        }
        source.setClosed(true);
        source.endPolyline();

        LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
        options.mode = LC_CurveOffsetMode::RegionBoundary;
        const LC_CurveOffsetGeometryResult result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(reverse, static_cast<int>(result.status), result.sourceIntersections,
                result.intersectionDiagnostics.work.totalBoxPairs);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const LC_OffsetBranch& cycle = result.branches.front();
        REQUIRE(cycle.closed);
        REQUIRE(cycle.cubicPieces.size() == segmentCount);
        CHECK(cycle.cubicPieces.front().bezier[0] == cycle.cubicPieces.back().bezier[3]);
        CHECK(cycle.cubicPieces.front().provenance.signedDistance == (reverse ? -distance : distance));

        long double twiceArea = 0.0L;
        for (std::size_t i = 0; i < cycle.cubicPieces.size(); ++i) {
            const LC_OffsetCubicPiece& piece = cycle.cubicPieces[i];
            const std::size_t span = piece.provenance.sourceSpan;
            REQUIRE(span < vertices.size());
            const RS_Vector start = vertices[span];
            const RS_Vector direction = vertices[(span + 1) % vertices.size()] - start;
            const double length = direction.magnitude();
            REQUIRE(length > 0.0);
            for (const RS_Vector& point : {piece.bezier[0], piece.bezier[3]}) {
                CHECK(std::abs(RS_Vector::crossP(direction, point - start).z) / length ==
                      Catch::Approx(distance).margin(1e-10));
                const double projection = RS_Vector::dotP(point - start, direction) / direction.squared();
                CHECK(projection >= -1e-10);
                CHECK(projection <= 1.0 + 1e-10);
            }
            const RS_Vector a = piece.bezier[0];
            const RS_Vector b = piece.bezier[3];
            twiceArea += static_cast<long double>(a.x) * b.y - static_cast<long double>(a.y) * b.x;
        }
        CHECK(twiceArea > 0.0L);
    }

    RS_Polyline collapsedSource;
    for (unsigned i = 0; i < segmentCount; ++i) {
        const double angle = 2.0 * M_PI * static_cast<double>(i) / segmentCount;
        collapsedSource.addVertex({radius * std::cos(angle), radius * std::sin(angle)});
    }
    collapsedSource.setClosed(true);
    collapsedSource.endPolyline();
    LC_CurveOffsetOptions collapsedOptions = LC_CurveOffset::makeDirectOptions(collapsedSource, 10.1);
    collapsedOptions.mode = LC_CurveOffsetMode::RegionBoundary;
    const LC_CurveOffsetGeometryResult collapsed = LC_CurveOffset::buildDirectBranches(
        collapsedSource, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 10.1), collapsedOptions,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(collapsed.status == LC_CurveOffsetStatus::SingularOffset);
    CHECK(collapsed.branches.empty());
}

TEST_CASE("A concave polyline region grows and shrinks through its reflex corners",
          "[curve-offset][region][polyline][concave]") {
    const std::vector<RS_Vector> vertices{{0, 0}, {8, 0}, {8, 8}, {6, 8},
                                          {6, 2}, {2, 2}, {2, 8}, {0, 8}};
    RS_Polyline source;
    for (const RS_Vector& point : vertices) {
        source.addVertex(point);
    }
    source.setClosed(true);
    source.endPolyline();

    constexpr double distance = 0.5;
    for (const bool grow : {true, false}) {
        CAPTURE(grow);
        LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
        options.mode = LC_CurveOffsetMode::RegionBoundary;
        const LC_CurveOffsetGeometryResult result = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                            distance),
            options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(static_cast<int>(result.status), result.sourceIntersections,
                result.intersectionDiagnostics.work.totalBoxPairs);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        std::size_t circularCorners = 0;
        for (const LC_OffsetCubicPiece& piece : result.branches.front().cubicPieces) {
            circularCorners += piece.provenance.arcCentre.valid;
        }
        CAPTURE(result.branches.front().cubicPieces.size(), circularCorners);
        CHECK(circularCorners > 0);
        const CycleCheck check = checkCycles(result, vertices, LC_CurveFillRule::NonZero, distance, grow);
        CHECK(check.closed);
        CHECK(check.worstDistance < 1e-7);
        CHECK(check.wrongSide == 0);
        CHECK(check.areas.front() > 0.0);
    }
}

TEST_CASE("High-origin concave polyline regions preserve cycles in a local frame",
          "[curve-offset][region][polyline][concave][large-origin]") {
    const std::vector<RS_Vector> vertices{{0, 0}, {8, 0}, {8, 8}, {6, 8},
                                          {6, 2}, {2, 2}, {2, 8}, {0, 8}};
    constexpr double distance = 0.5;
    for (const double coordinate : {1e6, 1e9}) {
        for (const double angle : {0.0, 0.37}) {
            const RS_Vector origin{coordinate, -coordinate};
            const double cosine = std::cos(angle);
            const double sine = std::sin(angle);
            const auto transform = [&](const RS_Vector& point) {
                return origin + RS_Vector{cosine * point.x - sine * point.y,
                                          sine * point.x + cosine * point.y};
            };
            const auto toLocal = [&](const RS_Vector& point) {
                const RS_Vector shifted = point - origin;
                return RS_Vector{cosine * shifted.x + sine * shifted.y,
                                 -sine * shifted.x + cosine * shifted.y};
            };

            RS_Polyline source;
            for (const RS_Vector& point : vertices) {
                const RS_Vector transformed = transform(point);
                source.addVertex(transformed);
            }
            source.setClosed(true);
            source.endPolyline();
            const QList<RS_Vector> originalVertices = source.getVertexes();

            for (const bool grow : {true, false}) {
                CAPTURE(coordinate, angle, grow);
                LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
                options.mode = LC_CurveOffsetMode::RegionBoundary;
                auto result = LC_CurveOffset::buildDirectBranches(
                    source,
                    LC_CurveOffset::makeSideRequest(
                        grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left, distance),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                CAPTURE(static_cast<int>(result.status),
                        static_cast<int>(result.intersectionDiagnostics.failureSite),
                        static_cast<int>(result.intersectionDiagnostics.stage));
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.branches.size() == 1);
                for (LC_OffsetBranch& branch : result.branches) {
                    for (LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                        for (RS_Vector& point : piece.bezier) point = toLocal(point);
                        if (piece.provenance.arcCentre.valid)
                            piece.provenance.arcCentre = toLocal(piece.provenance.arcCentre);
                    }
                }
                const CycleCheck check = checkCycles(result, vertices, LC_CurveFillRule::NonZero,
                                                     distance, grow);
                CHECK(check.closed);
                CHECK(check.worstDistance < 1e-6);
                CHECK(check.wrongSide == 0);
                REQUIRE(check.areas.size() == 1);
                CHECK(check.areas.front() > 0.0);
            }
            REQUIRE(source.getVertexes().size() == originalVertices.size());
            for (int i = 0; i < originalVertices.size(); ++i) {
                CHECK(source.getVertex(i).distanceTo(originalVertices[i]) == 0.0);
            }
        }
    }
}

TEST_CASE("Region picks only retry boundary contact within one allowance",
          "[curve-offset][region][polyline][side]") {
    using namespace LC_CurveOffset;
    using Status = LC_CurveOffsetStatus;
    using Side = LC_CurveOffsetSide;
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({4, 0});
    source.addVertex({4, 4});
    source.addVertex({0, 4});
    auto options = makeDirectOptions(source, .2);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto edge = makeDirectionRequest({2, 0}, .2);
    CHECK(resolveRegionSide(source, edge, options, {2, 2}).status == Status::InvalidSource);
    source.setClosed(true);
    // Until endPolyline adds the missing closing edge the turn is fractional.
    // The alternate pick must not hide an unresolved winding.
    CHECK(resolveRegionSide(source, makeDirectionRequest({1, 2}, .2), options, {20, 20}).status ==
          Status::AmbiguousTopology);
    source.endPolyline();
    const auto outside = makeDirectionRequest({20, 20}, .2);
    const auto inside = makeDirectionRequest({2, 2}, .2);
    CHECK(resolveRegionSide(source, edge, options).status == Status::AmbiguousSide);
    CHECK(resolveRegionSide(source, edge, options, {4, 4}).status == Status::AmbiguousSide);
    CHECK(resolveRegionSide(source, edge, options, inside.directionPoint).side == Side::Left);
    CHECK(resolveRegionSide(source, inside, options, outside.directionPoint).side == Side::Left);
    const double tol = options.tolerance.classification;
    CHECK(resolveRegionSide(source, makeDirectionRequest({1, tol / 2}, .2), options).status == Status::AmbiguousSide);
    CHECK(resolveRegionSide(source, makeDirectionRequest({1, 2 * tol}, .2), options).side == Side::Left);
    CHECK(resolveSide(source, inside.directionPoint, options).status == Status::InvalidRequest);
    CHECK(resolveRegionSide(source, makeSideRequest(Side::Left, .2), options).status == Status::InvalidRequest);
    // One exact line span is enough to witness contact, including either end.
    options.maxDistanceMapBoxes = 1;
    for (const double x : {0., .31, 4.}) {
        const auto onEdge = makeDirectionRequest({x, tol / 2}, .2);
        CHECK(resolveRegionSide(source, onEdge, options).status == Status::AmbiguousSide);
    }
    options.maxDistanceMapBoxes = 3;
    CHECK(resolveRegionSide(source, inside, options, outside.directionPoint).status == Status::LimitExceeded);
    const auto limited = createEntities(source, inside, options, makeDirectSourceBudget());
    CHECK(limited.status == Status::LimitExceeded);
    CHECK(limited.entities.empty());
    options.maxDistanceMapBoxes = 4;
    CHECK(resolveRegionSide(source, outside, options).side == Side::Right);
    CHECK(resolveRegionSide(source, inside, options).side == Side::Left);
    CHECK(resolveRegionSide(source, makeDirectionRequest({1e200, 1e200}, .2), options).side == Side::Right);
    CHECK(resolveRegionSide(source, edge, options, outside.directionPoint).status == Status::LimitExceeded);
    options.maxDistanceMapBoxes = 5;
    CHECK(resolveRegionSide(source, edge, options, outside.directionPoint).side == Side::Right);
    CHECK(resolveRegionSide(source, makeDirectionRequest({0, 0}, .2), options,
                            inside.directionPoint).side == Side::Left);
    CHECK(buildDirectBranches(source, makeSideRequest(static_cast<Side>(-1), .2), options,
                              makeDirectSourceBudget()).status == Status::InvalidRequest);
    options.fillRule = static_cast<LC_CurveFillRule>(-1);
    CHECK(resolveRegionSide(source, outside, options).status == Status::InvalidRequest);
    CHECK(buildDirectBranches(source, makeSideRequest(Side::Left, .2), options,
                              makeDirectSourceBudget()).status == Status::InvalidRequest);
}

TEST_CASE("A pick on a circular child needs only the containing span",
          "[curve-offset][region][polyline][side]") {
    RS_Polyline ring;
    ring.addVertex({0, 0}, 1);
    ring.addVertex({4, 0}, 1);
    ring.setClosed(true);
    ring.endPolyline();
    auto options = LC_CurveOffset::makeDirectOptions(ring, .2);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    options.maxDistanceMapBoxes = 1;
    for (double angle : {0., .23, M_PI_2}) {
        const RS_Vector point{2 - 2 * std::cos(angle), -2 * std::sin(angle)};
        const auto request = LC_CurveOffset::makeDirectionRequest(point, .2);
        CHECK(LC_CurveOffset::resolveRegionSide(ring, request, options).status ==
              LC_CurveOffsetStatus::AmbiguousSide);
        CHECK(LC_CurveOffset::resolveRegionSide(ring, request, options, {2, 0}).status ==
              LC_CurveOffsetStatus::LimitExceeded);
    }
}

TEST_CASE("A dumbbell neck transition is bounded on both sides and refuses its singular boundary",
          "[curve-offset][region][polyline][concave][components][neck-boundary]") {
    const std::vector<RS_Vector> vertices{{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5},
                                          {8, 0}, {12, 0}, {12, 4}, {8, 4},
                                          {8, 2.5}, {4, 2.5}, {4, 4}, {0, 4}};
    const double distance = GENERATE(0.49, 0.5, 0.51, 0.6, 2.1);
    CAPTURE(distance);
    RS_Polyline source;
    for (const RS_Vector& point : vertices) source.addVertex(point);
    source.setClosed(true);
    source.endPolyline();

    auto options = LC_CurveOffset::makeDirectOptions(source, distance);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, distance),
        options, LC_CurveOffset::makeDirectSourceBudget());
    CAPTURE(static_cast<int>(result.status), result.branches.size(),
            result.intersectionDiagnostics.stage, result.intersectionDiagnostics.failureSite);

    CHECK(result.signedDistance == -distance);
    checkRegionPick(source, result, options, {2, 2});

    if (distance == 0.5) {
        CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(result.branches.empty());
        return;
    }

    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    if (distance == 2.1) {
        CHECK(result.branches.empty());
        return;
    }
    const std::size_t expectedCycles = distance < 0.5 ? 1 : 2;
    REQUIRE(result.branches.size() == expectedCycles);
    const CycleCheck check = checkCycles(result, vertices, LC_CurveFillRule::NonZero,
                                         distance, false);
    CHECK(check.closed);
    CHECK(check.worstDistance < 1e-7);
    CHECK(check.wrongSide == 0);
    REQUIRE(check.areas.size() == expectedCycles);
    for (const double area : check.areas) CHECK(area > 0.0);
}

TEST_CASE("Region erosion keeps both lobes across local frames and source seams",
          "[curve-offset][region][polyline][components][side]") {
    constexpr double distance = .6;
    const double angle = GENERATE(0.0, .37);
    const double translation = GENERATE(0.0, 1e9);
    const bool reverse = GENERATE(false, true);
    const double relative = GENERATE(0.0, 1e-4);
    CAPTURE(angle, translation, reverse, relative);
    const RS_Vector origin{translation, -translation};
    const RS_Vector x{std::cos(angle), std::sin(angle)};
    const RS_Vector y{-x.y, x.x};
    const auto world = [&](const RS_Vector& p) { return origin + x * p.x + y * p.y; };
    std::vector<RS_Vector> vertices{{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5}, {8, 0}, {12, 0},
                                    {12, 4}, {8, 4}, {8, 2.5}, {4, 2.5}, {4, 4}, {0, 4}};
    if (reverse) {
        std::reverse(vertices.begin(), vertices.end());
        std::rotate(vertices.begin(), vertices.begin() + 3, vertices.end());
    }
    RS_Polyline source;
    for (const auto& point : vertices) source.addVertex(world(point));
    source.setClosed(true);
    source.endPolyline();
    const double requested = relative ? LC_CurveOffset::toleranceFor(source, distance, relative) : 0.0;
    auto options = LC_CurveOffset::makeDirectOptions(source, distance, requested);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto edge = LC_CurveOffset::makeDirectionRequest(world({2, 0}), distance);
    const auto pick = LC_CurveOffset::resolveRegionSide(source, edge, options, world({2, 2}));
    REQUIRE(pick.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(pick.side == LC_CurveOffsetSide::Left);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(pick.side, distance), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() == 2);
    checkRegionEntities(source, result, options);
    int left = 0;
    int right = 0;
    for (const auto& branch : result.branches) {
        REQUIRE(branch.closed);
        std::vector<RS_Vector> polygon;
        for (const auto& piece : branch.cubicPieces) {
            for (int i = 0; i < 8; ++i) polygon.push_back(bezierAt(piece.bezier, i / 8.0));
        }
        const int a = winding(polygon, world({2, 2}));
        const int b = winding(polygon, world({10, 2}));
        CHECK(a + b == 1);
        CHECK(winding(polygon, world({6, 2})) == 0);
        left += a;
        right += b;
    }
    CHECK(left == 1);
    CHECK(right == 1);
}

TEST_CASE("Alternate straight bow-tie polylines produce correct region cycles",
          "[curve-offset][region][polyline][self-crossing]") {
    const std::vector<RS_Vector> vertices{{-20, -10}, {20, 10}, {-20, 10}, {20, -10}};
    RS_Polyline source;
    for (const RS_Vector& point : vertices) source.addVertex(point);
    source.setClosed(true);
    source.endPolyline();
    // Node the independent reference at the self-crossing; otherwise the
    // midpoint of each diagonal lies exactly at the crossing and is not a
    // valid point for classifying that edge's adjacent fill sectors.
    const std::vector<RS_Vector> polygon{{-20, -10}, {0, 0}, {20, 10},
                                         {-20, 10}, {0, 0}, {20, -10}};

    constexpr double distance = 1.0;
    for (const LC_CurveFillRule fillRule : {LC_CurveFillRule::EvenOdd, LC_CurveFillRule::NonZero}) {
        for (const bool grow : {false, true}) {
            CAPTURE(static_cast<int>(fillRule), grow);
            LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, distance);
            options.mode = LC_CurveOffsetMode::RegionBoundary;
            options.fillRule = fillRule;
            const auto result = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left,
                                                distance),
                options, LC_CurveOffset::makeDirectSourceBudget());
            CAPTURE(static_cast<int>(result.status), result.branches.size(),
                    static_cast<int>(result.intersectionDiagnostics.failureSite),
                    static_cast<int>(result.intersectionDiagnostics.stage),
                    result.intersectionDiagnostics.work.totalBoxPairs,
                    result.intersectionDiagnostics.work.generatedLeaves);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.branches.size() == (grow ? 1u : 2u));
            checkRegionPick(source, result, options, {0, grow ? 20.0 : 7.0});
            const CycleCheck check = checkCycles(result, polygon, fillRule, distance, grow);
            CAPTURE(check.worstPoint.x, check.worstPoint.y,
                    result.branches.front().cubicPieces.front().bezier[0].x,
                    result.branches.front().cubicPieces.front().bezier[0].y);
            CHECK(check.closed);
            CHECK(check.worstDistance < 1e-6);
            CHECK(check.wrongSide == 0);
            for (const double area : check.areas) CHECK(area > 0.0);
        }
    }
}

TEST_CASE("Region edge and pair limits admit the last permitted item",
          "[curve-offset][region][polyline][budget]") {
    using FailureSite = LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite;
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({8, 0});
    source.addVertex({8, 8});
    source.addVertex({0, 8});
    source.setClosed(true);
    source.endPolyline();
    auto options = LC_CurveOffset::makeDirectOptions(source, 1.0);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    options.maxOutputBranches = 1;
    auto budget = LC_CurveOffset::makeDirectSourceBudget();
    const auto build = [&](LC_CurveOffsetSide side) {
        return LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(side, 1.0),
                                                    options, budget);
    };

    SECTION("Convex erosion checks all four spans before the fast path") {
        options.maxArrangementEdges = 3;
        const auto refused = build(LC_CurveOffsetSide::Left);
        CHECK(refused.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(refused.branches.empty());
        options.maxArrangementEdges = 4;
        budget.maxCubicPieces = 3;
        const auto tooFewPieces = build(LC_CurveOffsetSide::Left);
        CHECK(tooFewPieces.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(tooFewPieces.intersectionDiagnostics.failureSite == FailureSite::CycleAssembly);
        CHECK(tooFewPieces.branches.empty());
        budget.maxCubicPieces = 4;
        const auto eroded = build(LC_CurveOffsetSide::Left);
        REQUIRE(eroded.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(eroded.branches.size() == 1);
        CHECK(eroded.branches.front().cubicPieces.size() == 4);
    }

    SECTION("The sample allowance is shared across the four identical line fits") {
        const auto grown = build(LC_CurveOffsetSide::Right);
        REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(grown.exactSamples >= 4);
        options.maxSamples = grown.exactSamples / 4;
        const auto exhausted = build(LC_CurveOffsetSide::Right);
        CHECK(exhausted.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(exhausted.intersectionDiagnostics.failureSite == FailureSite::CandidateOffsetGeneration);
        CHECK(exhausted.exactSamples == options.maxSamples);
        CHECK(exhausted.branches.empty());
        options.maxSamples = grown.exactSamples;
        CHECK(build(LC_CurveOffsetSide::Right).status == LC_CurveOffsetStatus::Ok);
    }

    SECTION("Growth needs four lines, four circles and two cuts per tangency") {
        options.maxArrangementEdges = 7;
        const auto tooFewCurves = build(LC_CurveOffsetSide::Right);
        CHECK(tooFewCurves.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(tooFewCurves.intersectionDiagnostics.failureSite == FailureSite::CandidateOffsetGeneration);
        options.maxArrangementEdges = 15;
        const auto tooFewCuts = build(LC_CurveOffsetSide::Right);
        CHECK(tooFewCuts.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(tooFewCuts.intersectionDiagnostics.failureSite == FailureSite::CandidateArrangement);
        CHECK(tooFewCuts.branches.empty());
        options.maxArrangementEdges = 16;
        const auto grown = build(LC_CurveOffsetSide::Right);
        REQUIRE(grown.status == LC_CurveOffsetStatus::Ok);
        CHECK(grown.offsetIntersections == 8);
        CHECK(grown.branches.size() == 1);

        const auto& diagnostics = grown.intersectionDiagnostics;
        // Each endpoint checks four nodes and the matching circle's two cuts.
        // Each kept edge checks all earlier duplicates and all eight successors.
        CHECK(diagnostics.nodeMatchComparisons == 8 * (4 + 2) + 8 * 7 / 2 + 8 * 8);
        const auto pairs = diagnostics.work.totalBoxPairs + diagnostics.nodeMatchComparisons;
        REQUIRE(pairs > 1);
        options.maxIntersectionPairs = pairs - 1;
        const auto exhausted = build(LC_CurveOffsetSide::Right);
        CHECK(exhausted.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(exhausted.intersectionDiagnostics.failureSite == FailureSite::CycleAssembly);
        CHECK(exhausted.branches.empty());
        options.maxIntersectionPairs = pairs;
        CHECK(build(LC_CurveOffsetSide::Right).status == LC_CurveOffsetStatus::Ok);
    }
}

TEST_CASE("Region crossing and cycle limits refuse partial bow-tie outputs",
          "[curve-offset][region][polyline][budget]") {
    using FailureSite = LC_CurveOffsetGeometryResult::IntersectionDiagnostics::FailureSite;
    RS_Polyline source;
    for (const RS_Vector& point : g_bowTie) source.addVertex(point);
    source.setClosed(true);
    source.endPolyline();
    auto options = LC_CurveOffset::makeDirectOptions(source, 1.0);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    auto budget = LC_CurveOffset::makeDirectSourceBudget();
    const auto erode = [&]() {
        return LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options, budget);
    };
    const auto edgeLimit = options.maxArrangementEdges;
    options.maxArrangementEdges = 5; // four spans, two additional crossing parameters
    const auto fragments = erode();
    CHECK(fragments.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(fragments.intersectionDiagnostics.failureSite == FailureSite::SourceSideClassification);
    CHECK(fragments.branches.empty());

    options.maxArrangementEdges = edgeLimit;
    options.maxArrangementFaces = 1; // no faces are enumerated
    options.maxOutputBranches = 1;
    const auto refused = erode();
    CHECK(refused.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(refused.intersectionDiagnostics.failureSite == FailureSite::CycleAssembly);
    CHECK(refused.branches.empty());
    options.maxOutputBranches = 2;
    const auto eroded = erode();
    REQUIRE(eroded.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(eroded.branches.size() == 2);

    const auto pieces = eroded.branches[0].cubicPieces.size() + eroded.branches[1].cubicPieces.size();
    budget.maxCubicPieces = pieces - 1;
    const auto shortByOne = erode();
    CHECK(shortByOne.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(shortByOne.intersectionDiagnostics.failureSite == FailureSite::CycleAssembly);
    CHECK(shortByOne.branches.empty());
    budget.maxCubicPieces = pieces;
    CHECK(erode().status == LC_CurveOffsetStatus::Ok);
}
