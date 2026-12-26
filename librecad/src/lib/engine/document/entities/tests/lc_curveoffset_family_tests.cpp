/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Direct offsets of fit-point splines, spline points, parabolas, polylines, splines and hyperbolas.

#include "lc_curveoffset_fixture.h"
#include "lc_curveoffsetengine.h"
#include "lc_filtertestsupport.h"

#include <QTemporaryDir>

TEST_CASE("Consistent tangent-constrained linear spline can be offset",
          "[curve-offset][direct][fit-points][tangents][linear]") {
    RS_Spline source = makeSpline(1, {{0, 0}, {4, 0}}, {0, 0, 1, 1});
    source.getData().fitPoints = {{0, 0}, {4, 0}};
    source.getData().fitTangentsConstrained = true;
    source.getData().fitTolerance = 1e-8;
    source.getData().fitStartTangent = {1, 0};
    source.getData().fitEndTangent = {2, 0};
    REQUIRE(source.fitTangentsMatchCurve());
    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
    const auto left = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5);
    const auto right = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, 0.5);

    CHECK(LC_CurveOffset::buildDirectBranches(source, left, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::Ok);
    CHECK(LC_CurveOffset::buildDirectBranches(source, right, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::Ok);

    source.getData().fitEndTangent = {0, 0};
    REQUIRE(source.fitTangentsMatchCurve());
    CHECK(LC_CurveOffset::buildDirectBranches(source, left, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::Ok);
    CHECK(LC_CurveOffset::buildDirectBranches(source, right, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::Ok);

    source.getData().fitEndTangent = {-1, 0};
    CHECK(LC_CurveOffset::buildDirectBranches(source, left, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::InvalidSource);
}

TEST_CASE("Exact tangent-constrained cubic spline can be offset",
          "[curve-offset][direct][fit-points][tangents]") {
    RS_Spline source{nullptr, RS_SplineData{3, false}};
    REQUIRE(source.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    REQUIRE(source.fitTangentsMatchCurve());
    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Consistent rational tangent-constrained cubic spline can be offset",
          "[curve-offset][direct][fit-points][tangents][rational]") {
    RS_Spline source = makeSpline(3,
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {0, 0, 0, 0, 1, 1, 1, 1},
        {1.0, 0.75, 0.8, 1.0});
    source.getData().fitTangentsConstrained = true;
    source.getData().fitTolerance = 1e-2;
    source.getData().fitStartTangent = {2, 3};
    source.getData().fitEndTangent = {3, -4};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(source.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        source.getData().fitPoints.push_back(jet.point);
    }
    REQUIRE(source.fitTangentsMatchCurve());

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.25);
    const auto result = LC_CurveOffset::buildDirectBranches(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.25), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Consistent rational tangent-constrained quadratic spline can be offset",
          "[curve-offset][direct][fit-points][tangents][rational][quadratic]") {
    RS_Spline source = makeSpline(2, {{0, 0}, {2, 3}, {5, 0}},
        {0, 0, 0, 1, 1, 1}, {1.0, 0.7, 1.0});
    source.getData().fitTangentsConstrained = true;
    source.getData().fitTolerance = 1e-2;
    source.getData().fitStartTangent = {2, 3};
    source.getData().fitEndTangent = {3, -3};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(source.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        source.getData().fitPoints.push_back(jet.point);
    }
    REQUIRE(source.fitTangentsMatchCurve());

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.1);
    const auto result = LC_CurveOffset::buildDirectBranches(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.1), options,
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Default and partial requests are rejected before any evaluation",
          "[curve-offset][direct][validation]") {
    const RS_Spline source = sCurve();
    const LC_CurveOffsetOptions good = LC_CurveOffset::makeDirectOptions(source, 1.0);
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0);
    const LC_OffsetSourceBudget budget = LC_CurveOffset::makeDirectSourceBudget();
    REQUIRE(LC_CurveOffset::buildDirectBranches(source, request, good, budget).status == LC_CurveOffsetStatus::Ok);

    // every default is a sentinel that fails, never a silent zero tolerance or open cap
    CHECK(LC_CurveOffset::buildDirectBranches(source, request, LC_CurveOffsetOptions{}, budget).status ==
          LC_CurveOffsetStatus::InvalidRequest);
    CHECK(LC_CurveOffset::buildDirectBranches(source, request, good, LC_OffsetSourceBudget{}).status ==
          LC_CurveOffsetStatus::InvalidRequest);
    CHECK(LC_CurveOffset::buildDirectBranches(source, LC_CurveOffsetRequest{}, good, budget).status ==
          LC_CurveOffsetStatus::InvalidDistance);

    LC_CurveOffsetOptions partial = good;
    partial.tolerance.fit = std::nan("");
    CHECK(LC_CurveOffset::buildDirectBranches(source, request, partial, budget).status ==
          LC_CurveOffsetStatus::InvalidRequest);
    partial = good;
    partial.maxSamples = 0;
    CHECK(LC_CurveOffset::buildDirectBranches(source, request, partial, budget).status ==
          LC_CurveOffsetStatus::InvalidRequest);
    partial = good;
    partial.mode = LC_CurveOffsetMode::RegionBoundary; // an open curve encloses no region
    CHECK(LC_CurveOffset::buildDirectBranches(source, request, partial, budget).status ==
          LC_CurveOffsetStatus::InvalidSource);

    for (const double bad : {0.0, -1.0, std::nan(""), std::numeric_limits<double>::infinity()}) {
        CHECK(LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, bad),
                                                  good, budget)
                  .status == LC_CurveOffsetStatus::InvalidDistance);
    }
    // a direction request needs a direction point
    CHECK(LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeDirectionRequest(RS_Vector{false}, 1.0),
                                              good, budget)
              .status == LC_CurveOffsetStatus::InvalidRequest);
    // the factory refuses what has no finite scale
    CHECK(std::isnan(LC_CurveOffset::makeDirectOptions(source, 0.0).tolerance.fit));
    CHECK(std::isnan(LC_CurveOffset::makeDirectOptions(source, std::nan("")).tolerance.fit));

    // factory output is deterministic
    const LC_CurveOffsetOptions again = LC_CurveOffset::makeDirectOptions(source, 1.0);
    CHECK(again.tolerance.fit == good.tolerance.fit);
    CHECK(again.tolerance.requestedGeometry == good.tolerance.requestedGeometry);
    const LC_CurveOffsetTolerances& t = good.tolerance;
    CHECK(t.evaluation + t.fit + t.nodeMerge == Approx(t.requestedGeometry));
}

TEST_CASE("Consistent tangent-constrained spline-points can be offset",
          "[curve-offset][direct][fit-points][tangents][spline-points]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-10;
    LC_SplinePoints source{nullptr, data};
    const double endParameter = static_cast<double>(source.getSegmentCount());
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(source.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, endJet));
    source.getData().fitStartTangent = startJet.first;
    source.getData().fitEndTangent = endJet.first;
    REQUIRE(source.fitTangentsMatchCurve());
    const auto evaluateCubic = [](const std::array<RS_Vector, 4>& points,
                                  const double parameter) {
        const double inverse = 1.0 - parameter;
        return points[0] * (inverse * inverse * inverse) +
            points[1] * (3.0 * inverse * inverse * parameter) +
            points[2] * (3.0 * inverse * parameter * parameter) +
            points[3] * (parameter * parameter * parameter);
    };
    const auto checkBothSides = [&](const LC_SplinePoints& curve) {
        const auto options = LC_CurveOffset::makeDirectOptions(curve, 0.5);
        for (const auto& [side, signedDistance] :
             {std::pair{LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5), 0.5},
              std::pair{LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, 0.5), -0.5}}) {
            const auto result = LC_CurveOffset::buildDirectBranches(
                curve, side, options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            std::size_t checkedSamples = 0;
            for (const auto& branch : result.branches) {
                for (const auto& piece : branch.cubicPieces) {
                    for (const int sample : {5, 13, 21, 29, 37}) {
                        const double fraction = sample / 43.0;
                        const double parameter = piece.provenance.sourceT0 +
                            fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                        LC_CurveJet jet;
                        REQUIRE(curve.tryEvaluateJet(parameter,
                            LC_CurveEvaluationSide::Interior, jet));
                        const double speed = jet.first.magnitude();
                        REQUIRE(speed > 0.0);
                        const RS_Vector exact = jet.point +
                            RS_Vector{-jet.first.y, jet.first.x} *
                                (signedDistance / speed);
                        CHECK(evaluateCubic(piece.bezier, fraction).distanceTo(exact) <=
                              options.tolerance.requestedGeometry);
                        ++checkedSamples;
                    }
                }
            }
            CHECK(checkedSamples > 0);
        }
    };
    checkBothSides(source);

    LC_SplinePoints reversed{nullptr, source.getData()};
    reversed.revertDirection();
    REQUIRE(reversed.fitTangentsMatchCurve());
    checkBothSides(reversed);

    for (const auto& fitPoints : {
             std::vector<RS_Vector>{{0, 0}, {2, 3}, {4, 0}},
             std::vector<RS_Vector>{{0, 0}, {1, 2}, {3, 1.5}, {4, 0}, {6, -2}},
             std::vector<RS_Vector>{{0, 0}, {1, 1}, {2, 2}, {3, 1}, {4, -1}, {5, 0}},
             std::vector<RS_Vector>{{0, 0}, {1, 2}, {2, 2.5}, {3, 1.5}, {4, 0},
                                    {5, -1}, {6, 0}},
             std::vector<RS_Vector>{{0, 0}, {1, 1.5}, {2, 2}, {3, 1}, {4, -1},
                                    {5, -2}, {6, -1}, {7, 0}}}) {
        LC_SplinePointsData profileData{false, false};
        profileData.splinePoints = fitPoints;
        profileData.fitTangentsConstrained = true;
        profileData.fitTolerance = 1e-10;
        LC_SplinePoints profile{nullptr, profileData};
        LC_CurveJet profileStart;
        LC_CurveJet profileEnd;
        REQUIRE(profile.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, profileStart));
        REQUIRE(profile.tryEvaluateJet(static_cast<double>(profile.getSegmentCount()),
                                      LC_CurveEvaluationSide::Left, profileEnd));
        profile.getData().fitStartTangent = profileStart.first;
        profile.getData().fitEndTangent = profileEnd.first;
        REQUIRE(profile.fitTangentsMatchCurve());
        checkBothSides(profile);
    }

    LC_SplinePointsData startOnlyData = source.getData();
    startOnlyData.fitEndTangent = {0, 0};
    LC_SplinePoints startOnly{nullptr, startOnlyData};
    REQUIRE(startOnly.fitTangentsMatchCurve());
    checkBothSides(startOnly);

    LC_SplinePointsData endOnlyData = source.getData();
    endOnlyData.fitStartTangent = {0, 0};
    LC_SplinePoints endOnly{nullptr, endOnlyData};
    REQUIRE(endOnly.fitTangentsMatchCurve());
    checkBothSides(endOnly);

    LC_SplinePoints transformed{nullptr, source.getData()};
    transformed.rotate({0, 0}, M_PI / 4.0);
    transformed.scale({0, 0}, {1.5, 1.5});
    transformed.move({1e4, -1e4});
    REQUIRE(transformed.fitTangentsMatchCurve());
    checkBothSides(transformed);

    LC_SplinePoints nonuniformlyScaled{nullptr, source.getData()};
    nonuniformlyScaled.scale({0, 0}, {1.5, 0.75});
    REQUIRE(nonuniformlyScaled.fitTangentsMatchCurve());
    checkBothSides(nonuniformlyScaled);

    LC_SplinePoints sheared{nullptr, source.getData()};
    sheared.shear(0.4);
    REQUIRE(sheared.fitTangentsMatchCurve());
    checkBothSides(sheared);

    const auto options = LC_CurveOffset::makeDirectOptions(source, 0.5);
    const auto left = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5);
    source.getData().fitEndTangent *= -1.0;
    CHECK_FALSE(source.fitTangentsMatchCurve());
    CHECK(LC_CurveOffset::buildDirectBranches(source, left, options,
        LC_CurveOffset::makeDirectSourceBudget()).status == LC_CurveOffsetStatus::InvalidSource);
}

TEST_CASE("Closed fit-point spline sources follow exact offset normals across the seam",
          "[curve-offset][direct][spline-points][closed][oracle]") {
    LC_SplinePointsData data{true, false};
    data.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.isClosed());
    REQUIRE(source.getSegmentCount() > 0);

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 0.25;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(
            source, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, evaluator(source)) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("Closed fit-point splines retain exact offset geometry",
          "[curve-offset][direct][spline-points][closed][fit-points][oracle]") {
    for (const unsigned profile : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u}) {
        CAPTURE(profile);
        LC_SplinePointsData data{true, false};
        data.splinePoints = profile == 7
            ? std::vector<RS_Vector>{}
            : profile == 6
            ? std::vector<RS_Vector>{}
            : profile == 5
            ? std::vector<RS_Vector>{{-4, 0}, {-2.5, 2.4}, {-0.5, 3.1},
                                     {2.2, 2.7}, {3.8, 0.6}, {1.8, -2.7},
                                     {-2.3, -2.1}}
            : profile == 4
            ? std::vector<RS_Vector>{{-4, 0}, {-1, 3.2}, {2.8, 2.1},
                                     {3.6, -1.8}, {-1.7, -3}}
            : profile == 3
            ? std::vector<RS_Vector>{{-4, 0}, {0, 3}, {4, 0}, {0, -3}}
            : profile == 2
            ? std::vector<RS_Vector>{{-5, 0}, {-4, 3}, {-1, 5}, {3, 4},
                                     {5, 0}, {3, -4}, {-1, -5}, {-4, -3}}
            : std::vector<RS_Vector>{{-4, 0}, {-2, 3}, {2, 3}, {4, 0}, {2, -3}, {-2, -3}};
        if (profile == 6) {
            constexpr double twoPi = 6.2831853071795864769;
            for (unsigned i = 0; i < 9; ++i) {
                const double angle = twoPi * static_cast<double>(i) / 9.0;
                const double radius = 3.2 + 0.4 * std::cos(2.0 * angle);
                data.splinePoints.emplace_back(radius * std::cos(angle),
                                               0.8 * radius * std::sin(angle));
            }
        }
        if (profile == 7) {
            constexpr double twoPi = 6.2831853071795864769;
            for (unsigned i = 0; i < 10; ++i) {
                const double angle = twoPi * static_cast<double>(i) / 10.0;
                const double radius = 3.0 + 0.35 * std::cos(3.0 * angle);
                data.splinePoints.emplace_back(radius * std::cos(angle),
                                               0.75 * radius * std::sin(angle));
            }
        }
        if (profile == 8 || profile == 9 || profile == 10 || profile == 11) {
            constexpr double twoPi = 6.2831853071795864769;
            for (unsigned i = 0; i < 12; ++i) {
                const double angle = twoPi * static_cast<double>(i) / 12.0;
                const double radius = 3.4 + 0.05 * std::cos(3.0 * angle) +
                                      0.02 * std::sin(5.0 * angle);
                data.splinePoints.emplace_back(radius * std::cos(angle),
                                               0.9 * radius * std::sin(angle));
            }
            if (profile == 10) data.splinePoints.push_back(data.splinePoints.front());
            if (profile == 11)
                data.splinePoints.insert(data.splinePoints.begin() + 6, data.splinePoints[5]);
        }
        if (profile == 1 || profile == 7 || profile == 9) {
            const double angle = profile == 1 ? 0.47 : profile == 7 ? 0.29 : 0.63;
            const double scale = profile == 1 ? 2.0 : profile == 7 ? 1.5 : 2.25;
            const double originX = profile == 1 ? 18.0 : profile == 7 ? -12.0 : 35.0;
            const double originY = profile == 1 ? -11.0 : profile == 7 ? 8.0 : -21.0;
            const double cosine = std::cos(angle);
            const double sine = std::sin(angle);
            for (RS_Vector& point : data.splinePoints) {
                const double x = point.x;
                const double y = point.y;
                point = {originX + scale * (x * cosine - y * sine),
                         originY + scale * (x * sine + y * cosine)};
            }
        }
        if (profile == 2) data.fitTolerance = 1e-4;
        if (profile == 7 || profile == 9 || profile == 10 || profile == 11)
            data.fitTolerance = 2e-4;
        LC_SplinePoints source{nullptr, data};
        REQUIRE(source.isClosed());
        REQUIRE(source.getSegmentCount() == data.splinePoints.size() -
                ((profile == 10 || profile == 11) ? 1 : 0));

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            constexpr double distance = 0.15;
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, evaluator(source), options.tolerance.requestedGeometry,
                               profile >= 8
                                   ? static_cast<double>(source.getSegmentCount()) : 0.0) <=
                  options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Closed fit-point spline ignores a repeated closing fit point",
          "[curve-offset][direct][spline-points][closed][fit-points][oracle]") {
    LC_SplinePointsData uniqueData{true, false};
    uniqueData.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData repeatedData = uniqueData;
    repeatedData.splinePoints.push_back(repeatedData.splinePoints.front());
    LC_SplinePoints unique{nullptr, uniqueData};
    LC_SplinePoints repeated{nullptr, repeatedData};
    REQUIRE(repeated.getData().splinePoints.size() == uniqueData.splinePoints.size() + 1);
    REQUIRE(repeated.getData().controlPoints.size() == unique.getData().controlPoints.size());
    for (std::size_t i = 0; i < unique.getData().controlPoints.size(); ++i) {
        CHECK(repeated.getData().controlPoints[i].distanceTo(unique.getData().controlPoints[i]) <= 1e-12);
    }

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        constexpr double distance = 0.25;
        const auto options = LC_CurveOffset::makeDirectOptions(repeated, distance);
        const auto repeatedResult = LC_CurveOffset::buildDirectBranches(
            repeated, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        const auto uniqueResult = LC_CurveOffset::buildDirectBranches(
            unique, LC_CurveOffset::makeSideRequest(side, distance), options,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(repeatedResult.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(uniqueResult.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(repeatedResult, evaluator(repeated)) <= options.tolerance.requestedGeometry);
        CHECK(maxDeviation(uniqueResult, evaluator(unique)) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("Closed fit-point spline ignores repeated interior neighbors",
          "[curve-offset][direct][spline-points][closed][fit-points][repeated][oracle]") {
    LC_SplinePointsData uniqueData{true, false};
    uniqueData.splinePoints = {{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}};
    LC_SplinePointsData repeatedData = uniqueData;
    repeatedData.splinePoints.insert(repeatedData.splinePoints.begin() + 2,
                                     repeatedData.splinePoints[1]);
    LC_SplinePoints unique{nullptr, uniqueData};
    LC_SplinePoints repeated{nullptr, repeatedData};
    REQUIRE(repeated.getData().splinePoints.size() == uniqueData.splinePoints.size() + 1);
    REQUIRE(repeated.getData().controlPoints.size() == unique.getData().controlPoints.size());
    for (std::size_t i = 0; i < unique.getData().controlPoints.size(); ++i) {
        CHECK(repeated.getData().controlPoints[i].distanceTo(unique.getData().controlPoints[i]) <= 1e-12);
    }

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        constexpr double distance = 0.25;
        const auto uniqueOptions = LC_CurveOffset::makeDirectOptions(unique, distance);
        const auto repeatedOptions = LC_CurveOffset::makeDirectOptions(repeated, distance);
        const auto uniqueResult = LC_CurveOffset::buildDirectBranches(
            unique, LC_CurveOffset::makeSideRequest(side, distance), uniqueOptions,
            LC_CurveOffset::makeDirectSourceBudget());
        const auto repeatedResult = LC_CurveOffset::buildDirectBranches(
            repeated, LC_CurveOffset::makeSideRequest(side, distance), repeatedOptions,
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(uniqueResult.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(repeatedResult.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(uniqueResult, evaluator(unique)) <= uniqueOptions.tolerance.requestedGeometry);
        CHECK(maxDeviation(repeatedResult, evaluator(repeated)) <= repeatedOptions.tolerance.requestedGeometry);
    }
}

TEST_CASE("Closed fit-point spline preserves a near-coincident distinct chord",
          "[curve-offset][direct][spline-points][closed][fit-points][near-coincident][oracle]") {
    for (const unsigned profile : {0u, 1u, 2u, 3u}) {
        CAPTURE(profile);
        LC_SplinePointsData data{true, false};
        const double gap = profile == 2 ? 5.1e-4 : profile == 3 ? 2e-3 : 1e-3;
        data.splinePoints = {{0, 0}, {10, 0}, {10.0 + gap, 0}, {13, 8}, {4, 13}, {-3, 8}};
        const double angle = profile == 1 ? 0.63 : profile == 2 ? 0.41 : 0.0;
        const double scale = profile == 1 ? 2.25 : profile == 2 ? 0.5 : profile == 3 ? 8.0 : 1.0;
        const RS_Vector origin = profile == 1 ? RS_Vector{35.0, -21.0}
            : profile == 2 ? RS_Vector{-18.0, 27.0}
            : profile == 3 ? RS_Vector{120.0, -75.0} : RS_Vector{0.0, 0.0};
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        const bool reflected = profile == 2;
        for (RS_Vector& point : data.splinePoints) {
            const double x = point.x;
            const double y = reflected ? -point.y : point.y;
            point = {origin.x + scale * (x * cosine - y * sine),
                     origin.y + scale * (x * sine + y * cosine)};
        }
        if (profile == 2) std::reverse(data.splinePoints.begin(), data.splinePoints.end());
        LC_SplinePoints source{nullptr, data};
        REQUIRE(source.getData().splinePoints.size() == data.splinePoints.size());
        REQUIRE(source.getData().splinePoints[1].distanceTo(source.getData().splinePoints[2]) > 0.0);
        REQUIRE(source.getData().controlPoints.size() == data.splinePoints.size());
        CHECK(std::all_of(source.getData().controlPoints.begin(), source.getData().controlPoints.end(),
                          [](const RS_Vector& point) {
                              return point.valid && std::isfinite(point.x) && std::isfinite(point.y);
                          }));

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            constexpr double distance = 0.25;
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, evaluator(source)) <= options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Closed control-point spline-points follow exact offset normals across the seam",
          "[curve-offset][direct][spline-points][closed][control-points][oracle]") {
    const LC_SplinePoints source = fromControlPoints({{0, 0}, {10, 0}, {13, 8}, {4, 13}, {-3, 8}}, true);
    REQUIRE(source.isClosed());
    REQUIRE(source.getData().useControlPoints);
    REQUIRE(source.getSegmentCount() == source.getControlPoints().size());

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        constexpr double distance = 0.25;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(side, distance), options,
                                                                LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, evaluator(source)) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("A parabola's offset follows its exact normals", "[curve-offset][direct]") {
    // B(u) = (10u, 20u(1-u)) turns clockwise, tightest at its apex: radius 2.5.
    const LC_SplinePoints parabola = fromControlPoints({{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}});
    for (const double distance : {0.5, 2.0}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, side, distance);
            const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, distance);
            INFO("distance " << distance << " side " << static_cast<int>(side));
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, evaluator(parabola)) <= options.tolerance.requestedGeometry);
            CHECK(result.maxObservedError <= options.tolerance.fit);
        }
    }
    // inside its apex, at the radius of curvature, the offset stops dead at the
    // centre of curvature (5, 2.5) and runs on
    const LC_CurveOffsetGeometryResult atRadius = offsetToSide(parabola, LC_CurveOffsetSide::Right, 2.5);
    REQUIRE(atRadius.status == LC_CurveOffsetStatus::Ok);
    CHECK(atRadius.branches.size() == 1);
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 2.5);
    CHECK(maxDeviation(atRadius, evaluator(parabola), options.tolerance.nodeMerge) <=
          options.tolerance.requestedGeometry);
    CHECK(offsetToSide(parabola, LC_CurveOffsetSide::Left, 3.0).status == LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Nearly parallel endpoint tangents retain parabola offset support",
          "[curve-offset][direct][parabola][tangent][oracle]") {
    const std::array<RS_Vector, 2> endpoints{{{0.0, 0.0}, {10.0, 0.0}}};
    for (const double slope : {1e-4, 1e-6, 1e-8, 1e-9, 1e-10, 1e-11,
                               1e-12, 1e-13, 1e-14}) {
        CAPTURE(slope);
        const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
            endpoints, {{{1.0, slope}, {1.0, -slope}}});
        REQUIRE(data.isValid());
        CHECK(data.m_controlPoints[1].distanceTo({5.0, 5.0 * slope}) <= 5.0 * slope * 1e-6);

        const LC_Parabola source{nullptr, data};
        const auto snapshot = LC_OffsetSourceGeometry::capture(source);
        REQUIRE(snapshot);
        CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        const EvalFn exactCurve = evaluator(source);
        const double distance = 0.01;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            const auto result = offsetToSide(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Asymmetric endpoint-tangent parabola offsets retain exact normals",
          "[curve-offset][direct][parabola][tangent][asymmetric][oracle]") {
    constexpr double rotation = 0.371234567890123;
    const std::array<std::array<RS_Vector, 2>, 4> endpoints{{
        {{{0.0, 0.0}, {10.0, 0.0}}},
        {{{10.0, 0.0}, {0.0, 0.0}}},
        {{{0.0, 0.0}, {10.0, 0.0}}},
        {{{10.0, 0.0}, {0.0, 0.0}}}}};
    const std::array<std::array<RS_Vector, 2>, 4> tangents{{
        {{{1.0, 0.2}, {0.7, -0.35}}},
        {{{-0.7, 0.35}, {-1.0, -0.2}}},
        {{{1.0, -0.4}, {0.8, 0.25}}},
        {{{-0.8, -0.25}, {-1.0, 0.4}}}}};

    for (std::size_t traversal = 0; traversal < endpoints.size(); ++traversal) {
        for (const double scale : {1e-3, 1.0, 1e3}) {
            CAPTURE(traversal, scale);
            const RS_Vector translation{1e6 * scale, -2e6 * scale};
            const auto transform = [=](const RS_Vector& point) {
                return RS_Vector{
                    scale * (std::cos(rotation) * point.x - std::sin(rotation) * point.y) +
                        translation.x,
                    scale * (std::sin(rotation) * point.x + std::cos(rotation) * point.y) +
                        translation.y};
            };
            auto data = LC_ParabolaData::FromEndPointsTangents(
                endpoints[traversal], tangents[traversal]);
            REQUIRE(data.isValid());
            for (RS_Vector& point : data.m_controlPoints)
                point = transform(point);

            const LC_Parabola source{nullptr, data};
            const EvalFn exactCurve = evaluator(source);
            const double distance = 0.1 * scale;
            const double requestedTolerance = 1e-4 * scale;
            const auto options = LC_CurveOffset::makeDirectOptions(
                source, distance, requestedTolerance);
            REQUIRE(options.tolerance.requestedGeometry == requestedTolerance);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(side);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(maxDeviation(result, exactCurve) <= requestedTolerance);
            }
        }
    }
}

TEST_CASE("High-origin endpoint-tangent parabola retains exact offset geometry",
          "[curve-offset][direct][parabola][tangent][large-origin][oracle]") {
    const RS_Vector translation{1e9, -2e9};
    const auto rotate = [](const RS_Vector& point) {
        constexpr double rotation = 0.41;
        return RS_Vector{std::cos(rotation) * point.x - std::sin(rotation) * point.y,
                         std::sin(rotation) * point.x + std::cos(rotation) * point.y};
    };
    constexpr double distance = 0.01;
    constexpr double requestedTolerance = 1e-3;
    for (const double slope : {1e-4, 1e-5, 1e-6, 1e-7, 1e-8, 5e-9, 2e-9,
                               1.5e-9, 1.25e-9, 1.125e-9, 1.121875e-9,
                               1.11875e-9, 1.1125e-9, 1.10625e-9,
                               1.1046875e-9, 1.1044921875e-9,
                               1.1044677734375e-9}) {
        CAPTURE(slope);
        const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + translation, rotate({10.0, 0.0}) + translation}},
            {{rotate({1.0, slope}), rotate({1.0, -slope})}});
        REQUIRE(data.isValid());

        const LC_Parabola source{nullptr, data};
        const auto snapshot = LC_OffsetSourceGeometry::capture(source);
        REQUIRE(snapshot);
        CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        const EvalFn exactCurve = evaluator(source);
        const auto options = LC_CurveOffset::makeDirectOptions(
            source, distance, requestedTolerance);
        REQUIRE(options.tolerance.requestedGeometry == requestedTolerance);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, exactCurve) <=
                  options.tolerance.requestedGeometry);
        }
        if (slope <= 1.1046875e-9) {
            const double workerDistance = 0.5;
            const auto workerToleranceOptions = LC_CurveOffset::makeDirectOptions(
                source, workerDistance, 1e-4);
            CHECK(workerToleranceOptions.maxSubdivisionDepth ==
                  LC_CurveOffset::kDefaultMaxSubdivisionDepth + 16);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(side, workerDistance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, workerDistance),
                    workerToleranceOptions, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(maxDeviation(result, exactCurve) <=
                      workerToleranceOptions.tolerance.requestedGeometry);
                const auto materialized = LC_CurveOffset::materializeBranches(
                    source, result, workerToleranceOptions,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
            }

            std::array<RS_Vector, 3> localControls = data.m_controlPoints;
            const RS_Vector localOrigin = localControls.front();
            for (RS_Vector& point : localControls)
                point -= localOrigin;
            LC_ParabolaData localData{localControls};
            LC_Parabola localSource{nullptr, localData};
            const double localTolerance = LC_CurveOffset::toleranceFor(
                localSource, workerDistance, 1e-4);
            const auto localOptions = LC_CurveOffset::makeDirectOptions(
                localSource, workerDistance, localTolerance);
            CHECK(localOptions.maxSubdivisionDepth ==
                  LC_CurveOffset::kDefaultMaxSubdivisionDepth + 16);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(side, workerDistance, localTolerance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    localSource, LC_CurveOffset::makeSideRequest(side, workerDistance),
                    localOptions, LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                const auto materialized = LC_CurveOffset::materializeBranches(
                    localSource, result, localOptions,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(materialized.status == LC_CurveOffsetStatus::Ok);
            }
        }
    }

    for (const double slope : {1.104461669921875e-9, 1.10445556640625e-9,
                               1.104443359375e-9,
                               1.10439453125e-9,
                               1.104296875e-9, 1.10390625e-9,
                               1.103125e-9, 1.1e-9, 1.0625e-9, 1e-9}) {
        CAPTURE(slope);
        const auto unrepresentable = LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + translation,
              rotate({10.0, 0.0}) + translation}},
            {{rotate({1.0, slope}), rotate({1.0, -slope})}});
        CHECK_FALSE(unrepresentable.isValid());
        CHECK_FALSE(LC_OffsetSourceGeometry{unrepresentable}.isWellFormed());
    }
}

TEST_CASE("Endpoint-tangent parabola offsets remain stable across translated origins",
          "[curve-offset][direct][parabola][tangent][origin-matrix][oracle]") {
    constexpr double rotation = 0.41;
    constexpr double tangentSlope = 1e-8;
    constexpr double distance = 0.01;
    constexpr double requestedTolerance = 1e-3;
    const auto rotate = [rotation](const RS_Vector& point) {
        return RS_Vector{std::cos(rotation) * point.x - std::sin(rotation) * point.y,
                         std::sin(rotation) * point.x + std::cos(rotation) * point.y};
    };
    const std::array<RS_Vector, 4> origins{{{0.0, 0.0}, {1e6, -2e6},
                                             {1e8, -2e8}, {1e9, -2e9}}};
    for (const RS_Vector& origin : origins) {
        CAPTURE(origin);
        const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + origin, rotate({10.0, 0.0}) + origin}},
            {{rotate({1.0, tangentSlope}), rotate({1.0, -tangentSlope})}});
        REQUIRE(data.isValid());
        const LC_Parabola source{nullptr, data};
        const auto options = LC_CurveOffset::makeDirectOptions(
            source, distance, requestedTolerance);
        REQUIRE(options.tolerance.requestedGeometry == requestedTolerance);
        const EvalFn exactCurve = evaluator(source);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, exactCurve) <= requestedTolerance);
        }
    }
}

TEST_CASE("Endpoint-tangent parabola offsets cover translated scale extremes",
          "[curve-offset][direct][parabola][tangent][origin-matrix][scale-matrix][oracle]") {
    constexpr double rotation = 0.41;
    const auto rotate = [rotation](const RS_Vector& point) {
        return RS_Vector{std::cos(rotation) * point.x - std::sin(rotation) * point.y,
                         std::sin(rotation) * point.x + std::cos(rotation) * point.y};
    };
    struct Profile {
        const char* name;
        RS_Vector origin;
        double endpointSpacing;
        double tangentSlope;
        double distance;
        double tolerance;
    };
    const std::array<Profile, 4> profiles{{
        {"small-origin", {0.0, 0.0}, 1e-3, 1e-6, 5e-6, 1e-7},
        {"small-translated", {1e3, -2e3}, 1e-3, 1e-6, 5e-6, 1e-7},
        {"large-origin", {0.0, 0.0}, 1e5, 1e-8, 500.0, 1e-2},
        {"large-translated", {1e9, -2e9}, 1e5, 1e-8, 500.0, 1e-2},
    }};
    for (const Profile& profile : profiles) {
        CAPTURE(profile.name, profile.origin, profile.endpointSpacing,
                profile.tangentSlope, profile.distance, profile.tolerance);
        const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
            {{rotate({0.0, 0.0}) + profile.origin,
              rotate({profile.endpointSpacing, 0.0}) + profile.origin}},
            {{rotate({1.0, profile.tangentSlope}),
              rotate({1.0, -profile.tangentSlope})}});
        REQUIRE(data.isValid());
        const LC_Parabola source{nullptr, data};
        const auto options = LC_CurveOffset::makeDirectOptions(
            source, profile.distance, profile.tolerance);
        REQUIRE(options.tolerance.requestedGeometry == profile.tolerance);
        const EvalFn exactCurve = evaluator(source);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, profile.distance),
                options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, exactCurve) <= profile.tolerance);
        }
    }
}

TEST_CASE("Reversed asymmetric endpoint-tangent parabola keeps exact offset geometry",
          "[curve-offset][direct][parabola][tangent][reversed][oracle]") {
    const std::array<RS_Vector, 2> endpoints{{{7.0, -2.0}, {-5.0, 0.5}}};
    const std::array<RS_Vector, 2> tangents{{{-2.0, 9.25}, {-10.0, -6.75}}};
    const LC_ParabolaData forwardData =
        LC_ParabolaData::FromEndPointsTangents(endpoints, tangents);
    REQUIRE(forwardData.isValid());

    const std::array<RS_Vector, 2> reversedEndpoints{{endpoints[1], endpoints[0]}};
    const std::array<RS_Vector, 2> reversedTangents{{-tangents[1], -tangents[0]}};
    const LC_ParabolaData reversedData =
        LC_ParabolaData::FromEndPointsTangents(reversedEndpoints, reversedTangents);
    REQUIRE(reversedData.isValid());
    CHECK(reversedData.m_controlPoints[0].distanceTo(forwardData.m_controlPoints[2]) < 1e-12);
    CHECK(reversedData.m_controlPoints[1].distanceTo(forwardData.m_controlPoints[1]) < 1e-12);
    CHECK(reversedData.m_controlPoints[2].distanceTo(forwardData.m_controlPoints[0]) < 1e-12);

    const LC_Parabola source{nullptr, reversedData};
    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    for (const double distance : {0.25, 1.0}) {
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            const auto result = offsetToSide(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, evaluator(source)) <=
                  options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Mirrored endpoint-tangent parabola keeps exact offset geometry",
          "[curve-offset][direct][parabola][tangent][mirrored][oracle]") {
    const LC_ParabolaData data = LC_ParabolaData::FromEndPointsTangents(
        {{{0.0, 0.0}, {10.0, 0.0}}}, {{{1.0, -0.2}, {1.0, 0.2}}});
    REQUIRE(data.isValid());
    CHECK(data.m_controlPoints[1].distanceTo({5.0, -1.0}) < 1e-12);

    const LC_Parabola source{nullptr, data};
    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    const EvalFn exactCurve = evaluator(source);
    for (const double distance : {0.25, 1.0}) {
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            const auto result = offsetToSide(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            CHECK(maxDeviation(result, exactCurve) <=
                  options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Endpoint-tangent parabola is invariant to tangent-vector magnitude",
          "[curve-offset][direct][parabola][tangent][magnitude][oracle]") {
    const std::array<RS_Vector, 2> endpoints{{{7.0, -2.0}, {-5.0, 0.5}}};
    const std::array<RS_Vector, 2> tangents{{{-2.0, 9.25}, {-10.0, -6.75}}};
    const LC_ParabolaData reference =
        LC_ParabolaData::FromEndPointsTangents(endpoints, tangents);
    REQUIRE(reference.isValid());

    const std::array<std::array<double, 2>, 4> magnitudeProfiles{{
        {{1e-150, 1e-150}}, {{1e150, 1e150}},
        {{1e-150, 1e150}}, {{1e150, 1e-150}}}};
    for (const auto& magnitudes : magnitudeProfiles) {
        CAPTURE(magnitudes);
        const std::array<RS_Vector, 2> scaledTangents{{
            tangents[0] * magnitudes[0], tangents[1] * magnitudes[1]}};
        const LC_ParabolaData data =
            LC_ParabolaData::FromEndPointsTangents(endpoints, scaledTangents);
        REQUIRE(data.isValid());
        for (std::size_t i = 0; i < data.m_controlPoints.size(); ++i)
            CHECK(data.m_controlPoints[i].distanceTo(reference.m_controlPoints[i]) < 1e-12);

        const LC_Parabola source{nullptr, data};
        const auto snapshot = LC_OffsetSourceGeometry::capture(source);
        REQUIRE(snapshot);
        CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        const EvalFn exactCurve = evaluator(source);
        for (const double distance : {0.25, 1.0}) {
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(distance, side);
                const auto result = offsetToSide(source, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                CHECK(maxDeviation(result, exactCurve) <=
                      options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("Endpoint-tangent parabola construction refuses degenerate tangent pairs",
          "[curve-offset][parabola][tangent][refusal]") {
    const std::array<RS_Vector, 2> endpoints{{{0.0, 0.0}, {10.0, 0.0}}};
    const auto parallel = LC_ParabolaData::FromEndPointsTangents(
        endpoints, {{{1.0, 0.0}, {1.0, 0.0}}});
    CHECK_FALSE(parallel.isValid());

    const auto belowResolution = LC_ParabolaData::FromEndPointsTangents(
        endpoints, {{{1.0, 1e-15}, {1.0, -1e-15}}});
    CHECK_FALSE(belowResolution.isValid());
}

TEST_CASE("Four-point parabola reconstructions retain typed offset support",
          "[curve-offset][direct][parabola][reconstruction][oracle]") {
    const std::array<RS_Vector, 3> controls{{{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}}};
    const auto quadraticAt = [&controls](const double t) {
        const double u = 1.0 - t;
        return controls[0] * (u * u) + controls[1] * (2.0 * u * t) + controls[2] * (t * t);
    };
    const std::vector<RS_Vector> samples{
        quadraticAt(0.0), quadraticAt(0.3), quadraticAt(0.7), quadraticAt(1.0)};
    const std::vector<LC_ParabolaData> candidates = LC_ParabolaData::From4Points(samples);
    REQUIRE_FALSE(candidates.empty());

    std::size_t validCandidates = 0;
    for (const LC_ParabolaData& candidate : candidates) {
        CAPTURE(validCandidates);
        if (!candidate.isValid()) continue;
        ++validCandidates;

        const LC_Parabola source{nullptr, candidate};
        const auto snapshot = LC_OffsetSourceGeometry::capture(source);
        REQUIRE(snapshot);
        CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(snapshot->isWellFormed());

        const EvalFn exactCurve = evaluator(source);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(side);
            const double distance = 0.1;
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = offsetToSide(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
        }
    }
    CHECK(validCandidates > 0);
}

TEST_CASE("A second four-point parabola reconstruction follows exact offset normals",
          "[curve-offset][direct][parabola][reconstruction][oracle]") {
    const std::array<RS_Vector, 3> controls{{{0.0, 0.0}, {5.0, 10.0}, {11.0, 2.0}}};
    const auto quadraticAt = [&controls](const double t) {
        const double u = 1.0 - t;
        return controls[0] * (u * u) + controls[1] * (2.0 * u * t) + controls[2] * (t * t);
    };
    const std::vector<RS_Vector> samples{quadraticAt(0.0), quadraticAt(0.3), quadraticAt(0.7), quadraticAt(1.0)};
    const auto candidates = LC_ParabolaData::From4Points(samples);
    const auto candidate = std::find_if(candidates.begin(), candidates.end(), [](const LC_ParabolaData& data) { return data.isValid(); });
    REQUIRE(candidate != candidates.end());

    const LC_Parabola source{nullptr, *candidate};
    const auto snapshot = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(snapshot);
    CHECK(snapshot->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    const EvalFn exactCurve = evaluator(source);
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 0.1;
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        const auto result = offsetToSide(source, side, distance);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
    }
}

TEST_CASE("Typed parabola offsets remain exact after an affine shape transform",
          "[curve-offset][direct][parabola][affine]") {
    const std::array<LC_ParabolaData, 4> transformedSources{{
        LC_ParabolaData{{RS_Vector{4.0, -3.0}, RS_Vector{15.0, 3.0}, RS_Vector{19.0, -5.0}}},
        LC_ParabolaData::FromEndPointsTangents(
            {RS_Vector{7.0, -2.0}, RS_Vector{-5.0, 0.5}},
            {RS_Vector{-2.0, 9.25}, RS_Vector{-10.0, -6.75}}),
        LC_ParabolaData{{RS_Vector{0.0, 0.0}, RS_Vector{5.0, 50.0}, RS_Vector{10.0, 0.0}}},
        LC_ParabolaData{{RS_Vector{0.0, 0.0}, RS_Vector{5.0, 1e-14}, RS_Vector{10.0, 0.0}}}}};
    CHECK(transformedSources[1].m_controlPoints[1].distanceTo({5.0, 7.25}) < 1e-12);
    for (std::size_t sourceIndex = 0; sourceIndex < transformedSources.size(); ++sourceIndex) {
        for (const double scale : {1e-8, 1.0, 1e8}) {
            CAPTURE(sourceIndex, scale);
            auto controlPoints = transformedSources[sourceIndex].m_controlPoints;
            for (RS_Vector& point : controlPoints) {
                point.x *= scale;
                point.y *= scale;
            }
            const LC_ParabolaData data{controlPoints};
            const LC_Parabola parabola{nullptr, data};
            REQUIRE(data.isValid());
            const auto source = LC_OffsetSourceGeometry::capture(parabola);
            REQUIRE(source);
            CHECK(source->kind() == LC_OffsetSourceGeometry::Kind::Parabola);

            const EvalFn exactCurve = evaluator(parabola);
            for (const double normalizedDistance : {0.05, 0.25}) {
                const double distance = normalizedDistance * scale;
                for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                    CAPTURE(normalizedDistance, distance, side);
                    const LC_CurveOffsetGeometryResult result = offsetToSide(parabola, side, distance);
                    const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, distance);
                    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                    CHECK_FALSE(result.branches.empty());
                    CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
                }
            }
        }
    }
}

namespace {
void checkScaledParabolaNormals(const LC_ParabolaData& data, double scale) {
    REQUIRE(data.isValid());
    const LC_Parabola source{nullptr, data};
    const auto typedSource = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(typedSource);
    CHECK(typedSource->kind() == LC_OffsetSourceGeometry::Kind::Parabola);

    const EvalFn exactCurve = evaluator(source);
    for (const double normalizedDistance : {0.05, 0.25}) {
        const double distance = normalizedDistance * scale;
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(normalizedDistance, distance, side);
            const auto result = offsetToSide(source, side, distance);
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
        }
    }
}

template<typename Spline>
void checkDirectSplineOffset(const Spline& source, LC_CurveOffsetSide side, double distance) {
    const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
    const auto result = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(side, distance), options,
        LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    CHECK(maxDeviation(result, evaluator(source)) <=
          options.tolerance.requestedGeometry);
}
} // namespace

TEST_CASE("Large-origin scaled parabola offsets retain exact normals", "[curve-offset][direct][parabola][oracle][precision]") {
    constexpr double scale = 1e4;
    const RS_Vector origin{1e6, -2e6};
    const LC_ParabolaData data{{origin, origin + RS_Vector{5.0 * scale, 10.0 * scale}, origin + RS_Vector{10.0 * scale, 0.0}}};
    checkScaledParabolaNormals(data, scale);
}

TEST_CASE("Translated small-scale parabola offsets retain exact normals", "[curve-offset][direct][parabola][oracle][precision]") {
    constexpr double scale = 1e-3;
    const RS_Vector origin{10.0, -20.0};
    const LC_ParabolaData data{{origin, origin + RS_Vector{5.0 * scale, 10.0 * scale}, origin + RS_Vector{10.0 * scale, 0.0}}};
    checkScaledParabolaNormals(data, scale);
}

TEST_CASE("Small parabola at a large origin retains exact offset normals",
          "[curve-offset][direct][parabola][oracle][precision]") {
    constexpr double scale = 1e-2;
    const RS_Vector origin{1e6, -2e6};
    const LC_ParabolaData data{{origin,
        origin + RS_Vector{5.0 * scale, 10.0 * scale},
        origin + RS_Vector{10.0 * scale, 0.0}}};
    checkScaledParabolaNormals(data, scale);
}

TEST_CASE("Rotated small parabola at a large origin retains exact offset normals",
          "[curve-offset][direct][parabola][oracle][precision][transform]") {
    constexpr double scale = 1e-2;
    const double angle = 0.6435011087932844;
    const RS_Vector origin{1e6, -2e6};
    const auto transform = [origin, angle, scale](const RS_Vector& point) {
        return origin + (point * scale).rotated(angle);
    };
    const LC_ParabolaData data{{transform({0.0, 0.0}), transform({5.0, 10.0}), transform({10.0, 0.0})}};
    checkScaledParabolaNormals(data, scale);
}

TEST_CASE("Reversed parabola traversal retains exact offset normals",
          "[curve-offset][direct][parabola][oracle][reversed]") {
    const RS_Vector origin{2.0, -3.0};
    const LC_ParabolaData data{{origin + RS_Vector{10.0, 0.0}, origin + RS_Vector{5.0, 10.0}, origin}};
    REQUIRE(data.isValid());
    const LC_Parabola source{nullptr, data};
    const auto typedSource = LC_OffsetSourceGeometry::capture(source);
    REQUIRE(typedSource);
    CHECK(typedSource->kind() == LC_OffsetSourceGeometry::Kind::Parabola);

    const EvalFn exactCurve = evaluator(source);
    for (const double distance : {0.05, 0.25}) {
        const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            const auto result = offsetToSide(source, side, distance);
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            CHECK(maxDeviation(result, exactCurve) <= options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Orienting polyline children preserves the input header checks",
          "[curve-offset][trim][polyline][exact]") {
    RS_Polyline source;
    source.addVertex({0, 0});
    source.addVertex({10, 0});
    source.addVertex({10, 10});
    source.endPolyline();
    const auto options = LC_CurveOffset::makeOffsetOptions(source, 1.0);
    SECTION("inconsistent endpoint") { source.setEndpoint({100, 100}); }
    SECTION("nonplanar start") { source.setStartpoint({0, 0, 1}); }
    const auto result = LC_CurveOffsetInternal::createTrimmedPolylines(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0),
        options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == LC_CurveOffsetStatus::InvalidSource);
    CHECK(result.entities.empty());
}

TEST_CASE("Exact offsets validate projection metadata before copying children",
          "[curve-offset][trim][polyline][exact][provenance]") {
    RS_Polyline source;
    source.addVertex({0, 0}, 1.0);
    source.addVertex({4, 0});
    source.endPolyline();
    auto* arc = source.entityAt(0);
    REQUIRE(arc);
    bool supported = false;
    SECTION("projected conic") {
        arc->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS")});
    }
    SECTION("malformed application name") {
        arc->setDrwExtData({std::make_shared<DRW_Variant>(1001, 42)});
    }
    SECTION("unrelated application data") {
        arc->setDrwExtData({std::make_shared<DRW_Variant>(1001, "CUSTOM_APP"),
                            std::make_shared<DRW_Variant>(1000, "LibreCAD_CONIC_OCS")});
        supported = true;
    }
    CHECK(LC_OffsetSourceGeometry::capture(source).has_value() == supported);
    const auto result = LC_CurveOffsetInternal::createTrimmedPolylines(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1),
        LC_CurveOffset::makeOffsetOptions(source, 1), LC_CurveOffset::makeDirectSourceBudget());
    CHECK(result.status == (supported ? LC_CurveOffsetStatus::Ok : LC_CurveOffsetStatus::InvalidSource));
    CHECK(result.entities.size() == (supported ? 1u : 0u));
}

TEST_CASE("Two-child rings admit both joints but reject retracing arcs",
          "[curve-offset][trim][polyline][exact][bulge]") {
    RS_Polyline source;
    double closingBulge = 0.0;
    SECTION("diameter and semicircle") { closingBulge = 0.0; }
    SECTION("lens") { closingBulge = 0.5; }
    SECTION("semicircle traversed twice") { closingBulge = -1.0; }
    const bool lens = closingBulge > 0.0;
    const bool retraced = closingBulge < 0.0;
    source.addVertex({0, 0}, lens ? 0.5 : 1.0);
    source.addVertex({4, 0}, closingBulge);
    source.setClosed(true);
    source.endPolyline();
    CHECK(LC_OffsetSourceGeometry::capture(source).has_value() == !retraced);

    const auto result = LC_CurveOffsetInternal::createTrimmedPolylines(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5),
        LC_CurveOffset::makeOffsetOptions(source, 0.5), LC_CurveOffset::makeDirectSourceBudget());
    if (retraced) {
        CHECK(result.status == LC_CurveOffsetStatus::InvalidSource);
        CHECK(result.entities.empty());
        return;
    }
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    const auto* offset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
    REQUIRE(offset);
    REQUIRE(offset->isClosed());
    const auto chain = storedSegments(*offset);
    REQUIRE(chain.size() == 2);
    CHECK(std::count_if(chain.begin(), chain.end(), [](const auto& segment) { return segment.arc; }) ==
          (lens ? 2 : 1));
    // Intersect the inset supports. The lens has two circles of radius 2
    // about (2, ±1.5), the semicircle has radius 1.5 and a chord at y = -0.5.
    const double halfChord = std::sqrt(lens ? 1.75 : 2.0);
    for (const auto& segment : chain) {
        CHECK(std::abs(segment.a.x - 2.0) == Approx(halfChord).margin(1e-8));
        CHECK(segment.a.y == Approx(lens ? 0.0 : -0.5).margin(1e-8));
        if (segment.arc) CHECK(segment.radius == Approx(lens ? 2.0 : 1.5));
    }
    CHECK(chain[0].b.distanceTo(chain[1].a) < 1e-8);
    CHECK(chain[1].b.distanceTo(chain[0].a) < 1e-8);
    CHECK(signedArea(chain) > 0.0);
}

TEST_CASE("Trimmed tangent lines and opposite bulges survive a DXF round trip",
          "[curve-offset][trim][polyline][exact][bulge][dxf]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    RS_Polyline source;
    source.addVertex({-4, 4});
    source.addVertex({-4, 0}, 1.0);
    source.addVertex({4, 0}, -1.0);
    source.addVertex({12, 0});
    source.addVertex({12, -4});
    source.endPolyline();
    const auto request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 0.5);
    const auto options = LC_CurveOffset::makeOffsetOptions(source, 0.5);
    const auto budget = LC_CurveOffset::makeDirectSourceBudget();
    const auto ordinary = LC_CurveOffset::createEntities(source, request, options, budget);
    REQUIRE(ordinary.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(ordinary.entities.size() == 1);
    CHECK(dynamic_cast<const RS_Spline*>(ordinary.entities.front().get()) != nullptr);

    auto result = LC_CurveOffsetInternal::createTrimmedPolylines(source, request, options, budget);
    REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.entities.size() == 1);
    auto* offset = dynamic_cast<RS_Polyline*>(result.entities.front().get());
    REQUIRE(offset);
    CHECK(offset->getParent() == nullptr);

    const auto checkChain = [](const RS_Polyline& polyline) {
        CHECK_FALSE(polyline.isClosed());
        const auto segments = storedSegments(polyline);
        REQUIRE(segments.size() == 4);
        const RS_Vector ends[]{{-3.5, 4}, {-3.5, 0}, {3.5, 0}, {12.5, 0}, {12.5, -4}};
        CHECK(polyline.getStartpoint().distanceTo(ends[0]) < 1e-8);
        CHECK(polyline.getEndpoint().distanceTo(ends[4]) < 1e-8);
        CHECK(polyline.getMin().distanceTo({-3.5, -4}) < 1e-8);
        CHECK(polyline.getMax().distanceTo({12.5, 4.5}) < 1e-8);
        for (std::size_t i = 0; i < segments.size(); ++i) {
            CAPTURE(i);
            CHECK(polyline.entityAt(static_cast<int>(i))->getParent() == &polyline);
            CHECK(segments[i].a.distanceTo(ends[i]) < 1e-8);
            CHECK(segments[i].b.distanceTo(ends[i + 1]) < 1e-8);
            CHECK(segments[i].arc == (i == 1 || i == 2));
        }
        CHECK(segments[1].centre.distanceTo({0, 0}) < 1e-8);
        CHECK(segments[1].radius == Approx(3.5));
        CHECK(segments[1].sweep == Approx(M_PI));
        CHECK(segments[2].centre.distanceTo({8, 0}) < 1e-8);
        CHECK(segments[2].radius == Approx(4.5));
        CHECK(segments[2].sweep == Approx(-M_PI));
    };
    checkChain(*offset);

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("offset.dxf"));
    RS_Graphic original;
    offset->setParent(&original);
    offset->setLayer(original.getActiveLayer());
    original.addEntity(result.entities.front().release());
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(original, path, RS2::FormatDXFRW));
    RS_Graphic imported;
    RS_FilterDXFRW reader;
    REQUIRE(reader.fileImport(imported, path, RS2::FormatDXFRW));
    REQUIRE(imported.count() == 1);
    const auto* restored = dynamic_cast<const RS_Polyline*>(imported.entityAt(0));
    REQUIRE(restored);
    checkChain(*restored);
}

TEST_CASE("Exact offsets preserve directed major sweeps and never reflect a collapsed radius",
          "[curve-offset][trim][polyline][exact][bulge][major]") {
    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        RS_Polyline source;
        source.addVertex({reverse ? 10.0 : 0.0, 0}, reverse ? -2.0 : 2.0);
        source.addVertex({reverse ? 0.0 : 10.0, 0});
        source.endPolyline();
        const auto inset = [&](double d) {
            const auto side = reverse ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left;
            return LC_CurveOffsetInternal::createTrimmedPolylines(
                source, LC_CurveOffset::makeSideRequest(side, d), LC_CurveOffset::makeOffsetOptions(source, d),
                LC_CurveOffset::makeDirectSourceBudget());
        };
        const auto result = inset(0.5);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(result.entities.size() == 1);
        const auto* offset = dynamic_cast<const RS_Polyline*>(result.entities.front().get());
        REQUIRE(offset);
        const auto segments = storedSegments(*offset);
        REQUIRE(segments.size() == 1);
        const auto& arc = segments.front();
        REQUIRE(arc.arc);
        CHECK(arc.centre.distanceTo({5, -3.75}) < 1e-8);
        CHECK(arc.radius == Approx(5.75));
        CHECK(arc.a.distanceTo({reverse ? 9.6 : 0.4, -0.3}) < 1e-8);
        CHECK(arc.b.distanceTo({reverse ? 0.4 : 9.6, -0.3}) < 1e-8);
        CHECK(std::tan(arc.sweep / 4.0) == Approx(reverse ? -2.0 : 2.0));
        CHECK(inset(6.25).entities.empty());
        CHECK(inset(7.0).entities.empty());
    }
}

TEST_CASE("Mixed-bulge polyline offsets stay at exact distance from its line and arc segments",
          "[curve-offset][direct][polyline][bulge][oracle]") {
    RS_Polyline source;
    source.addVertex({0, 0}, 0.2);
    source.addVertex({8, 0}, -0.2);
    source.addVertex({8, 6});
    source.addVertex({0, 6});
    source.setClosed(true);
    source.endPolyline();
    const auto sourceSegments = orientedSegments(source);
    REQUIRE(sourceSegments.size() == 4);
    CHECK(sourceSegments[0].arc);
    CHECK(sourceSegments[1].arc);
    std::vector<double> sourceBreaks{0.0};
    for (const auto& segment : sourceSegments) {
        sourceBreaks.push_back(sourceBreaks.back() +
            (segment.arc ? std::abs(segment.sweep) : segment.length()));
    }

    for (const double distance : {0.25, 0.5}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());
            CHECK(result.signedDistance ==
                  (side == LC_CurveOffsetSide::Left ? distance : -distance));

            for (const auto& branch : result.branches) {
                REQUIRE_FALSE(branch.cubicPieces.empty());
                for (const auto& piece : branch.cubicPieces) {
                    if (piece.provenance.arcCentre.valid) {
                        for (int sample = 0; sample <= 37; ++sample) {
                            const RS_Vector point = bezierAt(piece.bezier, sample / 37.0);
                            CHECK(std::abs(point.distanceTo(piece.provenance.arcCentre) - distance) <=
                                  2.0 * options.tolerance.requestedGeometry);
                        }
                        continue;
                    }
                    for (int sample = 0; sample <= 37; ++sample) {
                        if (sample == 0 || sample == 37) continue;
                        const double fraction = sample / 37.0;
                        const double parameter = piece.provenance.sourceT0 + fraction *
                            (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                        std::size_t segmentIndex = 0;
                        while (segmentIndex + 1 < sourceSegments.size() &&
                               parameter >= sourceBreaks[segmentIndex + 1]) {
                            ++segmentIndex;
                        }
                        REQUIRE(parameter >= sourceBreaks[segmentIndex]);
                        REQUIRE(parameter <= sourceBreaks[segmentIndex + 1]);
                        const auto& segment = sourceSegments[segmentIndex];
                        const double local = (parameter - sourceBreaks[segmentIndex]) /
                            (sourceBreaks[segmentIndex + 1] - sourceBreaks[segmentIndex]);
                        RS_Vector tangent;
                        if (segment.arc) {
                            const double angle = segment.startAngle + segment.sweep * local;
                            const double direction = std::copysign(1.0, segment.sweep);
                            tangent = {-std::sin(angle) * direction, std::cos(angle) * direction};
                        } else {
                            tangent = (segment.b - segment.a) / segment.length();
                        }
                        const RS_Vector exact = segment.pointAt(local) +
                            RS_Vector{-tangent.y, tangent.x} * piece.provenance.signedDistance;
                        CHECK(bezierAt(piece.bezier, fraction).distanceTo(exact) <=
                              options.tolerance.requestedGeometry);
                    }
                }
            }
        }
    }
}

TEST_CASE("Open arc-line polylines follow exact normals across tangent and corner joins",
          "[curve-offset][direct][polyline][open][oracle]") {
    const auto verifyProfile = [](const double bulge, const double scale = 1.0, const RS_Vector& translation = RS_Vector{0.0, 0.0}) {
        RS_Polyline source;
        source.addVertex(translation, bulge);
        source.addVertex(translation + RS_Vector{2.0 * scale, 0.0});
        source.addVertex(translation + RS_Vector{2.0 * scale, 2.0 * scale});
        source.endPolyline();
        const auto sourceSegments = orientedSegments(source);
        REQUIRE(sourceSegments.size() == 2);
        REQUIRE(sourceSegments[0].arc);
        CHECK_FALSE(sourceSegments[1].arc);
        CHECK_FALSE(source.isClosed());

        std::vector<double> sourceBreaks{0.0};
        for (const auto& segment : sourceSegments) {
            sourceBreaks.push_back(sourceBreaks.back() + (segment.arc ? std::abs(segment.sweep) : segment.length()));
        }

        for (const double unitDistance : {0.1, 0.25}) {
            const double distance = unitDistance * scale;
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
                CAPTURE(bulge, scale, translation, distance, side);
                const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                const auto result = LC_CurveOffset::buildDirectBranches(source, LC_CurveOffset::makeSideRequest(side, distance), options,
                                                                        LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                if (bulge == 0.2 && distance == 0.1 && side == LC_CurveOffsetSide::Left) {
                    CHECK(result.branches.size() == 2);
                }
                const double expectedDistance = side == LC_CurveOffsetSide::Left ? distance : -distance;
                const auto exactOffset = [expectedDistance](const LC_OffsetSegment& segment, const double local) {
                    RS_Vector tangent;
                    if (segment.arc) {
                        const double angle = segment.startAngle + segment.sweep * local;
                        const double direction = std::copysign(1.0, segment.sweep);
                        tangent = {-std::sin(angle) * direction, std::cos(angle) * direction};
                    }
                    else {
                        tangent = (segment.b - segment.a) / segment.length();
                    }
                    return segment.pointAt(local) + RS_Vector{-tangent.y, tangent.x} * expectedDistance;
                };
                bool hasStart = false;
                bool hasEnd = false;

                for (const auto& branch : result.branches) {
                    REQUIRE_FALSE(branch.cubicPieces.empty());
                    for (const RS_Vector endpoint : {branch.cubicPieces.front().bezier[0], branch.cubicPieces.back().bezier[3]}) {
                        hasStart = hasStart ||
                            endpoint.distanceTo(exactOffset(sourceSegments.front(), 0.0)) <= options.tolerance.requestedGeometry;
                        hasEnd =
                            hasEnd || endpoint.distanceTo(exactOffset(sourceSegments.back(), 1.0)) <= options.tolerance.requestedGeometry;
                    }

                    for (const auto& piece : branch.cubicPieces) {
                        if (piece.provenance.arcCentre.valid) {
                            for (int sample = 0; sample <= 37; ++sample) {
                                const RS_Vector point = bezierAt(piece.bezier, sample / 37.0);
                                CHECK(std::abs(point.distanceTo(piece.provenance.arcCentre) - distance) <=
                                      2.0 * options.tolerance.requestedGeometry);
                            }
                            continue;
                        }

                        for (int sample = 1; sample < 37; ++sample) {
                            const double fraction = sample / 37.0;
                            const double parameter =
                                piece.provenance.sourceT0 + fraction * (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                            const std::size_t segmentIndex = parameter < sourceBreaks[1] ? 0 : 1;
                            const auto& segment = sourceSegments[segmentIndex];
                            const double local =
                                (parameter - sourceBreaks[segmentIndex]) / (sourceBreaks[segmentIndex + 1] - sourceBreaks[segmentIndex]);
                            CHECK(bezierAt(piece.bezier, fraction).distanceTo(exactOffset(segment, local)) <=
                                  options.tolerance.requestedGeometry);
                        }
                    }
                }
                CHECK(hasStart);
                CHECK(hasEnd);
            }
        }
    };
    verifyProfile(1.0);
    verifyProfile(0.2);
    verifyProfile(2.0);
    verifyProfile(0.2, 1e-3, {10.0, -20.0});
    verifyProfile(0.2, 1e-2, {10.0, -20.0});
    verifyProfile(0.2, 1e4, {1e6, -2e6});
    verifyProfile(2.0, 1e4, {1e6, -2e6});
}

TEST_CASE("High-segment open polylines follow exact segment normals",
          "[curve-offset][direct][polyline][segment-count][oracle]") {
    const auto verifyProfile = [](const unsigned profileKind) {
        RS_Polyline source;
        constexpr unsigned segmentCount = 256;
        for (unsigned i = 0; i <= segmentCount; ++i) {
            const double x = 0.1 * static_cast<double>(i);
            double y = 0.02 * x;
            if (profileKind == 1 && x > 6.4) y += 0.1 * (x - 6.4);
            if (profileKind == 2) y = 0.15 * std::sin(0.3 * x) + 0.02 * x;
            if (profileKind == 3) y = 0.001 * x * x;
            source.addVertex({x, y});
        }
        source.endPolyline();
        CHECK_FALSE(source.isClosed());

        const auto sourceSegments = orientedSegments(source);
        REQUIRE(sourceSegments.size() == segmentCount);
        std::vector<double> sourceBreaks{0.0};
        for (const auto& segment : sourceSegments) {
            REQUIRE_FALSE(segment.arc);
            sourceBreaks.push_back(sourceBreaks.back() + segment.length());
        }

        for (const double distance : {0.02, 0.05}) {
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(profileKind, distance, side);
                const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance), options,
                    LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double signedDistance = side == LC_CurveOffsetSide::Left ? distance : -distance;

                for (const auto& branch : result.branches) {
                    REQUIRE_FALSE(branch.cubicPieces.empty());
                    for (const auto& piece : branch.cubicPieces) {
                        if (piece.provenance.arcCentre.valid) {
                            for (int sample = 0; sample <= 9; ++sample) {
                                const RS_Vector point = bezierAt(piece.bezier, sample / 9.0);
                                CHECK(std::abs(point.distanceTo(piece.provenance.arcCentre) - distance) <=
                                      2.0 * options.tolerance.requestedGeometry);
                            }
                            continue;
                        }

                        for (int sample = 1; sample < 9; ++sample) {
                            const double fraction = sample / 9.0;
                            const double parameter = piece.provenance.sourceT0 + fraction *
                                (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                            const auto sampleUpper = std::upper_bound(sourceBreaks.begin(),
                                                                      sourceBreaks.end(), parameter);
                            REQUIRE(sampleUpper != sourceBreaks.begin());
                            const std::size_t sampleIndex = std::min(sourceSegments.size() - 1,
                                static_cast<std::size_t>(sampleUpper - sourceBreaks.begin() - 1));
                            const auto& sourceSegment = sourceSegments[sampleIndex];
                            const double local = std::clamp((parameter - sourceBreaks[sampleIndex]) /
                                (sourceBreaks[sampleIndex + 1] - sourceBreaks[sampleIndex]), 0.0, 1.0);
                            const RS_Vector tangent = (sourceSegment.b - sourceSegment.a) /
                                                      sourceSegment.length();
                            const RS_Vector normal{-tangent.y, tangent.x};
                            const RS_Vector exact = sourceSegment.pointAt(local) +
                                                    normal * signedDistance;
                            CHECK(bezierAt(piece.bezier, fraction).distanceTo(exact) <=
                                  options.tolerance.requestedGeometry);
                        }
                    }
                }
            }
        }
    };
    verifyProfile(0);
    verifyProfile(1);
    verifyProfile(2);
    verifyProfile(3);
}

TEST_CASE("Major and minor bulge offsets follow exact segment normals", "[curve-offset][direct][polyline][bulge][major][oracle]") {
    RS_Polyline source;
    source.addVertex({0, 0}, 2.0);
    source.addVertex({10, 0}, -0.2);
    source.addVertex({10, 10});
    source.addVertex({0, 10});
    source.setClosed(true);
    source.endPolyline();
    const auto sourceSegments = orientedSegments(source);
    REQUIRE(sourceSegments.size() == 4);
    REQUIRE(sourceSegments[0].arc);
    REQUIRE(sourceSegments[1].arc);
    CHECK(std::abs(sourceSegments[0].sweep) > M_PI);
    CHECK(std::abs(sourceSegments[1].sweep) < M_PI);
    CHECK(sourceSegments[0].sweep > 0.0);
    CHECK(sourceSegments[1].sweep < 0.0);

    std::vector<double> sourceBreaks{0.0};
    for (const auto& segment : sourceSegments) {
        sourceBreaks.push_back(sourceBreaks.back() +
            (segment.arc ? std::abs(segment.sweep) : segment.length()));
    }

    for (const double distance : {0.25, 0.5}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            const auto options = LC_CurveOffset::makeDirectOptions(source, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE_FALSE(result.branches.empty());

            for (const auto& branch : result.branches) {
                REQUIRE_FALSE(branch.cubicPieces.empty());
                for (const auto& piece : branch.cubicPieces) {
                    if (piece.provenance.arcCentre.valid) {
                        for (int sample = 0; sample <= 37; ++sample) {
                            const RS_Vector point = bezierAt(piece.bezier, sample / 37.0);
                            CHECK(std::abs(point.distanceTo(piece.provenance.arcCentre) - distance) <=
                                  2.0 * options.tolerance.requestedGeometry);
                        }
                        continue;
                    }
                    for (int sample = 1; sample < 37; ++sample) {
                        const double fraction = sample / 37.0;
                        const double parameter = piece.provenance.sourceT0 + fraction *
                            (piece.provenance.sourceT1 - piece.provenance.sourceT0);
                        std::size_t segmentIndex = 0;
                        while (segmentIndex + 1 < sourceSegments.size() &&
                               parameter >= sourceBreaks[segmentIndex + 1]) {
                            ++segmentIndex;
                        }
                        REQUIRE(parameter >= sourceBreaks[segmentIndex]);
                        REQUIRE(parameter <= sourceBreaks[segmentIndex + 1]);
                        const auto& segment = sourceSegments[segmentIndex];
                        const double local = (parameter - sourceBreaks[segmentIndex]) /
                            (sourceBreaks[segmentIndex + 1] - sourceBreaks[segmentIndex]);
                        RS_Vector tangent;
                        if (segment.arc) {
                            const double angle = segment.startAngle + segment.sweep * local;
                            const double direction = std::copysign(1.0, segment.sweep);
                            tangent = {-std::sin(angle) * direction, std::cos(angle) * direction};
                        } else {
                            tangent = (segment.b - segment.a) / segment.length();
                        }
                        const RS_Vector exact = segment.pointAt(local) +
                            RS_Vector{-tangent.y, tangent.x} * piece.provenance.signedDistance;
                        CHECK(bezierAt(piece.bezier, fraction).distanceTo(exact) <=
                              options.tolerance.requestedGeometry);
                    }
                }
            }
        }
    }
}

TEST_CASE("Tangent-constrained rational and polynomial splines follow their exact offset normals",
          "[curve-offset][direct][spline][tangents][oracle]") {
    RS_Spline polynomial{nullptr, RS_SplineData{3, false}};
    REQUIRE(polynomial.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    REQUIRE(polynomial.fitTangentsMatchCurve());

    RS_SplineData rationalData{3, false};
    rationalData.controlPoints = {{0, 0}, {2, 3}, {6, 4}, {9, 0}};
    rationalData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    rationalData.weights = {1.0, 0.75, 0.8, 1.0};
    RS_Spline rational{nullptr, rationalData};
    rational.getData().fitTangentsConstrained = true;
    rational.getData().fitTolerance = 1e-2;
    rational.getData().fitStartTangent = {2, 3};
    rational.getData().fitEndTangent = {3, -4};
    for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(rational.tryEvaluateJet(parameter,
            parameter == 1.0 ? LC_CurveEvaluationSide::Left
                             : LC_CurveEvaluationSide::Right, jet));
        rational.getData().fitPoints.push_back(jet.point);
    }
    REQUIRE(rational.fitTangentsMatchCurve());

    const std::array<const RS_Spline*, 2> sources{&polynomial, &rational};
    for (std::size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
        const RS_Spline& source = *sources[sourceIndex];
        for (const double distance : {0.125, 0.5}) {
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(sourceIndex, distance, side);
                checkDirectSplineOffset(source, side, distance);
            }
        }
    }
}

TEST_CASE("Tangent-constrained spline-points follow their exact offset normals",
          "[curve-offset][direct][spline-points][tangents][oracle]") {
    LC_SplinePointsData data{false, false};
    data.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = 1e-10;
    LC_SplinePoints source{nullptr, data};
    const double endParameter = static_cast<double>(source.getSegmentCount());
    LC_CurveJet start;
    LC_CurveJet end;
    REQUIRE(source.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, start));
    REQUIRE(source.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left, end));
    source.getData().fitStartTangent = start.first;
    source.getData().fitEndTangent = end.first;
    REQUIRE(source.fitTangentsMatchCurve());

    for (const double distance : {0.125, 0.5}) {
        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            CAPTURE(distance, side);
            checkDirectSplineOffset(source, side, distance);
        }
    }
}

TEST_CASE("Clamped rational degree-four through degree-six splines follow exact offset normals",
          "[curve-offset][direct][spline][high-degree][rational][oracle]") {
    for (const std::size_t degree : {4U, 5U, 6U}) {
        std::vector<RS_Vector> controls;
        std::vector<double> weights;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            controls.emplace_back(4.0 * t, 2.0 * t * (1.0 - t));
            weights.push_back(0.75 + 0.5 * t);
        }
        std::vector<double> knots(degree + 1, 0.0);
        knots.insert(knots.end(), degree + 1, 1.0);
        const RS_Spline source = makeSpline(degree, controls, knots, weights);
        CAPTURE(degree);
        REQUIRE(source.validate());

        for (const double distance : {0.05, 0.2}) {
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(distance, side);
                checkDirectSplineOffset(source, side, distance);
            }
        }
    }
}

TEST_CASE("Multi-span rational degree-four through degree-six splines follow exact offset normals",
          "[curve-offset][direct][spline][high-degree][repeated-knot][oracle]") {
    for (const std::size_t degree : {4U, 5U, 6U}) {
        const std::size_t count = degree + 4;
        std::vector<RS_Vector> controls;
        std::vector<double> weights;
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(count - 1);
            controls.emplace_back(8.0 * t,
                2.5 * t * (1.0 - t) * (1.0 + 0.15 * (2.0 * t - 1.0)));
            weights.push_back(0.6 + 0.9 * t);
        }
        std::vector<double> knots(degree + 1, 0.0);
        knots.insert(knots.end(), {0.35, 0.65, 0.65});
        knots.insert(knots.end(), degree + 1, 1.0);
        const RS_Spline source = makeSpline(degree, controls, knots, weights);
        CAPTURE(degree);
        REQUIRE(source.validate());

        for (const double distance : {0.05, 0.15}) {
            for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                                   LC_CurveOffsetSide::Right}) {
                CAPTURE(distance, side);
                checkDirectSplineOffset(source, side, distance);
            }
        }
    }
}

TEST_CASE("Degree-multiplicity rational spline joins remain bounded on both offset sides",
          "[curve-offset][direct][spline][high-degree][corner][oracle]") {
    for (const std::size_t degree : {4U, 5U, 6U}) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 2.0 * std::sin(M_PI * t));
            data.weights.push_back(0.75 + 0.25 * t);
        }
        for (std::size_t i = 1; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 + 4.0 * t, 2.0 * std::sin(M_PI * t));
            data.weights.push_back(1.0 + 0.25 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree, 0.5);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        const RS_Spline source{nullptr, data};
        CAPTURE(degree);
        REQUIRE(source.validate());
        LC_CurveJet leftJoin;
        LC_CurveJet rightJoin;
        REQUIRE(source.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Left, leftJoin));
        REQUIRE(source.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Right, rightJoin));
        CHECK(leftJoin.point.distanceTo(rightJoin.point) <= 1e-12);
        CHECK(leftJoin.first.normalized().distanceTo(rightJoin.first.normalized()) > 0.1);

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                               LC_CurveOffsetSide::Right}) {
            const double distance = 0.1;
            CAPTURE(side, distance);
            checkDirectSplineOffset(source, side, distance);
        }
    }
}

TEST_CASE("Closed periodic cubic splines follow exact offset normals at their seam",
          "[curve-offset][direct][spline][periodic][oracle]") {
    RS_Spline source{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{40, -10},
                                   RS_Vector{60, 30}, RS_Vector{20, 50},
                                   RS_Vector{-15, 25}}) {
        source.addControlPoint(point);
    }
    source.setClosed(true);
    REQUIRE(source.validate());
    double first = 0.0;
    double last = 0.0;
    REQUIRE(source.getParameterDomain(first, last));
    REQUIRE(last > first);

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left,
                                           LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        const double distance = 0.2;
        checkDirectSplineOffset(source, side, distance);
    }
}

TEST_CASE("A hyperbola is offset along its exact curve on either branch and either side",
          "[curve-offset][hyperbola]") {
    // a = |(4, 2)| = 4.47, b = 0.6 a = 2.68: the radius of curvature is smallest
    // at the vertex, b^2 / a = 1.61, so both distances stay short of it
    for (const bool reversed : {false, true}) {
        const LC_HyperbolaData data{RS_Vector{5.0, -3.0}, RS_Vector{4.0, 2.0}, 0.6, -1.2, 1.5, reversed};
        const LC_Hyperbola hyperbola(nullptr, data);
        REQUIRE(hyperbola.isValid());
        REQUIRE(LC_CurveOffset::isSupportedSource(hyperbola));
        // the evaluator above is the entity's own curve
        LC_CurveJet jet;
        REQUIRE(hyperbolaEvaluator(data)(0.4, LC_CurveEvaluationSide::Interior, jet));
        CHECK(jet.point.distanceTo(hyperbola.getPoint(0.4, reversed)) < 1e-12);

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double distance : {0.3, 1.0}) {
                INFO("reversed " << reversed << " side " << static_cast<int>(side) << " distance " << distance);
                const LC_CurveOffsetGeometryResult result = offsetToSide(hyperbola, side, distance);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(hyperbola, distance);
                CHECK(maxDeviation(result, hyperbolaEvaluator(data)) <= options.tolerance.requestedGeometry);
                // one branch from end to end: a smooth, convex source has no corners or cusps
                CHECK(result.branches.size() == 1);
            }
        }
    }
}

TEST_CASE("A rotated hyperbola with a wide bounded interval follows exact offset normals",
          "[curve-offset][direct][hyperbola][oracle]") {
    const LC_HyperbolaData data{RS_Vector{12.0, -7.0}, RS_Vector{3.0, 1.0}, 1.2, -2.0, 1.8, false};
    const LC_Hyperbola hyperbola{nullptr, data};
    REQUIRE(hyperbola.isValid());
    REQUIRE(LC_CurveOffset::isSupportedSource(hyperbola));

    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        CAPTURE(side);
        for (const double distance : {0.25, 1.0}) {
            CAPTURE(distance);
            const auto options = LC_CurveOffset::makeDirectOptions(hyperbola, distance);
            const auto result = LC_CurveOffset::buildDirectBranches(
                hyperbola, LC_CurveOffset::makeSideRequest(side, distance), options,
                LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.branches.size() == 1);
            CHECK(maxDeviation(result, hyperbolaEvaluator(data)) <= options.tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("Hyperbola offset normals hold across eccentricity, branch, and reversed bounds",
          "[curve-offset][direct][hyperbola][oracle][variants]") {
    const std::array<LC_HyperbolaData, 4> profiles{{
        LC_HyperbolaData{{350.0, -275.0}, {17.32050807568877, 10.0}, 0.2, -1.4, 1.8, true},
        LC_HyperbolaData{{-5.0, 9.0}, {6.128355544951824, -5.142300877492315}, 1.5, 1.7, -1.9, false},
        LC_HyperbolaData{{-2.0, 6.0}, {3.5 * std::cos(-0.58), 3.5 * std::sin(-0.58)},
                         0.6, -1.1, 0.9, false},
        LC_HyperbolaData{{9.0, -7.0}, {8.0 * std::cos(0.23), 8.0 * std::sin(0.23)},
                         0.4, -1.1, 0.9, true},
    }};

    for (const LC_HyperbolaData& data : profiles) {
        const LC_Hyperbola hyperbola{nullptr, data};
        REQUIRE(hyperbola.isValid());
        REQUIRE(LC_CurveOffset::isSupportedSource(hyperbola));
        const double vertexRadius = data.majorP.magnitude() * data.ratio * data.ratio;

        for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            CAPTURE(data.ratio, data.reversed, data.angle1, data.angle2, side);
            for (const double fraction : {0.05, 0.2}) {
                const double distance = fraction * vertexRadius;
                CAPTURE(distance);
                const auto options = LC_CurveOffset::makeDirectOptions(hyperbola, distance);
                const auto result = LC_CurveOffset::buildDirectBranches(hyperbola, LC_CurveOffset::makeSideRequest(side, distance), options,
                                                                        LC_CurveOffset::makeDirectSourceBudget());
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE(result.branches.size() == 1);
                CHECK(maxDeviation(result, hyperbolaEvaluator(data)) <= options.tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("Thin bounded hyperbola offsets retain exact geometry at the vertex "
          "curvature boundary",
          "[curve-offset][direct][hyperbola][oracle][cusp][variants]") {
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> intervalHalfWidths{{0.4, 0.8}};
  for (const double ratio : ratios) {
    const double semiMajor = 10.0;
    const double vertexRadius = semiMajor * ratio * ratio;
    for (const bool oppositeBranch : {false, true}) {
      for (const bool reverseBounds : {false, true}) {
        for (const double halfWidth : intervalHalfWidths) {
          const LC_HyperbolaData data{
              RS_Vector{23.0, -17.0},
              RS_Vector{semiMajor * std::cos(0.37), semiMajor * std::sin(0.37)},
              ratio,
              reverseBounds ? halfWidth : -halfWidth,
              reverseBounds ? -halfWidth : halfWidth,
              oppositeBranch};
          const LC_Hyperbola source{nullptr, data};
          REQUIRE(source.isValid());
          CAPTURE(ratio, halfWidth, oppositeBranch, reverseBounds,
                  vertexRadius);

          for (const LC_CurveOffsetSide side :
               {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
            for (const double fraction : {0.5, 1.0, 1.5}) {
              const double distance = fraction * vertexRadius;
              CAPTURE(side, fraction, distance);
              const auto options =
                  LC_CurveOffset::makeDirectOptions(source, distance);
              const auto result = LC_CurveOffset::buildDirectBranches(
                  source, LC_CurveOffset::makeSideRequest(side, distance),
                  options, LC_CurveOffset::makeDirectSourceBudget());
              REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
              REQUIRE_FALSE(result.branches.empty());
              const double cuspJoinTolerance =
                  fraction == 1.0 ? options.tolerance.nodeMerge : 0.0;
              CHECK(maxDeviation(result, hyperbolaEvaluator(data),
                                 cuspJoinTolerance) <=
                    options.tolerance.requestedGeometry);
            }
          }
        }
      }
    }
  }
}

TEST_CASE("Hyperbola cusp offsets retain exact normals at translated origins",
          "[curve-offset][direct][hyperbola][oracle][cusp][large-origin]") {
  const std::array<RS_Vector, 4> origins{{{23.0, -17.0},
                                          {1e6, -1e6},
                                          {1e9, -2e9},
                                          {1e12, -2e12}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<double, 2> halfWidths{{0.4, 0.8}};
  constexpr double baseSemiMajor = 10.0;
  constexpr double rotation = 0.37;
  for (const RS_Vector &origin : origins) {
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    // Keep the origin/feature ratio comparable while respecting the numeric
    // floor.
    const double semiMajor = veryHighOrigin ? 2e4 : baseSemiMajor;
    for (const double ratio : ratios) {
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const bool reverseBounds : {false, true}) {
          for (const double halfWidth : halfWidths) {
            const LC_HyperbolaData data{
                origin,
                RS_Vector{semiMajor * std::cos(rotation),
                          semiMajor * std::sin(rotation)},
                ratio,
                reverseBounds ? halfWidth : -halfWidth,
                reverseBounds ? -halfWidth : halfWidth,
                oppositeBranch};
            const LC_Hyperbola source{nullptr, data};
            REQUIRE(source.isValid());
            CAPTURE(origin.x, origin.y, ratio, oppositeBranch, reverseBounds,
                    halfWidth);

            const double ulpX = std::max(
                std::abs(
                    std::nextafter(origin.x,
                                   std::numeric_limits<double>::infinity()) -
                    origin.x),
                std::abs(
                    origin.x -
                    std::nextafter(origin.x,
                                   -std::numeric_limits<double>::infinity())));
            const double ulpY = std::max(
                std::abs(
                    std::nextafter(origin.y,
                                   std::numeric_limits<double>::infinity()) -
                    origin.y),
                std::abs(
                    origin.y -
                    std::nextafter(origin.y,
                                   -std::numeric_limits<double>::infinity())));

            for (const LC_CurveOffsetSide side :
                 {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
              for (const double fraction : {0.5, 1.0, 1.5}) {
                const double distance = fraction * vertexRadius;
                CAPTURE(side, fraction, distance);
                const bool largeOrigin =
                    std::abs(origin.x) > 1e8 || std::abs(origin.y) > 1e8;
                const double requestedTolerance = veryHighOrigin ? 0.05
                                                  : largeOrigin  ? 1e-4
                                                                 : 0.0;
                const auto options = LC_CurveOffset::makeDirectOptions(
                    source, distance, requestedTolerance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                INFO("status="
                     << static_cast<int>(result.status) << " optionTolerance="
                     << options.tolerance.requestedGeometry
                     << " observed=" << result.maxObservedError << " certified="
                     << result.maxCertifiedError << " diagnostics="
                     << static_cast<int>(result.intersectionDiagnostics.stage)
                     << "/"
                     << static_cast<int>(
                            result.intersectionDiagnostics.failureSite));
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double worldResolution = 4.0 * std::hypot(ulpX, ulpY);
                const double allowedDeviation = std::max(
                    options.tolerance.requestedGeometry, worldResolution);
                const double cuspJoinTolerance =
                    fraction == 1.0 ? options.tolerance.nodeMerge : 0.0;
                CHECK(maxDeviation(result, hyperbolaEvaluator(data),
                                   cuspJoinTolerance) <= allowedDeviation);
              }
            }
          }
        }
      }
    }
  }
}

TEST_CASE("Asymmetric hyperbola cusp offsets retain exact normals",
          "[curve-offset][direct][hyperbola][oracle][cusp][asymmetric]") {
  const std::array<RS_Vector, 4> origins{
      {{23.0, -17.0}, {1e6, -1e6}, {1e9, -2e9}, {1e12, -2e12}}};
  constexpr std::array<double, 5> ratios{{0.01, 0.05, 0.2, 0.5, 1.0}};
  constexpr std::array<std::pair<double, double>, 4> intervals{
      {{-0.4, 0.8}, {-0.8, 0.4}, {0.0, 0.8}, {-0.8, 0.0}}};
  constexpr double rotation = 0.37;
  for (const RS_Vector &origin : origins) {
    const bool veryHighOrigin =
        std::abs(origin.x) > 1e11 || std::abs(origin.y) > 1e11;
    const double semiMajor = veryHighOrigin ? 2e4 : 10.0;
    for (const double ratio : ratios) {
      const double vertexRadius = semiMajor * ratio * ratio;
      for (const bool oppositeBranch : {false, true}) {
        for (const auto &[intervalStart, intervalEnd] : intervals) {
          for (const bool reverseBounds : {false, true}) {
            const LC_HyperbolaData data{
                origin,
                RS_Vector{semiMajor * std::cos(rotation),
                          semiMajor * std::sin(rotation)},
                ratio,
                reverseBounds ? intervalEnd : intervalStart,
                reverseBounds ? intervalStart : intervalEnd,
                oppositeBranch};
            const LC_Hyperbola source{nullptr, data};
            REQUIRE(source.isValid());
            CAPTURE(origin.x, origin.y, ratio, intervalStart, intervalEnd,
                    oppositeBranch, reverseBounds);
            const double ulpX = std::max(
                std::abs(
                    std::nextafter(origin.x,
                                   std::numeric_limits<double>::infinity()) -
                    origin.x),
                std::abs(
                    origin.x -
                    std::nextafter(origin.x,
                                   -std::numeric_limits<double>::infinity())));
            const double ulpY = std::max(
                std::abs(
                    std::nextafter(origin.y,
                                   std::numeric_limits<double>::infinity()) -
                    origin.y),
                std::abs(
                    origin.y -
                    std::nextafter(origin.y,
                                   -std::numeric_limits<double>::infinity())));
            for (const LC_CurveOffsetSide side :
                 {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
              for (const double fraction : {0.5, 1.0, 1.5}) {
                const double distance = fraction * vertexRadius;
                CAPTURE(side, fraction, distance);
                const bool largeOrigin =
                    std::abs(origin.x) > 1e8 || std::abs(origin.y) > 1e8;
                const double requestedTolerance = veryHighOrigin ? 0.05
                                                  : largeOrigin  ? 1e-4
                                                                 : 0.0;
                const auto options = LC_CurveOffset::makeDirectOptions(
                    source, distance, requestedTolerance);
                const auto result = LC_CurveOffset::buildDirectBranches(
                    source, LC_CurveOffset::makeSideRequest(side, distance),
                    options, LC_CurveOffset::makeDirectSourceBudget());
                INFO("status=" << static_cast<int>(result.status)
                               << " observed=" << result.maxObservedError
                               << " certified=" << result.maxCertifiedError);
                REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
                REQUIRE_FALSE(result.branches.empty());
                const double worldResolution = 4.0 * std::hypot(ulpX, ulpY);
                const double allowedDeviation = std::max(
                    options.tolerance.requestedGeometry, worldResolution);
                const double cuspJoinTolerance =
                    fraction == 1.0 ? options.tolerance.nodeMerge : 0.0;
                CHECK(maxDeviation(result, hyperbolaEvaluator(data),
                                   cuspJoinTolerance) <= allowedDeviation);
              }
            }
          }
        }
      }
    }
  }
}

TEST_CASE("A hyperbola whose ends run backwards is offset all the same", "[curve-offset][hyperbola]") {
    // grip edits, DXF imports and reversing a hyperbola all leave angle1 > angle2
    const LC_HyperbolaData forwards{RS_Vector{5.0, -3.0}, RS_Vector{4.0, 2.0}, 0.6, -1.2, 1.5, false};
    LC_HyperbolaData backwards = forwards;
    std::swap(backwards.angle1, backwards.angle2);
    const LC_Hyperbola hyperbola(nullptr, backwards);
    REQUIRE(hyperbola.isValid());
    REQUIRE(LC_CurveOffset::isSupportedSource(hyperbola));
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        INFO("side " << static_cast<int>(side));
        const LC_CurveOffsetGeometryResult result = offsetToSide(hyperbola, side, 1.0);
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        const LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(hyperbola, 1.0);
        CHECK(maxDeviation(result, hyperbolaEvaluator(forwards)) <= options.tolerance.requestedGeometry);
        REQUIRE(result.branches.size() == 1);
        // it runs from end to end: the offsets of both ends are on it
        const LC_OffsetBranch& branch = result.branches.front();
        const RS_Vector first = branch.cubicPieces.front().bezier[0];
        const RS_Vector last = branch.cubicPieces.back().bezier[3];
        for (const double t : {-1.2, 1.5}) {
            const RS_Vector end = hyperbola.getPoint(t, false);
            CHECK(std::min(first.distanceTo(end), last.distanceTo(end)) == Catch::Approx(1.0).margin(1e-6));
        }
    }
}

TEST_CASE("A hyperbola past its vertex's radius of curvature is trimmed", "[curve-offset][hyperbola]") {
    const LC_HyperbolaData data{RS_Vector{0.0, 0.0}, RS_Vector{3.0, 0.0}, 1.0, -1.5, 1.5, false};
    const LC_Hyperbola hyperbola(nullptr, data);
    // a = b = 3: radius of curvature 3 at the vertex (3, 0); towards the focus at
    // (4.24, 0) an offset by 4 folds back there, and trimming cuts the fold away
    std::vector<RS_Entity*> towardsFocus = hyperbola.createOffset(RS_Vector{10.0, 0.0}, 4.0);
    std::vector<RS_Entity*> away = hyperbola.createOffset(RS_Vector{0.0, 0.0}, 4.0);
    CHECK_FALSE(towardsFocus.empty());
    CHECK_FALSE(away.empty());
    // nothing of the trimmed offset lies nearer the hyperbola than the distance
    for (RS_Entity* e : towardsFocus) {
        for (int k = 0; k <= 50; ++k) {
            RS_Vector p;
            if (auto* spline = dynamic_cast<RS_Spline*>(e)) {
                double t0 = 0.0;
                double t1 = 0.0;
                REQUIRE(spline->getParameterDomain(t0, t1));
                LC_CurveJet j;
                REQUIRE(spline->tryEvaluateJet(t0 + (t1 - t0) * k / 50.0, LC_CurveEvaluationSide::Interior, j));
                p = j.point;
            }
            else {
                p = e->getStartpoint() + (e->getEndpoint() - e->getStartpoint()) * (k / 50.0);
            }
            // the nearest point of the hyperbola, by a fine search over its parameter
            double nearest = RS_MAXDOUBLE;
            for (int i = 0; i <= 3000; ++i) {
                nearest = std::min(nearest, p.distanceTo(hyperbola.getPoint(-1.5 + 3.0 * i / 3000.0, false)));
            }
            CHECK(nearest > 4.0 - 1e-3);
        }
    }
    for (RS_Entity* e : towardsFocus) {
        delete e;
    }
    for (RS_Entity* e : away) {
        delete e;
    }
}

TEST_CASE("An unbounded hyperbola is not offset", "[curve-offset][hyperbola]") {
    // both angles zero: the whole of both branches, with no ends to offset between
    const LC_Hyperbola hyperbola(nullptr, LC_HyperbolaData{RS_Vector{0.0, 0.0}, RS_Vector{3.0, 0.0}, 1.0});
    REQUIRE(hyperbola.isInfinite());
    CHECK(hyperbola.createOffset(RS_Vector{10.0, 0.0}, 1.0).empty());
    const LC_CurveOffsetGeometryResult result = offsetToSide(hyperbola, LC_CurveOffsetSide::Left, 1.0);
    CHECK(result.status != LC_CurveOffsetStatus::Ok);
}
