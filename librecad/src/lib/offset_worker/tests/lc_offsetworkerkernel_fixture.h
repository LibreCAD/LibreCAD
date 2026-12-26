/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETWORKERKERNEL_FIXTURE_H
#define LC_OFFSETWORKERKERNEL_FIXTURE_H

// Shared fixtures of the lc_offsetworkerkernel_tests* test files.

/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "../lc_offsetworkerkernel.h"
#include "../lc_offsetworkersourcecache.h"
#include "../lc_offsetworkertolerance.h"
#include "rs_ellipse.h"
#include "rs_arc.h"
#include "rs_line.h"
#include "rs_spline.h"
#include "lc_hyperbola.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include <boost/multiprecision/cpp_bin_float.hpp>

namespace req = LC_OffsetWorkerRequest;
namespace result = LC_OffsetWorkerResult;
namespace trim = LC_OffsetCacheTrim;
namespace geo = LC_EllipseOffsetGeometry;
namespace {
using SplineOracle = boost::multiprecision::number<
    boost::multiprecision::cpp_bin_float<256>>;

// Independent homogeneous de Boor evaluation for conditioning diagnostics.
struct HomogeneousPoint {
    SplineOracle x;
    SplineOracle y;
    SplineOracle w;
};

bool insertRationalKnot(RS_SplineData& data, const double knot) {
    struct WeightedControlPoint {
        double x;
        double y;
        double w;
    };
    const std::size_t degree = data.degree;
    const std::size_t count = data.controlPoints.size();
    if (degree == 0 || count <= degree || data.weights.size() != count ||
        data.knotslist.size() != count + degree + 1) {
        return false;
    }
    const std::size_t last = count - 1;
    const auto upper = std::upper_bound(data.knotslist.begin(),
                                        data.knotslist.end(), knot);
    if (upper == data.knotslist.begin()) return false;
    const std::size_t span =
        static_cast<std::size_t>(upper - data.knotslist.begin() - 1);
    const std::size_t multiplicity = static_cast<std::size_t>(std::count(
        data.knotslist.begin(), data.knotslist.end(), knot));
    if (span < degree || span > last || multiplicity >= degree) return false;

    std::vector<WeightedControlPoint> points;
    points.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        points.push_back({data.controlPoints[i].x * data.weights[i],
                          data.controlPoints[i].y * data.weights[i],
                          data.weights[i]});
    }
    std::vector<WeightedControlPoint> inserted(count + 1);
    for (std::size_t i = 0; i <= span - degree; ++i)
        inserted[i] = points[i];
    for (std::size_t i = span - multiplicity; i <= last; ++i)
        inserted[i + 1] = points[i];
    for (std::size_t i = span - degree + 1;
         i <= span - multiplicity; ++i) {
        const double denominator =
            data.knotslist[i + degree] - data.knotslist[i];
        if (!(denominator > 0.0)) return false;
        const double alpha = (knot - data.knotslist[i]) / denominator;
        inserted[i] = {
            alpha * points[i].x + (1.0 - alpha) * points[i - 1].x,
            alpha * points[i].y + (1.0 - alpha) * points[i - 1].y,
            alpha * points[i].w + (1.0 - alpha) * points[i - 1].w};
    }
    data.knotslist.insert(data.knotslist.begin() + span + 1, knot);
    data.controlPoints.resize(count + 1);
    data.weights.resize(count + 1);
    for (std::size_t i = 0; i <= count; ++i) {
        if (!(inserted[i].w > 0.0)) return false;
        data.controlPoints[i] = {inserted[i].x / inserted[i].w,
                                 inserted[i].y / inserted[i].w};
        data.weights[i] = inserted[i].w;
    }
    return true;
}

std::pair<SplineOracle, SplineOracle> evaluateSplineOracle(
    const RS_SplineData& data, const SplineOracle& parameter) {
    const std::size_t degree = data.degree;
    const std::size_t lastControl = data.controlPoints.size() - 1;
    std::size_t low = degree;
    std::size_t high = lastControl + 1;
    while (high - low > 1) {
        const std::size_t middle = (low + high) / 2;
        if (parameter < SplineOracle{data.knotslist[middle]}) high = middle;
        else low = middle;
    }
    const std::size_t span = low;
    std::vector<HomogeneousPoint> work(degree + 1);
    for (std::size_t j = 0; j <= degree; ++j) {
        const std::size_t index = span - degree + j;
        const SplineOracle weight{data.weights[index]};
        work[j] = {SplineOracle{data.controlPoints[index].x} * weight,
                   SplineOracle{data.controlPoints[index].y} * weight,
                   weight};
    }
    for (std::size_t r = 1; r <= degree; ++r) {
        for (std::size_t j = degree; j >= r; --j) {
            const std::size_t index = span - degree + j;
            const SplineOracle denominator{
                data.knotslist[index + degree - r + 1] - data.knotslist[index]};
            const SplineOracle alpha =
                (parameter - SplineOracle{data.knotslist[index]}) / denominator;
            work[j] = {work[j - 1].x * (1 - alpha) + work[j].x * alpha,
                       work[j - 1].y * (1 - alpha) + work[j].y * alpha,
                       work[j - 1].w * (1 - alpha) + work[j].w * alpha};
            if (j == r) break;
        }
    }
    return {work[degree].x / work[degree].w,
            work[degree].y / work[degree].w};
}

std::optional<HomogeneousPoint> evaluateHomogeneousSplineOracle(
    const std::vector<HomogeneousPoint>& controls,
    const std::vector<SplineOracle>& knots, const std::size_t degree,
    const SplineOracle& parameter, const bool leftLimit) {
    if (controls.empty() || degree >= controls.size() ||
        knots.size() != controls.size() + degree + 1) {
        return std::nullopt;
    }
    std::size_t span = controls.size();
    for (std::size_t candidate = degree; candidate < controls.size(); ++candidate) {
        const bool contains = leftLimit
                                  ? knots[candidate] < parameter &&
                                        parameter <= knots[candidate + 1]
                                  : knots[candidate] <= parameter &&
                                        parameter < knots[candidate + 1];
        if (contains && knots[candidate] < knots[candidate + 1]) {
            span = candidate;
            break;
        }
    }
    if (span == controls.size()) return std::nullopt;

    std::vector<HomogeneousPoint> work(degree + 1);
    for (std::size_t j = 0; j <= degree; ++j)
        work[j] = controls[span - degree + j];
    for (std::size_t order = 1; order <= degree; ++order) {
        for (std::size_t j = degree; j >= order; --j) {
            const std::size_t index = span - degree + j;
            const SplineOracle denominator =
                knots[index + degree - order + 1] - knots[index];
            const SplineOracle alpha = denominator == 0
                                           ? SplineOracle{0}
                                           : (parameter - knots[index]) / denominator;
            work[j] = {
                work[j - 1].x * (1 - alpha) + work[j].x * alpha,
                work[j - 1].y * (1 - alpha) + work[j].y * alpha,
                work[j - 1].w * (1 - alpha) + work[j].w * alpha};
            if (j == order) break;
        }
    }
    return work[degree];
}

std::optional<SplineOracle> oracleSplineCurvatureLimit(
    const RS_SplineData& data, const SplineOracle& parameter,
    const bool leftLimit) {
    if (data.degree < 2 || data.controlPoints.size() < data.degree + 1 ||
        data.knotslist.size() != data.controlPoints.size() + data.degree + 1 ||
        (!data.weights.empty() && data.weights.size() != data.controlPoints.size())) {
        return std::nullopt;
    }

    std::vector<HomogeneousPoint> controls;
    controls.reserve(data.controlPoints.size());
    for (std::size_t i = 0; i < data.controlPoints.size(); ++i) {
        const SplineOracle weight{data.weights.empty() ? 1.0 : data.weights[i]};
        controls.push_back({SplineOracle{data.controlPoints[i].x} * weight,
                            SplineOracle{data.controlPoints[i].y} * weight,
                            weight});
    }
    std::vector<SplineOracle> knots;
    knots.reserve(data.knotslist.size());
    for (const double knot : data.knotslist) knots.emplace_back(knot);
    std::size_t degree = data.degree;
    std::array<std::vector<HomogeneousPoint>, 3> derivatives;
    std::array<std::vector<SplineOracle>, 3> derivativeKnots;
    derivatives[0] = controls;
    derivativeKnots[0] = knots;
    for (std::size_t order = 1; order <= 2; ++order) {
        const auto& previous = derivatives[order - 1];
        const auto& previousKnots = derivativeKnots[order - 1];
        if (previous.size() < 2 || degree == 0) return std::nullopt;
        auto& current = derivatives[order];
        current.reserve(previous.size() - 1);
        for (std::size_t i = 0; i + 1 < previous.size(); ++i) {
            const SplineOracle denominator =
                previousKnots[i + degree + 1] - previousKnots[i + 1];
            const SplineOracle scale = denominator == 0
                                           ? SplineOracle{0}
                                           : SplineOracle{degree} / denominator;
            current.push_back({(previous[i + 1].x - previous[i].x) * scale,
                               (previous[i + 1].y - previous[i].y) * scale,
                               (previous[i + 1].w - previous[i].w) * scale});
        }
        auto& currentKnots = derivativeKnots[order];
        currentKnots.assign(previousKnots.begin() + 1, previousKnots.end() - 1);
        --degree;
    }

    const auto position = evaluateHomogeneousSplineOracle(
        derivatives[0], derivativeKnots[0], data.degree, parameter, leftLimit);
    const auto first = evaluateHomogeneousSplineOracle(
        derivatives[1], derivativeKnots[1], data.degree - 1, parameter, leftLimit);
    const auto second = evaluateHomogeneousSplineOracle(
        derivatives[2], derivativeKnots[2], data.degree - 2, parameter, leftLimit);
    if (!position || !first || !second || position->w == 0) return std::nullopt;

    const auto rationalDerivatives = [](const SplineOracle& coordinate,
                                        const SplineOracle& firstCoordinate,
                                        const SplineOracle& secondCoordinate,
                                        const SplineOracle& weight,
                                        const SplineOracle& firstWeight,
                                        const SplineOracle& secondWeight) {
        const SplineOracle firstValue =
            (firstCoordinate * weight - coordinate * firstWeight) / (weight * weight);
        const SplineOracle secondValue =
            secondCoordinate / weight - coordinate * secondWeight / (weight * weight) -
            2 * firstCoordinate * firstWeight / (weight * weight) +
            2 * coordinate * firstWeight * firstWeight / (weight * weight * weight);
        return std::pair<SplineOracle, SplineOracle>{firstValue, secondValue};
    };
    const auto x = rationalDerivatives(position->x, first->x, second->x,
                                       position->w, first->w, second->w);
    const auto y = rationalDerivatives(position->y, first->y, second->y,
                                       position->w, first->w, second->w);
    const SplineOracle speedSquared = x.first * x.first + y.first * y.first;
    if (speedSquared <= 0) return std::nullopt;
    return (x.first * y.second - y.first * x.second) /
           (speedSquared * sqrt(speedSquared));
}

SplineOracle oracleStencilStep(const RS_SplineData& data,
                               const SplineOracle& parameter,
                               const SplineOracle& requested,
                               const bool left,
                               const bool right,
                               const unsigned pointsOnSide) {
    SplineOracle step = requested;
    for (double knotValue : data.knotslist) {
        const SplineOracle knot{knotValue};
        const SplineOracle gap = parameter - knot;
        if (left && gap > 0)
            step = std::min(step, gap / pointsOnSide);
        const SplineOracle rightGap = knot - parameter;
        if (right && rightGap > 0)
            step = std::min(step, rightGap / pointsOnSide);
    }
    return step;
}

SplineOracle oracleSpeedSquared(const RS_SplineData& data,
                                const SplineOracle& parameter,
                                const SplineOracle& step) {
    // High-precision finite differences avoid sharing the production jet path.
    const std::size_t lastControl = data.controlPoints.size() - 1;
    const SplineOracle domainEnd{data.knotslist[lastControl + 1]};
    const bool atKnot = std::any_of(data.knotslist.begin(), data.knotslist.end(),
                                    [&](double knot) { return parameter == SplineOracle{knot}; });
    const bool useLeft = parameter == domainEnd;
    const SplineOracle h = oracleStencilStep(data, parameter, step,
                                              atKnot ? useLeft : true,
                                              atKnot ? !useLeft : true, 2);
    if (useLeft) {
        const auto point = evaluateSplineOracle(data, parameter);
        const auto one = evaluateSplineOracle(data, parameter - h);
        const auto two = evaluateSplineOracle(data, parameter - 2 * h);
        const SplineOracle dx = (3 * point.first - 4 * one.first + two.first) / (2 * h);
        const SplineOracle dy = (3 * point.second - 4 * one.second + two.second) / (2 * h);
        return dx * dx + dy * dy;
    }
    if (atKnot) {
        const auto point = evaluateSplineOracle(data, parameter);
        const auto one = evaluateSplineOracle(data, parameter + h);
        const auto two = evaluateSplineOracle(data, parameter + 2 * h);
        const SplineOracle dx = (-3 * point.first + 4 * one.first - two.first) / (2 * h);
        const SplineOracle dy = (-3 * point.second + 4 * one.second - two.second) / (2 * h);
        return dx * dx + dy * dy;
    }
    const auto before = evaluateSplineOracle(data, parameter - h);
    const auto after = evaluateSplineOracle(data, parameter + h);
    const SplineOracle dx = (after.first - before.first) / (2 * h);
    const SplineOracle dy = (after.second - before.second) / (2 * h);
    return dx * dx + dy * dy;
}

SplineOracle oracleOffsetFactor(const RS_SplineData& data,
                                const SplineOracle& parameter,
                                const SplineOracle& step,
                                const SplineOracle& domainStart,
                                const SplineOracle& domainEnd,
                                const SplineOracle& signedDistance,
                                const bool leftLimit = false) {
    const auto point = evaluateSplineOracle(data, parameter);
    std::pair<SplineOracle, SplineOracle> first;
    std::pair<SplineOracle, SplineOracle> second;
    const bool atKnot = std::any_of(data.knotslist.begin(), data.knotslist.end(),
                                    [&](double knot) { return parameter == SplineOracle{knot}; });
    const bool useLeft = parameter == domainEnd || leftLimit;
    const bool oneSided = parameter == domainStart || parameter == domainEnd || atKnot || leftLimit;
    const SplineOracle h = oracleStencilStep(data, parameter, step,
                                              useLeft || !oneSided,
                                              !useLeft || !oneSided, 3);
    if (oneSided && !useLeft) {
        const auto one = evaluateSplineOracle(data, parameter + h);
        const auto two = evaluateSplineOracle(data, parameter + 2 * h);
        const auto three = evaluateSplineOracle(data, parameter + 3 * h);
        first = {(-3 * point.first + 4 * one.first - two.first) / (2 * h),
                 (-3 * point.second + 4 * one.second - two.second) / (2 * h)};
        second = {(2 * point.first - 5 * one.first + 4 * two.first - three.first) / (h * h),
                  (2 * point.second - 5 * one.second + 4 * two.second - three.second) / (h * h)};
    } else if (oneSided) {
        const auto one = evaluateSplineOracle(data, parameter - h);
        const auto two = evaluateSplineOracle(data, parameter - 2 * h);
        const auto three = evaluateSplineOracle(data, parameter - 3 * h);
        first = {(3 * point.first - 4 * one.first + two.first) / (2 * h),
                 (3 * point.second - 4 * one.second + two.second) / (2 * h)};
        second = {(2 * point.first - 5 * one.first + 4 * two.first - three.first) / (h * h),
                  (2 * point.second - 5 * one.second + 4 * two.second - three.second) / (h * h)};
    } else {
        const auto before = evaluateSplineOracle(data, parameter - h);
        const auto after = evaluateSplineOracle(data, parameter + h);
        first = {(after.first - before.first) / (2 * h),
                 (after.second - before.second) / (2 * h)};
        second = {(after.first - 2 * point.first + before.first) / (h * h),
                  (after.second - 2 * point.second + before.second) / (h * h)};
    }
    const SplineOracle speedSquared = first.first * first.first + first.second * first.second;
    const SplineOracle cross = first.first * second.second - first.second * second.first;
    return 1 - signedDistance * cross / (speedSquared * sqrt(speedSquared));
}

SplineOracle oracleOffsetFactorNumerator(const RS_SplineData& data,
                                         const SplineOracle& parameter,
                                         const SplineOracle& derivativeStep,
                                         const SplineOracle& domainStart,
                                         const SplineOracle& domainEnd,
                                         const SplineOracle& signedDistance) {
    const SplineOracle speedSquared = oracleSpeedSquared(data, parameter, derivativeStep);
    const SplineOracle factor = oracleOffsetFactor(
        data, parameter, derivativeStep, domainStart, domainEnd, signedDistance);
    return factor * speedSquared * sqrt(speedSquared);
}

std::pair<SplineOracle, SplineOracle> oracleOffsetPoint(
    const RS_SplineData& data, const SplineOracle& parameter,
    const SplineOracle& step, const SplineOracle& domainStart,
    const SplineOracle& domainEnd, const SplineOracle& signedDistance,
    const bool leftLimit = false) {
    const auto point = evaluateSplineOracle(data, parameter);
    std::pair<SplineOracle, SplineOracle> first;
    const bool atKnot = std::any_of(data.knotslist.begin(), data.knotslist.end(),
                                    [&](double knot) { return parameter == SplineOracle{knot}; });
    const bool useLeft = parameter == domainEnd || leftLimit;
    const bool oneSided = parameter == domainStart || parameter == domainEnd || atKnot || leftLimit;
    const SplineOracle h = oracleStencilStep(data, parameter, step,
                                              useLeft || !oneSided,
                                              !useLeft || !oneSided, 2);
    if (oneSided && !useLeft) {
        const auto one = evaluateSplineOracle(data, parameter + h);
        const auto two = evaluateSplineOracle(data, parameter + 2 * h);
        first = {(-3 * point.first + 4 * one.first - two.first) / (2 * h),
                 (-3 * point.second + 4 * one.second - two.second) / (2 * h)};
    } else if (oneSided) {
        const auto one = evaluateSplineOracle(data, parameter - h);
        const auto two = evaluateSplineOracle(data, parameter - 2 * h);
        first = {(3 * point.first - 4 * one.first + two.first) / (2 * h),
                 (3 * point.second - 4 * one.second + two.second) / (2 * h)};
    } else {
        const auto before = evaluateSplineOracle(data, parameter - h);
        const auto after = evaluateSplineOracle(data, parameter + h);
        first = {(after.first - before.first) / (2 * h),
                 (after.second - before.second) / (2 * h)};
    }
    const SplineOracle speed = sqrt(first.first * first.first + first.second * first.second);
    return {point.first - signedDistance * first.second / speed,
            point.second + signedDistance * first.first / speed};
}

double sampledSplineDistance(const RS_SplineData& data, const RS_Vector& point,
                             const std::size_t sampleCount) {
    const RS_Spline spline{nullptr, data};
    double start = 0.0, end = 0.0;
    if (!spline.getParameterDomain(start, end) || sampleCount == 0)
        return std::numeric_limits<double>::infinity();
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i <= sampleCount; ++i) {
        const double parameter = start + (end - start) *
            static_cast<double>(i) / static_cast<double>(sampleCount);
        LC_CurveJet jet;
        if (!spline.tryEvaluateJet(parameter, LC_CurveEvaluationSide::Interior, jet))
            return std::numeric_limits<double>::infinity();
        nearest = std::min(nearest, point.distanceTo(jet.point));
    }
    return nearest;
}

std::optional<double> maximumOracleOffsetDistance(
    const RS_SplineData& sourceData, const std::vector<RS_SplineData>& cacheData,
    const double signedDistance, const std::size_t cacheSampleCount = 16384) {
    if (cacheData.empty()) return std::nullopt;
    const RS_Spline source{nullptr, sourceData};
    if (!source.validate()) return std::nullopt;
    double domainStartValue = 0.0, domainEndValue = 0.0;
    if (!source.getParameterDomain(domainStartValue, domainEndValue)) return std::nullopt;
    const SplineOracle domainStart{domainStartValue};
    const SplineOracle domainEnd{domainEndValue};

    std::vector<double> breaks{domainStartValue};
    for (double knot : sourceData.knotslist) {
        if (knot > domainStartValue && knot < domainEndValue &&
            (breaks.empty() || breaks.back() != knot))
            breaks.push_back(knot);
    }
    breaks.push_back(domainEndValue);
    std::sort(breaks.begin(), breaks.end());
    breaks.erase(std::unique(breaks.begin(), breaks.end()), breaks.end());

    double maximum = 0.0;
    constexpr std::array<double, 5> fractions{.1, .3, .5, .7, .9};
    for (std::size_t span = 1; span < breaks.size(); ++span) {
        const double start = breaks[span - 1], end = breaks[span];
        if (!(start < end)) continue;
        const SplineOracle step{(end - start) * 1e-20};
        for (double fraction : fractions) {
            const double parameter = start + (end - start) * fraction;
            const auto expected = oracleOffsetPoint(
                sourceData, SplineOracle{parameter}, step, domainStart,
                domainEnd, SplineOracle{signedDistance});
            const RS_Vector oraclePoint{expected.first.convert_to<double>(),
                                        expected.second.convert_to<double>()};
            double distance = std::numeric_limits<double>::infinity();
            for (const RS_SplineData& cache : cacheData)
                distance = std::min(distance,
                    sampledSplineDistance(cache, oraclePoint, cacheSampleCount));
            if (!std::isfinite(distance)) return std::nullopt;
            maximum = std::max(maximum, distance);
        }
    }
    return maximum;
}

std::optional<double> maximumOracleOffsetDistance(
    const RS_SplineData& sourceData, const RS_SplineData& cacheData,
    const double signedDistance, const std::size_t cacheSampleCount = 16384) {
    return maximumOracleOffsetDistance(sourceData, std::vector<RS_SplineData>{cacheData},
                                       signedDistance, cacheSampleCount);
}

struct OracleSplineCusp {
    std::size_t span{0};
    SplineOracle parameter{};
    RS_Vector point;
};

std::vector<OracleSplineCusp> oracleOffsetCusps(const RS_SplineData& data,
                                                const SplineOracle& domainStart,
                                                const SplineOracle& domainEnd,
                                                const double signedDistance,
                                                const SplineOracle derivativeStepScale =
                                                    SplineOracle{"1e-20"}) {
    const std::size_t lastControl = data.controlPoints.size() - 1;
    std::vector<OracleSplineCusp> cusps;
    for (std::size_t span = data.degree; span <= lastControl; ++span) {
        const SplineOracle start{data.knotslist[span]};
        const SplineOracle end{data.knotslist[span + 1]};
        if (!(start < end)) continue;
        const SplineOracle width = end - start;
        std::vector<SplineOracle> parameters;
        parameters.reserve(1100);
        for (int sample = 0; sample <= 1024; ++sample)
            parameters.push_back(start + width * sample / 1024);
        for (int exponent = 4; exponent <= 48; ++exponent) {
            const SplineOracle fraction{std::ldexp(1.0, -exponent)};
            parameters.push_back(start + width * fraction);
            parameters.push_back(end - width * fraction);
        }
        std::sort(parameters.begin(), parameters.end());
        parameters.erase(std::unique(parameters.begin(), parameters.end()), parameters.end());
        const SplineOracle step = width * derivativeStepScale;
        SplineOracle previousParameter = parameters.front();
        SplineOracle previousFactor = oracleOffsetFactor(
            data, previousParameter, step, domainStart, domainEnd,
            SplineOracle{signedDistance}, false);
        const auto addCusp = [&](const SplineOracle& root, const bool leftLimit) {
            const auto point = oracleOffsetPoint(
                data, root, width * SplineOracle{"1e-30"},
                domainStart, domainEnd, SplineOracle{signedDistance}, leftLimit);
            const RS_Vector cusp{point.first.convert_to<double>(),
                                 point.second.convert_to<double>()};
            if (std::none_of(cusps.begin(), cusps.end(), [&](const OracleSplineCusp& existing) {
                    return existing.parameter == root &&
                           existing.point.distanceTo(cusp) < 1e-8;
                }))
                cusps.push_back({span, root, cusp});
        };
        for (std::size_t i = 1; i < parameters.size(); ++i) {
            const SplineOracle parameter = parameters[i];
            const SplineOracle factor = oracleOffsetFactor(
                data, parameter, step, domainStart, domainEnd,
                SplineOracle{signedDistance}, parameter == end);
            if (factor == 0) {
                addCusp(parameter, parameter == end);
            } else if (previousFactor != 0 &&
                       ((previousFactor < 0) != (factor < 0))) {
                SplineOracle lo = previousParameter;
                SplineOracle hi = parameter;
                SplineOracle loFactor = previousFactor;
                for (int iteration = 0; iteration < 48; ++iteration) {
                    const SplineOracle middle = (lo + hi) / 2;
                    const SplineOracle middleFactor = oracleOffsetFactor(
                        data, middle, step, domainStart, domainEnd,
                        SplineOracle{signedDistance});
                    if ((loFactor < 0) == (middleFactor < 0)) {
                        lo = middle;
                        loFactor = middleFactor;
                    } else {
                        hi = middle;
                    }
                }
                addCusp((lo + hi) / 2, false);
            }
            previousParameter = parameter;
            previousFactor = factor;
        }
    }
    return cusps;
}

req::Token token{7, 11, 13, 17};
LC_EllipseOffsetDefinition definition() {
    return {{{0, 0}, {1, 0}, 1, 0, .001, false}, 1, false, false, 1e-4};
}
RS_SplineData lineCache() {
    RS_SplineData data{1, false};
    data.controlPoints = {{-3, 0}, {3, 0}};
    data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
    return data;
}
RS_SplineData arcCache() {
    auto data = lineCache();
    data.controlPoints = {{2, 0}, {2 * std::cos(.001), 2 * std::sin(.001)}};
    return data;
}
const result::Native& native(const result::Reply& reply, std::size_t operation) {
    REQUIRE(reply.failure == result::Failure::None);
    CHECK(reply.operation == operation);
    CHECK(reply.token.requestId == token.requestId); CHECK(reply.token.generation == token.generation);
    CHECK(reply.token.sourceRevision == token.sourceRevision); CHECK(reply.token.undoEpoch == token.undoEpoch);
    REQUIRE(std::holds_alternative<result::Native>(reply.result));
    const auto& output = std::get<result::Native>(reply.result);
    if ((operation != 0 && operation != 7) || output.refusal == LC_OffsetCurveRefusal::None ||
        output.refusal == LC_OffsetCurveRefusal::ThroughNotOnCache) {
        CHECK(output.ordinaryStatus == result::OrdinaryStatus::None); CHECK(output.ordinary.empty());
        CHECK(output.ordinaryUsage.cubicPieces == 0); CHECK(output.ordinaryUsage.outputEntities == 0);
        CHECK(output.ordinaryUsage.deepEntities == 0);
    }
    return output;
}
const trim::Result& trimmed(const result::Reply& reply, std::size_t operation) {
    REQUIRE(reply.failure == result::Failure::None); CHECK(reply.operation == operation);
    REQUIRE(std::holds_alternative<trim::Result>(reply.result));
    return std::get<trim::Result>(reply.result);
}
void work(const geo::CheckWork& a, const geo::CheckWork& b) {
    CHECK(a.cacheSpans == b.cacheSpans); CHECK(a.vertices == b.vertices);
    CHECK(a.distancePairs == b.distancePairs); CHECK(a.deepest == b.deepest);
    CHECK(a.orderingComparisons == b.orderingComparisons);
}
void certified(const result::Curve& curve) {
    const auto checked = geo::checkCache(curve.cache, curve.definition, curve.worldTolerance);
    REQUIRE(checked); REQUIRE(checked.analysis);
    CHECK(curve.closed == checked.analysis->closed());
    REQUIRE_FALSE(curve.grips.empty()); CHECK(curve.grips.size() <= 256);
    for (const auto& point : curve.grips) CHECK(geo::isFinite2D(point));
    CHECK(geo::isFinite2D(curve.midpoint));
}
}

namespace {
req::Produce seriesInput(const RS_Entity& source, bool native = false) {
    req::Produce op;
    if (const auto* ellipse = dynamic_cast<const RS_Ellipse*>(&source)) op.source = ellipse->getData();
    else op.source = dynamic_cast<const RS_Spline&>(source).getData();
    if (source.getMin().valid) op.minimum = source.getMin();
    if (source.getMax().valid) op.maximum = source.getMax();
    op.context.topLevel = true; op.coordinate = {3, 2}; op.distance = .25;
    op.copies = 2; op.asOffsetCurve = native;
    return op;
}
void sameProducedWork(const result::Produced& value, const LC_OffsetSourceOutcome& expected) {
    const auto& s = value.source;
    CHECK(s.status == expected.status); CHECK(s.engineStatus == expected.engineStatus); CHECK(s.detail == expected.detail);
    CHECK(s.stoppedBy == expected.stoppedBy); CHECK(s.copiesMade == expected.copiesMade);
    CHECK(s.copiesRequested == expected.copiesRequested); CHECK(s.sourceRemoved == expected.sourceRemoved);
    CHECK(s.copiesKeptPlain == expected.copiesKeptPlain); CHECK(s.resolvedSide == expected.resolvedSide);
    CHECK(value.copyOutputCounts == expected.copyOutputCounts);
    CHECK(s.rebaseEngineRuns == expected.rebaseEngineRuns); CHECK(s.cacheEngineRuns == expected.cacheEngineRuns);
    CHECK(s.reusedCacheCopies == expected.reusedCacheCopies); CHECK(s.sampleUnits == expected.sampleUnits);
    CHECK(s.intersectionPairAllowance == expected.intersectionPairAllowance);
    CHECK(s.adoptionAttempts == expected.adoptionAttempts); work(s.adoptionCheckWork, expected.adoptionCheckWork);
    CHECK(s.usage.cubicPieces == expected.usage.cubicPieces); CHECK(s.usage.outputEntities == expected.usage.outputEntities);
    CHECK(s.usage.deepEntities == expected.usage.deepEntities);
    CHECK(s.attemptedOutputUsage.cubicPieces == expected.attemptedOutputUsage.cubicPieces);
    CHECK(s.attemptedOutputUsage.outputEntities == expected.attemptedOutputUsage.outputEntities);
    CHECK(s.attemptedOutputUsage.deepEntities == expected.attemptedOutputUsage.deepEntities);
    CHECK(s.attemptedDeepCountComplete == expected.attemptedDeepCountComplete);
    REQUIRE(value.keptPlain.size() == expected.keptPlain.size());
    for (std::size_t i = 0; i < value.keptPlain.size(); ++i) {
        CHECK(value.keptPlain[i].copy == expected.keptPlain[i].copy);
        CHECK(value.keptPlain[i].reason == expected.keptPlain[i].reason);
        CHECK(value.keptPlain[i].checkReason == expected.keptPlain[i].checkReason);
    }
    REQUIRE(value.rebases.size() == expected.rebases.size());
    for (std::size_t i = 0; i < value.rebases.size(); ++i) {
        const auto& a = value.rebases[i]; const auto& b = expected.rebases[i];
        CHECK(a.copy == b.copy); CHECK(a.proposalRefusal == b.proposalRefusal); CHECK(a.nativeRefusal == b.nativeRefusal);
        CHECK(a.engineStatus == b.engineStatus); CHECK(a.checkReason == b.checkReason); work(a.checkWork, b.checkWork);
        CHECK(a.engineRuns == b.engineRuns); CHECK(a.sampleUnits == b.sampleUnits);
        CHECK(a.intersectionPairAllowance == b.intersectionPairAllowance); CHECK(a.adopted == b.adopted);
    }
}
result::Produced seriesParity(RS_Entity& source, const req::Produce& op) {
    RS_OffsetData data; data.coord = op.coordinate; data.sideFallback = op.fallback.value_or(RS_Vector{false});
    data.distance = op.distance; data.number = op.copies; data.multipleCopies = true; data.keepOriginals = true;
    data.asOffsetCurve = op.asOffsetCurve;
    data.mode = op.mode;
    data.fillRule = op.fillRule;
    data.join = op.join;
    LC_OffsetSourceOutcome expected;
    std::vector<std::unique_ptr<RS_Entity>> roots;
    expected.status = RS_Modification::prepareOffsetSource(data, source, op.preview, op.limits,
        op.limits.maxDeepEntitiesPerRequest, op.context, roots, expected);
    const req::Request input{token, op}; const auto before = req::encode(input); REQUIRE(before);
    const auto reply = LC_OffsetWorkerKernel::run(input);
    REQUIRE(reply.failure == result::Failure::None); REQUIRE(std::holds_alternative<result::Produced>(reply.result));
    const auto& value = std::get<result::Produced>(reply.result);
    sameProducedWork(value, expected); CHECK(req::encode(input) == before);
    if (value.outputStatus == result::OrdinaryStatus::Complete) {
        REQUIRE(value.outputs.size() == roots.size());
        for (std::size_t i = 0; i < roots.size(); ++i) {
            const auto& output = value.outputs[i];
            if (const auto* curve = std::get_if<result::Curve>(&output)) {
                const auto* native = dynamic_cast<const LC_OffsetCurve*>(roots[i].get()); REQUIRE(native);
                CHECK(req::Values::encodeCache(curve->cache) == req::Values::encodeCache(native->getData()));
                CHECK(req::Values::encodeDefinition(curve->definition) == req::Values::encodeDefinition(native->definition()));
                CHECK(curve->worldTolerance == native->checkedWorldTolerance());
                CHECK(curve->closed == native->cacheFormsClosedChain());
                CHECK(curve->grips == native->cachedDefinitionGrips()); CHECK(curve->midpoint == native->getMiddlePoint());
            } else if (const auto* line = std::get_if<req::Segment>(&output)) {
                REQUIRE(dynamic_cast<const RS_Line*>(roots[i].get()));
                CHECK(line->start == roots[i]->getStartpoint()); CHECK(line->end == roots[i]->getEndpoint());
            } else if (const auto* geometry = std::get_if<LC_OffsetSourceGeometry>(&output)) {
                const auto expectedShape = LC_OffsetSourceGeometry::captureForGeneration(*roots[i]);
                REQUIRE(expectedShape);
                CHECK(req::Values::encodeProducedGeometry(*geometry) ==
                      req::Values::encodeProducedGeometry(*expectedShape));
            } else {
                const auto* spline = dynamic_cast<const RS_Spline*>(roots[i].get()); REQUIRE(spline);
                CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(roots[i].get()));
                CHECK(req::Values::encodeCache(std::get<RS_SplineData>(output)) == req::Values::encodeCache(spline->getData()));
            }
        }
    } else CHECK(value.outputs.empty());
    const auto encoded = result::encode(reply, input); REQUIRE(encoded);
    const auto decoded = result::decode(*encoded, input); REQUIRE(decoded);
    CHECK(result::encode(*decoded, input) == encoded);
    return value;
}
}

namespace {
result::Produced cachedSeries(const req::CachedProduce& op) {
    const req::Request input{token, op};
    const auto request = req::encode(input); REQUIRE(request);
    const auto reply = LC_OffsetWorkerKernel::run(input);
    INFO("cached Produce failure=" << int(reply.failure));
    REQUIRE(reply.failure == result::Failure::None);
    REQUIRE(std::holds_alternative<result::Produced>(reply.result));
    const auto wire = result::encode(reply, input); REQUIRE(wire);
    const auto decoded = result::decode(*wire, input); REQUIRE(decoded);
    CHECK(result::encode(*decoded, input) == wire);
    CHECK(req::encode(input) == request);
    return std::get<result::Produced>(decoded->result);
}
}

#endif
