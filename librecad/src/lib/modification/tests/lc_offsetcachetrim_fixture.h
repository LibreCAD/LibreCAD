/*******************************************************************************
 * This file is part of LibreCAD, distributed under GPL version 2 or later.
 * Copyright (C) 2026 LibreCAD.org
 ******************************************************************************/
#ifndef LC_OFFSETCACHETRIM_FIXTURE_H
#define LC_OFFSETCACHETRIM_FIXTURE_H

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "lc_offsetcachetrim.h"
#include "lc_curveoffset.h"
#include "lc_offsetcurve.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_entitycontainer.h"
#include "rs_line.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <vector>
#include <boost/multiprecision/cpp_int.hpp>

namespace {
namespace Trim = LC_OffsetCacheTrim;
constexpr const char* tags = "[lc-offsetcurve][trim-kernel]";
constexpr double pi = 3.14159265358979323846;

RS_SplineData cache(std::vector<RS_Vector> points, std::size_t degree = 1,
                    std::vector<double> breaks = {}) {
    RS_SplineData data{int(degree), false};
    data.controlPoints = std::move(points);
    data.weights.assign(data.controlPoints.size(), 1);
    const auto spans = (data.controlPoints.size() - 1) / degree;
    if (breaks.empty()) { for (std::size_t k = 0; k <= spans; ++k) { breaks.push_back(double(k)); } }
    REQUIRE(breaks.size() == spans + 1);
    for (std::size_t k = 0; k <= spans; ++k) {
        for (std::size_t n = 0; n < (k == 0 || k == spans ? degree + 1 : degree); ++n) {
            data.knotslist.push_back(breaks[k]);
        }
    }
    data.m_closedFlag = data.controlPoints.front().x == data.controlPoints.back().x &&
                        data.controlPoints.front().y == data.controlPoints.back().y;
    return data;
}

void reversed(RS_SplineData& data) { std::reverse(data.controlPoints.begin(), data.controlPoints.end()); }
bool label(const Trim::Endpoint& e, Trim::EndLabel bit) { return (e.labels & unsigned(bit)) != 0; }
void near(const RS_Vector& actual, const RS_Vector& expected, double error = 2e-10) {
    CHECK(std::abs(actual.x - expected.x) <= error);
    CHECK(std::abs(actual.y - expected.y) <= error);
    CHECK(actual.z == 0);
}
void refused(const Trim::Result& result) {
    CHECK(result.refusal != Trim::Refusal::None);
    CHECK(result.conicFragments.empty());
    CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
}
void equalData(const RS_SplineData& actual, const RS_SplineData& expected) {
    REQUIRE(actual.controlPoints.size() == expected.controlPoints.size());
    for (std::size_t k = 0; k < actual.controlPoints.size(); ++k) {
        CHECK(actual.controlPoints[k].x == expected.controlPoints[k].x);
        CHECK(actual.controlPoints[k].y == expected.controlPoints[k].y);
        CHECK(actual.controlPoints[k].z == expected.controlPoints[k].z);
        CHECK(actual.controlPoints[k].valid == expected.controlPoints[k].valid);
    }
    CHECK(actual.knotslist == expected.knotslist); CHECK(actual.weights == expected.weights);
    CHECK(actual.degree == expected.degree); CHECK(actual.type == expected.type);
    CHECK(actual.savedOpenType == expected.savedOpenType); CHECK(actual.savedOpenKnots == expected.savedOpenKnots);
    CHECK(actual.fitPoints.size() == expected.fitPoints.size());
    CHECK(actual.m_closedFlag == expected.m_closedFlag); CHECK(actual.m_periodicFlag == expected.m_periodicFlag);
}

// Independent long-double evaluation, with no kernel bounds/restriction calls.
RS_Vector evaluate(const RS_SplineData& data, std::size_t span, long double t) {
    std::array<std::array<long double, 2>, 4> net{};
    for (std::size_t i = 0; i <= data.degree; ++i) {
        const auto& p = data.controlPoints[span * data.degree + i]; net[i] = {p.x, p.y};
    }
    for (std::size_t level = 1; level <= data.degree; ++level) {
        for (std::size_t i = 0; i <= data.degree - level; ++i) {
            for (std::size_t axis = 0; axis < 2; ++axis) { net[i][axis] = (1 - t) * net[i][axis] + t * net[i + 1][axis]; }
        }
    }
    return {double(net[0][0]), double(net[0][1])};
}

void geometry(const RS_SplineData& source, const Trim::Result& result,
              const double pointTolerance = 2e-10) {
    REQUIRE(result.refusal == Trim::Refusal::None);
    CHECK(result.fragmentCount == result.fragments.size());
    for (const auto& f : result.fragments) {
        CHECK(f.data.type == RS_SplineData::SplineType::ClampedOpen);
        CHECK_FALSE(f.data.m_closedFlag); CHECK_FALSE(f.data.m_periodicFlag);
        CHECK(f.data.fitPoints.empty()); CHECK(f.data.savedOpenKnots.empty());
        REQUIRE(f.data.controlPoints.size() == f.data.degree * f.sourceSections.size() + 1);
        for (const double weight : f.data.weights) { CHECK(weight == 1); }
        for (std::size_t k = 0; k < f.sourceSections.size(); ++k) {
            const auto& section = f.sourceSections[k];
            REQUIRE(section.from < section.to);
            for (int n = 0; n <= 16; ++n) {
                const long double t = n / 16.L;
                near(evaluate(f.data, k, t), evaluate(source, section.rawSpan,
                    section.from + t * (static_cast<long double>(section.to) - section.from)),
                    pointTolerance);
            }
        }
    }
}

int coverage(const Trim::Result& result, double originalParameter) {
    int count = 0;
    for (const auto& f : result.fragments) for (const auto& section : f.sourceSections) {
        const double from = double(section.rawSpan) + section.from, to = double(section.rawSpan) + section.to;
        if (from < originalParameter && originalParameter < to) { ++count; }
    }
    return count;
}

}

#endif
