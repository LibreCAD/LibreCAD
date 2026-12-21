/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Spline and fit-point cache promotion and exact normal checks.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("spline and fit-point caches promote on both signed offset sides",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData rationalQuadratic{2, false};
    rationalQuadratic.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    rationalQuadratic.knotslist = {0, 0, 0, 1, 1, 1};
    rationalQuadratic.weights = {1, .7, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 3> sources{
        LC_OffsetSourceGeometry{rationalQuadratic},
        LC_OffsetSourceGeometry{cubic},
        LC_OffsetSourceGeometry{fitPoints}
    };
    for (const auto& source : sources) {
        CAPTURE(static_cast<int>(source.kind()));
        for (const double signedDistance : {-.25, .25}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(generated.ordinary.size() == 1);
            REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));
            const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
            const req::Request validationRequest{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        }
    }
}

TEST_CASE("repeated fit-point worker caches follow independent exact normals",
          "[lc-offsetcurve][worker-kernel][source-cache][fit-points][repeated][oracle]") {
    const auto profile = [](std::vector<RS_Vector> points) {
        LC_SplinePointsData data{false, false};
        data.splinePoints = std::move(points);
        return data;
    };
    const LC_SplinePointsData adjacentRepeat =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}});
    const LC_SplinePointsData separatedRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 1}, {3, 1}, {4, 0}});
    const LC_SplinePointsData twoInteriorRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {2, 0}, {3, 1}});
    const LC_SplinePointsData spacedInteriorRepeats =
        profile({{0, 0}, {1, 1}, {1, 1}, {2, 0}, {3, 2}, {4, 0}, {4, 0}, {5, 1}});
    const LC_SplinePointsData nonAdjacentRepeatedLocation =
        profile({{0, 0}, {1, 1}, {2, 0}, {1, 1}, {3, 2}, {4, 0}});
    std::vector<RS_Vector> reversedRepeatedLocationPoints =
        nonAdjacentRepeatedLocation.splinePoints;
    std::reverse(reversedRepeatedLocationPoints.begin(), reversedRepeatedLocationPoints.end());
    const LC_SplinePointsData reversedNonAdjacentRepeatedLocation =
        profile(std::move(reversedRepeatedLocationPoints));
    std::vector<RS_Vector> reversedSpacedPoints = spacedInteriorRepeats.splinePoints;
    std::reverse(reversedSpacedPoints.begin(), reversedSpacedPoints.end());
    const LC_SplinePointsData reversedSpacedRepeats = profile(std::move(reversedSpacedPoints));
    const LC_SplinePointsData leadingRepeat =
        profile({{0, 0}, {0, 0}, {1, 1}, {2, 0}, {3, 1}});
    const LC_SplinePointsData trailingRepeat =
        profile({{0, 0}, {1, 1}, {2, 0}, {3, 1}, {3, 1}});
    const LC_SplinePointsData tripleInteriorRepeat =
        profile({{0, 0}, {1, 1}, {1, 1}, {1, 1}, {2, 0}, {3, 1}});
    const auto rotatedTranslated = [](LC_SplinePointsData data, const double scale = 1.0) {
        const double angle = 37.0 * std::acos(-1.0) / 180.0;
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        for (RS_Vector& point : data.splinePoints) {
            point = {1e6 + scale * (point.x * cosine - point.y * sine),
                     -2e6 + scale * (point.x * sine + point.y * cosine)};
        }
        return data;
    };
    const std::array<std::pair<LC_SplinePointsData, double>, 16> profiles{{
        {adjacentRepeat, 1.0}, {separatedRepeats, 1.0},
        {twoInteriorRepeats, 1.0}, {spacedInteriorRepeats, 1.0},
        {reversedSpacedRepeats, 1.0},
        {leadingRepeat, 1.0}, {trailingRepeat, 1.0}, {tripleInteriorRepeat, 1.0},
        {rotatedTranslated(adjacentRepeat), 1.0},
        {rotatedTranslated(separatedRepeats), 1.0},
        {rotatedTranslated(spacedInteriorRepeats, 1e-3), 1e-3},
        {rotatedTranslated(reversedSpacedRepeats, 1e-3), 1e-3},
        {nonAdjacentRepeatedLocation, 1.0},
        {reversedNonAdjacentRepeatedLocation, 1.0},
        {rotatedTranslated(nonAdjacentRepeatedLocation, 1e-3), 1e-3},
        {rotatedTranslated(reversedNonAdjacentRepeatedLocation, 1e-3), 1e-3}
    }};
    const auto nearestDistance = [](const RS_Spline& spline, const RS_Vector& point) {
        double start = 0.0;
        double end = 0.0;
        if (!spline.getParameterDomain(start, end)) return RS_MAXDOUBLE;
        const auto at = [&](const double parameter, LC_CurveJet& jet) {
            return spline.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet);
        };
        double best = RS_MAXDOUBLE;
        const auto consider = [&](const double parameter) {
            LC_CurveJet jet;
            if (at(parameter, jet)) best = std::min(best, jet.point.distanceTo(point));
        };
        const auto& knots = spline.getData().knotslist;
        for (std::size_t knot = 0; knot + 1 < knots.size(); ++knot) {
            const double low = std::max(start, knots[knot]);
            const double high = std::min(end, knots[knot + 1]);
            if (!(low < high)) continue;
            consider(low);
            consider(high);
            for (int seed = 0; seed <= 16; ++seed) {
                double parameter = low + (high - low) * static_cast<double>(seed) / 16.0;
                for (int iteration = 0; iteration < 20; ++iteration) {
                    LC_CurveJet jet;
                    if (!at(parameter, jet)) break;
                    const RS_Vector residual = jet.point - point;
                    const double first = RS_Vector::dotP(residual, jet.first);
                    const double second = jet.first.squared() +
                        RS_Vector::dotP(residual, jet.second);
                    if (!std::isfinite(first) || !std::isfinite(second) ||
                        std::abs(second) <= std::numeric_limits<double>::epsilon()) break;
                    const double next = std::clamp(parameter - first / second, low, high);
                    if (std::abs(next - parameter) <= 1e-14 * std::max(1.0, std::abs(parameter))) {
                        parameter = next;
                        break;
                    }
                    parameter = next;
                }
                consider(parameter);
            }
        }
        return best;
    };
    RS_SplineData lineData{3, false};
    lineData.controlPoints = {{0, 0}, {1.0 / 3.0, 0}, {2.0 / 3.0, 0}, {1, 0}};
    lineData.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    lineData.weights.assign(4, 1.0);
    RS_Spline lineSpline{nullptr, lineData};
    CHECK(std::abs(nearestDistance(lineSpline, {0.25, 1}) - 1.0) <= 1e-12);
    RS_SplineData quarterCircle{2, false};
    quarterCircle.controlPoints = {{1, 0}, {1, 1}, {0, 1}};
    quarterCircle.knotslist = {0, 0, 0, 1, 1, 1};
    quarterCircle.weights = {1, std::sqrt(0.5), 1};
    RS_Spline circleSpline{nullptr, quarterCircle};
    CHECK(std::abs(nearestDistance(circleSpline, {0, 0}) - 1.0) <= 1e-12);
    for (std::size_t profileIndex = 0; profileIndex < profiles.size(); ++profileIndex) {
        CAPTURE(profileIndex);
        LC_SplinePointsData oracleProfile = profiles[profileIndex].first;
        RS_Vector expectedTranslation{0, 0};
        if (profileIndex == 4) {
            expectedTranslation = oracleProfile.splinePoints.front();
            for (RS_Vector& point : oracleProfile.splinePoints) {
                point.x -= expectedTranslation.x;
                point.y -= expectedTranslation.y;
            }
        } else if (profileIndex >= 8) {
            expectedTranslation = oracleProfile.splinePoints.front();
            for (RS_Vector& point : oracleProfile.splinePoints) {
                point.x -= expectedTranslation.x;
                point.y -= expectedTranslation.y;
            }
            for (RS_Vector& point : oracleProfile.controlPoints) {
                point.x -= 1e6;
                point.y += 2e6;
            }
        }
        const LC_OffsetSourceGeometry source{profiles[profileIndex].first};
        const LC_OffsetSourceGeometry oracleSource{oracleProfile};
        auto sourceEntity = oracleSource.makeEntity();
        REQUIRE(sourceEntity);
        const auto* fitPointSource = dynamic_cast<const LC_SplinePoints*>(sourceEntity.get());
        REQUIRE(fitPointSource);
        for (const double baseDistance : {-.5, -.2, .2, .5}) {
            const double signedDistance = baseDistance * profiles[profileIndex].second;
            CAPTURE(baseDistance, signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const LC_OffsetSourceDefinition oracleDefinition{
                oracleSource, signedDistance, 1e-4, false};
            const auto options = LC_OffsetWorkerTolerance::directOptions(
                oracleDefinition, *fitPointSource);
            if (profileIndex >= 5 && profileIndex <= 7) {
                REQUIRE(options);
            }
            const req::Request generation{token,
                req::GenerateSource{definition, {}}};
            if (!options) {
                const auto rejectedReply = LC_OffsetWorkerKernel::run(generation);
                const auto& rejected = native(rejectedReply, 7);
                CHECK(rejected.engineStatus != LC_CurveOffsetStatus::Ok);
                CHECK(rejected.ordinaryStatus != result::OrdinaryStatus::Complete);
                CHECK(rejected.ordinary.empty());
                continue;
            }
            const auto reply = LC_OffsetWorkerKernel::run(generation);
            const auto& generated = native(reply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());
            const auto centeredReply = LC_OffsetWorkerKernel::run(
                {token, req::GenerateSource{oracleDefinition, {}}});
            const auto& centered = native(centeredReply, 7);
            REQUIRE(centered.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(centered.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(centered.ordinary.size() == generated.ordinary.size());
            for (std::size_t branchIndex = 0; branchIndex < generated.ordinary.size(); ++branchIndex) {
                const auto* worldSpline = std::get_if<RS_SplineData>(
                    &generated.ordinary[branchIndex]);
                const auto* centeredSpline = std::get_if<RS_SplineData>(
                    &centered.ordinary[branchIndex]);
                REQUIRE(worldSpline);
                REQUIRE(centeredSpline);
                REQUIRE(worldSpline->controlPoints.size() == centeredSpline->controlPoints.size());
                REQUIRE(worldSpline->knotslist == centeredSpline->knotslist);
                REQUIRE(worldSpline->weights == centeredSpline->weights);
                for (std::size_t pointIndex = 0; pointIndex < worldSpline->controlPoints.size(); ++pointIndex) {
                    CHECK(worldSpline->controlPoints[pointIndex].distanceTo(
                              centeredSpline->controlPoints[pointIndex] + expectedTranslation) < 1e-7);
                }
            }

            const auto geometry = LC_CurveOffset::buildDirectBranches(
                *fitPointSource,
                LC_CurveOffset::makeSideRequest(
                    signedDistance > 0.0 ? LC_CurveOffsetSide::Left
                                         : LC_CurveOffsetSide::Right,
                    std::abs(signedDistance)),
                *options, LC_CurveOffset::makeDirectSourceBudget());
            REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinary.size() == geometry.branches.size());
            std::vector<std::unique_ptr<RS_Spline>> workerSplines;
            workerSplines.reserve(generated.ordinary.size());
            for (const auto& ordinary : generated.ordinary) {
                const auto* data = std::get_if<RS_SplineData>(&ordinary);
                REQUIRE(data);
                workerSplines.push_back(std::make_unique<RS_Spline>(nullptr, *data));
            }

            RS_SplineData cache;
            REQUIRE(LC_OffsetWorkerSourceCache::combine(generated.ordinary, cache));
            const auto cubicPoint = [](const std::array<RS_Vector, 4>& bezier,
                                       const double parameter) {
                const double inverse = 1.0 - parameter;
                return bezier[0] * (inverse * inverse * inverse) +
                       bezier[1] * (3.0 * inverse * inverse * parameter) +
                       bezier[2] * (3.0 * inverse * parameter * parameter) +
                       bezier[3] * (parameter * parameter * parameter);
            };
            const auto arcDeviation = [](const RS_Vector& point,
                                         const LC_OffsetBranchProvenance& provenance) {
                const double radius = std::abs(provenance.signedDistance);
                const double middle = 0.5 * (provenance.sourceT0 + provenance.sourceT1);
                const double half = 0.5 * std::abs(provenance.sourceT1 - provenance.sourceT0);
                const RS_Vector relative = point - provenance.arcCentre;
                double deviation = std::abs(relative.magnitude() - radius);
                const double angle = std::atan2(relative.y, relative.x);
                const double twoPi = 2.0 * std::acos(-1.0);
                const double unwrapped = angle + twoPi * std::round((middle - angle) / twoPi);
                if (std::abs(unwrapped - middle) > half) {
                    const auto endpoint = [&](const double endpointAngle) {
                        return provenance.arcCentre +
                            RS_Vector{std::cos(endpointAngle), std::sin(endpointAngle)} * radius;
                    };
                    deviation = std::max(deviation, std::min(
                        point.distanceTo(endpoint(provenance.sourceT0)),
                        point.distanceTo(endpoint(provenance.sourceT1))));
                }
                return deviation;
            };
            double maximumDeviation = 0.0;
            double maximumWorkerDeviation = 0.0;
            double maximumSourceEvaluationDeviation = 0.0;
            std::size_t samples = 0;
            for (const auto& branch : geometry.branches) {
                for (std::size_t pieceIndex = 0; pieceIndex < branch.cubicPieces.size(); ++pieceIndex) {
                    const auto& piece = branch.cubicPieces[pieceIndex];
                    const double localWidth = piece.localU1 - piece.localU0;
                    REQUIRE(localWidth > 0.0);
                    for (const double fraction : {.2, .5, .8}) {
                        const double localParameter = piece.localU0 + localWidth * fraction;
                        RS_Vector exactOffset;
                        double deviation = 0.0;
                        if (piece.provenance.arcCentre.valid) {
                            const double angle = piece.provenance.sourceT0 +
                                (piece.provenance.sourceT1 - piece.provenance.sourceT0) * fraction;
                            exactOffset = piece.provenance.arcCentre +
                                RS_Vector{std::cos(angle), std::sin(angle)} * std::abs(signedDistance);
                            deviation = arcDeviation(cubicPoint(piece.bezier, localParameter),
                                                     piece.provenance);
                        } else {
                            const double parameter = piece.provenance.sourceT0 +
                                (piece.provenance.sourceT1 - piece.provenance.sourceT0) * fraction;
                            const std::size_t sourceSpan = piece.provenance.sourceSpan;
                            REQUIRE(sourceSpan < fitPointSource->getSegmentCount());
                            LC_SplinePointsSegment sourceSegment;
                            REQUIRE(fitPointSource->tryGetSegment(sourceSpan, sourceSegment));
                            const double sourceLocal = parameter - static_cast<double>(sourceSpan);
                            RS_Vector sourcePoint;
                            RS_Vector sourceTangent;
                            if (sourceSegment.kind == LC_SplinePointsSegment::Kind::Quadratic) {
                                const double inverse = 1.0 - sourceLocal;
                                sourcePoint = sourceSegment.start * (inverse * inverse) +
                                              sourceSegment.control * (2.0 * inverse * sourceLocal) +
                                              sourceSegment.end * (sourceLocal * sourceLocal);
                                sourceTangent =
                                    (sourceSegment.control - sourceSegment.start) * (2.0 * inverse) +
                                    (sourceSegment.end - sourceSegment.control) * (2.0 * sourceLocal);
                            } else if (sourceSegment.kind == LC_SplinePointsSegment::Kind::Line) {
                                sourcePoint = sourceSegment.start * (1.0 - sourceLocal) +
                                              sourceSegment.end * sourceLocal;
                                sourceTangent = sourceSegment.end - sourceSegment.start;
                            } else {
                                FAIL("A repeated fit-point source unexpectedly contains a point segment");
                            }
                            const double speed = sourceTangent.magnitude();
                            REQUIRE(speed > 0.0);
                            const RS_Vector normal{-sourceTangent.y / speed,
                                                   sourceTangent.x / speed};
                            exactOffset = sourcePoint + normal * signedDistance;
                            LC_CurveJet sourceJet;
                            REQUIRE(fitPointSource->tryEvaluateJet(
                                parameter, LC_CurveEvaluationSide::Interior, sourceJet));
                            maximumSourceEvaluationDeviation = std::max(
                                maximumSourceEvaluationDeviation,
                                sourcePoint.distanceTo(sourceJet.point));
                            deviation = cubicPoint(piece.bezier, localParameter)
                                            .distanceTo(exactOffset);
                        }
                        maximumDeviation = std::max(maximumDeviation, deviation);
                        double workerDeviation = RS_MAXDOUBLE;
                        for (const auto& workerSpline : workerSplines) {
                            workerDeviation = std::min(workerDeviation,
                                nearestDistance(*workerSpline, exactOffset + expectedTranslation));
                        }
                        maximumWorkerDeviation = std::max(maximumWorkerDeviation,
                                                          workerDeviation);
                        ++samples;
                    }
                }
            }
            CAPTURE(maximumDeviation, maximumWorkerDeviation,
                    maximumSourceEvaluationDeviation, samples, geometry.branches.size(),
                    generated.ordinary.size(), cache.controlPoints.size(),
                    options->tolerance.requestedGeometry);
            REQUIRE(samples > 0);
            CHECK(maximumSourceEvaluationDeviation <= 1e-10);
            CHECK(maximumDeviation <= options->tolerance.requestedGeometry);
            CHECK(maximumWorkerDeviation <= options->tolerance.requestedGeometry);

            const req::Request validation{token,
                req::ValidateSourceCache{cache, definition, {}}};
            const auto validationReply = LC_OffsetWorkerKernel::run(validation);
            const auto& validated = native(validationReply, 8);
            CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
            CHECK(validated.changed);
        }
    }
}

TEST_CASE("nonuniform rational spline knot layouts preserve exact cache validation",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData quadratic{2, false};
    quadratic.controlPoints = {{0, 0}, {1, 2}, {2, -1}, {3, 2}, {4, 0}};
    quadratic.knotslist = {0, 0, 0, .3, .7, 1, 1, 1};
    quadratic.weights = {1, .6, 1.8, .8, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {2, 2}, {3, -1}, {4, -1}, {5, 1}};
    cubic.knotslist = {0, 0, 0, 0, .4, .4, 1, 1, 1, 1};
    cubic.weights = {1, .7, 1.4, .9, 1.6, 1};
    const std::array<LC_OffsetSourceGeometry, 2> sources{
        LC_OffsetSourceGeometry{quadratic}, LC_OffsetSourceGeometry{cubic}};

    for (const auto& source : sources) {
        CAPTURE(static_cast<int>(source.kind()));
        REQUIRE(source.isWellFormed());
        for (const double signedDistance : {-.2, .2}) {
            CAPTURE(signedDistance);
            const LC_OffsetSourceDefinition definition{source, signedDistance, 1e-4, false};
            const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
            const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
            const auto& generated = native(generationReply, 7);
            REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE_FALSE(generated.ordinary.empty());

            if (generated.ordinary.size() == 1 &&
                std::holds_alternative<RS_SplineData>(generated.ordinary.front())) {
                const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
                const req::Request validationRequest{token,
                    req::ValidateSourceCache{cache, definition, {}}};
                const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
                const auto& validated = native(validationReply, 8);
                CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
                CHECK(validated.changed);
            } else {
                const RS_SplineData cache = arcCache();
                const req::Request validationRequest{token,
                    req::ValidateSourceCache{cache, definition, {}}};
                const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
                const auto& validated = native(validationReply, 8);
                CHECK(validated.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                CHECK_FALSE(validated.changed);
            }
        }
    }
}

TEST_CASE("smooth internal-knot rational spline produces an exact-promotable cache",
          "[lc-offsetcurve][worker-kernel][source-cache][spline-variant]") {
    RS_SplineData rational{2, false};
    rational.controlPoints = {{0, 0}, {1, .25}, {3, .25}, {4, 0}};
    rational.knotslist = {0, 0, 0, .5, 1, 1, 1};
    rational.weights = {1, .9, 1.1, 1};
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{rational}, .05, 1e-4, false};
    REQUIRE(definition.isWellFormed());

    const req::Request generationRequest{token, req::GenerateSource{definition, {}}};
    const auto generationReply = LC_OffsetWorkerKernel::run(generationRequest);
    const auto& generated = native(generationReply, 7);
    REQUIRE(generated.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(generated.ordinaryStatus == result::OrdinaryStatus::Complete);
    REQUIRE(generated.ordinary.size() == 1);
    REQUIRE(std::holds_alternative<RS_SplineData>(generated.ordinary.front()));

    const auto& cache = std::get<RS_SplineData>(generated.ordinary.front());
    const req::Request validationRequest{token,
        req::ValidateSourceCache{cache, definition, {}}};
    const auto validationReply = LC_OffsetWorkerKernel::run(validationRequest);
    const auto& validated = native(validationReply, 8);
    CHECK(validated.refusal == LC_OffsetCurveRefusal::None);
    CHECK(validated.changed);
}
