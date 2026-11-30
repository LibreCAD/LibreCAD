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
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "lc_splinepoints.h"
#include "rs_vector.h"

using Catch::Approx;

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
