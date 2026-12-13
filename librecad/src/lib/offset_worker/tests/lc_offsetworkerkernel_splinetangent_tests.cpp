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
