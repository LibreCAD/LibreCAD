/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The curve offset engine: Direct offsets, topology, cusps and limits.

#include "lc_curveoffset_fixture.h"

TEST_CASE("A straight source offsets exactly to either side", "[curve-offset][direct]") {
    const LC_SplinePoints line = fromControlPoints({{0.0, 0.0}, {10.0, 0.0}});
    const RS_Spline linear = makeSpline(1, {{0.0, 0.0}, {10.0, 0.0}}, {0, 0, 1, 1});
    for (const RS_Entity* source : std::vector<const RS_Entity*>{&line, &linear}) {
        const LC_CurveOffsetGeometryResult left = offsetTowards(*source, RS_Vector{5.0, 7.0}, 2.0);
        REQUIRE(left.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(left.branches.size() == 1);
        const LC_OffsetBranch& branch = left.branches.front();
        CHECK(branch.straight);
        REQUIRE(branch.cubicPieces.size() == 1);
        CHECK(branch.cubicPieces[0].bezier[0] == RS_Vector(0.0, 2.0));
        CHECK(branch.cubicPieces[0].bezier[3] == RS_Vector(10.0, 2.0));
        CHECK(left.signedDistance == 2.0);

        const LC_CurveOffsetGeometryResult right = offsetTowards(*source, RS_Vector{5.0, -0.1}, 2.0);
        REQUIRE(right.status == LC_CurveOffsetStatus::Ok);
        CHECK(right.signedDistance == -2.0);
        CHECK(right.branches.front().cubicPieces[0].bezier[3] == RS_Vector(10.0, -2.0));
    }
}

TEST_CASE("Native circles preserve exact normals near inner collapse",
          "[curve-offset][direct][circle][oracle]") {
    const RS_Circle source{nullptr, RS_CircleData{{5.0, -2.0}, 2.0}};
    const EvalFn exactCircle = [data = source.getData()](const double parameter, LC_CurveEvaluationSide,
                                                         LC_CurveJet& jet) {
        const double angle = M_PI_4 + parameter;
        jet.point = data.center + RS_Vector{std::cos(angle), std::sin(angle)} * data.radius;
        jet.first = RS_Vector{-std::sin(angle), std::cos(angle)} * data.radius;
        jet.second = RS_Vector{-std::cos(angle), -std::sin(angle)} * data.radius;
        return true;
    };

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 1.9;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        CHECK(maxDeviation(result, exactCircle) <= options.tolerance.requestedGeometry);
    }

    const auto collapseOptions = LC_CurveOffset::makeDirectOptions(source, 2.0);
    const auto collapsed = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 2.0), collapseOptions,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(collapsed.branches.empty());

    const double beyondCollapseDistance = 2.1;
    const auto beyondOptions = LC_CurveOffset::makeDirectOptions(source, beyondCollapseDistance);
    const auto beyondCollapse = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, beyondCollapseDistance), beyondOptions,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(beyondCollapse.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(beyondCollapse.branches.size() == 1);
    CHECK(maxDeviation(beyondCollapse, exactCircle) <= beyondOptions.tolerance.requestedGeometry);
}

TEST_CASE("Zero-radius circles are refused without offset geometry",
          "[curve-offset][direct][circle][refusal]") {
    const RS_Circle source{nullptr, RS_CircleData{{2.0, -3.0}, 0.0}};
    CHECK_FALSE(source.getData().isValid());
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(source));

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status != LC_CurveOffsetStatus::Ok);
    CHECK(result.branches.empty());
}

TEST_CASE("Native circle offsets preserve exact normals across scale and translation",
          "[curve-offset][direct][circle][oracle][scale]") {
    for (const double scale : {1e-6, 1e-4, 1.0, 1e4, 1e8}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector center{translationRatio * scale, -translationRatio * scale};
            const double radius = 2.0 * scale;
            const double distance = 0.2 * scale;
            const RS_Circle source{nullptr, RS_CircleData{center, radius}};
            CAPTURE(scale, translationRatio);
            const EvalFn exactCircle = [center, radius](const double parameter,
                LC_CurveEvaluationSide, LC_CurveJet& jet) {
                const double angle = M_PI_4 + parameter;
                jet.point = center + RS_Vector{std::cos(angle), std::sin(angle)} * radius;
                jet.first = RS_Vector{-std::sin(angle), std::cos(angle)} * radius;
                jet.second = RS_Vector{-std::cos(angle), -std::sin(angle)} * radius;
                return true;
            };
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            REQUIRE(options.tolerance.requestedGeometry > 0.0);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                CAPTURE(side);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(maxDeviation(result, exactCircle) <= options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("Reversed circular arcs follow exact offset normals",
          "[curve-offset][direct][arc][oracle]") {
    const RS_ArcData data{{3.0, -4.0}, 4.0, 0.25, 1.5, true};
    const RS_Arc source{nullptr, data};
    REQUIRE(data.isValid());
    const EvalFn exactArc = [data](const double parameter, LC_CurveEvaluationSide, LC_CurveJet& jet) {
        const double direction = data.reversed ? -1.0 : 1.0;
        const double angle = data.angle1 + direction * parameter;
        jet.point = data.center + RS_Vector{std::cos(angle), std::sin(angle)} * data.radius;
        jet.first = RS_Vector{-std::sin(angle), std::cos(angle)} * (direction * data.radius);
        jet.second = RS_Vector{-std::cos(angle), -std::sin(angle)} * data.radius;
        return true;
    };

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 0.5;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, exactArc) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("Circular arc offsets preserve seam and near-full sweep geometry",
          "[curve-offset][direct][arc][oracle][sweep]") {
    for (const double seam : {1e-4, 1e-6, 1e-7, 1e-8}) {
        const std::array<RS_ArcData, 4> profiles{{
            {{3.0, -4.0}, 4.0, 2.0 * M_PI - seam, seam, false},
            {{3.0, -4.0}, 4.0, seam, 2.0 * M_PI - seam, false},
            {{3.0, -4.0}, 4.0, seam, 2.0 * M_PI - seam, true},
            {{3.0, -4.0}, 4.0, 2.0 * M_PI - seam, seam, true},
        }};

        for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
            const RS_ArcData data = profiles[profileIndex];
            const RS_Arc source{nullptr, data};
            CAPTURE(seam, profileIndex, data.angle1, data.angle2, data.reversed);
            REQUIRE(data.isValid());
            const EvalFn exactArc = [data](const double parameter, LC_CurveEvaluationSide,
                                           LC_CurveJet& jet) {
                const double direction = data.reversed ? -1.0 : 1.0;
                const double angle = data.angle1 + direction * parameter;
                jet.point = data.center + RS_Vector{std::cos(angle), std::sin(angle)} * data.radius;
                jet.first = RS_Vector{-std::sin(angle), std::cos(angle)} * (direction * data.radius);
                jet.second = RS_Vector{-std::cos(angle), -std::sin(angle)} * data.radius;
                return true;
            };

            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                CAPTURE(side);
                constexpr double distance = 0.5;
                const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(maxDeviation(result, exactArc) <= options.tolerance.requestedGeometry);
            }
        }
    }

    const RS_ArcData belowValidity{{0, 0}, 4.0, 2.0 * M_PI - 4e-9, 4e-9, false};
    CHECK_FALSE(belowValidity.isValid());
    const RS_Arc refused{nullptr, belowValidity};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(refused));
}

TEST_CASE("Translated long lines keep exact offset normals at small relative distance",
          "[curve-offset][direct][line][oracle]") {
    const RS_LineData data{{1.0e9, -2.0e9}, {1.0e9 + 1000.0, -2.0e9 + 250.0}};
    const RS_Line source{nullptr, data};
    const RS_Vector direction = (data.endpoint - data.startpoint) / data.startpoint.distanceTo(data.endpoint);
    const EvalFn exactLine = [data, direction](const double parameter, LC_CurveEvaluationSide,
                                               LC_CurveJet& jet) {
        jet.point = data.startpoint + direction * parameter;
        jet.first = direction;
        jet.second = {0.0, 0.0};
        return true;
    };

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 0.01;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, exactLine) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("Line offsets retain exact normals across orientation and scale boundaries",
          "[curve-offset][direct][line][oracle][precision]") {
    struct Profile {
        RS_Vector start;
        RS_Vector end;
    };
    const std::array<Profile, 3> profiles{{
        {{0.0, 0.0}, {10.0, 0.0}},
        {{0.0, 0.0}, {6.0, 8.0}},
        {{6.0, 8.0}, {0.0, 0.0}},
    }};

    for (const double scale : {1e-6, 1e-8, 1.0, 1e8, 1e10}) {
        for (const double translationRatio : {0.0, 1e6}) {
            const RS_Vector translation{translationRatio * scale, -translationRatio * scale};
            for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
                const RS_LineData data{
                    profiles[profileIndex].start * scale + translation,
                    profiles[profileIndex].end * scale + translation};
                const RS_Line source{nullptr, data};
                const RS_Vector delta = data.endpoint - data.startpoint;
                const double length = std::hypot(delta.x, delta.y);
                REQUIRE(std::isfinite(length));
                REQUIRE(length > 0.0);
                const RS_Vector direction = delta / length;
                const EvalFn exactLine = [data, direction](const double parameter,
                    LC_CurveEvaluationSide, LC_CurveJet& jet) {
                    jet.point = data.startpoint + direction * parameter;
                    jet.first = direction;
                    jet.second = {0.0, 0.0};
                    return true;
                };

                CAPTURE(scale, translationRatio, profileIndex);
                const double distance = 0.02 * scale;
                for (const LC_CurveOffsetSide side :
                     {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                    CAPTURE(side);
                    const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                    const auto result = LC_CurveOffset::buildDirectBranches(
                        source, LC_CurveOffset::makeSideRequest(side, distance), options,
                        LC_CurveOffset::makeDirectSourceBudget());
                    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                    REQUIRE(result.branches.size() == 1);
                    CHECK(result.signedDistance == (side == LC_CurveOffsetSide::Left
                        ? distance : -distance));
                    CHECK(maxDeviation(result, exactLine) <= options.tolerance.requestedGeometry);
                }
            }
        }
    }

    const double largeOrigin = 1e16;
    const double nextRepresentable = std::nextafter(largeOrigin, std::numeric_limits<double>::infinity());
    const RS_Line oneUlpLine{nullptr, RS_LineData{{largeOrigin, 0.0}, {nextRepresentable, 0.0}}};
    const auto oneUlpSource = LC_OffsetSourceGeometry::capture(oneUlpLine);
    REQUIRE(oneUlpSource);
    CHECK(oneUlpSource->isWellFormed());
    const double oneUlpLength = nextRepresentable - largeOrigin;
    REQUIRE(oneUlpLength > 0.0);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        const double distance = .25;
        const auto options = LC_CurveOffset::makeDirectOptions(oneUlpLine, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(
            oneUlpLine, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        CHECK(result.status == LC_CurveOffsetStatus::InvalidRequest);
        CHECK(result.branches.empty());
        CHECK_FALSE(std::isfinite(result.signedDistance));
    }

    const RS_Line collapsed{nullptr, RS_LineData{{largeOrigin, -1e16}, {largeOrigin + .5, -1e16}}};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(collapsed));
    const RS_Line nonfinite{nullptr, RS_LineData{{0.0, 0.0},
        {std::numeric_limits<double>::infinity(), 0.0}}};
    CHECK_FALSE(LC_OffsetSourceGeometry::capture(nonfinite));
}

TEST_CASE("A circular arc offsets to a concentric arc", "[curve-offset][direct]") {
    const RS_Vector center{3.0, -2.0};
    const RS_Spline arc = quarterCircle(center, 10.0);
    struct Case {
        RS_Vector point; // the side to offset towards
        double radius;
    };
    // outside the counter-clockwise arc is its right side, inside its left
    for (const Case& c : {Case{center + RS_Vector{20.0, 20.0}, 13.0}, Case{center + RS_Vector{1.0, 1.0}, 7.0}}) {
        const LC_CurveOffsetGeometryResult result = offsetTowards(arc, c.point, 3.0);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(arc, 3.0);
        for (const LC_OffsetCubicPiece& piece : result.branches.front().cubicPieces) {
            for (int k = 0; k <= 20; ++k) {
                CHECK(bezierAt(piece.bezier, k / 20.0).distanceTo(center) ==
                      Approx(c.radius).margin(options.tolerance.requestedGeometry));
            }
        }
        CHECK(maxDeviation(result, evaluator(arc)) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("An S-curve offsets on both sides through its inflection", "[curve-offset][direct]") {
    const RS_Spline s = sCurve();
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        const LC_CurveOffsetGeometryResult result = offsetToSide(s, side, 0.75);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, evaluator(s)) <=
              LC_CurveOffset::makeDirectOptions(s, 0.75).tolerance.requestedGeometry);
    }
}

TEST_CASE("The offset is regular or it is refused", "[curve-offset][direct][regularity]") {
    // Inside a unit arc the offset shrinks to a point at d = 1: a cusp for any
    // open offset curve. Either side of it the offset is regular.
    const RS_Spline arc = quarterCircle();
    const LC_CurveOffsetGeometryResult singular = offsetToSide(arc, LC_CurveOffsetSide::Left, 1.0);
    CHECK((singular.status == LC_CurveOffsetStatus::SingularOffset ||
           singular.status == LC_CurveOffsetStatus::AmbiguousRegularity));
    CHECK(singular.branches.empty());
    CHECK(offsetToSide(arc, LC_CurveOffsetSide::Left, 0.99).status == LC_CurveOffsetStatus::Ok);
    CHECK(offsetToSide(arc, LC_CurveOffsetSide::Left, 1.01).status == LC_CurveOffsetStatus::Ok);

    // A source that never moves has no direction anywhere (see also the
    // tests of repeated control points below).
    const RS_Spline point = makeSpline(3, {{1, 2}, {1, 2}, {1, 2}, {1, 2}}, {0, 0, 0, 0, 1, 1, 1, 1});
    const LC_CurveOffsetGeometryResult noTangent = offsetToSide(point, LC_CurveOffsetSide::Left, 0.1);
    CHECK(noTangent.status == LC_CurveOffsetStatus::UndefinedTangent);
    CHECK(noTangent.branches.empty());
}

TEST_CASE("A kink is rounded where it turns away from the offset, its sides overlap where it turns towards it",
          "[curve-offset][direct][kink]") {
    // At (3, 0) the cubic turns left, from (1, -1) to (1, 2): the right side
    // leaves a gap, rounded by an arc of radius 0.2 about the kink; on the left
    // the two sides' offsets overlap, and each branch ends there.
    const RS_Spline kinked = makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {4, 2}, {5, 2}, {6, 0}},
                                        {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    const LC_CurveOffsetGeometryResult right = offsetToSide(kinked, LC_CurveOffsetSide::Right, 0.2);
    REQUIRE(right.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(right.branches.size() == 1);
    int arcPieces = 0;
    for (const LC_OffsetCubicPiece& piece : right.branches.front().cubicPieces) {
        if (piece.provenance.arcCentre.valid) {
            ++arcPieces;
            CHECK(piece.provenance.arcCentre.distanceTo(RS_Vector{3.0, 0.0}) < 1e-12);
            CHECK(piece.bezier[0].distanceTo(RS_Vector{3.0, 0.0}) == Approx(0.2).epsilon(1e-12));
            CHECK(piece.bezier[3].distanceTo(RS_Vector{3.0, 0.0}) == Approx(0.2).epsilon(1e-12));
        }
    }
    CHECK(arcPieces > 0);

    const LC_CurveOffsetGeometryResult left = offsetToSide(kinked, LC_CurveOffsetSide::Left, 0.2);
    REQUIRE(left.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(left.branches.size() == 2);
    CHECK(left.branches[0].endEnd == LC_OffsetBranchEnd::Kink);
    CHECK(left.branches[1].startEnd == LC_OffsetBranchEnd::Kink);
    CHECK(left.branches[0].cubicPieces.back().bezier[3].distanceTo(left.branches[1].cubicPieces.front().bezier[0]) >
          0.1);

    // the same knot multiplicity with collinear handles is G1
    const RS_Spline smooth = makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 2}, {6, 0}},
                                        {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    const LC_CurveOffsetGeometryResult result = offsetToSide(smooth, LC_CurveOffsetSide::Left, 0.2);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(maxDeviation(result, evaluator(smooth)) <=
          LC_CurveOffset::makeDirectOptions(smooth, 0.2).tolerance.requestedGeometry);
}

TEST_CASE("A cusp hidden at a join where the curvature jumps splits the offset there",
          "[curve-offset][direct][cusp]") {
    // Two quadratic segments meet with a common tangent, turning right. The
    // first bends with radii between 1.4 and 11.3; the second, past the join,
    // with radii of 28 and more. At a distance between those, 1 - d kappa is
    // negative throughout the first segment and positive throughout the second:
    // no box inside either span contains a zero, yet the offset turns back at
    // the join.
    const LC_SplinePoints joined = fromControlPoints({{0, 0}, {2, 2}, {4, 0}, {24.9, -21.1}});
    auto radiusAt = [&joined](const double t, const LC_CurveEvaluationSide side) {
        LC_CurveJet j;
        REQUIRE(joined.tryEvaluateJet(t, side, j));
        const double s = j.first.magnitude();
        return s * s * s / std::abs(j.first.x * j.second.y - j.first.y * j.second.x);
    };
    const double firstMax = radiusAt(0.0, LC_CurveEvaluationSide::Right);  // largest on the first segment
    const double secondMin = radiusAt(1.0, LC_CurveEvaluationSide::Right); // smallest on the second
    const double between = std::sqrt(firstMax * secondMin);
    REQUIRE(firstMax < between);
    REQUIRE(between < secondMin);
    // the inside of the turn is the right side: one branch per segment, meeting at the join
    const LC_CurveOffsetGeometryResult split = offsetToSide(joined, LC_CurveOffsetSide::Right, between);
    REQUIRE(split.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(split.branches.size() == 2);
    CHECK(split.branches.front().cubicPieces.back().provenance.sourceT1 == 1.0);
    CHECK(maxDeviation(split, evaluator(joined)) <=
          LC_CurveOffset::makeDirectOptions(joined, between).tolerance.requestedGeometry);
    CHECK(offsetToSide(joined, LC_CurveOffsetSide::Right, 0.5).branches.size() == 1);
    CHECK(offsetToSide(joined, LC_CurveOffsetSide::Left, between).branches.size() == 1);
}

TEST_CASE("The nearest point just before a closed curve's seam decides the side", "[curve-offset][direct][side]") {
    // A thin closed strip, counter-clockwise, its seam on the top edge at
    // (10, 0.05). The point is 0.01 above the top edge, just before the seam,
    // and 0.06 above the bottom edge: the top edge, seen from outside, is nearer.
    const LC_SplinePoints strip = fromControlPoints({{0, 0.05}, {0, 0}, {20, 0}, {20, 0.05}}, true);
    const RS_Vector point{10.2, 0.06};
    const LC_OffsetSideResolution side =
        LC_CurveOffset::resolveSide(strip, point, LC_CurveOffset::makeDirectOptions(strip, 1.0));
    REQUIRE(side.status == LC_CurveOffsetStatus::Ok);
    CHECK(side.side == LC_CurveOffsetSide::Right);
}

TEST_CASE("A click outside a sharp turn at a closed curve's seam still has a side", "[curve-offset][direct][side]") {
    // The seam sits in a turn of 135 degrees within 1e-4 of parameter. The
    // nearest point lies just after the seam; refined from before it, the seam
    // itself, no minimum, is as near to the tolerance but on the incoming tangent.
    const LC_SplinePoints corner = fromControlPoints({{0, 0}, {10, 0}, {10, 10}, {0.001, 0.001}}, true);
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(corner, 1.0);
    for (const RS_Vector& point : {RS_Vector{-0.5, -1.0}, RS_Vector{-1.0, -1.0}}) {
        INFO("point " << point.x << ", " << point.y);
        const LC_OffsetSideResolution side = LC_CurveOffset::resolveSide(corner, point, options);
        REQUIRE(side.status == LC_CurveOffsetStatus::Ok);
        CHECK(side.side == LC_CurveOffsetSide::Right); // outside of a counter-clockwise curve
    }
}

TEST_CASE("Materialized nodes reject demonstrably inconsistent source occurrences", "[curve-offset][topology][materialized]") {
    const RS_Spline parabola = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1});
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    options.nodeIntersections = true;
    const auto geometry = LC_CurveOffset::buildDirectBranches(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(geometry.intersections.size() == 1);
    REQUIRE(geometry.intersections.front().kind == LC_ParametricIntersection::Kind::Transverse);
    REQUIRE(geometry.intersections.front().parameterA != geometry.intersections.front().parameterB);
    const auto materialize = [&](const LC_CurveOffsetGeometryResult& value) {
        return LC_CurveOffset::materializeBranches(parabola, value, options,
                                                   LC_CurveOffset::makeDirectSourceBudget());
    };
    const auto original = materialize(geometry);
    REQUIRE(original.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(original.entities.empty());
    REQUIRE(original.intersectionDiagnostics.nodeMatchComparisons == 1);
    REQUIRE(original.sampleUnits > geometry.exactSamples);
    auto withoutNodes = geometry;
    withoutNodes.intersections.clear();
    const auto beforeNodeCheck = materialize(withoutNodes);
    REQUIRE(beforeNodeCheck.status == LC_CurveOffsetStatus::AmbiguousTopology);
    REQUIRE(beforeNodeCheck.sampleUnits < original.sampleUnits);
    CHECK(beforeNodeCheck.intersectionDiagnostics.nodeMatchComparisons == 0);
    auto limited = options;
    limited.maxSamples = original.sampleUnits - 1;
    REQUIRE(limited.maxSamples >= beforeNodeCheck.sampleUnits);
    const auto refused = LC_CurveOffset::materializeBranches(
        parabola, geometry, limited, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(refused.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(refused.entities.empty());
    CHECK(refused.sampleUnits <= limited.maxSamples);
    CHECK(materialize(geometry).status == LC_CurveOffsetStatus::Ok);

    constexpr std::size_t extraNodes = 12;
    auto crowded = geometry;
    auto unrelated = crowded.intersections.front();
    unrelated.point += RS_Vector{1000, 1000};
    crowded.intersections.insert(crowded.intersections.begin(), extraNodes, unrelated);
    auto matchLimited = options;
    matchLimited.maxIntersectionPairs = original.intersectionDiagnostics.work.totalBoxPairs + extraNodes;
    const auto matchRefused = LC_CurveOffset::materializeBranches(
        parabola, crowded, matchLimited, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(matchRefused.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(matchRefused.entities.empty());
    CHECK(matchRefused.intersectionDiagnostics.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(matchRefused.intersectionDiagnostics.nodeMatchComparisons == extraNodes);
    CHECK(matchRefused.intersectionDiagnostics.work.totalBoxPairs +
              matchRefused.intersectionDiagnostics.nodeMatchComparisons <= matchLimited.maxIntersectionPairs);
    ++matchLimited.maxIntersectionPairs;
    const auto matchRecovered = LC_CurveOffset::materializeBranches(
        parabola, crowded, matchLimited, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(matchRecovered.status == LC_CurveOffsetStatus::Ok);
    CHECK(matchRecovered.intersectionDiagnostics.nodeMatchComparisons == extraNodes + 1);

    auto swapped = geometry;
    std::swap(swapped.intersections.front().parameterA, swapped.intersections.front().parameterB);
    std::swap(swapped.intersections.front().branchA, swapped.intersections.front().branchB);
    CHECK(materialize(swapped).status == LC_CurveOffsetStatus::Ok);

    for (const bool changeFirst : {true, false}) {
        auto mismatched = geometry;
        double& parameter = changeFirst ? mismatched.intersections.front().parameterA
                                        : mismatched.intersections.front().parameterB;
        parameter += changeFirst ? .1 : -.1;
        const auto result = materialize(mismatched);
        CAPTURE(changeFirst);
        CHECK(result.status == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(result.entities.empty());
    }
    auto outsideDomain = geometry;
    outsideDomain.intersections.front().parameterA = 2.0;
    CHECK(materialize(outsideDomain).status == LC_CurveOffsetStatus::AmbiguousTopology);

    auto duplicatedOccurrence = geometry;
    duplicatedOccurrence.intersections.front().parameterA = duplicatedOccurrence.intersections.front().parameterB;
    const auto duplicateResult = materialize(duplicatedOccurrence);
    CHECK(duplicateResult.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(duplicateResult.entities.empty());
    auto adjacentOccurrence = geometry;
    adjacentOccurrence.intersections.front().parameterA =
        std::nextafter(adjacentOccurrence.intersections.front().parameterB,
                       std::numeric_limits<double>::infinity());
    const auto adjacentResult = materialize(adjacentOccurrence);
    CHECK(adjacentResult.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(adjacentResult.entities.empty());
    auto unavailableOccurrence = geometry;
    unavailableOccurrence.intersections.front().parameterA = std::numeric_limits<double>::quiet_NaN();
    unavailableOccurrence.intersections.front().parameterB = std::numeric_limits<double>::quiet_NaN();
    const auto unavailableResult = materialize(unavailableOccurrence);
    CHECK(unavailableResult.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(unavailableResult.entities.empty());

    const double compressedDomain = 1e-6;
    const RS_Spline compressedParabola = makeSpline(
        2, {{-2, 4}, {0, -4}, {2, 4}},
        {0, 0, 0, compressedDomain, compressedDomain, compressedDomain});
    LC_CurveOffsetOptions compressedOptions = LC_CurveOffset::makeDirectOptions(compressedParabola, 1.0);
    compressedOptions.nodeIntersections = true;
    const LC_CurveOffsetGeometryResult compressedGeometry = LC_CurveOffset::buildDirectBranches(
        compressedParabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), compressedOptions,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(compressedGeometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(compressedGeometry.intersections.size() == 1);
    CHECK(std::abs(compressedGeometry.intersections.front().parameterA -
                   compressedGeometry.intersections.front().parameterB) < 1e-6);
    LC_CurveJet compressedA;
    LC_CurveJet compressedB;
    REQUIRE(compressedParabola.tryEvaluateJet(compressedGeometry.intersections.front().parameterA,
                                              LC_CurveEvaluationSide::Interior, compressedA));
    REQUIRE(compressedParabola.tryEvaluateJet(compressedGeometry.intersections.front().parameterB,
                                              LC_CurveEvaluationSide::Interior, compressedB));
    CHECK(compressedA.point.distanceTo(compressedB.point) > 1.0);
    const LC_CurveOffsetMaterializationResult compressedResult = LC_CurveOffset::materializeBranches(
        compressedParabola, compressedGeometry, compressedOptions, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(compressedResult.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(compressedResult.entities.empty());

    auto reverseDuplicate = geometry;
    reverseDuplicate.intersections.front().parameterB = reverseDuplicate.intersections.front().parameterA;
    const auto reverseDuplicateResult = materialize(reverseDuplicate);
    CHECK(reverseDuplicateResult.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(reverseDuplicateResult.entities.empty());
    auto followedByValid = geometry;
    followedByValid.intersections.insert(followedByValid.intersections.begin(),
                                         duplicatedOccurrence.intersections.front());
    const auto recovered = materialize(followedByValid);
    CHECK(recovered.status == LC_CurveOffsetStatus::Ok);
    CHECK(recovered.intersectionDiagnostics.nodeMatchComparisons == 2);
    CHECK(recovered.sampleUnits == original.sampleUnits + 1);
    auto duplicateLimited = options;
    duplicateLimited.maxSamples = beforeNodeCheck.sampleUnits;
    const auto duplicateRefused = LC_CurveOffset::materializeBranches(
        parabola, duplicatedOccurrence, duplicateLimited, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(duplicateRefused.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(duplicateRefused.entities.empty());
    CHECK(duplicateRefused.sampleUnits <= duplicateLimited.maxSamples);
}

TEST_CASE("Materialized corner-arc nodes require matching arc provenance",
          "[curve-offset][topology][materialized][corner-arc]") {
    const LC_OffsetPolylineData data{{-5, 0}, {2.5, -3}, false,
        {RS_LineData{{-5, 0}, {0, 0}}, RS_LineData{{0, 0}, {0, 5}},
         RS_LineData{{0, 5}, {2.5, -3}}}};
    const LC_OffsetSourceGeometry sourceGeometry{data};
    auto source = sourceGeometry.makeEntity();
    REQUIRE(source);
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(*source, 1.0);
    options.nodeIntersections = true;
    const LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
        *source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(geometry.intersections.empty());
    const auto occurrenceOnCornerArc = [&](const std::size_t branch, const RS_Vector& point) {
        if (branch >= geometry.branches.size()) return false;
        for (const LC_OffsetCubicPiece& piece : geometry.branches[branch].cubicPieces) {
            const LC_OffsetBranchProvenance& provenance = piece.provenance;
            if (!provenance.arcCentre.valid) continue;
            const double radius = std::abs(provenance.signedDistance);
            const double dx = point.x - provenance.arcCentre.x;
            const double dy = point.y - provenance.arcCentre.y;
            if (!(radius > 0.0) || std::abs(std::hypot(dx, dy) - radius) > options.tolerance.nodeMerge) continue;
            const double middle = 0.5 * (provenance.sourceT0 + provenance.sourceT1);
            const double angle = std::atan2(dy, dx);
            const double unwrapped = angle + 2.0 * M_PI * std::round((middle - angle) / (2.0 * M_PI));
            if (unwrapped >= std::min(provenance.sourceT0, provenance.sourceT1) - 1e-8 &&
                unwrapped <= std::max(provenance.sourceT0, provenance.sourceT1) + 1e-8) return true;
        }
        return false;
    };
    auto arcNode = geometry.intersections.end();
    bool arcIsFirstOccurrence = false;
    for (auto it = geometry.intersections.begin(); it != geometry.intersections.end(); ++it) {
        if (occurrenceOnCornerArc(it->branchA, it->point)) {
            arcNode = it;
            arcIsFirstOccurrence = true;
            break;
        }
        if (occurrenceOnCornerArc(it->branchB, it->point)) {
            arcNode = it;
            break;
        }
    }
    REQUIRE(arcNode != geometry.intersections.end());
    const auto valid = LC_CurveOffset::materializeBranches(
        *source, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(valid.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(valid.entities.empty());

    auto invalidArcOccurrence = geometry;
    const std::size_t arcNodeIndex = static_cast<std::size_t>(std::distance(geometry.intersections.begin(), arcNode));
    double& sourceParameter = arcIsFirstOccurrence ? invalidArcOccurrence.intersections[arcNodeIndex].parameterA
                                                   : invalidArcOccurrence.intersections[arcNodeIndex].parameterB;
    sourceParameter = 123456.0;
    const auto refused = LC_CurveOffset::materializeBranches(
        *source, invalidArcOccurrence, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(refused.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(refused.entities.empty());

    options.mode = LC_CurveOffsetMode::Trimmed;
    const auto trimmed = LC_CurveOffset::materializeBranches(
        *source, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(trimmed.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(trimmed.entities.empty());

    auto invalidTrimmedArc = geometry;
    const std::size_t arcBranch = arcIsFirstOccurrence ? arcNode->branchA : arcNode->branchB;
    const double arcParameter = arcIsFirstOccurrence ? arcNode->parameterA : arcNode->parameterB;
    bool changedCornerIdentity = false;
    for (LC_OffsetCubicPiece& piece : invalidTrimmedArc.branches[arcBranch].cubicPieces) {
        if (piece.provenance.arcCentre.valid && piece.provenance.sourceCornerParameter == arcParameter) {
            piece.provenance.sourceCornerParameter += 0.125;
            changedCornerIdentity = true;
        }
    }
    REQUIRE(changedCornerIdentity);
    const auto refusedTrimmedArc = LC_CurveOffset::materializeBranches(
        *source, invalidTrimmedArc, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(refusedTrimmedArc.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(refusedTrimmedArc.entities.empty());
}

TEST_CASE("Trimmed materialized nodes reject inconsistent source occurrences",
          "[curve-offset][topology][materialized][trimmed]") {
    const RS_Spline parabola = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1});
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    options.nodeIntersections = true;
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0);
    const auto geometry = LC_CurveOffset::buildDirectBranches(
        parabola, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(geometry.branches.empty());
    REQUIRE_FALSE(geometry.intersections.empty());
    // Exercise provenance through a real Trimmed-mode noding and trim pass.
    options.mode = LC_CurveOffsetMode::Trimmed;
    const auto valid = LC_CurveOffset::materializeBranches(
        parabola, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(valid.status == LC_CurveOffsetStatus::Ok);
    REQUIRE_FALSE(valid.entities.empty());

    for (bool first : {false, true}) {
        auto forged = geometry;
        auto& node = forged.intersections.front();
        (first ? node.parameterA : node.parameterB) = 0.0;
        const auto invalid = LC_CurveOffset::materializeBranches(
            parabola, forged, options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(first);
        CHECK(invalid.status == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(invalid.entities.empty());
        REQUIRE(invalid.sampleUnits > geometry.exactSamples);
        auto exhausted = options;
        exhausted.maxSamples = invalid.sampleUnits - 1;
        const auto limited = LC_CurveOffset::materializeBranches(
            parabola, forged, exhausted, LC_CurveOffset::makeDirectSourceBudget());
        CHECK(limited.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(limited.entities.empty());
        CHECK(limited.sampleUnits <= exhausted.maxSamples);
        forged.intersections.push_back(geometry.intersections.front());
        const auto recovered = LC_CurveOffset::materializeBranches(
            parabola, forged, options, LC_CurveOffset::makeDirectSourceBudget());
        CHECK(recovered.status == LC_CurveOffsetStatus::Ok);
        CHECK_FALSE(recovered.entities.empty());
    }

    for (bool first : {false, true}) for (bool adjacent : {false, true}) {
        auto forged = geometry;
        auto& node = forged.intersections.front();
        double& changed = first ? node.parameterA : node.parameterB;
        const double other = first ? node.parameterB : node.parameterA;
        changed = adjacent ? std::nextafter(other, std::numeric_limits<double>::infinity()) : other + 1e-6;
        const auto invalid = LC_CurveOffset::materializeBranches(
            parabola, forged, options, LC_CurveOffset::makeDirectSourceBudget());
        CAPTURE(first, adjacent);
        CHECK(invalid.status == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(invalid.entities.empty());
        auto exhausted = options;
        REQUIRE(invalid.sampleUnits > geometry.exactSamples);
        exhausted.maxSamples = invalid.sampleUnits - 1;
        const auto limited = LC_CurveOffset::materializeBranches(
            parabola, forged, exhausted, LC_CurveOffset::makeDirectSourceBudget());
        CHECK(limited.status == LC_CurveOffsetStatus::LimitExceeded);
        CHECK(limited.entities.empty());
        CHECK(limited.sampleUnits <= exhausted.maxSamples);
        forged.intersections.push_back(geometry.intersections.front());
        const auto recovered = LC_CurveOffset::materializeBranches(
            parabola, forged, options, LC_CurveOffset::makeDirectSourceBudget());
        CHECK(recovered.status == LC_CurveOffsetStatus::Ok);
        CHECK_FALSE(recovered.entities.empty());
    }

    const double compressedDomain = 1e-6;
    const RS_Spline compressed = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}},
        {0, 0, 0, compressedDomain, compressedDomain, compressedDomain});
    auto compressedOptions = LC_CurveOffset::makeDirectOptions(compressed, 1.0);
    compressedOptions.nodeIntersections = true;
    const auto compressedGeometry = LC_CurveOffset::buildDirectBranches(
        compressed, request, compressedOptions, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(compressedGeometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(compressedGeometry.intersections.size() == 1);
    CHECK(std::abs(compressedGeometry.intersections.front().parameterA -
                   compressedGeometry.intersections.front().parameterB) < compressedDomain);
    LC_CurveJet compressedA;
    LC_CurveJet compressedB;
    REQUIRE(compressed.tryEvaluateJet(compressedGeometry.intersections.front().parameterA,
                                      LC_CurveEvaluationSide::Interior, compressedA));
    REQUIRE(compressed.tryEvaluateJet(compressedGeometry.intersections.front().parameterB,
                                      LC_CurveEvaluationSide::Interior, compressedB));
    CHECK(compressedA.point.distanceTo(compressedB.point) > 1.0);
    compressedOptions.mode = LC_CurveOffsetMode::Trimmed;
    const auto compressedValid = LC_CurveOffset::materializeBranches(
        compressed, compressedGeometry, compressedOptions, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(compressedValid.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(compressedValid.entities.empty());

    auto wrongBranch = geometry;
    for (LC_OffsetBranch& branch : wrongBranch.branches) {
        for (LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            piece.provenance.nodingBranch = std::numeric_limits<std::size_t>::max();
        }
    }
    const auto wrongBranchResult = LC_CurveOffset::materializeBranches(
        parabola, wrongBranch, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(wrongBranchResult.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(wrongBranchResult.entities.empty());

    auto unavailable = geometry;
    for (auto& node : unavailable.intersections) {
        node.parameterA = std::numeric_limits<double>::quiet_NaN();
        node.parameterB = std::numeric_limits<double>::quiet_NaN();
    }
    const auto refused = LC_CurveOffset::materializeBranches(
        parabola, unavailable, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(refused.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(refused.entities.empty());
}

TEST_CASE("The sample limit counts every branch of a cusped offset", "[curve-offset][direct][cusp]") {
    const RS_Spline parabola = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1});
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    const LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(geometry.branches.size() == 3);
    // the least sample limit that materializes a geometry
    auto least = [&](const LC_CurveOffsetGeometryResult& g) {
        std::size_t lo = g.exactSamples;
        std::size_t hi = options.maxSamples;
        while (lo < hi) {
            LC_CurveOffsetOptions limited = options;
            limited.maxSamples = lo + (hi - lo) / 2;
            const bool ok = LC_CurveOffset::materializeBranches(parabola, g, limited,
                                                                LC_CurveOffset::makeDirectSourceBudget())
                                .status == LC_CurveOffsetStatus::Ok;
            (ok ? hi : lo) = ok ? limited.maxSamples : limited.maxSamples + 1;
        }
        return lo;
    };
    std::size_t perBranch = 0;
    for (const LC_OffsetBranch& branch : geometry.branches) {
        LC_CurveOffsetGeometryResult one = geometry;
        one.branches = {branch};
        perBranch += least(one) - geometry.exactSamples;
    }
    CHECK(least(geometry) == geometry.exactSamples + perBranch);
}

TEST_CASE("A direction point on the curve has no side", "[curve-offset][direct][side]") {
    const RS_Spline s = sCurve();
    LC_CurveJet onCurve;
    REQUIRE(s.tryEvaluateJet(0.3, LC_CurveEvaluationSide::Interior, onCurve));
    CHECK(offsetTowards(s, onCurve.point, 1.0).status == LC_CurveOffsetStatus::AmbiguousSide);
    // on the tangent line beyond an open end
    const LC_SplinePoints line = fromControlPoints({{0.0, 0.0}, {10.0, 0.0}});
    CHECK(offsetTowards(line, RS_Vector{15.0, 0.0}, 1.0).status == LC_CurveOffsetStatus::AmbiguousSide);
    // just off it, the side is defined
    CHECK(offsetTowards(line, RS_Vector{15.0, 0.5}, 1.0).status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Reversing the source swaps the side a point selects, not the offset", "[curve-offset][direct][side]") {
    RS_Spline forward = sCurve();
    RS_Spline reversed = sCurve();
    reversed.revertDirection();
    const RS_Vector point{6.0, 4.0};
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(forward, 1.0);
    const LC_OffsetSideResolution a = LC_CurveOffset::resolveSide(forward, point, options);
    const LC_OffsetSideResolution b = LC_CurveOffset::resolveSide(reversed, point, options);
    REQUIRE(a.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
    CHECK(a.side != b.side);

    const LC_CurveOffsetGeometryResult fa = offsetTowards(forward, point, 1.0);
    const LC_CurveOffsetGeometryResult fb = offsetTowards(reversed, point, 1.0);
    REQUIRE(fa.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(fb.status == LC_CurveOffsetStatus::Ok);
    const auto& pa = fa.branches.front().cubicPieces;
    const auto& pb = fb.branches.front().cubicPieces;
    CHECK(pa.front().bezier[0].distanceTo(pb.back().bezier[3]) < 1e-9);
    CHECK(pa.back().bezier[3].distanceTo(pb.front().bezier[0]) < 1e-9);

    // the side of a multi-copy offset is resolved once, for every distance
    const LC_OffsetSideResolution far = LC_CurveOffset::resolveSide(
        forward, point, LC_CurveOffset::makeDirectOptions(forward, 3.0));
    CHECK(far.side == a.side);
}

TEST_CASE("Closed sources offset to a closed chain; a flag without a seam is refused",
          "[curve-offset][direct][closed]") {
    const LC_SplinePoints ring = fromControlPoints({{0, 0}, {10, 0}, {12, 8}, {2, 9}}, true);
    const LC_CurveOffsetGeometryResult outward = offsetTowards(ring, RS_Vector{30.0, 30.0}, 1.0);
    REQUIRE(outward.status == LC_CurveOffsetStatus::Ok);
    const LC_OffsetBranch& branch = outward.branches.front();
    CHECK(branch.closed);
    CHECK(branch.cubicPieces.back().bezier[3] == branch.cubicPieces.front().bezier[0]);
    CHECK(maxDeviation(outward, evaluator(ring)) <=
          LC_CurveOffset::makeDirectOptions(ring, 1.0).tolerance.requestedGeometry);

    RS_Spline periodic(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50},
                               RS_Vector{-15, 25}}) {
        periodic.addControlPoint(p);
    }
    periodic.setClosed(true);
    const LC_CurveOffsetGeometryResult inward = offsetTowards(periodic, RS_Vector{22.0, 18.0}, 2.0);
    REQUIRE(inward.status == LC_CurveOffsetStatus::Ok);
    CHECK(inward.branches.front().closed);

    RS_SplineData wrapped(3, true);
    wrapped.type = RS_SplineData::SplineType::WrappedClosed;
    wrapped.controlPoints = {{0, 0}, {15, 25}, {40, 35}, {70, 20}, {80, 0}, {0, 0}, {15, 25}, {40, 35}};
    wrapped.weights.assign(wrapped.controlPoints.size(), 1.0);
    wrapped.knotslist = {0.0, 12.0, 35.0, 60.0, 100.0, 140.0, 180.0, 220.0, 260.0, 290.0, 320.0, 350.0};
    const RS_Spline gap(nullptr, wrapped);
    CHECK(offsetToSide(gap, LC_CurveOffsetSide::Left, 1.0).status == LC_CurveOffsetStatus::InvalidSource);
}

TEST_CASE("Offsets stay accurate far from the origin", "[curve-offset][direct]") {
    const RS_Spline near = sCurve();
    const RS_Spline far = sCurve(RS_Vector{1.0e6, -2.0e6});
    const LC_CurveOffsetGeometryResult a = offsetToSide(near, LC_CurveOffsetSide::Right, 0.5);
    const LC_CurveOffsetGeometryResult b = offsetToSide(far, LC_CurveOffsetSide::Right, 0.5);
    REQUIRE(a.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
    CHECK(maxDeviation(b, evaluator(far)) <= LC_CurveOffset::makeDirectOptions(far, 0.5).tolerance.requestedGeometry);
}

TEST_CASE("Unsupported and non-planar sources are refused", "[curve-offset][direct]") {
    RS_Spline raised = sCurve();
    raised.getData().controlPoints[1].z = 1.0;
    CHECK(offsetToSide(raised, LC_CurveOffsetSide::Left, 1.0).status == LC_CurveOffsetStatus::UnsupportedNonPlanar);
    CHECK_FALSE(LC_CurveOffset::isSupportedSource(RS_Line(nullptr, RS_LineData{{0, 0}, {1, 0}})));
    CHECK(LC_CurveOffset::isSupportedSource(sCurve()));
    CHECK(LC_CurveOffset::isSupportedSource(fromControlPoints({{0, 0}, {1, 1}, {2, 0}})));
}

TEST_CASE("Caps end the offset with no branch", "[curve-offset][direct][limits]") {
    const RS_Spline s = sCurve();
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(s, 0.5);
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5);
    const LC_CurveOffsetGeometryResult full =
        LC_CurveOffset::buildDirectBranches(s, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(full.status == LC_CurveOffsetStatus::Ok);
    const size_t pieces = full.branches.front().cubicPieces.size();
    REQUIRE(pieces > 1);

    LC_OffsetSourceBudget tight = LC_CurveOffset::makeDirectSourceBudget();
    tight.maxCubicPieces = pieces - 1;
    const LC_CurveOffsetGeometryResult capped = LC_CurveOffset::buildDirectBranches(s, request, options, tight);
    CHECK(capped.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(capped.branches.empty());
    tight.maxCubicPieces = pieces;
    CHECK(LC_CurveOffset::buildDirectBranches(s, request, options, tight).status == LC_CurveOffsetStatus::Ok);

    LC_CurveOffsetOptions fewSamples = options;
    fewSamples.maxSamples = 10;
    CHECK(LC_CurveOffset::buildDirectBranches(s, request, fewSamples, LC_CurveOffset::makeDirectSourceBudget())
              .status == LC_CurveOffsetStatus::LimitExceeded);

    LC_CurveOffsetOptions shallow = options;
    shallow.maxSubdivisionDepth = 1;
    const LC_CurveOffsetGeometryResult unmet =
        LC_CurveOffset::buildDirectBranches(s, request, shallow, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(unmet.status != LC_CurveOffsetStatus::Ok);
    CHECK(unmet.branches.empty());
}

TEST_CASE("Piece counts at the default tolerance", "[curve-offset][direct][calibration]") {
    // Recorded for the D1 tolerance choice: one output entity per piece.
    const RS_Spline s = sCurve();
    const RS_Spline arc = quarterCircle(RS_Vector{0, 0}, 50.0);
    const LC_SplinePoints parabola = fromControlPoints({{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}});
    for (const double relative : {1e-4, 1e-5, 1e-6}) {
        auto count = [relative](const RS_Entity& source, const double d) {
            const LC_CurveOffsetOptions probe = LC_CurveOffset::makeDirectOptions(source, d);
            const double feature = probe.tolerance.requestedGeometry / LC_CurveOffset::kDefaultRelativeOffsetTolerance;
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, d, relative * feature);
            const LC_CurveOffsetGeometryResult r = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, d), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(r.status == LC_CurveOffsetStatus::Ok);
            return r.branches.front().cubicPieces.size();
        };
        const size_t sPieces = count(s, 0.75);
        const size_t arcPieces = count(arc, 5.0);
        const size_t parabolaPieces = count(parabola, 1.0);
        WARN("relative tolerance " << relative << ": S-curve " << sPieces << ", quarter circle " << arcPieces
                                   << ", parabola " << parabolaPieces << " pieces");
        CHECK(sPieces < 200);
    }
}

TEST_CASE("A branch materializes as one cubic spline whose spans are its validated pieces",
          "[curve-offset][direct][materialize]") {
    const RS_Spline s = sCurve();
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(s, 0.75);
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.75);
    const LC_CurveOffsetGeometryResult geometry =
        LC_CurveOffset::buildDirectBranches(s, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(geometry.branches.size() == 1);
    const std::vector<LC_OffsetCubicPiece> before = geometry.branches.front().cubicPieces;
    REQUIRE(before.size() > 1);

    const LC_CurveOffsetMaterializationResult result =
        LC_CurveOffset::materializeBranches(s, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(result.validationLevel == LC_OffsetValidationLevel::SampledBidirectional);
    CHECK(result.maxObservedError <= options.tolerance.requestedGeometry);
    REQUIRE(result.entities.size() == 1);
    CHECK(result.usage.outputEntities == 1);
    CHECK(result.usage.cubicPieces >= before.size());

    const auto* spline = dynamic_cast<const RS_Spline*>(result.entities.front().get());
    REQUIRE(spline != nullptr);
    CHECK(spline->validate());
    CHECK(spline->getDegree() == 3);
    CHECK_FALSE(spline->isClosed());
    CHECK(spline->getParent() == nullptr);
    CHECK_FALSE(spline->isSelected());
    CHECK(result.usage.deepEntities == spline->count());
    // integer knots, of multiplicity 3 inside: each span is one piece's Bezier net
    const RS_SplineData& data = spline->getData();
    const size_t spans = result.usage.cubicPieces;
    REQUIRE(data.controlPoints.size() == 3 * spans + 1);
    REQUIRE(data.knotslist.size() == data.controlPoints.size() + 4);
    for (size_t k = 0; k < data.knotslist.size(); ++k) {
        const double expected = (k < 4) ? 0.0 : std::min(static_cast<double>((k - 1) / 3), static_cast<double>(spans));
        CHECK(data.knotslist[k] == expected);
    }
    // it follows the exact offset like the pieces did
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(spline->getParameterDomain(t0, t1));
    CHECK(t0 == 0.0);
    CHECK(t1 == static_cast<double>(spans));
    CHECK(spline->getStartpoint() == before.front().bezier[0]);
    CHECK(spline->getEndpoint() == before.back().bezier[3]);

    // materializing reads the branch; it never changes it
    const auto& after = geometry.branches.front().cubicPieces;
    REQUIRE(after.size() == before.size());
    for (size_t i = 0; i < before.size(); ++i) {
        CHECK(after[i].bezier == before[i].bezier);
    }
}

TEST_CASE("A straight source materializes as one exact line", "[curve-offset][direct][materialize]") {
    const LC_SplinePoints line = fromControlPoints({{0.0, 0.0}, {10.0, 0.0}});
    const LC_CurveOffsetMaterializationResult result = materialize(line, LC_CurveOffsetSide::Right, 2.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    const auto* offset = dynamic_cast<const RS_Line*>(result.entities.front().get());
    REQUIRE(offset != nullptr);
    CHECK(offset->getStartpoint() == RS_Vector(0.0, -2.0));
    CHECK(offset->getEndpoint() == RS_Vector(10.0, -2.0));
    CHECK(result.maxObservedError <= 1e-12);
}

TEST_CASE("Output copies only the source's layer and pen", "[curve-offset][direct][materialize]") {
    RS_Spline s = sCurve();
    const RS_Pen pen{RS_Color{200, 10, 30}, RS2::Width04, RS2::DashLine};
    s.setPen(pen);
    s.setSelectionFlag(true);
    s.setHighlighted(true);
    const LC_CurveOffsetMaterializationResult result = materialize(s, LC_CurveOffsetSide::Right, 0.5);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    for (const std::unique_ptr<RS_Entity>& entity : result.entities) {
        CHECK(entity->getPen(false) == pen);
        CHECK_FALSE(entity->isSelected());
        CHECK_FALSE(entity->isHighlighted());
        CHECK(entity->getParent() == nullptr);
    }
}

TEST_CASE("Limits and failures return no entity", "[curve-offset][direct][materialize][limits]") {
    const RS_Spline s = sCurve();
    const LC_CurveOffsetMaterializationResult full = materialize(s, LC_CurveOffsetSide::Left, 0.75);
    REQUIRE(full.status == LC_CurveOffsetStatus::Ok);
    const std::size_t pieces = full.usage.cubicPieces;
    REQUIRE(pieces > 1);

    LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget();
    budget.maxCubicPieces = pieces - 1;
    const LC_CurveOffsetMaterializationResult tooMany = materialize(s, LC_CurveOffsetSide::Left, 0.75, budget);
    CHECK(tooMany.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(tooMany.entities.empty());

    budget = LC_CurveOffset::makeDirectSourceBudget();
    budget.maxDeepEntities = full.usage.deepEntities - 1;
    const LC_CurveOffsetMaterializationResult tooDeep = materialize(s, LC_CurveOffsetSide::Left, 0.75, budget);
    CHECK(tooDeep.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(tooDeep.entities.empty());

    budget.maxDeepEntities = full.usage.deepEntities;
    CHECK(materialize(s, LC_CurveOffsetSide::Left, 0.75, budget).status == LC_CurveOffsetStatus::Ok);

    // a failed geometry never reaches an entity
    const RS_Spline arc = quarterCircle();
    const LC_CurveOffsetMaterializationResult singular = materialize(arc, LC_CurveOffsetSide::Left, 1.0);
    CHECK(singular.status != LC_CurveOffsetStatus::Ok);
    CHECK(singular.entities.empty());

    // a failed geometry result handed to the materializer is refused as it is
    LC_CurveOffsetGeometryResult failed;
    failed.status = LC_CurveOffsetStatus::SingularOffset;
    CHECK(LC_CurveOffset::materializeBranches(s, failed, LC_CurveOffset::makeDirectOptions(s, 1.0),
                                              LC_CurveOffset::makeDirectSourceBudget())
              .status == LC_CurveOffsetStatus::SingularOffset);
}

TEST_CASE("A closed source materializes as one open spline whose ends meet in a smooth stretch",
          "[curve-offset][direct][materialize][closed]") {
    // LibreCAD's closed spline is a wrapped one, which a chain of cubic pieces is
    // not: the chain is an open spline whose ends coincide, starting in the
    // middle of a piece so that the seam is no corner.
    const LC_SplinePoints ring = fromControlPoints({{0, 0}, {10, 0}, {12, 8}, {2, 9}}, true);
    const LC_CurveOffsetMaterializationResult result = materialize(ring, LC_CurveOffsetSide::Right, 1.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    const auto& spline = dynamic_cast<const RS_Spline&>(*result.entities.front());
    CHECK_FALSE(spline.isClosed());
    CHECK(spline.getEndpoint() == spline.getStartpoint());
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(spline.getParameterDomain(t0, t1));
    LC_CurveJet start;
    LC_CurveJet end;
    REQUIRE(spline.tryEvaluateJet(t0, LC_CurveEvaluationSide::Right, start));
    REQUIRE(spline.tryEvaluateJet(t1, LC_CurveEvaluationSide::Left, end));
    CHECK(std::abs(RS_Vector::crossP(start.first, end.first).z) <=
          1e-9 * start.first.magnitude() * end.first.magnitude());
}

TEST_CASE("Offsets of 20-control-point cubics, timed", "[.benchmark]") {
    // The interactive target: below 50 ms for one regular, open cubic with 20
    // control points at the default tolerance, Direct and Trimmed (what the
    // tools use, on every preview mouse move), measured without sanitizers.
    struct Shape {
        const char* name;
        std::vector<RS_Vector> points;
        double distance;
    };
    std::vector<Shape> shapes{{"wave", {}, 1.0}, {"spiral", {}, 2.0}, {"cubic", {}, 5.0}};
    for (int i = 0; i < 20; ++i) {
        shapes[0].points.emplace_back(10.0 * i, 15.0 * std::sin(0.7 * i));
        const double angle = 0.35 * i;
        shapes[1].points.emplace_back((40.0 + 4.0 * i) * std::cos(angle), (40.0 + 4.0 * i) * std::sin(angle));
        shapes[2].points.emplace_back(10.0 * i, 0.02 * (i - 10.0) * (i - 10.0) * (i - 10.0));
    }
    for (const Shape& shape : shapes) {
        RS_SplineData d(3, false);
        d.controlPoints = shape.points;
        d.knotslist = {0, 0, 0, 0};
        for (int k = 1; k <= 16; ++k) {
            d.knotslist.push_back(k);
        }
        d.knotslist.insert(d.knotslist.end(), 4, 17.0);
        d.weights.assign(20, 1.0);
        const RS_Spline source(nullptr, d);
        for (const LC_CurveOffsetMode mode : {LC_CurveOffsetMode::Direct, LC_CurveOffsetMode::Trimmed}) {
            std::vector<double> ms;
            size_t pieces = 0;
            for (int run = 0; run < 41; ++run) {
                LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(source, shape.distance);
                options.mode = mode;
                const auto start = std::chrono::steady_clock::now();
                const LC_CurveOffsetMaterializationResult r = LC_CurveOffset::createEntities(
                    source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, shape.distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                REQUIRE(r.status == LC_CurveOffsetStatus::Ok);
                pieces = r.usage.cubicPieces;
            }
            std::sort(ms.begin(), ms.end());
            const double median = ms[ms.size() / 2];
            const double p95 = ms[ms.size() * 95 / 100];
            WARN(shape.name << (mode == LC_CurveOffsetMode::Direct ? " direct: " : " trimmed: ") << pieces
                            << " pieces, median " << median << " ms, p95 " << p95 << " ms");
            CHECK(median < 50.0);
        }
    }
}

TEST_CASE("Inside its radius of curvature the offset is one branch; past it, it splits at the cusps",
          "[curve-offset][cusp]") {
    const RS_Spline parabola = unitParabola();
    // inside the vertex radius: regular
    CHECK(offsetToSide(parabola, LC_CurveOffsetSide::Left, 0.4).branches.size() == 1);

    for (const double d : {0.501, 0.51, 0.75, 1.0, 1.5}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, LC_CurveOffsetSide::Left, d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        // before the first cusp, the swallowtail between them, after the second
        REQUIRE(result.branches.size() == 3);
        CHECK_FALSE(result.branches[0].reversed);
        CHECK(result.branches[1].reversed);
        CHECK_FALSE(result.branches[2].reversed);
        CHECK(result.branches[0].startEnd == LC_OffsetBranchEnd::Free);
        CHECK(result.branches[0].endEnd == LC_OffsetBranchEnd::Cusp);
        CHECK(result.branches[2].endEnd == LC_OffsetBranchEnd::Free);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, d);
        CHECK(maxDeviation(result, evaluator(parabola)) <= options.tolerance.requestedGeometry);
        const std::array<double, 2> cusps = parabolaCusps(d);
        for (size_t k = 0; k < 2; ++k) {
            const LC_OffsetCubicPiece& end = result.branches[k].cubicPieces.back();
            CHECK(end.provenance.sourceT1 == Approx(cusps[k]).margin(1e-9));
            // the cusp: the exact offset there, where its derivative vanishes
            LC_CurveJet c;
            REQUIRE(parabola.tryEvaluateJet(cusps[k], LC_CurveEvaluationSide::Interior, c));
            const RS_Vector exact = c.point + RS_Vector{-c.first.y, c.first.x} / c.first.magnitude() * d;
            CHECK(end.bezier[3].distanceTo(exact) <= options.tolerance.requestedGeometry);
            CHECK(result.branches[k + 1].cubicPieces.front().bezier[0] == end.bezier[3]);
        }
        for (const LC_OffsetBranch& branch : result.branches) {
            CHECK_FALSE(branch.closed);
        }
    }
}

TEST_CASE("A swallowtail within twice the merge tolerance is collapsed before anything else", "[curve-offset][cusp]") {
    // A hair past the vertex radius the cusps are resolved but the swallowtail
    // between them spans less than twice the merge tolerance: the branches
    // either side meet at its middle as one branch.
    const RS_Spline parabola = unitParabola();
    for (const double d : {0.5 + 1e-6, 0.5 + 1e-7}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, LC_CurveOffsetSide::Left, d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        CHECK_FALSE(result.branches.front().reversed);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, d);
        CHECK(maxDeviation(result, evaluator(parabola), 2.0 * options.tolerance.nodeMerge) <=
              options.tolerance.requestedGeometry);
    }
}

TEST_CASE("At a radius of curvature the offset stalls and runs on, one branch", "[curve-offset][cusp][stall]") {
    const RS_Spline parabola = unitParabola();
    // At the vertex radius 1 - d kappa touches zero without changing sign: the
    // offset slows to a stop at the centre of curvature (0, 0.5) and runs on in
    // the same direction. A hair past it the two cusps lie closer than the
    // merge tolerance, which leaves the same shape.
    for (const double d : {0.5, 0.5 + 1e-13}) {
        INFO("distance " << d);
        const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, LC_CurveOffsetSide::Left, d);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.branches.size() == 1);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, d);
        CHECK(maxDeviation(result, evaluator(parabola), options.tolerance.nodeMerge) <=
              options.tolerance.requestedGeometry);
        // the stall is a shared end of two pieces, at the centre of curvature
        const auto& pieces = result.branches.front().cubicPieces;
        const bool atCentre = std::any_of(pieces.begin(), pieces.end(), [&](const LC_OffsetCubicPiece& piece) {
            return piece.bezier[3].distanceTo(RS_Vector{0.0, 0.5}) <= options.tolerance.requestedGeometry;
        });
        CHECK(atCentre);
        // and the same way every time
        CHECK(offsetToSide(parabola, LC_CurveOffsetSide::Left, d).branches.front().cubicPieces.size() ==
              pieces.size());
    }
    // a whole span of zeros: the arc's offset shrinks to its centre
    const LC_CurveOffsetGeometryResult point = offsetToSide(quarterCircle(), LC_CurveOffsetSide::Left, 1.0);
    CHECK(point.status != LC_CurveOffsetStatus::Ok);
    CHECK(point.branches.empty());
}

TEST_CASE("A stall is found whatever the curve's orientation", "[curve-offset][cusp][stall]") {
    // Rotated, the interval bounds of 1 - d kappa no longer cancel, and the
    // unproved run around the vertex is hundreds of boxes long.
    for (const double angle : {0.0, M_PI / 6.0, M_PI / 4.0, 1.0}) {
        RS_Spline parabola = unitParabola();
        parabola.rotate(RS_Vector{0.3, -0.2}, angle);
        for (const double d : {0.5, 0.5 * (1.0 + 1e-9), 0.5 * (1.0 - 1e-9), 0.5 * (1.0 + 1e-6)}) {
            INFO("angle " << angle << " distance " << std::setprecision(17) << d);
            const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, LC_CurveOffsetSide::Left, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, d);
            CHECK(maxDeviation(result, evaluator(parabola), options.tolerance.nodeMerge) <=
                  options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Near the radius of curvature the offset fits far from the origin too", "[curve-offset][cusp][stall]") {
    // Where the offset all but stops its exact tangent is mostly cancellation;
    // the fit weighs a tangent error by how far the offset moves.
    for (const RS_Vector& shift : {RS_Vector{1.0e4, -2.0e4}, RS_Vector{1.0e6, -2.0e6}}) {
        RS_Spline parabola = unitParabola();
        parabola.move(shift);
        for (const double d : {0.49999, 0.499999, 0.5, 0.5 * (1.0 + 1e-6)}) {
            INFO("shift " << shift.x << " distance " << std::setprecision(17) << d);
            const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, LC_CurveOffsetSide::Left, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, d);
            CHECK(maxDeviation(result, evaluator(parabola), 2.0 * options.tolerance.nodeMerge) <=
                  options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("A stall across a closed curve's seam closes the branch", "[curve-offset][cusp][stall][closed]") {
    // A uniform closed cubic, symmetric about the x axis, whose seam lies at its
    // sharpest point on the positive x axis: the curvature is largest there.
    RS_Spline lemon(nullptr, RS_SplineData(3, false));
    // (the seam lies at the second control point's influence centre)
    for (const RS_Vector& p : {RS_Vector{2, -1}, RS_Vector{4, 0}, RS_Vector{2, 1}, RS_Vector{-2, 1}, RS_Vector{-4, 0},
                               RS_Vector{-2, -1}}) {
        lemon.addControlPoint(p);
    }
    lemon.setClosed(true);
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(lemon.getParameterDomain(t0, t1));
    LC_CurveJet seam;
    REQUIRE(lemon.tryEvaluateJet(t0, LC_CurveEvaluationSide::Right, seam));
    REQUIRE(std::abs(seam.point.y) < 1e-12);
    const double kappa = RS_Vector::crossP(seam.first, seam.second).z / std::pow(seam.first.magnitude(), 3.0);
    REQUIRE(std::abs(kappa) > 0.0);
    const double rho = 1.0 / std::abs(kappa);
    // the centre of curvature at the seam lies to the side the curve turns
    const LC_CurveOffsetSide inward = kappa > 0.0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right;
    const LC_CurveOffsetGeometryResult result = offsetToSide(lemon, inward, rho);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() == 1);
    CHECK(result.branches.front().closed);
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(lemon, rho);
    CHECK(maxDeviation(result, evaluator(lemon), options.tolerance.nodeMerge) <= options.tolerance.requestedGeometry);
}

TEST_CASE("Cusp branches materialize as entities meeting at the cusps", "[curve-offset][cusp][materialize]") {
    const RS_Spline parabola = unitParabola();
    const LC_CurveOffsetMaterializationResult result = materialize(parabola, LC_CurveOffsetSide::Left, 1.0);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() >= 3);
    for (size_t i = 1; i < result.entities.size(); ++i) {
        CHECK(result.entities[i]->getStartpoint() == result.entities[i - 1]->getEndpoint());
    }
    // the swallowtail between the cusps runs against the source: its entities
    // go right to left while the source goes left to right
    size_t reversed = 0;
    for (const std::unique_ptr<RS_Entity>& entity : result.entities) {
        reversed += entity->getEndpoint().x < entity->getStartpoint().x ? 1 : 0;
    }
    CHECK(reversed > 0);
    CHECK(reversed < result.entities.size());

    // more branches than allowed
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    options.maxOutputBranches = 2;
    const LC_CurveOffsetGeometryResult capped = LC_CurveOffset::buildDirectBranches(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(capped.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(capped.branches.empty());
}

TEST_CASE("A closed source's cusped offset is a cycle of open branches", "[curve-offset][cusp]") {
    RS_Spline ring(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50},
                               RS_Vector{-15, 25}}) {
        ring.addControlPoint(p);
    }
    ring.setClosed(true);
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(ring.getParameterDomain(t0, t1));
    // its tightest bend, from samples
    double tightest = RS_MAXDOUBLE;
    for (int i = 0; i < 2000; ++i) {
        LC_CurveJet j;
        REQUIRE(ring.tryEvaluateJet(t0 + (t1 - t0) * i / 2000.0, LC_CurveEvaluationSide::Interior, j));
        const double s = j.first.magnitude();
        tightest = std::min(tightest, s * s * s / std::abs(j.first.x * j.second.y - j.first.y * j.second.x));
    }
    // inwards (the ring turns left), well past the tightest bend
    const double d = 1.5 * tightest;
    const LC_CurveOffsetGeometryResult result = offsetToSide(ring, LC_CurveOffsetSide::Left, d);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.branches.size() >= 2);
    CHECK(result.branches.size() % 2 == 0); // 1 - d kappa changes sign an even number of times around
    for (size_t i = 0; i < result.branches.size(); ++i) {
        const LC_OffsetBranch& branch = result.branches[i];
        const LC_OffsetBranch& next = result.branches[(i + 1) % result.branches.size()];
        CHECK_FALSE(branch.closed);
        CHECK(next.cubicPieces.front().bezier[0] == branch.cubicPieces.back().bezier[3]);
    }
    // every piece against the exact offset
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(ring, d);
    for (const LC_OffsetBranch& branch : result.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            const auto& p = piece.provenance;
            for (int k = 1; k < 16; ++k) {
                const double s = k / 16.0;
                LC_CurveJet c;
                REQUIRE(ring.tryEvaluateJet(p.sourceT0 + s * (p.sourceT1 - p.sourceT0),
                                            LC_CurveEvaluationSide::Interior, c));
                const RS_Vector exact = c.point + RS_Vector{-c.first.y, c.first.x} / c.first.magnitude() * d;
                CHECK(bezierAt(piece.bezier, s).distanceTo(exact) <= options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("A tiny reversed branch at an end of a closed chain collapses across the seam",
          "[curve-offset][cusp][closed]") {
    // The branches of a closed source's offset are a ring: the one after the
    // last is the first. Collapsing a tiny reversed branch took its neighbour
    // at k + 1 or k - 1 without wrapping, which at either end of the ring read
    // (and wrote) outside the vector.
    const double merge = 1.0;

    SECTION("the last branch takes the first as its neighbour") {
        std::vector<LC_OffsetBranch> branches{
            straightBranch({0, 0}, {100, 0}, false, LC_OffsetBranchEnd::Cusp, LC_OffsetBranchEnd::Kink),
            straightBranch({100, 10}, {0, 10}, false, LC_OffsetBranchEnd::Kink, LC_OffsetBranchEnd::Cusp),
            // reversed, shorter than the merge tolerance, kink before it and cusp after
            straightBranch({0, 10}, {0.1, 10}, true, LC_OffsetBranchEnd::Kink, LC_OffsetBranchEnd::Cusp)};

        LC_CurveOffset::collapseTinyReversals(branches, merge);

        REQUIRE(branches.size() == 2);
        // the first branch now starts where the collapsed one did
        CHECK(branches.front().cubicPieces.front().bezier[0] == RS_Vector{0, 10});
        CHECK(branches.front().startEnd == LC_OffsetBranchEnd::Free);
    }

    SECTION("the first branch takes the last as its neighbour") {
        std::vector<LC_OffsetBranch> branches{
            // reversed, tiny, cusp before it and kink after
            straightBranch({0.1, 10}, {0, 10}, true, LC_OffsetBranchEnd::Cusp, LC_OffsetBranchEnd::Kink),
            straightBranch({0, 0}, {100, 0}, false, LC_OffsetBranchEnd::Kink, LC_OffsetBranchEnd::Cusp),
            straightBranch({100, 10}, {0.1, 10}, false, LC_OffsetBranchEnd::Cusp, LC_OffsetBranchEnd::Cusp)};

        LC_CurveOffset::collapseTinyReversals(branches, merge);

        REQUIRE(branches.size() == 2);
        // the last branch now ends where the collapsed one did
        CHECK(branches.back().cubicPieces.back().bezier[3] == RS_Vector{0, 10});
        CHECK(branches.back().endEnd == LC_OffsetBranchEnd::Free);
    }
}

TEST_CASE("A closed source's branches are joined and collapsed around their ring",
          "[curve-offset][cusp][closed]") {
    // The branches of a closed source's offset form a ring: the last one runs
    // into the first. Two steps used to step off the ends of that ring -
    // collapsing a tiny reversed branch took the neighbour at k + 1 or k - 1
    // without wrapping, and joining the corners read the first branch again
    // after a push had moved it. Both need a closed source with a corner and a
    // distance near a bend as tight as it, so the sweep below walks distances
    // through and past the tightest bend of three closed sources. It checks
    // that nothing is read outside the ring (under a sanitizer) and that what
    // comes back is a ring.
    RS_Spline wrapped(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50},
                               RS_Vector{-15, 25}}) {
        wrapped.addControlPoint(p);
    }
    wrapped.setClosed(true);

    // a corner at the seam and another opposite it: a repeated point stands still
    const LC_SplinePoints cornered = fromControlPoints(
        {{0, 0}, {50, 0}, {50, 0}, {70, 35}, {30, 60}, {30, 60}, {-10, 30}}, true);
    const LC_SplinePoints squarish = fromControlPoints(
        {{0, 0}, {40, 0}, {40, 40}, {0, 40}}, true);

    const std::vector<const RS_Entity*> sources{&wrapped, &cornered, &squarish};
    for (const RS_Entity* source : sources) {
        double tightest = RS_MAXDOUBLE;
        double t0 = 0.0;
        double t1 = 0.0;
        const RS_Vector extent = source->getMax() - source->getMin();
        const double size = std::max(extent.x, extent.y);
        if (const auto* spline = dynamic_cast<const RS_Spline*>(source); spline != nullptr) {
            REQUIRE(spline->getParameterDomain(t0, t1));
            for (int i = 0; i < 400; ++i) {
                LC_CurveJet j;
                if (!spline->tryEvaluateJet(t0 + (t1 - t0) * i / 400.0, LC_CurveEvaluationSide::Interior, j)) {
                    continue;
                }
                const double speed = j.first.magnitude();
                const double turn = std::abs(j.first.x * j.second.y - j.first.y * j.second.x);
                if (turn > 0.0) {
                    tightest = std::min(tightest, speed * speed * speed / turn);
                }
            }
        }
        const double largest = std::isfinite(tightest) ? std::min(2.0 * tightest, size) : 0.4 * size;
        for (int step = 1; step <= 60; ++step) {
            const double distance = largest * step / 60.0;
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                INFO("distance " << distance << " side " << static_cast<int>(side));
                const LC_CurveOffsetGeometryResult result = offsetToSide(*source, side, distance);
                if (result.status != LC_CurveOffsetStatus::Ok) {
                    continue; // a distance the engine refuses is not this test's business
                }
                REQUIRE_FALSE(result.branches.empty());
                for (size_t i = 0; i < result.branches.size(); ++i) {
                    const LC_OffsetBranch& branch = result.branches[i];
                    REQUIRE_FALSE(branch.cubicPieces.empty());
                    if (branch.closed) {
                        CHECK(result.branches.size() == 1);
                        continue;
                    }
                    // every branch of a ring ends where the next one begins
                    const LC_OffsetBranch& next = result.branches[(i + 1) % result.branches.size()];
                    if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
                        CHECK(next.cubicPieces.front().bezier[0] == branch.cubicPieces.back().bezier[3]);
                    }
                }
            }
        }
    }
}

TEST_CASE("A cubic with a doubled control point offsets through it along the tangent's limit",
          "[curve-offset][direct][singular]") {
    // Two Bezier pieces meet at (3, 1), and the second one's first handle is
    // doubled onto the join: the tangent vanishes there, but tends to (1, 0)
    // from both sides, so the curve is smooth. Past the join it bends right
    // ever more sharply, and on the right the offset turns back at the join.
    const RS_Spline doubled = makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 1}, {4, 1}, {5, 0}},
                                         {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult result = offsetToSide(doubled, side, d);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(doubled, d);
            CHECK(maxDeviation(result, evaluator(doubled), options.tolerance.nodeMerge) <=
                  options.tolerance.requestedGeometry);
            // through the join's offset along the limit's normal (0, 1), with no corner
            const double offset = (side == LC_CurveOffsetSide::Left) ? d : -d;
            bool arcs = false;
            CHECK(endsNear(result, RS_Vector{3.0, 1.0 + offset}, options.tolerance.requestedGeometry, arcs));
            CHECK_FALSE(arcs);
            CHECK(result.branches.size() == (side == LC_CurveOffsetSide::Left ? 1u : 3u));
        }
    }
    CHECK(materialize(doubled, LC_CurveOffsetSide::Right, 0.25).status == LC_CurveOffsetStatus::Ok);

    // With simple knots a doubled control point only slows the curve down: its
    // tangent never vanishes.
    const RS_Spline slowed = makeSpline(3, {{0, 0}, {2, 2}, {4, 0}, {4, 0}, {6, 2}, {8, 0}},
                                        {0, 0, 0, 0, 1, 2, 3, 3, 3, 3});
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        const LC_CurveOffsetGeometryResult result = offsetToSide(slowed, side, 0.5);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, evaluator(slowed)) <=
              LC_CurveOffset::makeDirectOptions(slowed, 0.5).tolerance.requestedGeometry);
    }
}

TEST_CASE("Where a vanishing tangent tends to different directions, the source turns a corner there",
          "[curve-offset][direct][singular][kink]") {
    // The doubled handle leaves (3, 1) towards (4, 2): the curve arrives along
    // (1, 0) and leaves along (1, 1), turning left by 45 degrees. As at any
    // corner, an arc of radius d about it rounds the right side, and the two
    // sides' offsets overlap on the left.
    const RS_Spline cornered = makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {3, 1}, {4, 2}, {5, 1}},
                                          {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    const double d = 0.25;
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(cornered, d);
    const LC_CurveOffsetGeometryResult right = offsetToSide(cornered, LC_CurveOffsetSide::Right, d);
    REQUIRE(right.status == LC_CurveOffsetStatus::Ok);
    CHECK(maxDeviation(right, evaluator(cornered), options.tolerance.nodeMerge) <=
          options.tolerance.requestedGeometry);
    int arcPieces = 0;
    for (const LC_OffsetBranch& branch : right.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            if (piece.provenance.arcCentre.valid) {
                ++arcPieces;
                CHECK(piece.provenance.arcCentre.distanceTo(RS_Vector{3.0, 1.0}) <= options.tolerance.nodeMerge);
            }
        }
    }
    CHECK(arcPieces > 0);
    bool arcs = false;
    CHECK(endsNear(right, RS_Vector{3.0, 1.0 - d}, options.tolerance.requestedGeometry, arcs));
    CHECK(endsNear(right, RS_Vector{3.0, 1.0} + RS_Vector{1.0, -1.0} * (d / std::sqrt(2.0)),
                   options.tolerance.requestedGeometry, arcs));

    const LC_CurveOffsetGeometryResult left = offsetToSide(cornered, LC_CurveOffsetSide::Left, d);
    REQUIRE(left.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(left.branches.size() == 2);
    CHECK(left.branches[0].endEnd == LC_OffsetBranchEnd::Kink);
    CHECK(left.branches[1].startEnd == LC_OffsetBranchEnd::Kink);
    CHECK(maxDeviation(left, evaluator(cornered), options.tolerance.nodeMerge) <= options.tolerance.requestedGeometry);
    CHECK(materialize(cornered, LC_CurveOffsetSide::Right, d).status == LC_CurveOffsetStatus::Ok);

    // A cusp, where the tangent vanishes inside a span and turns back: a
    // half turn, which turns away from either side, as a polyline's does.
    const RS_Spline cusp = makeSpline(3, {{0, 0}, {2, 1}, {0, 1}, {2, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = offsetToSide(cusp, side, 0.1);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        const LC_CurveOffsetOptions cuspOptions = LC_CurveOffset::makeDirectOptions(cusp, 0.1);
        CHECK(maxDeviation(result, evaluator(cusp), cuspOptions.tolerance.nodeMerge) <=
              cuspOptions.tolerance.requestedGeometry);
        // over the top of the cusp at (1, 0.75)
        CHECK(endsNear(result, RS_Vector{1.0, 0.85}, 1e-3, arcs) == false);
        CHECK(arcs);
    }
}

TEST_CASE("A repeated vertex of a polyline spline changes nothing", "[curve-offset][direct][singular]") {
    // Between the two copies of (5, 0) the spline stands still. Without that
    // span it is the polyline through the three points, which turns left.
    const RS_Spline repeated = makeSpline(1, {{0, 0}, {5, 0}, {5, 0}, {5, 5}}, {0, 0, 1, 2, 3, 3});
    const RS_Spline plain = makeSpline(1, {{0, 0}, {5, 0}, {5, 5}}, {0, 0, 1, 2, 2});
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult a = offsetToSide(repeated, side, d);
            const LC_CurveOffsetGeometryResult b = offsetToSide(plain, side, d);
            REQUIRE(a.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(repeated, d);
            CHECK(maxDeviation(a, evaluator(repeated)) <= options.tolerance.requestedGeometry);
            CHECK(skips(a, 1.0, 2.0));
            // the same branches, corners and ends
            REQUIRE(a.branches.size() == b.branches.size());
            for (size_t i = 0; i < a.branches.size(); ++i) {
                const std::vector<LC_OffsetCubicPiece>& pa = a.branches[i].cubicPieces;
                const std::vector<LC_OffsetCubicPiece>& pb = b.branches[i].cubicPieces;
                CHECK(a.branches[i].startEnd == b.branches[i].startEnd);
                CHECK(a.branches[i].endEnd == b.branches[i].endEnd);
                REQUIRE(pa.size() == pb.size());
                for (size_t k = 0; k < pa.size(); ++k) {
                    for (size_t j = 0; j < 4; ++j) {
                        CHECK(pa[k].bezier[j].distanceTo(pb[k].bezier[j]) <= 1e-12);
                    }
                }
            }
        }
    }
    // a point just outside the corner, nearest to it, is on its right
    const LC_OffsetSideResolution side =
        LC_CurveOffset::resolveSide(repeated, RS_Vector{6.0, -1.0}, LC_CurveOffset::makeDirectOptions(repeated, 1.0));
    REQUIRE(side.status == LC_CurveOffsetStatus::Ok);
    CHECK(side.side == LC_CurveOffsetSide::Right);
    CHECK(materialize(repeated, LC_CurveOffsetSide::Right, 1.0).status == LC_CurveOffsetStatus::Ok);

    // along a straight line, the repeated vertex leaves one straight offset
    const RS_Spline straight = makeSpline(1, {{0, 0}, {5, 0}, {5, 0}, {10, 0}}, {0, 0, 1, 2, 3, 3});
    const LC_CurveOffsetGeometryResult line = offsetToSide(straight, LC_CurveOffsetSide::Left, 1.0);
    REQUIRE(line.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(line.branches.size() == 1);
    CHECK(line.branches.front().cubicPieces.front().bezier[0] == RS_Vector(0.0, 1.0));
    CHECK(line.branches.front().cubicPieces.back().bezier[3] == RS_Vector(10.0, 1.0));
    CHECK(maxDeviation(line, evaluator(straight)) <= 1e-12);
}

TEST_CASE("A knot interval over which a spline stands still is skipped", "[curve-offset][direct][singular]") {
    // Three Bezier pieces, the middle one the point (3, 0): its four control
    // points coincide. The curve leaves it along (1, -1), the direction it
    // arrives in, just as it passes (3, 0) without the middle piece.
    const RS_Spline still =
        makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {3, 0}, {3, 0}, {3, 0}, {4, -1}, {5, -1}, {6, 0}},
                   {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3});
    const RS_Spline without = makeSpline(3, {{0, 0}, {1, 1}, {2, 1}, {3, 0}, {4, -1}, {5, -1}, {6, 0}},
                                         {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    for (const double d : {0.25, 1.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            INFO("distance " << d << " side " << static_cast<int>(side));
            const LC_CurveOffsetGeometryResult a = offsetToSide(still, side, d);
            const LC_CurveOffsetGeometryResult b = offsetToSide(without, side, d);
            REQUIRE(a.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(b.status == LC_CurveOffsetStatus::Ok);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(still, d);
            CHECK(maxDeviation(a, evaluator(still), options.tolerance.nodeMerge) <=
                  options.tolerance.requestedGeometry);
            CHECK(skips(a, 1.0, 2.0));
            REQUIRE(a.branches.size() == b.branches.size());
            CHECK(a.branches.front().cubicPieces.front().bezier[0] == b.branches.front().cubicPieces.front().bezier[0]);
            CHECK(a.branches.back().cubicPieces.back().bezier[3] == b.branches.back().cubicPieces.back().bezier[3]);
            bool arcs = false;
            CHECK(endsNear(a, RS_Vector{3.0, 0.0} + RS_Vector{1.0, 1.0} * ((side == LC_CurveOffsetSide::Left ? d : -d) /
                                                                          std::sqrt(2.0)),
                           options.tolerance.requestedGeometry, arcs));
            CHECK_FALSE(arcs);
        }
    }

    // A uniform cubic whose middle four control points coincide stands still
    // over the knot interval [2, 3], and runs straight into it along (1, -1)
    // and out of it along (1, 1), its tangent vanishing either side: a corner.
    const RS_Spline uniform = makeSpline(3, {{0, 0}, {2, 2}, {4, 0}, {4, 0}, {4, 0}, {4, 0}, {6, 2}, {8, 0}},
                                         {0, 0, 0, 0, 1, 2, 3, 4, 5, 5, 5, 5});
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = offsetToSide(uniform, side, 0.5);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(uniform, 0.5);
        CHECK(maxDeviation(result, evaluator(uniform), options.tolerance.nodeMerge) <=
              options.tolerance.requestedGeometry);
        CHECK(skips(result, 2.0, 3.0));
        bool arcs = false;
        endsNear(result, RS_Vector{}, 0.0, arcs);
        CHECK(arcs == (side == LC_CurveOffsetSide::Right)); // rounded outside the left turn
        CHECK(result.branches.size() == (side == LC_CurveOffsetSide::Right ? 1u : 2u));
    }
    CHECK(materialize(uniform, LC_CurveOffsetSide::Right, 0.5).status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Three or more corners trimmed past their cusp distance in the same offset stay symmetric",
          "[curve-offset][cusp][closed]") {
    // removeLocalLoops resolves each trimmed corner's reversed loop in turn; a
    // closed source needing only one or two corners trimmed (an ellipse's two
    // vertices, say) is well covered elsewhere, but a source needing three or
    // more forces the loop to fall back, more than once in a row, on the
    // narrower "ring" resolution (the previous corner's own branches, merged
    // into one, aliased as both neighbours of the next). A regular n-gon spun
    // out of a closed LC_SplinePoints, offset past every vertex's own radius of
    // curvature at once, is n-fold symmetric by construction; nothing in how
    // removeLocalLoops walks and merges its branch list (in array order, not
    // geometric order) is symmetric, so a wrongly-bounded search that only
    // happens to work for one or two corners would show up here as a corner
    // that lands somewhere other than its expected rotation of the others.
    for (const int n : {3, 4, 5, 6, 7}) {
        INFO("n " << n);
        const double R = 20.0;
        std::vector<RS_Vector> controls;
        for (int i = 0; i < n; ++i) {
            const double angle = 2.0 * M_PI * i / n;
            controls.push_back(RS_Vector{R * std::cos(angle), R * std::sin(angle)});
        }
        const LC_SplinePoints polygon = fromControlPoints(controls, true);
        double tightest = RS_MAXDOUBLE;
        for (int i = 0; i < n; ++i) {
            tightest = std::min(tightest, minRadiusOfCurvature(polygon, i - 0.45, i + 0.45, 2000));
        }
        // comfortably past every vertex's own cusp distance, well short of
        // where the whole shape shrinks away
        const double d = tightest * 1.05;
        INFO("d " << d << " tightest " << tightest);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeOffsetOptions(polygon, d);
        const LC_CurveOffsetGeometryResult result = LC_CurveOffset::buildDirectBranches(
            polygon, LC_CurveOffset::makeDirectionRequest(RS_Vector{0.0, 0.0}, d), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        // every one of the n loops removed: (n - 1) ordinary merges and, forced
        // by the last one, a single ring resolution, three pieces each
        CHECK(result.removedIntervals == static_cast<std::size_t>(3 * n));
        REQUIRE(result.branches.size() == 1);
        const LC_OffsetBranch& branch = result.branches.front();
        CHECK(branch.closed);
        // the corners: consecutive pieces whose source parameters do not run
        // on, save for the closed source's own seam (t = n wrapping to t = 0,
        // the same physical point, not a corner)
        std::vector<RS_Vector> corners;
        const size_t m = branch.cubicPieces.size();
        for (size_t k = 0; k < m; ++k) {
            const LC_OffsetCubicPiece& piece = branch.cubicPieces[k];
            const LC_OffsetCubicPiece& next = branch.cubicPieces[(k + 1) % m];
            const bool seam =
                piece.provenance.sourceT1 == static_cast<double>(n) && next.provenance.sourceT0 == 0.0;
            if (piece.provenance.sourceT1 != next.provenance.sourceT0 && !seam) {
                corners.push_back(piece.bezier[3]);
            }
        }
        REQUIRE(corners.size() == static_cast<size_t>(n));
        // every corner, rotated by one n-th of a turn, lands on another
        const double step = 2.0 * M_PI / n;
        for (const RS_Vector& c : corners) {
            const RS_Vector rotated = c.rotated(step);
            double nearest = RS_MAXDOUBLE;
            for (const RS_Vector& other : corners) {
                nearest = std::min(nearest, rotated.distanceTo(other));
            }
            CHECK(nearest < 1e-6 * R);
        }
    }
}
