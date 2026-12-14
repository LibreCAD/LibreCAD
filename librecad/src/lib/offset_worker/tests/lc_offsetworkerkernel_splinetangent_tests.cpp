/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Rational spline offsets: C2 knot crossings and bounded tangent stalls.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("C2 rational knot crossings map for degrees three through six and seven knot positions",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][degree-limit]") {
    const std::array<double, 7> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99};
    const std::array<std::pair<double, double>, 14> orientationAndKnotCases{
        {{-1.0, .125}, {-1.0, .23},  {-1.0, .25},  {-1.0, .37},
         {-1.0, .5},   {-1.0, .625}, {-1.0, .75},  {1.0, .125},
         {1.0, .23},   {1.0, .25},   {1.0, .37},   {1.0, .5},
         {1.0, .625},  {1.0, .75}}};
    for (const int degree : {3, 4, 5, 6}) {
      for (const auto& [curvatureSign, knot] : orientationAndKnotCases) {
        RS_SplineData data{degree, false};
        const int controlCount = 2 * degree - 1;
        for (int i = 0; i < controlCount; ++i) {
            const double x = static_cast<double>(i);
            const double y = curvatureSign * (i == degree - 3 ? -5.0 : .001 * x * x * x);
            data.controlPoints.emplace_back(x, y);
            data.weights.push_back(weightPattern[static_cast<std::size_t>(i) %
                                                 weightPattern.size()]);
        }
        data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
        data.knotslist.insert(data.knotslist.end(),
                              static_cast<std::size_t>(degree - 2), knot);
        data.knotslist.insert(data.knotslist.end(),
                              static_cast<std::size_t>(degree + 1), 1.0);
        const RS_Spline source{nullptr, data};
        REQUIRE(source.validate());
        LC_CurveJet leftJet;
        LC_CurveJet rightJet;
        REQUIRE(source.tryEvaluateJet(knot, LC_CurveEvaluationSide::Left, leftJet));
        REQUIRE(source.tryEvaluateJet(knot, LC_CurveEvaluationSide::Right, rightJet));
        const auto curvature = [](const LC_CurveJet& jet) {
            const double speedSquared = jet.first.x * jet.first.x + jet.first.y * jet.first.y;
            return (jet.first.x * jet.second.y - jet.first.y * jet.second.x) /
                   (speedSquared * std::sqrt(speedSquared));
        };
        const double leftCurvature = curvature(leftJet);
        const double rightCurvature = curvature(rightJet);
        CAPTURE(degree, curvatureSign, leftCurvature, rightCurvature);
        REQUIRE(std::isfinite(leftCurvature));
        REQUIRE(std::isfinite(rightCurvature));

        const SplineOracle start{0};
        const SplineOracle end{1};
        const SplineOracle step{"1e-24"};
        const SplineOracle knotParameter{knot};
        const auto leftKnotCurvature =
            oracleSplineCurvatureLimit(data, knotParameter, true);
        const auto rightKnotCurvature =
            oracleSplineCurvatureLimit(data, knotParameter, false);
        REQUIRE(leftKnotCurvature);
        REQUIRE(rightKnotCurvature);
        REQUIRE(abs(*leftKnotCurvature - *rightKnotCurvature) < SplineOracle{"1e-30"});
        const double oracleLeftCurvature = leftKnotCurvature->convert_to<double>();
        const double oracleRightCurvature = rightKnotCurvature->convert_to<double>();
        CHECK(std::abs(leftCurvature - oracleLeftCurvature) <=
              1e-12 * std::max(1.0, std::abs(oracleLeftCurvature)));
        CHECK(std::abs(rightCurvature - oracleRightCurvature) <=
              1e-12 * std::max(1.0, std::abs(oracleRightCurvature)));
        const double signedDistance =
            (2 / (*leftKnotCurvature + *rightKnotCurvature)).convert_to<double>();
        const SplineOracle before = oracleOffsetFactor(
            data, knotParameter - SplineOracle{"1e-7"}, step,
            start, end, SplineOracle{signedDistance});
        const SplineOracle after = oracleOffsetFactor(
            data, knotParameter + SplineOracle{"1e-7"}, step,
            start, end, SplineOracle{signedDistance});
        CAPTURE(degree, curvatureSign, signedDistance, before, after);
        REQUIRE((before < 0) != (after < 0));

        LC_CurveJetBounds leftBounds;
        LC_CurveJetBounds rightBounds;
        REQUIRE(source.tryBoundJetForCusp(knot - 1e-6, knot, leftBounds, signedDistance));
        REQUIRE(source.tryBoundJetForCusp(knot, knot + 1e-6, rightBounds, signedDistance));
        CHECK(leftBounds.rationalCuspIntervalVariationUpperBound >= 0);
        CHECK(rightBounds.rationalCuspIntervalVariationUpperBound >= 0);
        CHECK(leftBounds.rationalCuspIntervalVariationUpperBound +
                  rightBounds.rationalCuspIntervalVariationUpperBound <=
              2);

        const LC_OffsetSourceDefinition definition{
            LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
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
        CAPTURE(degree, curvatureSign, built.status, diagnostics.failureStage,
                diagnostics.candidateParameters, diagnostics.stallIntervals);
        REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
        const auto cubicPoint = [](const std::array<RS_Vector, 4>& bezier,
                                   const double parameter) {
            const double inverse = 1.0 - parameter;
            return bezier[0] * (inverse * inverse * inverse) +
                   bezier[1] * (3.0 * inverse * inverse * parameter) +
                   bezier[2] * (3.0 * inverse * parameter * parameter) +
                   bezier[3] * (parameter * parameter * parameter);
        };
        std::size_t checkedOffsetSamples = 0;
        double maximumOffsetError = 0.0;
        for (const auto& branch : built.branches) {
            for (const auto& piece : branch.cubicPieces) {
                const double localWidth = piece.localU1 - piece.localU0;
                REQUIRE(localWidth > 0.0);
                for (const double fraction : {.2, .5, .8}) {
                    const double localParameter = piece.localU0 + localWidth * fraction;
                    const double sourceParameter = piece.provenance.sourceT0 +
                        (piece.provenance.sourceT1 - piece.provenance.sourceT0) * fraction;
                    const auto expectedPoint = oracleOffsetPoint(
                        data, SplineOracle{sourceParameter}, step, start, end,
                        SplineOracle{signedDistance});
                    const RS_Vector expected{
                        expectedPoint.first.convert_to<double>(),
                        expectedPoint.second.convert_to<double>()};
                    const double error = cubicPoint(piece.bezier, localParameter)
                                             .distanceTo(expected);
                    maximumOffsetError = std::max(maximumOffsetError, error);
                    ++checkedOffsetSamples;
                }
            }
        }
        CAPTURE(degree, curvatureSign, checkedOffsetSamples, maximumOffsetError,
                options->tolerance.requestedGeometry);
        REQUIRE(checkedOffsetSamples > 0);
        CHECK(maximumOffsetError <= options->tolerance.requestedGeometry);
        const double knotPosition = knot;
        const auto candidate = std::find_if(
            diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
            [knotPosition](const LC_CurveOffsetCuspCandidateBox& box) {
                return std::abs(box.parameter - knotPosition) < 1e-8;
            });
        REQUIRE(candidate != diagnostics.candidateBoxes.end());
        CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
        const auto oraclePoint = oracleOffsetPoint(
            data, knotParameter, step, start, end, SplineOracle{signedDistance});
        const RS_Vector expected{oraclePoint.first.convert_to<double>(),
                                 oraclePoint.second.convert_to<double>()};
        double endpointError = std::numeric_limits<double>::infinity();
        for (const auto& branch : built.branches) {
            if (branch.cubicPieces.empty()) continue;
            if (branch.startEnd == LC_OffsetBranchEnd::Cusp) {
                endpointError = std::min(
                    endpointError,
                    branch.cubicPieces.front().bezier.front().distanceTo(expected));
            }
            if (branch.endEnd == LC_OffsetBranchEnd::Cusp) {
                endpointError = std::min(
                    endpointError,
                    branch.cubicPieces.back().bezier.back().distanceTo(expected));
            }
        }
        CAPTURE(degree, curvatureSign, endpointError, options->tolerance.requestedGeometry);
        CHECK(endpointError <= options->tolerance.requestedGeometry);

        const req::Request generationRequest{
            token, req::GenerateSource{definition, {}}};
        const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
        const auto& generated = native(generationReply, 7);
        CAPTURE(degree, curvatureSign, generated.engineStatus,
                generated.refusal, generated.ordinaryStatus,
                generated.ordinary.size());
        REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
        REQUIRE_FALSE(generated.ordinary.empty());
        const auto wire = result::encode(generationReply, generationRequest);
        REQUIRE(wire);
        const auto decoded = result::decode(*wire, generationRequest);
        REQUIRE(decoded);
        const auto& decodedGenerated = native(*decoded, 7);
        CHECK(decodedGenerated.engineStatus == generated.engineStatus);
        CHECK(decodedGenerated.refusal == generated.refusal);
        CHECK(decodedGenerated.ordinaryStatus == generated.ordinaryStatus);
        CHECK(decodedGenerated.ordinary.size() == generated.ordinary.size());

        RS_SplineData cache;
        REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
        const req::Request validationRequest{
            token, req::ValidateSourceCache{cache, definition, {}}};
        const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
        const auto& validated = native(validationReply, 8);
        CAPTURE(degree, curvatureSign, validated.refusal,
                validated.engineStatus, validated.changed);
        CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
        CHECK(validated.changed);
        CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        const auto validationWire = result::encode(validationReply, validationRequest);
        REQUIRE(validationWire);
        const auto decodedValidation = result::decode(*validationWire, validationRequest);
        REQUIRE(decodedValidation);
        const auto& transportedValidation = native(*decodedValidation, 8);
        CHECK(transportedValidation.refusal == validated.refusal);
        CHECK(transportedValidation.changed == validated.changed);
        CHECK(transportedValidation.engineStatus == validated.engineStatus);
      }
    }
}

TEST_CASE("C2 rational knot crossings map across continuous multiplicities",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][multiplicity]") {
    const std::array<double, 11> weightPattern{
        1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const SplineOracle start{0};
    const SplineOracle end{1};
    const SplineOracle derivativeStep{"1e-24"};
    constexpr double knot = .5;

    for (const int degree : {3, 4, 5, 6}) {
        for (int multiplicity = 1; multiplicity <= degree - 2; ++multiplicity) {
            for (const double curvatureSign : {-1.0, 1.0}) {
                RS_SplineData data{degree, false};
                const int controlCount = degree + 1 + multiplicity;
                for (int i = 0; i < controlCount; ++i) {
                    const double x = static_cast<double>(i);
                    const double y = curvatureSign *
                        (i == degree - 3 ? -5.0 : .001 * x * x * x);
                    data.controlPoints.emplace_back(x, y);
                    data.weights.push_back(weightPattern[
                        static_cast<std::size_t>(i) % weightPattern.size()]);
                }
                data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
                data.knotslist.insert(data.knotslist.end(),
                                      static_cast<std::size_t>(multiplicity), knot);
                data.knotslist.insert(data.knotslist.end(),
                                      static_cast<std::size_t>(degree + 1), 1.0);
                const RS_Spline source{nullptr, data};
                CAPTURE(degree, multiplicity, curvatureSign);
                REQUIRE(source.validate());

                const auto leftCurvature = oracleSplineCurvatureLimit(
                    data, SplineOracle{knot}, true);
                const auto rightCurvature = oracleSplineCurvatureLimit(
                    data, SplineOracle{knot}, false);
                REQUIRE(leftCurvature);
                REQUIRE(rightCurvature);
                REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
                const double signedDistance =
                    (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
                REQUIRE(std::isfinite(signedDistance));

                const SplineOracle before = oracleOffsetFactor(
                    data, SplineOracle{knot} - SplineOracle{"1e-7"}, derivativeStep,
                    start, end, SplineOracle{signedDistance});
                const SplineOracle after = oracleOffsetFactor(
                    data, SplineOracle{knot} + SplineOracle{"1e-7"}, derivativeStep,
                    start, end, SplineOracle{signedDistance});
                REQUIRE((before < 0) != (after < 0));

                const LC_OffsetSourceDefinition definition{
                    LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
                const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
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
                        diagnostics.candidateParameters);
                REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
                const auto candidate = std::find_if(
                    diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                    [](const LC_CurveOffsetCuspCandidateBox& box) {
                        return std::abs(box.parameter - knot) < 1e-8;
                    });
                REQUIRE(candidate != diagnostics.candidateBoxes.end());
                CHECK(candidate->kind ==
                      LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
                const auto oraclePoint = oracleOffsetPoint(
                    data, SplineOracle{knot}, derivativeStep, start, end,
                    SplineOracle{signedDistance});
                const RS_Vector expected{oraclePoint.first.convert_to<double>(),
                                         oraclePoint.second.convert_to<double>()};
                double endpointError = std::numeric_limits<double>::infinity();
                for (const auto& branch : built.branches) {
                    if (branch.cubicPieces.empty()) continue;
                    if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                        endpointError = std::min(endpointError,
                            branch.cubicPieces.front().bezier.front().distanceTo(expected));
                    if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                        endpointError = std::min(endpointError,
                            branch.cubicPieces.back().bezier.back().distanceTo(expected));
                }
                CHECK(endpointError <= options->tolerance.requestedGeometry);

                const req::Request generationRequest{
                    token, req::GenerateSource{definition, {}}};
                const auto generatedReply =
                    LC_OffsetWorkerKernel::run(generationRequest);
                const auto& generated = native(generatedReply, 7);
                REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
                const auto generatedWire = result::encode(
                    generatedReply, generationRequest);
                REQUIRE(generatedWire);
                REQUIRE(result::decode(*generatedWire, generationRequest));

                RS_SplineData cache;
                REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                const req::Request validationRequest{
                    token, req::ValidateSourceCache{cache, definition, {}}};
                const auto validationReply =
                    LC_OffsetWorkerKernel::run(validationRequest);
                const auto& validated = native(validationReply, 8);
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

TEST_CASE("rational C2 knot crossing maps in a two-knot layout",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][layout]") {
    const std::array<double, 11> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle derivativeStep{"1e-24"};
    constexpr double targetKnot = .5;

    for (const int degree : {3, 4, 5, 6}) {
        const int multiplicity = degree - 2;
        const int controlCount = degree + 1 + 2 * multiplicity;
        for (const double curvatureSign : {-1.0, 1.0}) {
            RS_SplineData data{degree, false};
            const int curvatureControl = multiplicity + degree - 3;
            for (int i = 0; i < controlCount; ++i) {
                const double x = static_cast<double>(i);
                const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                data.controlPoints.emplace_back(x, y);
                data.weights.push_back(weightPattern[static_cast<std::size_t>(i) % weightPattern.size()]);
            }
            data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
            for (const double knot : {.25, .5})
                data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
            data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
            const RS_Spline source{nullptr, data};
            CAPTURE(degree, multiplicity, curvatureSign, curvatureControl);
            REQUIRE(source.validate());

            const auto leftCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, true);
            const auto rightCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, false);
            REQUIRE(leftCurvature);
            REQUIRE(rightCurvature);
            REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
            const double signedDistance = (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
            REQUIRE(std::isfinite(signedDistance));

            const SplineOracle before = oracleOffsetFactor(data, SplineOracle{targetKnot} - SplineOracle{"1e-7"}, derivativeStep,
                                                           domainStart, domainEnd, SplineOracle{signedDistance});
            const SplineOracle after = oracleOffsetFactor(data, SplineOracle{targetKnot} + SplineOracle{"1e-7"}, derivativeStep,
                                                          domainStart, domainEnd, SplineOracle{signedDistance});
            REQUIRE((before < 0) != (after < 0));

            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
            const auto built = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
            CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters);
            REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
            const auto candidate =
                std::find_if(diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                             [](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
            REQUIRE(candidate != diagnostics.candidateBoxes.end());
            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
            const auto expectedPoint =
                oracleOffsetPoint(data, SplineOracle{targetKnot}, derivativeStep, domainStart, domainEnd, SplineOracle{signedDistance});
            const RS_Vector expected{expectedPoint.first.convert_to<double>(), expectedPoint.second.convert_to<double>()};
            double endpointError = std::numeric_limits<double>::infinity();
            for (const auto& branch : built.branches) {
                if (branch.cubicPieces.empty())
                    continue;
                if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.front().bezier.front().distanceTo(expected));
                if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.back().bezier.back().distanceTo(expected));
            }
            CHECK(endpointError <= options->tolerance.requestedGeometry);

            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            const auto generationWire = result::encode(generationReply, generationRequest);
            REQUIRE(generationWire);
            REQUIRE(result::decode(*generationWire, generationRequest));
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        }
    }
}

TEST_CASE("rational C2 knot crossing maps in an asymmetric two-knot layout",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][layout]") {
    const std::array<double, 11> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle derivativeStep{"1e-24"};
    constexpr double firstKnot = .25;
    constexpr double targetKnot = .65;

    for (const int degree : {3, 4, 5, 6}) {
        const int multiplicity = degree - 2;
        const int controlCount = degree + 1 + 2 * multiplicity;
        for (const double curvatureSign : {-1.0, 1.0}) {
            RS_SplineData data{degree, false};
            const int curvatureControl = multiplicity + degree - 3;
            for (int i = 0; i < controlCount; ++i) {
                const double x = static_cast<double>(i);
                const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                data.controlPoints.emplace_back(x, y);
                data.weights.push_back(weightPattern[static_cast<std::size_t>(i) % weightPattern.size()]);
            }
            data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
            for (const double knot : {firstKnot, targetKnot})
                data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
            data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
            const RS_Spline source{nullptr, data};
            CAPTURE(degree, multiplicity, curvatureSign, curvatureControl, targetKnot);
            REQUIRE(source.validate());

            const auto leftCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, true);
            const auto rightCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, false);
            REQUIRE(leftCurvature);
            REQUIRE(rightCurvature);
            REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
            const double signedDistance = (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
            REQUIRE(std::isfinite(signedDistance));

            const SplineOracle before = oracleOffsetFactor(data, SplineOracle{targetKnot} - SplineOracle{"1e-7"}, derivativeStep,
                                                           domainStart, domainEnd, SplineOracle{signedDistance});
            const SplineOracle after = oracleOffsetFactor(data, SplineOracle{targetKnot} + SplineOracle{"1e-7"}, derivativeStep,
                                                          domainStart, domainEnd, SplineOracle{signedDistance});
            REQUIRE((before < 0) != (after < 0));

            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
            const auto built = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
            CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters);
            REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
            const auto candidate =
                std::find_if(diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                             [](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
            REQUIRE(candidate != diagnostics.candidateBoxes.end());
            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
            const auto expectedPoint =
                oracleOffsetPoint(data, SplineOracle{targetKnot}, derivativeStep, domainStart, domainEnd, SplineOracle{signedDistance});
            const RS_Vector expected{expectedPoint.first.convert_to<double>(), expectedPoint.second.convert_to<double>()};
            double endpointError = std::numeric_limits<double>::infinity();
            for (const auto& branch : built.branches) {
                if (branch.cubicPieces.empty())
                    continue;
                if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.front().bezier.front().distanceTo(expected));
                if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.back().bezier.back().distanceTo(expected));
            }
            CHECK(endpointError <= options->tolerance.requestedGeometry);

            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            const auto generationWire = result::encode(generationReply, generationRequest);
            REQUIRE(generationWire);
            REQUIRE(result::decode(*generationWire, generationRequest));
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        }
    }
}

TEST_CASE("rational C2 knot crossing maps in a three-knot layout",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][layout]") {
    const std::array<double, 11> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle derivativeStep{"1e-24"};
    const std::array<double, 3> interiorKnots{.2, .45, .7};
    constexpr double targetKnot = .7;

    for (const int degree : {3, 4, 5, 6}) {
        const int multiplicity = degree - 2;
        const int controlCount = degree + 1 + 3 * multiplicity;
        for (const double curvatureSign : {-1.0, 1.0}) {
            RS_SplineData data{degree, false};
            const int curvatureControl = 2 * multiplicity + degree - 3;
            for (int i = 0; i < controlCount; ++i) {
                const double x = static_cast<double>(i);
                const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                data.controlPoints.emplace_back(x, y);
                data.weights.push_back(weightPattern[static_cast<std::size_t>(i) % weightPattern.size()]);
            }
            data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
            for (const double knot : interiorKnots)
                data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
            data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
            const RS_Spline source{nullptr, data};
            CAPTURE(degree, multiplicity, curvatureSign, curvatureControl, targetKnot, controlCount);
            REQUIRE(source.validate());

            const auto leftCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, true);
            const auto rightCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, false);
            REQUIRE(leftCurvature);
            REQUIRE(rightCurvature);
            REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
            const double signedDistance = (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
            REQUIRE(std::isfinite(signedDistance));

            const SplineOracle before = oracleOffsetFactor(data, SplineOracle{targetKnot} - SplineOracle{"1e-7"}, derivativeStep,
                                                           domainStart, domainEnd, SplineOracle{signedDistance});
            const SplineOracle after = oracleOffsetFactor(data, SplineOracle{targetKnot} + SplineOracle{"1e-7"}, derivativeStep,
                                                          domainStart, domainEnd, SplineOracle{signedDistance});
            REQUIRE((before < 0) != (after < 0));

            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
            const auto built = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
            CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters);
            REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
            const auto candidate =
                std::find_if(diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                             [](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
            REQUIRE(candidate != diagnostics.candidateBoxes.end());
            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
            const auto expectedPoint =
                oracleOffsetPoint(data, SplineOracle{targetKnot}, derivativeStep, domainStart, domainEnd, SplineOracle{signedDistance});
            const RS_Vector expected{expectedPoint.first.convert_to<double>(), expectedPoint.second.convert_to<double>()};
            double endpointError = std::numeric_limits<double>::infinity();
            for (const auto& branch : built.branches) {
                if (branch.cubicPieces.empty())
                    continue;
                if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.front().bezier.front().distanceTo(expected));
                if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.back().bezier.back().distanceTo(expected));
            }
            CHECK(endpointError <= options->tolerance.requestedGeometry);

            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            const auto generationWire = result::encode(generationReply, generationRequest);
            REQUIRE(generationWire);
            REQUIRE(result::decode(*generationWire, generationRequest));
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        }
    }
}

TEST_CASE("rational C2 knot crossing maps in a four-knot layout",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][layout]") {
    const std::array<double, 11> weightPattern{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle derivativeStep{"1e-24"};
    const std::array<double, 4> interiorKnots{.12, .31, .58, .82};
    constexpr double targetKnot = .82;

    for (const int degree : {3, 4, 5, 6}) {
        const int multiplicity = degree - 2;
        const int controlCount = degree + 1 + 4 * multiplicity;
        for (const double curvatureSign : {-1.0, 1.0}) {
            RS_SplineData data{degree, false};
            const int curvatureControl = 3 * multiplicity + degree - 3;
            for (int i = 0; i < controlCount; ++i) {
                const double x = static_cast<double>(i);
                const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                data.controlPoints.emplace_back(x, y);
                data.weights.push_back(weightPattern[static_cast<std::size_t>(i) % weightPattern.size()]);
            }
            data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
            for (const double knot : interiorKnots)
                data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
            data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
            const RS_Spline source{nullptr, data};
            CAPTURE(degree, multiplicity, curvatureSign, curvatureControl, targetKnot, controlCount);
            REQUIRE(source.validate());

            const auto leftCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, true);
            const auto rightCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, false);
            REQUIRE(leftCurvature);
            REQUIRE(rightCurvature);
            REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
            const double signedDistance = (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
            REQUIRE(std::isfinite(signedDistance));

            const SplineOracle before = oracleOffsetFactor(data, SplineOracle{targetKnot} - SplineOracle{"1e-7"}, derivativeStep,
                                                           domainStart, domainEnd, SplineOracle{signedDistance});
            const SplineOracle after = oracleOffsetFactor(data, SplineOracle{targetKnot} + SplineOracle{"1e-7"}, derivativeStep,
                                                          domainStart, domainEnd, SplineOracle{signedDistance});
            REQUIRE((before < 0) != (after < 0));

            const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
            REQUIRE(options);
            LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
            const auto built = LC_CurveOffset::buildDirectBranches(
                source,
                LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
            CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters);
            REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
            const auto candidate =
                std::find_if(diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                             [](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
            REQUIRE(candidate != diagnostics.candidateBoxes.end());
            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
            const auto expectedPoint =
                oracleOffsetPoint(data, SplineOracle{targetKnot}, derivativeStep, domainStart, domainEnd, SplineOracle{signedDistance});
            const RS_Vector expected{expectedPoint.first.convert_to<double>(), expectedPoint.second.convert_to<double>()};
            double endpointError = std::numeric_limits<double>::infinity();
            for (const auto& branch : built.branches) {
                if (branch.cubicPieces.empty())
                    continue;
                if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.front().bezier.front().distanceTo(expected));
                if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                    endpointError = std::min(endpointError, branch.cubicPieces.back().bezier.back().distanceTo(expected));
            }
            CHECK(endpointError <= options->tolerance.requestedGeometry);

            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            const auto generationWire = result::encode(generationReply, generationRequest);
            REQUIRE(generationWire);
            REQUIRE(result::decode(*generationWire, generationRequest));
            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
            CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
        }
    }
}

TEST_CASE("rational four-knot crossing maps across positive weight profiles",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][weights]") {
    const std::array<std::array<double, 11>, 6> weightProfiles{{
        {{1.0, 1.02, .98, 1.03, .97, 1.01, .99, 1.04, .96, 1.02, .98}},
        {{.72, 1.38, .81, 1.27, .93, 1.46, .76, 1.19, 1.08, .84, 1.31}},
        {{.25, 2.0, .4, 2.5, .35, 2.2, .3, 2.8, 1.7, .45, 2.4}},
        {{.05, 20.0, .1, 10.0, .2, 15.0, .08, 18.0, 5.0, .12, 12.0}},
        {{1e-3, 1e3, 1e-2, 1e2, 1e-1, 10.0, 1.0, 500.0, 2e-3, 200.0, 2.0}},
        {{1e-6, 1e6, 1e-4, 1e4, 1e-2, 1e2, 1.0, 5e5, 2e-6, 2e5, 2.0}},
    }};
    const SplineOracle domainStart{0};
    const SplineOracle domainEnd{1};
    const SplineOracle derivativeStep{"1e-24"};
    const std::array<double, 4> interiorKnots{.12, .31, .58, .82};
    std::size_t oracleCrossingCases = 0;
    std::size_t extremeWeightDirectOutputs = 0;
    std::size_t extremeWeightRefusals = 0;
    std::size_t extremeWeightCertifiedCandidates = 0;
    std::size_t extremeWeightSampledCandidates = 0;
    std::size_t millionWeightCertifiedCandidates = 0;
    std::size_t millionWeightSampledCandidates = 0;
    std::size_t millionWeightRefusals = 0;
    std::array<std::size_t, 3> millionWeightCertifiedByKnot{};
    std::array<std::size_t, 3> millionWeightSampledByKnot{};
    std::array<std::size_t, 3> millionWeightRefusalsByKnot{};

    for (std::size_t profile = 0; profile < weightProfiles.size(); ++profile) {
        const auto& weightPattern = weightProfiles[profile];
        for (std::size_t targetKnotIndex = 0; targetKnotIndex < interiorKnots.size(); ++targetKnotIndex) {
            if (profile == 5 && targetKnotIndex != interiorKnots.size() - 1)
                continue;
            const double targetKnot = interiorKnots[targetKnotIndex];
            for (const int degree : {3, 4, 5, 6}) {
                const int multiplicity = degree - 2;
                const int controlCount = degree + 1 + 4 * multiplicity;
                for (const double curvatureSign : {-1.0, 1.0}) {
                    RS_SplineData data{degree, false};
                    const int curvatureControl = static_cast<int>(targetKnotIndex) * multiplicity + degree - 3;
                    for (int i = 0; i < controlCount; ++i) {
                        const double x = static_cast<double>(i);
                        const double y = curvatureSign * (i == curvatureControl ? -5.0 : .001 * x * x * x);
                        data.controlPoints.emplace_back(x, y);
                        data.weights.push_back(weightPattern[static_cast<std::size_t>(i) % weightPattern.size()]);
                    }
                    data.knotslist.assign(static_cast<std::size_t>(degree + 1), 0.0);
                    for (const double knot : interiorKnots)
                        data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(multiplicity), knot);
                    data.knotslist.insert(data.knotslist.end(), static_cast<std::size_t>(degree + 1), 1.0);
                    const RS_Spline source{nullptr, data};
                    CAPTURE(profile, targetKnotIndex, degree, multiplicity, curvatureSign, curvatureControl, targetKnot, controlCount);
                    REQUIRE(source.validate());

                    const auto leftCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, true);
                    const auto rightCurvature = oracleSplineCurvatureLimit(data, SplineOracle{targetKnot}, false);
                    REQUIRE(leftCurvature);
                    REQUIRE(rightCurvature);
                    REQUIRE(abs(*leftCurvature - *rightCurvature) < SplineOracle{"1e-30"});
                    const double signedDistance = (2 / (*leftCurvature + *rightCurvature)).convert_to<double>();
                    REQUIRE(std::isfinite(signedDistance));

                    const SplineOracle before = oracleOffsetFactor(data, SplineOracle{targetKnot} - SplineOracle{"1e-7"}, derivativeStep,
                                                                   domainStart, domainEnd, SplineOracle{signedDistance});
                    const SplineOracle after = oracleOffsetFactor(data, SplineOracle{targetKnot} + SplineOracle{"1e-7"}, derivativeStep,
                                                                  domainStart, domainEnd, SplineOracle{signedDistance});
                    if ((before < 0) == (after < 0))
                        continue;
                    ++oracleCrossingCases;

                    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
                    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
                    REQUIRE(options);
                    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
                    const auto built = LC_CurveOffset::buildDirectBranches(
                        source,
                        LC_CurveOffset::makeSideRequest(signedDistance > 0 ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right,
                                                        std::abs(signedDistance)),
                        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
                    CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters);
                    if (profile == 5 && built.status != LC_CurveOffsetStatus::Ok) {
                        CHECK(built.status == LC_CurveOffsetStatus::SingularOffset);
                        CHECK(diagnostics.failureStage == LC_CurveOffsetCuspFailureStage::UnresolvedRunBudget);
                        CHECK(built.branches.empty());
                        ++extremeWeightRefusals;
                        continue;
                    }
                    if (profile == 4 && targetKnotIndex != interiorKnots.size() - 1 && built.status != LC_CurveOffsetStatus::Ok) {
                        CHECK(built.status == LC_CurveOffsetStatus::ToleranceNotMet);
                        CHECK(built.branches.empty());
                        ++millionWeightRefusals;
                        ++millionWeightRefusalsByKnot[targetKnotIndex];
                        continue;
                    }
                    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
                    if (profile == 5)
                        ++extremeWeightDirectOutputs;
                    const auto candidate = std::find_if(
                        diagnostics.candidateBoxes.begin(), diagnostics.candidateBoxes.end(),
                        [targetKnot](const LC_CurveOffsetCuspCandidateBox& box) { return std::abs(box.parameter - targetKnot) < 1e-8; });
                    REQUIRE(candidate != diagnostics.candidateBoxes.end());
                    if (profile == 5) {
                        if (candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket) {
                            ++extremeWeightCertifiedCandidates;
                        }
                        else {
                            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::SampledSignChange);
                            ++extremeWeightSampledCandidates;
                        }
                    }
                    else if (profile == 4 && targetKnotIndex != interiorKnots.size() - 1) {
                        if (candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket) {
                            ++millionWeightCertifiedCandidates;
                            ++millionWeightCertifiedByKnot[targetKnotIndex];
                        }
                        else {
                            CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::SampledSignChange);
                            ++millionWeightSampledCandidates;
                            ++millionWeightSampledByKnot[targetKnotIndex];
                        }
                    }
                    else {
                        CHECK(candidate->kind == LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket);
                    }
                    const auto expectedPoint = oracleOffsetPoint(data, SplineOracle{targetKnot}, derivativeStep, domainStart, domainEnd,
                                                                 SplineOracle{signedDistance});
                    const RS_Vector expected{expectedPoint.first.convert_to<double>(), expectedPoint.second.convert_to<double>()};
                    double endpointError = std::numeric_limits<double>::infinity();
                    for (const auto& branch : built.branches) {
                        if (branch.cubicPieces.empty())
                            continue;
                        if (branch.startEnd == LC_OffsetBranchEnd::Cusp)
                            endpointError = std::min(endpointError, branch.cubicPieces.front().bezier.front().distanceTo(expected));
                        if (branch.endEnd == LC_OffsetBranchEnd::Cusp)
                            endpointError = std::min(endpointError, branch.cubicPieces.back().bezier.back().distanceTo(expected));
                    }
                    CHECK(endpointError <= options->tolerance.requestedGeometry);
                    if (profile == 5 ||
                        (profile == 4 && targetKnotIndex != interiorKnots.size() - 1 &&
                         candidate->kind != LC_CurveOffsetCuspCandidateKind::CertifiedUniqueBracket))
                        continue;

                    const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
                    const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
                    const auto& generated = native(generationReply, 7);
                    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
                    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
                    const auto generationWire = result::encode(generationReply, generationRequest);
                    REQUIRE(generationWire);
                    REQUIRE(result::decode(*generationWire, generationRequest));
                    RS_SplineData cache;
                    REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
                    const req::Request validationRequest{token, req::ValidateSourceCache{cache, definition, {}}};
                    const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
                    const auto& validated = native(validationReply, 8);
                    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                    CHECK(validated.changed);
                    CHECK(validated.engineStatus == LC_CurveOffsetStatus::Ok);
                }
            }
        }
    }
    CAPTURE(oracleCrossingCases);
    CHECK(oracleCrossingCases == 136);
    CAPTURE(extremeWeightDirectOutputs, extremeWeightRefusals, extremeWeightCertifiedCandidates,
            extremeWeightSampledCandidates, millionWeightCertifiedCandidates, millionWeightSampledCandidates,
            millionWeightRefusals);
    CHECK(extremeWeightDirectOutputs == 4);
    CHECK(extremeWeightRefusals == 2);
    CHECK(extremeWeightCertifiedCandidates == 2);
    CHECK(extremeWeightSampledCandidates == 2);
    CAPTURE(millionWeightCertifiedByKnot, millionWeightSampledByKnot, millionWeightRefusalsByKnot);
    CHECK(millionWeightCertifiedCandidates == 14);
    CHECK(millionWeightSampledCandidates == 4);
    CHECK(millionWeightRefusals == 2);
    CHECK(millionWeightCertifiedByKnot[0] == 4);
    CHECK(millionWeightCertifiedByKnot[1] == 4);
    CHECK(millionWeightCertifiedByKnot[2] == 6);
    CHECK(millionWeightSampledByKnot[0] == 2);
    CHECK(millionWeightSampledByKnot[1] == 2);
    CHECK(millionWeightSampledByKnot[2] == 0);
    CHECK(millionWeightRefusalsByKnot[0] == 0);
    CHECK(millionWeightRefusalsByKnot[1] == 0);
    CHECK(millionWeightRefusalsByKnot[2] == 2);
}

TEST_CASE("rational spline knot sign jump is not certified as a cusp",
          "[lc-offsetcurve][worker-kernel][spline-variant][rational][knot][refusal]") {
    RS_SplineData data{6, false};
    data.controlPoints = {{0, 0}, {1, -1}, {2, 1}, {3, 2}, {4, 1}, {5, 0}, {6, 0}, {7, -2}, {8, -1}, {9, 1}, {10, 2}, {11, 0}};
    data.weights = {1.0, 1.2, .9, 1.1, .8, 1.3, 1.0, .7, 1.4, .9, 1.2, .8};
    data.knotslist = {0, 0, 0, 0, 0, 0, 0, .5, .5, .5, .5, .5, 1, 1, 1, 1, 1, 1, 1};
    const RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    LC_CurveJet leftJet;
    LC_CurveJet rightJet;
    REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Left, leftJet));
    REQUIRE(source.tryEvaluateJet(.5, LC_CurveEvaluationSide::Right, rightJet));
    const auto curvature = [](const LC_CurveJet& jet) {
        const double speedSquared = jet.first.x * jet.first.x + jet.first.y * jet.first.y;
        const double cross = jet.first.x * jet.second.y - jet.first.y * jet.second.x;
        return cross / (speedSquared * std::sqrt(speedSquared));
    };
    const double leftCurvature = curvature(leftJet);
    const double rightCurvature = curvature(rightJet);
    CAPTURE(leftCurvature, rightCurvature, leftJet, rightJet);
    REQUIRE(std::isfinite(leftCurvature));
    REQUIRE(std::isfinite(rightCurvature));
    REQUIRE(leftCurvature * rightCurvature < 0.0);
    const double signedDistance = leftCurvature > 0.0
                                      ? 2.0 / leftCurvature
                                      : 2.0 / rightCurvature;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, signedDistance, 1e-4, false};
    const auto options = LC_OffsetWorkerTolerance::directOptions(definition, source);
    REQUIRE(options);

    LC_CurveJetBounds leftBounds;
    LC_CurveJetBounds rightBounds;
    REQUIRE(source.tryBoundJetForCusp(.5 - 1e-6, .5, leftBounds, signedDistance));
    REQUIRE(source.tryBoundJetForCusp(.5, .5 + 1e-6, rightBounds, signedDistance));
    const LC_Interval leftFactor = leftBounds.offsetFactorNumerator(signedDistance);
    const LC_Interval rightFactor = rightBounds.offsetFactorNumerator(signedDistance);
    CAPTURE(leftFactor, rightFactor,
            leftBounds.rationalCuspIntervalVariationUpperBound,
            rightBounds.rationalCuspIntervalVariationUpperBound);
    REQUIRE(leftFactor.excludesZero());
    REQUIRE(rightFactor.excludesZero());
    CHECK((leftFactor.hi() < 0.0) != (rightFactor.hi() < 0.0));

    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        source,
        LC_CurveOffset::makeSideRequest(
            signedDistance > 0.0 ? LC_CurveOffsetSide::Left
                                 : LC_CurveOffsetSide::Right,
            std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.failureStage, diagnostics.candidateParameters,
            diagnostics.failureT0, diagnostics.failureT1);
    CHECK(std::none_of(diagnostics.candidateParameters.begin(),
                       diagnostics.candidateParameters.end(), [](const double parameter) {
                           return std::abs(parameter - .5) < 1e-8;
                       }));
    if (built.status != LC_CurveOffsetStatus::Ok) {
        CHECK(built.branches.empty());
    }
}

TEST_CASE("nonuniform periodic rational seam tangent maps to retained output",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][seam-root][nonuniform][even-root]") {
    RS_Spline base{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{5, -8.660254037844386}, RS_Vector{10, 0},
                                   RS_Vector{5, 8.660254037844386}, RS_Vector{-5, 8.660254037844386},
                                   RS_Vector{-10, 0}, RS_Vector{-5, -8.660254037844386}})
        base.addControlPoint(point);
    base.setKnotVector({0, 0, 0, 0, .5, 2.5, 3, 3, 3, 3});
    REQUIRE(base.validate());
    base.setClosed(true);

    RS_SplineData data = base.getData();
    data.knotslist = {-3, -2.5, -0.5, 0, 0.5, 2.5, 3,
                      3.5, 5.5, 6, 6.5, 8.5, 9};
    const std::vector<RS_Vector> controls{
        {5, -8.660254037844386}, {10, 0},
        {5, 8.660254037844386}, {-5, 8.660254037844386},
        {-10, 0}, {-5, -8.660254037844386}};
    data.controlPoints = controls;
    data.controlPoints.insert(data.controlPoints.end(), controls.begin(),
                              controls.begin() + data.degree);
    const std::vector<double> baseWeights{1.2, 1, 1.2, .8, 1.5, .8};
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
    CAPTURE(curvatureLeft, curvatureRight);
    REQUIRE(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    REQUIRE(abs(curvatureLeft) > SplineOracle{"1e-12"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle seamLeft = oracleOffsetFactor(
        data, end, step, start, end, distance, true);
    const SplineOracle seamRight = oracleOffsetFactor(
        data, start, step, start, end, distance, false);
    const SplineOracle before = oracleOffsetFactor(
        data, end - SplineOracle{"1e-7"}, step, start, end, distance);
    const SplineOracle after = oracleOffsetFactor(
        data, start + SplineOracle{"1e-7"}, step, start, end, distance);
    CAPTURE(baseWeights, signedDistance, seamLeft, seamRight, before, after);
    CHECK(abs(seamLeft) < SplineOracle{"1e-8"});
    CHECK(abs(seamRight) < SplineOracle{"1e-8"});
    REQUIRE(before != 0);
    REQUIRE(after != 0);
    REQUIRE((before < 0) == (after < 0));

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
    CAPTURE(built.status, diagnostics.status, diagnostics.candidateParameters,
            diagnostics.candidateBoxes, diagnostics.stallIntervals,
            diagnostics.failureStage, diagnostics.failureSpan,
            diagnostics.failureT0, diagnostics.failureT1);
    REQUIRE(built.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(diagnostics.complete);

    const auto seamCandidate = std::find_if(
        diagnostics.candidateParameters.begin(), diagnostics.candidateParameters.end(),
        [&](double parameter) {
            return std::abs(parameter - startValue) < 1e-8 ||
                   std::abs(parameter - endValue) < 1e-8;
        });
    REQUIRE(seamCandidate == diagnostics.candidateParameters.end());
    const auto seamStartStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double>& interval) {
            return interval.first <= startValue && interval.second > startValue;
        });
    const auto seamEndStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double>& interval) {
            return interval.first < endValue && interval.second >= endValue;
        });
    REQUIRE(seamStartStall != diagnostics.stallIntervals.end());
    REQUIRE(seamEndStall != diagnostics.stallIntervals.end());
    REQUIRE(seamStartStall != seamEndStall);

    const auto startPoint = oracleOffsetPoint(
        data, start, step, start, end, distance);
    const auto endPoint = oracleOffsetPoint(
        data, end, step, start, end, distance, true);
    const RS_Vector expectedSeam{
        ((startPoint.first + endPoint.first) / 2).convert_to<double>(),
        ((startPoint.second + endPoint.second) / 2).convert_to<double>()};
    std::vector<RS_Vector> outputEndpoints;
    for (const LC_OffsetBranch& branch : built.branches) {
        for (const LC_OffsetCubicPiece& piece : branch.cubicPieces) {
            outputEndpoints.push_back(piece.bezier.front());
            outputEndpoints.push_back(piece.bezier.back());
        }
    }
    const double nearestSeamEndpoint = std::accumulate(
        outputEndpoints.begin(), outputEndpoints.end(),
        std::numeric_limits<double>::infinity(), [&](const double best, const RS_Vector& point) {
            return std::min(best, point.distanceTo(expectedSeam));
        });
    CAPTURE(expectedSeam.x, expectedSeam.y, nearestSeamEndpoint,
            options->tolerance.requestedGeometry);
    CHECK(nearestSeamEndpoint <= options->tolerance.requestedGeometry);

    for (const auto stall : {seamStartStall, seamEndStall}) {
        for (const double parameter : {stall->first, stall->second}) {
            const auto point = oracleOffsetPoint(
                data, SplineOracle{parameter}, step, start, end, distance,
                parameter == endValue);
            const RS_Vector expected{point.first.convert_to<double>(),
                                     point.second.convert_to<double>()};
            const double nearest = std::accumulate(
                outputEndpoints.begin(), outputEndpoints.end(),
                std::numeric_limits<double>::infinity(), [&](const double best, const RS_Vector& output) {
                    return std::min(best, output.distanceTo(expected));
                });
            CAPTURE(parameter, nearest);
            CHECK(nearest <= options->tolerance.requestedGeometry);
        }
    }
}

TEST_CASE("periodic rational tangent root is isolated as a bounded stall",
          "[lc-offsetcurve][worker-kernel][spline-variant][oracle][periodic]["
          "rational][tangent-root]") {
  struct Fixture {
    int degree;
    std::vector<RS_Vector> controls;
    std::vector<double> knots;
    std::vector<double> weights;
  };
  const std::vector<Fixture> fixtures{
      {3,
       {{0, 0}, {30, -15}, {55, 15}, {15, 35}},
       {0, 0, 0, 0, 1, 1, 1, 1},
       {1, .8, 1.2, 1.5}},
      {3,
       {{0, 0}, {30, -15}, {55, 15}, {15, 35}},
       {0, 0, 0, 0, 1, 1, 1, 1},
       {1, .7, 1.4, 1.1}},
      {3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}},
       {0, 0, 0, 0, .5, 2, 3, 3, 3, 3},
       {1, .8, 1.2, 1.5, 1.2, .8}},
      {3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}},
       {0, 0, 0, 0, .5, 2, 3, 3, 3, 3},
       {1, .7, 1.4, 1.7, 1.4, .7}},
      {2,
       {{0, 0}, {25, -10}, {55, 5}, {50, 35}, {15, 40}},
       {0, 0, 0, .33, .66, 1, 1, 1},
       {1, .8, 1.2, 1.5, 1.1}},
      {2,
       {{0, 0}, {25, -10}, {55, 5}, {60, 25}, {35, 45}, {5, 35}},
       {0, 0, 0, .5, 2, 2.5, 3, 3, 3},
       {1, .7, 1.3, 1.6, 1.2, .9}},
      {2,
       {{0, 0}, {25, -10}, {55, 5}, {60, 25}, {35, 45}, {5, 35}},
       {0, 0, 0, .5, 2, 2.5, 3, 3, 3},
       {1, .9, 1.4, 1.1, .8, 1.3}},
      {4,
       {{0, 0}, {20, -15}, {45, -5}, {55, 20}, {40, 45}, {10, 50}, {-15, 25}},
       {0, 0, 0, 0, 0, .25, .75, 1, 1, 1, 1, 1},
       {1, .8, 1.2, 1.5, 1.1, .9, 1.3}},
      {5,
       {{0, 0}, {15, -18}, {38, -12}, {55, 4}, {58, 27}, {38, 46}, {10, 52}, {-14, 28}},
       {0, 0, 0, 0, 0, 0, .25, .75, 1, 1, 1, 1, 1, 1},
       {1, .8, 1.2, 1.5, 1.1, .9, 1.3, 1.05}},
      {6,
       {{0, 0}, {12, -18}, {32, -20}, {50, -8}, {60, 10}, {55, 32}, {38, 48}, {13, 53}, {-12, 35}},
       {0, 0, 0, 0, 0, 0, 0, .25, .75, 1, 1, 1, 1, 1, 1, 1},
       {1, .8, 1.2, 1.5, 1.1, .9, 1.3, 1.05, .95}}};
  for (const Fixture &fixture : fixtures) {
    const std::vector<double> &baseWeights = fixture.weights;
    RS_Spline source{nullptr, RS_SplineData{fixture.degree, false}};
    for (const RS_Vector &point : fixture.controls)
      source.addControlPoint(point);
    source.setKnotVector(fixture.knots);
    REQUIRE(source.validate());
    source.setClosed(true);
    REQUIRE(source.isClosed());
    RS_SplineData original = source.getData();
    original.weights = baseWeights;
    original.weights.insert(original.weights.end(), baseWeights.begin(),
                            baseWeights.begin() + original.degree);
    RS_Spline rationalSource{nullptr, original};
    REQUIRE(rationalSource.validate());
    REQUIRE(rationalSource.isClosed());

    double domainStartValue = 0.0;
    double domainEndValue = 0.0;
    REQUIRE(
        rationalSource.getParameterDomain(domainStartValue, domainEndValue));
    const SplineOracle domainStart{domainStartValue};
    const SplineOracle domainEnd{domainEndValue};
    const std::vector<double> originalBreaks =
        rationalSource.getBreakParameters();
    SplineOracle bestParameter{};
    SplineOracle bestMagnitude{0};
    for (std::size_t span = 0; span + 1 < originalBreaks.size(); ++span) {
      const double aValue = originalBreaks[span];
      const double bValue = originalBreaks[span + 1];
      if (!(aValue < bValue))
        continue;
      const SplineOracle a{aValue};
      const SplineOracle width{bValue - aValue};
      const SplineOracle derivativeStep = width * SplineOracle{"1e-20"};
      const auto curvatureMagnitude = [&](const SplineOracle &t) {
        return abs(1 - oracleOffsetFactor(original, t, derivativeStep,
                                          domainStart, domainEnd,
                                          SplineOracle{1}));
      };
      constexpr int samples = 128;
      int bestSample = 0;
      SplineOracle spanBest{0};
      for (int sample = 2; sample < samples - 1; ++sample) {
        const SplineOracle t = a + width * sample / samples;
        const SplineOracle magnitude = curvatureMagnitude(t);
        if (magnitude > spanBest) {
          spanBest = magnitude;
          bestSample = sample;
        }
      }
      if (bestSample == 0 || spanBest <= bestMagnitude)
        continue;
      SplineOracle lo = a + width * (bestSample - 1) / samples;
      SplineOracle hi = a + width * (bestSample + 1) / samples;
      const SplineOracle golden{"0.61803398874989484820458683436563811772"};
      SplineOracle x1 = hi - golden * (hi - lo);
      SplineOracle x2 = lo + golden * (hi - lo);
      SplineOracle f1 = curvatureMagnitude(x1);
      SplineOracle f2 = curvatureMagnitude(x2);
      for (int iteration = 0; iteration < 120; ++iteration) {
        if (f1 < f2) {
          lo = x1;
          x1 = x2;
          f1 = f2;
          x2 = lo + golden * (hi - lo);
          f2 = curvatureMagnitude(x2);
        } else {
          hi = x2;
          x2 = x1;
          f2 = f1;
          x1 = hi - golden * (hi - lo);
          f1 = curvatureMagnitude(x1);
        }
      }
      const SplineOracle parameter = (lo + hi) / 2;
      const SplineOracle magnitude = curvatureMagnitude(parameter);
      if (magnitude > bestMagnitude) {
        bestMagnitude = magnitude;
        bestParameter = parameter;
      }
    }
    REQUIRE(bestMagnitude > 0);
    const RS_SplineData data = rationalSource.getData();
    const SplineOracle root = bestParameter;
    const SplineOracle step{"1e-24"};
    const auto seamStart = evaluateSplineOracle(data, domainStart);
    const auto seamEnd = evaluateSplineOracle(data, domainEnd);
    CHECK(sqrt((seamStart.first - seamEnd.first) *
                   (seamStart.first - seamEnd.first) +
               (seamStart.second - seamEnd.second) *
                   (seamStart.second - seamEnd.second)) <
          SplineOracle{"1e-12"});
    const SplineOracle startStep =
        oracleStencilStep(data, domainStart, step, false, true, 2);
    const SplineOracle endStep =
        oracleStencilStep(data, domainEnd, step, true, false, 2);
    const auto startOne = evaluateSplineOracle(data, domainStart + startStep);
    const auto startTwo =
        evaluateSplineOracle(data, domainStart + 2 * startStep);
    const auto endOne = evaluateSplineOracle(data, domainEnd - endStep);
    const auto endTwo = evaluateSplineOracle(data, domainEnd - 2 * endStep);
    const SplineOracle startDx =
        (-3 * seamStart.first + 4 * startOne.first - startTwo.first) /
        (2 * startStep);
    const SplineOracle startDy =
        (-3 * seamStart.second + 4 * startOne.second - startTwo.second) /
        (2 * startStep);
    const SplineOracle endDx =
        (3 * seamEnd.first - 4 * endOne.first + endTwo.first) / (2 * endStep);
    const SplineOracle endDy =
        (3 * seamEnd.second - 4 * endOne.second + endTwo.second) /
        (2 * endStep);
    CHECK(sqrt((startDx - endDx) * (startDx - endDx) +
               (startDy - endDy) * (startDy - endDy)) < SplineOracle{"1e-8"});
    const SplineOracle seamLeft = oracleOffsetFactor(
        data, domainEnd, step, domainStart, domainEnd, SplineOracle{1}, true);
    const SplineOracle seamRight =
        oracleOffsetFactor(data, domainStart, step, domainStart, domainEnd,
                           SplineOracle{1}, false);
    CAPTURE(fixture.degree, seamLeft, seamRight);
    if (fixture.degree >= 3)
      CHECK(abs(seamLeft - seamRight) < SplineOracle{"1e-8"});
    else
      CHECK(abs(seamLeft - seamRight) > SplineOracle{"1e-3"});
    const SplineOracle unitLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, true);
    const SplineOracle unitRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, SplineOracle{1}, false);
    const SplineOracle curvatureLeft = 1 - unitLeft;
    const SplineOracle curvatureRight = 1 - unitRight;
    REQUIRE(curvatureLeft != 0);
    REQUIRE(curvatureRight != 0);
    CHECK(abs(curvatureLeft - curvatureRight) < SplineOracle{"1e-8"});
    const double signedDistance =
        (2 / (curvatureLeft + curvatureRight)).convert_to<double>();
    const SplineOracle distance{signedDistance};
    const SplineOracle tangentLeft = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, true);
    const SplineOracle tangentRight = oracleOffsetFactor(
        data, root, step, domainStart, domainEnd, distance, false);
    const SplineOracle leftNeighbor =
        oracleOffsetFactor(data, root - SplineOracle{"1e-7"}, step, domainStart,
                           domainEnd, distance);
    const SplineOracle rightNeighbor =
        oracleOffsetFactor(data, root + SplineOracle{"1e-7"}, step, domainStart,
                           domainEnd, distance);
    const double rootValue = root.convert_to<double>();
    CAPTURE(baseWeights, rootValue, signedDistance, tangentLeft, tangentRight,
            leftNeighbor, rightNeighbor);
    CHECK(abs(tangentLeft) < SplineOracle{"1e-8"});
    CHECK(abs(tangentRight) < SplineOracle{"1e-8"});
    CHECK(leftNeighbor != 0);
    CHECK(rightNeighbor != 0);
    CHECK((leftNeighbor < 0) == (rightNeighbor < 0));
    const auto rootBreak = std::upper_bound(originalBreaks.begin(),
                                            originalBreaks.end(), rootValue);
    REQUIRE(rootBreak != originalBreaks.begin());
    REQUIRE(rootBreak != originalBreaks.end());
    const double spanStart = *(rootBreak - 1);
    const double spanEnd = *rootBreak;
    const double rootRadius =
        0.25 * std::min(rootValue - spanStart, spanEnd - rootValue);
    LC_CurveJetBounds rootBounds;
    REQUIRE(rationalSource.tryBoundJetForCusp(rootValue - rootRadius,
                                              rootValue + rootRadius,
                                              rootBounds, signedDistance));
    CAPTURE(rootBounds.rationalCuspRootVariationUpperBound,
            rootBounds.offsetFactorNumerator(signedDistance).lo(),
            rootBounds.offsetFactorNumerator(signedDistance).hi());
    CHECK(rootBounds.rationalCuspRootVariationUpperBound >= 2);
    CHECK(rootBounds.offsetFactorNumerator(signedDistance).lo() <= 0.0);
    CHECK(rootBounds.offsetFactorNumerator(signedDistance).hi() >= 0.0);
    const double rootFreeA = rootValue + 0.001 * (spanEnd - rootValue);
    const double rootFreeB = rootValue + 0.002 * (spanEnd - rootValue);
    LC_CurveJetBounds rootFreeBounds;
    REQUIRE(rationalSource.tryBoundJetForCusp(rootFreeA, rootFreeB,
                                              rootFreeBounds, signedDistance));
    CHECK(rootFreeBounds.rationalCuspNoRootCertified);

    const LC_OffsetSourceDefinition definition{LC_OffsetSourceGeometry{data},
                                               signedDistance, 1e-4, false};
    const auto options =
        LC_OffsetWorkerTolerance::directOptions(definition, rationalSource);
    REQUIRE(options);
    LC_CurveOffsetCuspIsolationDiagnostics diagnostics;
    const auto built = LC_CurveOffset::buildDirectBranches(
        rationalSource,
        LC_CurveOffset::makeSideRequest(signedDistance > 0
                                            ? LC_CurveOffsetSide::Left
                                            : LC_CurveOffsetSide::Right,
                                        std::abs(signedDistance)),
        *options, LC_CurveOffset::makeDirectSourceBudget(), &diagnostics);
    CAPTURE(built.status, diagnostics.status, diagnostics.stallIntervals,
            diagnostics.candidateBoxes, diagnostics.failureSpan,
            diagnostics.failureT0, diagnostics.failureT1,
            diagnostics.failureStage, diagnostics.isolationBoxesVisited,
            diagnostics.failingRunBoxes, diagnostics.failingRunExtent,
            diagnostics.failingRunObserved);
    CHECK(built.status == LC_CurveOffsetStatus::Ok);
    CHECK(diagnostics.complete);
    const auto owningStall = std::find_if(
        diagnostics.stallIntervals.begin(), diagnostics.stallIntervals.end(),
        [&](const std::pair<double, double> &interval) {
          return interval.first <= rootValue && rootValue <= interval.second;
        });
    REQUIRE(owningStall != diagnostics.stallIntervals.end());
    CHECK(spanStart <= owningStall->first);
    CHECK(owningStall->second <= spanEnd);
    const auto nearestPieceEndpoint = [&](const RS_Vector &point) {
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
    for (const auto &stall : diagnostics.stallIntervals) {
      const auto stallStart =
          oracleOffsetPoint(data, SplineOracle{stall.first}, step, domainStart,
                            domainEnd, distance);
      const auto stallEnd =
          oracleOffsetPoint(data, SplineOracle{stall.second}, step, domainStart,
                            domainEnd, distance, true);
      const RS_Vector expectedStart{stallStart.first.convert_to<double>(),
                                    stallStart.second.convert_to<double>()};
      const RS_Vector expectedEnd{stallEnd.first.convert_to<double>(),
                                  stallEnd.second.convert_to<double>()};
      CHECK(nearestPieceEndpoint(expectedStart) <=
            options->tolerance.requestedGeometry);
      CHECK(nearestPieceEndpoint(expectedEnd) <=
            options->tolerance.requestedGeometry);
    }
    const auto oraclePoint =
        oracleOffsetPoint(data, root, step, domainStart, domainEnd, distance);
    const RS_Vector expectedPoint{oraclePoint.first.convert_to<double>(),
                                  oraclePoint.second.convert_to<double>()};
    const double nearestRootEndpoint = nearestPieceEndpoint(expectedPoint);
    CAPTURE(expectedPoint.x, expectedPoint.y, nearestRootEndpoint,
            options->tolerance.requestedGeometry,
            diagnostics.isolationBoxesVisited);
    CHECK(nearestRootEndpoint <= options->tolerance.requestedGeometry);
  }
}
