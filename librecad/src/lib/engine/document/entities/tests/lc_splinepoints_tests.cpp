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

#include <boost/multiprecision/cpp_int.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include <QPainterPath>

#include "lc_splinepoints.h"
#include "rs_circle.h"
#include "rs_arc.h"
#include "rs_ellipse.h"
#include "rs_information.h"
#include "lc_quadratic.h"
#include "lc_splinemidpoint.h"
#include "lc_parabola.h"
#include "rs_vector.h"

using Catch::Approx;

double drawPatternQuad(const std::vector<double>& pattern, int count, double offset,
                       QPainterPath& path, const RS_Vector& start,
                       const RS_Vector& control, const RS_Vector& end);

namespace {
bool near(const RS_Vector& a, const RS_Vector& b, const double tol = 1e-12) {
    return a.valid && b.valid && a.distanceTo(b) <= tol;
}

/** A spline built from these control points, as they are. */
LC_SplinePoints fromControlPoints(const std::vector<RS_Vector>& controls, const bool closed = false) {
    LC_SplinePointsData data(closed, false);
    data.useControlPoints = true;
    data.controlPoints = controls;
    return LC_SplinePoints(nullptr, data);
}

LC_CurveJet jetAt(const LC_SplinePoints& spline, const double t,
                  const LC_CurveEvaluationSide side = LC_CurveEvaluationSide::Interior) {
    LC_CurveJet jet;
    REQUIRE(spline.tryEvaluateJet(t, side, jet));
    return jet;
}
} // namespace

TEST_CASE("LC_SplinePoints segments are tagged by kind", "[spline][jet][LC_SplinePoints]") {
    LC_SplinePointsSegment segment;

    SECTION("no control points") {
        const LC_SplinePoints empty = fromControlPoints({});
        CHECK(empty.getSegmentCount() == 0);
        CHECK_FALSE(empty.tryGetSegment(0, segment));
    }
    SECTION("one control point is a point") {
        const LC_SplinePoints point = fromControlPoints({{2.0, 3.0}});
        REQUIRE(point.getSegmentCount() == 1);
        REQUIRE(point.tryGetSegment(0, segment));
        CHECK(segment.kind == LC_SplinePointsSegment::Kind::Point);
        CHECK(near(segment.start, RS_Vector{2.0, 3.0}));
    }
    SECTION("two control points are a line, never a quadratic") {
        // getQuadPoints() returns 2 here; callers treating it as a boolean then
        // evaluated a control point it never set.
        const LC_SplinePoints line = fromControlPoints({{0.0, 0.0}, {4.0, 2.0}});
        REQUIRE(line.getSegmentCount() == 1);
        REQUIRE(line.tryGetSegment(0, segment));
        CHECK(segment.kind == LC_SplinePointsSegment::Kind::Line);
        CHECK(near(segment.start, RS_Vector{0.0, 0.0}));
        CHECK(near(segment.end, RS_Vector{4.0, 2.0}));
        CHECK_FALSE(segment.control.valid);
    }
    SECTION("three control points are one quadratic") {
        const LC_SplinePoints quad = fromControlPoints({{0, 0}, {1, 2}, {2, 0}});
        REQUIRE(quad.getSegmentCount() == 1);
        REQUIRE(quad.tryGetSegment(0, segment));
        CHECK(segment.kind == LC_SplinePointsSegment::Kind::Quadratic);
        CHECK(near(segment.control, RS_Vector{1, 2}));
    }
    SECTION("an open spline has one quadratic per interior control point") {
        const LC_SplinePoints open = fromControlPoints({{0, 0}, {1, 2}, {3, 2}, {4, 0}, {6, 1}});
        REQUIRE(open.getSegmentCount() == 3);
        REQUIRE(open.tryGetSegment(0, segment));
        CHECK(near(segment.start, RS_Vector{0, 0}));      // first control point
        CHECK(near(segment.end, RS_Vector{2, 2}));        // halfway to the next
        REQUIRE(open.tryGetSegment(2, segment));
        CHECK(near(segment.start, RS_Vector{3.5, 1}));
        CHECK(near(segment.end, RS_Vector{6, 1}));        // last control point
        CHECK_FALSE(open.tryGetSegment(3, segment));
    }
    SECTION("a closed spline has one quadratic per control point") {
        const LC_SplinePoints closed = fromControlPoints({{0, 0}, {2, 0}, {2, 2}, {0, 2}}, true);
        REQUIRE(closed.getSegmentCount() == 4);
        REQUIRE(closed.tryGetSegment(0, segment));
        CHECK(near(segment.start, RS_Vector{0, 1}));      // wraps to the last control point
        CHECK(near(segment.control, RS_Vector{0, 0}));
        CHECK(near(segment.end, RS_Vector{1, 0}));
    }
}

TEST_CASE("LC_SplinePoints::tryEvaluateJet on a line is affine", "[spline][jet][LC_SplinePoints]") {
    const LC_SplinePoints line = fromControlPoints({{1.0, 1.0}, {5.0, 3.0}});
    for (const double t : {0.0, 0.25, 0.5, 1.0}) {
        const LC_CurveJet jet = jetAt(line, t);
        CHECK(near(jet.point, RS_Vector{1.0, 1.0} * (1.0 - t) + RS_Vector{5.0, 3.0} * t));
        CHECK(near(jet.first, RS_Vector{4.0, 2.0}));
        CHECK(near(jet.second, RS_Vector{0.0, 0.0}));
    }
}

TEST_CASE("LC_SplinePoints::tryEvaluateJet on quadratic segments", "[spline][jet][LC_SplinePoints]") {
    const std::vector<RS_Vector> controls{{0, 0}, {1, 2}, {3, 2}, {4, 3}};
    const LC_SplinePoints spline = fromControlPoints(controls);
    REQUIRE(spline.getSegmentCount() == 2);

    // segment 0: (0,0) - (1,2) - (2,2)
    const LC_CurveJet mid = jetAt(spline, 0.5);
    CHECK(near(mid.point, RS_Vector{1.0, 1.5}));
    CHECK(near(mid.first, RS_Vector{2.0, 2.0}));
    CHECK(near(mid.second, RS_Vector{0.0, -4.0}));

    // The join at t = 1 is C1: both limits agree on the point and first derivative,
    // while the second derivative jumps.
    const LC_CurveJet left = jetAt(spline, 1.0, LC_CurveEvaluationSide::Left);
    const LC_CurveJet right = jetAt(spline, 1.0, LC_CurveEvaluationSide::Right);
    CHECK(near(left.point, RS_Vector{2.0, 2.0}));
    CHECK(near(right.point, RS_Vector{2.0, 2.0}));
    CHECK(near(left.first, right.first));
    CHECK(near(left.first, controls[2] - controls[1]));
    CHECK(near(left.second, RS_Vector{0.0, -4.0}));
    CHECK(near(right.second, RS_Vector{0.0, 2.0}));

    // Central differences inside a segment.
    const double h = 1e-6;
    const double t = 1.3;
    const LC_CurveJet at = jetAt(spline, t);
    CHECK(near(at.first, (jetAt(spline, t + h).point - jetAt(spline, t - h).point) / (2.0 * h), 1e-6));
}

TEST_CASE("LC_SplinePoints::tryEvaluateJet on a single point and at the domain ends",
          "[spline][jet][LC_SplinePoints]") {
    const LC_SplinePoints point = fromControlPoints({{2.0, 3.0}});
    const LC_CurveJet jet = jetAt(point, 0.5);
    CHECK(near(jet.point, RS_Vector{2.0, 3.0}));
    CHECK(near(jet.first, RS_Vector{0.0, 0.0}));

    const LC_SplinePoints quad = fromControlPoints({{0, 0}, {1, 2}, {2, 0}});
    LC_CurveJet out;
    CHECK_FALSE(quad.tryEvaluateJet(-0.5, LC_CurveEvaluationSide::Interior, out));
    CHECK_FALSE(out.point.valid);
    CHECK_FALSE(quad.tryEvaluateJet(1.5, LC_CurveEvaluationSide::Interior, out));
    CHECK_FALSE(quad.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Left, out));
    CHECK_FALSE(quad.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Right, out));
    CHECK(quad.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Interior, out));
    CHECK(near(out.point, RS_Vector{2, 0}));
    CHECK_FALSE(fromControlPoints({}).tryEvaluateJet(0.0, LC_CurveEvaluationSide::Interior, out));
    CHECK_FALSE(fromControlPoints({{0, 0}, {NAN, 1}, {2, 0}})
                    .tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, out));
}

TEST_CASE("LC_SplinePoints jets follow the fit points they were built from",
          "[spline][jet][LC_SplinePoints]") {
    // Three fit points: one quadratic through all three.
    LC_SplinePointsData data(false, false);
    data.splinePoints = {{0, 0}, {2, 2}, {4, 0}};
    const LC_SplinePoints fit(nullptr, data);
    REQUIRE(fit.getSegmentCount() == 1);
    CHECK(near(jetAt(fit, 0.0).point, RS_Vector{0, 0}));
    CHECK(near(jetAt(fit, 1.0).point, RS_Vector{4, 0}));
    bool passesMiddle = false;
    for (int i = 0; i <= 1000 && !passesMiddle; ++i) {
        passesMiddle = jetAt(fit, i / 1000.0).point.distanceTo(RS_Vector{2, 2}) < 1e-2;
    }
    CHECK(passesMiddle);
}

// ---------------------------------------------------------------------------
// Repaired legacy paths.
// ---------------------------------------------------------------------------
TEST_CASE("LC_SplinePoints reports the distance to a two-point spline, not its root",
          "[spline][LC_SplinePoints]") {
    // The two-point branch took the square root of an actual distance, so a
    // cursor 4 units away was reported 2 units away.
    const LC_SplinePoints line = fromControlPoints({{0.0, 0.0}, {10.0, 0.0}});
    double dist = 0.0;
    const RS_Vector nearest = line.getNearestPointOnEntity(RS_Vector{5.0, 4.0}, true, &dist);
    CHECK(near(nearest, RS_Vector{5.0, 0.0}, 1e-9));
    CHECK(dist == Approx(4.0));
}

TEST_CASE("LC_SplinePoints offsets a two-point spline to the requested side",
          "[spline][LC_SplinePoints]") {
    // The side test used to evaluate an unset control point, (0, 0), for a line
    // segment: away from the origin that pointed the wrong way.
    LC_SplinePointsData data(false, false);
    data.splinePoints = {{10.0, 10.0}, {20.0, 10.0}};
    LC_SplinePoints line(nullptr, data);
    REQUIRE(line.getSegmentCount() == 1);
    // the cursor below the line: the offset goes below it
    REQUIRE(line.offset(RS_Vector{15.0, 7.0}, 2.0));
    CHECK(line.getStartpoint().y == Approx(8.0));
    CHECK(line.getEndpoint().y == Approx(8.0));
}

TEST_CASE("LC_SplinePoints normalizes duplicate fit points after edits",
          "[spline][LC_SplinePoints]") {
    auto allFinite = [](const LC_SplinePoints& spline) {
        for (const RS_Vector& v : spline.getControlPoints()) {
            if (!v.valid || !std::isfinite(v.x) || !std::isfinite(v.y)) {
                return false;
            }
        }
        return true;
    };

    // Coincident consecutive fit points leave a chord ratio 0/0.
    LC_SplinePointsData duplicate(false, false);
    duplicate.splinePoints = {{0, 0}, {1, 1}, {1, 1}, {1, 1}, {3, 0}};
    const LC_SplinePoints fromDuplicates(nullptr, duplicate);
    CHECK(allFinite(fromDuplicates));

    // Editing to repeated fit points normalizes the derived geometry while
    // retaining the original fit-point metadata.
    LC_SplinePointsData good(false, false);
    good.splinePoints = {{0, 0}, {1, 2}, {3, 2}, {4, 0}, {6, 1}};
    LC_SplinePoints spline(nullptr, good);
    spline.getData().splinePoints = {{0, 0}, {2, 2}, {2, 2}, {2, 2}, {6, 1}};
    spline.update();
    REQUIRE(spline.getData().splinePoints.size() == 5);
    CHECK(spline.getData().splinePoints[1].x == 2.0);
    CHECK(spline.getData().splinePoints[2].x == 2.0);
    CHECK(spline.getData().splinePoints[3].x == 2.0);
    CHECK(allFinite(spline));

    LC_SplinePointsData normalized(false, false);
    normalized.splinePoints = {{0, 0}, {2, 2}, {6, 1}};
    const LC_SplinePoints equivalent(nullptr, normalized);
    REQUIRE(spline.getControlPoints().size() == equivalent.getControlPoints().size());
    for (size_t i = 0; i < spline.getControlPoints().size(); ++i) {
        CHECK(near(spline.getControlPoints()[i], equivalent.getControlPoints()[i]));
    }
}

TEST_CASE("LC_SplinePoints transforms fit tangent vectors as directions",
          "[spline][LC_SplinePoints][fit-tangents]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0.0, 0.0}, {2.0, 1.0}, {4.0, 0.0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1.0, 2.0, 0.0};
    data.fitEndTangent = {-2.0, 3.0, 0.0};
    LC_SplinePoints spline{nullptr, data};

    spline.move({10.0, -7.0});
    CHECK(spline.getData().fitStartTangent.x == 1.0);
    CHECK(spline.getData().fitStartTangent.y == 2.0);

    spline.rotate({3.0, 4.0}, M_PI_2);
    CHECK(std::abs(spline.getData().fitStartTangent.x + 2.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y - 1.0) < 1e-12);
    spline.scale({100.0, 100.0}, {2.0, 3.0});
    CHECK(std::abs(spline.getData().fitStartTangent.x + 4.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y - 3.0) < 1e-12);
    spline.mirror({0.0, 0.0}, {1.0, 0.0});
    CHECK(std::abs(spline.getData().fitStartTangent.x + 4.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y + 3.0) < 1e-12);
    spline.shear(0.5);
    CHECK(std::abs(spline.getData().fitStartTangent.x + 5.5) < 1e-12);
    spline.revertDirection();
    CHECK(std::abs(spline.getData().fitStartTangent.x - 3.0) < 1e-12);
    CHECK(std::abs(spline.getData().fitStartTangent.y + 6.0) < 1e-12);
    CHECK(spline.getData().fitTangentsConstrained);

    const RS_Vector firstPoint = spline.getData().splinePoints.front();
    spline.moveRef(firstPoint, {1.0, 0.0});
    CHECK_FALSE(spline.getData().fitTangentsConstrained);
    CHECK(spline.getData().fitStartTangent.magnitude() == 0.0);
    CHECK(spline.getData().fitEndTangent.magnitude() == 0.0);
}

TEST_CASE("LC_SplinePoints transforms snapshot aliased arguments",
          "[spline][LC_SplinePoints][alias-transform]") {
    for (bool controlMode : {false, true}) {
        for (int operation = 0; operation < 14; ++operation) {
            INFO("controlMode=" << controlMode << " operation=" << operation);
            LC_SplinePointsData data{false, false};
            data.useControlPoints = controlMode;
            if (controlMode) {
                data.controlPoints = {{0., 1.}, {2., 1.}, {2., 1.}, {5., 2.}};
            } else {
                data.splinePoints = {{0., 1.}, {2., 1.}, {2., 1.}, {5., 2.}, {7., 0.}};
            }
            data.fitTangentsConstrained = true;
            data.fitStartTangent = {0., 1.};
            data.fitEndTangent = {1., 0.};
            LC_SplinePoints actual(nullptr, data);
            LC_SplinePoints expected(actual);
            auto& points = controlMode ? actual.getData().controlPoints : actual.getData().splinePoints;
            REQUIRE(points.size() >= 4);
            const RS_Vector first = points[0], second = points[1];
            const RS_Vector tangent = actual.getData().fitStartTangent;
            switch (operation) {
            case 0: actual.move(points[0]); expected.move(first); break;
            case 1: actual.rotate(points[1], 0.4); expected.rotate(second, 0.4); break;
            case 2: actual.rotate(points[1], points[0]); expected.rotate(second, first); break;
            case 3: actual.rotate({0., 0.}, actual.getData().fitStartTangent);
                    expected.rotate({0., 0.}, tangent); break;
            case 4: actual.scale(points[1], points[0]); expected.scale(second, first); break;
            case 5: actual.mirror(points[0], points[1]); expected.mirror(first, second); break;
            case 6: actual.moveRef(points[1], points[0]); expected.moveRef(second, first); break;
            case 7: actual.moveRef(points[1], {0., 0.}); expected.moveRef(second, {0., 0.}); break;
            case 8: actual.move(actual.getData().fitStartTangent); expected.move(tangent); break;
            case 9: actual.scale({0., 0.}, actual.getData().fitStartTangent);
                    expected.scale({0., 0.}, tangent); break;
            case 10: actual.mirror(actual.getData().fitStartTangent, points[1]);
                     expected.mirror(tangent, second); break;
            case 11: actual.moveRef(points[1], actual.getData().fitStartTangent);
                     expected.moveRef(second, tangent); break;
            case 12: actual.rotate(actual.getData().fitStartTangent, 0.4);
                     expected.rotate(tangent, 0.4); break;
            case 13: actual.mirror(points[1], actual.getData().fitEndTangent);
                     expected.mirror(second, {1., 0.}); break;
            }
            const auto equal = [](const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
                CHECK(a.size() == b.size());
                for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
                    CHECK(a[i].x == b[i].x);
                    CHECK(a[i].y == b[i].y);
                    CHECK(a[i].z == b[i].z);
                    CHECK(a[i].valid == b[i].valid);
                }
            };
            equal(actual.getData().splinePoints, expected.getData().splinePoints);
            equal(actual.getData().controlPoints, expected.getData().controlPoints);
            CHECK(actual.getData().fitTangentsConstrained == expected.getData().fitTangentsConstrained);
            CHECK(actual.getData().fitStartTangent.x == expected.getData().fitStartTangent.x);
            CHECK(actual.getData().fitStartTangent.y == expected.getData().fitStartTangent.y);
            CHECK(actual.getData().fitStartTangent.z == expected.getData().fitStartTangent.z);
            CHECK(actual.getData().fitStartTangent.valid == expected.getData().fitStartTangent.valid);
            CHECK(actual.getData().fitEndTangent.x == expected.getData().fitEndTangent.x);
            CHECK(actual.getData().fitEndTangent.y == expected.getData().fitEndTangent.y);
            CHECK(actual.getData().fitEndTangent.z == expected.getData().fitEndTangent.z);
            CHECK(actual.getData().fitEndTangent.valid == expected.getData().fitEndTangent.valid);
        }
    }
}

TEST_CASE("Aliased nonuniform scale preserves consistent fit-tangent semantics",
          "[spline][LC_SplinePoints][alias-transform][fit-tangents]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0., 0.}, {1., 2.}, {3., 1.5}, {4., 0.}};
    LC_SplinePoints actual(nullptr, data);
    LC_CurveJet start, end;
    REQUIRE(actual.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
    REQUIRE(actual.tryEvaluateJet(static_cast<double>(actual.getSegmentCount()),
                                 LC_CurveEvaluationSide::Left, end));
    actual.getData().fitTangentsConstrained = true;
    actual.getData().fitTolerance = 1e-10;
    actual.getData().fitStartTangent = start.first;
    actual.getData().fitEndTangent = end.first;
    REQUIRE(actual.fitTangentsMatchCurve());
    LC_SplinePoints expected(actual);
    const RS_Vector scaling = actual.getData().splinePoints[1];
    actual.scale({0., 0.}, actual.getData().splinePoints[1]);
    expected.scale({0., 0.}, scaling);
    REQUIRE(actual.fitTangentsMatchCurve());
    REQUIRE(expected.fitTangentsMatchCurve());
    const auto check = [](const RS_Vector& a, const RS_Vector& b) {
        CHECK(a.x == b.x);
        CHECK(a.y == b.y);
        CHECK(a.z == b.z);
        CHECK(a.valid == b.valid);
    };
    REQUIRE(actual.getData().splinePoints.size() == expected.getData().splinePoints.size());
    for (size_t i = 0; i < actual.getData().splinePoints.size(); ++i)
        check(actual.getData().splinePoints[i], expected.getData().splinePoints[i]);
    REQUIRE(actual.getData().controlPoints.size() == expected.getData().controlPoints.size());
    for (size_t i = 0; i < actual.getData().controlPoints.size(); ++i)
        check(actual.getData().controlPoints[i], expected.getData().controlPoints[i]);
    check(actual.getData().fitStartTangent, expected.getData().fitStartTangent);
    check(actual.getData().fitEndTangent, expected.getData().fitEndTangent);
}

TEST_CASE("LC_SplinePoints no-op reference moves preserve fit state and geometry",
          "[spline][LC_SplinePoints][fit-tangents][noop-reference]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData data) : LC_SplinePoints(nullptr, std::move(data)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    const auto sameDouble = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
    const auto checkPoint = [&](const RS_Vector& a, const RS_Vector& b) {
        CHECK(sameDouble(a.x, b.x)); CHECK(sameDouble(a.y, b.y)); CHECK(sameDouble(a.z, b.z));
        CHECK(a.valid == b.valid);
    };
    const auto checkState = [&](const LC_SplinePointsData& a, const LC_SplinePointsData& b) {
        CHECK(a.closed == b.closed); CHECK(a.cut == b.cut); CHECK(a.useControlPoints == b.useControlPoints);
        CHECK(a.fitTangentsConstrained == b.fitTangentsConstrained);
        CHECK(sameDouble(a.fitTolerance, b.fitTolerance));
        checkPoint(a.fitStartTangent, b.fitStartTangent); checkPoint(a.fitEndTangent, b.fitEndTangent);
        REQUIRE(a.splinePoints.size() == b.splinePoints.size());
        REQUIRE(a.controlPoints.size() == b.controlPoints.size());
        for (size_t i = 0; i < a.splinePoints.size(); ++i) checkPoint(a.splinePoints[i], b.splinePoints[i]);
        for (size_t i = 0; i < a.controlPoints.size(); ++i) checkPoint(a.controlPoints[i], b.controlPoints[i]);
    };

    SECTION("Genuine constrained fit retains net and tangent data") {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0., 0.}, {1., 2.}, {3., 1.5}, {4., 0.}};
        CountingSpline spline(data);
        // Retain a slightly perturbed control net that a refit would overwrite.
        spline.getData().controlPoints[1].x += 1e-12;
        LC_CurveJet start, end;
        REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
        REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left, end));
        spline.getData().fitTangentsConstrained = true;
        spline.getData().fitTolerance = 1e-7;
        spline.getData().fitStartTangent = start.first;
        spline.getData().fitEndTangent = end.first;
        REQUIRE(spline.fitTangentsMatchCurve());
        const auto before = spline.getData();
        SECTION("signed-zero displacement aliases the source") {
            spline.moveRef(spline.getData().splinePoints.front(), spline.getData().splinePoints.front());
            spline.moveRef(spline.getData().splinePoints[1], {-0., 0., -0.});
        }
        SECTION("unmatched and invalid inputs") {
            spline.moveRef({100., 100.}, {1., 2.});
            spline.moveRef(RS_Vector(false), {1., 2.});
            spline.moveRef(spline.getData().splinePoints[1], RS_Vector(false));
        }
        CHECK(spline.updates == 0);
        checkState(spline.getData(), before);
        CHECK(spline.fitTangentsMatchCurve());
    }
    SECTION("Control-net and cut modes preserve signed-zero controls") {
        for (bool cut : {false, true}) {
            INFO("cut=" << cut);
            LC_SplinePointsData data{false, cut};
            data.useControlPoints = true;
            data.controlPoints = {{-0., -0.}, {2., 3.}, {4., 0.}};
            data.fitTangentsConstrained = true;
            data.fitStartTangent = {1., 2.}; data.fitEndTangent = {2., 1.};
            CountingSpline spline(data);
            const auto before = spline.getData();
            spline.moveRef(spline.getData().controlPoints.front(), {0., -0., 0.});
            CHECK(spline.updates == 0);
            checkState(spline.getData(), before);
        }
    }
    SECTION("Real edit still updates once and invalidates fit tangents") {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0., 0.}, {1., 2.}, {3., 1.5}, {4., 0.}};
        CountingSpline spline(data);
        spline.getData().fitTangentsConstrained = true;
        spline.getData().fitStartTangent = {1., 2.};
        const RS_Vector old = spline.getData().splinePoints[1];
        spline.moveRef(spline.getData().splinePoints[1], {1., 0.});
        CHECK(spline.updates == 1);
        CHECK(spline.getData().splinePoints[1].x == old.x + 1.);
        CHECK_FALSE(spline.getData().fitTangentsConstrained);
    }
    SECTION("Nonzero sub-ULP motion does not refit") {
        LC_SplinePointsData data{false, false};
        const double origin = 1e16;
        data.splinePoints = {{origin, origin}, {origin+1e6, origin+2e6},
                             {origin+3e6, origin+1.5e6}, {origin+4e6, origin}};
        CountingSpline spline(data);
        LC_CurveJet start, end;
        REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
        REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left, end));
        spline.getData().fitTangentsConstrained = true;
        spline.getData().fitStartTangent = start.first;
        spline.getData().fitEndTangent = end.first;
        REQUIRE(spline.fitTangentsMatchCurve());
        const auto before = spline.getData();
        spline.moveRef(spline.getData().splinePoints.front(), {0.25, 0.25});
        CHECK(spline.updates == 0);
        checkState(spline.getData(), before);
    }
}

TEST_CASE("LC_SplinePoints admits only tangent metadata matching its represented fit curve",
          "[spline][LC_SplinePoints][fit-tangents][consistency]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0.0, 0.0}, {2.0, 1.0}, {4.0, 0.0}, {6.0, 2.0}};
    LC_SplinePoints spline{nullptr, data};
    const double endParameter = static_cast<double>(spline.getSegmentCount());
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(spline.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, endJet));
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitTolerance = 1e-7;
    spline.getData().fitStartTangent = startJet.first;
    spline.getData().fitEndTangent = endJet.first;
    CHECK(spline.fitTangentsMatchCurve());

    spline.getData().fitStartTangent *= -1.0;
    CHECK_FALSE(spline.fitTangentsMatchCurve());

    spline.getData().fitStartTangent = startJet.first;
    spline.getData().fitEndTangent = {0.0, 0.0};
    CHECK(spline.fitTangentsMatchCurve());

    spline.getData().cut = true;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("LC_SplinePoints compares tiny tangent directions independently of magnitude",
          "[spline][LC_SplinePoints][fit-tangents][tiny-direction]") {
    for (const double lineLength : {1e-11, 1.0}) {
        for (const double tangentLength : {1e-11, 1.0}) {
            INFO("line=" << lineLength << ", tangent=" << tangentLength);
            LC_SplinePointsData data{false, false};
            data.splinePoints = {{0, 0}, {lineLength, 0}};
            data.fitTolerance = 1e-13;
            LC_SplinePoints spline{nullptr, data};
            auto& fit = spline.getData();
            REQUIRE(fit.controlPoints.size() == 2);
            fit.fitTangentsConstrained = true;
            fit.fitStartTangent = {tangentLength, 0};
            fit.fitEndTangent = {tangentLength, 0};
            LC_CurveJet jet;
            REQUIRE(spline.tryEvaluateJet(0, LC_CurveEvaluationSide::Right, jet));
            REQUIRE(jet.first.x > 0);
            bool exceeded = true;
            CHECK(spline.fitTangentsMatchCurve());
            CHECK(spline.fitTangentsMatchCurve(0, exceeded));
            CHECK_FALSE(exceeded);

            fit.fitStartTangent = {-tangentLength, 0};
            CHECK_FALSE(spline.fitTangentsMatchCurve());
            fit.fitStartTangent = {tangentLength, 0};
            fit.fitEndTangent = {-tangentLength, 0};
            CHECK_FALSE(spline.fitTangentsMatchCurve());
            fit.fitStartTangent = {0, 0};
            fit.fitEndTangent = {tangentLength, 0};
            CHECK(spline.fitTangentsMatchCurve());
        }
    }
}

TEST_CASE("LC_SplinePoints nearest quadratic stays on the finite segment",
          "[spline][LC_SplinePoints][fit-tangents][nearest-parameter]") {
    // These controls represent (t, t^2) for t in [0,1]. The two off-curve
    // samples lie exactly on its polynomial extension but outside its segment.
    for (const double parameter : {-0.5, 0.5, 1.5}) {
        INFO("parameter=" << parameter);
        const RS_Vector sample{parameter, parameter * parameter};
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, sample, {1, 1}};
        data.fitTolerance = 1e-10;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        // Simulate stale fit metadata on a still-authoritative control net.
        fit.controlPoints = {{0, 0}, {0.5, 0}, {1, 1}};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = {1, 0};
        fit.fitEndTangent = {1, 2};
        const RS_Vector nearest = spline.getNearestPointOnEntity(sample, true);
        REQUIRE(nearest.valid);
        if (parameter < 0.0) {
            CHECK(nearest.distanceTo({0, 0}) < 1e-12);
            CHECK_FALSE(spline.fitTangentsMatchCurve());
        } else if (parameter > 1.0) {
            CHECK(nearest.distanceTo({1, 1}) < 1e-12);
            CHECK_FALSE(spline.fitTangentsMatchCurve());
        } else {
            CHECK(nearest.distanceTo(sample) < 1e-10);
            CHECK(spline.fitTangentsMatchCurve());
        }
    }

    SECTION("constant segment returns its endpoint, not an extrapolation") {
        const auto constant = fromControlPoints({{2, 3}, {2, 3}, {2, 3}});
        const RS_Vector nearest = constant.getNearestPointOnEntity({5, 6}, true);
        REQUIRE(nearest.valid);
        CHECK(nearest.distanceTo({2, 3}) < 1e-12);
    }
    SECTION("small nonconstant quadratic retains an interior nearest point") {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {5e-7, 2.5e-7}, {1e-6, 1e-6}};
        data.fitTolerance = 1e-13;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints = {{0, 0}, {0.5e-6, 0}, {1e-6, 1e-6}};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = {1e-6, 0};
        fit.fitEndTangent = {1e-6, 2e-6};
        const RS_Vector nearest = spline.getNearestPointOnEntity(fit.splinePoints[1], true);
        REQUIRE(nearest.valid);
        CHECK(nearest.distanceTo(fit.splinePoints[1]) < 1e-13);
        CHECK(spline.fitTangentsMatchCurve());
    }
}

TEST_CASE("Quadratic spline length and arc midpoint include the third coordinate",
          "[spline][LC_SplinePoints][length][xyz]") {
    SECTION("collinear nonuniform speed") {
        // B(t)=(2t+t^2,0,2t+t^2): its length is the chord length.
        const auto spline = fromControlPoints({{0,0,0}, {1,0,1}, {3,0,3}});
        CHECK(spline.getLength() == Approx(std::sqrt(18.)).margin(1e-12));
        double distance = -1.;
        const auto middle = spline.getNearestMiddle({1.5,0,1.5}, &distance, 1);
        REQUIRE(middle.valid);
        CHECK(middle.x == Approx(1.5).margin(1e-10));
        CHECK(middle.y == Approx(0.).margin(1e-12));
        CHECK(middle.z == Approx(1.5).margin(1e-10));
        CHECK(distance == Approx(0.).margin(1e-10));
    }
    SECTION("collinear turnaround counts both legs") {
        for (const bool in3d : {false, true}) {
            const double z = in3d ? 1. : 0.;
            const auto spline = fromControlPoints({{0,0,0}, {1,0,z}, {0,0,0}});
            const double expectedLength = std::hypot(1., z);
            CHECK(spline.getLength() == Approx(expectedLength).margin(1e-12));
            double distance = -1.;
            const auto middle = spline.getNearestMiddle({.5,0,.5*z}, &distance, 1);
            REQUIRE(middle.valid);
            CHECK(middle.x == Approx(.5).margin(1e-10));
            CHECK(middle.z == Approx(.5*z).margin(1e-10));
            CHECK(distance == Approx(0.).margin(1e-10));
        }
    }
    SECTION("short intervals across multiple collinear quadratic segments") {
        const auto spline = fromControlPoints({{0,0,0}, {1,0,0}, {4,0,0}, {8,0,0}});
        constexpr int middlePoints = 9999;
        const double expected = 8. * middlePoints / (middlePoints + 1.);
        double distance = -1.;
        const auto middle = spline.getNearestMiddle({expected,0,0}, &distance, middlePoints);
        REQUIRE(middle.valid);
        CHECK(middle.x == Approx(expected).epsilon(0.).margin(1e-12));
        CHECK(distance == Approx(0.).margin(1e-12));
    }
    SECTION("curved XYZ speed and independent numerical midpoint") {
        // Integrate B'(t)=(2+2t, 0, 4-6t) independently using composite
        // Simpson quadrature, then bisect that integral to half its length.
        const auto integral = [](double end) {
            constexpr int n = 8192;
            const double h = end / n;
            const auto speed = [](double t) { return std::hypot(2. + 2.*t, 4. - 6.*t); };
            double sum = speed(0.) + speed(end);
            for (int i = 1; i < n; ++i) sum += (i % 2 ? 4. : 2.) * speed(i*h);
            return sum*h/3.;
        };
        const double expectedLength = integral(1.);
        double lo = 0., hi = 1.;
        for (int i = 0; i < 48; ++i) {
            const double mid = (lo + hi)*.5;
            if (integral(mid) < expectedLength*.5) lo = mid; else hi = mid;
        }
        const double t = (lo + hi)*.5;
        const RS_Vector expected{2.*t + t*t, 0., 4.*t - 3.*t*t};
        const auto spline = fromControlPoints({{0,0,0}, {1,0,2}, {3,0,1}});
        CHECK(spline.getLength() == Approx(expectedLength).margin(1e-10));
        double distance = -1.;
        const auto middle = spline.getNearestMiddle(expected, &distance, 1);
        REQUIRE(middle.valid);
        CHECK(middle.x == Approx(expected.x).margin(1e-8));
        CHECK(middle.z == Approx(expected.z).margin(1e-8));
        CHECK(distance == Approx(0.).margin(1e-8));
    }
}

TEST_CASE("Quadratic arc length is scale invariant for curved XYZ geometry",
          "[spline][LC_SplinePoints][length][xyz][scale]") {
    // Independent Simpson integration of B'(t)=(2+2t, 2-4t, 4-4t),
    // followed by bisection of its accumulated arc length.
    const auto integral = [](double end) {
        constexpr int steps = 8192;
        const double h = end / steps;
        const auto speed = [](double t) {
            return std::hypot(std::hypot(2. + 2.*t, 2. - 4.*t), 4. - 4.*t);
        };
        double sum = speed(0.) + speed(end);
        for (int i = 1; i < steps; ++i) sum += (i % 2 ? 4. : 2.) * speed(i*h);
        return sum*h/3.;
    };
    const double expectedLength = integral(1.);
    double low = 0., high = 1.;
    for (int i = 0; i < 48; ++i) {
        const double mid = (low + high)*.5;
        if (integral(mid) < expectedLength*.5) low = mid; else high = mid;
    }
    const double t = (low + high)*.5;
    const RS_Vector expected{2.*t + t*t, 2.*t*(1. - t), 4.*t - 2.*t*t};
    for (double scale : {1e-100, 1e-8, 1., 1e80, 1e150}) {
        CAPTURE(scale);
        const auto spline = fromControlPoints({{0,0,0}, {scale,scale,2*scale}, {3*scale,0,2*scale}});
        CHECK(spline.getLength()/scale == Approx(expectedLength).epsilon(1e-12));
        double distance = -1.;
        const auto middle = spline.getNearestMiddle(expected*scale, &distance, 1);
        REQUIRE(middle.valid);
        CHECK(middle.x/scale == Approx(expected.x).epsilon(1e-10));
        CHECK(middle.y/scale == Approx(expected.y).epsilon(1e-10));
        CHECK(middle.z/scale == Approx(expected.z).epsilon(1e-10));
    }
}

TEST_CASE("Quadratic arc length handles near-turnarounds and extreme coordinates",
          "[spline][LC_SplinePoints][length][xyz][scale]") {
    SECTION("independent quadrature near a turnaround") {
        for (double bend : {1e-2, 1e-4, 1e-6, 1e-8}) {
            constexpr int steps = 262144;
            const auto speed = [bend](double t) { return std::hypot(2.-4.*t, 2.*bend*t); };
            double sum = speed(0.) + speed(1.);
            for (int i = 1; i < steps; ++i)
                sum += (i % 2 ? 4. : 2.) * speed(double(i)/steps);
            const double expected = sum/(3.*steps);
            for (double scale : {1e-100, 1., 1e100}) {
                CAPTURE(bend, scale);
                const auto spline = fromControlPoints({{0,0}, {scale,0}, {0,bend*scale}});
                CHECK(spline.getLength()/scale == Approx(expected).epsilon(2e-11));
            }
        }
    }
    SECTION("noncentral narrow bend does not fool quadrature agreement") {
        // 100-digit analytic integral for the exact binary64 controls below.
        const auto spline = fromControlPoints({{0,0}, {-.025,5e-7}, {.45,1e-6}});
        CHECK(spline.getLength() == Approx(.4525000000134851562649755797623621).epsilon(2e-15));
    }
    SECTION("inverse arc length before a near-turnaround") {
        for (double bend : {1e-2, 1e-4, 1e-6}) {
            const auto integral = [bend](double end, int steps) {
                const double h = end/steps;
                const auto speed = [bend](double t) { return std::hypot(2.-4.*t, 2.*bend*t); };
                double sum = speed(0.) + speed(end);
                for (int i = 1; i < steps; ++i)
                    sum += (i % 2 ? 4. : 2.) * speed(i*h);
                return sum*h/3.;
            };
            const double third = integral(1., 262144)/3.;
            double low = 0., high = .5;
            for (int i = 0; i < 44; ++i) {
                const double mid = (low+high)*.5;
                if (integral(mid, 4096) < third) low = mid; else high = mid;
            }
            const double t = (low+high)*.5;
            for (double scale : {1e-8, 1., 1e80}) {
                CAPTURE(bend, scale);
                const auto spline = fromControlPoints({{0,0}, {scale,0}, {0,bend*scale}});
                const RS_Vector expected{2.*t*(1.-t)*scale, bend*t*t*scale};
                const auto point = spline.getNearestMiddle(expected, nullptr, 2);
                REQUIRE(point.valid);
                CHECK(point.x/scale == Approx(expected.x/scale).epsilon(2e-9));
                CHECK(point.y/scale == Approx(expected.y/scale).epsilon(2e-9));
            }
        }
    }
    SECTION("represented increments survive a high origin") {
        const double origin = 1e16, scale = 8.;
        const auto local = fromControlPoints({{0,0}, {scale,scale}, {3*scale,0}});
        const auto translated = fromControlPoints({{origin,origin}, {origin+scale,origin+scale},
                                                   {origin+3*scale,origin}});
        CHECK(translated.getLength() == Approx(local.getLength()).epsilon(1e-14));
    }
    SECTION("subnormal finite length and unrepresentable length") {
        const double tiny = std::numeric_limits<double>::denorm_min();
        if (tiny != 0.) {
            const auto spline = fromControlPoints({{0,0}, {tiny,0}, {0,0}});
            CHECK(spline.getLength() == tiny);
        }
        const double large = std::numeric_limits<double>::max();
        const auto spline = fromControlPoints({{-large,0}, {0,0}, {large,0}});
        CHECK(std::isinf(spline.getLength()));
    }
}

TEST_CASE("Quadratic arc-length callers handle nonrepresentable results",
          "[spline][LC_SplinePoints][length][xyz][scale]") {
    const double large = std::numeric_limits<double>::max();
    SECTION("single and multi-segment midpoint refuse an infinite length") {
        for (const auto& controls : {std::vector<RS_Vector>{{-large,0}, {0,0}, {large,0}},
                                     std::vector<RS_Vector>{{-large,0}, {0,0}, {large,0}, {large,1}}}) {
            const auto spline = fromControlPoints(controls);
            REQUIRE(std::isinf(spline.getLength()));
            double distance = -1.;
            const auto point = spline.getNearestMiddle({0,0}, &distance, 2);
            CHECK_FALSE(point.valid);
            CHECK(distance == RS_MAXDOUBLE);
        }
    }
    SECTION("finite high-origin midpoint stays inside its control hull") {
        const auto spline = fromControlPoints({{large*.89,0}, {large*.90,0}, {large*.91,0}});
        REQUIRE(std::isfinite(spline.getLength()));
        const auto point = spline.getNearestMiddle({large*.90,0}, nullptr, 1);
        REQUIRE(point.valid);
        CHECK(std::isfinite(point.x));
        CHECK(point.x/large == Approx(.90).epsilon(1e-14));
    }
    SECTION("rounded multi-segment steps refuse beyond the final segment") {
        const double tiny = std::numeric_limits<double>::denorm_min();
        if (tiny != 0.) {
            const auto spline = fromControlPoints({{0,0}, {tiny,0}, {3*tiny,0}, {5*tiny,0}});
            double distance = -1.;
            const auto point = spline.getNearestMiddle({0,0}, &distance, 6);
            CHECK_FALSE(point.valid);
            CHECK(distance == RS_MAXDOUBLE);
        }
    }
    SECTION("pattern refuses unrepresentable arc without changing path or offset") {
        const std::vector<double> pattern{.25, -.25};
        QPainterPath path;
        path.moveTo(0,0);
        path.lineTo(1,1);
        const QPainterPath before(path);
        CHECK(drawPatternQuad(pattern, 2, .1, path, {-large,0}, {0,0}, {large,0}) == .1);
        CHECK(path == before);
    }
    SECTION("finite pattern keeps its existing path and reaches the endpoint") {
        const std::vector<double> pattern{.25, -.25};
        QPainterPath path;
        path.moveTo(0,0);
        const double offset = drawPatternQuad(pattern, 2, .1, path, {0,0}, {1,1}, {2,0});
        CHECK(std::isfinite(offset));
        CHECK(path.elementCount() > 1);
        CHECK(path.currentPosition().x() == Approx(2.).margin(1e-12));
        CHECK(path.currentPosition().y() == Approx(0.).margin(1e-12));
    }
    SECTION("successive quadratic segments preserve the dash offset and prefix") {
        const std::vector<double> pattern{.25, -.25};
        QPainterPath whole;
        whole.moveTo(-1,0);
        whole.lineTo(0,0);
        QPainterPath split(whole);
        const double wholeOffset = drawPatternQuad(pattern, 2, .1, whole, {0,0}, {1,1}, {2,0});
        const double firstOffset = drawPatternQuad(pattern, 2, .1, split, {0,0}, {.5,.5}, {1,.5});
        const int prefixCount = split.elementCount();
        const QPainterPath prefix(split);
        const double splitOffset = drawPatternQuad(pattern, 2, firstOffset, split, {1,.5}, {1.5,.5}, {2,0});
        CHECK(splitOffset == Approx(wholeOffset).margin(1e-11));
        REQUIRE(split.elementCount() > prefixCount);
        for (int i = 0; i < prefixCount; ++i) {
            CHECK(split.elementAt(i).x == prefix.elementAt(i).x);
            CHECK(split.elementAt(i).y == prefix.elementAt(i).y);
            CHECK(split.elementAt(i).type == prefix.elementAt(i).type);
        }
        CHECK(split.currentPosition().x() == Approx(2.).margin(1e-12));
        CHECK(split.currentPosition().y() == Approx(0.).margin(1e-12));
    }
}

TEST_CASE("Spline-points line intersections retain crossings across scales",
          "[spline][LC_SplinePoints][intersection][scaled]") {
    const double root = std::sqrt(.5);
    for (double scale : {1e-200, 1e-8, 1e-6, 1., 1e80, 1e160}) {
        CAPTURE(scale);
        const auto spline = fromControlPoints({{0,0,0}, {scale,scale,scale}, {2*scale,0,2*scale}});
        const auto hits = spline.getLineIntersect({0,.25*scale}, {2*scale,.25*scale});
        REQUIRE(hits.size() == 2);
        std::vector<double> x;
        for (const auto& hit : hits) {
            REQUIRE(hit.valid);
            REQUIRE(std::isfinite(hit.x));
            REQUIRE(std::isfinite(hit.y));
            REQUIRE(std::isfinite(hit.z));
            CHECK(hit.y/scale == Approx(.25).epsilon(1e-13));
            CHECK(hit.z/scale == Approx(hit.x/scale).epsilon(1e-13));
            x.push_back(hit.x/scale);
        }
        std::sort(x.begin(), x.end());
        CHECK(x[0] == Approx(1.-root).epsilon(1e-13));
        CHECK(x[1] == Approx(1.+root).epsilon(1e-13));

        const auto line = fromControlPoints({{0,0,0}, {2*scale,0,2*scale}});
        const auto lineHits = line.getLineIntersect({scale,-scale}, {scale,scale});
        REQUIRE(lineHits.size() == 1);
        CHECK(lineHits[0].valid);
        CHECK(std::isfinite(lineHits[0].x));
        CHECK(std::isfinite(lineHits[0].y));
        CHECK(lineHits[0].x/scale == Approx(1.).epsilon(1e-13));
        CHECK(lineHits[0].y == 0.);
        CHECK(lineHits[0].z/scale == Approx(1.).epsilon(1e-13));
    }
}

TEST_CASE("Spline-points line intersections respect bounded topology",
          "[spline][LC_SplinePoints][intersection][scaled]") {
    const auto spline = fromControlPoints({{0,0}, {1,1}, {2,0}});
    SECTION("tangent, close crossings and a nearby miss") {
        const auto tangent = spline.getLineIntersect({0,.5}, {2,.5});
        REQUIRE(tangent.size() == 1);
        CHECK(tangent[0].x == Approx(1.));
        const double below = std::nextafter(.5, 0.);
        const auto crossing = spline.getLineIntersect({0,below}, {2,below});
        REQUIRE(crossing.size() == 2);
        CHECK(crossing[0].x != crossing[1].x);
        CHECK(spline.getLineIntersect({0,std::nextafter(.5,1.)}, {2,std::nextafter(.5,1.)}).empty());
    }
    SECTION("clipping, endpoints, reversed and zero-length line") {
        const auto clipped = spline.getLineIntersect({0,.25}, {.5,.25});
        REQUIRE(clipped.size() == 1);
        CHECK(clipped[0].x == Approx(1.-std::sqrt(.5)));
        CHECK(spline.getLineIntersect({.8,.25}, {1.2,.25}).empty());
        CHECK(spline.getLineIntersect({2,0}, {0,0}).size() == 2);
        CHECK(spline.getLineIntersect({1,.5}, {1,.5}).empty());
    }
    SECTION("parallel/overlapping line and nonfinite input") {
        const auto line = fromControlPoints({{0,0}, {2,0}});
        CHECK(line.getLineIntersect({0,0}, {2,0}).empty());
        CHECK(line.getLineIntersect({0,1}, {2,1}).empty());
        CHECK(spline.getLineIntersect({0,0}, {std::numeric_limits<double>::infinity(),1}).empty());
    }
    SECTION("high-origin represented coordinates") {
        const double origin = 1e16;
        const auto shifted = fromControlPoints({{origin,origin}, {origin+8,origin+16}, {origin+16,origin}});
        const auto hits = shifted.getLineIntersect({origin+8,origin-8}, {origin+8,origin+16});
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].x == origin+8);
        CHECK(hits[0].y == origin+8);
    }
    SECTION("open multi-segment curve clips the query once") {
        const auto multi = fromControlPoints({{-2,-2}, {-1,-1}, {0,0}, {1,1}, {2,2}});
        const auto hits = multi.getLineIntersect({-2,.3}, {2,.3});
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].x == Approx(.3).epsilon(1e-13));
        CHECK(hits[0].y == Approx(.3).epsilon(1e-13));
    }
    SECTION("axis crossings preserve an exact zero coordinate") {
        const auto crossing = fromControlPoints({{-1,-1}, {.13,1.3}, {1,-1}});
        const auto horizontal = crossing.getLineIntersect({-2,0}, {2,0});
        REQUIRE(horizontal.size() == 2);
        CHECK(horizontal[0].y == 0.);
        CHECK(horizontal[1].y == 0.);
        const auto vertical = crossing.getLineIntersect({0,-2}, {0,2});
        REQUIRE(vertical.size() == 1);
        CHECK(vertical[0].x == 0.);
    }
    SECTION("fractional coordinates at multiple scales") {
        const double discriminant = 1.-4.*(.4/2.34);
        for (double scale : {1e-120, 1., 1e120}) {
            const auto fractional = fromControlPoints({{.13*scale,.2*scale}, {.97*scale,1.37*scale},
                                                       {2.36*scale,.2*scale}});
            const auto hits = fractional.getLineIntersect({-.4*scale,.6*scale}, {3.*scale,.6*scale});
            REQUIRE(hits.size() == 2);
            std::vector<double> xs;
            for (const auto& point : hits) {
                CHECK(point.y/scale == Approx(.6).epsilon(1e-12));
                xs.push_back(point.x/scale);
            }
            std::sort(xs.begin(), xs.end());
            for (int i = 0; i < 2; ++i) {
                const double t = .5*(1. + (i == 0 ? -1. : 1.)*std::sqrt(discriminant));
                const double expected = .13*(1.-t)*(1.-t)+1.94*t*(1.-t)+2.36*t*t;
                CHECK(xs[i] == Approx(expected).epsilon(1e-12));
            }
        }
    }
    SECTION("parameter tolerance does not accept an outside line") {
        const auto line = fromControlPoints({{0,0}, {1,0}});
        constexpr double tol = RS_TOLERANCE;
        CHECK(line.getLineIntersect({-tol-1e-14,-1}, {-tol-1e-14,1}).empty());
        const auto near = line.getLineIntersect({-tol+1e-14,-1}, {-tol+1e-14,1});
        REQUIRE(near.size() == 1);
        CHECK(near[0].x == 0.);
        CHECK(line.getLineIntersect({-tol,-1}, {-tol,1}).size() == 1);
        CHECK(line.getLineIntersect({1.+tol,-1}, {1.+tol,1}).size() == 1);
        // Quadratic callers historically use strict parameter bounds.
        CHECK(spline.getLineIntersect({-2.*tol,-1}, {-2.*tol,1}).empty());
        CHECK(spline.getLineIntersect({2.*(1.+tol),-1}, {2.*(1.+tol),1}).empty());
    }
    SECTION("representable intersection survives extreme cancellation") {
        const auto longLine = fromControlPoints({{-1e16,0,-1e16}, {1e16,0,1e16}});
        const auto center = longLine.getLineIntersect({1,-1}, {1,1});
        REQUIRE(center.size() == 1);
        CHECK(center[0].x == 1.);
        CHECK(center[0].z == 1.);

        const auto hugeLine = fromControlPoints({{0,0}, {1e308,0}});
        const auto tiny = hugeLine.getLineIntersect({1e-100,-1}, {1e-100,1});
        REQUIRE(tiny.size() == 1);
        CHECK(tiny[0].x == 1e-100);

        const auto linearX = fromControlPoints({{-1e308,0,-1e308}, {0,1,1e-100}, {1e308,0,1e308}});
        const auto exactRoot = linearX.getLineIntersect({1e-100,-1}, {1e-100,1});
        REQUIRE(exactRoot.size() == 1);
        CHECK(exactRoot[0].x == 1e-100);
        CHECK(exactRoot[0].z == Approx(1.5e-100).epsilon(1e-14));

        const auto curvedX = fromControlPoints({{-1e308,0,-1e308}, {2.5e307,1,0}, {5e307,0,1e308}});
        const auto irrationalRoot = curvedX.getLineIntersect({1e-100,-1}, {1e-100,1});
        REQUIRE(irrationalRoot.size() == 1);
        CHECK(irrationalRoot[0].x == Approx(1e-100).epsilon(1e-14));
        CHECK(irrationalRoot[0].y == Approx(.5).epsilon(1e-14));
        CHECK(irrationalRoot[0].z == Approx((4./3.)*1e-100).epsilon(1e-14));
    }
    SECTION("nondefault rounding mode uses the exact fallback") {
        const int original = std::fegetround();
        struct RestoreRounding {
            int mode;
            ~RestoreRounding() { if (mode != -1) std::fesetround(mode); }
        } restore{original};
        if (original != -1 && std::fesetround(FE_DOWNWARD) == 0) {
            const auto hits = spline.getLineIntersect({0,.25}, {2,.25});
            REQUIRE(hits.size() == 2);
            CHECK(hits[0].valid);
            CHECK(hits[1].valid);
        }
    }
}

TEST_CASE("Spline-points line intersects bounded circle and arc conics",
          "[spline][LC_SplinePoints][intersection][conic-line]") {
    const RS_Circle circle(RS_CircleData({0,0},1.));
    const RS_Arc arc(RS_ArcData({0,0},1.,0.,std::acos(-1.)*.5,false));
    SECTION("secant has two independently known intersections in both directions") {
        for (bool reversed : {false,true}) {
            const auto spline = reversed ? fromControlPoints({{2,0},{-2,0}})
                                         : fromControlPoints({{-2,0},{2,0}});
            for (bool wrapper : {false,true}) {
                const auto hits = wrapper ? RS_Information::getIntersection(&spline,&circle,true)
                                          : LC_SplinePoints::getIntersection(&spline,&circle);
                REQUIRE(hits.size() == 2);
                std::vector<double> xs;
                for (const auto& hit : hits) { REQUIRE(hit.valid); CHECK(hit.y == Approx(0.).margin(1e-14)); xs.push_back(hit.x); }
                std::sort(xs.begin(),xs.end());
                CHECK(xs[0] == Approx(-1.).margin(1e-14));
                CHECK(xs[1] == Approx(1.).margin(1e-14));
            }
        }
    }
    SECTION("tangent, miss and line endpoint clipping") {
        const auto tangent = fromControlPoints({{-2,1},{2,1}}).getQuadraticIntersect(&circle);
        REQUIRE(tangent.size() == 1);
        CHECK(tangent[0].x == Approx(0.).margin(1e-14)); CHECK(tangent[0].y == Approx(1.).margin(1e-14));
        CHECK(fromControlPoints({{-2,1.1},{2,1.1}}).getQuadraticIntersect(&circle).empty());
        CHECK(fromControlPoints({{-.5,0},{.5,0}}).getQuadraticIntersect(&circle).empty());
        const auto fromCenter = fromControlPoints({{0,0},{2,0}}).getQuadraticIntersect(&circle);
        REQUIRE(fromCenter.size() == 1); CHECK(fromCenter[0].x == Approx(1.).margin(1e-14));
        const auto endAtCircle = fromControlPoints({{-2,0},{-1,0}}).getQuadraticIntersect(&circle);
        REQUIRE(endAtCircle.size() == 1); CHECK(endAtCircle[0].x == Approx(-1.).margin(1e-14));
    }
    SECTION("parameter tolerance clamps just-inside roots only") {
        const auto insideStart=fromControlPoints({{-1.+5e-11,0}, {0,0}}).getQuadraticIntersect(&circle);
        REQUIRE(insideStart.size() == 1); CHECK(insideStart[0].x == -1.+5e-11);
        CHECK(fromControlPoints({{-1.+2e-10,0}, {0,0}}).getQuadraticIntersect(&circle).empty());
        const auto insideEnd=fromControlPoints({{0,0}, {1.-5e-11,0}}).getQuadraticIntersect(&circle);
        REQUIRE(insideEnd.size() == 1); CHECK(insideEnd[0].x == 1.-5e-11);
        CHECK(fromControlPoints({{0,0}, {1.-2e-10,0}}).getQuadraticIntersect(&circle).empty());
    }
    SECTION("small circles and narrow tangents use local geometry") {
        for (double radius : {1.,1e-4,1e-6,1e-8,1e-100}) {
            CAPTURE(radius);
            const RS_Circle small(RS_CircleData({0,0},radius));
            const auto chord=fromControlPoints({{-2*radius,0},{2*radius,0}}).getQuadraticIntersect(&small);
            REQUIRE(chord.size() == 2);
            std::vector<double> xs;
            for(const auto& point:chord) xs.push_back(point.x/radius);
            std::sort(xs.begin(),xs.end());
            CHECK(xs[0] == Approx(-1.).epsilon(1e-14)); CHECK(xs[1] == Approx(1.).epsilon(1e-14));
        }
        for (double span : {1.,1e-3,1e-6,1e-8}) {
            CAPTURE(span);
            const auto tangent=fromControlPoints({{-span,1},{span,1}}).getQuadraticIntersect(&circle);
            REQUIRE(tangent.size() == 1);
            CHECK(tangent[0].x == 0.); CHECK(tangent[0].y == 1.);
        }
        const auto lineBelow=fromControlPoints({{-2,std::nextafter(1.,0.)},{2,std::nextafter(1.,0.)}});
        CHECK(lineBelow.getQuadraticIntersect(&circle).size() == 2);
        const auto lineAbove=fromControlPoints({{-2,std::nextafter(1.,2.)},{2,std::nextafter(1.,2.)}});
        CHECK(lineAbove.getQuadraticIntersect(&circle).empty());
    }
    SECTION("circle center at high origin does not lose its radius") {
        const double origin=1e12;
        const RS_Circle moved(RS_CircleData({origin,origin},16.));
        const auto chord=fromControlPoints({{origin-32,origin},{origin+32,origin}}).getQuadraticIntersect(&moved);
        REQUIRE(chord.size() == 2);
        std::vector<double> xs; for(const auto& point:chord) xs.push_back(point.x-origin);
        std::sort(xs.begin(),xs.end()); CHECK(xs[0] == -16.); CHECK(xs[1] == 16.);
    }
    SECTION("extreme cancellation retains tiny finite intersections") {
        const auto longSegment=fromControlPoints({{-1e308,0},{1e308,0}});
        const RS_Circle tinyCircle(RS_CircleData({1e-100,0},1e-101));
        const auto circleHits=longSegment.getQuadraticIntersect(&tinyCircle);
        REQUIRE(circleHits.size() == 2);
        std::vector<double> xs;for(const auto& point:circleHits) xs.push_back(point.x/1e-100);
        std::sort(xs.begin(),xs.end());CHECK(xs[0] == Approx(.9).epsilon(1e-14)); CHECK(xs[1] == Approx(1.1).epsilon(1e-14));
        RS_EllipseData data{{1e-100,0},{2e-101,0},.5,0,0,false};
        const RS_Ellipse tinyEllipse(nullptr,data);
        const auto ellipseHits=longSegment.getQuadraticIntersect(&tinyEllipse);
        REQUIRE(ellipseHits.size() == 2);
        xs.clear();for(const auto& point:ellipseHits) xs.push_back(point.x/1e-100);
        std::sort(xs.begin(),xs.end());CHECK(xs[0] == Approx(.8).epsilon(1e-14)); CHECK(xs[1] == Approx(1.2).epsilon(1e-14));
    }
    SECTION("ellipse major-axis hits survive rotation, scale and translation") {
        for (double origin : {0.,1e12}) {
            RS_EllipseData data{{origin,origin}, {3,4}, .5, 0,0,false};
            const RS_Ellipse ellipse(nullptr,data);
            const auto chord=fromControlPoints({{origin-6,origin-8,-2}, {origin+6,origin+8,2}}).getQuadraticIntersect(&ellipse);
            REQUIRE(chord.size() == 2);
            std::vector<RS_Vector> sorted(chord.begin(),chord.end());
            std::sort(sorted.begin(),sorted.end(),[](const RS_Vector& a,const RS_Vector& b){return a.x<b.x;});
            CHECK(sorted[0].x == origin-3); CHECK(sorted[0].y == origin-4); CHECK(sorted[0].z == Approx(-1.));
            CHECK(sorted[1].x == origin+3); CHECK(sorted[1].y == origin+4); CHECK(sorted[1].z == Approx(1.));
        }
        RS_EllipseData elevatedData{{0,0}, {3,4,12}, .5, 0,0,false};
        const RS_Ellipse elevated(nullptr,elevatedData);
        const auto elevatedHits=fromControlPoints({{-15.6,-20.8},{15.6,20.8}}).getQuadraticIntersect(&elevated);
        REQUIRE(elevatedHits.size() == 2);
        std::vector<RS_Vector> elevatedSorted(elevatedHits.begin(),elevatedHits.end());
        std::sort(elevatedSorted.begin(),elevatedSorted.end(),[](const RS_Vector& a,const RS_Vector& b){return a.x<b.x;});
        CHECK(elevatedSorted[0].x == Approx(-7.8).epsilon(1e-14)); CHECK(elevatedSorted[0].y == Approx(-10.4).epsilon(1e-14));
        CHECK(elevatedSorted[1].x == Approx(7.8).epsilon(1e-14)); CHECK(elevatedSorted[1].y == Approx(10.4).epsilon(1e-14));
        RS_EllipseData data{{0,0}, {2e-6,0}, .5, 0,0,false};
        const RS_Ellipse tiny(nullptr,data);
        const auto chord=fromControlPoints({{-3e-6,0},{3e-6,0}}).getQuadraticIntersect(&tiny);
        REQUIRE(chord.size() == 2);
        std::vector<double> xs; for(const auto& point:chord) xs.push_back(point.x/1e-6);
        std::sort(xs.begin(),xs.end()); CHECK(xs[0] == Approx(-2.).epsilon(1e-14)); CHECK(xs[1] == Approx(2.).epsilon(1e-14));
    }
    SECTION("derived conic preserves its virtual quadratic definition") {
        struct DerivedCircle final : RS_Circle {
            using RS_Circle::RS_Circle;
            LC_Quadratic getQuadratic() const override { return LC_Quadratic(std::vector<double>{1.,0.,-.25}); }
        } derived(RS_CircleData({0,0},1.));
        const auto hits=fromControlPoints({{-2,0}, {2,0}}).getQuadraticIntersect(&derived);
        REQUIRE(hits.size() == 1);
        CHECK(hits[0].x == Approx(.25).margin(1e-14)); CHECK(hits[0].y == 0.);
    }
    SECTION("invalid dimensions and null dispatcher inputs refuse") {
        const auto line=fromControlPoints({{-2,0}, {2,0}});
        for (double radius : {0.,-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
            const RS_Circle invalid(RS_CircleData({0,0},radius));
            CHECK(line.getQuadraticIntersect(&invalid).empty());
        }
        for (double ratio : {0.,-.5,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
            RS_EllipseData data{{0,0},{2,0},ratio,0,0,false};
            const RS_Ellipse invalid(nullptr,data);
            CHECK(line.getQuadraticIntersect(&invalid).empty());
        }
        CHECK(LC_SplinePoints::getIntersection(nullptr,&line).empty());
        CHECK(LC_SplinePoints::getIntersection(&line,nullptr).empty());
        CHECK(LC_SplinePoints::getIntersection(nullptr,nullptr).empty());
    }
    SECTION("selected bounded arc cases retain their old generic result") {
        const double pi=std::acos(-1.);
        for (double radius : {1.,1e-8,1e-100}) {
            const auto chord=fromControlPoints({{-2*radius,.5*radius},{2*radius,.5*radius}});
            const RS_Arc arc(RS_ArcData({0,0},radius,0.,pi/2.,false));
            CHECK(LC_SplinePoints::getIntersection(&chord,&arc).empty());
            CHECK(RS_Information::getIntersection(&chord,&arc,true).empty());
            CHECK(RS_Information::getIntersection(&arc,&chord,true).empty());
            RS_EllipseData data{{0,0},{2*radius,0},.5,0.,pi/2.,false};
            const RS_Ellipse ellipticArc(nullptr,data);
            CHECK(LC_SplinePoints::getIntersection(&chord,&ellipticArc).empty());
            CHECK(RS_Information::getIntersection(&chord,&ellipticArc,true).empty());
            CHECK(RS_Information::getIntersection(&ellipticArc,&chord,true).empty());
        }
    }

}

TEST_CASE("Spline-points line nearest uses finite local XYZ geometry",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][line]") {
    SECTION("short nonzero segment is not collapsed") {
        const auto spline = fromControlPoints({{0,0}, {1e-8,0}});
        double distance = -1;
        const auto point = spline.getNearestPointOnEntity({5e-9,1e-9}, true, &distance);
        REQUIRE(point.valid);
        CHECK(point.x == Approx(5e-9).margin(1e-22));
        CHECK(distance == Approx(1e-9).margin(1e-22));
    }
    SECTION("all three coordinates contribute") {
        const auto spline = fromControlPoints({{0,0,0}, {2,0,2}});
        double distance = -1;
        const auto point = spline.getNearestPointOnEntity({0,0,2}, true, &distance);
        REQUIRE(point.valid);
        CHECK(point.x == Approx(1)); CHECK(point.z == Approx(1));
        CHECK(distance == Approx(std::sqrt(2.)));
    }
    SECTION("opposite finite extremes have an interior nearest point") {
        const double m = std::numeric_limits<double>::max();
        const auto spline = fromControlPoints({{-m,0}, {m,0}});
        double distance = -1;
        const auto point = spline.getNearestPointOnEntity({0,1}, true, &distance);
        REQUIRE(point.valid);
        CHECK(point.x == 0.); CHECK(point.y == 0.); CHECK(distance == Approx(1.));
    }
    SECTION("high origin preserves the represented local midpoint") {
        const double origin = std::ldexp(1., 1020), step = std::ldexp(1., 970);
        for (const double sign : {1., -1.}) {
            const auto spline = fromControlPoints({{sign*origin,0}, {sign*origin + 4*step,0}});
            double distance = -1;
            const auto point = spline.getNearestPointOnEntity({sign*origin + 2*step,step}, true, &distance);
            REQUIRE(point.valid);
            CHECK(point.x == sign*origin + 2*step);
            CHECK(distance / step == Approx(1.));
        }
    }
    SECTION("coincident endpoints return their point") {
        const auto spline = fromControlPoints({{2,3,4}, {2,3,4}});
        double distance = -1;
        const auto point = spline.getNearestPointOnEntity({2,3,6}, true, &distance);
        REQUIRE(point.valid); CHECK(point == RS_Vector(2,3,4)); CHECK(distance == Approx(2.));
    }
}

TEST_CASE("Spline-points line integer projection agrees with a rational oracle",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][line]") {
    using Exact = boost::multiprecision::cpp_rational;
    for (const double sign : {1., -1.}) {
        for (int k = 0; k != 32; ++k) {
            const double a = sign * (8388608. - k * 7919.);
            const RS_Vector start{a, -3., 7.};
            const RS_Vector end{a - sign * (31. + k), 11., -5.};
            const RS_Vector query{a - sign * (7. + k/2), 5., 13.};
            const Exact dx = Exact{end.x} - Exact{start.x};
            const Exact dy = Exact{end.y} - Exact{start.y};
            const Exact dz = Exact{end.z} - Exact{start.z};
            const Exact den = dx*dx + dy*dy + dz*dz;
            const Exact num = (Exact{query.x} - Exact{start.x})*dx +
                              (Exact{query.y} - Exact{start.y})*dy +
                              (Exact{query.z} - Exact{start.z})*dz;
            const double t = num <= 0 ? 0. : num >= den ? 1. : (num/den).convert_to<double>();
            const auto spline = fromControlPoints({start, end});
            double distance = -1.;
            const RS_Vector nearest = spline.getNearestPointOnEntity(query, true, &distance);
            REQUIRE(nearest.valid);
            const RS_Vector expected{start.x + (end.x-start.x)*t,
                                     start.y + (end.y-start.y)*t,
                                     start.z + (end.z-start.z)*t};
            const double epsilon = 8 * std::numeric_limits<double>::epsilon();
            CHECK(std::abs(nearest.x - expected.x) <= epsilon * std::max(1., std::abs(expected.x)));
            CHECK(std::abs(nearest.y - expected.y) <= epsilon * std::max(1., std::abs(expected.y)));
            CHECK(std::abs(nearest.z - expected.z) <= epsilon * std::max(1., std::abs(expected.z)));
            CHECK(distance == Approx((query - expected).magnitude()));
        }
    }
}

TEST_CASE("Quadratic nearest points retain local geometry at large origins",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin]") {
    // The middle open segment is (2+s, .5+2s^2), s in [-.5,.5].
    // For a query at (2, .625), the unique minimum is s=0; the other
    // segments are at least .5 away in x. Translate and scale this exact
    // oracle without relying on the nearest-point implementation.
    for (const double sign : {1., -1.}) {
        for (const auto& values : {std::pair<double, double>{1e16, 8.},
                                   {std::ldexp(1., 1020), std::ldexp(1., 970)}}) {
            const double origin = sign * values.first;
            const double step = values.second;
            const auto spline = fromControlPoints({{origin, 0}, {origin + step, 2*step},
                {origin + 2*step, 0}, {origin + 3*step, 2*step}, {origin + 4*step, 0}});
            const RS_Vector query{origin + 2*step, .625*step};
            double distance = -1.;
            const RS_Vector nearest = spline.getNearestPointOnEntity(query, true, &distance);
            REQUIRE(nearest.valid);
            CHECK(nearest.x == query.x);
            CHECK(nearest.y / step == Approx(.5).margin(1e-10));
            CHECK(distance / step == Approx(.125).margin(1e-10));
        }
    }
}

TEST_CASE("Closed quadratic nearest selection compares large distances across segments",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin]") {
    const double origin = std::ldexp(1., 1020), step = std::ldexp(1., 970);
    for (const double sign : {1., -1.}) {
        const double o = sign * origin;
        const auto spline = fromControlPoints({{o - 2*step, 0}, {o, -2*step},
                                                {o + 2*step, 0}, {o, 2*step}}, true);
        double distance = -1.;
        const RS_Vector nearest = spline.getNearestPointOnEntity({o, -2*step}, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == o);
        CHECK(nearest.y / step == Approx(-1.5).margin(1e-10));
        CHECK(distance / step == Approx(.5).margin(1e-10));
    }
}

TEST_CASE("Quadratic nearest handles finite opposite extremes and z coordinates",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin]") {
    SECTION("finite convex interpolation survives an overflowing difference") {
        const double m = std::numeric_limits<double>::max();
        const auto spline = fromControlPoints({{-m, 0}, {0, 0}, {m, 0}});
        double distance = -1.;
        const RS_Vector nearest = spline.getNearestPointOnEntity({0, 1}, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == 0.);
        CHECK(nearest.y == 0.);
        CHECK(distance == Approx(1.));
    }
    SECTION("stationary point uses all three coordinates") {
        const auto spline = fromControlPoints({{0, 0, 0}, {1, 0, 1}, {2, 0, 2}});
        double distance = -1.;
        const RS_Vector nearest = spline.getNearestPointOnEntity({0, 0, 2}, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == Approx(1.));
        CHECK(nearest.y == Approx(0.));
        CHECK(nearest.z == Approx(1.));
        CHECK(distance == Approx(std::sqrt(2.)));
    }
}

TEST_CASE("Quadratic nearest orders distances above the double range",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-order]") {
    using Exact = boost::multiprecision::cpp_rational;
    const auto squaredDistance = [](const RS_Vector& a, const RS_Vector& b) -> Exact {
        const Exact dx = Exact{a.x} - Exact{b.x};
        const Exact dy = Exact{a.y} - Exact{b.y};
        const Exact dz = Exact{a.z} - Exact{b.z};
        return dx*dx + dy*dy + dz*dz;
    };
    const double m = std::numeric_limits<double>::max();
    SECTION("subtraction exceeds the double range") {
        for (const double sign : {1., -1.}) {
            const RS_Vector query{-sign * .9*m, 0};
            const std::vector<RS_Vector> controls{{sign * .9*m, 0}, {sign * .8*m, 0},
                                                   {sign * .6*m, 0}, {sign * .4*m, 0}};
            const Exact nearestSquared = squaredDistance(query, controls.back());
            CHECK(nearestSquared > Exact{m}*Exact{m});
            for (size_t i = 0; i + 1 < controls.size(); ++i)
                CHECK(nearestSquared < squaredDistance(query, controls[i]));
            const auto spline = fromControlPoints(controls);
            double distance = 0.;
            const auto nearest = spline.getNearestPointOnEntity(query, true, &distance);
            REQUIRE(nearest.valid);
            CHECK(nearest.x == controls.back().x);
            CHECK(nearest.y == controls.back().y);
            CHECK(std::isinf(distance));
        }
    }
    SECTION("finite coordinate differences have an overflowing norm") {
        for (const double sign : {1., -1.}) {
            const RS_Vector query{0, 0};
            const std::vector<RS_Vector> controls{{sign * .95*m, sign * .95*m},
                {sign * .9*m, sign * .9*m}, {sign * .8*m, sign * .8*m},
                {sign * .75*m, sign * .75*m}};
            const Exact nearestSquared = squaredDistance(query, controls.back());
            CHECK(nearestSquared > Exact{m}*Exact{m});
            for (size_t i = 0; i + 1 < controls.size(); ++i)
                CHECK(nearestSquared < squaredDistance(query, controls[i]));
            const auto spline = fromControlPoints(controls);
            double distance = 0.;
            const auto nearest = spline.getNearestPointOnEntity(query, true, &distance);
            REQUIRE(nearest.valid);
            CHECK(nearest.x == controls.back().x);
            CHECK(nearest.y == controls.back().y);
            CHECK(std::isinf(distance));
        }
    }
    SECTION("three dimensional norm exceeds the range") {
        const RS_Vector query{0, 0, 0};
        const std::vector<RS_Vector> controls{{.9*m, .9*m, .9*m}, {.8*m, .8*m, .8*m},
            {.7*m, .7*m, .7*m}, {.65*m, .65*m, .65*m}};
        const Exact nearestSquared = squaredDistance(query, controls.back());
        CHECK(nearestSquared > Exact{m}*Exact{m});
        for (size_t i = 0; i + 1 < controls.size(); ++i)
            CHECK(nearestSquared < squaredDistance(query, controls[i]));
        const auto spline = fromControlPoints(controls);
        double distance = 0.;
        const auto nearest = spline.getNearestPointOnEntity(query, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == controls.back().x);
        CHECK(nearest.y == controls.back().y);
        CHECK(nearest.z == controls.back().z);
        CHECK(std::isinf(distance));
    }
    SECTION("a finite distance wins against an overflowing one") {
        const RS_Vector query{0, 0};
        const std::vector<RS_Vector> controls{{.95*m, .95*m}, {.9*m, .9*m},
                                               {.75*m, .75*m}, {.5*m, .5*m}};
        CHECK(squaredDistance(query, controls.front()) > Exact{m}*Exact{m});
        CHECK(squaredDistance(query, controls.back()) < Exact{m}*Exact{m});
        const auto spline = fromControlPoints(controls);
        double distance = 0.;
        const auto nearest = spline.getNearestPointOnEntity(query, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == controls.back().x);
        CHECK(nearest.y == controls.back().y);
        CHECK(std::isfinite(distance));
    }

}

TEST_CASE("Quadratic nearest resolves rounded distance ties at large offsets",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-tie]") {
    using Exact = boost::multiprecision::cpp_rational;
    const auto squaredDistance = [](const RS_Vector& a, const RS_Vector& b) -> Exact {
        const Exact dx = Exact{a.x} - Exact{b.x};
        const Exact dy = Exact{a.y} - Exact{b.y};
        const Exact dz = Exact{a.z} - Exact{b.z};
        return dx * dx + dy * dy + dz * dz;
    };
    for (const double sign : {1., -1.}) {
        const RS_Vector query{0., sign * 1e16};
        const RS_Vector start{0., 0.}, control{.5, 0.}, end{1., sign};
        // Both floating-point norms round to the same number, while exact
        // binary64 differences show that the end is strictly closer.
        REQUIRE((query - start).magnitude() == (query - end).magnitude());
        REQUIRE(squaredDistance(query, end) < squaredDistance(query, start));
        const auto spline = fromControlPoints({start, control, end});
        double distance = 0.;
        const RS_Vector nearest = spline.getNearestPointOnEntity(query, true, &distance);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == end.x);
        CHECK(nearest.y == end.y);
        CHECK(distance == 1e16);

        // A decreasing span exposes the opposite candidate order: the old
        // rounded comparison selected the end although the start is closer.
        const RS_Vector start2{0., sign * .25}, control2{.5, 0.}, end2{1., 0.};
        REQUIRE((query - start2).magnitude() == (query - end2).magnitude());
        REQUIRE(squaredDistance(query, start2) < squaredDistance(query, end2));
        const auto descending = fromControlPoints({start2, control2, end2});
        const RS_Vector nearest2 = descending.getNearestPointOnEntity(query, true, &distance);
        REQUIRE(nearest2.valid);
        CHECK(nearest2.x == start2.x);
        CHECK(nearest2.y == start2.y);
        CHECK(distance == 1e16);
    }
}

TEST_CASE("Quadratic nearest separates close distances without losing symmetry",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-tie][filter]") {
    // For |query.y|=1e16, the ordinate of the nearest point is the maximum
    // of this scalar quadratic to within less than 1e-8 in its parameter.
    // Its maximum is independently given by the endpoints and derivative.
    for (const double sign : {1., -1.}) {
        for (const double a : {0., .25, .5, .75, 1.})
        for (const double b : {0., .25, .5, .75, 1.})
        for (const double c : {0., .25, .5, .75, 1.}) {
            CAPTURE(sign, a, b, c);
            const double curvature = a - 2*b + c;
            double expected = c > a ? 1. : 0.;
            if (curvature < 0.) {
                const double vertex = (a - b) / curvature;
                if (vertex > 0. && vertex < 1.) expected = vertex;
            }
            const auto spline = fromControlPoints({{0., sign*a}, {.5, sign*b}, {1., sign*c}});
            const RS_Vector nearest = spline.getNearestPointOnEntity({0., sign*1e16}, true);
            REQUIRE(nearest.valid);
            CHECK(nearest.x == Approx(expected).margin(1e-8));
        }
    }
    // The factored interval overflows at the largest finite query; the exact
    // fallback must still choose the closer start point for both signs.
    for (const double sign : {1., -1.}) {
        const auto spline = fromControlPoints({{0., sign*.25}, {.5, 0.}, {1., 0.}});
        const RS_Vector nearest = spline.getNearestPointOnEntity(
            {0., sign*std::numeric_limits<double>::max()}, true);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == 0.);
        CHECK(nearest.y == sign*.25);
    }
}

TEST_CASE("Quadratic nearest corrects a reversed rounded-distance order",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-tie][filter]") {
    using Exact = boost::multiprecision::cpp_rational;
    for (const double sign : {1., -1.}) {
        const RS_Vector query{sign * std::ldexp(1., 53), sign * std::ldexp(1., 53)};
        const RS_Vector a{sign * 6.75, sign * 7.5}, b{sign * 7.25, sign * 7.25};
        const auto squared = [&](const RS_Vector& p) -> Exact {
            const Exact x = Exact{query.x} - Exact{p.x};
            const Exact y = Exact{query.y} - Exact{p.y};
            return x*x + y*y;
        };
        // Exact binary64 coordinates show that b is closer. On some libm
        // implementations the rounded subtraction and hypot instead choose a.
        // The entire spline lies on ab, so b is the unique nearest point.
        REQUIRE(squared(b) < squared(a));
        for (const bool reverse : {false, true}) {
            const auto spline = reverse ? fromControlPoints({b,b,a,a}) : fromControlPoints({a,a,b,b});
            const RS_Vector nearest = spline.getNearestPointOnEntity(query, true);
            REQUIRE(nearest.valid);
            CHECK(nearest.x == b.x);
            CHECK(nearest.y == b.y);
        }
    }
}

TEST_CASE("Quadratic distance ordering handles scale and cancellation",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-tie][filter]") {
    using Exact = boost::multiprecision::cpp_rational;
    for (const double sign : {1., -1.}) {
        const double origin = sign * std::ldexp(1., 650);
        const double step = sign * std::ldexp(1., 600);
        const RS_Vector query{origin, origin};
        const RS_Vector a{0, 0}, b{4*step, -step};
        const auto squared = [&](const RS_Vector& p) -> Exact {
            const Exact x = Exact{query.x} - Exact{p.x};
            const Exact y = Exact{query.y} - Exact{p.y};
            return x*x + y*y;
        };
        REQUIRE(squared(b) < squared(a));
        const auto spline = fromControlPoints({a,a,b,b});
        const auto nearest = spline.getNearestPointOnEntity(query, true);
        REQUIRE(nearest.valid);
        CHECK(nearest.x == b.x);
        CHECK(nearest.y == b.y);
    }
    // Scaling a minimum subnormal by the large query's exponent loses it.
    // Exact fallback must retain that last bit of ordering.
    const double tiny = std::numeric_limits<double>::denorm_min();
    const double m = std::numeric_limits<double>::max();
    const auto tinySpline = fromControlPoints({{0,0}, {0,0}, {0,tiny}, {0,tiny}});
    const auto tinyNearest = tinySpline.getNearestPointOnEntity({0,m}, true);
    REQUIRE(tinyNearest.valid);
    CHECK(tinyNearest.y == tiny);
}

TEST_CASE("Quadratic nearest retains the first segment on an extreme distance tie",
          "[spline][LC_SplinePoints][nearest-parameter][high-origin][distance-order]") {
    using Exact = boost::multiprecision::cpp_rational;
    const double m = std::numeric_limits<double>::max();
    const RS_Vector query{-m, 0};
    const std::vector<RS_Vector> controls{{.5*m, -.3*m}, {.9*m, -.3*m},
                                           {.9*m, .3*m}, {.5*m, .3*m}};
    const auto squaredDistance = [](const RS_Vector& a, const RS_Vector& b) -> Exact {
        const Exact dx = Exact{a.x} - Exact{b.x};
        const Exact dy = Exact{a.y} - Exact{b.y};
        return dx*dx + dy*dy;
    };
    // The two ends are exactly equidistant; their joining arc moves to the
    // right, away from the query, so the first endpoint wins a tie.
    CHECK(squaredDistance(query, controls.front()) == squaredDistance(query, controls.back()));
    CHECK(squaredDistance(query, controls.front()) > Exact{m}*Exact{m});
    const auto spline = fromControlPoints(controls);
    double distance = 0.;
    const auto nearest = spline.getNearestPointOnEntity(query, true, &distance);
    REQUIRE(nearest.valid);
    CHECK(nearest.x == controls.front().x);
    CHECK(nearest.y == controls.front().y);
    CHECK(std::isinf(distance));
}

TEST_CASE("LC_SplinePoints transforms keep constrained fit tangents consistent",
          "[spline][LC_SplinePoints][fit-tangents][transform]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0.0, 0.0}, {1.0, 2.0}, {3.0, 1.5}, {4.0, 0.0}};
    LC_SplinePoints source{nullptr, data};
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(source.tryEvaluateJet(static_cast<double>(source.getSegmentCount()),
                                  LC_CurveEvaluationSide::Left, endJet));
    source.getData().fitTangentsConstrained = true;
    source.getData().fitTolerance = 1e-10;
    source.getData().fitStartTangent = startJet.first;
    source.getData().fitEndTangent = endJet.first;
    REQUIRE(source.fitTangentsMatchCurve());

    LC_SplinePoints scaled{nullptr, source.getData()};
    scaled.scale({0.0, 0.0}, {1.5, 0.75});
    CHECK(scaled.fitTangentsMatchCurve());

    LC_SplinePoints sheared{nullptr, source.getData()};
    sheared.shear(0.4);
    CHECK(sheared.fitTangentsMatchCurve());

    LC_SplinePoints startOnly{nullptr, source.getData()};
    startOnly.getData().fitEndTangent = {0.0, 0.0};
    startOnly.scale({0.0, 0.0}, {1.5, 0.75});
    CHECK(startOnly.fitTangentsMatchCurve());
    CHECK(startOnly.getData().fitEndTangent.magnitude() == 0.0);

    LC_SplinePoints endOnly{nullptr, source.getData()};
    endOnly.getData().fitStartTangent = {0.0, 0.0};
    endOnly.shear(0.4);
    CHECK(endOnly.fitTangentsMatchCurve());
    CHECK(endOnly.getData().fitStartTangent.magnitude() == 0.0);
}

TEST_CASE("LC_SplinePoints: open control-net spline ends at its first and last control points",
          "[lc-hatchfix][moments]") {
    // #2559 regression precursor: before update() has run on an open
    // control-net LC_SplinePoints the fit-point cache getPoints() is empty, so
    // getStartpoint()/getEndpoint() returned RS_Vector(false). A DXF hatch
    // with a degree-2 control-net SPLINE boundary edge was then dropped on
    // import ("no loops generated"). An open control net passes through its
    // first and last control points.
    SECTION("open quadratic lens") {
        const LC_SplinePoints spline = fromControlPoints(
            {{9.0, 5.0}, {9.5, 6.2}, {10.5, 6.2}, {11.0, 5.0}}, /*closed=*/false);
        const RS_Vector start = spline.getStartpoint();
        const RS_Vector end = spline.getEndpoint();
        REQUIRE(start.valid);
        REQUIRE(end.valid);
        CHECK(near(start, RS_Vector{9.0, 5.0}));
        CHECK(near(end, RS_Vector{11.0, 5.0}));
    }
    SECTION("closed control net has no endpoints") {
        const LC_SplinePoints diamond = fromControlPoints(
            {{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}}, /*closed=*/true);
        CHECK_FALSE(diamond.getStartpoint().valid);
        CHECK_FALSE(diamond.getEndpoint().valid);
    }
    SECTION("empty control net stays invalid") {
        const LC_SplinePoints empty = fromControlPoints({}, /*closed=*/false);
        CHECK_FALSE(empty.getStartpoint().valid);
        CHECK_FALSE(empty.getEndpoint().valid);
    }
}

TEST_CASE("Open spline endpoints follow the active control net",
          "[spline][LC_SplinePoints][active-endpoints]") {
    LC_SplinePointsData data(false, false);
    data.useControlPoints = true;
    data.controlPoints = {{10., 20.}, {12., 24.}, {15., 19.}};
    data.splinePoints = {{1., 2.}, {3., 4.}, {5., 6.}};
    LC_SplinePoints spline(nullptr, data);
    const auto checkEndpoints = [&] {
        const LC_CurveJet start = jetAt(spline, 0., LC_CurveEvaluationSide::Right);
        const LC_CurveJet end = jetAt(spline, double(spline.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left);
        CHECK(near(spline.getStartpoint(), start.point));
        CHECK(near(spline.getEndpoint(), end.point));
    };
    checkEndpoints();
    double distance = -1.;
    RS_Entity* nearestEntity = nullptr;
    CHECK(near(spline.getNearestEndpoint(RS_Vector{1., 2.}, &nearestEntity, &distance),
               RS_Vector{10., 20.}));
    CHECK(nearestEntity == &spline);
    CHECK(distance == Approx(RS_Vector{1., 2.}.distanceTo(RS_Vector{10., 20.})));
    CHECK(near(spline.getNearestEndpoint(RS_Vector{15., 19.}), RS_Vector{15., 19.}));
    spline.move({1., -2.});
    checkEndpoints();
    CHECK(near(spline.getStartpoint(), RS_Vector{11., 18.}));
    CHECK(near(spline.getEndpoint(), RS_Vector{16., 17.}));
    spline.setClosed(true);
    CHECK_FALSE(spline.getStartpoint().valid);
    CHECK_FALSE(spline.getEndpoint().valid);
}

TEST_CASE("Control-mode endpoint fallbacks retain existing spline semantics",
          "[spline][LC_SplinePoints][active-endpoints]") {
    const std::vector<RS_Vector> controls{{10., 20.}, {12., 24.}, {15., 19.}, {20., 16.}};
    for (size_t count = 1; count <= controls.size(); ++count) {
        for (bool cut : {false, true}) {
            INFO("controls=" << count << " cut=" << cut);
            LC_SplinePointsData data(false, cut);
            data.useControlPoints = true;
            data.controlPoints.assign(controls.begin(), controls.begin() + count);
            data.splinePoints = {{1., 2.}, {3., 4.}, {5., 6.}};
            LC_SplinePoints spline(nullptr, data);
            CHECK(near(spline.getStartpoint(), controls.front()));
            CHECK(near(spline.getEndpoint(), controls[count - 1]));
            const auto start = jetAt(spline, 0., LC_CurveEvaluationSide::Right);
            const auto end = jetAt(spline, double(spline.getSegmentCount()), LC_CurveEvaluationSide::Left);
            CHECK(near(spline.getStartpoint(), start.point));
            CHECK(near(spline.getEndpoint(), end.point));
        }
    }
    SECTION("empty control net retains fit fallback") {
        LC_SplinePointsData data(false, false);
        data.useControlPoints = true;
        data.splinePoints = {{1., 2.}, {3., 4.}};
        const LC_SplinePoints spline(nullptr, data);
        CHECK(near(spline.getStartpoint(), data.splinePoints.front()));
        CHECK(near(spline.getEndpoint(), data.splinePoints.back()));
    }
    SECTION("fit-mode endpoints and transform remain unchanged") {
        LC_SplinePointsData data(false, false);
        data.splinePoints = {{1., 2.}, {3., 4.}, {5., 6.}};
        LC_SplinePoints spline(nullptr, data);
        CHECK(near(spline.getStartpoint(), data.splinePoints.front()));
        CHECK(near(spline.getEndpoint(), data.splinePoints.back()));
        spline.move({1., -2.});
        CHECK(near(spline.getStartpoint(), RS_Vector{2., 0.}));
        CHECK(near(spline.getEndpoint(), RS_Vector{6., 4.}));
    }
    SECTION("cut fit-mode uses retained controls") {
        LC_SplinePointsData data(false, true);
        data.useControlPoints = false;
        data.splinePoints = {{1., 2.}, {3., 4.}};
        LC_SplinePoints spline(nullptr, data);
        spline.getData().controlPoints = controls;
        spline.update();
        CHECK(near(spline.getStartpoint(), controls.front()));
        CHECK(near(spline.getEndpoint(), controls.back()));
    }
    SECTION("parabola endpoints remain unchanged") {
        const LC_ParabolaData data({RS_Vector{0., 0.}, RS_Vector{1., 2.}, RS_Vector{2., 0.}});
        REQUIRE(data.isValid());
        LC_Parabola parabola(nullptr, data);
        CHECK(near(parabola.getStartpoint(), data.m_controlPoints.front()));
        CHECK(near(parabola.getEndpoint(), data.m_controlPoints.back()));
        parabola.move({3., 4.});
        CHECK(near(parabola.getStartpoint(), RS_Vector{3., 4.}));
        CHECK(near(parabola.getEndpoint(), RS_Vector{5., 4.}));
        parabola.scale({0., 0.}, {2., 3.});
        CHECK(near(parabola.getStartpoint(), RS_Vector{6., 12.}));
        CHECK(near(parabola.getEndpoint(), RS_Vector{10., 12.}));
    }
}

TEST_CASE("Control-mode endpoints follow the current net after update and transform",
          "[spline][LC_SplinePoints][active-endpoints]") {
    const std::vector<RS_Vector> controls{{10., 20.}, {12., 24.}, {15., 19.}, {20., 16.}};
    for (const size_t count : {size_t{1}, size_t{2}, size_t{4}}) {
        INFO("controls=" << count);
        LC_SplinePointsData data(false, false);
        data.useControlPoints = true;
        data.controlPoints.assign(controls.begin(), controls.begin() + count);
        data.splinePoints = {{0., 0.}, {1., 2.}, {3., 1.}, {4., 0.}};
        LC_SplinePoints spline(nullptr, data);
        const auto checkEndpoints = [&] {
            REQUIRE(spline.getSegmentCount() > 0);
            const auto start = jetAt(spline, 0., LC_CurveEvaluationSide::Right);
            const auto end = jetAt(spline, double(spline.getSegmentCount()), LC_CurveEvaluationSide::Left);
            CHECK(near(spline.getStartpoint(), start.point));
            CHECK(near(spline.getEndpoint(), end.point));
        };
        checkEndpoints();
        spline.update();
        checkEndpoints();
        spline.move({0.25, -0.5});
        checkEndpoints();
    }
}

TEST_CASE("Fit spline identity transforms preserve stored geometry and constraints",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    const auto bits = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
    const auto samePoint = [&](const RS_Vector& a, const RS_Vector& b) {
        CHECK(bits(a.x,b.x)); CHECK(bits(a.y,b.y)); CHECK(bits(a.z,b.z)); CHECK(a.valid == b.valid);
    };
    const auto check = [&](const LC_SplinePointsData& a, const LC_SplinePointsData& b) {
        REQUIRE(a.splinePoints.size() == b.splinePoints.size());
        REQUIRE(a.controlPoints.size() == b.controlPoints.size());
        for (size_t i=0;i<a.splinePoints.size();++i) samePoint(a.splinePoints[i],b.splinePoints[i]);
        for (size_t i=0;i<a.controlPoints.size();++i) samePoint(a.controlPoints[i],b.controlPoints[i]);
        CHECK(a.fitTangentsConstrained == b.fitTangentsConstrained);
        CHECK(bits(a.fitTolerance,b.fitTolerance)); samePoint(a.fitStartTangent,b.fitStartTangent); samePoint(a.fitEndTangent,b.fitEndTangent);
    };
    {
        const int mode=GENERATE(0,1,2);
        INFO("mode=" << mode);
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
        CountingSpline spline(data);
        spline.getData().controlPoints[1].x += 1e-12;
        LC_CurveJet start,end;
        REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right,start));
        REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()),LC_CurveEvaluationSide::Left,end));
        spline.getData().fitTangentsConstrained=true;
        spline.getData().fitStartTangent=start.first;
        spline.getData().fitEndTangent=end.first;
        spline.getData().fitTolerance=1e-7;
        REQUIRE(spline.fitTangentsMatchCurve());
        if (mode==1) spline.getData().useControlPoints=true;
        if (mode==2) spline.getData().cut=true;
        const auto before=spline.getData();
        SECTION("zero translation") { spline.move({-0.,0.,-0.}); }
        SECTION("zero angle with aliased pivot") { spline.rotate(spline.getData().splinePoints[1],-0.); }
        SECTION("identity vector rotation with aliased pivot") { spline.rotate(spline.getData().controlPoints[1],RS_Vector{1.,0.}); }
        SECTION("unit scale with aliased pivot") { spline.scale(spline.getData().splinePoints[1],RS_Vector{1.,1.}); }
        SECTION("zero shear") { spline.shear(-0.); }
        CHECK(spline.updates==0);
        check(spline.getData(),before);
    }
}

TEST_CASE("Identity-transform guard preserves real and invalid transform behavior",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr,std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates=0;
    };
    LC_SplinePointsData data{false,false};
    data.splinePoints={{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
    CountingSpline spline(data);
    SECTION("Nonzero translation") { spline.move({1.,0.}); }
    SECTION("Nonzero scalar rotation") { spline.rotate({0.,0.},0.1); }
    SECTION("Nonidentity vector rotation") { spline.rotate({0.,0.},RS_Vector{0.,1.}); }
    SECTION("Nonunit planar scale") { spline.scale({0.,0.},RS_Vector{2.,1.}); }
    SECTION("Nonzero shear") { spline.shear(0.1); }
    SECTION("Invalid zero displacement retains prior update behavior") { spline.move(RS_Vector(false)); }
    SECTION("Invalid pivot retains prior update behavior") { spline.rotate(RS_Vector(false),0.); }
    SECTION("Invalid stored point retains prior update behavior") {
        spline.getData().controlPoints[1].valid=false;
        spline.move({0.,0.});
    }
    SECTION("Nonfinite stored point retains prior update behavior") {
        spline.getData().controlPoints[1].x=std::numeric_limits<double>::infinity();
        spline.move({0.,0.});
    }
    SECTION("Unit XY scale with a real tangent Z change") {
        spline.getData().fitStartTangent.z=3.;
        spline.scale({0.,0.},RS_Vector{1.,1.,2.});
        CHECK(spline.getData().fitStartTangent.z==6.);
    }
    CHECK(spline.updates==1);
}

TEST_CASE("Unit XYZ scale preserves nonplanar tangent metadata",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr,std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates=0;
    };
    LC_SplinePointsData data{false,false};
    data.splinePoints={{0.,0.},{1.,2.},{3.,1.5},{4.,0.}};
    CountingSpline spline(data);
    spline.getData().fitStartTangent.z=3.;
    spline.getData().fitEndTangent.z=-2.;
    spline.scale({0.,0.},RS_Vector{1.,1.,1.});
    CHECK(spline.updates==0);
    CHECK(spline.getData().fitStartTangent.z==3.);
    CHECK(spline.getData().fitEndTangent.z==-2.);
}

TEST_CASE("Identity transforms refresh spline bounds without refitting",
          "[spline][LC_SplinePoints][identity-transform-audit]") {
    LC_SplinePointsData data{false,false};
    data.useControlPoints=true;
    data.controlPoints={{0.,0.},{1.,2.},{4.,0.}};
    LC_SplinePoints spline(nullptr,data);
    const double oldLength=spline.getLength();
    REQUIRE(spline.getMax().x < 20.);
    spline.getData().controlPoints.back()={20.,0.};
    SECTION("zero translation") { spline.move({0.,0.}); }
    SECTION("zero scalar rotation") { spline.rotate({0.,0.},0.); }
    SECTION("identity vector rotation") { spline.rotate({0.,0.},RS_Vector{1.,0.}); }
    SECTION("unit scale") { spline.scale({0.,0.},RS_Vector{1.,1.}); }
    SECTION("zero shear") { spline.shear(0.); }
    SECTION("zero reference move") { spline.moveRef({0.,0.},{0.,0.}); }
    SECTION("unmatched reference move") { spline.moveRef({100.,100.},{1.,0.}); }
    SECTION("rounded-away reference move") { spline.moveRef({20.,0.},{1e-300,0.}); }
    CHECK(spline.getData().controlPoints.back().x==20.);
    CHECK(spline.getMax().x==20.);
    CHECK(spline.getLength()>oldLength);
}

TEST_CASE("Rounded-away fit-spline transforms preserve the stored net",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    const auto sameBits = [](double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; };
    const auto checkPoints = [&](const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
        REQUIRE(a.size() == b.size());
        for (size_t i = 0; i < a.size(); ++i) {
            CHECK(sameBits(a[i].x, b[i].x)); CHECK(sameBits(a[i].y, b[i].y));
            CHECK(sameBits(a[i].z, b[i].z)); CHECK(a[i].valid == b[i].valid);
        }
    };
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    spline.getData().controlPoints[1].x += 1e-12;
    const auto before = spline.getData();
    SECTION("Nonzero translation rounds away") { spline.move({1e-300, 1e-300, 0.}); }
    SECTION("Nonzero rotation rounds away") { spline.rotate({0.,0.,0.}, RS_Vector{1.,1e-300,0.}); }
    SECTION("Nonzero shear rounds away") { spline.shear(1e-300); }
    CHECK(spline.updates == 0);
    checkPoints(spline.getData().splinePoints, before.splinePoints);
    checkPoints(spline.getData().controlPoints, before.controlPoints);
    CHECK(spline.getData().fitTangentsConstrained == before.fitTangentsConstrained);
}

TEST_CASE("Nonidentity scale fixing a fit-spline line does not refit it",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{1.,2.},{1.,3.},{1.,4.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    for (auto& point : spline.getData().controlPoints) point.x = 1.;
    spline.getData().controlPoints[1].y += 1e-12;
    LC_CurveJet start, end;
    REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
    REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()), LC_CurveEvaluationSide::Left, end));
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = start.first;
    spline.getData().fitEndTangent = end.first;
    REQUIRE(spline.fitTangentsMatchCurve());
    const auto before = spline.getData();
    spline.scale({1.,0.,0.}, {2.,1.,1.});
    CHECK(spline.updates == 0);
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.x, &before.fitStartTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.y, &before.fitStartTangent.y, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.x, &before.fitEndTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.y, &before.fitEndTangent.y, sizeof(double)) == 0);
    REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
    for (size_t i = 0; i < before.controlPoints.size(); ++i) {
        CHECK(std::memcmp(&spline.getData().controlPoints[i].x, &before.controlPoints[i].x, sizeof(double)) == 0);
        CHECK(std::memcmp(&spline.getData().controlPoints[i].y, &before.controlPoints[i].y, sizeof(double)) == 0);
    }
}

TEST_CASE("Rounded-transform guard retains real tangent edits and empty-net fallback",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    SECTION("A changed tangent is not treated as a no-op") {
        CountingSpline spline(data);
        spline.getData().fitStartTangent = {0.,1.,0.};
        spline.rotate({0.,0.,0.}, RS_Vector{1.,1e-300,0.});
        CHECK(spline.updates == 1);
        CHECK(spline.getData().fitStartTangent.x == -1e-300);
    }
    SECTION("Empty control mode still takes the fit fallback") {
        data.useControlPoints = true;
        CountingSpline spline(data);
        REQUIRE(spline.getData().controlPoints.empty());
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
        CHECK_FALSE(spline.getData().controlPoints.empty());
    }
}

TEST_CASE("Rounded-away shear retains matching fit tangent metadata",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    CountingSpline spline(data);
    REQUIRE(spline.getData().controlPoints.size() >= 3);
    spline.getData().controlPoints[1].x += 1e-12;
    LC_CurveJet start, end;
    REQUIRE(spline.tryEvaluateJet(0., LC_CurveEvaluationSide::Right, start));
    REQUIRE(spline.tryEvaluateJet(static_cast<double>(spline.getSegmentCount()), LC_CurveEvaluationSide::Left, end));
    spline.getData().fitTangentsConstrained = true;
    spline.getData().fitStartTangent = start.first;
    spline.getData().fitEndTangent = end.first;
    REQUIRE(spline.fitTangentsMatchCurve());
    const auto before = spline.getData();
    spline.shear(1e-300);
    CHECK(spline.updates == 0);
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.x, &before.fitStartTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitStartTangent.y, &before.fitStartTangent.y, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.x, &before.fitEndTangent.x, sizeof(double)) == 0);
    CHECK(std::memcmp(&spline.getData().fitEndTangent.y, &before.fitEndTangent.y, sizeof(double)) == 0);
}

TEST_CASE("Rounded-transform guard handles control-only and incomplete modes",
          "[spline][LC_SplinePoints][rounded-transform-audit]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    const std::vector<RS_Vector> controls{{1.,1.},{2.,3.},{4.,2.},{5.,1.}};
    for (const bool closed : {false, true}) {
        for (const bool cut : {false, true}) {
            for (size_t count = 1; count <= controls.size(); ++count) {
                INFO("closed=" << closed << " cut=" << cut << " count=" << count);
                LC_SplinePointsData data{closed, cut};
                data.useControlPoints = true;
                data.controlPoints.assign(controls.begin(), controls.begin() + count);
                CountingSpline spline(data);
                spline.move({1e-300, 1e-300, 0.});
                CHECK(spline.updates == 0);
                REQUIRE(spline.getData().controlPoints.size() == count);
                for (size_t i = 0; i < count; ++i) {
                    CHECK(spline.getData().controlPoints[i].x == controls[i].x);
                    CHECK(spline.getData().controlPoints[i].y == controls[i].y);
                }
            }
        }
    }
    SECTION("Incomplete fit mode retains the old update path") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        CountingSpline spline(data);
        spline.getData().useControlPoints = false;
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
    }
    SECTION("Invalid geometry retains the old update path") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        CountingSpline spline(data);
        spline.getData().controlPoints[1].valid = false;
        spline.move({1e-300, 1e-300, 0.});
        CHECK(spline.updates == 1);
    }
    SECTION("A changed signed-zero point is not a no-op") {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints = {{-0., 1.}, {2., 3.}, {4., 2.}};
        CountingSpline spline(data);
        spline.move({1e-300, 0., 0.});
        CHECK(spline.updates == 1);
        CHECK(spline.getData().controlPoints.front().x == 1e-300);
    }
}

TEST_CASE("Rounded-transform guard keeps incomplete duplicate fits on the update path",
          "[spline][LC_SplinePoints][rounded-transform-audit][duplicate-fits]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData d) : LC_SplinePoints(nullptr, std::move(d)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    struct Example { const char* name; bool closed; std::vector<RS_Vector> fits; };
    const RS_Vector a{1., 1., 0.}, az{1., 1., -0.}, b{2., 3., 0.}, c{4., 2., 0.};
    const std::vector<Example> incomplete{
        {"open consecutive duplicates", false, {a, az, a, az}},
        {"closed two points", true, {a, b}},
        {"closed duplicate runs", true, {a, az, b, b}},
        {"closed repeated endpoint", true, {a, b, az}},
        {"closed duplicate runs and endpoint", true, {a, az, b, b, a, az}},
        {"closed alternating two positions", true, {a, b, az, b}}
    };
    const std::vector<RS_Vector> controls{{1.,1.,0.}, {2.,3.,0.}, {4.,2.,0.}, {5.,1.,0.}};
    const auto sameBits = [](double x, double y) { return std::memcmp(&x, &y, sizeof(double)) == 0; };
    for (const auto& example : incomplete) {
        INFO(example.name);
        LC_SplinePointsData data{example.closed, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        data.splinePoints = example.fits;
        CountingSpline actual(data);
        LC_SplinePoints expected(nullptr, data);
        actual.getData().useControlPoints = false;
        expected.getData().useControlPoints = false;
        expected.update();
        actual.move({1e-300, 1e-300, -0.});
        CHECK(actual.updates == 1);
        const auto& aControls = actual.getData().controlPoints;
        const auto& eControls = expected.getData().controlPoints;
        CHECK(aControls.size() == eControls.size());
        for (size_t i = 0; i < std::min(aControls.size(), eControls.size()); ++i) {
            CHECK(sameBits(aControls[i].x, eControls[i].x));
            CHECK(sameBits(aControls[i].y, eControls[i].y));
            CHECK(sameBits(aControls[i].z, eControls[i].z));
            CHECK(aControls[i].valid == eControls[i].valid);
        }
    }
    const std::vector<Example> complete{
        {"open two positions with duplicates", false, {a, az, b, b}},
        {"closed three positions and repeated endpoint", true, {a, az, b, b, c, c, az}}
    };
    for (const auto& example : complete) {
        INFO(example.name);
        LC_SplinePointsData data{example.closed, false};
        data.useControlPoints = true;
        data.controlPoints = controls;
        data.splinePoints = example.fits;
        CountingSpline actual(data);
        actual.getData().useControlPoints = false;
        const auto before = actual.getData().controlPoints;
        actual.move({1e-300, 1e-300, -0.});
        CHECK(actual.updates == 0);
        REQUIRE(actual.getData().controlPoints.size() == before.size());
        for (size_t i = 0; i < before.size(); ++i) {
            CHECK(sameBits(actual.getData().controlPoints[i].x, before[i].x));
            CHECK(sameBits(actual.getData().controlPoints[i].y, before[i].y));
            CHECK(sameBits(actual.getData().controlPoints[i].z, before[i].z));
        }
    }
}

TEST_CASE("LC_SplinePoints mirror preserves an exact no-op fit and refreshes derived state",
          "[spline][LC_SplinePoints][mirror]") {
    class CountingSpline final : public LC_SplinePoints {
    public:
        explicit CountingSpline(LC_SplinePointsData data)
            : LC_SplinePoints(nullptr, std::move(data)) {}
        void update() override { ++updates; LC_SplinePoints::update(); }
        int updates = 0;
    };
    const auto sameBits = [](double a, double b) {
        return std::memcmp(&a, &b, sizeof(double)) == 0;
    };
    const auto samePoint = [&](const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameBits(a.x, b.x) && sameBits(a.y, b.y) &&
               sameBits(a.z, b.z);
    };
    const auto horizontalFit = [] {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1., 0.};
        data.fitEndTangent = {1., 0.};
        return data;
    };

    SECTION("fixed axis preserves fit/control/tangent bits and refreshes bounds/length") {
        CountingSpline spline(horizontalFit());
        REQUIRE(spline.getData().controlPoints.size() >= 3);
        for (size_t i = 0; i < spline.getData().controlPoints.size(); ++i) {
            spline.getData().controlPoints[i] = {static_cast<double>(i + 1), 0.};
        }
        spline.getData().controlPoints[1].x += 0.125;
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().splinePoints.size() == before.splinePoints.size());
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.splinePoints.size(); ++i) {
            CHECK(samePoint(spline.getData().splinePoints[i], before.splinePoints[i]));
        }
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
        CHECK(samePoint(spline.getData().fitStartTangent, before.fitStartTangent));
        CHECK(samePoint(spline.getData().fitEndTangent, before.fitEndTangent));
    }

    SECTION("no-op refreshes bounds and length for cut control geometry") {
        LC_SplinePointsData data{false, true};
        data.useControlPoints = true;
        data.controlPoints = {{0., 0.}, {1., 0.}, {4., 0.}};
        CountingSpline spline(std::move(data));
        const double staleMaximum = spline.getMax().x;
        const double staleLength = spline.getLength();
        spline.getData().controlPoints.back().x = 100.;

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        CHECK(spline.getMax().x > staleMaximum);
        CHECK(spline.getMax().x >= 100.);
        CHECK(spline.getLength() > staleLength);
    }

    SECTION("closed fixed-axis fit also preserves its wrapped stored net") {
        LC_SplinePointsData data{true, false};
        data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
        CountingSpline spline(std::move(data));
        REQUIRE_FALSE(spline.getData().controlPoints.empty());
        for (size_t i = 0; i < spline.getData().controlPoints.size(); ++i) {
            spline.getData().controlPoints[i] = {static_cast<double>(i + 1), 0.};
        }
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, {1., 0.});

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
    }

    SECTION("nonzero mirror rounded away at every stored point is a no-op") {
        const RS_Vector axis{4.727776836727315, 9.234225161033518};
        const RS_Vector point{14.607403864929505, 28.53096941019812};
        RS_Vector reflected = point;
        reflected.mirror({0., 0.}, axis);
        REQUIRE(samePoint(reflected, point));
        REQUIRE(point.x * axis.y != point.y * axis.x);

        LC_SplinePointsData data{false, false};
        data.splinePoints = {point, point * 2., point * 4., point * 8.};
        data.fitStartTangent = point;
        data.fitEndTangent = point * 2.;
        CountingSpline spline(std::move(data));
        spline.getData().controlPoints = {point * 2., point * 4., point * 8., point * 16.};
        const LC_SplinePointsData before = spline.getData();

        spline.mirror({0., 0.}, axis);

        CHECK(spline.updates == 0);
        REQUIRE(spline.getData().splinePoints.size() == before.splinePoints.size());
        REQUIRE(spline.getData().controlPoints.size() == before.controlPoints.size());
        for (size_t i = 0; i < before.splinePoints.size(); ++i) {
            CHECK(samePoint(spline.getData().splinePoints[i], before.splinePoints[i]));
        }
        for (size_t i = 0; i < before.controlPoints.size(); ++i) {
            CHECK(samePoint(spline.getData().controlPoints[i], before.controlPoints[i]));
        }
        CHECK(samePoint(spline.getData().fitStartTangent, before.fitStartTangent));
        CHECK(samePoint(spline.getData().fitEndTangent, before.fitEndTangent));
    }

    SECTION("real and degenerate mirrors keep the existing update path") {
        CountingSpline changed(horizontalFit());
        changed.getData().splinePoints[1].y = 2.;
        changed.mirror({0., 0.}, {1., 0.});
        CHECK(changed.updates == 1);
        CHECK(changed.getData().splinePoints[1].y == -2.);

        CountingSpline degenerate(horizontalFit());
        degenerate.mirror({0., 0.}, {0., 0.});
        CHECK(degenerate.updates == 1);
    }

    SECTION("invalid, incomplete and signed-zero cases keep the existing update path") {
        CountingSpline invalid(horizontalFit());
        invalid.getData().controlPoints[1].valid = false;
        invalid.mirror({0., 0.}, {1., 0.});
        CHECK(invalid.updates == 1);

        LC_SplinePointsData incompleteData = horizontalFit();
        incompleteData.splinePoints = {{1., 0.}, {1., 0.}};
        CountingSpline incomplete(std::move(incompleteData));
        incomplete.mirror({0., 0.}, {1., 0.});
        CHECK(incomplete.updates == 1);

        CountingSpline signedZero(horizontalFit());
        signedZero.getData().controlPoints[1].y = -0.;
        signedZero.mirror({0., 0.}, {1., 0.});
        CHECK(signedZero.updates == 1);

        CountingSpline nonfiniteAxis(horizontalFit());
        nonfiniteAxis.mirror({0., 0.},
            {std::numeric_limits<double>::infinity(), 0.});
        CHECK(nonfiniteAxis.updates == 1);
    }
}

TEST_CASE("LC_SplinePoints mirror preserves ambient rounding mode and raised flags",
          "[spline][LC_SplinePoints][mirror][fenv]") {
    std::fenv_t originalEnvironment;
    REQUIRE(std::fegetenv(&originalEnvironment) == 0);
    struct RestoreEnvironment {
        std::fenv_t environment;
        ~RestoreEnvironment() { std::fesetenv(&environment); }
    } restore{originalEnvironment};

    const int originalRounding = std::fegetround();
    REQUIRE(originalRounding != -1);
    REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
    REQUIRE(std::feraiseexcept(FE_DIVBYZERO) == 0);
    const int beforeFlags = std::fetestexcept(FE_ALL_EXCEPT);
    REQUIRE((beforeFlags & FE_DIVBYZERO) != 0);

    LC_SplinePointsData data{false, false};
    data.splinePoints = {{1., 0.}, {2., 0.}, {4., 0.}, {5., 0.}};
    LC_SplinePoints spline(nullptr, data);
    spline.mirror({0., 0.}, {1., 0.});

    const int afterFlags = std::fetestexcept(FE_ALL_EXCEPT);
    CHECK((afterFlags & beforeFlags) == beforeFlags);
    CHECK(std::fegetround() == originalRounding);
}

TEST_CASE("LC_SplinePoints certifies XYZ distance at fit tolerance boundaries",
          "[spline][LC_SplinePoints][fit-tangents][certificate]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0.5, 0}, {1, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0, 0}, {1, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = fit.fitEndTangent = {1, 0};
    const auto tiny = std::numeric_limits<double>::denorm_min();
    const auto tolerance = fit.fitTolerance;
    SECTION("an endpoint at tolerance is accepted but extra Z is outside") {
        fit.splinePoints.front() = {0, tolerance, 0};
        CHECK(spline.fitTangentsMatchCurve());
        fit.splinePoints.front().z = tiny;
        const auto before = fit.splinePoints;
        CHECK_FALSE(spline.fitTangentsMatchCurve());
        CHECK(fit.splinePoints == before);
    }
    SECTION("an interior point is certified on the represented segment") {
        fit.splinePoints[1] = {0.5, tolerance, 0};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        fit.splinePoints[1].z = tiny;
        const auto before = fit.splinePoints;
        CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        CHECK(fit.splinePoints == before);
        CHECK_FALSE(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK(exhausted);
    }
}

TEST_CASE("LC_SplinePoints certifies fit samples across multiple quadratic segments",
          "[spline][LC_SplinePoints][fit-tangents][certificate][multi-segment]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0.75, 0.875}, {2.25, -0.25}, {3, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1, 2};
    fit.fitEndTangent = {1, 1};
    // Quadratic midpoint values are computed independently from Bernstein
    // coefficients; they lie on the two represented segments.
    fit.splinePoints[1] = {0.875, 1.125};
    fit.splinePoints[2] = {2.125, -0.375};
    REQUIRE(spline.getSegmentCount() == 2);
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(4, exhausted));
    CHECK_FALSE(exhausted);
    fit.splinePoints[1].y += 0.1;
    CHECK_FALSE(spline.fitTangentsMatchCurve(4, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("LC_SplinePoints fit certification handles high origins and global work limits",
          "[spline][LC_SplinePoints][fit-tangents][certificate][budget]") {
    SECTION("large origin keeps an independently known quadratic sample") {
        constexpr double origin = 1e16;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{origin, origin}, {origin + 8192, origin + 8192},
                             {origin + 16384, origin}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints = {{origin, origin}, {origin + 8192, origin + 16384},
                             {origin + 16384, origin}};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = {1, 2};
        fit.fitEndTangent = {1, -2};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
        fit.splinePoints[1].y += 1024;
        CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
        CHECK_FALSE(exhausted);
    }
    SECTION("endpoint-only input is capped before control-net scanning") {
        constexpr std::size_t limit = std::size_t{1} << 20;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints.assign(limit, {0, 0});
        fit.controlPoints[1] = {1, 0};
        fit.controlPoints[limit - 2] = {static_cast<double>(limit - 2), 0};
        fit.controlPoints[limit - 1] = {static_cast<double>(limit - 1), 0};
        fit.splinePoints.back() = fit.controlPoints.back();
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        bool exhausted = true;
        CHECK(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK_FALSE(exhausted);
        fit.controlPoints.emplace_back(static_cast<double>(limit), 0);
        fit.splinePoints.back() = fit.controlPoints.back();
        const auto* originalStorage = fit.controlPoints.data();
        CHECK_FALSE(spline.fitTangentsMatchCurve(0, exhausted));
        CHECK(exhausted);
        CHECK(fit.controlPoints.size() == limit + 1);
        CHECK(fit.controlPoints.data() == originalStorage);
        CHECK((fit.controlPoints.front() == RS_Vector{0, 0}));
        CHECK((fit.controlPoints.back() == RS_Vector{static_cast<double>(limit), 0}));
    }
    SECTION("fit-vector length is capped even when the point-span product fits") {
        constexpr std::size_t limit = std::size_t{1} << 20;
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints = {{0, 0}, {1, 0}};
        fit.splinePoints.assign(limit + 1, {0, 0});
        fit.splinePoints.back() = {1, 0};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        REQUIRE(LC_SplinePoints::fitTangentChecksWithinBudget(
            fit.splinePoints.size(), spline.getSegmentCount(), limit));
        const auto* originalStorage = fit.splinePoints.data();
        bool exhausted = false;
        CHECK_FALSE(spline.fitTangentsMatchCurve(std::numeric_limits<std::size_t>::max(), exhausted));
        CHECK(exhausted);
        CHECK(fit.splinePoints.size() == limit + 1);
        CHECK(fit.splinePoints.data() == originalStorage);
        CHECK((fit.splinePoints.back() == RS_Vector{1, 0}));
    }
    SECTION("the global operation preflight refuses before point-by-span work") {
        LC_SplinePointsData data{false, false};
        data.splinePoints = {{0, 0}, {1, 0}};
        data.fitTolerance = 1e-8;
        LC_SplinePoints spline{nullptr, data};
        auto& fit = spline.getData();
        fit.controlPoints.clear();
        for (int i = 0; i < 1027; ++i) fit.controlPoints.emplace_back(i, 0);
        fit.splinePoints.assign(1027, {0, 0});
        fit.splinePoints.back() = {1026, 0};
        fit.fitTangentsConstrained = true;
        fit.fitStartTangent = fit.fitEndTangent = {1, 0};
        REQUIRE(spline.getSegmentCount() == 1025);
        const auto beforeControl = fit.controlPoints;
        const auto beforeFit = fit.splinePoints;
        bool exhausted = false;
        CHECK_FALSE(spline.fitTangentsMatchCurve(std::numeric_limits<std::size_t>::max(), exhausted));
        CHECK(exhausted);
        CHECK_FALSE(spline.fitTangentsMatchCurve());
        CHECK(fit.controlPoints == beforeControl);
        CHECK(fit.splinePoints == beforeFit);
    }
}

TEST_CASE("LC_SplinePoints bounds a nearly constant span at a 3D tolerance boundary",
          "[spline][LC_SplinePoints][fit-tangents][certificate][boundary-hull]") {
    const double tiny = std::numeric_limits<double>::denorm_min();
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {0, 1e-8}, {1, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    // The first quadratic varies by one subnormal unit in x; it is not a
    // constant segment. Both segments have z = 0 and y = 0 throughout.
    fit.controlPoints = {{0, 0}, {tiny, 0}, {tiny, 0}, {1, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {0, 0};
    fit.fitEndTangent = {1, 0};
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(2, exhausted));
    CHECK_FALSE(exhausted);
    // The extra positive z makes every point farther than tolerance even
    // though a rounded floating-point norm cannot distinguish that distance.
    fit.splinePoints[1].z = tiny;
    CHECK_FALSE(spline.fitTangentsMatchCurve(2, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("Spline-points midpoint avoids overflow while preserving ordinary rounding",
          "[spline][LC_SplinePoints][midpoint]") {
    const double m = std::numeric_limits<double>::max();
    const double tiny = std::numeric_limits<double>::denorm_min();
    for (const auto& pair : std::vector<std::pair<double, double>>{
             {m, m}, {-m, -m}, {m, m * 0.6}, {-m, -m * 0.6}}) {
        const double actual = LC_SplineMidpoint::coordinate(pair.first, pair.second);
        CHECK(std::isfinite(actual));
        CHECK(actual == pair.first * 0.5 + pair.second * 0.5);
    }
    for (const auto& pair : std::vector<std::pair<double, double>>{
             {m, -m}, {1., 3.}, {-3., 1.}, {tiny, tiny}, {-0., -0.}}) {
        const double expected = (pair.first + pair.second) * 0.5;
        const double actual = LC_SplineMidpoint::coordinate(pair.first, pair.second);
        CHECK(std::memcmp(&actual, &expected, sizeof(double)) == 0);
    }
}

TEST_CASE("Spline-points segment joins remain finite at large origins",
          "[spline][LC_SplinePoints][midpoint]") {
    const double origin = std::ldexp(1., 1023);
    const double step = std::ldexp(1., 985);
    for (const double sign : {1., -1.}) {
        const std::vector<RS_Vector> controls = {{sign * origin, 0},
            {sign * (origin + step), step}, {sign * (origin + 2 * step), 0},
            {sign * (origin + 3 * step), step}};
        for (const bool closed : {false, true}) {
            const auto spline = fromControlPoints(controls, closed);
            LC_SplinePointsSegment previous;
            for (size_t i = 0; i < spline.getSegmentCount(); ++i) {
                LC_SplinePointsSegment segment;
                REQUIRE(spline.tryGetSegment(i, segment));
                CHECK(std::isfinite(segment.start.x));
                CHECK(std::isfinite(segment.end.x));
                RS_Vector start, control, end;
                REQUIRE(spline.getQuadPoints(static_cast<int>(i + 1), &start, &control, &end) == 3);
                CHECK(start == segment.start);
                CHECK(control == segment.control);
                CHECK(end == segment.end);
                if (i != 0) CHECK(previous.end == segment.start);
                previous = segment;
            }
            if (closed) {
                LC_SplinePointsSegment first;
                REQUIRE(spline.tryGetSegment(0, first));
                CHECK(previous.end == first.start);
            }
        }
    }
}

TEST_CASE("Spline-points bounds enclose high-origin quadratic extrema",
          "[spline][LC_SplinePoints][midpoint][bounds]") {
    const double m = std::numeric_limits<double>::max();
    for (const double sign : {1., -1.}) {
        const auto spline = fromControlPoints({{sign * m * 0.6, 0}, {sign * m * 0.9, 0},
                                                {sign * m * 0.6, 0}, {sign * m * 0.6, 0}});
        // First segment's interior at t=1/2, evaluated with weights before
        // adding so the independent witness itself cannot overflow.
        const double sample = sign * (m * 0.6 * 0.25 + m * 0.9 * 0.5 + m * 0.75 * 0.25);
        CHECK(spline.getMin().x <= sample);
        CHECK(spline.getMax().x >= sample);
    }
}

TEST_CASE("LC_SplinePoints fit verification handles large interior joins safely",
          "[spline][LC_SplinePoints][fit-tangents][certificate][overflow]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 0}, {0, 0}};
    data.fitTolerance = 1e-8;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    const double m = std::numeric_limits<double>::max();
    fit.controlPoints = {{0, 0}, {m * 0.25, 0}, {m * 0.6, 0}, {m * 0.75, 0},
                         {m * 0.75, 0}, {m * 0.2, 0}, {0, 0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1, 0};
    fit.fitEndTangent = {-1, 0};
    const auto beforeControl = fit.controlPoints;
    const auto beforeFit = fit.splinePoints;
    LC_SplinePointsSegment segment;
    REQUIRE(spline.tryGetSegment(2, segment));
    CHECK(std::isfinite(segment.start.x));
    CHECK(std::isfinite(segment.end.x));
    bool exhausted = true;
    bool matched = true;
    CHECK_NOTHROW(matched = spline.fitTangentsMatchCurve(5, exhausted));
    // The first continuous segment runs from x=0 past x=1, so the
    // interior fit sample lies on it; the final sample returns to x=0.
    CHECK(matched);
    CHECK_FALSE(exhausted);
    CHECK(fit.controlPoints == beforeControl);
    CHECK(fit.splinePoints == beforeFit);
}

TEST_CASE("LC_SplinePoints certifies samples at a self-intersection",
          "[spline][LC_SplinePoints][fit-tangents][certificate][loop]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0,0}, {1.25,1.5}, {1,10.0/9.0}, {0.75,1.5}, {2,0}};
    data.fitTolerance = 1e-10;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0,0}, {2,2}, {0,2}, {2,0}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1,1};
    fit.fitEndTangent = {1,-1};
    REQUIRE(spline.getSegmentCount() == 2);
    // The two independently derived quadratic pieces cross at (1, 10/9),
    // with local parameters 1/3 and 2/3. This checks point proximity, not
    // fit-sample ordering or which branch the author intended.
    bool exhausted = true;
    CHECK(spline.fitTangentsMatchCurve(6, exhausted));
    CHECK_FALSE(exhausted);
    fit.splinePoints[2].y += 0.2;
    CHECK_FALSE(spline.fitTangentsMatchCurve(6, exhausted));
    CHECK_FALSE(exhausted);
}

TEST_CASE("LC_SplinePoints reports actual interval-work exhaustion",
          "[spline][LC_SplinePoints][fit-tangents][certificate][exhaustion][.slow]") {
    constexpr double h = 1.0 / 16.0;
    const double tiny = std::numeric_limits<double>::denorm_min();
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0,0}, {0.375 - 3*h, 0.140625 + 4*h, tiny}, {1,1}};
    data.fitTolerance = 5*h;
    LC_SplinePoints spline{nullptr, data};
    auto& fit = spline.getData();
    fit.controlPoints = {{0,0}, {0.5,0}, {1,1}};
    fit.fitTangentsConstrained = true;
    fit.fitStartTangent = {1,0};
    fit.fitEndTangent = {1,2};
    // Q(t)=(t,t^2). The xy distance is minimized uniquely at t=3/8
    // (its derivative is 2t^3 + 7t/32 - 3/16, strictly increasing).
    // There the xy distance equals 5/16; any positive z lies outside.
    const auto beforeFit = fit.splinePoints;
    const auto beforeControls = fit.controlPoints;
    bool exhausted = false;
    CHECK_FALSE(spline.fitTangentsMatchCurve(1, exhausted));
    CHECK(exhausted);
    CHECK(fit.splinePoints == beforeFit);
    CHECK(fit.controlPoints == beforeControls);
}
