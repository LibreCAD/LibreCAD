/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The offset worker kernel: generation, Through and C checks, raw caches, trim adapters, Produce and limits.

#include "lc_offsetworkerkernel_fixture.h"

TEST_CASE("high precision oracle samples conditioned periodic spline tangent minima",
          "[lc-offsetcurve][worker-kernel][spline-variant][periodic][rational][oracle]") {
    const std::array<std::vector<double>, 3> profiles{{
        {1e-6, 1e6, 1e-4, 1e4, 1e-2, 1e2, 1.0},
        {1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6},
        {1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6}
    }};
    for (std::size_t profile = 0; profile < profiles.size(); ++profile) {
        CAPTURE(profile);
        RS_Spline source{nullptr, RS_SplineData{2, false}};
        for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15},
                                       RS_Vector{55, -5}, RS_Vector{70, 20},
                                       RS_Vector{50, 45}, RS_Vector{15, 50},
                                       RS_Vector{-15, 25}})
            source.addControlPoint({point.x + 1000.0, point.y - 2000.0});
        source.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
        REQUIRE(source.validate());
        source.setClosed(true);
        RS_SplineData data = source.getData();
        data.weights = profiles[profile];
        data.weights.insert(data.weights.end(), profiles[profile].begin(),
                            profiles[profile].begin() + data.degree);
        RS_Spline checked{nullptr, data};
        REQUIRE(checked.validate());

        SplineOracle minimumSquared = std::numeric_limits<SplineOracle>::infinity();
        SplineOracle minimumParameter{};
        const std::size_t lastControl = data.controlPoints.size() - 1;
        const SplineOracle domainStart{data.knotslist[data.degree]};
        const SplineOracle domainEnd{data.knotslist[lastControl + 1]};
        RS_Vector hullLow = data.controlPoints.front();
        RS_Vector hullHigh = hullLow;
        for (const RS_Vector& point : data.controlPoints) {
            hullLow = RS_Vector::minimum(hullLow, point);
            hullHigh = RS_Vector::maximum(hullHigh, point);
        }
        const double feature = std::hypot(hullHigh.x - hullLow.x,
                                          hullHigh.y - hullLow.y);
        const double tangentFloor = 64.0 * std::numeric_limits<double>::epsilon() * feature;
        double certifiedSpeedSquared = std::numeric_limits<double>::infinity();
        std::size_t certifiedBoxes = 0;
        bool regularityCertified = true;
        struct SpeedBox { double lo; double hi; unsigned depth; };
        for (std::size_t span = data.degree; span <= lastControl; ++span) {
            const double start = data.knotslist[span];
            const double end = data.knotslist[span + 1];
            if (!(start < end)) continue;
            LC_CurveJetBounds productHull;
            REQUIRE(checked.tryBoundJet(start, end, productHull, true));
            for (int sample = 1; sample < 32; ++sample) {
                LC_CurveJet jet;
                REQUIRE(checked.tryEvaluateJet(
                    start + (end - start) * sample / 32.0,
                    LC_CurveEvaluationSide::Interior, jet));
                const double speedSquared = jet.first.x * jet.first.x +
                                            jet.first.y * jet.first.y;
                const double cross = jet.first.x * jet.second.y -
                                     jet.first.y * jet.second.x;
                const double speedSlack = 1e-12 * std::max(1.0, std::abs(speedSquared));
                const double crossSlack = 1e-12 * std::max(1.0, std::abs(cross));
                CHECK(productHull.speedSquared().lo() <= speedSquared + speedSlack);
                CHECK(productHull.speedSquared().hi() >= speedSquared - speedSlack);
                CHECK(productHull.cross().lo() <= cross + crossSlack);
                CHECK(productHull.cross().hi() >= cross - crossSlack);
            }
            std::vector<SpeedBox> pending{{start, end, 0}};
            while (!pending.empty()) {
                const SpeedBox box = pending.back();
                pending.pop_back();
                LC_CurveJetBounds bounds;
                if (!checked.tryBoundJet(box.lo, box.hi, bounds, true)) {
                    regularityCertified = false;
                    break;
                }
                const LC_Interval speedSquared = bounds.speedSquared();
                if (speedSquared.isValid() && speedSquared.lo() >
                        std::pow(16.0 * tangentFloor / (end - start), 2)) {
                    certifiedSpeedSquared = std::min(certifiedSpeedSquared, speedSquared.lo());
                    ++certifiedBoxes;
                    continue;
                }
                const double middle = box.lo + 0.5 * (box.hi - box.lo);
                if (box.depth >= 48 || !(box.lo < middle && middle < box.hi) ||
                    certifiedBoxes + pending.size() >= 100000) {
                    regularityCertified = false;
                    break;
                }
                pending.push_back({middle, box.hi, box.depth + 1});
                pending.push_back({box.lo, middle, box.depth + 1});
            }
            if (!regularityCertified) break;
        }
        INFO("certified minimum speed squared lower bound=" << certifiedSpeedSquared
             << ", boxes=" << certifiedBoxes);
        REQUIRE(regularityCertified);
        CHECK(certifiedSpeedSquared > 0.0);
        const SplineOracle seamStep = (domainEnd - domainStart) * SplineOracle{"1e-20"};
        const auto startPoint = evaluateSplineOracle(data, domainStart);
        const auto afterStart = evaluateSplineOracle(data, domainStart + seamStep);
        const SplineOracle startDx = (afterStart.first - startPoint.first) / seamStep;
        const SplineOracle startDy = (afterStart.second - startPoint.second) / seamStep;
        const SplineOracle startSpeedSquared = startDx * startDx + startDy * startDy;
        const auto beforeEnd = evaluateSplineOracle(data, domainEnd - seamStep);
        const auto endPoint = evaluateSplineOracle(data, domainEnd);
        const SplineOracle endDx = (endPoint.first - beforeEnd.first) / seamStep;
        const SplineOracle endDy = (endPoint.second - beforeEnd.second) / seamStep;
        const SplineOracle endSpeedSquared = endDx * endDx + endDy * endDy;
        if (startSpeedSquared < minimumSquared) {
            minimumSquared = startSpeedSquared;
            minimumParameter = domainStart;
        }
        if (endSpeedSquared < minimumSquared) {
            minimumSquared = endSpeedSquared;
            minimumParameter = domainEnd;
        }
        for (std::size_t span = data.degree; span <= lastControl; ++span) {
            const SplineOracle start{data.knotslist[span]};
            const SplineOracle end{data.knotslist[span + 1]};
            if (!(start < end)) continue;
            const SplineOracle width = end - start;
            const SplineOracle step = width * SplineOracle{"1e-12"};
            for (int sample = 1; sample < 1024; ++sample) {
                const SplineOracle t = start + width * sample / 1024;
                const SplineOracle speedSquared = oracleSpeedSquared(data, t, step);
                if (speedSquared < minimumSquared) {
                    minimumSquared = speedSquared;
                    minimumParameter = t;
                }
            }
        }
        const std::array<double, 8> signedDistances{{-.25, -.125, -.0625, -.005,
                                                       .005, .0625, .125, .25}};
        for (const double signedDistance : signedDistances) {
            const SplineOracle distance{signedDistance};
            unsigned signChanges = 0;
            double minimumFactor = std::numeric_limits<double>::infinity();
            double maximumFactor = -std::numeric_limits<double>::infinity();
            for (std::size_t span = data.degree; span <= lastControl; ++span) {
                const SplineOracle start{data.knotslist[span]};
                const SplineOracle end{data.knotslist[span + 1]};
                if (!(start < end)) continue;
                const SplineOracle width = end - start;
                std::vector<SplineOracle> parameters;
                parameters.reserve(1200);
                for (int sample = 1; sample < 1024; ++sample)
                    parameters.push_back(start + width * sample / 1024);
                for (int exponent = 4; exponent <= 48; ++exponent) {
                    const SplineOracle fraction{std::ldexp(1.0, -exponent)};
                    parameters.push_back(start + width * fraction);
                    parameters.push_back(end - width * fraction);
                }
                if (start == domainStart) parameters.push_back(start);
                if (end == domainEnd) parameters.push_back(end);
                std::sort(parameters.begin(), parameters.end());
                parameters.erase(std::unique(parameters.begin(), parameters.end()),
                                 parameters.end());
                bool havePrevious = false;
                SplineOracle previous{};
                for (const SplineOracle& t : parameters) {
                    const SplineOracle step = width * SplineOracle{"1e-20"};
                    const SplineOracle factor = oracleOffsetFactor(
                        data, t, step, domainStart, domainEnd, distance,
                        t == end && end != domainEnd);
                    const double factorValue = factor.convert_to<double>();
                    minimumFactor = std::min(minimumFactor, factorValue);
                    maximumFactor = std::max(maximumFactor, factorValue);
                    if (havePrevious && factor != 0 && previous != 0 &&
                        ((factor < 0) != (previous < 0)))
                        ++signChanges;
                    previous = factor;
                    havePrevious = true;
                }
            }
            CAPTURE(profile, signedDistance, signChanges,
                    minimumFactor, maximumFactor);
            if (signedDistance < 0.0) {
                CHECK(signChanges == 0);
                CHECK(minimumFactor > 0.0);
            } else {
                CHECK(signChanges >= 2);
                CHECK(minimumFactor < 0.0);
                CHECK(maximumFactor > 0.0);
            }
        }
        REQUIRE(minimumSquared > 0);
        const double parameter = minimumParameter.convert_to<double>();
        LC_CurveJet nativeJet;
        const auto side = parameter == domainStart.convert_to<double>()
            ? LC_CurveEvaluationSide::Right
            : parameter == domainEnd.convert_to<double>()
                ? LC_CurveEvaluationSide::Left
                : LC_CurveEvaluationSide::Interior;
        REQUIRE(checked.tryEvaluateJet(parameter, side, nativeJet));
        const double oracleSpeed = sqrt(minimumSquared).convert_to<double>();
        const double nativeSpeed = nativeJet.first.magnitude();
        INFO("oracle sampled min speed=" << oracleSpeed << " at t=" << parameter);
        CHECK(oracleSpeed > 2.2e-10);
        CHECK(oracleSpeed < 2.7e-10);
        CHECK(std::abs(oracleSpeed - nativeSpeed) <=
              std::max(1e-12, oracleSpeed * 1e-5));
    }
}

TEST_CASE("one-sided spline oracle jets converge at repeated knots and periodic seams",
          "[lc-offsetcurve][worker-kernel][spline-variant][periodic][rational][oracle][knot][seam]") {
    using OracleJet = std::array<SplineOracle, 4>;
    const auto jet = [](const RS_SplineData& data, const SplineOracle& parameter,
                        const SplineOracle& step, const int side) {
        const auto point = evaluateSplineOracle(data, parameter);
        if (side > 0) {
            const auto one = evaluateSplineOracle(data, parameter + step);
            const auto two = evaluateSplineOracle(data, parameter + 2 * step);
            const auto three = evaluateSplineOracle(data, parameter + 3 * step);
            return OracleJet{(-3 * point.first + 4 * one.first - two.first) / (2 * step),
                             (-3 * point.second + 4 * one.second - two.second) / (2 * step),
                             (2 * point.first - 5 * one.first + 4 * two.first - three.first) /
                                 (step * step),
                             (2 * point.second - 5 * one.second + 4 * two.second - three.second) /
                                 (step * step)};
        }
        if (side < 0) {
            const auto one = evaluateSplineOracle(data, parameter - step);
            const auto two = evaluateSplineOracle(data, parameter - 2 * step);
            const auto three = evaluateSplineOracle(data, parameter - 3 * step);
            return OracleJet{(3 * point.first - 4 * one.first + two.first) / (2 * step),
                             (3 * point.second - 4 * one.second + two.second) / (2 * step),
                             (2 * point.first - 5 * one.first + 4 * two.first - three.first) /
                                 (step * step),
                             (2 * point.second - 5 * one.second + 4 * two.second - three.second) /
                                 (step * step)};
        }
        const auto before = evaluateSplineOracle(data, parameter - step);
        const auto after = evaluateSplineOracle(data, parameter + step);
        return OracleJet{(after.first - before.first) / (2 * step),
                         (after.second - before.second) / (2 * step),
                         (after.first - 2 * point.first + before.first) / (step * step),
                         (after.second - 2 * point.second + before.second) / (step * step)};
    };
    const auto maxDifference = [](const OracleJet& a, const OracleJet& b,
                                  const std::size_t first, const std::size_t last) {
        SplineOracle difference{};
        for (std::size_t i = first; i < last; ++i)
            difference = std::max(difference, abs(a[i] - b[i]));
        return difference;
    };

    RS_SplineData repeated{3, false};
    repeated.type = RS_SplineData::SplineType::ClampedOpen;
    repeated.controlPoints = {{-3, 0}, {-18.0 / 7.0, 6.0 / 7.0},
                              {-18.0 / 13.0, 18.0 / 13.0},
                              {18.0 / 13.0, 18.0 / 13.0},
                              {18.0 / 7.0, 6.0 / 7.0}, {3, 0}};
    repeated.knotslist = {0, 0, 0, 0, .5, .5, 1, 1, 1, 1};
    repeated.weights = {1, .875, .8125, .8125, .875, 1};
    REQUIRE(RS_Spline{nullptr, repeated}.validate());
    const SplineOracle repeatedKnot{"0.5"};
    const auto repeatedLeft = jet(repeated, repeatedKnot, SplineOracle{"1e-10"}, -1);
    const auto repeatedRight = jet(repeated, repeatedKnot, SplineOracle{"1e-10"}, 1);
    CHECK(maxDifference(repeatedLeft, repeatedRight, 0, 2) < SplineOracle{"1e-7"});
    CHECK(maxDifference(repeatedLeft, repeatedRight, 2, 4) < SplineOracle{"1e-5"});
    for (const int side : {-1, 1}) {
        const auto atKnot = side < 0 ? repeatedLeft : repeatedRight;
        SplineOracle priorFirstError = std::numeric_limits<SplineOracle>::infinity();
        SplineOracle priorSecondError = std::numeric_limits<SplineOracle>::infinity();
        for (const SplineOracle delta : {SplineOracle{"1e-4"}, SplineOracle{"5e-5"}}) {
            const SplineOracle interiorParameter = repeatedKnot + side * delta;
            const SplineOracle interiorStep = delta * SplineOracle{"1e-3"};
            const auto interior = jet(repeated, interiorParameter, interiorStep, 0);
            const SplineOracle firstError = maxDifference(atKnot, interior, 0, 2);
            const SplineOracle secondError = maxDifference(atKnot, interior, 2, 4);
            CAPTURE(side, delta, firstError, secondError);
            if (delta == SplineOracle{"1e-4"}) {
                priorFirstError = firstError;
                priorSecondError = secondError;
            } else {
                CHECK(firstError < priorFirstError * SplineOracle{"0.7"});
                if (priorSecondError > SplineOracle{"1e-20"})
                    CHECK(secondError < priorSecondError * SplineOracle{"0.7"});
                else
                    CHECK(secondError < SplineOracle{"1e-20"});
            }
        }
    }

    RS_Spline periodic{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15},
                                   RS_Vector{55, -5}, RS_Vector{70, 20},
                                   RS_Vector{50, 45}, RS_Vector{15, 50},
                                   RS_Vector{-15, 25}})
        periodic.addControlPoint({point.x + 1000.0, point.y - 2000.0});
    periodic.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    REQUIRE(periodic.validate());
    periodic.setClosed(true);
    const std::array<std::vector<double>, 5> seamProfiles{{
        {0.01, 100.0, 0.1, 10.0, 0.5, 2.0, 1.0},
        {1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6},
        {1e6, 1e4, 1e2, 1.0, 1e-2, 1e-4, 1e-6},
        {1e-6, 1e6, 1e-4, 1e4, 1e-2, 1e2, 1.0},
        {1e6, 1e-6, 1e4, 1e-4, 1e2, 1e-2, 1.0}
    }};
    for (const auto& seamWeights : seamProfiles) {
        CAPTURE(seamWeights);
        RS_SplineData wrapped = periodic.getData();
        wrapped.weights = seamWeights;
        wrapped.weights.insert(wrapped.weights.end(), seamWeights.begin(),
                               seamWeights.begin() + wrapped.degree);
        REQUIRE(RS_Spline{nullptr, wrapped}.validate());
        const std::size_t lastControl = wrapped.controlPoints.size() - 1;
        const SplineOracle start{wrapped.knotslist[wrapped.degree]};
        const SplineOracle end{wrapped.knotslist[lastControl + 1]};
        const SplineOracle seamStep{"1e-10"};
        const auto startPoint = evaluateSplineOracle(wrapped, start);
        const auto endPoint = evaluateSplineOracle(wrapped, end);
        const auto rightAtStart = jet(wrapped, start, seamStep, 1);
        const auto leftAtEnd = jet(wrapped, end, seamStep, -1);
        CAPTURE(startPoint.first, startPoint.second, endPoint.first, endPoint.second,
                maxDifference(rightAtStart, leftAtEnd, 0, 2),
                maxDifference(rightAtStart, leftAtEnd, 2, 4));
        CHECK(abs(startPoint.first - endPoint.first) < SplineOracle{"1e-10"});
        CHECK(abs(startPoint.second - endPoint.second) < SplineOracle{"1e-10"});
        CHECK(maxDifference(rightAtStart, leftAtEnd, 0, 2) < SplineOracle{"1e-3"});
        CHECK(std::isfinite(maxDifference(rightAtStart, leftAtEnd, 2, 4)
                                .convert_to<double>()));
        for (const int side : {-1, 1}) {
            const auto atSeamSide = side < 0 ? leftAtEnd : rightAtStart;
            SplineOracle priorFirstError = std::numeric_limits<SplineOracle>::infinity();
            SplineOracle priorSecondError = std::numeric_limits<SplineOracle>::infinity();
            for (const SplineOracle delta : {SplineOracle{"1e-6"}, SplineOracle{"5e-7"}}) {
                const SplineOracle interiorParameter = side < 0 ? end - delta : start + delta;
                const SplineOracle interiorStep = delta * SplineOracle{"1e-3"};
                const auto interior = jet(wrapped, interiorParameter, interiorStep, 0);
                const SplineOracle firstError = maxDifference(atSeamSide, interior, 0, 2);
                const SplineOracle secondError = maxDifference(atSeamSide, interior, 2, 4);
                CAPTURE(side, delta, firstError, secondError);
                if (delta == SplineOracle{"1e-6"}) {
                    priorFirstError = firstError;
                    priorSecondError = secondError;
                } else {
                    CHECK(firstError < priorFirstError * SplineOracle{"0.7"});
                    if (priorSecondError > SplineOracle{"1e-20"})
                        CHECK(secondError < priorSecondError * SplineOracle{"0.7"});
                    else
                        CHECK(secondError < SplineOracle{"1e-20"});
                }
            }
        }
    }
}

TEST_CASE("rational periodic derivative sign bounds agree with the high precision oracle",
          "[lc-offsetcurve][worker-kernel][periodic][rational][oracle][cusp]") {
    RS_Spline source{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15},
                                   RS_Vector{55, -5}, RS_Vector{70, 20},
                                   RS_Vector{50, 45}, RS_Vector{15, 50},
                                   RS_Vector{-15, 25}})
        source.addControlPoint({point.x + 1000.0, point.y - 2000.0});
    source.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    REQUIRE(source.validate());
    source.setClosed(true);
    RS_SplineData data = source.getData();
    const std::vector<double> weights{1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6};
    data.weights = weights;
    data.weights.insert(data.weights.end(), weights.begin(), weights.begin() + data.degree);
    RS_Spline checked{nullptr, data};
    REQUIRE(checked.validate());

    double domainStartDouble = 0.0;
    double domainEndDouble = 0.0;
    REQUIRE(checked.getParameterDomain(domainStartDouble, domainEndDouble));
    const SplineOracle domainStart{domainStartDouble};
    const SplineOracle domainEnd{domainEndDouble};
    constexpr double signedDistance = 0.005;
    std::size_t certifiedBoxes = 0;
    const std::vector<double> breaks = checked.getBreakParameters();
    REQUIRE(breaks.size() > 1);
    for (std::size_t span = 0; span + 1 < breaks.size(); ++span) {
        const double spanWidth = breaks[span + 1] - breaks[span];
        if (!(spanWidth > 0.0)) continue;
        for (int piece = 0; piece < 32; ++piece) {
            const double a = breaks[span] + spanWidth * piece / 32.0;
            const double b = breaks[span] + spanWidth * (piece + 1) / 32.0;
            LC_CurveJetBounds bounds;
            REQUIRE(checked.tryBoundJet(a, b, bounds, true));
            CHECK_FALSE(bounds.rationalCuspNoRootCertified);
            const LC_Interval derivativeSign =
                bounds.offsetFactorDerivativeSignNumerator(signedDistance);
            if (!derivativeSign.excludesZero()) continue;
            ++certifiedBoxes;

            const SplineOracle finiteDifferenceStep{(b - a) * SplineOracle{"1e-5"}};
            const SplineOracle splineDerivativeStep{spanWidth * SplineOracle{"1e-20"}};
            for (const int sampleNumerator : {1, 3, 5, 7}) {
                const SplineOracle t{a + (b - a) * sampleNumerator / 8.0};
                const SplineOracle before = oracleOffsetFactorNumerator(
                    data, t - finiteDifferenceStep, splineDerivativeStep, domainStart,
                    domainEnd, SplineOracle{signedDistance});
                const SplineOracle after = oracleOffsetFactorNumerator(
                    data, t + finiteDifferenceStep, splineDerivativeStep, domainStart,
                    domainEnd, SplineOracle{signedDistance});
                const SplineOracle oracleDerivative =
                    (after - before) / (2 * finiteDifferenceStep);
                CAPTURE(span, piece, sampleNumerator, derivativeSign.lo(), derivativeSign.hi());
                CHECK((derivativeSign.lo() > 0.0) == (oracleDerivative > 0));
                CHECK(oracleDerivative != 0);
            }
        }
    }
    CHECK(certifiedBoxes > 0);
}

TEST_CASE("rational cusp polynomial no-root certificates agree with oracle samples",
          "[lc-offsetcurve][worker-kernel][periodic][rational][oracle][cusp]") {
    RS_Spline source{nullptr, RS_SplineData{2, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{25, -15},
                                   RS_Vector{55, -5}, RS_Vector{70, 20},
                                   RS_Vector{50, 45}, RS_Vector{15, 50},
                                   RS_Vector{-15, 25}})
        source.addControlPoint({point.x + 1000.0, point.y - 2000.0});
    source.setKnotVector({0, 0, 0, .5, 1.5, 3, 4.5, 5, 5, 5});
    REQUIRE(source.validate());
    source.setClosed(true);
    RS_SplineData data = source.getData();
    const std::vector<double> weights{1e-6, 1e-4, 1e-2, 1.0, 1e2, 1e4, 1e6};
    data.weights = weights;
    data.weights.insert(data.weights.end(), weights.begin(), weights.begin() + data.degree);
    RS_Spline checked{nullptr, data};
    REQUIRE(checked.validate());

    double domainStartValue = 0.0;
    double domainEndValue = 0.0;
    REQUIRE(checked.getParameterDomain(domainStartValue, domainEndValue));
    const SplineOracle domainStart{domainStartValue};
    const SplineOracle domainEnd{domainEndValue};
    const std::vector<double> breaks = checked.getBreakParameters();
    constexpr std::array<double, 8> distances{{-0.25, -0.125, -0.0625, -0.005,
                                               0.005, 0.0625, 0.125, 0.25}};
    for (const double signedDistance : distances) {
        std::size_t excludedBoxes = 0;
        std::size_t tightenedBoxes = 0;
        std::size_t signedTurnVariationOneBoxes = 0;
        for (std::size_t span = 0; span + 1 < breaks.size(); ++span) {
            const double spanWidth = breaks[span + 1] - breaks[span];
            if (!(spanWidth > 0.0)) continue;
            for (int piece = 0; piece < 32; ++piece) {
                const double a = breaks[span] + spanWidth * piece / 32.0;
                const double b = breaks[span] + spanWidth * (piece + 1) / 32.0;
                LC_CurveJetBounds bounds;
                REQUIRE(checked.tryBoundJetForCusp(a, b, bounds, signedDistance));
                const bool signedTurnPositive =
                    (LC_Interval::point(signedDistance) * bounds.cross()).isPositive();
                if (signedTurnPositive && bounds.rationalCuspRootVariationUpperBound == 1) {
                    ++signedTurnVariationOneBoxes;
                    const double t0 = a + (b - a) * 1e-8;
                    const double t1 = b - (b - a) * 1e-8;
                    const SplineOracle derivativeStep{spanWidth * SplineOracle{"1e-20"}};
                    const SplineOracle distance{signedDistance};
                    const SplineOracle g0 = oracleOffsetFactorNumerator(
                        data, SplineOracle{t0}, derivativeStep, domainStart, domainEnd, distance);
                    const SplineOracle g1 = oracleOffsetFactorNumerator(
                        data, SplineOracle{t1}, derivativeStep, domainStart, domainEnd, distance);
                    CAPTURE(span, piece, signedDistance);
                    CHECK((g0 < 0) != (g1 < 0));
                }
                if (!bounds.rationalCuspNoRootCertified) continue;
                ++excludedBoxes;
                if (bounds.offsetFactorNumerator(signedDistance).containsZero()) {
                    ++tightenedBoxes;
                }

                const SplineOracle derivativeStep{spanWidth * SplineOracle{"1e-20"}};
                const SplineOracle distance{signedDistance};
                for (const int sampleNumerator : {0, 1, 3, 5, 7, 8}) {
                    const SplineOracle t{a + (b - a) * sampleNumerator / 8.0};
                    const SplineOracle g = oracleOffsetFactorNumerator(
                        data, t, derivativeStep, domainStart, domainEnd, distance);
                    CAPTURE(span, piece, sampleNumerator, signedDistance);
                    CHECK(g != 0);
                }
            }
        }
        INFO("signed distance=" << signedDistance << ", excluded boxes=" << excludedBoxes);
        CHECK(excludedBoxes > 0);
        if (signedDistance > 0.0) {
            CHECK(tightenedBoxes > 0);
        }
        if (signedDistance > 0.0) CHECK(signedTurnVariationOneBoxes > 0);
    }
}

TEST_CASE("cubic rational cusp no-root certificate uses degree-aligned products",
          "[lc-offsetcurve][worker-kernel][rational][oracle][cusp][cubic]") {
    RS_Spline source{nullptr, RS_SplineData{3, false}};
    for (const RS_Vector& point : {RS_Vector{0, 0}, RS_Vector{10, 0},
                                   RS_Vector{20, 10}, RS_Vector{30, 10}}) {
        source.addControlPoint({point.x, point.y});
    }
    source.setKnotVector({0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(source.validate());
    RS_SplineData data = source.getData();
    data.weights = {1.0, 0.75, 1.25, 1.0};
    RS_Spline checked{nullptr, data};
    REQUIRE(checked.validate());

    double domainStartValue = 0.0;
    double domainEndValue = 0.0;
    REQUIRE(checked.getParameterDomain(domainStartValue, domainEndValue));
    const SplineOracle domainStart{domainStartValue};
    const SplineOracle domainEnd{domainEndValue};
    std::size_t certifiedBoxes = 0;
    for (const double signedDistance : {-0.25, 0.25}) {
        for (int piece = 0; piece < 32; ++piece) {
            const double a = domainStartValue +
                             (domainEndValue - domainStartValue) * piece / 32.0;
            const double b = domainStartValue +
                             (domainEndValue - domainStartValue) * (piece + 1) / 32.0;
            LC_CurveJetBounds bounds;
            REQUIRE(checked.tryBoundJetForCusp(a, b, bounds, signedDistance));
            if (!bounds.rationalCuspNoRootCertified) continue;
            ++certifiedBoxes;
            const SplineOracle derivativeStep{SplineOracle{"1e-20"}};
            const SplineOracle distance{signedDistance};
            for (const int sampleNumerator : {0, 1, 4, 7, 8}) {
                const SplineOracle t{a + (b - a) * sampleNumerator / 8.0};
                const SplineOracle g = oracleOffsetFactorNumerator(
                    data, t, derivativeStep, domainStart, domainEnd, distance);
                CAPTURE(piece, sampleNumerator, signedDistance);
                CHECK(g != 0);
            }
        }
    }
    CHECK(certifiedBoxes > 0);
}

TEST_CASE("offset child kernel generates owned checked caches with actual stage counters",
          "[lc-offsetcurve][worker-kernel]") {
    for (const bool inward : {false, true}) {
        auto def = definition(); def.distance = inward ? .25 : 1.; def.towardCentre = inward;
        req::Request input{token, req::Generate{def, {}, {}}};
        LC_OffsetWorkerKernel::Trace trace;
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& output = native(reply, 0);
        REQUIRE(output); REQUIRE(output.curve); CHECK(output.changed);
        CHECK(output.engineRuns == 1); REQUIRE(output.engineStatus);
        CHECK(*output.engineStatus == LC_CurveOffsetStatus::Ok);
        REQUIRE(output.checkReason); CHECK(*output.checkReason == LC_OffsetCheckResult::Reason::None);
        CHECK(trace.nativePrepareEntered); CHECK(trace.checkEntered); CHECK_FALSE(trace.trimEntered);
        CHECK(trace.computationCompleted); work(trace.checkWork, output.checkWork);
        work(trace.throughWork, {}); certified(*output.curve);
        CHECK(output.curve->definition.distance == def.distance);
        CHECK(output.curve->definition.towardCentre == inward);
        CHECK(input.token.requestId == token.requestId);
    }
}

TEST_CASE("offset child Through checks use the remaining C allowance and retain refused work",
          "[lc-offsetcurve][worker-kernel][through]") {
    req::Generate op{definition(), {}, RS_Vector{2, 0}};
    const auto good = LC_OffsetWorkerKernel::run({token, op});
    const auto& accepted = native(good, 0);
    REQUIRE(accepted.curve); CHECK(accepted.refusal == LC_OffsetCurveRefusal::None);
    work(accepted.throughWork, {0, 1, 1});
    const auto c = accepted.checkWork;
    op.limits.checkLimits.maxVertices = c.vertices;
    LC_OffsetWorkerKernel::Trace trace;
    const auto refused = LC_OffsetWorkerKernel::run({token, op}, &trace);
    const auto& limited = native(refused, 0);
    CHECK(limited.refusal == LC_OffsetCurveRefusal::ThroughNotOnCache);
    CHECK_FALSE(limited.changed); CHECK_FALSE(limited.curve);
    work(limited.checkWork, c); work(limited.throughWork, {});
    CHECK(trace.computationCompleted);
    op.limits = {}; op.throughPoint = RS_Vector{50, 50};
    const auto far = LC_OffsetWorkerKernel::run({token, op}, &trace);
    const auto& missed = native(far, 0);
    CHECK(missed.refusal == LC_OffsetCurveRefusal::ThroughNotOnCache); CHECK_FALSE(missed.curve);
    CHECK(missed.throughWork.vertices > 0); CHECK(missed.throughWork.distancePairs > 0);
    work(trace.throughWork, missed.throughWork);
}

TEST_CASE("offset child transports checked ordinary lines from the same refused engine invocation",
          "[lc-offsetcurve][worker-kernel][ordinary]") {
    for (bool reversed : {false, true}) {
        auto def = definition(); def.cacheReversed = reversed; def.basis.center = {1e7, 0};
        const auto baseline = LC_OffsetWorkerKernel::run({token, req::Generate{def, {}, {}}});
        const auto& accepted = native(baseline, 0); REQUIRE(accepted.curve);
        for (bool display : {false, true}) {
            req::Generate op{def, {}, {}};
            if (display) op.limits.outputBudget.maxDeepEntities = 31;
            else op.limits.checkLimits.maxVertices = 1;
            // A native C refusal occurs before any Through check, even if requested.
            if (!display) op.throughPoint = RS_Vector{50, 50};
            const req::Request input{token, op};
            LC_OffsetWorkerKernel::Trace trace;
            const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
            const auto& output = native(reply, 0);
            CHECK(output.refusal == (display ? LC_OffsetCurveRefusal::NotCacheRepresentable : LC_OffsetCurveRefusal::CheckFailed));
            CHECK(output.engineStatus == LC_CurveOffsetStatus::Ok); CHECK(output.engineRuns == 1);
            CHECK_FALSE(output.changed); CHECK_FALSE(output.curve);
            REQUIRE(output.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(output.ordinary.size() == 1); REQUIRE(std::holds_alternative<req::Segment>(output.ordinary[0]));
            const auto& line = std::get<req::Segment>(output.ordinary[0]);
            auto data = accepted.curve->cache; data.controlPoints = {line.start, line.end};
            CHECK(req::Values::encodeCache(data) == req::Values::encodeCache(accepted.curve->cache));
            REQUIRE(geo::checkCache(data, accepted.curve->definition, accepted.curve->worldTolerance));
            CHECK(output.ordinaryUsage.cubicPieces == 1); CHECK(output.ordinaryUsage.outputEntities == 1);
            CHECK(output.ordinaryUsage.deepEntities == 1);
            CHECK(output.sampleUnits == accepted.sampleUnits);
            CHECK(output.attemptedOutputUsage.cubicPieces == accepted.attemptedOutputUsage.cubicPieces);
            CHECK(trace.nativePrepareEntered); CHECK(trace.checkEntered); CHECK(trace.computationCompleted);
            CHECK_FALSE(trace.throughEntered); work(output.throughWork, {}); work(trace.checkWork, output.checkWork);
            if (display) work(output.checkWork, accepted.checkWork);
            else { CHECK(output.checkWork.vertices <= 1); CHECK(output.checkReason == LC_OffsetCheckResult::Reason::LimitExceeded); }
            const auto encoded = result::encode(reply, input); REQUIRE(encoded);
            const auto decoded = result::decode(*encoded, input); REQUIRE(decoded);
            const auto& transported = native(*decoded, 0);
            CHECK(transported.ordinaryStatus == result::OrdinaryStatus::Complete);
            REQUIRE(transported.ordinary.size() == 1);
            CHECK(req::Values::encodeCutter(transported.ordinary[0]) == req::Values::encodeCutter(output.ordinary[0]));
        }
    }
}

TEST_CASE("offset child transports real empty and several-piece ordinary producer results",
          "[lc-offsetcurve][worker-kernel][ordinary]") {
    const double pi = std::acos(-1.0);
    for (bool several : {false, true}) {
        auto def = definition(); def.towardCentre = true;
        def.basis = several ? RS_EllipseData{{0, 0}, {100, 0}, .05, pi / 12, 7 * pi / 4, false} :
            RS_EllipseData{{0, 0}, {5, 0}, 1};
        def.distance = several ? 4 : 5; def.relTolerance = several ? 1e-5 : 1e-4;
        const req::Request input{token, req::Generate{def, {}, {}}};
        const auto reply = LC_OffsetWorkerKernel::run(input);
        const auto& output = native(reply, 0);
        CHECK(output.refusal == (several ? LC_OffsetCurveRefusal::SeveralPieces : LC_OffsetCurveRefusal::NothingLeft));
        CHECK(output.engineStatus == LC_CurveOffsetStatus::Ok); CHECK(output.engineRuns == 1);
        CHECK_FALSE(output.curve); CHECK_FALSE(output.changed); CHECK_FALSE(output.checkReason);
        REQUIRE(output.ordinaryStatus == result::OrdinaryStatus::Complete);
        CHECK(output.ordinary.empty() == !several);
        CHECK(output.ordinaryUsage.outputEntities == output.ordinary.size());
        std::size_t spans = 0;
        for (const auto& value : output.ordinary) {
            if (std::holds_alternative<req::Segment>(value)) ++spans;
            else {
                REQUIRE(std::holds_alternative<RS_SplineData>(value));
                const auto& data = std::get<RS_SplineData>(value);
                REQUIRE((data.degree == 1 || data.degree == 3));
                spans += (data.controlPoints.size() - 1) / data.degree;
            }
        }
        CHECK(output.ordinaryUsage.cubicPieces == output.attemptedOutputUsage.cubicPieces);
        CHECK(spans <= makeDefaultOffsetSourceBudget().maxCubicPieces);
        CHECK(spans == output.ordinaryUsage.cubicPieces + (several ? 1 : 0));
        if (several) CHECK(output.ordinary.size() > 1);
        else CHECK(output.ordinaryUsage.deepEntities == 0);
        const auto encoded = result::encode(reply, input); REQUIRE(encoded);
        REQUIRE(result::decode(*encoded, input));
    }
}

TEST_CASE("offset child validates original raw cache once without generating or repairing it",
          "[lc-offsetcurve][worker-kernel][raw]") {
    req::ValidateCache op{arcCache(), definition(), .01, {}};
    const auto original = RS_Spline::geometryFingerprint(op.cache);
    const auto expected = geo::checkCache(op.cache, op.definition, op.worldTolerance);
    REQUIRE(expected);
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run({token, op}, &trace);
    const auto& output = native(reply, 1);
    REQUIRE(output.curve); CHECK(output.changed); CHECK(output.engineRuns == 0);
    CHECK_FALSE(output.engineStatus); CHECK_FALSE(trace.nativePrepareEntered);
    CHECK(trace.checkEntered); CHECK(trace.computationCompleted);
    work(output.checkWork, expected.work); work(trace.checkWork, expected.work);
    CHECK(RS_Spline::geometryFingerprint(output.curve->cache) == original);
    CHECK(RS_Spline::geometryFingerprint(op.cache) == original); certified(*output.curve);
    for (const int malformed : {0, 1, 2, 3}) {
        auto bad = op;
        if (malformed == 0) bad.cache.degree = 2;
        if (malformed == 1) bad.cache.weights[0] = 2;
        if (malformed == 2) bad.cache.fitPoints.push_back({0, 0});
        if (malformed == 3) bad.cache.knotslist[2] = -1;
        const auto raw = RS_Spline::geometryFingerprint(bad.cache);
        const auto rejected = LC_OffsetWorkerKernel::run({token, bad}, &trace);
        const auto& failed = native(rejected, 1);
        CHECK_FALSE(failed.curve); CHECK_FALSE(failed.changed); CHECK(failed.engineRuns == 0);
        CHECK(failed.refusal == LC_OffsetCurveRefusal::CheckFailed);
        REQUIRE(failed.checkReason); CHECK(*failed.checkReason == LC_OffsetCheckResult::Reason::Layout);
        CHECK(RS_Spline::geometryFingerprint(bad.cache) == raw);
    }
    op.limits.maxVertices = 0;
    const auto exhausted = LC_OffsetWorkerKernel::run({token, op});
    const auto& noBudget = native(exhausted, 1);
    CHECK_FALSE(noBudget.curve); work(noBudget.checkWork, {});
}

TEST_CASE("offset child CheckThrough checks raw membership without generation C or native adoption",
          "[lc-offsetcurve][worker-kernel][through]") {
    for (const std::size_t degree : {1u, 3u}) {
        req::CheckThrough op{lineCache(), definition(), .01, {-3, 0}, {}};
        if (degree == 3) {
            op.cache.degree = 3; op.cache.controlPoints = {{-3, 0}, {-1, 0}, {1, 0}, {3, 0}};
            op.cache.knotslist = {0, 0, 0, 0, 1, 1, 1, 1}; op.cache.weights = {1, 1, 1, 1};
        }
        const auto raw = req::Values::encodeCache(op.cache); REQUIRE(raw);
        geo::WorkBudget budget{op.limits};
        const auto layout = geo::inspectCacheLayout(op.cache, budget);
        REQUIRE(layout.status == geo::CacheLayoutStatus::Ok);
        auto expected = budget.consumed(); ++expected.vertices; ++expected.distancePairs;
        LC_OffsetWorkerKernel::Trace trace;
        const req::Request input{token, op};
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& output = native(reply, 4);
        REQUIRE(output); CHECK_FALSE(output.curve); CHECK_FALSE(output.changed);
        CHECK(output.engineRuns == 0); CHECK_FALSE(output.engineStatus); CHECK_FALSE(output.checkReason);
        CHECK_FALSE(trace.nativePrepareEntered); CHECK_FALSE(trace.checkEntered); CHECK_FALSE(trace.trimEntered);
        CHECK(trace.throughEntered); CHECK(trace.computationCompleted);
        work(output.checkWork, {}); work(trace.checkWork, {});
        work(output.throughWork, expected); work(trace.throughWork, expected);
        CHECK(output.outputUsage.cubicPieces == 0); CHECK(output.outputUsage.outputEntities == 0);
        CHECK(output.outputUsage.deepEntities == 0); CHECK(output.sampleUnits == 0);
        CHECK(req::Values::encodeCache(op.cache) == raw);
        const auto encoded = result::encode(reply, input); REQUIRE(encoded);
        const auto decoded = result::decode(*encoded, input); REQUIRE(decoded);
        work(native(*decoded, 4).throughWork, expected);
        for (const RS_Vector point : {RS_Vector{0, 0}, RS_Vector{50, 50}}) {
            op.point = point;
            const auto checked = LC_OffsetWorkerKernel::run({token, op}, &trace);
            const auto& membership = native(checked, 4);
            CHECK(membership.refusal == (point.x == 0 ? LC_OffsetCurveRefusal::None :
                LC_OffsetCurveRefusal::ThroughNotOnCache));
            CHECK_FALSE(membership.curve); CHECK_FALSE(membership.changed);
            CHECK(membership.throughWork.vertices > layout.work.vertices);
            CHECK(membership.throughWork.distancePairs > 0);
            work(trace.throughWork, membership.throughWork);
            work(membership.checkWork, {}); CHECK_FALSE(membership.checkReason);
            REQUIRE(result::encode(checked, {token, op}));
        }
    }
}

TEST_CASE("offset child CheckThrough retains bounded layout and membership refusal prefixes",
          "[lc-offsetcurve][worker-kernel][through][limits]") {
    req::CheckThrough op{lineCache(), definition(), .01, {-3, 0}, {}};
    LC_OffsetWorkerKernel::Trace trace;
    for (int malformed : {0, 1, 2, 3, 4}) {
        auto bad = op;
        if (malformed == 0) bad.cache.degree = 2;
        if (malformed == 1) bad.cache.weights[0] = 2;
        if (malformed == 2) bad.cache.fitPoints.push_back({0, 0});
        if (malformed == 3) bad.cache.knotslist[2] = -1;
        if (malformed == 4) bad.cache.savedOpenKnots.push_back(1);
        geo::WorkBudget budget{bad.limits};
        const auto layout = geo::inspectCacheLayout(bad.cache, budget);
        REQUIRE(layout.status != geo::CacheLayoutStatus::Ok);
        const req::Request input{token, bad};
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& failed = native(reply, 4);
        CHECK(failed.refusal == LC_OffsetCurveRefusal::ThroughNotOnCache);
        CHECK_FALSE(failed.curve); CHECK_FALSE(failed.changed); CHECK_FALSE(failed.checkReason);
        work(failed.checkWork, {}); work(failed.throughWork, budget.consumed());
        work(trace.throughWork, failed.throughWork); REQUIRE(result::encode(reply, input));
    }
    for (int limit = 0; limit < 6; ++limit) {
        CAPTURE(limit);
        auto limited = op; limited.point = {0, 0};
        if (limit == 0) limited.limits.maxCacheSpans = 0;
        if (limit == 1) limited.limits.maxVertices = 0;
        if (limit == 2) limited.limits.maxVertices = 2;
        if (limit == 3) limited.limits.maxDistancePairs = 0;
        if (limit == 4) limited.limits.maxDepth = 0;
        if (limit == 5) limited.limits.maxOrderingComparisons = 0;
        const req::Request input{token, limited};
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& output = native(reply, 4);
        if (limit < 5) CHECK(output.refusal == LC_OffsetCurveRefusal::ThroughNotOnCache);
        CHECK(output.throughWork.cacheSpans <= limited.limits.maxCacheSpans);
        CHECK(output.throughWork.vertices <= limited.limits.maxVertices);
        CHECK(output.throughWork.distancePairs <= limited.limits.maxDistancePairs);
        CHECK(output.throughWork.deepest <= limited.limits.maxDepth);
        CHECK(output.throughWork.orderingComparisons <= limited.limits.maxOrderingComparisons);
        if (limit == 2) work(output.throughWork, {1, 2, 0});
        // A zero pair allowance rejects the WorkBudget before layout entry.
        if (limit == 3) work(output.throughWork, {});
        work(output.checkWork, {}); CHECK_FALSE(output.checkReason);
        work(trace.throughWork, output.throughWork); REQUIRE(result::encode(reply, input));
    }
    for (int invalid = 0; invalid < 3; ++invalid) {
        auto bad = op;
        if (invalid == 0) bad.worldTolerance = 0;
        if (invalid == 1) bad.worldTolerance = -1;
        if (invalid == 2) bad.definition.basis.majorP = {0, 0};
        const req::Request input{token, bad};
        const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
        const auto& output = native(reply, 4);
        CHECK(output.refusal == LC_OffsetCurveRefusal::InvalidInput);
        work(output.checkWork, {}); work(output.throughWork, {});
        CHECK_FALSE(trace.throughEntered); CHECK_FALSE(trace.checkEntered); CHECK_FALSE(trace.nativePrepareEntered);
        CHECK(trace.computationCompleted); REQUIRE(result::encode(reply, input));
    }
    op.point.x = std::numeric_limits<double>::quiet_NaN();
    const auto unadmitted = LC_OffsetWorkerKernel::run({token, op}, &trace);
    CHECK(unadmitted.failure == result::Failure::InternalFailure);
    CHECK_FALSE(trace.throughEntered); CHECK_FALSE(trace.computationCompleted);
}

TEST_CASE("offset child raw trim adapters preserve original polynomial and conic payloads",
          "[lc-offsetcurve][worker-kernel][trim]") {
    for (const bool reverse : {false, true}) {
        auto data = lineCache();
        data.controlPoints = {{-3, .5}, {3, .5}};
        if (reverse) std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        const auto original = RS_Spline::geometryFingerprint(data);
        const req::Cutter circle = RS_CircleData{{0, 0}, 2};
        LC_OffsetWorkerKernel::Trace trace;
        const auto reply = LC_OffsetWorkerKernel::run({token, req::TrimCache{data, circle, {{0, .5}}, {}}}, &trace);
        const auto& output = trimmed(reply, 2);
        REQUIRE(output.refusal == trim::Refusal::None); REQUIRE(output.fragments.size() == 2);
        CHECK(output.rootCount == 2); CHECK(output.fragmentCount == 2);
        CHECK(trace.trimEntered); CHECK(trace.computationCompleted);
        CHECK_FALSE(trace.nativePrepareEntered); CHECK_FALSE(trace.checkEntered);
        CHECK(trace.trimWork.intersections.totalBoxPairs == output.work.intersections.totalBoxPairs);
        CHECK(RS_Spline::geometryFingerprint(data) == original);
        const auto paired = LC_OffsetWorkerKernel::run({token,
            req::TrimConic{data, circle, {{0, 2}}, trim::Pick{{0, .5}}, {}}});
        const auto& two = trimmed(paired, 3);
        REQUIRE(two.refusal == trim::Refusal::None);
        CHECK(two.fragments.size() == 2); CHECK_FALSE(two.conicFragments.empty());
        auto bad = data; bad.weights[0] = 2;
        const auto malformed = LC_OffsetWorkerKernel::run({token,
            req::TrimCache{data, bad, {{0, 0}}, {}}});
        const auto& refused = trimmed(malformed, 2);
        CHECK(refused.refusal == trim::Refusal::UnsupportedLayout); CHECK(refused.fragments.empty());
    }
    // An ordinary ellipse constructor rounds these angles to a whole ellipse.
    // The child adapter must leave them raw for strict trim admission.
    RS_EllipseData tiny{{0, 0}, {2, 0}, 1, 0, 1e-12, false};
    const auto tinyReply = LC_OffsetWorkerKernel::run({token,
        req::TrimCache{lineCache(), tiny, {{0, 0}}, {}}});
    const auto& tinyResult = trimmed(tinyReply, 2);
    CHECK(tinyResult.refusal != trim::Refusal::None); CHECK(tinyResult.fragments.empty());
    CHECK(tinyResult.rootCount < 2);
}

TEST_CASE("offset worker transports component-aware trim results",
          "[lc-offsetcurve][worker-kernel][trim][multi-component]") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0, 0}, {10, 0}, {0, 5}, {10, 5}};
    data.weights = {1, 1, 1, 1};
    data.knotslist = {0, 0, 1, 1, 2, 2};
    const req::Cutter cutter = req::Segment{{5, -1}, {5, 6}};
    const req::Request input{token, req::TrimCache{data, cutter, {{8, 5}}, {}}};
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run(input, &trace);
    CAPTURE(static_cast<int>(reply.failure));
    REQUIRE(reply.failure == result::Failure::None);
    const auto& output = trimmed(reply, 2);
    REQUIRE(output.refusal == trim::Refusal::None);
    REQUIRE(output.fragments.size() == 2);
    CHECK(output.fragmentCount == 2);
    REQUIRE(output.roots.size() == 1);
    CHECK(output.roots.front().target.rawSpan == 1);
    const auto encoded = result::encode(reply, input);
    REQUIRE(encoded);
    const auto decoded = result::decode(*encoded, input);
    REQUIRE(decoded);
    const auto& roundTripped = std::get<trim::Result>(decoded->result);
    CHECK(roundTripped.fragmentCount == output.fragmentCount);
    REQUIRE(roundTripped.fragments.size() == output.fragments.size());
    CHECK(roundTripped.fragments.back().sourceSections.front().rawSpan == 0);

    RS_SplineData singleSpanCache{1, false};
    singleSpanCache.controlPoints = {{0, 0}, {10, 0}};
    singleSpanCache.weights = {1, 1};
    singleSpanCache.knotslist = {0, 0, 1, 1};
    RS_SplineData threeComponentCutter{1, false};
    threeComponentCutter.controlPoints = {
        {2, -1}, {2, 1}, {5, -2}, {5, 2}, {8, -1}, {8, 1}};
    threeComponentCutter.weights.assign(threeComponentCutter.controlPoints.size(), 1);
    threeComponentCutter.knotslist = {0, 0, 1, 1, 2, 2, 3, 3};
    const req::Request threeComponentInput{token,
        req::TrimCache{singleSpanCache, threeComponentCutter, {{1, 0}}, {}}};
    const auto threeComponentReply = LC_OffsetWorkerKernel::run(threeComponentInput);
    const auto& threeComponentOutput = trimmed(threeComponentReply, 2);
    CAPTURE(static_cast<int>(threeComponentOutput.refusal));
    REQUIRE(threeComponentOutput.refusal == trim::Refusal::None);
    REQUIRE(threeComponentOutput.roots.size() == 3);
    REQUIRE(threeComponentOutput.fragments.size() == 1);
    const auto threeComponentEncoded = result::encode(threeComponentReply, threeComponentInput);
    REQUIRE(threeComponentEncoded);
    const auto threeComponentDecoded = result::decode(*threeComponentEncoded, threeComponentInput);
    REQUIRE(threeComponentDecoded);
    const auto& threeComponentRoundTripped = std::get<trim::Result>(threeComponentDecoded->result);
    REQUIRE(threeComponentRoundTripped.roots.size() == 3);
    REQUIRE(threeComponentRoundTripped.fragments.size() == 1);
    const std::array<double, 3> expectedThreeComponentRoots{{.2, .5, .8}};
    for (std::size_t i = 0; i < expectedThreeComponentRoots.size(); ++i) {
        CHECK(std::abs(threeComponentRoundTripped.roots[i].target.localParameter.lo()
                       - expectedThreeComponentRoots[i]) < 1e-12);
        CHECK(std::abs(threeComponentRoundTripped.roots[i].target.localParameter.hi()
                       - expectedThreeComponentRoots[i]) < 1e-12);
    }

    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {2, 2}, {8, 2}, {10, 0},
                           {0, 8}, {2, 10}, {8, 10}, {10, 8}};
    cubic.weights.assign(cubic.controlPoints.size(), 1.0);
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const req::Request cubicInput{token,
        req::TrimCache{cubic, req::Segment{{5, -1}, {5, 11}}, {{8, 9}}, {}}};
    const auto cubicReply = LC_OffsetWorkerKernel::run(cubicInput);
    const auto& cubicOutput = trimmed(cubicReply, 2);
    CAPTURE(static_cast<int>(cubicOutput.refusal));
    REQUIRE(cubicOutput.refusal == trim::Refusal::None);
    REQUIRE(cubicOutput.fragments.size() == 2);
    REQUIRE(cubicOutput.roots.size() == 1);
    CHECK(cubicOutput.roots.front().target.rawSpan == 1);
    const auto cubicEncoded = result::encode(cubicReply, cubicInput);
    REQUIRE(cubicEncoded);
    const auto cubicDecoded = result::decode(*cubicEncoded, cubicInput);
    REQUIRE(cubicDecoded);
    const auto& cubicRoundTripped = std::get<trim::Result>(cubicDecoded->result);
    REQUIRE(cubicRoundTripped.fragments.size() == 2);
    CHECK(cubicRoundTripped.fragments.front().sourceSections.front().rawSpan == 1);
    CHECK(cubicRoundTripped.fragments.back().sourceSections.front().rawSpan == 0);

    RS_SplineData conicCache{3, false};
    conicCache.controlPoints = {
        {-3, .5}, {-1, .5}, {1, .5}, {3, .5},
        {1, -3}, {1, -1}, {1, 1}, {1, 3},
        {-3, 5}, {-1, 5}, {1, 5}, {3, 5},
        {0, 4}, {0, 14.0 / 3.0}, {0, 16.0 / 3.0}, {0, 6}
    };
    conicCache.weights.assign(conicCache.controlPoints.size(), 1.0);
    for (unsigned component = 0; component <= 4; ++component) {
        for (unsigned multiplicity = 0; multiplicity < 4; ++multiplicity) {
            conicCache.knotslist.push_back(component);
        }
    }
    const req::Request conicInput{token,
        req::TrimConic{conicCache, RS_CircleData{{0, 0}, 2}, {{0, 2}}, {}, {}}};
    const auto conicReply = LC_OffsetWorkerKernel::run(conicInput);
    const auto& conicOutput = trimmed(conicReply, 3);
    REQUIRE(conicOutput.refusal == trim::Refusal::None);
    CHECK(conicOutput.fragments.empty()); REQUIRE(conicOutput.conicFragments.size() == 1);
    REQUIRE(conicOutput.roots.size() == 4);
    CHECK(conicOutput.roots[0].target.rawSpan == 0);
    CHECK(conicOutput.roots[1].target.rawSpan == 0);
    CHECK(conicOutput.roots[2].target.rawSpan == 1);
    CHECK(conicOutput.roots[3].target.rawSpan == 1);
    const auto conicEncoded = result::encode(conicReply, conicInput);
    REQUIRE(conicEncoded);
    const auto conicDecoded = result::decode(*conicEncoded, conicInput);
    REQUIRE(conicDecoded);
    const auto& conicRoundTripped = std::get<trim::Result>(conicDecoded->result);
    CHECK(conicRoundTripped.fragments.empty());
    REQUIRE(conicRoundTripped.conicFragments.size() == 1);
    REQUIRE(conicRoundTripped.roots.size() == 4);
    CHECK(conicRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(conicRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(conicRoundTripped.roots[2].target.rawSpan == 1);
    CHECK(conicRoundTripped.roots[3].target.rawSpan == 1);

    RS_SplineData ellipseCache{1, false};
    ellipseCache.controlPoints = {{-3, .25}, {3, .25}, {.5, -2}, {.5, 2},
                                  {-3, 5}, {3, 5}, {0, 4}, {0, 6}};
    ellipseCache.weights.assign(ellipseCache.controlPoints.size(), 1.0);
    ellipseCache.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const req::Request ellipseInput{token,
        req::TrimConic{ellipseCache, RS_EllipseData{{0, 0}, {2, 0}, .5, 0, 0, false}, {{.1, .9}}, {}, {}}};
    const auto ellipseReply = LC_OffsetWorkerKernel::run(ellipseInput);
    const auto& ellipseOutput = trimmed(ellipseReply, 3);
    REQUIRE(ellipseOutput.refusal == trim::Refusal::None);
    REQUIRE(ellipseOutput.roots.size() == 4);
    CHECK(ellipseOutput.roots[0].target.rawSpan == 0);
    CHECK(ellipseOutput.roots[1].target.rawSpan == 0);
    CHECK(ellipseOutput.roots[2].target.rawSpan == 1);
    CHECK(ellipseOutput.roots[3].target.rawSpan == 1);
    const auto ellipseEncoded = result::encode(ellipseReply, ellipseInput);
    REQUIRE(ellipseEncoded);
    const auto ellipseDecoded = result::decode(*ellipseEncoded, ellipseInput);
    REQUIRE(ellipseDecoded);
    const auto& ellipseRoundTripped = std::get<trim::Result>(ellipseDecoded->result);
    REQUIRE(ellipseRoundTripped.conicFragments.size() == 1);
    REQUIRE(ellipseRoundTripped.roots.size() == 4);
    CHECK(ellipseRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(ellipseRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(ellipseRoundTripped.roots[2].target.rawSpan == 1);
    CHECK(ellipseRoundTripped.roots[3].target.rawSpan == 1);

    const req::Request arcInput{token,
        req::TrimConic{ellipseCache, RS_ArcData{{0, 0}, 2, 0, 3.14159265358979323846, false},
            {{.1, .9}}, {}, {}}};
    const auto arcReply = LC_OffsetWorkerKernel::run(arcInput);
    const auto& arcOutput = trimmed(arcReply, 3);
    REQUIRE(arcOutput.refusal == trim::Refusal::None);
    REQUIRE(arcOutput.roots.size() == 3);
    CHECK(arcOutput.roots[0].target.rawSpan == 0);
    CHECK(arcOutput.roots[1].target.rawSpan == 0);
    CHECK(arcOutput.roots[2].target.rawSpan == 1);
    REQUIRE(arcOutput.conicFragments.size() == 2);
    const auto arcEncoded = result::encode(arcReply, arcInput);
    REQUIRE(arcEncoded);
    const auto arcDecoded = result::decode(*arcEncoded, arcInput);
    REQUIRE(arcDecoded);
    const auto& arcRoundTripped = std::get<trim::Result>(arcDecoded->result);
    REQUIRE(arcRoundTripped.conicFragments.size() == 2);
    REQUIRE(arcRoundTripped.roots.size() == 3);
    CHECK(arcRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(arcRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(arcRoundTripped.roots[2].target.rawSpan == 1);

    const req::Request reversedArcInput{token,
        req::TrimConic{ellipseCache,
            RS_ArcData{{0, 0}, 2, 3.14159265358979323846, 0, true}, {{.1, .9}}, {}, {}}};
    const auto reversedArcReply = LC_OffsetWorkerKernel::run(reversedArcInput);
    const auto& reversedArcOutput = trimmed(reversedArcReply, 3);
    REQUIRE(reversedArcOutput.refusal == trim::Refusal::None);
    REQUIRE(reversedArcOutput.conicFragments.size() == 2);
    REQUIRE(reversedArcOutput.roots.size() == 3);
    const auto reversedArcEncoded = result::encode(reversedArcReply, reversedArcInput);
    REQUIRE(reversedArcEncoded);
    const auto reversedArcDecoded = result::decode(*reversedArcEncoded, reversedArcInput);
    REQUIRE(reversedArcDecoded);
    const auto& reversedArcRoundTripped = std::get<trim::Result>(reversedArcDecoded->result);
    REQUIRE(reversedArcRoundTripped.conicFragments.size() == 2);
    REQUIRE(reversedArcRoundTripped.roots.size() == 3);
    CHECK(reversedArcRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(reversedArcRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(reversedArcRoundTripped.roots[2].target.rawSpan == 1);

    for (const bool reverse : {false, true}) {
        const double start = reverse ? 3.14159265358979323846 : 0;
        const double finish = reverse ? 0 : 3.14159265358979323846;
        const req::Request ellipseArcInput{token,
            req::TrimConic{ellipseCache,
                RS_EllipseData{{0, 0}, {2, 0}, .5, start, finish, reverse}, {{.1, .9}}, {}, {}}};
        const auto ellipseArcReply = LC_OffsetWorkerKernel::run(ellipseArcInput);
        const auto& ellipseArcOutput = trimmed(ellipseArcReply, 3);
        REQUIRE(ellipseArcOutput.refusal == trim::Refusal::None);
        REQUIRE(ellipseArcOutput.conicFragments.size() == 2);
        REQUIRE(ellipseArcOutput.roots.size() == 3);
        CHECK(ellipseArcOutput.roots[0].target.rawSpan == 0);
        CHECK(ellipseArcOutput.roots[1].target.rawSpan == 0);
        CHECK(ellipseArcOutput.roots[2].target.rawSpan == 1);
        const auto ellipseArcEncoded = result::encode(ellipseArcReply, ellipseArcInput);
        REQUIRE(ellipseArcEncoded);
        const auto ellipseArcDecoded = result::decode(*ellipseArcEncoded, ellipseArcInput);
        REQUIRE(ellipseArcDecoded);
        const auto& ellipseArcRoundTripped = std::get<trim::Result>(ellipseArcDecoded->result);
        REQUIRE(ellipseArcRoundTripped.conicFragments.size() == 2);
        REQUIRE(ellipseArcRoundTripped.roots.size() == 3);
        CHECK(ellipseArcRoundTripped.roots[0].target.rawSpan == 0);
        CHECK(ellipseArcRoundTripped.roots[1].target.rawSpan == 0);
        CHECK(ellipseArcRoundTripped.roots[2].target.rawSpan == 1);
    }

    RS_SplineData curvedCache{3, false};
    curvedCache.controlPoints = {
        {-3, 0}, {-1, 1.5}, {1, 1.5}, {3, 0},
        {-3, 0}, {-1, -1.5}, {1, -1.5}, {3, 0}
    };
    curvedCache.weights.assign(curvedCache.controlPoints.size(), 1.0);
    curvedCache.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const req::Request curvedInput{token,
        req::TrimConic{curvedCache, RS_CircleData{{0, 0}, 2}, {{0, 2}}, {}, {}}};
    const auto curvedReply = LC_OffsetWorkerKernel::run(curvedInput);
    const auto& curvedOutput = trimmed(curvedReply, 3);
    REQUIRE(curvedOutput.refusal == trim::Refusal::None);
    REQUIRE(curvedOutput.conicFragments.size() == 1);
    REQUIRE(curvedOutput.roots.size() == 4);
    CHECK(curvedOutput.roots[0].target.rawSpan == 0);
    CHECK(curvedOutput.roots[1].target.rawSpan == 0);
    CHECK(curvedOutput.roots[2].target.rawSpan == 1);
    CHECK(curvedOutput.roots[3].target.rawSpan == 1);
    const auto curvedEncoded = result::encode(curvedReply, curvedInput);
    REQUIRE(curvedEncoded);
    const auto curvedDecoded = result::decode(*curvedEncoded, curvedInput);
    REQUIRE(curvedDecoded);
    const auto& curvedRoundTripped = std::get<trim::Result>(curvedDecoded->result);
    REQUIRE(curvedRoundTripped.conicFragments.size() == 1);
    REQUIRE(curvedRoundTripped.roots.size() == 4);
    CHECK(curvedRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(curvedRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(curvedRoundTripped.roots[2].target.rawSpan == 1);
    CHECK(curvedRoundTripped.roots[3].target.rawSpan == 1);

    RS_SplineData curvedEllipseCache{3, false};
    curvedEllipseCache.controlPoints = {
        {-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
        {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}
    };
    curvedEllipseCache.weights.assign(curvedEllipseCache.controlPoints.size(), 1.0);
    curvedEllipseCache.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const req::Request curvedEllipseInput{token,
        req::TrimConic{curvedEllipseCache,
            RS_EllipseData{{0, 0}, {2, 0}, .5, 0, 0, false}, {{0, 1}}, {}, {}}};
    const auto curvedEllipseReply = LC_OffsetWorkerKernel::run(curvedEllipseInput);
    const auto& curvedEllipseOutput = trimmed(curvedEllipseReply, 3);
    REQUIRE(curvedEllipseOutput.refusal == trim::Refusal::None);
    REQUIRE(curvedEllipseOutput.conicFragments.size() == 1);
    REQUIRE(curvedEllipseOutput.roots.size() == 4);
    CHECK(curvedEllipseOutput.roots[0].target.rawSpan == 0);
    CHECK(curvedEllipseOutput.roots[1].target.rawSpan == 0);
    CHECK(curvedEllipseOutput.roots[2].target.rawSpan == 1);
    CHECK(curvedEllipseOutput.roots[3].target.rawSpan == 1);
    const auto curvedEllipseEncoded = result::encode(curvedEllipseReply, curvedEllipseInput);
    REQUIRE(curvedEllipseEncoded);
    const auto curvedEllipseDecoded = result::decode(*curvedEllipseEncoded, curvedEllipseInput);
    REQUIRE(curvedEllipseDecoded);
    const auto& curvedEllipseRoundTripped = std::get<trim::Result>(curvedEllipseDecoded->result);
    REQUIRE(curvedEllipseRoundTripped.conicFragments.size() == 1);
    REQUIRE(curvedEllipseRoundTripped.roots.size() == 4);
    CHECK(curvedEllipseRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(curvedEllipseRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(curvedEllipseRoundTripped.roots[2].target.rawSpan == 1);
    CHECK(curvedEllipseRoundTripped.roots[3].target.rawSpan == 1);

    const double rotation = .37, cosine = std::cos(rotation), sine = std::sin(rotation);
    const RS_Vector center{1e9, -2e9};
    const auto transform = [&](RS_Vector p) {
        return RS_Vector{center.x + cosine * p.x - sine * p.y,
                         center.y + sine * p.x + cosine * p.y};
    };
    RS_SplineData transformedCache{3, false};
    for (const RS_Vector point : std::array<RS_Vector, 8>{
            RS_Vector{-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
            {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}}) {
        transformedCache.controlPoints.push_back(transform(point));
    }
    transformedCache.weights.assign(transformedCache.controlPoints.size(), 1.0);
    transformedCache.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const RS_EllipseData transformedEllipse{center, {2 * cosine, 2 * sine}, .5, 0, 0, false};
    const RS_Vector transformedPick{center.x - .5 * sine, center.y + .5 * cosine};
    const req::Request transformedInput{token,
        req::TrimConic{transformedCache, transformedEllipse, {transformedPick}, {}, {}}};
    const auto transformedReply = LC_OffsetWorkerKernel::run(transformedInput);
    const auto& transformedOutput = trimmed(transformedReply, 3);
    REQUIRE(transformedOutput.refusal == trim::Refusal::None);
    REQUIRE(transformedOutput.conicFragments.size() == 1);
    REQUIRE(transformedOutput.roots.size() == 4);
    CHECK(transformedOutput.roots[0].target.rawSpan == 0);
    CHECK(transformedOutput.roots[1].target.rawSpan == 0);
    CHECK(transformedOutput.roots[2].target.rawSpan == 1);
    CHECK(transformedOutput.roots[3].target.rawSpan == 1);
    const auto transformedEncoded = result::encode(transformedReply, transformedInput);
    REQUIRE(transformedEncoded);
    const auto transformedDecoded = result::decode(*transformedEncoded, transformedInput);
    REQUIRE(transformedDecoded);
    const auto& transformedRoundTripped = std::get<trim::Result>(transformedDecoded->result);
    REQUIRE(transformedRoundTripped.conicFragments.size() == 1);
    REQUIRE(transformedRoundTripped.roots.size() == 4);
    CHECK(transformedRoundTripped.roots[0].target.rawSpan == 0);
    CHECK(transformedRoundTripped.roots[1].target.rawSpan == 0);
    CHECK(transformedRoundTripped.roots[2].target.rawSpan == 1);
    CHECK(transformedRoundTripped.roots[3].target.rawSpan == 1);

    for (const double scale : {1e-12, 1e-6, 1e6, 1e12}) {
        const auto scalePoint = [&](RS_Vector p) {
            return RS_Vector{scale * (cosine * p.x - sine * p.y),
                             scale * (sine * p.x + cosine * p.y)};
        };
        RS_SplineData scaledCache{3, false};
        for (const RS_Vector point : std::array<RS_Vector, 8>{
                RS_Vector{-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
                {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}}) {
            scaledCache.controlPoints.push_back(scalePoint(point));
        }
        scaledCache.weights.assign(scaledCache.controlPoints.size(), 1.0);
        scaledCache.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
        const RS_EllipseData scaledEllipse{{0, 0}, {2 * scale * cosine, 2 * scale * sine},
                                           .5, 0, 0, false};
        const RS_Vector scaledPick{-scale * .5 * sine, scale * .5 * cosine};
        const req::Request scaledInput{token,
            req::TrimConic{scaledCache, scaledEllipse, {scaledPick}, {}, {}}};
        const auto scaledReply = LC_OffsetWorkerKernel::run(scaledInput);
        const auto& scaledOutput = trimmed(scaledReply, 3);
        REQUIRE(scaledOutput.refusal == trim::Refusal::None);
        REQUIRE(scaledOutput.conicFragments.size() == 1);
        REQUIRE(scaledOutput.roots.size() == 4);
        CHECK(scaledOutput.roots[0].target.rawSpan == 0);
        CHECK(scaledOutput.roots[1].target.rawSpan == 0);
        CHECK(scaledOutput.roots[2].target.rawSpan == 1);
        CHECK(scaledOutput.roots[3].target.rawSpan == 1);
        const auto scaledEncoded = result::encode(scaledReply, scaledInput);
        REQUIRE(scaledEncoded);
        const auto scaledDecoded = result::decode(*scaledEncoded, scaledInput);
        REQUIRE(scaledDecoded);
        const auto& scaledRoundTripped = std::get<trim::Result>(scaledDecoded->result);
        REQUIRE(scaledRoundTripped.conicFragments.size() == 1);
        REQUIRE(scaledRoundTripped.roots.size() == 4);
        CHECK(scaledRoundTripped.roots[0].target.rawSpan == 0);
        CHECK(scaledRoundTripped.roots[1].target.rawSpan == 0);
        CHECK(scaledRoundTripped.roots[2].target.rawSpan == 1);
        CHECK(scaledRoundTripped.roots[3].target.rawSpan == 1);
    }

    for (const bool reverse : {false, true}) {
        const double start = reverse ? 3.14159265358979323846 : 0;
        const double finish = reverse ? 0 : 3.14159265358979323846;
        const req::Request curvedEllipseArcInput{token,
            req::TrimConic{curvedEllipseCache,
                RS_EllipseData{{0, 0}, {2, 0}, .5, start, finish, reverse}, {{.1, .9}}, {}, {}}};
        const auto curvedEllipseArcReply = LC_OffsetWorkerKernel::run(curvedEllipseArcInput);
        const auto& curvedEllipseArcOutput = trimmed(curvedEllipseArcReply, 3);
        REQUIRE(curvedEllipseArcOutput.refusal == trim::Refusal::None);
        REQUIRE(curvedEllipseArcOutput.conicFragments.size() == 2);
        REQUIRE(curvedEllipseArcOutput.roots.size() == 2);
        CHECK(curvedEllipseArcOutput.roots[0].target.rawSpan == 0);
        CHECK(curvedEllipseArcOutput.roots[1].target.rawSpan == 0);
        const auto curvedEllipseArcEncoded = result::encode(curvedEllipseArcReply, curvedEllipseArcInput);
        REQUIRE(curvedEllipseArcEncoded);
        const auto curvedEllipseArcDecoded = result::decode(*curvedEllipseArcEncoded, curvedEllipseArcInput);
        REQUIRE(curvedEllipseArcDecoded);
        const auto& curvedEllipseArcRoundTripped = std::get<trim::Result>(curvedEllipseArcDecoded->result);
        REQUIRE(curvedEllipseArcRoundTripped.conicFragments.size() == 2);
        REQUIRE(curvedEllipseArcRoundTripped.roots.size() == 2);
        CHECK(curvedEllipseArcRoundTripped.roots[0].target.rawSpan == 0);
        CHECK(curvedEllipseArcRoundTripped.roots[1].target.rawSpan == 0);
    }
}

TEST_CASE("offset child rejects unadmitted values before entering computation",
          "[lc-offsetcurve][worker-kernel]") {
    auto op = req::Generate{definition(), {}, {}};
    op.limits.checkLimits.maxVertices = LC_OffsetCheckLimits{}.maxVertices + 1;
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run({token, op}, &trace);
    CHECK(reply.failure == result::Failure::InternalFailure);
    CHECK(std::holds_alternative<std::monostate>(reply.result));
    CHECK_FALSE(trace.computationCompleted); CHECK_FALSE(trace.nativePrepareEntered);
    CHECK_FALSE(trace.checkEntered); CHECK_FALSE(trace.trimEntered);
}

TEST_CASE("offset child serializes actual lowered-budget refusal prefixes without raising caps",
          "[lc-offsetcurve][worker-kernel][limits]") {
    for (unsigned limit = 0; limit < 8; ++limit) {
        CAPTURE(limit);
        auto def = definition();
        def.basis = {{0, 0}, {100, 0}, .5, 0, 3.14159265358979323846, false};
        req::Generate op{def, {}, {}};
        switch (limit) {
        case 0: op.limits.maxSamples = 1; break;
        case 1: op.limits.maxIntersectionPairs = 1; break;
        case 2: op.limits.outputBudget.maxCubicPieces = 1; break;
        case 3: op.limits.outputBudget.maxDeepEntities = 1; break;
        case 4: op.limits.checkLimits.maxDistancePairs = 1; break;
        case 5: op.limits.checkLimits.maxVertices = 1; break;
        case 6: op.limits.checkLimits.maxDepth = 1; break;
        case 7: op.limits.checkLimits.maxOrderingComparisons = 0; break;
        }
        const req::Request request{token, op};
        const auto reply = LC_OffsetWorkerKernel::run(request);
        const auto& output = native(reply, 0);
        CHECK_FALSE(output); CHECK_FALSE(output.curve); CHECK_FALSE(output.changed);
        const auto encoded = result::encode(reply, request);
        REQUIRE(encoded);
        const auto decoded = result::decode(*encoded, request);
        REQUIRE(decoded);
        const auto& retained = std::get<result::Native>(decoded->result);
        CHECK(retained.refusal == output.refusal); CHECK(retained.engineStatus == output.engineStatus);
        CHECK(retained.checkReason == output.checkReason); CHECK(retained.engineRuns == output.engineRuns);
        work(retained.checkWork, output.checkWork); work(retained.throughWork, output.throughWork);
        CHECK(retained.sampleUnits == output.sampleUnits);
        CHECK(retained.attemptedDeepCountComplete == output.attemptedDeepCountComplete);
        CHECK(retained.attemptedOutputUsage.deepEntities == output.attemptedOutputUsage.deepEntities);
    }
}

TEST_CASE("Produce kernel matches shared ellipse source series and records actual adoption C work",
          "[lc-offsetcurve][worker-kernel][produce]") {
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    for (bool native : {false, true}) for (bool preview : {false, true}) {
        auto op = seriesInput(source, native); op.preview = preview;
        const auto value = seriesParity(source, op);
        REQUIRE(value.source.status == LC_OffsetSourceStatus::Succeeded);
        REQUIRE(value.outputStatus == result::OrdinaryStatus::Complete);
        CHECK(value.copyOutputCounts == std::vector<std::size_t>{1, 1});
        if (native && !preview) {
            CHECK(value.source.adoptionAttempts == 2);
            geo::CheckWork actual;
            for (const auto& output : value.outputs) {
                REQUIRE(std::holds_alternative<result::Curve>(output));
                const auto& c = std::get<result::Curve>(output);
                const auto checked = geo::checkCache(c.cache, c.definition, c.worldTolerance); REQUIRE(checked);
                actual.cacheSpans += checked.work.cacheSpans; actual.vertices += checked.work.vertices;
                actual.distancePairs += checked.work.distancePairs; actual.orderingComparisons += checked.work.orderingComparisons;
                actual.deepest = std::max(actual.deepest, checked.work.deepest);
            }
            work(value.source.adoptionCheckWork, actual); CHECK(actual.vertices > 0);
        } else {
            CHECK(value.source.adoptionAttempts == 0); work(value.source.adoptionCheckWork, {});
            for (const auto& output : value.outputs) CHECK_FALSE(std::holds_alternative<result::Curve>(output));
        }
    }
    auto op = seriesInput(source, true); op.context.topLevel = false;
    const auto plain = seriesParity(source, op);
    CHECK(plain.source.adoptionAttempts == 0); CHECK(plain.source.copiesKeptPlain == plain.source.copiesMade);
}

TEST_CASE("Produce resolves the inward pick for a very-large-origin thin ellipse cusp",
          "[lc-offsetcurve][worker-kernel][produce][ellipse][cusp]") {
    const double angle = 3.14159265358979323846 / 6.0;
    RS_Ellipse source{nullptr, RS_EllipseData{{1e7, -1e7}, {100.0 * std::cos(angle), 100.0 * std::sin(angle)},
                                               1e-3, 0.2, 0.0, true}};
    auto op = seriesInput(source);
    op.coordinate = source.getCenter();
    op.fallback = source.getCenter();
    op.distance = 1.1e-4;
    op.copies = 1;

    const auto defaultTolerance = LC_CurveOffset::createEntities(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, op.distance),
        LC_CurveOffset::makeOffsetOptions(source, op.distance), LC_CurveOffset::makeDirectSourceBudget());
    CHECK(defaultTolerance.status == LC_CurveOffsetStatus::Ok);
    CHECK(defaultTolerance.intersectionDiagnostics.stage ==
          LC_CurveOffsetGeometryResult::IntersectionDiagnostics::Stage::MaterializedOutput);
    const auto explicitTolerance = LC_CurveOffset::createEntities(
        source, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, op.distance),
        LC_CurveOffset::makeOffsetOptions(source, op.distance, 0.1 * op.distance),
        LC_CurveOffset::makeDirectSourceBudget());
    CHECK(explicitTolerance.status == LC_CurveOffsetStatus::Ok);
    CHECK(explicitTolerance.intersectionDiagnostics.status == LC_IntersectionStatus::Ok);

    const auto value = seriesParity(source, op);
    REQUIRE(value.source.resolvedSide);
    CHECK(*value.source.resolvedSide == LC_CurveOffsetSide::Right);
    CHECK(value.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(value.source.engineStatus == LC_CurveOffsetStatus::Ok);
    CHECK(value.outputStatus == result::OrdinaryStatus::Complete);
    CHECK(value.copyOutputCounts == std::vector<std::size_t>{1});
    REQUIRE(value.outputs.size() == 1);
    CHECK(std::holds_alternative<RS_SplineData>(value.outputs.front()));
}

TEST_CASE("Produce kernel repeats actual stored caches using raw definition context without native input shells",
          "[lc-offsetcurve][worker-kernel][produce]") {
    RS_Ellipse original{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    auto made = LC_OffsetCurve::create(original, 1, false); REQUIRE(made);
    for (bool native : {false, true}) for (bool preview : {false, true}) {
        auto op = seriesInput(*made.entity, native); op.preview = preview;
        op.context.nativeSource = true; op.context.nativeDefinition = made.entity->definition();
        const auto value = seriesParity(*made.entity, op);
        REQUIRE(value.source.status == LC_OffsetSourceStatus::Succeeded);
        CHECK(value.source.adoptionAttempts == 0);
        if (!native || preview) {
            CHECK(value.rebases.empty()); CHECK(value.source.rebaseEngineRuns == 0);
            for (const auto& output : value.outputs) CHECK_FALSE(std::holds_alternative<result::Curve>(output));
        } else {
            REQUIRE(value.rebases.size() == 2);
            CHECK(value.source.rebaseEngineRuns == 2); CHECK(value.source.cacheEngineRuns == 0);
        }
    }
    auto op = seriesInput(*made.entity, true);
    op.context.nativeSource = true; op.context.nativeDefinition = made.entity->definition();
    op.coordinate = {0, 0}; op.distance = 1; op.copies = 1;
    const auto zero = seriesParity(*made.entity, op);
    REQUIRE(zero.rebases.size() == 1); CHECK(zero.rebases[0].proposalRefusal == LC_OffsetCurveAgain::Refusal::ZeroSum);
    CHECK(zero.source.rebaseEngineRuns == 0); CHECK(zero.source.cacheEngineRuns == 1);
    auto ineligible = seriesInput(*made.entity, true); ineligible.copies = 1;
    ineligible.context.nativeSource = true;
    const auto undefined = seriesParity(*made.entity, ineligible);
    REQUIRE(undefined.keptPlain.size() == 1);
    CHECK(undefined.keptPlain[0].reason == LC_OffsetPlainReason::UndefinedDefinition);
    ineligible.context.nativeDefinition = made.entity->definition(); ineligible.context.topLevel = false;
    const auto nested = seriesParity(*made.entity, ineligible);
    REQUIRE(nested.keptPlain.size() == 1); CHECK(nested.keptPlain[0].reason == LC_OffsetPlainReason::NotTopLevel);
    for (const auto& output : nested.outputs) CHECK_FALSE(std::holds_alternative<result::Curve>(output));
    op.coordinate = {3, 2}; op.distance = .25; op.limits.maxSamples = 1;
    const auto refused = seriesParity(*made.entity, op);
    CHECK(refused.source.status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(refused.copyOutputCounts.empty()); CHECK(refused.outputs.empty());
    CHECK(refused.outputStatus == result::OrdinaryStatus::None);
    CHECK(refused.source.rebaseEngineRuns == 1); CHECK(refused.source.sampleUnits > 1);
}

TEST_CASE("Produce kernel preserves real vanished prefixes and aggregate cap unsupported receipts",
          "[lc-offsetcurve][worker-kernel][produce]") {
    RS_Ellipse circle{nullptr, RS_EllipseData{{0, 0}, {5, 0}, 1}};
    auto op = seriesInput(circle); op.coordinate = {0, 0}; op.distance = 2; op.copies = 3;
    const auto prefix = seriesParity(circle, op);
    REQUIRE(prefix.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(prefix.source.copiesMade == 2); CHECK(prefix.source.stoppedBy == LC_OffsetSourceStatus::Vanished);
    CHECK(prefix.copyOutputCounts == std::vector<std::size_t>{1, 1});
    op.distance = 1; op.copies = 1;
    const auto baseline = seriesParity(circle, op);
    REQUIRE(baseline.outputStatus == result::OrdinaryStatus::Complete);
    op.limits.perSource.maxCubicPieces = baseline.source.usage.cubicPieces;
    const auto seam = seriesParity(circle, op);
    REQUIRE(seam.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(seam.source.usage.cubicPieces == baseline.source.usage.cubicPieces);
    CHECK(seam.outputStatus == result::OrdinaryStatus::Unsupported); CHECK(seam.outputs.empty());
    CHECK(seam.copyOutputCounts == baseline.copyOutputCounts);
}

TEST_CASE("Produce raw ellipse adapters preserve captured bounds and do not repair source angles",
          "[lc-offsetcurve][worker-kernel][produce][raw]") {
    class RawSource final : public RS_Ellipse {
    public:
        RawSource(const RS_EllipseData& d, const RS_Vector& lo, const RS_Vector& hi) {
            m_data = d; m_minV = lo; m_maxV = hi;
        }
    };
    RS_Ellipse normal{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    // Captured bounds are values, not a request to calculateBorders() and repair raw data.
    RawSource captured{normal.getData(), {-1e9, -1e9}, {1e9, 1e9}};
    auto op = seriesInput(captured); op.copies = 1; op.coordinate = {1.1, .05}; op.fallback = RS_Vector{0, 0};
    const auto fallback = seriesParity(captured, op);
    REQUIRE(fallback.source.resolvedSide);
    CHECK(*fallback.source.resolvedSide == LC_CurveOffsetSide::Left);
    op.distance = -.25; seriesParity(captured, op);
    auto tiny = normal.getData(); tiny.angle1 = 0; tiny.angle2 = 1e-12; tiny.isArc = true;
    RawSource unmodified{tiny, normal.getMin(), normal.getMax()};
    op = seriesInput(unmodified); op.copies = 1;
    seriesParity(unmodified, op); // Compare the raw source, not its constructor-normalized whole ellipse.
}

TEST_CASE("Cached Produce reuses per-copy geometry with zero producer effort and preserves side and eviction",
          "[lc-offsetcurve][worker-kernel][preview-portable]") {
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    req::CachedProduce op{seriesInput(source), {}}; op.produce.preview = true;
    auto first = cachedSeries(op);
    REQUIRE(first.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(first.source.cacheEngineRuns == 2); REQUIRE(first.previewCache);
    CHECK(first.previewCache->entries.size() == 2);
    op.cache = *first.previewCache;
    op.produce.limits.maxSamples = 1; op.produce.limits.maxIntersectionPairs = 1;
    const auto reused = cachedSeries(op);
    CHECK(reused.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(reused.source.cacheEngineRuns == 0); CHECK(reused.source.sampleUnits == 0);
    CHECK(reused.source.intersectionPairAllowance == 0); CHECK(reused.source.reusedCacheCopies == 2);
    REQUIRE(reused.reusedCopies.size() == 2);
    CHECK(reused.reusedCopies[0].copy == 1); CHECK(reused.reusedCopies[1].copy == 2);
    CHECK(reused.previewCache->revision == op.cache.revision);
    op.produce.limits = {}; op.produce.coordinate = {0, 0};
    const auto opposite = cachedSeries(op);
    REQUIRE(opposite.source.resolvedSide); REQUIRE(first.source.resolvedSide);
    CHECK(opposite.source.resolvedSide != first.source.resolvedSide);
    CHECK(opposite.source.reusedCacheCopies == 0); CHECK(opposite.source.cacheEngineRuns == 2);
    op.produce.coordinate = {3, 2}; op.produce.distance = .5;
    op.cache.otherEntries = 254;
    const auto evicted = cachedSeries(op);
    CHECK(evicted.source.reusedCacheCopies == 1); CHECK(evicted.source.cacheEngineRuns == 1);
    REQUIRE(evicted.previewCache); CHECK(evicted.previewCache->cleared);
    CHECK(evicted.previewCache->otherEntries == 0); CHECK(evicted.previewCache->entries.size() == 1);
}

TEST_CASE("Cached Produce refusal budgets grow correctly and cached ellipse adoption still runs C",
          "[lc-offsetcurve][worker-kernel][preview-portable]") {
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    req::CachedProduce op{seriesInput(source), {}}; op.produce.preview = true; op.produce.copies = 1;
    const auto initial = cachedSeries(op); REQUIRE(initial.previewCache);
    op.cache = *initial.previewCache;
    op.produce.preview = false; op.produce.asOffsetCurve = true;
    const auto native = cachedSeries(op);
    REQUIRE(native.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(native.source.reusedCacheCopies == 1); CHECK(native.source.cacheEngineRuns == 0);
    CHECK(native.source.adoptionAttempts == 1); CHECK(native.source.adoptionCheckWork.vertices > 0);
    REQUIRE(native.outputs.size() == 1); REQUIRE(std::holds_alternative<result::Curve>(native.outputs[0]));
    auto& shape = op.cache.entries[0].geometry[0];
    if (auto* line = std::get_if<RS_LineData>(&shape)) line->endpoint.x += 100;
    else std::get<RS_SplineData>(shape).controlPoints[0].x += 100;
    const auto unchecked = cachedSeries(op);
    CHECK(unchecked.source.adoptionAttempts == 1);
    REQUIRE(unchecked.outputs.size() == 1); CHECK_FALSE(std::holds_alternative<result::Curve>(unchecked.outputs[0]));
    REQUIRE(unchecked.keptPlain.size() == 1);
    CHECK(unchecked.keptPlain[0].reason == LC_OffsetPlainReason::CheckFailed);
    auto& e = op.cache.entries[0]; e.geometry.clear(); e.usage = {};
    e.status = LC_CurveOffsetStatus::LimitExceeded; e.budget = {1, 1, 1};
    op.produce.asOffsetCurve = false; op.produce.preview = true; op.produce.limits.perSource = e.budget;
    const auto refused = cachedSeries(op);
    CHECK(refused.source.status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(refused.source.cacheEngineRuns == 0); CHECK(refused.source.reusedCacheCopies == 1);
    op.produce.limits = {};
    const auto grown = cachedSeries(op);
    CHECK(grown.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(grown.source.cacheEngineRuns == 1); CHECK(grown.source.reusedCacheCopies == 0);
}

TEST_CASE("Cached Produce native zero-sum repeats use the distinct stored-cache fallback",
          "[lc-offsetcurve][worker-kernel][preview-portable]") {
    RS_Ellipse original{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    auto source = LC_OffsetCurve::create(original, 1, false); REQUIRE(source);
    auto input = seriesInput(*source.entity, true); input.context.nativeSource = true;
    input.context.nativeDefinition = source.entity->definition();
    input.coordinate = {0, 0}; input.distance = 1; input.copies = 1; input.preview = true;
    req::CachedProduce op{input, {}};
    const auto preview = cachedSeries(op); REQUIRE(preview.previewCache);
    op.cache = *preview.previewCache; op.produce.preview = false;
    const auto fallback = cachedSeries(op);
    REQUIRE(fallback.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(fallback.source.reusedCacheCopies == 1); CHECK(fallback.source.cacheEngineRuns == 0);
    CHECK(fallback.source.rebaseEngineRuns == 0); CHECK(fallback.source.sampleUnits == 0);
    REQUIRE(fallback.rebases.size() == 1);
    CHECK(fallback.rebases[0].proposalRefusal == LC_OffsetCurveAgain::Refusal::ZeroSum);
    REQUIRE(fallback.keptPlain.size() == 1); CHECK(fallback.keptPlain[0].reason == LC_OffsetPlainReason::ZeroSum);
    for (const auto& output : fallback.outputs) CHECK_FALSE(std::holds_alternative<result::Curve>(output));
}

TEST_CASE("Cached Produce transports real cubic spline records without geometry repair",
          "[lc-offsetcurve][worker-kernel][preview-portable]") {
    RS_Ellipse source{nullptr, RS_EllipseData{{0, 0}, {3, 0}, .7, 0, 1.5, false}};
    req::CachedProduce op{seriesInput(source), {}}; op.produce.copies = 1; op.produce.preview = true;
    op.produce.coordinate = {8, 8};
    const auto first = cachedSeries(op); REQUIRE(first.source.status == LC_OffsetSourceStatus::Succeeded);
    REQUIRE(first.previewCache); REQUIRE(first.previewCache->entries.size() == 1);
    REQUIRE_FALSE(first.previewCache->entries[0].geometry.empty());
    bool spline = false;
    for (const auto& value : first.previewCache->entries[0].geometry) spline |= std::holds_alternative<RS_SplineData>(value);
    REQUIRE(spline);
    op.cache = *first.previewCache; op.produce.limits.maxSamples = 1;
    const auto reused = cachedSeries(op);
    CHECK(reused.source.status == LC_OffsetSourceStatus::Succeeded);
    CHECK(reused.source.cacheEngineRuns == 0); CHECK(reused.source.reusedCacheCopies == 1);
    REQUIRE(reused.outputs.size() == first.outputs.size());
    for (std::size_t i = 0; i < reused.outputs.size(); ++i) {
        const auto& a = std::get<RS_SplineData>(reused.outputs[i]);
        const auto& b = std::get<RS_SplineData>(first.outputs[i]);
        CHECK(req::Values::encodeCache(a) == req::Values::encodeCache(b));
    }
}

TEST_CASE("polyline worker generation and cache admission survive scale and translation",
          "[lc-offsetcurve][worker-kernel][source-cache][polyline][translation]") {
    const double pi = std::acos(-1.0);
    const std::array<LC_OffsetPolylineData, 6> variants{{
        {{0, 0}, {2, 2}, false,
         {RS_ArcData{{1, 0}, 1, pi, 0, false}, RS_LineData{{2, 0}, {2, 2}}}},
        {{2, 2}, {0, 0}, false,
         {RS_LineData{{2, 2}, {2, 0}}, RS_ArcData{{1, 0}, 1, 0, pi, true}}},
        {{0, 0}, {0, 0}, true,
         {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
          RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}},
        {{2, 0}, {2, 0}, true,
         {RS_ArcData{{0, 0}, 2, 0, pi / 2, false},
          RS_ArcData{{0, 0}, 2, pi / 2, pi, false},
          RS_ArcData{{0, 0}, 2, pi, 3 * pi / 2, false},
          RS_ArcData{{0, 0}, 2, 3 * pi / 2, 2 * pi, false}}},
        {{1, 0}, {1, 0}, true,
         {RS_LineData{{1, 0}, {9, 0}},
          RS_ArcData{{9, 1}, 1, 3 * pi / 2, 2 * pi, false},
          RS_LineData{{10, 1}, {10, 9}},
          RS_ArcData{{9, 9}, 1, 0, pi / 2, false},
          RS_LineData{{9, 10}, {1, 10}},
          RS_ArcData{{1, 9}, 1, pi / 2, pi, false},
          RS_LineData{{0, 9}, {0, 1}},
          RS_ArcData{{1, 1}, 1, pi, 3 * pi / 2, false}}},
        {{1, 0}, {1, 0}, true,
         {RS_LineData{{1, 0}, {12, 0}},
          RS_ArcData{{12, 2}, 2, 3 * pi / 2, 2 * pi, false},
          RS_LineData{{14, 2}, {14, 8.25}},
          RS_ArcData{{13.25, 8.25}, 0.75, 0, pi / 2, false},
          RS_LineData{{13.25, 9}, {1.5, 9}},
          RS_ArcData{{1.5, 7.5}, 1.5, pi / 2, pi, false},
          RS_LineData{{0, 7.5}, {0, 1}},
          RS_ArcData{{1, 1}, 1, pi, 3 * pi / 2, false}}}}};
    constexpr std::array<double, 3> scales{1e-3, 1.0, 1e3};
    constexpr std::array<double, 2> translationRatios{1e4, 1e6};
    constexpr std::array<double, 4> normalizedDistances{-.25, -.1, .1, .25};
    const auto transform = [](LC_OffsetPolylineData data, const double scale,
                              const RS_Vector& translation) {
        const auto point = [&](RS_Vector& value) {
            value.x = value.x * scale + translation.x;
            value.y = value.y * scale + translation.y;
            value.z *= scale;
        };
        point(data.startpoint);
        point(data.endpoint);
        for (auto& segment : data.segments) {
            std::visit([&](auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, RS_LineData>) {
                    point(value.startpoint);
                    point(value.endpoint);
                } else {
                    point(value.center);
                    value.radius *= scale;
                }
            }, segment);
        }
        return LC_OffsetSourceGeometry{std::move(data)};
    };
    const auto asSpline = [](const req::Cutter& item) {
        if (const auto* spline = std::get_if<RS_SplineData>(&item)) return *spline;
        const auto& segment = std::get<req::Segment>(item);
        RS_SplineData line{1, false};
        line.controlPoints = {segment.start, segment.end};
        line.knotslist = {0, 0, 1, 1};
        line.weights = {1, 1};
        return line;
    };
    const auto geometryError = [](const RS_Spline& centered, const RS_Spline& translated,
                                  const RS_Vector& translation) {
        double centeredFirst = 0.0, centeredLast = 0.0;
        double translatedFirst = 0.0, translatedLast = 0.0;
        REQUIRE(centered.getParameterDomain(centeredFirst, centeredLast));
        REQUIRE(translated.getParameterDomain(translatedFirst, translatedLast));
        double forward = 0.0;
        double reverse = 0.0;
        for (int i = 0; i <= 128; ++i) {
            const double fraction = static_cast<double>(i) / 128.0;
            const auto local = centered.getPointAt(centeredFirst + (centeredLast - centeredFirst) * fraction);
            const auto worldForward = translated.getPointAt(
                translatedFirst + (translatedLast - translatedFirst) * fraction);
            const auto worldReverse = translated.getPointAt(
                translatedLast - (translatedLast - translatedFirst) * fraction);
            REQUIRE(local.valid);
            REQUIRE(worldForward.valid);
            REQUIRE(worldReverse.valid);
            forward = std::max(forward, std::hypot(
                local.x - (worldForward.x - translation.x),
                local.y - (worldForward.y - translation.y)));
            reverse = std::max(reverse, std::hypot(
                local.x - (worldReverse.x - translation.x),
                local.y - (worldReverse.y - translation.y)));
        }
        return std::min(forward, reverse);
    };
    const auto sampledHausdorff = [](const RS_Spline& centered, const RS_Spline& translated,
                                    const RS_Vector& translation) {
        double centeredFirst = 0.0, centeredLast = 0.0;
        double translatedFirst = 0.0, translatedLast = 0.0;
        REQUIRE(centered.getParameterDomain(centeredFirst, centeredLast));
        REQUIRE(translated.getParameterDomain(translatedFirst, translatedLast));
        constexpr int sampleCount = 256;
        std::array<RS_Vector, sampleCount + 1> centeredPoints;
        std::array<RS_Vector, sampleCount + 1> translatedPoints;
        for (int i = 0; i <= sampleCount; ++i) {
            const double fraction = static_cast<double>(i) / sampleCount;
            centeredPoints[static_cast<std::size_t>(i)] = centered.getPointAt(
                centeredFirst + (centeredLast - centeredFirst) * fraction);
            translatedPoints[static_cast<std::size_t>(i)] = translated.getPointAt(
                translatedFirst + (translatedLast - translatedFirst) * fraction) - translation;
            REQUIRE(centeredPoints[static_cast<std::size_t>(i)].valid);
            REQUIRE(translatedPoints[static_cast<std::size_t>(i)].valid);
        }
        const auto directedDistance = [](const auto& points, const auto& polyline) {
            double maximum = 0.0;
            for (const RS_Vector& point : points) {
                double nearest = std::numeric_limits<double>::infinity();
                for (std::size_t i = 1; i < polyline.size(); ++i) {
                    const RS_Vector start = polyline[i - 1];
                    const RS_Vector delta = polyline[i] - start;
                    const double lengthSquared = delta.x * delta.x + delta.y * delta.y;
                    const double fraction = lengthSquared > 0.0
                        ? std::clamp(((point.x - start.x) * delta.x +
                                      (point.y - start.y) * delta.y) / lengthSquared, 0.0, 1.0)
                        : 0.0;
                    const double dx = point.x - (start.x + fraction * delta.x);
                    const double dy = point.y - (start.y + fraction * delta.y);
                    nearest = std::min(nearest, std::hypot(dx, dy));
                }
                maximum = std::max(maximum, nearest);
            }
            return maximum;
        };
        const double forward = directedDistance(centeredPoints, translatedPoints);
        const double reverse = directedDistance(translatedPoints, centeredPoints);
        return std::max(forward, reverse);
    };
    const auto ulp = [](const double value) {
        const double magnitude = std::abs(value);
        return std::nextafter(magnitude, std::numeric_limits<double>::infinity()) - magnitude;
    };

    std::size_t cells = 0;
    std::size_t generatedCells = 0;
    std::size_t generationRefusedCells = 0;
    std::size_t validatedBranches = 0;
    std::size_t expectedValidatedBranches = 0;
    std::size_t centeredAdmitted = 0;
    std::size_t centeredRefused = 0;
    std::size_t translatedAdmitted = 0;
    std::size_t translatedRefused = 0;
    for (std::size_t variant = 0; variant < variants.size(); ++variant) {
        for (const double scale : scales) {
            for (const double ratio : translationRatios) {
                const RS_Vector translation{ratio * scale, -ratio * scale};
                const auto centeredSource = transform(variants[variant], scale, {});
                const auto translatedSource = transform(variants[variant], scale, translation);
                REQUIRE(centeredSource.isWellFormed());
                REQUIRE(translatedSource.isWellFormed());
                for (const double normalizedDistance : normalizedDistances) {
                    ++cells;
                    CAPTURE(variant, scale, ratio, normalizedDistance);
                    const double signedDistance = normalizedDistance * scale;
                    const LC_OffsetSourceDefinition centeredDefinition{
                        centeredSource, signedDistance, 1e-4, false};
                    const LC_OffsetSourceDefinition translatedDefinition{
                        translatedSource, signedDistance, 1e-4, false};
                    const auto centeredReply = LC_OffsetWorkerKernel::run(
                        {token, req::GenerateSource{centeredDefinition, {}}});
                    const auto translatedReply = LC_OffsetWorkerKernel::run(
                        {token, req::GenerateSource{translatedDefinition, {}}});
                    const auto& centered = native(centeredReply, 7);
                    const auto& translated = native(translatedReply, 7);
                    const int centeredEngine = centered.engineStatus
                        ? static_cast<int>(*centered.engineStatus) : -1;
                    const int translatedEngine = translated.engineStatus
                        ? static_cast<int>(*translated.engineStatus) : -1;
                    CAPTURE(centeredEngine, translatedEngine,
                            static_cast<int>(centered.ordinaryStatus),
                            static_cast<int>(translated.ordinaryStatus),
                            static_cast<int>(centered.refusal),
                            static_cast<int>(translated.refusal));
                    CHECK(centered.engineStatus == translated.engineStatus);
                    CHECK(centered.ordinaryStatus == translated.ordinaryStatus);
                    CHECK(centered.ordinary.size() == translated.ordinary.size());
                    const auto generated = [](const result::Native& output) {
                        return output.engineStatus == LC_CurveOffsetStatus::Ok &&
                            output.ordinaryStatus == result::OrdinaryStatus::Complete &&
                            !output.ordinary.empty();
                    };
                    const bool centeredGenerated = generated(centered);
                    const bool translatedGenerated = generated(translated);
                    REQUIRE(centeredGenerated == translatedGenerated);
                    if (!centeredGenerated) {
                        CHECK(centered.ordinary.empty());
                        CHECK(translated.ordinary.empty());
                        CHECK_FALSE(centered.changed);
                        CHECK_FALSE(translated.changed);
                        ++generationRefusedCells;
                        continue;
                    }
                    ++generatedCells;
                    const auto centeredEntity = centeredSource.makeEntity();
                    const auto translatedEntity = translatedSource.makeEntity();
                    REQUIRE(centeredEntity);
                    REQUIRE(translatedEntity);
                    const auto centeredOptions = LC_OffsetWorkerTolerance::directOptions(
                        centeredDefinition, *centeredEntity);
                    const auto translatedOptions = LC_OffsetWorkerTolerance::directOptions(
                        translatedDefinition, *translatedEntity);
                    REQUIRE(centeredOptions);
                    REQUIRE(translatedOptions);
                    const double geometryLimit = 4.0 * std::max(
                        centeredOptions->tolerance.requestedGeometry,
                        translatedOptions->tolerance.requestedGeometry) +
                        64.0 * std::max(ulp(translation.x), ulp(translation.y));
                    std::vector<RS_Spline> centeredSplines;
                    std::vector<RS_Spline> translatedSplines;
                    for (const auto& item : centered.ordinary)
                        centeredSplines.emplace_back(nullptr, asSpline(item));
                    for (const auto& item : translated.ordinary)
                        translatedSplines.emplace_back(nullptr, asSpline(item));
                    std::vector<bool> matched(translatedSplines.size(), false);
                    for (const auto& local : centeredSplines) {
                        double best = std::numeric_limits<double>::infinity();
                        std::size_t bestIndex = translatedSplines.size();
                        for (std::size_t candidate = 0; candidate < translatedSplines.size(); ++candidate) {
                            if (matched[candidate]) continue;
                            const double error = variant >= 3
                                ? sampledHausdorff(local, translatedSplines[candidate], translation)
                                : geometryError(local, translatedSplines[candidate], translation);
                            if (error < best) {
                                best = error;
                                bestIndex = candidate;
                            }
                        }
                        REQUIRE(bestIndex < translatedSplines.size());
                        matched[bestIndex] = true;
                        CHECK(best <= geometryLimit);
                    }

                    const auto validate = [&](const result::Native& output,
                                              const LC_OffsetSourceDefinition& definition) {
                        expectedValidatedBranches += output.ordinary.size();
                        bool admitted = false;
                        for (const auto& item : output.ordinary) {
                            auto cache = asSpline(item);
                            const auto fingerprint = RS_Spline::geometryFingerprint(cache);
                            const auto reply = LC_OffsetWorkerKernel::run(
                                {token, req::ValidateSourceCache{cache, definition, {}}});
                            const auto& checked = native(reply, 8);
                            ++validatedBranches;
                            if (output.ordinary.size() == 1) {
                                CHECK(checked.refusal == LC_OffsetCurveRefusal::None);
                                CHECK(checked.changed);
                                admitted = checked.refusal == LC_OffsetCurveRefusal::None &&
                                    checked.changed;
                            } else {
                                CHECK(checked.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
                                CHECK_FALSE(checked.changed);
                                CHECK(RS_Spline::geometryFingerprint(cache) == fingerprint);
                            }
                        }
                        return admitted;
                    };
                    if (validate(centered, centeredDefinition)) ++centeredAdmitted;
                    else ++centeredRefused;
                    if (validate(translated, translatedDefinition)) ++translatedAdmitted;
                    else ++translatedRefused;
                }
            }
        }
    }
    CHECK(cells == variants.size() * scales.size() * translationRatios.size() * normalizedDistances.size());
    CHECK(generatedCells + generationRefusedCells == cells);
    CHECK(centeredAdmitted + centeredRefused == generatedCells);
    CHECK(translatedAdmitted + translatedRefused == generatedCells);
    CHECK(validatedBranches == expectedValidatedBranches);
    CHECK(generatedCells > 0);
    CHECK(centeredAdmitted > 0);
    CHECK(translatedAdmitted > 0);
}

TEST_CASE("offset worker reports quadratic fit tangent verification work limit",
          "[lc-offsetcurve][worker-kernel][fit-tangent-budget]") {
    LC_SplinePointsData data{false, false};
    for (std::size_t i = 0; i < 515; ++i)
        data.splinePoints.emplace_back(static_cast<double>(i), 0.0);
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1.0, 0.0};
    data.fitTolerance = 1e-8;
    const LC_OffsetSourceDefinition definition{
        LC_OffsetSourceGeometry{data}, 0.25, 1e-4, false};
    const req::Request generate{token, req::GenerateSource{definition, {}}};
    LC_OffsetWorkerKernel::Trace trace;
    const auto reply = LC_OffsetWorkerKernel::run(generate, &trace);
    const auto& generated = native(reply, 7);
    CHECK(generated.refusal == LC_OffsetCurveRefusal::Engine);
    CHECK(generated.engineRuns == 1);
    CHECK(generated.engineStatus == LC_CurveOffsetStatus::LimitExceeded);
    CHECK(generated.ordinaryStatus == result::OrdinaryStatus::None);
    CHECK(generated.ordinary.empty());
    CHECK_FALSE(generated.changed);
    CHECK_FALSE(generated.curve);
    CHECK(trace.nativePrepareEntered);
    CHECK(trace.computationCompleted);
    const auto& retained = std::get<LC_SplinePointsData>(definition.source.value);
    CHECK(retained.splinePoints == data.splinePoints);
    CHECK(retained.controlPoints == data.controlPoints);
}
