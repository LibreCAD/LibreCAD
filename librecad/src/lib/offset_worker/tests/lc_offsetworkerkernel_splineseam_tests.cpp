/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Spline offsets: roots at repeated knots, cusps and periodic seams.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("span-local spline oracle does not infer a root across a repeated knot",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][repeated-knot]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{0, 0}, {1, 3}, {2, -2}, {3, 1}, {4, 4}, {5, -3}, {6, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 2, 3, 3, 3, 3};
    data.weights = {1.0, .8, 1.3, .9, 1.2, .7, 1.0};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{3};
    const SplineOracle repeatedKnot{1};
    bool observedOneSidedSignJump = false;
    double signJumpDistance = 0.0;
    for (const double signedDistance : {.1, .25, .5, 1.0, 2.0, 5.0,
                                        -.1, -.25, -.5, -1.0, -2.0, -5.0}) {
        CAPTURE(signedDistance);
        const SplineOracle step{"1e-24"};
        const SplineOracle leftFactor = oracleOffsetFactor(
            data, repeatedKnot, step, domainStart, domainEnd,
            SplineOracle{signedDistance}, true);
        const SplineOracle rightFactor = oracleOffsetFactor(
            data, repeatedKnot, step, domainStart, domainEnd,
            SplineOracle{signedDistance}, false);
        const SplineOracle leftRefined = oracleOffsetFactor(
            data, repeatedKnot, step / 2, domainStart, domainEnd,
            SplineOracle{signedDistance}, true);
        const SplineOracle rightRefined = oracleOffsetFactor(
            data, repeatedKnot, step / 2, domainStart, domainEnd,
            SplineOracle{signedDistance}, false);
        CHECK(abs(leftFactor - leftRefined) < SplineOracle{"1e-20"});
        CHECK(abs(rightFactor - rightRefined) < SplineOracle{"1e-20"});
        if (leftFactor == 0 || rightFactor == 0 ||
            ((leftFactor < 0) == (rightFactor < 0))) {
            continue;
        }

        observedOneSidedSignJump = true;
        signJumpDistance = signedDistance;
        const std::vector<OracleSplineCusp> candidates =
            oracleOffsetCusps(data, domainStart, domainEnd, signedDistance);
        CHECK(std::none_of(candidates.begin(), candidates.end(), [&](const OracleSplineCusp& cusp) {
            return cusp.parameter == repeatedKnot;
        }));
        for (const OracleSplineCusp& cusp : candidates) {
            const SplineOracle spanStart{data.knotslist[cusp.span]};
            const SplineOracle spanEnd{data.knotslist[cusp.span + 1]};
            CHECK(spanStart < spanEnd);
            CHECK(cusp.parameter >= spanStart);
            CHECK(cusp.parameter <= spanEnd);
        }
    }
    CHECK(observedOneSidedSignJump);

    REQUIRE(observedOneSidedSignJump);
    const SplineOracle jetStep{"1e-24"};
    const auto leftOffsetPoint = oracleOffsetPoint(
        data, repeatedKnot, jetStep, domainStart, domainEnd,
        SplineOracle{signJumpDistance}, true);
    const auto rightOffsetPoint = oracleOffsetPoint(
        data, repeatedKnot, jetStep, domainStart, domainEnd,
        SplineOracle{signJumpDistance}, false);
    const RS_Vector expectedJoinPoint{
        ((leftOffsetPoint.first + rightOffsetPoint.first) / 2).convert_to<double>(),
        ((leftOffsetPoint.second + rightOffsetPoint.second) / 2).convert_to<double>()};
    CHECK(RS_Vector{leftOffsetPoint.first.convert_to<double>(),
                    leftOffsetPoint.second.convert_to<double>()}.distanceTo(
              RS_Vector{rightOffsetPoint.first.convert_to<double>(),
                        rightOffsetPoint.second.convert_to<double>()}) < 1e-8);

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, std::abs(signJumpDistance), 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(
            signJumpDistance > 0.0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
            std::abs(signJumpDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(signJumpDistance, built.status, diagnostics.candidateParameters);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(std::none_of(diagnostics.candidateParameters.begin(),
                       diagnostics.candidateParameters.end(), [&](const double parameter) {
        return std::abs(parameter - repeatedKnot.convert_to<double>()) < 1e-12;
    }));
    CHECK(diagnostics.candidateBoxes.size() == diagnostics.candidateParameters.size());
    const std::vector<double> sourceBreaks = source.getBreakParameters();
    for (const double candidate : diagnostics.candidateParameters) {
        std::vector<const LC_CurveOffsetCuspCandidateBox*> boxes;
        for (const auto& box : diagnostics.candidateBoxes)
            if (box.parameter == candidate) boxes.push_back(&box);
        REQUIRE(boxes.size() == 1);
        const LC_CurveOffsetCuspCandidateBox& box = *boxes.front();
        CHECK(box.span + 1 < sourceBreaks.size());
        CHECK(box.t0 <= candidate);
        CHECK(candidate <= box.t1);
        CHECK(sourceBreaks[box.span] <= box.t0);
        CHECK(box.t1 <= sourceBreaks[box.span + 1]);
    }
    bool productionOwnsRepeatedKnotCusp = false;
    for (const LC_OffsetBranch& branch : built.branches) {
        if (branch.cubicPieces.empty()) continue;
        if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
            productionOwnsRepeatedKnotCusp |=
                branch.cubicPieces.front().bezier.front().distanceTo(expectedJoinPoint) <=
                options->tolerance.requestedGeometry;
        }
        if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
            productionOwnsRepeatedKnotCusp |=
                branch.cubicPieces.back().bezier.back().distanceTo(expectedJoinPoint) <=
                options->tolerance.requestedGeometry;
        }
    }
    CHECK(productionOwnsRepeatedKnotCusp);
}

TEST_CASE("quadratic offset-factor tangency is retained as a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][tangent-root]") {
    RS_SplineData data{2, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-1, 1}, {0, -1}, {1, 1}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights = {1, 1, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle tangentParameter{"0.5"};
    const SplineOracle derivativeStep{"1e-30"};
    const SplineOracle signedDistance{"0.5"};
    const SplineOracle tangentFactor = oracleOffsetFactor(
        data, tangentParameter, derivativeStep, domainStart, domainEnd, signedDistance);
    const SplineOracle leftFactor = oracleOffsetFactor(
        data, tangentParameter - SplineOracle{"1e-10"}, derivativeStep,
        domainStart, domainEnd, signedDistance);
    const SplineOracle rightFactor = oracleOffsetFactor(
        data, tangentParameter + SplineOracle{"1e-10"}, derivativeStep,
        domainStart, domainEnd, signedDistance);
    CHECK(abs(tangentFactor) < SplineOracle{"1e-200"});
    CHECK(leftFactor > 0);
    CHECK(rightFactor > 0);
    CHECK(leftFactor < SplineOracle{"1e-18"});
    CHECK(rightFactor < SplineOracle{"1e-18"});

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, .5, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, .5),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.stallIntervals, diagnostics.candidateParameters);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    CHECK_FALSE(diagnostics.stallIntervals.empty());
    CHECK(diagnostics.candidateBoxes.empty());
    CHECK(std::any_of(diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
                      [](const std::pair<double, double>& interval) {
        return interval.first <= .5 && interval.second >= .5;
    }));

    const auto oraclePoint = oracleOffsetPoint(
        data, tangentParameter, derivativeStep, domainStart, domainEnd, signedDistance);
    const RS_Vector expectedPoint{oraclePoint.first.convert_to<double>(),
                                  oraclePoint.second.convert_to<double>()};
    double nearestOutput = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            const auto& p = piece.bezier;
            for (int sample = 0; sample <= 100; ++sample) {
                const double t = sample / 100.0;
                const double u = 1.0 - t;
                const RS_Vector point = p[0] * (u * u * u) +
                                        p[1] * (3.0 * u * u * t) +
                                        p[2] * (3.0 * u * t * t) +
                                        p[3] * (t * t * t);
                nearestOutput = std::min(nearestOutput, point.distanceTo(expectedPoint));
            }
        }
    }
    CAPTURE(expectedPoint.x, expectedPoint.y, nearestOutput,
            options->tolerance.requestedGeometry);
    CHECK(nearestOutput <= options->tolerance.requestedGeometry);
}

TEST_CASE("simple spline cusp at an interior knot has explicit boundary ownership",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][knot-root]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-1, .25}, {-2.0 / 3.0, 1.0 / 6.0}, {0, -1.0 / 6.0},
                          {2.0 / 3.0, 1.0 / 6.0}, {1, .75}};
    data.knotslist = {0, 0, 0, 0, .5, 1, 1, 1, 1};
    data.weights = {1, 1, 1, 1, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle knot{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle distance{1};
    const SplineOracle leftFactor = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, distance, true);
    const SplineOracle rightFactor = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, distance, false);
    const SplineOracle leftNeighbor = oracleOffsetFactor(
        data, knot - SplineOracle{"1e-8"}, step, domainStart, domainEnd, distance);
    const SplineOracle rightNeighbor = oracleOffsetFactor(
        data, knot + SplineOracle{"1e-8"}, step, domainStart, domainEnd, distance);
    CAPTURE(leftFactor, rightFactor, leftNeighbor, rightNeighbor);
    CHECK(abs(leftFactor) < SplineOracle{"1e-16"});
    CHECK(abs(rightFactor) < SplineOracle{"1e-16"});
    CHECK(leftNeighbor > 0);
    CHECK(rightNeighbor < 0);

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, 1.0, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.candidateParameters,
            diagnostics.candidateBoxes, diagnostics.failureSpan,
            diagnostics.failureT0, diagnostics.failureT1);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const std::vector<double> sourceBreaks = source.getBreakParameters();
    std::vector<const LC_CurveOffsetCuspCandidateBox*> knotBoxes;
    for (const auto& box : diagnostics.candidateBoxes) {
        if (std::abs(box.parameter - .5) < 1e-8)
            knotBoxes.push_back(&box);
    }
    REQUIRE_FALSE(knotBoxes.empty());
    for (const auto* box : knotBoxes) {
        CHECK(box->t0 <= box->parameter);
        CHECK(box->parameter <= box->t1);
        CHECK(box->span + 1 < sourceBreaks.size());
        CHECK(sourceBreaks[box->span] <= box->t0);
        CHECK(box->t1 <= sourceBreaks[box->span + 1]);
        CHECK((box->span == 0 || box->span == 1));
    }

    const auto leftPoint = oracleOffsetPoint(
        data, knot, step, domainStart, domainEnd, distance, true);
    const auto rightPoint = oracleOffsetPoint(
        data, knot, step, domainStart, domainEnd, distance, false);
    const RS_Vector expectedPoint{
        ((leftPoint.first + rightPoint.first) / 2).convert_to<double>(),
        ((leftPoint.second + rightPoint.second) / 2).convert_to<double>()};
    bool representedByEndpoint = false;
    for (const LC_OffsetBranch& branch : built.branches) {
        if (branch.cubicPieces.empty()) continue;
        if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
            representedByEndpoint |= branch.cubicPieces.front().bezier.front().distanceTo(
                expectedPoint) <= options->tolerance.requestedGeometry;
        if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
            representedByEndpoint |= branch.cubicPieces.back().bezier.back().distanceTo(
                expectedPoint) <= options->tolerance.requestedGeometry;
    }
    CHECK(representedByEndpoint);
}

TEST_CASE("periodic spline seam curvature is checked with both one-sided owners",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][seam-root]") {
    RS_Spline periodic{nullptr, RS_SplineData{3, false}};
    const std::vector<RS_Vector> controls{
        {0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}};
    for (const RS_Vector& point : controls)
        periodic.addControlPoint(point);
    periodic.setKnotVector({0, 0, 0, 0, .5, 2, 3, 3, 3, 3});
    REQUIRE(periodic.validate());
    periodic.setClosed(true);
    RS_Spline source{nullptr, periodic.getData()};
    REQUIRE(source.validate());
    const RS_SplineData data = source.getData();

    double domainStartValue = 0.0;
    double domainEndValue = 0.0;
    REQUIRE(source.getParameterDomain(domainStartValue, domainEndValue));
    const SplineOracle domainStart{domainStartValue};
    const SplineOracle domainEnd{domainEndValue};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, domainEnd, step, domainStart, domainEnd, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, domainStart, step, domainStart, domainEnd, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    CAPTURE(domainStartValue, domainEndValue, curvatureLeft, curvatureRight);
    REQUIRE(curvatureLeft > 0);
    REQUIRE(curvatureRight > 0);
    CHECK(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-15"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    REQUIRE(std::isfinite(signedDistance));
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft = oracleOffsetFactor(
        data, domainEnd, step, domainStart, domainEnd, distance, true);
    const SplineOracle seamRight = oracleOffsetFactor(
        data, domainStart, step, domainStart, domainEnd, distance, false);
    CHECK(abs(seamLeft) < SplineOracle{"1e-12"});
    CHECK(abs(seamRight) < SplineOracle{"1e-12"});
    const SplineOracle beforeSeam = oracleOffsetFactor(
        data, domainEnd - SplineOracle{"1e-8"}, step,
        domainStart, domainEnd, distance);
    const SplineOracle afterSeam = oracleOffsetFactor(
        data, domainStart + SplineOracle{"1e-8"}, step,
        domainStart, domainEnd, distance);
    CHECK(beforeSeam != 0);
    CHECK(afterSeam != 0);

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, signedDistance),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.candidateParameters,
            diagnostics.candidateBoxes, diagnostics.stallIntervals,
            diagnostics.unclassifiedBoundaries,
            diagnostics.failureSpan, diagnostics.failureT0, diagnostics.failureT1);
    CHECK(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(diagnostics.complete == (diagnostics.status == LC_CurveOffsetStatus::Ok));

    const std::vector<double> sourceBreaks = source.getBreakParameters();
    bool seamCandidate = false;
    bool seamOwnedByStart = false;
    bool seamOwnedByEnd = false;
    for (const auto& box : diagnostics.candidateBoxes) {
        CHECK(box.t0 <= box.parameter);
        CHECK(box.parameter <= box.t1);
        if (box.span != std::numeric_limits<std::size_t>::max()) {
            CHECK(box.span + 1 < sourceBreaks.size());
            CHECK(sourceBreaks[box.span] <= box.t0);
            CHECK(box.t1 <= sourceBreaks[box.span + 1]);
            const bool ownsStart = box.span == 0 &&
                box.t0 <= domainStartValue && box.t1 >= domainStartValue;
            const bool ownsEnd = box.span + 2 == sourceBreaks.size() &&
                box.t0 <= domainEndValue && box.t1 >= domainEndValue;
            CHECK((ownsStart || ownsEnd ||
                   (box.t0 > domainStartValue && box.t1 < domainEndValue)));
            if (std::abs(box.parameter - domainStartValue) < 1e-6 ||
                std::abs(box.parameter - domainEndValue) < 1e-6) {
                seamCandidate = true;
                seamOwnedByStart |= ownsStart;
                seamOwnedByEnd |= ownsEnd;
            }
        }
    }
    const bool seamStall = std::any_of(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double>& interval) {
            return (interval.first <= domainStartValue && interval.second >= domainStartValue) ||
                   (interval.first <= domainEndValue && interval.second >= domainEndValue);
        });
    const auto unclassifiedSeam = std::find_if(
        diagnostics.unclassifiedBoundaries.begin(),
        diagnostics.unclassifiedBoundaries.end(), [&](const auto& boundary) {
            return std::abs(boundary.parameter - domainStartValue) < 1e-7 ||
                   std::abs(boundary.parameter - domainEndValue) < 1e-7;
        });
    const bool seamUnclassified =
        unclassifiedSeam != diagnostics.unclassifiedBoundaries.end();
    CHECK((seamCandidate || seamStall || seamUnclassified));
    if (seamUnclassified) {
        CHECK(std::abs(unclassifiedSeam->leftFactor) <=
              unclassifiedSeam->leftRoundoffBound);
        CHECK(std::abs(unclassifiedSeam->rightFactor) <=
              unclassifiedSeam->rightRoundoffBound);
    }
    if (seamCandidate) CHECK((seamOwnedByStart || seamOwnedByEnd));

    const auto startPoint = oracleOffsetPoint(
        data, domainStart, step, domainStart, domainEnd, distance, false);
    const auto endPoint = oracleOffsetPoint(
        data, domainEnd, step, domainStart, domainEnd, distance, true);
    const RS_Vector expectedPoint{
        ((startPoint.first + endPoint.first) / 2).convert_to<double>(),
        ((startPoint.second + endPoint.second) / 2).convert_to<double>()};
    double nearestOutput = std::numeric_limits<double>::infinity();
    double nearestBranchEndpoint = std::numeric_limits<double>::infinity();
    double nearestCuspEndpoint = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        if (!branch.cubicPieces.empty()) {
            const RS_Vector& start = branch.cubicPieces.front().bezier.front();
            const RS_Vector& end = branch.cubicPieces.back().bezier.back();
            nearestBranchEndpoint = std::min(
                nearestBranchEndpoint,
                std::min(start.distanceTo(expectedPoint), end.distanceTo(expectedPoint)));
            if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
                nearestCuspEndpoint = std::min(nearestCuspEndpoint,
                                               start.distanceTo(expectedPoint));
            }
            if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
                nearestCuspEndpoint = std::min(nearestCuspEndpoint,
                                               end.distanceTo(expectedPoint));
            }
        }
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            const auto& p = piece.bezier;
            for (int sample = 0; sample <= 100; ++sample) {
                const double t = sample / 100.0;
                const double u = 1.0 - t;
                const RS_Vector point = p[0] * (u * u * u) +
                                        p[1] * (3.0 * u * u * t) +
                                        p[2] * (3.0 * u * t * t) +
                                        p[3] * (t * t * t);
                nearestOutput = std::min(nearestOutput, point.distanceTo(expectedPoint));
            }
        }
    }
    CAPTURE(expectedPoint.x, expectedPoint.y, nearestOutput,
            nearestBranchEndpoint, nearestCuspEndpoint,
            options->tolerance.requestedGeometry, beforeSeam, afterSeam);
    CHECK(nearestOutput <= options->tolerance.requestedGeometry);
    if (seamCandidate) {
        CHECK(nearestCuspEndpoint <= options->tolerance.requestedGeometry);
    }
    if (seamStall) {
        CHECK(nearestBranchEndpoint <= options->tolerance.requestedGeometry);
    }
    if (seamUnclassified) {
        CHECK(nearestOutput <= options->tolerance.requestedGeometry);
    }
}

TEST_CASE("periodic rational seam roots map across weight profiles",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root]") {
  const std::array<std::vector<double>, 2> weightProfiles{
      {{1, .8, 1.2, 1.5}, {1, .7, 1.4, 1.1}}};
  for (const auto &weights : weightProfiles) {
    CAPTURE(weights);
    RS_Spline base{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector &point : {RS_Vector{0, 0}, RS_Vector{30, -15},
                                   RS_Vector{55, 15}, RS_Vector{15, 35}})
      base.addControlPoint(point);
    base.setKnotVector({0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(base.validate());
    base.setClosed(true);
    RS_SplineData data = base.getData();
    data.weights = weights;
    data.weights.insert(data.weights.end(), weights.begin(),
                        weights.begin() + data.degree);
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    REQUIRE(source.isClosed());

    double startValue = 0.0;
    double endValue = 0.0;
    REQUIRE(source.getParameterDomain(startValue, endValue));
    const SplineOracle start{startValue};
    const SplineOracle end{endValue};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft =
        oracleOffsetFactor(data, end, step, start, end, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, start, step, start, end, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft =
        oracleOffsetFactor(data, end, step, start, end, distance, true);
    const SplineOracle seamRight =
        oracleOffsetFactor(data, start, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        data, end - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        data, start + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(startValue, endValue, signedDistance, seamLeft, seamRight, before,
            after);
    CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
    CHECK(abs(seamRight) < SplineOracle{"1e-8"});
    CHECK(before != 0);
    CHECK(after != 0);
    CHECK((before < 0) != (after < 0));

    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data},
                                               signedDistance, 1e-4, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage,
            diagnostics.candidateParameters, diagnostics.candidateBoxes,
            diagnostics.stallIntervals, diagnostics.failingRunExtent,
            options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);

    const std::vector<double> sourceBreaks = source.getBreakParameters();
    REQUIRE(sourceBreaks.size() >= 2);
    bool seamCandidate = false;
    bool seamOwnedByStart = false;
    bool seamOwnedByEnd = false;
    for (const LC_CurveOffsetCuspCandidateBox &box :
         diagnostics.candidateBoxes) {
      if (box.span == std::numeric_limits<std::size_t>::max())
        continue;
      CHECK(box.span + 1 < sourceBreaks.size());
      CHECK(sourceBreaks[box.span] <= box.t0);
      CHECK(box.t1 <= sourceBreaks[box.span + 1]);
      CHECK(box.t0 <= box.parameter);
      CHECK(box.parameter <= box.t1);
      const bool atStart = std::abs(box.parameter - startValue) < 1e-6;
      const bool atEnd = std::abs(box.parameter - endValue) < 1e-6;
      if (!atStart && !atEnd)
        continue;
      seamCandidate = true;
      seamOwnedByStart |= atStart && box.span == 0 && box.t0 <= startValue &&
                          box.t1 >= startValue;
      const double parameterRoundoff = 64.0 * std::numeric_limits<double>::epsilon() *
          std::max({1.0, std::abs(startValue), std::abs(endValue)});
      seamOwnedByEnd |= atEnd && box.span + 2 == sourceBreaks.size() &&
                        box.t0 <= endValue + parameterRoundoff &&
                        box.t1 >= endValue - parameterRoundoff;
    }
    const bool seamStall = std::any_of(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double> &interval) {
          return (interval.first <= startValue &&
                  interval.second >= startValue) ||
                 (interval.first <= endValue && interval.second >= endValue);
        });
    CHECK(seamCandidate);
    CHECK_FALSE(seamStall);
    CHECK((seamOwnedByStart || seamOwnedByEnd));

    const auto startPoint =
        oracleOffsetPoint(data, start, step, start, end, distance);
    const auto endPoint =
        oracleOffsetPoint(data, end, step, start, end, distance, true);
    const RS_Vector expected{
        ((startPoint.first + endPoint.first) / 2).convert_to<double>(),
        ((startPoint.second + endPoint.second) / 2).convert_to<double>()};
    const auto nearestEndpoint = [&](const RS_Vector &point) {
      double nearest = std::numeric_limits<double>::infinity();
      for (const LC_OffsetBranch &branch : built.branches) {
        for (const LC_OffsetCubicPiece &piece : branch.cubicPieces) {
          nearest = std::min(nearest,
                             std::min(piece.bezier.front().distanceTo(point),
                                      piece.bezier.back().distanceTo(point)));
        }
      }
      return nearest;
    };
    const double seamEndpointError = nearestEndpoint(expected);
    CAPTURE(expected.x, expected.y, seamEndpointError,
            options->tolerance.requestedGeometry);
    CHECK(seamEndpointError <= options->tolerance.requestedGeometry);
    for (const auto &stall : diagnostics.stallIntervals) {
      for (const double parameter : {stall.first, stall.second}) {
        const auto point =
            oracleOffsetPoint(data, SplineOracle{parameter}, step, start, end,
                              distance, parameter == endValue);
        const RS_Vector stallEndpoint{point.first.convert_to<double>(),
                                      point.second.convert_to<double>()};
        const double error = nearestEndpoint(stallEndpoint);
        CAPTURE(parameter, stallEndpoint.x, stallEndpoint.y, error,
                options->tolerance.requestedGeometry);
        CHECK(error <= options->tolerance.requestedGeometry);
      }
    }
  }
}

TEST_CASE("periodic rational seam tangent root maps to a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][even-root]") {
    RS_Spline base{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{10, 0},
                                   RS_Vector{10, 10}, RS_Vector{0, 10}})
        base.addControlPoint(point);
    base.setKnotVector({0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(base.validate());
    base.setClosed(true);
    RS_SplineData data = base.getData();
    data.weights.assign(data.controlPoints.size(), 1.0);
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    REQUIRE(source.isClosed());

    double startValue = 0.0;
    double endValue = 0.0;
    REQUIRE(source.getParameterDomain(startValue, endValue));
    const SplineOracle start{startValue};
    const SplineOracle end{endValue};
    const SplineOracle step{"1e-24"};
    const auto startPoint = evaluateSplineOracle(data, start);
    const auto endPoint = evaluateSplineOracle(data, end);
    CHECK(sqrt((startPoint.first - endPoint.first) *
                   (startPoint.first - endPoint.first) +
               (startPoint.second - endPoint.second) *
                   (startPoint.second - endPoint.second)) <
          SplineOracle{"1e-12"});
    const SplineOracle startStep =
        oracleStencilStep(data, start, step, false, true, 2);
    const SplineOracle endStep =
        oracleStencilStep(data, end, step, true, false, 2);
    const auto startOne = evaluateSplineOracle(data, start + startStep);
    const auto startTwo = evaluateSplineOracle(data, start + 2 * startStep);
    const auto endOne = evaluateSplineOracle(data, end - endStep);
    const auto endTwo = evaluateSplineOracle(data, end - 2 * endStep);
    const SplineOracle startDx =
        (-3 * startPoint.first + 4 * startOne.first - startTwo.first) /
        (2 * startStep);
    const SplineOracle startDy =
        (-3 * startPoint.second + 4 * startOne.second - startTwo.second) /
        (2 * startStep);
    const SplineOracle endDx =
        (3 * endPoint.first - 4 * endOne.first + endTwo.first) /
        (2 * endStep);
    const SplineOracle endDy =
        (3 * endPoint.second - 4 * endOne.second + endTwo.second) /
        (2 * endStep);
    CHECK(sqrt((startDx - endDx) * (startDx - endDx) +
               (startDy - endDy) * (startDy - endDy)) < SplineOracle{"1e-8"});

    const SplineOracle unitLeft = oracleOffsetFactor(
        data, end, step, start, end, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, start, step, start, end, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    CAPTURE(curvatureLeft, curvatureRight);
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft =
        oracleOffsetFactor(data, end, step, start, end, distance, true);
    const SplineOracle seamRight =
        oracleOffsetFactor(data, start, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        data, end - SplineOracle{"1e-6"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        data, start + SplineOracle{"1e-6"}, step, start, end, distance);
    CAPTURE(signedDistance, seamLeft, seamRight, before, after);
    CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
    CHECK(abs(seamRight) < SplineOracle{"1e-8"});
    CHECK(before != 0);
    CHECK(after != 0);
    CHECK((before < 0) == (after < 0));

    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data},
                                               signedDistance, 1e-4, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.stallIntervals,
            diagnostics.candidateParameters, diagnostics.candidateBoxes,
            diagnostics.failureStage, diagnostics.failureSpan,
            diagnostics.failureT0, diagnostics.failureT1);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const bool seamCandidate = std::any_of(
        diagnostics.candidateParameters.begin(),
        diagnostics.candidateParameters.end(), [&](double parameter) {
          return std::abs(parameter - startValue) < 1e-8 ||
                 std::abs(parameter - endValue) < 1e-8;
        });
    const bool seamStall = std::any_of(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double>& interval) {
          return (interval.first <= startValue && interval.second >= startValue) ||
                 (interval.first <= endValue && interval.second >= endValue);
        });
    CHECK((seamStall != seamCandidate));
    const std::vector<double> sourceBreaks = source.getBreakParameters();
    if (seamCandidate) {
        bool ownedByFirstSpan = false;
        bool ownedByLastSpan = false;
        for (const LC_CurveOffsetCuspCandidateBox& box : diagnostics.candidateBoxes) {
            if (std::abs(box.parameter - startValue) < 1e-8) {
                REQUIRE(box.span != std::numeric_limits<std::size_t>::max());
                REQUIRE(box.span + 1 < sourceBreaks.size());
                CHECK(box.span == 0);
                CHECK(box.t0 <= startValue);
                CHECK(box.t1 >= startValue);
                ownedByFirstSpan = true;
            }
            if (std::abs(box.parameter - endValue) < 1e-8) {
                REQUIRE(box.span != std::numeric_limits<std::size_t>::max());
                REQUIRE(box.span + 1 < sourceBreaks.size());
                CHECK(box.span + 2 == sourceBreaks.size());
                CHECK(box.t0 <= endValue);
                CHECK(box.t1 >= endValue);
                ownedByLastSpan = true;
            }
        }
        CHECK((ownedByFirstSpan || ownedByLastSpan));
    }

    const auto seamOffsetStart =
        oracleOffsetPoint(data, start, step, start, end, distance);
    const auto seamOffsetEnd =
        oracleOffsetPoint(data, end, step, start, end, distance, true);
    const RS_Vector expected{
        ((seamOffsetStart.first + seamOffsetEnd.first) / 2).convert_to<double>(),
        ((seamOffsetStart.second + seamOffsetEnd.second) / 2).convert_to<double>()};
    double nearestEndpoint = std::numeric_limits<double>::infinity();
    double nearestCuspEndpoint = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            nearestEndpoint = std::min(
                nearestEndpoint,
                std::min(piece.bezier.front().distanceTo(expected),
                         piece.bezier.back().distanceTo(expected)));
            if (branch.startEnd == LC_OffsetBranchEnd::Cusp &&
                !branch.cubicPieces.empty())
                nearestCuspEndpoint = std::min(
                    nearestCuspEndpoint,
                    branch.cubicPieces.front().bezier.front().distanceTo(expected));
            if (branch.endEnd == LC_OffsetBranchEnd::Cusp &&
                !branch.cubicPieces.empty())
                nearestCuspEndpoint = std::min(
                    nearestCuspEndpoint,
                    branch.cubicPieces.back().bezier.back().distanceTo(expected));
        }
    }
    CAPTURE(expected.x, expected.y, nearestEndpoint,
            options->tolerance.requestedGeometry, seamCandidate, seamStall);
    CHECK(nearestEndpoint <= options->tolerance.requestedGeometry);
    if (seamCandidate)
        CHECK(nearestCuspEndpoint <= options->tolerance.requestedGeometry);
    if (seamStall) {
        for (const auto& interval : diagnostics.stallIntervals) {
            const bool ownsStart = interval.first <= startValue &&
                                   interval.second >= startValue;
            const bool ownsEnd = interval.first <= endValue &&
                                 interval.second >= endValue;
            if (!ownsStart && !ownsEnd)
                continue;
            for (const double parameter : {interval.first, interval.second}) {
                const auto stallPoint = oracleOffsetPoint(
                    data, SplineOracle{parameter}, step, start, end, distance,
                    parameter == endValue);
                const RS_Vector expectedStall{
                    stallPoint.first.convert_to<double>(),
                    stallPoint.second.convert_to<double>()};
                double stallEndpointError =
                    std::numeric_limits<double>::infinity();
                for (const LC_OffsetBranch& branch : built.branches) {
                    for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                        stallEndpointError = std::min(
                            stallEndpointError,
                            std::min(piece.bezier.front().distanceTo(expectedStall),
                                     piece.bezier.back().distanceTo(expectedStall)));
                    }
                }
                CAPTURE(parameter, stallEndpointError);
                CHECK(stallEndpointError <= options->tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("higher-degree periodic spline seam roots map to output",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][even-root][degree-limit]") {
    for (const auto [degree, weightProfile] : {
             std::pair{4, 0}, std::pair{4, 1}, std::pair{5, 0},
             std::pair{4, 2}, std::pair{5, 1}, std::pair{5, 2},
             std::pair{6, 0}, std::pair{6, 1}, std::pair{6, 2}}) {
        RS_Spline base{nullptr, RS_SplineData{degree, false}};
        const int controlCount = degree + 1;
        std::vector<RS_Vector> basePoints;
        for (int i = 0; i < controlCount; ++i) {
            const double angle = 2.0 * M_PI * i / controlCount;
            const RS_Vector point{10.0 * std::cos(angle), 10.0 * std::sin(angle)};
            basePoints.push_back(point);
            base.addControlPoint(point);
        }
        std::vector<double> knots(static_cast<std::size_t>(degree + 1), 0.0);
        knots.insert(knots.end(), static_cast<std::size_t>(degree + 1), 1.0);
        base.setKnotVector(knots);
        REQUIRE(base.validate());
        base.setClosed(true);
        RS_SplineData data = base.getData();
        data.weights.assign(data.controlPoints.size(), 1.0);
        if (weightProfile == 1) {
            const std::vector<double> weights = degree == 4
                ? std::vector<double>{1.0, 1.3, .8, .8, 1.3}
                : degree == 5
                    ? std::vector<double>{1.0, 1.3, .8, 1.5, .8, 1.3}
                    : std::vector<double>{1.0, 1.3, .8, 1.5, 1.5, .8, 1.3};
            REQUIRE(weights.size() == basePoints.size());
            for (std::size_t i = 0; i < data.controlPoints.size(); ++i) {
                const auto original = std::find_if(
                    basePoints.begin(), basePoints.end(), [&](const RS_Vector& point) {
                        return point.distanceTo(data.controlPoints[i]) < 1e-12;
                    });
                REQUIRE(original != basePoints.end());
                data.weights[i] = weights[static_cast<std::size_t>(
                    std::distance(basePoints.begin(), original))];
            }
        }
        if (weightProfile == 2) {
            const std::vector<double> weights = degree == 4
                ? std::vector<double>{1.0, 2.5, .35, .35, 2.5}
                : degree == 5
                    ? std::vector<double>{1.0, 2.5, .35, 1.8, .35, 2.5}
                    : std::vector<double>{1.0, 2.5, .35, 1.8, 1.8, .35, 2.5};
            REQUIRE(weights.size() == basePoints.size());
            for (std::size_t i = 0; i < data.controlPoints.size(); ++i) {
                const auto original = std::find_if(
                    basePoints.begin(), basePoints.end(), [&](const RS_Vector& point) {
                        return point.distanceTo(data.controlPoints[i]) < 1e-12;
                    });
                REQUIRE(original != basePoints.end());
                data.weights[i] = weights[static_cast<std::size_t>(
                    std::distance(basePoints.begin(), original))];
            }
        }
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        REQUIRE(source.isClosed());

        double startValue = 0.0;
        double endValue = 0.0;
        REQUIRE(source.getParameterDomain(startValue, endValue));
        const SplineOracle start{startValue};
        const SplineOracle end{endValue};
        const SplineOracle step{"1e-24"};
        const SplineOracle unitLeft = oracleOffsetFactor(
            data, end, step, start, end, SplineOracle{1}, true);
        const SplineOracle unitRight = oracleOffsetFactor(
            data, start, step, start, end, SplineOracle{1}, false);
        const SplineOracle curvatureLeft = 1 - unitLeft;
        const SplineOracle curvatureRight = 1 - unitRight;
        CAPTURE(degree, weightProfile, curvatureLeft, curvatureRight);
        REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
        REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
        const double signedDistance =
            (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
        const SplineOracle distance{signedDistance};
        const auto oracleCandidates =
            oracleOffsetCusps(data, start, end, signedDistance);
        std::vector<double> oracleCandidateParameters;
        oracleCandidateParameters.reserve(oracleCandidates.size());
        for (const auto& candidate : oracleCandidates) {
            oracleCandidateParameters.push_back(candidate.parameter.convert_to<double>());
        }
        const SplineOracle seamLeft = oracleOffsetFactor(
            data, end, step, start, end, distance, true);
        const SplineOracle seamRight = oracleOffsetFactor(
            data, start, step, start, end, distance, false);
        const SplineOracle before = oracleOffsetFactor(
            data, end - SplineOracle{"1e-7"}, step, start, end, distance);
        const SplineOracle after = oracleOffsetFactor(
            data, start + SplineOracle{"1e-7"}, step, start, end, distance);
        CAPTURE(startValue, endValue, weightProfile, signedDistance, seamLeft,
                seamRight, before, after);
        CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
        CHECK(abs(seamRight) < SplineOracle{"1e-8"});
        REQUIRE(before != 0);
        REQUIRE(after != 0);
        if (weightProfile == 0)
            CHECK((before < 0) == (after < 0));
        else
            CHECK((before < 0) != (after < 0));

        const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data},
                                                   signedDistance, 1e-4, false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto built = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(signedDistance > 0
                                                ? LC_CurveOffsetSide::Left
                                                : LC_CurveOffsetSide::Right,
                                            std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(built.status, diagnostics.status, diagnostics.stallIntervals,
                diagnostics.candidateParameters, diagnostics.candidateBoxes,
                oracleCandidateParameters,
                diagnostics.unclassifiedBoundaries,
                diagnostics.failureStage, diagnostics.failureSpan,
                diagnostics.failureT0, diagnostics.failureT1,
                diagnostics.isolationBoxesVisited, diagnostics.failingRunBoxes,
                diagnostics.failingRunSignChanges, diagnostics.failingRunExtent,
                diagnostics.failingRunObserved, options->tolerance.nodeMerge);
        if (degree == 6 && weightProfile == 2) {
            LC_CurveJetBounds leftKnotBounds;
            LC_CurveJetBounds rightKnotBounds;
            REQUIRE(source.tryBoundJetForCusp(2.0 - 1e-6, 2.0,
                                               leftKnotBounds, signedDistance));
            REQUIRE(source.tryBoundJetForCusp(2.0, 2.0 + 1e-6,
                                               rightKnotBounds, signedDistance));
            CAPTURE(leftKnotBounds.rationalCuspRootVariationUpperBound,
                    rightKnotBounds.rationalCuspRootVariationUpperBound,
                    leftKnotBounds.rationalCuspIntervalVariationUpperBound,
                    rightKnotBounds.rationalCuspIntervalVariationUpperBound);
            CHECK(leftKnotBounds.rationalCuspIntervalVariationUpperBound >= 0);
            CHECK(rightKnotBounds.rationalCuspIntervalVariationUpperBound >= 0);
            CHECK(leftKnotBounds.rationalCuspIntervalVariationUpperBound +
                      rightKnotBounds.rationalCuspIntervalVariationUpperBound ==
                  2);
            LC_CurveJetBounds leftInteriorBounds;
            LC_CurveJetBounds rightInteriorBounds;
            REQUIRE(source.tryBoundJetForCusp(2.0 - 1e-6, 2.0 - 5e-7,
                                               leftInteriorBounds, signedDistance));
            REQUIRE(source.tryBoundJetForCusp(2.0 + 5e-7, 2.0 + 1e-6,
                                               rightInteriorBounds, signedDistance));
            const LC_Interval leftInteriorFactor =
                leftInteriorBounds.offsetFactorNumerator(signedDistance);
            const LC_Interval rightInteriorFactor =
                rightInteriorBounds.offsetFactorNumerator(signedDistance);
            CAPTURE(leftInteriorFactor, rightInteriorFactor);
            REQUIRE(leftInteriorFactor.excludesZero());
            REQUIRE(rightInteriorFactor.excludesZero());
            CHECK((leftInteriorFactor.hi() < 0.0) !=
                  (rightInteriorFactor.hi() < 0.0));
            CHECK(built.status == LC_CurveOffsetStatus::Ok);
            CHECK(diagnostics.status == built.status);
            CHECK(diagnostics.complete);
            CHECK_FALSE(built.branches.empty());
            CHECK(std::any_of(oracleCandidateParameters.begin(),
                              oracleCandidateParameters.end(), [](double parameter) {
                                  return std::abs(parameter - 2.0) < 1e-12;
                              }));
            CHECK(std::any_of(diagnostics.candidateParameters.begin(),
                              diagnostics.candidateParameters.end(), [](double parameter) {
                                  return std::abs(parameter - 2.0) < 1e-12;
                              }));
            const req::Request generationRequest{
                token, req::GenerateSource{definition, {}}};
            const auto generationReply =
                LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            CHECK(generated.engineRuns == 1);
            REQUIRE(generated.engineStatus);
            CHECK(*generated.engineStatus == built.status);
            CHECK(generated.refusal != LC_OffsetCurveRefusal::Engine);
            CHECK_FALSE(generated.curve);
            CHECK_FALSE(generated.changed);
            CHECK(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            CHECK_FALSE(generated.ordinary.empty());
            const auto wire = result::encode(generationReply, generationRequest);
            REQUIRE(wire);
            const auto decoded = result::decode(*wire, generationRequest);
            REQUIRE(decoded);
            const auto& decodedGenerated = native(*decoded, 7);
            CHECK(decodedGenerated.engineStatus == generated.engineStatus);
            CHECK(decodedGenerated.refusal == generated.refusal);
            CHECK_FALSE(decodedGenerated.curve);
            CHECK_FALSE(decodedGenerated.changed);
            CHECK(decodedGenerated.ordinaryStatus == generated.ordinaryStatus);
            CHECK(decodedGenerated.ordinary.size() == generated.ordinary.size());
        }
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        const auto builtWithoutDiagnostics = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(signedDistance > 0
                                                ? LC_CurveOffsetSide::Left
                                                : LC_CurveOffsetSide::Right,
                                            std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(builtWithoutDiagnostics.status == built.status);
        REQUIRE(builtWithoutDiagnostics.branches.size() == built.branches.size());
        for (std::size_t i = 0; i < built.branches.size(); ++i) {
            const LC_OffsetBranch& withDiagnostics = built.branches[i];
            const LC_OffsetBranch& withoutDiagnostics = builtWithoutDiagnostics.branches[i];
            CHECK(withoutDiagnostics.closed == withDiagnostics.closed);
            CHECK(withoutDiagnostics.reversed == withDiagnostics.reversed);
            CHECK(withoutDiagnostics.startEnd == withDiagnostics.startEnd);
            CHECK(withoutDiagnostics.endEnd == withDiagnostics.endEnd);
            REQUIRE(withoutDiagnostics.cubicPieces.size() ==
                    withDiagnostics.cubicPieces.size());
            if (!withDiagnostics.cubicPieces.empty()) {
                CHECK(withoutDiagnostics.cubicPieces.front().bezier.front() ==
                      withDiagnostics.cubicPieces.front().bezier.front());
                CHECK(withoutDiagnostics.cubicPieces.back().bezier.back() ==
                      withDiagnostics.cubicPieces.back().bezier.back());
            }
        }
        const auto seamCandidate = std::find_if(
            diagnostics.candidateParameters.begin(),
            diagnostics.candidateParameters.end(), [&](double parameter) {
                return std::abs(parameter - startValue) < 1e-7 ||
                       std::abs(parameter - endValue) < 1e-7;
            });
        const auto seamStall = std::find_if(
            diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
            [&](const std::pair<double, double>& interval) {
                return (interval.first <= startValue && interval.second >= startValue) ||
                       (interval.first <= endValue && interval.second >= endValue);
            });
        const auto unclassifiedSeam = std::find_if(
            diagnostics.unclassifiedBoundaries.begin(),
            diagnostics.unclassifiedBoundaries.end(), [&](const auto& boundary) {
                return std::abs(boundary.parameter - startValue) < 1e-7 ||
                       std::abs(boundary.parameter - endValue) < 1e-7;
            });
        if (weightProfile == 0) {
            CHECK((seamStall != diagnostics.stallIntervals.end()) !=
                  (seamCandidate != diagnostics.candidateParameters.end()));
        } else {
            const bool seamHasOwner = seamStall != diagnostics.stallIntervals.end() ||
                                      seamCandidate != diagnostics.candidateParameters.end();
            const bool hasUnclassifiedSeam =
                unclassifiedSeam != diagnostics.unclassifiedBoundaries.end();
            const bool seamHasDiagnostic = seamHasOwner || hasUnclassifiedSeam;
            const bool conflictingSeamDiagnostics = hasUnclassifiedSeam && seamHasOwner;
            CHECK(seamHasDiagnostic);
            CHECK_FALSE(conflictingSeamDiagnostics);
            if (hasUnclassifiedSeam) {
                CHECK(std::abs(unclassifiedSeam->leftFactor) <=
                      unclassifiedSeam->leftRoundoffBound);
                CHECK(std::abs(unclassifiedSeam->rightFactor) <=
                      unclassifiedSeam->rightRoundoffBound);
            }
        }
        if (seamCandidate != diagnostics.candidateParameters.end()) {
            const auto seamBox = std::find_if(
                diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                [&](const LC_CurveOffsetCuspCandidateBox& box) {
                    return std::abs(box.parameter - *seamCandidate) < 1e-12;
                });
            REQUIRE(seamBox != diagnostics.candidateBoxes.end());
            REQUIRE(seamBox->span != std::numeric_limits<std::size_t>::max());
            const std::vector<double> breaks = source.getBreakParameters();
            REQUIRE(seamBox->span + 1 < breaks.size());
            if (std::abs(*seamCandidate - startValue) < 1e-7) {
                CHECK(seamBox->span == 0);
                CHECK(seamBox->t0 <= startValue + 1e-7);
                CHECK(seamBox->t1 >= startValue);
            } else {
                CHECK(seamBox->span + 2 == breaks.size());
                CHECK(seamBox->t0 <= endValue);
                CHECK(seamBox->t1 >= endValue - 1e-7);
            }
        }

        for (const double candidate : diagnostics.candidateParameters) {
            const SplineOracle candidateParameter{candidate};
            const SplineOracle candidateNeighborhood{"1e-6"};
            const auto oracleCandidateFactor = oracleOffsetFactor(
                data, candidateParameter, step, start, end, distance);
            const auto oracleCandidateBefore = oracleOffsetFactor(
                data, candidateParameter - candidateNeighborhood, step,
                start, end, distance);
            const auto oracleCandidateAfter = oracleOffsetFactor(
                data, candidateParameter + candidateNeighborhood, step,
                start, end, distance);
            const auto productionFactor = [&](const double parameter) {
                double wrappedParameter = parameter;
                const double domain = endValue - startValue;
                if (wrappedParameter < startValue) wrappedParameter += domain;
                if (wrappedParameter > endValue) wrappedParameter -= domain;
                LC_CurveJet jet;
                if (!source.tryEvaluateJet(wrappedParameter,
                                           LC_CurveEvaluationSide::Interior, jet))
                    return std::numeric_limits<double>::quiet_NaN();
                const double speedSquared = jet.first.x * jet.first.x +
                                            jet.first.y * jet.first.y;
                return speedSquared * std::sqrt(speedSquared) - signedDistance *
                    (jet.first.x * jet.second.y - jet.first.y * jet.second.x);
            };
            const double productionBefore = productionFactor(candidate - 1e-6);
            const double productionAfter = productionFactor(candidate + 1e-6);
            const auto candidatePoint = oracleOffsetPoint(
                data, candidateParameter, step, start, end, distance,
                candidate == endValue);
            const RS_Vector expectedCandidate{
                candidatePoint.first.convert_to<double>(),
                candidatePoint.second.convert_to<double>()};
            double nearestCuspEndpoint = std::numeric_limits<double>::infinity();
            for (const LC_OffsetBranch& branch : built.branches) {
                if (branch.cubicPieces.empty()) continue;
                if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
                    nearestCuspEndpoint = std::min(
                        nearestCuspEndpoint,
                        branch.cubicPieces.front().bezier.front().distanceTo(
                            expectedCandidate));
                }
                if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
                    nearestCuspEndpoint = std::min(
                        nearestCuspEndpoint,
                        branch.cubicPieces.back().bezier.back().distanceTo(
                            expectedCandidate));
                }
            }
            const auto candidateBox = std::find_if(
                diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                [&](const LC_CurveOffsetCuspCandidateBox& box) {
                    return box.parameter == candidate;
                });
            REQUIRE(candidateBox != diagnostics.candidateBoxes.end());
            const bool mappedToTinyReversal = std::any_of(
                diagnostics.collapsedTinyReversals.begin(),
                diagnostics.collapsedTinyReversals.end(),
                [&](const LC_CurveOffsetTinyReversalCollapse& collapse) {
                    return collapse.boundedByCusps &&
                           collapse.sourceT0 <= candidate &&
                           candidate <= collapse.sourceT1 &&
                           collapse.extent <= 2.0 * options->tolerance.nodeMerge &&
                           collapse.replacementPoint.distanceTo(expectedCandidate) <=
                               options->tolerance.requestedGeometry;
                });
            CAPTURE(degree, weightProfile, candidate, candidateBox->span,
                    nearestCuspEndpoint, mappedToTinyReversal,
                    options->tolerance.requestedGeometry, oracleCandidateFactor,
                    oracleCandidateBefore, oracleCandidateAfter, productionBefore,
                    productionAfter);
            CHECK(abs(oracleCandidateFactor) < SplineOracle{"1e-8"});
            CHECK((oracleCandidateBefore < 0) != (oracleCandidateAfter < 0));
            CHECK((productionBefore < 0) != (productionAfter < 0));
            CHECK((nearestCuspEndpoint <= options->tolerance.requestedGeometry ||
                   mappedToTinyReversal));
        }

        const auto startPoint = oracleOffsetPoint(
            data, start, step, start, end, distance);
        const auto endPoint = oracleOffsetPoint(
            data, end, step, start, end, distance, true);
        const RS_Vector expected{
            ((startPoint.first + endPoint.first) / 2).convert_to<double>(),
            ((startPoint.second + endPoint.second) / 2).convert_to<double>()};
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest,
                    std::min(piece.bezier.front().distanceTo(expected),
                             piece.bezier.back().distanceTo(expected)));
            }
        }
        CAPTURE(degree, weightProfile, expected.x, expected.y, nearest,
                options->tolerance.requestedGeometry);
        CHECK(nearest <= options->tolerance.requestedGeometry);
        for (const auto& interval : diagnostics.stallIntervals) {
            const bool ownsStart = interval.first <= startValue &&
                                   interval.second >= startValue;
            const bool ownsEnd = interval.first <= endValue &&
                                 interval.second >= endValue;
            if (!ownsStart && !ownsEnd) {
                continue;
            }
            for (const double parameter : {interval.first, interval.second}) {
                const auto offsetPoint = oracleOffsetPoint(
                    data, SplineOracle{parameter}, step, start, end, distance,
                    parameter == endValue);
                const RS_Vector expectedEndpoint{
                    offsetPoint.first.convert_to<double>(),
                    offsetPoint.second.convert_to<double>()};
                double endpointError = std::numeric_limits<double>::infinity();
                for (const LC_OffsetBranch& branch : built.branches) {
                    for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                        endpointError = std::min(
                            endpointError,
                            std::min(piece.bezier.front().distanceTo(expectedEndpoint),
                                     piece.bezier.back().distanceTo(expectedEndpoint)));
                    }
                }
                CAPTURE(degree, weightProfile, parameter, endpointError,
                        options->tolerance.requestedGeometry);
                CHECK(endpointError <= options->tolerance.requestedGeometry);
            }
        }
    }
}

TEST_CASE("periodic rational seam tangent and interior roots map to output",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][even-root][candidate-mapping]") {
    RS_Spline base{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{10, 0},
                                   RS_Vector{10, 10}, RS_Vector{0, 10}})
        base.addControlPoint(point);
    base.setKnotVector({0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(base.validate());
    base.setClosed(true);
    RS_SplineData data = base.getData();
    const std::vector<double> baseWeights{1, .7, 1.3, .7};
    data.weights = baseWeights;
    data.weights.insert(data.weights.end(), baseWeights.begin(),
                        baseWeights.begin() + data.degree);
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    REQUIRE(source.isClosed());

    double startValue = 0.0;
    double endValue = 0.0;
    REQUIRE(source.getParameterDomain(startValue, endValue));
    const SplineOracle start{startValue};
    const SplineOracle end{endValue};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, end, step, start, end, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, start, step, start, end, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft =
        oracleOffsetFactor(data, end, step, start, end, distance, true);
    const SplineOracle seamRight =
        oracleOffsetFactor(data, start, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        data, end - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        data, start + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(baseWeights, signedDistance, seamLeft, seamRight, before, after);
    CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
    CHECK(abs(seamRight) < SplineOracle{"1e-8"});
    CHECK(before != 0);
    CHECK(after != 0);
    CHECK((before < 0) == (after < 0));

    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data},
                                               signedDistance, 1e-4, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    const std::vector<OracleSplineCusp> expectedCusps =
        oracleOffsetCusps(data, start, end, signedDistance, SplineOracle{"1e-25"});
    std::vector<double> expectedParameters;
    for (const OracleSplineCusp& cusp : expectedCusps)
        expectedParameters.push_back(cusp.parameter.convert_to<double>());
    CAPTURE(built.status, diagnostics.status, diagnostics.candidateParameters,
            diagnostics.candidateBoxes, diagnostics.stallIntervals, expectedParameters,
            diagnostics.failureStage, diagnostics.failureSpan,
            diagnostics.failureT0, diagnostics.failureT1);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(diagnostics.status == built.status);
    REQUIRE(diagnostics.complete);
    CHECK(diagnostics.candidateBoxes.size() >= diagnostics.candidateParameters.size());

    const std::vector<double> sourceBreaks = source.getBreakParameters();
    std::vector<bool> matchedOracleCusps(expectedCusps.size(), false);
    for (const double candidate : diagnostics.candidateParameters) {
        double nearestParameterError = std::numeric_limits<double>::infinity();
        double nearestPointError = std::numeric_limits<double>::infinity();
        std::size_t nearestOracle = 0;
        const auto candidatePoint = oracleOffsetPoint(
            data, SplineOracle{candidate}, step, start, end, distance,
            std::abs(candidate - endValue) < 1e-8);
        const RS_Vector productionPoint{candidatePoint.first.convert_to<double>(),
                                        candidatePoint.second.convert_to<double>()};
        for (std::size_t i = 0; i < expectedCusps.size(); ++i) {
            const double parameterError = std::abs(
                candidate - expectedCusps[i].parameter.convert_to<double>());
            if (parameterError < nearestParameterError) {
                nearestParameterError = parameterError;
                nearestPointError = productionPoint.distanceTo(expectedCusps[i].point);
                nearestOracle = i;
            }
        }
        CAPTURE(candidate, nearestParameterError, nearestPointError);
        CHECK(nearestParameterError < 1e-5);
        CHECK(nearestPointError < options->tolerance.requestedGeometry);
        if (nearestPointError < options->tolerance.requestedGeometry) {
            CHECK_FALSE(matchedOracleCusps[nearestOracle]);
            matchedOracleCusps[nearestOracle] = true;
        }

        std::vector<const LC_CurveOffsetCuspCandidateBox*> boxes;
        for (const LC_CurveOffsetCuspCandidateBox& box : diagnostics.candidateBoxes)
            if (box.parameter == candidate) boxes.push_back(&box);
        REQUIRE(boxes.size() == 1);
        const LC_CurveOffsetCuspCandidateBox& box = *boxes.front();
        REQUIRE(box.span != std::numeric_limits<std::size_t>::max());
        REQUIRE(box.span + 1 < sourceBreaks.size());
        CHECK(box.t0 <= candidate);
        CHECK(candidate <= box.t1);
        CHECK(sourceBreaks[box.span] <= box.t0);
        CHECK(box.t1 <= sourceBreaks[box.span + 1]);
    }
    CHECK(static_cast<std::size_t>(std::count(matchedOracleCusps.begin(),
                                              matchedOracleCusps.end(), true)) ==
          diagnostics.candidateParameters.size());

    std::vector<RS_Vector> outputCuspEndpoints;
    std::vector<RS_Vector> outputEndpoints;
    for (const LC_OffsetBranch& branch : built.branches) {
        if (branch.cubicPieces.empty()) continue;
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            outputEndpoints.push_back(piece.bezier.front());
            outputEndpoints.push_back(piece.bezier.back());
        }
        if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
            outputCuspEndpoints.push_back(branch.cubicPieces.front().bezier.front());
        }
        if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
            outputCuspEndpoints.push_back(branch.cubicPieces.back().bezier.back());
        }
    }
    std::vector<RS_Vector> simpleCuspPoints;
    for (const OracleSplineCusp& cusp : expectedCusps) {
        const double parameter = cusp.parameter.convert_to<double>();
        const double nearestOutputError = std::accumulate(
            outputEndpoints.begin(), outputEndpoints.end(),
            std::numeric_limits<double>::infinity(), [&](const double best, const RS_Vector& endpoint) {
                return std::min(best, endpoint.distanceTo(cusp.point));
            });
        const auto stall = std::find_if(
            diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
            [&](const std::pair<double, double>& interval) {
                return interval.first <= parameter && parameter <= interval.second;
            });
        CAPTURE(parameter, cusp.span, nearestOutputError);
        CHECK(nearestOutputError <= options->tolerance.requestedGeometry);

        if (stall != diagnostics.stallIntervals.end()) {
            for (const double stallParameter : {stall->first, stall->second}) {
                const auto point = oracleOffsetPoint(
                    data, SplineOracle{stallParameter}, step, start, end, distance,
                    stallParameter == endValue);
                const RS_Vector expectedStallPoint{point.first.convert_to<double>(),
                                                   point.second.convert_to<double>()};
                const double endpointError = std::accumulate(
                    outputEndpoints.begin(), outputEndpoints.end(),
                    std::numeric_limits<double>::infinity(), [&](const double best, const RS_Vector& endpoint) {
                        return std::min(best, endpoint.distanceTo(expectedStallPoint));
                    });
                CAPTURE(stallParameter, endpointError);
                CHECK(endpointError <= options->tolerance.requestedGeometry);
            }
            continue;
        }

        const double seamEpsilon = 1e-7;
        const SplineOracle beforeParameter =
            std::abs(parameter - startValue) < 1e-8
                ? end - SplineOracle{seamEpsilon}
                : SplineOracle{parameter - seamEpsilon};
        const SplineOracle afterParameter =
            std::abs(parameter - endValue) < 1e-8
                ? start + SplineOracle{seamEpsilon}
                : SplineOracle{parameter + seamEpsilon};
        const SplineOracle beforeFactor = oracleOffsetFactor(
            data, beforeParameter, step, start, end, distance);
        const SplineOracle afterFactor = oracleOffsetFactor(
            data, afterParameter, step, start, end, distance);
        if ((beforeFactor < 0) != (afterFactor < 0)) {
            const double nearestCuspError = std::accumulate(
                outputCuspEndpoints.begin(), outputCuspEndpoints.end(),
                std::numeric_limits<double>::infinity(), [&](const double best, const RS_Vector& endpoint) {
                    return std::min(best, endpoint.distanceTo(cusp.point));
                });
            CAPTURE(parameter, beforeFactor, afterFactor, nearestCuspError);
            CHECK(nearestCuspError <= options->tolerance.requestedGeometry);
            if (std::none_of(simpleCuspPoints.begin(), simpleCuspPoints.end(),
                             [&](const RS_Vector& point) {
                                 return point.distanceTo(cusp.point) <=
                                        options->tolerance.requestedGeometry;
                             })) {
                simpleCuspPoints.push_back(cusp.point);
            }
        }
    }
    CHECK(outputCuspEndpoints.size() == 2 * simpleCuspPoints.size());
    for (const RS_Vector& point : simpleCuspPoints) {
        const std::size_t matchingEnds = static_cast<std::size_t>(std::count_if(
            outputCuspEndpoints.begin(), outputCuspEndpoints.end(),
            [&](const RS_Vector& endpoint) {
                return endpoint.distanceTo(point) <= options->tolerance.requestedGeometry;
            }));
        CHECK(matchingEnds == 2);
    }
    for (const RS_Vector& endpoint : outputCuspEndpoints) {
        const std::size_t matchingEvents = static_cast<std::size_t>(std::count_if(
            simpleCuspPoints.begin(), simpleCuspPoints.end(),
            [&](const RS_Vector& point) {
                return endpoint.distanceTo(point) <= options->tolerance.requestedGeometry;
            }));
        CHECK(matchingEvents == 1);
    }
}

TEST_CASE("periodic rational seam tangent maps with alternate weights",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][weight-profile]") {
    RS_Spline base{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{10, 0},
                                   RS_Vector{10, 10}, RS_Vector{0, 10}})
        base.addControlPoint(point);
    base.setKnotVector({0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(base.validate());
    base.setClosed(true);
    RS_SplineData data = base.getData();
    const std::vector<double> baseWeights{1, 0.3, 1.3, 0.7};
    data.weights = baseWeights;
    data.weights.insert(data.weights.end(), baseWeights.begin(),
                        baseWeights.begin() + data.degree);
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    REQUIRE(source.isClosed());

    double startValue = 0.0;
    double endValue = 0.0;
    REQUIRE(source.getParameterDomain(startValue, endValue));
    const SplineOracle start{startValue};
    const SplineOracle end{endValue};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, end, step, start, end, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, start, step, start, end, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft =
        oracleOffsetFactor(data, end, step, start, end, distance, true);
    const SplineOracle seamRight =
        oracleOffsetFactor(data, start, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        data, end - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        data, start + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(baseWeights, signedDistance, seamLeft, seamRight, before, after);
    CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
    CHECK(abs(seamRight) < SplineOracle{"1e-8"});
    CHECK(before != 0);
    CHECK(after != 0);
    CHECK((before < 0) == (after < 0));

    constexpr double requestedGeometry = 1e-4;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance,
        requestedGeometry, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(
            signedDistance > 0 ? LC_CurveOffsetSide::Left
                               : LC_CurveOffsetSide::Right,
            std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.failureStage,
            diagnostics.candidateParameters, diagnostics.stallIntervals);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const bool ownsSeam =
        std::any_of(diagnostics.candidateParameters.begin(),
                    diagnostics.candidateParameters.end(), [&](double parameter) {
                        return std::abs(parameter - startValue) <= 1e-7 ||
                               std::abs(parameter - endValue) <= 1e-7;
                    }) ||
        std::any_of(diagnostics.stallIntervals.begin(),
                    diagnostics.stallIntervals.end(), [&](const auto& interval) {
                        return (interval.first <= startValue &&
                                startValue <= interval.second) ||
                               (interval.first <= endValue &&
                                endValue <= interval.second);
                    });
    CHECK(ownsSeam);

    const auto seamPoint =
        oracleOffsetPoint(data, start, step, start, end, distance);
    const RS_Vector expected{seamPoint.first.convert_to<double>(),
                             seamPoint.second.convert_to<double>()};
    double nearestEndpoint = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            nearestEndpoint = std::min(
                nearestEndpoint,
                std::min(piece.bezier.front().distanceTo(expected),
                         piece.bezier.back().distanceTo(expected)));
        }
    }
    CAPTURE(nearestEndpoint, requestedGeometry);
    CHECK(nearestEndpoint <= requestedGeometry);
}

TEST_CASE("high-degree periodic rational roots map at the seam",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][degree][high-degree]") {
    for (const std::size_t degree : {4u, 6u}) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        const std::size_t controlCount = degree + 3;
        for (std::size_t i = 0; i < controlCount; ++i) {
            const double angle =
                2.0 * M_PI * static_cast<double>(i) /
                static_cast<double>(controlCount);
            data.controlPoints.emplace_back(10.0 * std::cos(angle),
                                             7.0 * std::sin(angle));
            const std::size_t seamDistance = std::min(i, controlCount - i);
            data.weights.push_back(0.7 + 0.1 * static_cast<double>(seamDistance));
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controlCount - degree - 1; ++i) {
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controlCount - degree));
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);

        RS_Spline source{nullptr, data};
        CAPTURE(degree);
        REQUIRE(source.validate());
        source.setClosed(true);
        REQUIRE(source.validate());
        data = source.getData();
        REQUIRE(source.isClosed());

        double startValue = 0.0;
        double endValue = 0.0;
        REQUIRE(source.getParameterDomain(startValue, endValue));
        const SplineOracle start{startValue};
        const SplineOracle end{endValue};
        const SplineOracle step{"1e-24"};
        const auto leftCurvature =
            oracleSplineCurvatureLimit(data, end, true);
        const auto rightCurvature =
            oracleSplineCurvatureLimit(data, start, false);
        REQUIRE(leftCurvature);
        REQUIRE(rightCurvature);
        CAPTURE(*leftCurvature, *rightCurvature);
        REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-14"});
        REQUIRE(abs(*leftCurvature) > SplineOracle{"1e-12"});
        const double signedDistance =
            (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
        REQUIRE(std::isfinite(signedDistance));
        const SplineOracle distance{signedDistance};
        const SplineOracle leftFactor =
            oracleOffsetFactor(data, end, step, start, end, distance, true);
        const SplineOracle rightFactor =
            oracleOffsetFactor(data, start, step, start, end, distance, false);
        const SplineOracle before = oracleOffsetFactor(
            data, end - SplineOracle{"1e-7"}, step, start, end, distance);
        const SplineOracle after = oracleOffsetFactor(
            data, start + SplineOracle{"1e-7"}, step, start, end, distance);
        CAPTURE(signedDistance, leftFactor, rightFactor, before, after);
        CHECK(abs(leftFactor) < SplineOracle{"1e-8"});
        CHECK(abs(rightFactor) < SplineOracle{"1e-8"});
        CHECK(before != 0);
        CHECK(after != 0);
        CHECK((before < 0) != (after < 0));

        constexpr double requestedGeometry = 1e-2;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance,
            requestedGeometry, false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto built = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(
                signedDistance > 0 ? LC_CurveOffsetSide::Left
                                   : LC_CurveOffsetSide::Right,
                std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(built.status, diagnostics.status, diagnostics.failureStage,
                diagnostics.candidateParameters, diagnostics.stallIntervals,
                diagnostics.unclassifiedBoundaries);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        const bool ownsSeam =
            std::any_of(diagnostics.candidateParameters.begin(),
                        diagnostics.candidateParameters.end(),
                        [&](double parameter) {
                            return std::abs(parameter - startValue) <= 1e-7 ||
                                   std::abs(parameter - endValue) <= 1e-7;
                        }) ||
            std::any_of(diagnostics.stallIntervals.begin(),
                        diagnostics.stallIntervals.end(), [&](const auto& interval) {
                            return (interval.first <= startValue &&
                                    startValue <= interval.second) ||
                                   (interval.first <= endValue &&
                                    endValue <= interval.second);
                        }) ||
            std::any_of(diagnostics.unclassifiedBoundaries.begin(),
                        diagnostics.unclassifiedBoundaries.end(),
                        [&](const auto& boundary) {
                            return std::abs(boundary.parameter - startValue) <= 1e-7 ||
                                   std::abs(boundary.parameter - endValue) <= 1e-7;
                        });
        CHECK(ownsSeam);

        const auto seamPoint =
            oracleOffsetPoint(data, start, step, start, end, distance);
        const RS_Vector expected{seamPoint.first.convert_to<double>(),
                                 seamPoint.second.convert_to<double>()};
        double nearestEndpoint = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearestEndpoint = std::min(
                    nearestEndpoint,
                    std::min(piece.bezier.front().distanceTo(expected),
                             piece.bezier.back().distanceTo(expected)));
            }
        }
        CAPTURE(degree, nearestEndpoint, requestedGeometry);
        CHECK(nearestEndpoint <= requestedGeometry);
    }
}

TEST_CASE("high-degree periodic rational roots map at an interior knot",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][interior-root][degree][high-degree]") {
    const std::array<std::pair<double, bool>, 4> weightProfiles{{
        {0.1, true}, {0.05, true}, {0.05, false}, {0.2, false}}};
    for (const auto [weightStep, symmetricWeights] : weightProfiles) {
      for (const std::size_t degree : {4u, 6u}) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        const std::size_t controlCount = degree + 3;
        for (std::size_t i = 0; i < controlCount; ++i) {
            const double angle =
                2.0 * M_PI * static_cast<double>(i) /
                static_cast<double>(controlCount);
            data.controlPoints.emplace_back(10.0 * std::cos(angle),
                                             7.0 * std::sin(angle));
            const std::size_t weightIndex =
                symmetricWeights ? std::min(i, controlCount - i) : i;
            data.weights.push_back(0.7 + weightStep * static_cast<double>(weightIndex));
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controlCount - degree - 1; ++i) {
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controlCount - degree));
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);

        RS_Spline source{nullptr, data};
        CAPTURE(degree, weightStep, symmetricWeights);
        REQUIRE(source.validate());
        source.setClosed(true);
        REQUIRE(source.validate());
        data = source.getData();
        REQUIRE(source.isClosed());
        const std::vector<double> breaks = source.getBreakParameters();
        REQUIRE(breaks.size() > 2);
        for (std::size_t breakIndex = 1; breakIndex + 1 < breaks.size();
             ++breakIndex) {
        const double knotValue = breaks[breakIndex];
        const SplineOracle knot{knotValue};
        const SplineOracle start{breaks.front()};
        const SplineOracle end{breaks.back()};
        const SplineOracle step{"1e-24"};
        const auto leftCurvature =
            oracleSplineCurvatureLimit(data, knot, true);
        const auto rightCurvature =
            oracleSplineCurvatureLimit(data, knot, false);
        REQUIRE(leftCurvature);
        REQUIRE(rightCurvature);
        CAPTURE(knotValue, *leftCurvature, *rightCurvature);
        REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-14"});
        REQUIRE(abs(*leftCurvature) > SplineOracle{"1e-12"});
        const double signedDistance =
            (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
        REQUIRE(std::isfinite(signedDistance));
        const SplineOracle distance{signedDistance};
        const SplineOracle leftFactor =
            oracleOffsetFactor(data, knot, step, start, end, distance, true);
        const SplineOracle rightFactor =
            oracleOffsetFactor(data, knot, step, start, end, distance, false);
        const SplineOracle before = oracleOffsetFactor(
            data, knot - SplineOracle{"1e-7"}, step, start, end, distance);
        const SplineOracle after = oracleOffsetFactor(
            data, knot + SplineOracle{"1e-7"}, step, start, end, distance);
        CAPTURE(signedDistance, leftFactor, rightFactor, before, after);
        CHECK(abs(leftFactor) < SplineOracle{"1e-8"});
        CHECK(abs(rightFactor) < SplineOracle{"1e-8"});
        CHECK(before != 0);
        CHECK(after != 0);

        constexpr double requestedGeometry = 1e-2;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance,
            requestedGeometry, false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto built = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(
                signedDistance > 0 ? LC_CurveOffsetSide::Left
                                   : LC_CurveOffsetSide::Right,
                std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(built.status, diagnostics.failureStage,
                diagnostics.candidateParameters, diagnostics.stallIntervals);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        const bool ownsKnot =
            std::any_of(diagnostics.candidateParameters.begin(),
                        diagnostics.candidateParameters.end(),
                        [&](double parameter) {
                            return std::abs(parameter - knotValue) <= 1e-7;
                        }) ||
            std::any_of(diagnostics.stallIntervals.begin(),
                        diagnostics.stallIntervals.end(),
                        [&](const auto& interval) {
                            return interval.first <= knotValue &&
                                   knotValue <= interval.second;
                        });
        CHECK(ownsKnot);

        const auto knotPoint =
            oracleOffsetPoint(data, knot, step, start, end, distance);
        const RS_Vector expected{knotPoint.first.convert_to<double>(),
                                 knotPoint.second.convert_to<double>()};
        double nearestEndpoint = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearestEndpoint = std::min(
                    nearestEndpoint,
                    std::min(piece.bezier.front().distanceTo(expected),
                             piece.bezier.back().distanceTo(expected)));
            }
        }
        CAPTURE(degree, nearestEndpoint, requestedGeometry);
        CHECK(nearestEndpoint <= requestedGeometry);

        const req::Request generationRequest{
            token, req::GenerateSource{definition, {}}};
        const auto generatedReply =
            LC_OffsetWorkerKernel::run(generationRequest);
        const auto& generated = native(generatedReply, 7);
        CAPTURE(degree, weightStep, symmetricWeights, knotValue,
                generated.engineStatus, generated.ordinaryStatus,
                generated.refusal, generated.ordinary.size());
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());
        const auto generatedWire =
            result::encode(generatedReply, generationRequest);
        REQUIRE(generatedWire);
        REQUIRE(result::decode(*generatedWire, generationRequest));

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        const req::Request validationRequest{
            token, req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply =
            LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CAPTURE(degree, weightStep, symmetricWeights, knotValue,
                validated.refusal, validated.engineStatus, validated.changed);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        const auto validationWire = result::encode(
            validationReply, validationRequest);
        REQUIRE(validationWire);
        REQUIRE(result::decode(*validationWire, validationRequest));
        }
      }
    }
}

TEST_CASE("repeated C2 rational spline knot cusp maps to output",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][oracle]") {
    RS_SplineData data{6, false};
    data.controlPoints = {{0, 0}, {1, .001}, {2, .008}, {3, -5.0}, {4, .064},
                          {5, .125}, {6, .216}, {7, .343}, {8, .512},
                          {9, .729}, {10, 1.0}};
    data.weights = {1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    data.knotslist = {0, 0, 0, 0, 0, 0, 0, .5, .5, .5, .5,
                      1, 1, 1, 1, 1, 1, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    LC_CurveJet leftJet;
    LC_CurveJet rightJet;
    REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Left, leftJet));
    REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Right, rightJet));
    const auto curvature = [](const LC_CurveJet& jet) {
        const double speedSquared = jet.first.x * jet.first.x + jet.first.y * jet.first.y;
        return (jet.first.x * jet.second.y - jet.first.y * jet.second.x) /
               (speedSquared * std::sqrt(speedSquared));
    };
    const double leftCurvature = curvature(leftJet);
    const double rightCurvature = curvature(rightJet);
    CAPTURE(leftCurvature, rightCurvature);
    REQUIRE(std::isfinite(leftCurvature));
    REQUIRE(std::isfinite(rightCurvature));
    REQUIRE(std::abs(leftCurvature) > 1e-9);
    CHECK(std::abs(leftCurvature - rightCurvature) < 1e-8);
    const SplineOracle start{0};
    const SplineOracle end{1};
    const SplineOracle step{"1e-24"};
    const SplineOracle leftKnotCurvature = 1 - oracleOffsetFactor(
        data, SplineOracle{"0.5"}, step, start, end, SplineOracle{1}, true);
    const SplineOracle rightKnotCurvature = 1 - oracleOffsetFactor(
        data, SplineOracle{"0.5"}, step, start, end, SplineOracle{1});
    REQUIRE(abs(leftKnotCurvature - rightKnotCurvature) < SplineOracle{"1e-30"});
    const double signedDistance =
        (2 / (leftKnotCurvature + rightKnotCurvature)).convert_to<double>();
    LC_CurveJetBounds leftBounds;
    LC_CurveJetBounds rightBounds;
    REQUIRE(source.tryBoundJetForCusp(.5 - 1e-6, .5, leftBounds, signedDistance));
    REQUIRE(source.tryBoundJetForCusp(.5, .5 + 1e-6, rightBounds, signedDistance));
    CAPTURE(leftBounds.rationalCuspRootVariationUpperBound,
            rightBounds.rationalCuspRootVariationUpperBound,
            leftBounds.rationalCuspIntervalVariationUpperBound,
            rightBounds.rationalCuspIntervalVariationUpperBound);
    CHECK(leftBounds.rationalCuspRootVariationUpperBound < 0);
    CHECK(rightBounds.rationalCuspRootVariationUpperBound < 0);
    REQUIRE(leftBounds.rationalCuspIntervalVariationUpperBound >= 0);
    REQUIRE(rightBounds.rationalCuspIntervalVariationUpperBound >= 0);
    CHECK(leftBounds.rationalCuspIntervalVariationUpperBound +
              rightBounds.rationalCuspIntervalVariationUpperBound <=
          2);
    const SplineOracle before = oracleOffsetFactor(
        data, SplineOracle{"0.5"} - SplineOracle{"1e-7"}, step,
        start, end, SplineOracle{signedDistance});
    const SplineOracle after = oracleOffsetFactor(
        data, SplineOracle{"0.5"} + SplineOracle{"1e-7"}, step,
        start, end, SplineOracle{signedDistance});
    CAPTURE(signedDistance, before, after);
    REQUIRE(abs(before) > SplineOracle{"1e-12"});
    REQUIRE(abs(after) > SplineOracle{"1e-12"});
    REQUIRE((before < 0) != (after < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-5, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(
            signedDistance > 0.0 ? LC_CurveOffsetSide::Left
                                 : LC_CurveOffsetSide::Right,
            std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters,
            diagnostics.stallIntervals);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(std::any_of(diagnostics.candidateParameters.begin(),
                      diagnostics.candidateParameters.end(), [](const double parameter) {
                          return std::abs(parameter - .5) < 1e-8;
                      }));
    const auto knotCandidate = std::find_if(
        diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
        [](const LC_CurveOffsetCuspCandidateBox& candidate) {
            return std::abs(candidate.parameter - .5) < 1e-8;
        });
    REQUIRE(knotCandidate != diagnostics.candidateBoxes.end());
    CHECK(knotCandidate->kind ==
          LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
    const auto expectedPoint = oracleOffsetPoint(
        data, SplineOracle{"0.5"}, step, start, end, SplineOracle{signedDistance});
    const RS_Vector expected{expectedPoint.first.convert_to<double>(),
                             expectedPoint.second.convert_to<double>()};
    double endpointError = std::numeric_limits<double>::infinity();
    for (const auto& branch : built.branches) {
        if (branch.cubicPieces.empty()) continue;
        if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
            endpointError = std::min(endpointError,
                                     branch.cubicPieces.front().bezier.front().distanceTo(expected));
        }
        if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
            endpointError = std::min(endpointError,
                                     branch.cubicPieces.back().bezier.back().distanceTo(expected));
        }
    }
    CAPTURE(endpointError, options->tolerance.requestedGeometry);
    CHECK(endpointError <= options->tolerance.requestedGeometry);
}
