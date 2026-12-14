/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Rational spline tangent roots and stalls mapped to bounded output across weights, knots, degrees and scales.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("rational quadratic interior tangent root obeys bounded tolerance",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root]") {
    RS_SplineData data{2, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-2, 0}, {0, 2}, {2, 0}};
    data.knotslist = {0, 0, 0, 1, 1, 1};
    data.weights = {1, .5, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitFactor = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1});
    const SplineOracle curvature = 1 - unitFactor;
    REQUIRE(abs(curvature) > SplineOracle{"1e-12"});
    const double signedDistance = (1 / curvature).convert_to<double>();
    CHECK(signedDistance == -4.0);
    const SplineOracle distance{signedDistance};
    const SplineOracle tangent = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance);
    const SplineOracle leftNeighbor = oracleOffsetFactor(
        data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    const SplineOracle rightNeighbor = oracleOffsetFactor(
        data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    CAPTURE(signedDistance, tangent, leftNeighbor, rightNeighbor);
    CHECK(abs(tangent) < SplineOracle{"1e-10"});
    CHECK(leftNeighbor != 0);
    CHECK(rightNeighbor != 0);
    CHECK((leftNeighbor < 0) == (rightNeighbor < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveJetBounds localBounds;
    REQUIRE(source.tryBoundJetForCusp(.499, .501, localBounds, signedDistance));
    REQUIRE(localBounds.rationalCuspRootVariationUpperBound >= 2);
    const LC_Interval ordinaryFactor =
        localBounds.speedSquared() * sqrt(localBounds.speedSquared()) -
        LC_Interval::point(signedDistance) * localBounds.cross();
    const LC_Interval rationalFactor =
        localBounds.offsetFactorNumeratorForMotionBound(signedDistance);
    CAPTURE(ordinaryFactor.lo(), ordinaryFactor.hi(),
            rationalFactor.lo(), rationalFactor.hi(),
            localBounds.rationalCuspFactorNumerator.isValid(),
            localBounds.rationalCuspFactorNumerator.lo(),
            localBounds.rationalCuspFactorNumerator.hi());
    CHECK(rationalFactor.width() < ordinaryFactor.width());
    for (const double parameter : {.499, .5, .501}) {
        const SplineOracle oracleFactor = oracleOffsetFactor(
            data, SplineOracle{parameter}, step, domainStart, domainEnd,
            SplineOracle{signedDistance}, parameter == 1.0);
        CHECK(rationalFactor.contains(oracleFactor.convert_to<double>()));
    }
    CAPTURE(localBounds.rationalCuspRootVariationUpperBound,
            rationalFactor.lo(), rationalFactor.hi());
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(
            signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
            std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.candidateParameters,
            diagnostics.candidateBoxes, diagnostics.stallIntervals,
            diagnostics.failureSpan, diagnostics.failureT0, diagnostics.failureT1,
            diagnostics.failureStage, diagnostics.isolationBoxesVisited,
            diagnostics.failingRunBoxes, diagnostics.failingRunExtent,
            diagnostics.failingRunObserved);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    CHECK(diagnostics.status == built.status);
    CHECK(diagnostics.candidateParameters.empty());
    const auto strictStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(strictStall != diagnostics.stallIntervals.end());
    LC_CurveJetBounds strictStallBounds;
    REQUIRE(source.tryBoundJetForCusp(strictStall->first, strictStall->second,
                                      strictStallBounds, signedDistance));
    const LC_Interval strictStallFactor =
        strictStallBounds.offsetFactorNumeratorForMotionBound(signedDistance);
    REQUIRE(strictStallFactor.isValid());
    const double strictStallMotion =
        std::max(std::abs(strictStallFactor.lo()),
                 std::abs(strictStallFactor.hi())) /
        strictStallBounds.speedSquared().lo() *
        (strictStall->second - strictStall->first);
    CAPTURE(strictStallMotion, options->tolerance.nodeMerge);
    CHECK(strictStallMotion <= options->tolerance.nodeMerge);

    const LC_OffsetSourceDefinition boundedDefinition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-3, false};
    const auto boundedOptions =
        LC_OffsetWorkerTolerance::directOptions(boundedDefinition, source);
    REQUIRE(boundedOptions);
    LC_CurveOffsetCuspIsolationDiagnostics boundedDiagnostics;
    const auto bounded = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *boundedOptions, LC_CurveOffset::makeDirectSourceBudget(),
        &boundedDiagnostics);
    CAPTURE(bounded.status, boundedDiagnostics.status,
            boundedDiagnostics.stallIntervals,
            boundedDiagnostics.candidateParameters,
            boundedDiagnostics.failureStage);
    REQUIRE(bounded.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(boundedDiagnostics.complete);
    const auto tangentStall = std::find_if(
        boundedDiagnostics.stallIntervals.begin(),
        boundedDiagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(tangentStall != boundedDiagnostics.stallIntervals.end());

    const auto nearestPieceEndpoint = [&](const RS_Vector& point) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : bounded.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest,
                    std::min(piece.bezier.front().distanceTo(point),
                             piece.bezier.back().distanceTo(point)));
            }
        }
        return nearest;
    };
    for (const auto& stall : boundedDiagnostics.stallIntervals) {
        for (const double parameter : {stall.first, stall.second}) {
            const auto point = oracleOffsetPoint(
                data, SplineOracle{parameter}, step, domainStart, domainEnd, distance,
                parameter == domainEnd);
            const RS_Vector expected{point.first.convert_to<double>(),
                                     point.second.convert_to<double>()};
            const double endpointError = nearestPieceEndpoint(expected);
            CAPTURE(parameter, expected.x, expected.y, endpointError,
                    boundedOptions->tolerance.requestedGeometry);
            CHECK(endpointError <= boundedOptions->tolerance.requestedGeometry);
        }
    }
    const auto tangentPoint = oracleOffsetPoint(
        data, root, step, domainStart, domainEnd, distance);
    const RS_Vector expectedTangentPoint{tangentPoint.first.convert_to<double>(),
                                         tangentPoint.second.convert_to<double>()};
    CHECK(nearestPieceEndpoint(expectedTangentPoint) <=
          boundedOptions->tolerance.requestedGeometry);

    const LC_OffsetSourceDefinition regularDefinition{
        LC_OffsetSourceGeometry{data}, -signedDistance, 1e-4, false};
    const auto regularOptions =
        LC_OffsetWorkerTolerance::directOptions(regularDefinition, source);
    REQUIRE(regularOptions);
    LC_CurveOffsetCuspIsolationDiagnostics regularDiagnostics;
    const auto regular = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left,
                                        -signedDistance),
        *regularOptions, LC_CurveOffset::makeDirectSourceBudget(),
        &regularDiagnostics);
    CAPTURE(regular.status, regularDiagnostics.status,
            regularDiagnostics.failureStage, regularDiagnostics.failureT0,
            regularDiagnostics.failureT1);
    CHECK(regular.status == LC_CurveOffsetStatus::Ok);
    CHECK(regularDiagnostics.complete);
    CHECK_FALSE(regular.branches.empty());
    CHECK(regularDiagnostics.candidateParameters.empty());
    CHECK(regularDiagnostics.stallIntervals.empty());
}

TEST_CASE("binary rational quadratic tangent stalls are bounded across scales",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational]["
          "tangent-root][scale][refusal]") {
    for (const double scale : {0.5, 1.0, 2.0}) {
        RS_SplineData data{2, false};
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.controlPoints = {{-2 * scale, 0}, {0, 2 * scale},
                              {2 * scale, 0}};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.weights = {1, 0.5, 1};
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const SplineOracle start{0};
        const SplineOracle end{1};
        const SplineOracle root{"0.5"};
        const SplineOracle step{"1e-24"};
        const double signedDistance = -4 * scale;
        const SplineOracle distance{signedDistance};
        const SplineOracle tangent = oracleOffsetFactor(
            data, root, step, start, end, distance);
        const SplineOracle before = oracleOffsetFactor(
            data, root - SplineOracle{"1e-7"}, step, start, end, distance);
        const SplineOracle after = oracleOffsetFactor(
            data, root + SplineOracle{"1e-7"}, step, start, end, distance);
        CAPTURE(scale, signedDistance, tangent, before, after);
        CHECK(abs(tangent) < SplineOracle{"1e-10"});
        CHECK(before != 0);
        CHECK(after != 0);
        CHECK((before < 0) == (after < 0));

        const double requestedGeometry = 1e-4 * scale;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance,
            requestedGeometry, false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto refused = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                            std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(refused.status, diagnostics.failureStage,
                diagnostics.failingRunExtent, options->tolerance.nodeMerge,
                diagnostics.candidateParameters, diagnostics.stallIntervals);
        REQUIRE(refused.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        CHECK(diagnostics.candidateParameters.empty());
        const auto owningStall = std::find_if(
            diagnostics.stallIntervals.begin(),
            diagnostics.stallIntervals.end(),
            [](const std::pair<double, double>& interval) {
                return interval.first <= 0.5 && 0.5 <= interval.second;
            });
        REQUIRE(owningStall != diagnostics.stallIntervals.end());
        double aggregateMotion = 0.0;
        for (const auto& stall : diagnostics.stallIntervals) {
            LC_CurveJetBounds bounds;
            REQUIRE(source.tryBoundJetForCusp(stall.first, stall.second,
                                              bounds, signedDistance));
            REQUIRE(bounds.speedSquared().isPositive());
            const LC_Interval factor =
                bounds.offsetFactorNumeratorForMotionBound(signedDistance);
            REQUIRE(factor.isValid());
            for (const double parameter :
                 {stall.first, 0.5 * (stall.first + stall.second), stall.second}) {
                const SplineOracle oracleFactor = oracleOffsetFactor(
                    data, SplineOracle{parameter}, step, start, end, distance,
                    parameter == end.convert_to<double>());
                CHECK(factor.contains(oracleFactor.convert_to<double>()));
            }
            aggregateMotion +=
                std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                bounds.speedSquared().lo() * (stall.second - stall.first);
        }
        CAPTURE(aggregateMotion, options->tolerance.nodeMerge);
        CHECK(aggregateMotion <= options->tolerance.nodeMerge);
        const auto rootPoint = oracleOffsetPoint(
            data, root, step, start, end, distance);
        const RS_Vector expectedRoot{rootPoint.first.convert_to<double>(),
                                     rootPoint.second.convert_to<double>()};
        std::vector<RS_Vector> endpoints;
        for (const LC_OffsetBranch& branch : refused.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                endpoints.push_back(piece.bezier.front());
                endpoints.push_back(piece.bezier.back());
            }
        }
        double nearestRootEndpoint = std::numeric_limits<double>::infinity();
        for (const RS_Vector& endpoint : endpoints)
            nearestRootEndpoint = std::min(
                nearestRootEndpoint, endpoint.distanceTo(expectedRoot));
        CAPTURE(nearestRootEndpoint, options->tolerance.requestedGeometry);
        CHECK(nearestRootEndpoint <= options->tolerance.requestedGeometry);
        for (const auto& stall : diagnostics.stallIntervals) {
            for (const double parameter : {stall.first, stall.second}) {
                const auto point = oracleOffsetPoint(
                    data, SplineOracle{parameter}, step, start, end, distance,
                    parameter == 1.0);
                const RS_Vector expected{point.first.convert_to<double>(),
                                         point.second.convert_to<double>()};
                double nearest = std::numeric_limits<double>::infinity();
                for (const RS_Vector& endpoint : endpoints)
                    nearest = std::min(nearest,
                                       endpoint.distanceTo(expected));
                CAPTURE(scale, parameter, nearest);
                CHECK(nearest <= options->tolerance.requestedGeometry);
            }
        }

        const LC_OffsetSourceDefinition regularDefinition{
            LC_OffsetSourceGeometry{data}, -signedDistance,
            requestedGeometry, false};
        const auto regularOptions =
            LC_OffsetWorkerTolerance::directOptions(regularDefinition, source);
        REQUIRE(regularOptions);
        LC_CurveOffsetCuspIsolationDiagnostics regularDiagnostics;
        const auto regular = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left,
                                            -signedDistance),
            *regularOptions, LC_CurveOffset::makeDirectSourceBudget(),
            &regularDiagnostics);
        CAPTURE(scale, regular.status, regularDiagnostics.failureStage);
        CHECK(regular.status == LC_CurveOffsetStatus::Ok);
        CHECK(regularDiagnostics.complete);
        CHECK_FALSE(regular.branches.empty());
        CHECK(regularDiagnostics.candidateParameters.empty());
        CHECK(regularDiagnostics.stallIntervals.empty());
    }
}

TEST_CASE("rational quadratic tangent stalls map across weight profiles and scales",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][scale]") {
    const std::vector<std::pair<double, double>> profiles{
        {0.5, 0.5}, {2.0, 0.5}, {1.0, 0.25}, {1.0, 2.0},
        {1.0, 0.125}, {1.0, 4.0}, {1.0, 0.0625}, {1.0, 8.0},
        {0.5, 0.125}, {2.0, 0.125}, {0.5, 4.0}, {2.0, 4.0},
        {0.5, 0.0625}, {2.0, 0.0625}, {0.5, 8.0}, {2.0, 8.0},
        {1.0, 0.3}, {1.0, 0.7}};
    for (const auto& [scale, middleWeight] : profiles) {
        RS_SplineData data{2, false};
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.controlPoints = {{-2 * scale, 0}, {0, 2 * scale}, {2 * scale, 0}};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.weights = {1, middleWeight, 1};
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const SplineOracle domainStart{0};
        const SplineOracle domainEnd{1};
        const SplineOracle root{"0.5"};
        const SplineOracle step{"1e-24"};
        const double signedDistance = -2.0 * scale / middleWeight;
        const SplineOracle distance{signedDistance};
        const SplineOracle tangent = oracleOffsetFactor(
            data, root, step, domainStart, domainEnd, distance);
        const SplineOracle leftNeighbor = oracleOffsetFactor(
            data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd,
            distance);
        const SplineOracle rightNeighbor = oracleOffsetFactor(
            data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd,
            distance);
        CAPTURE(scale, middleWeight, signedDistance, tangent, leftNeighbor,
                rightNeighbor);
        CHECK(abs(tangent) < SplineOracle{"1e-10"});
        CHECK(leftNeighbor != 0);
        CHECK(rightNeighbor != 0);
        CHECK((leftNeighbor < 0) == (rightNeighbor < 0));

        LC_CurveJetBounds rootBoundaryBounds;
        REQUIRE(source.tryBoundJetForCusp(.5, .5078125,
                                          rootBoundaryBounds, signedDistance));
        const LC_Interval rootBoundaryFactor =
            rootBoundaryBounds.offsetFactorNumeratorForMotionBound(signedDistance);
        CAPTURE(scale, middleWeight, rootBoundaryFactor.lo(),
                rootBoundaryFactor.hi());
        CHECK(rootBoundaryFactor.contains(tangent.convert_to<double>()));

        const double requestedGeometry = 1e-4 * scale;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance,
            requestedGeometry, false};
        const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto built = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                            std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(built.status, diagnostics.status, diagnostics.stallIntervals,
                diagnostics.failureStage, diagnostics.failureT0,
                diagnostics.failureT1, diagnostics.failingRunBoxes,
                diagnostics.failingRunExtent, options->tolerance.nodeMerge);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);

        const auto nearestPieceDistance = [](const LC_CurveOffsetGeometryResult& geometry,
                                             const RS_Vector& point) {
            double nearest = std::numeric_limits<double>::infinity();
            for (const LC_OffsetBranch& branch : geometry.branches) {
                for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                    constexpr int sampleCount = 128;
                    int bestSample = 0;
                    double pieceNearest = std::numeric_limits<double>::infinity();
                    const auto distanceAt = [&](double t) {
                        const double u = 1.0 - t;
                        const RS_Vector sample = piece.bezier[0] * (u * u * u) +
                            piece.bezier[1] * (3.0 * u * u * t) +
                            piece.bezier[2] * (3.0 * u * t * t) +
                            piece.bezier[3] * (t * t * t);
                        return sample.distanceTo(point);
                    };
                    for (int i = 0; i <= sampleCount; ++i) {
                        const double t = double(i) / sampleCount;
                        const double error = distanceAt(t);
                        if (error < pieceNearest) {
                            pieceNearest = error;
                            bestSample = i;
                        }
                    }
                    double left = std::max(0.0, double(bestSample - 1) / sampleCount);
                    double right = std::min(1.0, double(bestSample + 1) / sampleCount);
                    for (int i = 0; i < 40; ++i) {
                        const double t1 = left + (right - left) / 3.0;
                        const double t2 = right - (right - left) / 3.0;
                        if (distanceAt(t1) < distanceAt(t2)) right = t2;
                        else left = t1;
                    }
                    nearest = std::min(nearest, distanceAt((left + right) / 2.0));
                }
            }
            return nearest;
        };
        for (const auto& stall : diagnostics.stallIntervals) {
            for (const double parameter : {stall.first, stall.second}) {
                const auto point = oracleOffsetPoint(
                    data, SplineOracle{parameter}, step, domainStart, domainEnd,
                    distance, parameter == domainEnd);
                const RS_Vector expected{point.first.convert_to<double>(),
                                         point.second.convert_to<double>()};
                CHECK(nearestPieceDistance(built, expected) <= requestedGeometry);
            }
        }
        const auto tangentPoint = oracleOffsetPoint(
            data, root, step, domainStart, domainEnd, distance);
        const RS_Vector expectedTangentPoint{
            tangentPoint.first.convert_to<double>(),
            tangentPoint.second.convert_to<double>()};
        CHECK(nearestPieceDistance(built, expectedTangentPoint) <= requestedGeometry);

        const LC_OffsetSourceDefinition regularDefinition{
            LC_OffsetSourceGeometry{data}, -signedDistance,
            requestedGeometry, false};
        const auto regularOptions =
            LC_OffsetWorkerTolerance::directOptions(regularDefinition, source);
        REQUIRE(regularOptions);
        LC_CurveOffsetCuspIsolationDiagnostics regularDiagnostics;
        const auto regular = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left,
                                            std::abs(signedDistance)),
            *regularOptions, LC_CurveOffset::makeDirectSourceBudget(),
            &regularDiagnostics);
        CAPTURE(scale, middleWeight, regular.status,
                regularDiagnostics.failureStage);
        REQUIRE(regular.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(regularDiagnostics.complete);
        CHECK(regularDiagnostics.candidateParameters.empty());
        CHECK(regularDiagnostics.stallIntervals.empty());
        for (const double parameter : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const auto point = oracleOffsetPoint(
                data, SplineOracle{parameter}, step, domainStart, domainEnd,
                SplineOracle{-signedDistance}, parameter == domainEnd);
            const RS_Vector expected{point.first.convert_to<double>(),
                                     point.second.convert_to<double>()};
            CAPTURE(scale, middleWeight, parameter);
            CHECK(nearestPieceDistance(regular, expected) <= requestedGeometry);
        }
    }
}

TEST_CASE("knot-inserted rational quadratic tangent maps across nonuniform spans",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-"
          "root][knot]") {
    const std::vector<std::pair<double, double>> profiles{{0.5, 0.5}, {1.0, 0.5}, {2.0, 0.5},
                                                          {0.5, 2.0}, {1.0, 2.0}, {2.0, 2.0},
                                                          {1.0, 0.3}};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};

    for (const double insertionParameter : {0.25, 0.5}) {
        for (const auto &[scale, middleWeight] : profiles) {
            RS_SplineData original{2, false};
            original.type = RS_SplineData::SplineType::ClampedOpen;
            original.controlPoints = {{-2 * scale, 0}, {0, 2 * scale}, {2 * scale, 0}};
            original.knotslist = {0, 0, 0, 1, 1, 1};
            original.weights = {1, middleWeight, 1};

            RS_SplineData inserted{2, false};
            inserted.type = RS_SplineData::SplineType::ClampedOpen;
            const double firstWeight = 1.0 - insertionParameter + insertionParameter * middleWeight;
            const double secondWeight = (1.0 - insertionParameter) * middleWeight + insertionParameter;
            inserted.controlPoints = {{-2 * scale, 0},
                                      {-2 * scale * (1.0 - insertionParameter) / firstWeight,
                                       2 * scale * middleWeight * insertionParameter / firstWeight},
                                      {2 * scale * insertionParameter / secondWeight,
                                       2 * scale * middleWeight * (1.0 - insertionParameter) / secondWeight},
                                      {2 * scale, 0}};
            inserted.knotslist = {0, 0, 0, insertionParameter, 1, 1, 1};
            inserted.weights = {1, firstWeight, secondWeight, 1};
            const RS_Spline source{nullptr, inserted};
            REQUIRE(source.validate());

            for (const double parameter : {0.1, insertionParameter, 0.49, 0.5, 0.51, 0.75, 0.9}) {
                const auto originalPoint = evaluateSplineOracle(original, SplineOracle{parameter});
                const auto insertedPoint = evaluateSplineOracle(inserted, SplineOracle{parameter});
                const SplineOracle dx = originalPoint.first - insertedPoint.first;
                const SplineOracle dy = originalPoint.second - insertedPoint.second;
                CHECK(sqrt(dx * dx + dy * dy) < SplineOracle{"1e-12"});
            }

            const double signedDistance = -2.0 * scale / middleWeight;
            const SplineOracle distance{signedDistance};
            const SplineOracle tangentLeft =
                oracleOffsetFactor(inserted, root, step, domainStart, domainEnd, distance, true);
            const SplineOracle tangentRight =
                oracleOffsetFactor(inserted, root, step, domainStart, domainEnd, distance, false);
            const SplineOracle before =
                oracleOffsetFactor(inserted, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
            const SplineOracle after =
                oracleOffsetFactor(inserted, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
            CAPTURE(insertionParameter, scale, middleWeight, signedDistance, tangentLeft, tangentRight, before, after);
            CHECK(abs(tangentLeft) < SplineOracle{"1e-10"});
            CHECK(abs(tangentRight) < SplineOracle{"1e-10"});
            CHECK(before != 0);
            CHECK(after != 0);
            CHECK((before < 0) == (after < 0));

            const double requestedGeometry = 1e-4 * scale;
            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{inserted}, signedDistance,
                                                       requestedGeometry, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
            const auto built = LC_CurveOffset::buildDirectBranches(
                source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, std::abs(signedDistance)), *options,
                LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
            CAPTURE(insertionParameter, scale, middleWeight, built.status, diagnostics.failureStage,
                    diagnostics.failureT0, diagnostics.failureT1, diagnostics.stallIntervals);
            REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(diagnostics.complete);
            std::vector<std::pair<double, double>> rootStalls;
            std::copy_if(diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
                         std::back_inserter(rootStalls), [](const std::pair<double, double> &interval) {
                             return interval.first <= 0.5 && 0.5 <= interval.second;
                         });
            REQUIRE_FALSE(rootStalls.empty());

            std::vector<RS_Vector> endpoints;
            for (const LC_OffsetBranch &branch : built.branches) {
                for (const LC_OffsetCubicPiece &piece : branch.cubicPieces) {
                    endpoints.push_back(piece.bezier.front());
                    endpoints.push_back(piece.bezier.back());
                }
            }
            std::vector<double> mappedParameters{0.5};
            for (const auto &stall : rootStalls) {
                mappedParameters.push_back(stall.first);
                mappedParameters.push_back(stall.second);
            }
            for (const double parameter : mappedParameters) {
                const auto point =
                    oracleOffsetPoint(inserted, SplineOracle{parameter}, step, domainStart, domainEnd, distance);
                const RS_Vector expected{point.first.convert_to<double>(), point.second.convert_to<double>()};
                double nearest = std::numeric_limits<double>::infinity();
                for (const RS_Vector &endpoint : endpoints)
                    nearest = std::min(nearest, endpoint.distanceTo(expected));
                CAPTURE(insertionParameter, scale, middleWeight, parameter, nearest);
                CHECK(nearest <= requestedGeometry);
            }
        }
    }
}

TEST_CASE("double-inserted rational quadratic tangent maps through its knot",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-"
          "root][repeated-knot]") {
    constexpr double middleWeight = 0.3;
    constexpr double firstInsertion = 0.25;
    const double firstWeight =
        1.0 - firstInsertion + firstInsertion * middleWeight;
    const double secondWeight =
        (1.0 - firstInsertion) * middleWeight + firstInsertion;

    RS_SplineData original{2, false};
    original.type = RS_SplineData::SplineType::ClampedOpen;
    original.controlPoints = {{-2, 0}, {0, 2}, {2, 0}};
    original.knotslist = {0, 0, 0, 1, 1, 1};
    original.weights = {1, middleWeight, 1};

    RS_SplineData onceInserted{2, false};
    onceInserted.type = RS_SplineData::SplineType::ClampedOpen;
    onceInserted.controlPoints = {
        {-2, 0},
        {-2 * (1.0 - firstInsertion) / firstWeight,
         2 * middleWeight * firstInsertion / firstWeight},
        {2 * firstInsertion / secondWeight,
         2 * middleWeight * (1.0 - firstInsertion) / secondWeight},
        {2, 0}};
    onceInserted.knotslist = {0, 0, 0, firstInsertion, 1, 1, 1};
    onceInserted.weights = {1, firstWeight, secondWeight, 1};

    RS_SplineData repeated = onceInserted;
    REQUIRE(insertRationalKnot(repeated, 0.5));
    REQUIRE(insertRationalKnot(repeated, 0.5));
    const RS_Spline repeatedSource{nullptr, repeated};
    REQUIRE(repeatedSource.validate());
    REQUIRE(std::count(repeated.knotslist.begin(), repeated.knotslist.end(),
                       0.5) == 2);

    for (const double parameter : {0.1, 0.25, 0.4, 0.5, 0.6, 0.8, 0.9}) {
        const auto originalPoint =
            evaluateSplineOracle(original, SplineOracle{parameter});
        const auto repeatedPoint =
            evaluateSplineOracle(repeated, SplineOracle{parameter});
        const SplineOracle dx = originalPoint.first - repeatedPoint.first;
        const SplineOracle dy = originalPoint.second - repeatedPoint.second;
        CAPTURE(parameter, dx, dy);
        CHECK(sqrt(dx * dx + dy * dy) < SplineOracle{"1e-12"});
    }

    const SplineOracle start{0};
    const SplineOracle end{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const double signedDistance = -2.0 / middleWeight;
    const SplineOracle distance{signedDistance};
    const SplineOracle tangentLeft =
        oracleOffsetFactor(repeated, root, step, start, end, distance, true);
    const SplineOracle tangentRight =
        oracleOffsetFactor(repeated, root, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        repeated, root - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        repeated, root + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(signedDistance, tangentLeft, tangentRight, before, after);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-10"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-10"});
    CHECK(before != 0);
    CHECK(after != 0);
    CHECK((before < 0) == (after < 0));

    const RS_Spline source{nullptr, repeated};
    const double requestedGeometry = 1e-4;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{repeated}, signedDistance,
        requestedGeometry, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.failureStage,
            diagnostics.candidateParameters, diagnostics.stallIntervals);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const bool ownsRoot =
        std::any_of(diagnostics.candidateParameters.begin(),
                    diagnostics.candidateParameters.end(), [](double parameter) {
                        return std::abs(parameter - 0.5) <= 1e-7;
                    }) ||
        std::any_of(diagnostics.stallIntervals.begin(),
                    diagnostics.stallIntervals.end(),
                    [](const auto& interval) {
                        return interval.first <= 0.5 && 0.5 <= interval.second;
                    });
    CHECK(ownsRoot);

    const auto tangentPoint =
        oracleOffsetPoint(repeated, root, step, start, end, distance);
    const RS_Vector expected{tangentPoint.first.convert_to<double>(),
                             tangentPoint.second.convert_to<double>()};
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

TEST_CASE("degree-elevated rational cubic tangent maps to retained output",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational]["
          "tangent-root][degree]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-2, 0}, {-1, 1}, {1, 1}, {2, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights = {1, 2.0 / 3.0, 2.0 / 3.0, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitFactor = oracleOffsetFactor(data, root, step, domainStart, domainEnd, SplineOracle{1});
    const SplineOracle curvature = 1 - unitFactor;
    REQUIRE(abs(curvature) > SplineOracle{"1e-12"});
    const double signedDistance = (1 / curvature).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle tangent = oracleOffsetFactor(data, root, step, domainStart, domainEnd, distance);
    const SplineOracle leftNeighbor =
        oracleOffsetFactor(data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    const SplineOracle rightNeighbor =
        oracleOffsetFactor(data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    CAPTURE(signedDistance, tangent, leftNeighbor, rightNeighbor);
    CHECK(abs(tangent) < SplineOracle{"1e-10"});
    CHECK(leftNeighbor != 0);
    CHECK(rightNeighbor != 0);
    CHECK((leftNeighbor < 0) == (rightNeighbor < 0));

    const LC_OffsetSourceDefinition strictDefinition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-3, false};
    const auto strictOptions = LC_OffsetWorkerTolerance::directOptions(strictDefinition, source);
    REQUIRE(strictOptions);
    LC_CurveOffsetCuspIsolationDiagnostics strictDiagnostics;
    const auto strict = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *strictOptions, LC_CurveOffset::makeDirectSourceBudget(), &strictDiagnostics);
    CAPTURE(strict.status, strictDiagnostics.failureStage, strictDiagnostics.failingRunBoxes,
            strictDiagnostics.failingRunExtent, strictOptions->tolerance.nodeMerge);
    REQUIRE(strict.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(strictDiagnostics.complete);
    const auto strictTangentStall = std::find_if(
        strictDiagnostics.stallIntervals.begin(), strictDiagnostics.stallIntervals.end(),
        [](const std::pair<double, double> &interval) { return interval.first <= .5 && .5 <= interval.second; });
    REQUIRE(strictTangentStall != strictDiagnostics.stallIntervals.end());
    LC_CurveJetBounds strictTangentBounds;
    REQUIRE(source.tryBoundJetForCusp(strictTangentStall->first, strictTangentStall->second, strictTangentBounds,
                                      signedDistance));
    const LC_Interval strictTangentFactor = strictTangentBounds.offsetFactorNumeratorForMotionBound(signedDistance);
    REQUIRE(strictTangentFactor.isValid());
    const double strictTangentMotion =
        std::max(std::abs(strictTangentFactor.lo()), std::abs(strictTangentFactor.hi())) /
        strictTangentBounds.speedSquared().lo() * (strictTangentStall->second - strictTangentStall->first);
    CAPTURE(strictTangentMotion, strictOptions->tolerance.nodeMerge);
    CHECK(strictTangentMotion <= strictOptions->tolerance.nodeMerge);
    const auto nearestStrictEndpoint = [&](const RS_Vector &point) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch &branch : strict.branches) {
            for (const LC_OffsetCubicPiece &piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest, std::min(piece.bezier.front().distanceTo(point), piece.bezier.back().distanceTo(point)));
            }
        }
        return nearest;
    };
    for (const double parameter : {strictTangentStall->first, strictTangentStall->second}) {
        const auto point = oracleOffsetPoint(data, SplineOracle{parameter}, step, domainStart, domainEnd, distance,
                                             parameter == domainEnd);
        const RS_Vector expected{point.first.convert_to<double>(), point.second.convert_to<double>()};
        CHECK(nearestStrictEndpoint(expected) <= strictOptions->tolerance.requestedGeometry);
    }
    const auto strictTangentPoint = oracleOffsetPoint(data, root, step, domainStart, domainEnd, distance);
    const RS_Vector expectedStrictTangent{strictTangentPoint.first.convert_to<double>(),
                                          strictTangentPoint.second.convert_to<double>()};
    CHECK(nearestStrictEndpoint(expectedStrictTangent) <= strictOptions->tolerance.requestedGeometry);

    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-2, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.stallIntervals, diagnostics.candidateParameters,
            diagnostics.failureStage, diagnostics.failingRunBoxes, diagnostics.failingRunExtent,
            diagnostics.failingRunSignChanges, diagnostics.failingRunObserved, diagnostics.isolationBoxesVisited);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto owningStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double> &interval) { return interval.first <= .5 && .5 <= interval.second; });
    REQUIRE(owningStall != diagnostics.stallIntervals.end());

    const auto nearestEndpoint = [&](const RS_Vector &point) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch &branch : built.branches) {
            for (const LC_OffsetCubicPiece &piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest, std::min(piece.bezier.front().distanceTo(point), piece.bezier.back().distanceTo(point)));
            }
        }
        return nearest;
    };
    for (const double parameter : {owningStall->first, owningStall->second}) {
        const auto oraclePoint = oracleOffsetPoint(data, SplineOracle{parameter}, step, domainStart, domainEnd,
                                                   distance, parameter == domainEnd);
        const RS_Vector expected{oraclePoint.first.convert_to<double>(), oraclePoint.second.convert_to<double>()};
        CHECK(nearestEndpoint(expected) <= options->tolerance.requestedGeometry);
    }
    const auto tangentPoint = oracleOffsetPoint(data, root, step, domainStart, domainEnd, distance);
    const RS_Vector expectedTangent{tangentPoint.first.convert_to<double>(), tangentPoint.second.convert_to<double>()};
    CHECK(nearestEndpoint(expectedTangent) <= options->tolerance.requestedGeometry);
}

TEST_CASE("degree-elevated rational tangencies map across degrees and knots",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational]["
          "tangent-root][degree][high-degree]") {
    const RS_SplineData quadratic{2, false};
    RS_SplineData base = quadratic;
    base.type = RS_SplineData::SplineType::ClampedOpen;
    base.controlPoints = {{-2, 0}, {0, 2}, {2, 0}};
    base.knotslist = {0, 0, 0, 1, 1, 1};
    base.weights = {1, 0.5, 1};

    for (const std::size_t targetDegree : {4u, 5u, 6u}) {
        RS_SplineData elevated = base;
        while (elevated.degree < targetDegree) {
            struct HomogeneousPoint {
                double x;
                double y;
                double w;
            };
            const std::size_t oldDegree = elevated.degree;
            const std::size_t oldCount = elevated.controlPoints.size();
            std::vector<HomogeneousPoint> oldPoints;
            oldPoints.reserve(oldCount);
            for (std::size_t i = 0; i < oldCount; ++i) {
                oldPoints.push_back({
                    elevated.controlPoints[i].x * elevated.weights[i],
                    elevated.controlPoints[i].y * elevated.weights[i],
                    elevated.weights[i]});
            }
            std::vector<HomogeneousPoint> newPoints(oldCount + 1);
            newPoints.front() = oldPoints.front();
            newPoints.back() = oldPoints.back();
            const double newDegree = static_cast<double>(oldDegree + 1);
            for (std::size_t i = 1; i <= oldDegree; ++i) {
                const double alpha = static_cast<double>(i) / newDegree;
                const HomogeneousPoint& previous = oldPoints[i - 1];
                const HomogeneousPoint& current = oldPoints[i];
                newPoints[i] = {
                    alpha * previous.x + (1.0 - alpha) * current.x,
                    alpha * previous.y + (1.0 - alpha) * current.y,
                    alpha * previous.w + (1.0 - alpha) * current.w};
            }
            ++elevated.degree;
            elevated.controlPoints.resize(newPoints.size());
            elevated.weights.resize(newPoints.size());
            for (std::size_t i = 0; i < newPoints.size(); ++i) {
                REQUIRE(newPoints[i].w > 0.0);
                elevated.controlPoints[i] = {
                    newPoints[i].x / newPoints[i].w,
                    newPoints[i].y / newPoints[i].w};
                elevated.weights[i] = newPoints[i].w;
            }
            elevated.knotslist.assign(elevated.degree + 1, 0.0);
            elevated.knotslist.insert(elevated.knotslist.end(),
                                      elevated.degree + 1, 1.0);
        }

        RS_SplineData inserted = elevated;
        REQUIRE(insertRationalKnot(inserted, 0.25));
        REQUIRE(insertRationalKnot(inserted, 0.5));
        REQUIRE(insertRationalKnot(inserted, 0.5));
        REQUIRE(std::count(inserted.knotslist.begin(),
                           inserted.knotslist.end(), 0.5) == 2);

        const RS_Spline source{nullptr, inserted};
        REQUIRE(source.validate());
        const SplineOracle start{0};
        const SplineOracle end{1};
        const SplineOracle root{"0.5"};
        const SplineOracle step{"1e-24"};
        for (const double parameter : {0.1, 0.25, 0.5, 0.75, 0.9}) {
            const auto basePoint = evaluateSplineOracle(base, SplineOracle{parameter});
            const auto elevatedPoint =
                evaluateSplineOracle(inserted, SplineOracle{parameter});
            const SplineOracle dx = basePoint.first - elevatedPoint.first;
            const SplineOracle dy = basePoint.second - elevatedPoint.second;
            CAPTURE(targetDegree, parameter, dx, dy);
            CHECK(sqrt(dx * dx + dy * dy) < SplineOracle{"1e-12"});
        }

        const SplineOracle unitFactor =
            oracleOffsetFactor(inserted, root, step, start, end, SplineOracle{1});
        const SplineOracle curvature = 1 - unitFactor;
        REQUIRE(abs(curvature) > SplineOracle{"1e-12"});
        const double signedDistance = (1 / curvature).convert_to<double>();
        const SplineOracle distance{signedDistance};
        const SplineOracle tangent =
            oracleOffsetFactor(inserted, root, step, start, end, distance);
        const SplineOracle before = oracleOffsetFactor(
            inserted, root - SplineOracle{"1e-7"}, step, start, end, distance);
        const SplineOracle after = oracleOffsetFactor(
            inserted, root + SplineOracle{"1e-7"}, step, start, end, distance);
        CAPTURE(targetDegree, signedDistance, tangent, before, after);
        CHECK(abs(tangent) < SplineOracle{"1e-10"});
        CHECK(before != 0);
        CHECK(after != 0);
        CHECK((before < 0) == (after < 0));

        constexpr double requestedGeometry = 1e-2;
        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{inserted}, signedDistance,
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
        CAPTURE(targetDegree, built.status, diagnostics.failureStage,
                diagnostics.candidateParameters, diagnostics.stallIntervals);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        const bool ownsRoot =
            std::any_of(diagnostics.candidateParameters.begin(),
                        diagnostics.candidateParameters.end(), [](double parameter) {
                            return std::abs(parameter - 0.5) <= 1e-7;
                        }) ||
            std::any_of(diagnostics.stallIntervals.begin(),
                        diagnostics.stallIntervals.end(), [](const auto& interval) {
                            return interval.first <= 0.5 && 0.5 <= interval.second;
                        });
        CHECK(ownsRoot);

        const auto tangentPoint =
            oracleOffsetPoint(inserted, root, step, start, end, distance);
        const RS_Vector expected{tangentPoint.first.convert_to<double>(),
                                 tangentPoint.second.convert_to<double>()};
        double nearestEndpoint = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearestEndpoint = std::min(
                    nearestEndpoint,
                    std::min(piece.bezier.front().distanceTo(expected),
                             piece.bezier.back().distanceTo(expected)));
            }
        }
        CAPTURE(targetDegree, nearestEndpoint, requestedGeometry);
        CHECK(nearestEndpoint <= requestedGeometry);
    }
}

TEST_CASE("exact binary rational cubic tangent has bounded output mapping",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][degree][binary]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-6, 0}, {-4, 2}, {4, 2}, {6, 0}};
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    data.weights = {1, .5, .5, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle start{0};
    const SplineOracle end{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitFactor = oracleOffsetFactor(
        data, root, step, start, end, SplineOracle{1});
    const SplineOracle curvature = 1 - unitFactor;
    REQUIRE(abs(curvature) > SplineOracle{"1e-12"});
    const double signedDistance = (1 / curvature).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle tangent = oracleOffsetFactor(
        data, root, step, start, end, distance);
    const SplineOracle left = oracleOffsetFactor(
        data, root - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle right = oracleOffsetFactor(
        data, root + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(signedDistance, tangent, left, right);
    CHECK(abs(tangent) < SplineOracle{"1e-10"});
    CHECK(left != 0);
    CHECK(right != 0);
    CHECK((left < 0) == (right < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-3, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.stallIntervals,
            diagnostics.failingRunExtent, options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto oraclePoint = oracleOffsetPoint(data, root, step, start, end, distance);
    const RS_Vector expected{oraclePoint.first.convert_to<double>(),
                             oraclePoint.second.convert_to<double>()};
    double nearest = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            const auto& p = piece.bezier;
            for (int i = 0; i <= 512; ++i) {
                const double t = i / 512.0;
                const double u = 1.0 - t;
                const RS_Vector sample = p[0] * (u * u * u) +
                    p[1] * (3.0 * u * u * t) + p[2] * (3.0 * u * t * t) +
                    p[3] * (t * t * t);
                nearest = std::min(nearest, sample.distanceTo(expected));
            }
        }
    }
    CAPTURE(expected.x, expected.y, nearest,
            options->tolerance.requestedGeometry);
    CHECK(nearest <= options->tolerance.requestedGeometry);
}

TEST_CASE("rational cubic tangent at a nonuniform knot has bounded ownership",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][knot]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-2, 0}, {-1.6, .4}, {0, 1}, {1.6, .4}, {2, 0}};
    data.knotslist = {0, 0, 0, 0, .5, 1, 1, 1, 1};
    data.weights = {1, 5.0 / 6.0, 2.0 / 3.0, 5.0 / 6.0, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    RS_SplineData bezierData{3, false};
    bezierData.type = RS_SplineData::SplineType::ClampedOpen;
    bezierData.controlPoints = {{-2, 0}, {-1, 1}, {1, 1}, {2, 0}};
    bezierData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    bezierData.weights = {1, 2.0 / 3.0, 2.0 / 3.0, 1};
    for (const double parameter : {.1, .3, .5, .7, .9}) {
        const auto inserted = evaluateSplineOracle(data, SplineOracle{parameter});
        const auto original = evaluateSplineOracle(bezierData, SplineOracle{parameter});
        CAPTURE(parameter,
                (inserted.first - original.first).convert_to<double>(),
                (inserted.second - original.second).convert_to<double>());
        CHECK(sqrt((inserted.first - original.first) * (inserted.first - original.first) +
                   (inserted.second - original.second) * (inserted.second - original.second)) <
              SplineOracle{"1e-12"});
    }

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle tangentLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, true);
    const SplineOracle tangentRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, false);
    const SplineOracle leftNeighbor = oracleOffsetFactor(
        data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    const SplineOracle rightNeighbor = oracleOffsetFactor(
        data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    CAPTURE(signedDistance, tangentLeft, tangentRight, leftNeighbor, rightNeighbor);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-8"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-8"});
    CHECK((leftNeighbor < 0) == (rightNeighbor < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.stallIntervals,
            diagnostics.candidateBoxes, diagnostics.failingRunExtent,
            options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto owningStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(owningStall != diagnostics.stallIntervals.end());
    CHECK(owningStall->first <= .5);
    CHECK(.5 <= owningStall->second);

    double stallMotion = 0.0;
    const auto checkKnotOwnedSpan = [&](const double lo, const double hi,
                                        const bool knotIsLeftEndpoint) {
        LC_CurveJetBounds stallBounds;
        REQUIRE(source.tryBoundJetForCusp(lo, hi, stallBounds, signedDistance));
        const LC_Interval stallFactor =
            stallBounds.offsetFactorNumeratorForMotionBound(signedDistance);
        REQUIRE(stallFactor.isValid());
        REQUIRE(stallBounds.speedSquared().lo() > 0.0);
        stallMotion +=
            std::max(std::abs(stallFactor.lo()), std::abs(stallFactor.hi())) /
            stallBounds.speedSquared().lo() * (hi - lo);
        for (const double parameter : {lo, hi}) {
            if (parameter == .5) {
                const auto value = oracleOffsetFactor(
                    data, SplineOracle{parameter}, step, domainStart, domainEnd,
                    distance, !knotIsLeftEndpoint);
                CHECK(stallFactor.contains(value.convert_to<double>()));
            } else {
                const auto value = oracleOffsetFactor(
                    data, SplineOracle{parameter}, step, domainStart, domainEnd,
                    distance);
                CHECK(stallFactor.contains(value.convert_to<double>()));
            }
        }
    };
    checkKnotOwnedSpan(owningStall->first, .5, false);
    checkKnotOwnedSpan(.5, owningStall->second, true);
    CAPTURE(stallMotion, options->tolerance.nodeMerge);
    CHECK(stallMotion <= options->tolerance.nodeMerge);

    const auto offsetPoint = oracleOffsetPoint(
        data, root, step, domainStart, domainEnd, distance);
    const RS_Vector expected{offsetPoint.first.convert_to<double>(),
                             offsetPoint.second.convert_to<double>()};
    double nearestEndpoint = std::numeric_limits<double>::infinity();
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            nearestEndpoint = std::min(
                nearestEndpoint,
                std::min(piece.bezier.front().distanceTo(expected),
                         piece.bezier.back().distanceTo(expected)));
        }
    }
    CAPTURE(expected.x, expected.y, nearestEndpoint,
            options->tolerance.requestedGeometry);
    CHECK(nearestEndpoint <= options->tolerance.requestedGeometry);
}

TEST_CASE("nonuniform rational knot tangent bounds across binary scales",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][knot][scale]") {
    for (const double scale : {.5, 2.0}) {
        RS_SplineData data{3, false};
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.controlPoints = {{-2 * scale, 0}, {-1.6 * scale, .4 * scale},
                              {0, scale}, {1.6 * scale, .4 * scale},
                              {2 * scale, 0}};
        data.knotslist = {0, 0, 0, 0, .5, 1, 1, 1, 1};
        data.weights = {1, 5.0 / 6.0, 2.0 / 3.0, 5.0 / 6.0, 1};
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());

        const SplineOracle domainStart{0};
        const SplineOracle domainEnd{1};
        const SplineOracle root{"0.5"};
        const SplineOracle step{"1e-24"};
        const auto unitLeft = oracleOffsetFactor(
            data, root, step, domainStart, domainEnd, SplineOracle{1}, true);
        const auto unitRight = oracleOffsetFactor(
            data, root, step, domainStart, domainEnd, SplineOracle{1}, false);
        const auto curvatureLeft = 1 - unitLeft;
        const auto curvatureRight = 1 - unitRight;
        REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
        const double signedDistance =
            (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
        const SplineOracle distance{signedDistance};
        const auto tangentLeft = oracleOffsetFactor(
            data, root, step, domainStart, domainEnd, distance, true);
        const auto tangentRight = oracleOffsetFactor(
            data, root, step, domainStart, domainEnd, distance, false);
        const auto before = oracleOffsetFactor(
            data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd,
            distance);
        const auto after = oracleOffsetFactor(
            data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd,
            distance);
        CAPTURE(scale, signedDistance, tangentLeft, tangentRight, before, after);
        CHECK(abs(tangentLeft) < SplineOracle{"1e-8"});
        CHECK(abs(tangentRight) < SplineOracle{"1e-8"});
        CHECK((before < 0) == (after < 0));

        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance, 1e-4 * scale, false};
        const auto options =
            LC_OffsetWorkerTolerance::directOptions(definition, source);
        REQUIRE(options);
        LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
        const auto built = LC_CurveOffset::buildDirectBranches(
            source,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                            std::abs(signedDistance)),
            *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
        CAPTURE(built.status, diagnostics.failureStage,
                diagnostics.stallIntervals, diagnostics.failingRunExtent,
                options->tolerance.nodeMerge);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(diagnostics.complete);
        const auto stall = std::find_if(
            diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
            [](const std::pair<double, double>& interval) {
                return interval.first <= .5 && .5 <= interval.second;
            });
        REQUIRE(stall != diagnostics.stallIntervals.end());

        double motionBound = 0.0;
        const auto checkKnotSide = [&](const double lo, const double hi,
                                       const bool knotAtLeft) {
            LC_CurveJetBounds bounds;
            REQUIRE(source.tryBoundJetForCusp(lo, hi, bounds, signedDistance));
            const LC_Interval factor =
                bounds.offsetFactorNumeratorForMotionBound(signedDistance);
            REQUIRE(factor.isValid());
            REQUIRE(bounds.speedSquared().lo() > 0.0);
            motionBound +=
                std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                bounds.speedSquared().lo() * (hi - lo);
            for (const double parameter : {lo, hi}) {
                const bool leftLimit = parameter == .5 && !knotAtLeft;
                const auto value = oracleOffsetFactor(
                    data, SplineOracle{parameter}, step, domainStart, domainEnd,
                    distance, leftLimit);
                CHECK(factor.contains(value.convert_to<double>()));
            }
        };
        checkKnotSide(stall->first, .5, false);
        checkKnotSide(.5, stall->second, true);
        CAPTURE(motionBound, options->tolerance.nodeMerge);
        CHECK(motionBound <= options->tolerance.nodeMerge);

        const auto nearestEndpoint = [&](const RS_Vector& point) {
            double nearest = std::numeric_limits<double>::infinity();
            for (const LC_OffsetBranch& branch : built.branches) {
                for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                    nearest = std::min(
                        nearest,
                        std::min(piece.bezier.front().distanceTo(point),
                                 piece.bezier.back().distanceTo(point)));
                }
            }
            return nearest;
        };
        for (const double parameter : {stall->first, .5, stall->second}) {
            const auto point = oracleOffsetPoint(
                data, SplineOracle{parameter}, step, domainStart, domainEnd,
                distance);
            const RS_Vector expected{point.first.convert_to<double>(),
                                     point.second.convert_to<double>()};
            CHECK(nearestEndpoint(expected) <=
                  options->tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("double nonuniform rational knot tangent maps to a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][knot][multiplicity]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-2, 0}, {-1.6, .4}, {-8.0 / 9.0, 2.0 / 3.0},
                          {8.0 / 9.0, 2.0 / 3.0}, {1.6, .4}, {2, 0}};
    data.knotslist = {0, 0, 0, 0, .5, .5, 1, 1, 1, 1};
    data.weights = {1, 5.0 / 6.0, .75, .75, 5.0 / 6.0, 1};
    REQUIRE(data.controlPoints.size() == 6);
    REQUIRE(std::count(data.knotslist.begin(), data.knotslist.end(), .5) == 2);
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    RS_SplineData originalData{3, false};
    originalData.type = RS_SplineData::SplineType::ClampedOpen;
    originalData.controlPoints = {{-2, 0}, {-1.6, .4}, {0, 1}, {1.6, .4}, {2, 0}};
    originalData.knotslist = {0, 0, 0, 0, .5, 1, 1, 1, 1};
    originalData.weights = {1, 5.0 / 6.0, 2.0 / 3.0, 5.0 / 6.0, 1};
    for (const double parameter : {.1, .3, .5, .7, .9}) {
        const auto refinedPoint = evaluateSplineOracle(data, SplineOracle{parameter});
        const auto originalPoint = evaluateSplineOracle(originalData, SplineOracle{parameter});
        CHECK(sqrt((refinedPoint.first - originalPoint.first) *
                   (refinedPoint.first - originalPoint.first) +
                   (refinedPoint.second - originalPoint.second) *
                   (refinedPoint.second - originalPoint.second)) <
              SplineOracle{"1e-12"});
    }

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const auto unitLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, true);
    const auto unitRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, false);
    const auto curvatureLeft = 1 - unitLeft;
    const auto curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const auto tangentLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, true);
    const auto tangentRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, false);
    const auto before = oracleOffsetFactor(
        data, root - SplineOracle{"1e-7"}, step, domainStart, domainEnd,
        distance);
    const auto after = oracleOffsetFactor(
        data, root + SplineOracle{"1e-7"}, step, domainStart, domainEnd,
        distance);
    CAPTURE(signedDistance, tangentLeft, tangentRight, before, after);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-8"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-8"});
    CHECK((before < 0) == (after < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right,
                                                std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.stallIntervals,
            diagnostics.failingRunExtent, diagnostics.failingRunBoxes,
            diagnostics.failingRunSignChanges, diagnostics.failingRunObserved,
            diagnostics.failureSpan, diagnostics.failureT0, diagnostics.failureT1,
            options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto stall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(stall != diagnostics.stallIntervals.end());

    double motionBound = 0.0;
    for (const auto [lo, hi, knotAtLeft] : {
             std::tuple<double, double, bool>{stall->first, .5, false},
             std::tuple<double, double, bool>{.5, stall->second, true}}) {
        LC_CurveJetBounds bounds;
        REQUIRE(source.tryBoundJetForCusp(lo, hi, bounds, signedDistance));
        const LC_Interval factor =
            bounds.offsetFactorNumeratorForMotionBound(signedDistance);
        REQUIRE(factor.isValid());
        REQUIRE(bounds.speedSquared().lo() > 0.0);
        motionBound += std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                       bounds.speedSquared().lo() * (hi - lo);
        for (const double parameter : {lo, hi}) {
            const bool leftLimit = parameter == .5 && !knotAtLeft;
            const auto value = oracleOffsetFactor(
                data, SplineOracle{parameter}, step, domainStart, domainEnd,
                distance, leftLimit);
            CHECK(factor.contains(value.convert_to<double>()));
        }
    }
    CAPTURE(motionBound, options->tolerance.nodeMerge);
    CHECK(motionBound <= options->tolerance.nodeMerge);

    const auto nearestEndpoint = [&](const RS_Vector& point) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest,
                    std::min(piece.bezier.front().distanceTo(point),
                             piece.bezier.back().distanceTo(point)));
            }
        }
        return nearest;
    };
    for (const double parameter : {stall->first, .5, stall->second}) {
        const auto point = oracleOffsetPoint(
            data, SplineOracle{parameter}, step, domainStart, domainEnd, distance);
        const RS_Vector expected{point.first.convert_to<double>(),
                                 point.second.convert_to<double>()};
        CHECK(nearestEndpoint(expected) <= options->tolerance.requestedGeometry);
    }
}

TEST_CASE("alternate rational double-knot tangent maps to a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root][knot][multiplicity]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-3, 0}, {-18.0 / 7.0, 6.0 / 7.0},
                          {-18.0 / 13.0, 18.0 / 13.0},
                          {18.0 / 13.0, 18.0 / 13.0},
                          {18.0 / 7.0, 6.0 / 7.0}, {3, 0}};
    data.knotslist = {0, 0, 0, 0, .5, .5, 1, 1, 1, 1};
    data.weights = {1, .875, .8125, .8125, .875, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    RS_SplineData singleSpan{3, false};
    singleSpan.type = RS_SplineData::SplineType::ClampedOpen;
    singleSpan.controlPoints = {{-3, 0}, {-2, 2}, {2, 2}, {3, 0}};
    singleSpan.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    singleSpan.weights = {1, .75, .75, 1};
    for (const double parameter : {.1, .3, .5, .7, .9}) {
        const auto refined = evaluateSplineOracle(data, SplineOracle{parameter});
        const auto original = evaluateSplineOracle(singleSpan, SplineOracle{parameter});
        CHECK(sqrt((refined.first - original.first) * (refined.first - original.first) +
                   (refined.second - original.second) * (refined.second - original.second)) <
              SplineOracle{"1e-12"});
    }

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle knot{"0.5"};
    const SplineOracle step{"1e-24"};
    const auto unitLeft = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, SplineOracle{1}, true);
    const auto unitRight = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, SplineOracle{1}, false);
    const auto curvatureLeft = 1 - unitLeft;
    const auto curvatureRight = 1 - unitRight;
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-10"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const auto tangentFactor = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, distance);
    const auto leftFactor = oracleOffsetFactor(
        data, knot - SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    const auto rightFactor = oracleOffsetFactor(
        data, knot + SplineOracle{"1e-7"}, step, domainStart, domainEnd, distance);
    CAPTURE(signedDistance, tangentFactor, leftFactor, rightFactor);
    CHECK(abs(tangentFactor) < SplineOracle{"1e-8"});
    CHECK(leftFactor != 0);
    CHECK(rightFactor != 0);
    CHECK((leftFactor < 0) == (rightFactor < 0));

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(signedDistance, built.status, diagnostics.failureStage,
            diagnostics.stallIntervals, diagnostics.failingRunExtent,
            diagnostics.failingRunBoxes, options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto stall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(stall != diagnostics.stallIntervals.end());

    double motionBound = 0.0;
    for (const auto [lo, hi, knotAtLeft] : {
             std::tuple<double, double, bool>{stall->first, .5, false},
             std::tuple<double, double, bool>{.5, stall->second, true}}) {
        LC_CurveJetBounds bounds;
        REQUIRE(source.tryBoundJetForCusp(lo, hi, bounds, signedDistance));
        const auto factor =
            bounds.offsetFactorNumeratorForMotionBound(signedDistance);
        REQUIRE(factor.isValid());
        REQUIRE(bounds.speedSquared().lo() > 0.0);
        motionBound += std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                       bounds.speedSquared().lo() * (hi - lo);
        for (const double parameter : {lo, hi}) {
            const bool leftLimit = parameter == .5 && !knotAtLeft;
            const auto oracle = oracleOffsetFactor(
                data, SplineOracle{parameter}, step, domainStart, domainEnd,
                distance, leftLimit);
            CHECK(factor.contains(oracle.convert_to<double>()));
        }
    }
    CHECK(motionBound <= options->tolerance.nodeMerge);

    for (const double parameter : {stall->first, .5, stall->second}) {
        const auto point = oracleOffsetPoint(
            data, SplineOracle{parameter}, step, domainStart, domainEnd, distance);
        const RS_Vector expected{point.first.convert_to<double>(),
                                 point.second.convert_to<double>()};
        double nearestEndpoint = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearestEndpoint = std::min(
                    nearestEndpoint,
                    std::min(piece.bezier.front().distanceTo(expected),
                             piece.bezier.back().distanceTo(expected)));
            }
        }
        CHECK(nearestEndpoint <= options->tolerance.requestedGeometry);
    }
}

TEST_CASE("unit-weight cubic tangent at a double knot maps as a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][tangent-root][knot][multiplicity]") {
    RS_SplineData data{3, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{0, 1.0 / 8.0}, {1.0 / 6.0, 1.0 / 24.0},
                          {1.0 / 3.0, 0}, {2.0 / 3.0, 0},
                          {5.0 / 6.0, 1.0 / 24.0}, {1, 1.0 / 8.0}};
    data.knotslist = {0, 0, 0, 0, .5, .5, 1, 1, 1, 1};
    data.weights = {1, 1, 1, 1, 1, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle root{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle distance{1};
    for (const double parameter : {.1, .3, .5, .7, .9}) {
        const auto point = evaluateSplineOracle(data, SplineOracle{parameter});
        CHECK(abs(point.first - SplineOracle{parameter}) < SplineOracle{"1e-15"});
        const SplineOracle y{parameter};
        CHECK(abs(point.second - (y - SplineOracle{"0.5"}) *
                                 (y - SplineOracle{"0.5"}) / 2) <
              SplineOracle{"1e-15"});
    }
    const auto tangentLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, true);
    const auto tangentRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, false);
    const auto before = oracleOffsetFactor(
        data, root - SplineOracle{"1e-6"}, step, domainStart, domainEnd,
        distance);
    const auto after = oracleOffsetFactor(
        data, root + SplineOracle{"1e-6"}, step, domainStart, domainEnd,
        distance);
    CAPTURE(tangentLeft, tangentRight, before, after);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-15"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-15"});
    CHECK(before > 0);
    CHECK(after > 0);

    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, 1.0, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.stallIntervals,
            diagnostics.failingRunExtent, options->tolerance.nodeMerge);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);
    const auto stall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && .5 <= interval.second;
        });
    REQUIRE(stall != diagnostics.stallIntervals.end());

    double motionBound = 0.0;
    for (const auto [lo, hi, knotAtLeft] : {
             std::tuple<double, double, bool>{stall->first, .5, false},
             std::tuple<double, double, bool>{.5, stall->second, true}}) {
        LC_CurveJetBounds bounds;
        REQUIRE(source.tryBoundJetForCusp(lo, hi, bounds, 1.0));
        const LC_Interval factor = bounds.offsetFactorNumeratorForMotionBound(1.0);
        REQUIRE(factor.isValid());
        REQUIRE(bounds.speedSquared().lo() > 0.0);
        motionBound += std::max(std::abs(factor.lo()), std::abs(factor.hi())) /
                       bounds.speedSquared().lo() * (hi - lo);
        for (const double parameter : {lo, hi}) {
            const bool leftLimit = parameter == .5 && !knotAtLeft;
            const auto value = oracleOffsetFactor(
                data, SplineOracle{parameter}, step, domainStart, domainEnd,
                distance, leftLimit);
            CHECK(factor.contains(value.convert_to<double>()));
        }
    }
    CAPTURE(motionBound, options->tolerance.nodeMerge);
    CHECK(motionBound <= options->tolerance.nodeMerge);

    const auto nearestEndpoint = [&](const RS_Vector& point) {
        double nearest = std::numeric_limits<double>::infinity();
        for (const LC_OffsetBranch& branch : built.branches) {
            for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
                nearest = std::min(
                    nearest,
                    std::min(piece.bezier.front().distanceTo(point),
                             piece.bezier.back().distanceTo(point)));
            }
        }
        return nearest;
    };
    for (const double parameter : {stall->first, .5, stall->second}) {
        const auto point = oracleOffsetPoint(
            data, SplineOracle{parameter}, step, domainStart, domainEnd, distance);
        const RS_Vector expected{point.first.convert_to<double>(),
                                 point.second.convert_to<double>()};
        CHECK(nearestEndpoint(expected) <= options->tolerance.requestedGeometry);
    }
}

TEST_CASE("nonuniform rational tangent root at a knot remains a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][rational][tangent-root]") {
    RS_SplineData data{2, false};
    data.type = RS_SplineData::SplineType::ClampedOpen;
    data.controlPoints = {{-6, 6}, {-1.5, -3}, {1.5, -3}, {6, 6}};
    data.knotslist = {0, 0, 0, .5, 1, 1, 1};
    data.weights = {1, 2, 2, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());

    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle knot{"0.5"};
    const SplineOracle step{"1e-24"};
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(curvatureLeft > 0);
    REQUIRE(curvatureRight > 0);
    CHECK(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-15"});
    CHECK(abs(curvatureLeft - 1) < SplineOracle{"1e-15"});
    CHECK(abs(curvatureRight - 1) < SplineOracle{"1e-15"});
    const double signedDistance = 1.0;
    const SplineOracle distance{signedDistance};
    const SplineOracle tangentLeft = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, distance, true);
    const SplineOracle tangentRight = oracleOffsetFactor(
        data, knot, step, domainStart, domainEnd, distance, false);
    const SplineOracle leftNeighbor = oracleOffsetFactor(
        data, knot - SplineOracle{"1e-8"}, step, domainStart, domainEnd, distance);
    const SplineOracle rightNeighbor = oracleOffsetFactor(
        data, knot + SplineOracle{"1e-8"}, step, domainStart, domainEnd, distance);
    CAPTURE(signedDistance, tangentLeft, tangentRight, leftNeighbor, rightNeighbor);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-12"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-12"});
    CHECK(leftNeighbor != 0);
    CHECK(rightNeighbor != 0);
    CHECK((leftNeighbor < 0) == (rightNeighbor < 0));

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
            diagnostics.failureSpan, diagnostics.failureT0, diagnostics.failureT1,
            diagnostics.failureStage,
            diagnostics.failingRunBoxes, diagnostics.failingRunExtent,
            diagnostics.failingRunSignChanges, diagnostics.failingRunObserved);
    CHECK(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(diagnostics.complete == (diagnostics.status == LC_CurveOffsetStatus::Ok));
    const bool tangentCandidate = std::any_of(
        diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
        [](const LC_CurveOffsetCuspCandidateBox& box) {
            return std::abs(box.parameter - .5) < 1e-6;
        });
    const bool tangentStall = std::any_of(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [](const std::pair<double, double>& interval) {
            return interval.first <= .5 && interval.second >= .5;
        });
    CHECK((tangentCandidate || tangentStall));

    const auto oraclePoint = oracleOffsetPoint(
        data, knot, step, domainStart, domainEnd, distance, false);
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
