/*******************************************************************************
 * This file is part of LibreCAD, distributed under GPL version 2 or later.
 * Copyright (C) 2026 LibreCAD.org
 ******************************************************************************/
#include "lc_offsetcachetrim_fixture.h"

namespace {
RS_SplineData denseCircleCache(std::size_t segmentCount, double radius) {
    std::vector<RS_Vector> points;
    points.reserve(segmentCount + 1);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double angle = 2 * pi * static_cast<double>(i) / segmentCount;
        points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
    }
    points.push_back(points.front());
    return cache(std::move(points));
}

void linearComplement(const RS_SplineData& data, const Trim::Result& result, double left, double right) {
    geometry(data, result);
    // The independent cutter equation fixes the removed interval, NOT returned provenance.
    for (int k = 0; k < 401; ++k) {
        const double t = (k + .375) / 401;
        CHECK(coverage(result, t) == int(t < left || t > right));
    }
}

TEST_CASE("Monotone Bezier line certificates isolate only finite transverse crossings", tags) {
    SECTION("non-dyadic unique crossing") {
        const auto certificate = Trim::certifyMonotoneLineRoot(
            {{0, 0}, {1. / 3, 0}, {2. / 3, 0}, {1, 0}}, {.3, -1}, {.3, 1});
        REQUIRE(certificate);
        CHECK(certificate->bezierParameter.contains(.3));
        CHECK(certificate->lineParameter.contains(.5));
        CHECK(certificate->bezierParameter.width() < 1e-15);
        CHECK_FALSE(Trim::strictlySeparatedBezierFromLine(
            {{0, 0}, {1. / 3, 0}, {2. / 3, 0}, {1, 0}}, {.3, -1}, {.3, 1}));
    }
    SECTION("root exactly at a subdivision boundary") {
        const auto certificate = Trim::certifyMonotoneLineRoot(
            {{0, 0}, {1, 0}}, {.5, -1}, {.5, 1});
        REQUIRE(certificate);
        CHECK(certificate->bezierParameter.contains(.5));
        CHECK(certificate->lineParameter.contains(.5));
    }
    SECTION("near-endpoint root remains separated from its exact endpoint") {
        const double nearZero = std::ldexp(1., -50);
        const auto certificate = Trim::certifyMonotoneLineRoot(
            {{0, 0}, {1, 0}}, {nearZero, -1}, {nearZero, 1});
        REQUIRE(certificate);
        CHECK(certificate->bezierParameter.lo() > 0);
        CHECK(certificate->bezierParameter.contains(nearZero));
    }
    SECTION("interior root enclosure may touch the span endpoint") {
        const double nearZero = std::ldexp(1., -100);
        const auto certificate = Trim::certifyMonotoneLineRoot(
            {{0, 0}, {1, 0}}, {nearZero, -1}, {nearZero, 1});
        REQUIRE(certificate);
        CHECK(certificate->bezierParameter.lo() == 0);
        CHECK(certificate->bezierParameter.hi() > 0);
        CHECK(certificate->bezierParameter.contains(nearZero));
    }
    SECTION("tangent is not strictly monotone") {
        CHECK_FALSE(Trim::certifyMonotoneLineRoot(
            {{0, .25}, {.5, -.25}, {1, .25}}, {-1, 0}, {2, 0}));
    }
    SECTION("infinite-line crossing outside finite segment") {
        CHECK_FALSE(Trim::certifyMonotoneLineRoot(
            {{0, 2}, {1, 2}}, {.5, -1}, {.5, 1}));
    }
    SECTION("strict near miss has no crossing certificate") {
        const std::vector<RS_Vector> controls{{-1, 2}, {1, 2}};
        CHECK_FALSE(Trim::certifyMonotoneLineRoot(controls, {-1, 0}, {1, 0}));
        CHECK(Trim::strictlySeparatedBezierFromLine(controls, {-1, 0}, {1, 0}));
    }
}

RS_SplineData twoCuts(std::size_t degree = 1, double first = 3, double last = 7) {
    if (degree == 1) { return cache({{first, -2}, {first, 2}, {last, 2}, {last, -2}}); }
    return cache({{first, -2}, {first, -2. / 3}, {first, 2. / 3}, {first, 2},
                  {first + (last - first) / 3, 2}, {last - (last - first) / 3, 2}, {last, 2},
                  {last, 2. / 3}, {last, -2. / 3}, {last, -2}}, 3);
}

std::unique_ptr<LC_OffsetCurve> nativeRing(bool reverse) {
    std::vector<RS_Vector> controls;
    std::array<RS_Vector, 4> net{{{2, 0}, {2, 9. / 8}, {9. / 8, 2}, {0, 2}}};
    for (unsigned q = 0; q < 4; ++q) {
        for (unsigned i = q ? 1 : 0; i < 4; ++i) { controls.push_back(net[i]); }
        for (auto& p : net) { p = {-p.y, p.x}; }
    }
    auto data = cache(std::move(controls), 3);
    if (reverse) { reversed(data); }
    LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1}; definition.distance = 1;
    definition.relTolerance = .01; definition.cacheReversed = reverse;
    RS_Spline ordinary{nullptr, data};
    LC_OffsetCheckResult check;
    auto result = LC_OffsetCurve::adopt(ordinary, definition, .02, &check);
    REQUIRE(check); REQUIRE(result); REQUIRE(result->cacheFormsClosedChain());
    return result;
}
}

TEST_CASE("Cache trim removes an open end in either stored direction", tags) {
    for (bool reverse : {false, true}) {
        auto data = cache({{0, 0}, {10, 0}}); if (reverse) { reversed(data); }
        const auto before = data;
        RS_Line cutter{nullptr, {4, -2}, {4, 2}};
        const auto result = Trim::prepare(data, cutter, {{1, .25}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        linearComplement(data, result, reverse ? .6 : 0, reverse ? 1 : .4);
        const auto& f = result.fragments.front();
        near(f.data.controlPoints.front(), reverse ? RS_Vector{10, 0} : RS_Vector{4, 0});
        near(f.data.controlPoints.back(), reverse ? RS_Vector{4, 0} : RS_Vector{10, 0});
        CHECK(label(reverse ? f.start : f.end, reverse ? Trim::EndLabel::SourceStart : Trim::EndLabel::SourceEnd));
        CHECK(label(reverse ? f.end : f.start, Trim::EndLabel::CutterRoot));
        equalData(data, before);
    }
}

TEST_CASE("Cache trim retains both complements of a middle interval", tags) {
    for (bool reverse : {false, true}) for (bool cutterReverse : {false, true}) {
        auto data = cache({{0, 0}, {10, 0}}); if (reverse) { reversed(data); }
        auto limit = twoCuts(); if (cutterReverse) { reversed(limit); }
        RS_Spline cutter{nullptr, limit}; const auto before = cutter.getData();
        const auto result = Trim::prepare(data, cutter, {{5, .5}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
        CHECK(result.rootCount == 2); linearComplement(data, result, .3, .7);
        CHECK(label(result.fragments[0].start, Trim::EndLabel::SourceStart));
        CHECK(label(result.fragments[0].end, Trim::EndLabel::CutterRoot));
        CHECK(label(result.fragments[1].start, Trim::EndLabel::CutterRoot));
        CHECK(label(result.fragments[1].end, Trim::EndLabel::SourceEnd));
        equalData(cutter.getData(), before);
    }
}

TEST_CASE("Cache trim restricts an actual cubic without fitting", tags) {
    for (bool reverse : {false, true}) {
        auto data = cache({{0, 0}, {2, 1}, {4, 1}, {6, 0}}, 3); if (reverse) { reversed(data); }
        RS_Line cutter{nullptr, {3, -2}, {3, 2}};
        const auto result = Trim::prepare(data, cutter, {{1.5, .5625}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        linearComplement(data, result, reverse ? .5 : 0, reverse ? 1 : .5);
        const auto& f = result.fragments.front();
        near(reverse ? f.data.controlPoints.back() : f.data.controlPoints.front(), {3, .75});
    }
}

TEST_CASE("Cache trim keeps a certified construction knot and exact uncut controls", tags) {
    const auto data = cache({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 1}, {5, 1}, {6, 0}}, 3);
    RS_Line cutter{nullptr, {3, -2}, {3, 2}};
    const auto result = Trim::prepare(data, cutter, {{1, 0}});
    REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
    CHECK(result.rootCount == 1); geometry(data, result);
    const auto& f = result.fragments.front(); REQUIRE(f.data.controlPoints.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) { near(f.data.controlPoints[i], data.controlPoints[i + 3], 0); }
    CHECK(f.sourceSections.front().rawSpan == 1); CHECK(f.sourceSections.front().from == 0);
}

TEST_CASE("Cache trim ignores the magnitude of the original affine knot domain", tags) {
    for (const auto domain : {std::array<double, 2>{0, 1e-200}, std::array<double, 2>{-1e200, 1e200}}) {
        const auto data = cache({{0, 0}, {2, 1}, {4, 1}, {6, 0}}, 3, {domain[0], domain[1]});
        RS_Line cutter{nullptr, {3, -2}, {3, 2}};
        const auto result = Trim::prepare(data, cutter, {{1.5, .5625}});
        REQUIRE(result.refusal == Trim::Refusal::None); geometry(data, result);
        const auto& f = result.fragments.front(); CHECK(f.data.knotslist.front() == 0); CHECK(f.data.knotslist.back() == 1);
        CHECK(f.sourceSections.front().originalDomain.lo() == domain[0]);
        CHECK(f.sourceSections.front().originalDomain.hi() == domain[1]);
    }
}

TEST_CASE("Closed cache trim retains exactly one open complement through either seam direction", tags) {
    for (bool reverse : {false, true}) for (double side : {-1., 1.}) {
        auto data = cache({{-2, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}});
        if (reverse) { reversed(data); }
        RS_Line cutter{nullptr, {0, -3}, {0, 3}};
        const auto result = Trim::prepare(data, cutter, {{2 * side, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        CHECK(result.rootCount == 2); geometry(data, result);
        const auto& f = result.fragments.front(); CHECK(f.sourceSections.size() == 3);
        CHECK(f.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(f.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        for (int n = 0; n < 400; ++n) {
            const double t = (n + .375) / 100.;
            const auto p = evaluate(data, std::size_t(t), t - std::floor(t));
            CHECK(coverage(result, t) == int(p.x * side < 0));
        }
    }
}

TEST_CASE("Closed cache trim keeps many distinct circle roots without merging corners", tags) {
    const auto data = cache({{-2, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}});
    RS_Circle cutter{nullptr, {{0, 0}, 2.25}};
    const auto result = Trim::prepare(data, cutter, {{2, 0}});
    REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
    CHECK(result.rootCount == 8); geometry(data, result);
    const double h = std::sqrt(2.25 * 2.25 - 4);
    for (int n = 0; n < 400; ++n) {
        const double t = (n + .375) / 100.; const auto p = evaluate(data, std::size_t(t), t - std::floor(t));
        CHECK(coverage(result, t) == int(!(p.x == 2 && std::abs(p.y) < h)));
    }
}

TEST_CASE("Dense closed cache trims against a transverse circle boundary", tags) {
    const std::size_t segmentCount = GENERATE(64u, 128u, 256u, 512u, 1024u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Circle cutter{nullptr, {{10.0, 0.0}, 10.0}};

    const auto result = Trim::prepare(data, cutter, {{10.5, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, 10.5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense closed cache trims against a rotated eccentric ellipse", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    const double rotation = pi / 12;
    RS_Ellipse cutter{nullptr, {{10.0, 0.0},
        {10.0 * std::cos(rotation), 10.0 * std::sin(rotation)}, .8, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount >= 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense closed cache trims against a narrow rotated ellipse", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    const double ratio = GENERATE(0.05, 0.1, 0.2);
    CAPTURE(segmentCount, ratio);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    const double rotation = pi / 12;
    RS_Ellipse cutter{nullptr, {{10.0, 0.0},
        {10.0 * std::cos(rotation), 10.0 * std::sin(rotation)}, ratio, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount >= 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense closed cache trims against a bounded eccentric ellipse arc", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    const double rotation = pi / 12;
    for (const bool reversed : {false, true}) {
        CAPTURE(reversed);
        RS_Ellipse cutter{nullptr, {{10.0, 0.0},
            {10.0 * std::cos(rotation), 10.0 * std::sin(rotation)}, .8,
            reversed ? 4.3 : 1.5, reversed ? 1.5 : 4.3, reversed}};

        const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
        CAPTURE(result.rootCount, static_cast<int>(result.refusal),
                result.work.intersections.totalBoxPairs,
                result.work.intersections.generatedLeaves);
        REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.rootCount == 2);
        REQUIRE(result.fragments.size() == 1);
        geometry(data, result);
        equalData(data, before);
        CHECK(coverage(result, .5) == 0);
        CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
    }
}

TEST_CASE("Dense conic Trim preserves a rotated cache at a large origin", tags) {
    constexpr std::size_t segmentCount = 1024;
    const RS_Vector origin{1.0e9, -2.0e9};
    const double worldRotation = pi / 7;
    const auto transform = [&](const double x, const double y) {
        return RS_Vector{origin.x + x * std::cos(worldRotation) - y * std::sin(worldRotation),
                         origin.y + x * std::sin(worldRotation) + y * std::cos(worldRotation)};
    };
    std::vector<RS_Vector> points;
    points.reserve(segmentCount + 1);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double angle = 2 * pi * static_cast<double>(i) / segmentCount;
        points.push_back(transform(10.0 * std::cos(angle), 10.0 * std::sin(angle)));
    }
    points.push_back(points.front());
    const auto data = cache(std::move(points));
    const auto before = data;
    const double ellipseRotation = pi / 12;
    const RS_Vector major = transform(10.0 * std::cos(ellipseRotation),
                                      10.0 * std::sin(ellipseRotation)) - origin;
    RS_Ellipse cutter{nullptr, {transform(10.0, 0.0), major, .8, 1.5, 4.3, false}};

    const auto result = Trim::prepare(data, cutter, {transform(10.0, 0.0)});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result, 2e-6);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense cache tangency at a source vertex refuses without output", tags) {
    const std::size_t segmentCount = GENERATE(64u, 128u, 256u, 512u, 1024u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Circle cutter{nullptr, {{20.0, 0.0}, 10.0}};

    const auto result = Trim::prepare(data, cutter, {{-5.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    refused(result);
    equalData(data, before);
}

TEST_CASE("Dense cache retains a proved near-tangent conic crossing", tags) {
    const std::size_t segmentCount = GENERATE(64u, 128u, 256u, 512u, 1024u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Circle cutter{nullptr, {{19.9, 0.0}, 10.0}};

    const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense cache refuses ellipse tangency at a source vertex atomically", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    const double ratio = GENERATE(0.05, 0.1, 0.2);
    CAPTURE(segmentCount, ratio);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Ellipse cutter{nullptr, {{20.0, 0.0}, {10.0, 0.0}, ratio, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter, {{-5.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    refused(result);
    equalData(data, before);
}

TEST_CASE("Dense cache retains two proved near-tangent ellipse crossings", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    const double ratio = GENERATE(0.05, 0.1, 0.2);
    const double inset = GENERATE(0.01, 0.1);
    CAPTURE(segmentCount, ratio, inset);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Ellipse cutter{nullptr, {{20.0 - inset, 0.0}, {10.0, 0.0}, ratio, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .02) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense rotated and translated ellipse tangencies remain fail-closed", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    const double ratio = GENERATE(0.05, 0.1, 0.2);
    const double inset = GENERATE(0.0, 0.01, 0.1);
    CAPTURE(segmentCount, ratio, inset);
    constexpr double radius = 10.0;
    const double frameRotation = pi / 7;
    const double cosine = std::cos(frameRotation);
    const double sine = std::sin(frameRotation);
    const RS_Vector origin{123.25, -45.5};
    const auto transform = [&](const double x, const double y) {
        return RS_Vector{origin.x + x * cosine - y * sine,
                         origin.y + x * sine + y * cosine};
    };
    std::vector<RS_Vector> points;
    points.reserve(segmentCount + 1);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double angle = 2 * pi * static_cast<double>(i) / segmentCount;
        points.push_back(transform(radius * std::cos(angle), radius * std::sin(angle)));
    }
    points.push_back(points.front());
    const auto data = cache(std::move(points));
    const auto before = data;
    const RS_Vector major{radius * cosine, radius * sine};
    RS_Ellipse cutter{nullptr, {transform(20.0 - inset, 0.0), major, ratio, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter,
        {transform(inset == 0.0 ? -5.0 : 10.0, 0.0)});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    if (inset == 0.0) {
        refused(result);
        equalData(data, before);
        return;
    }
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .02) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense ellipse secants remain provable beyond the source chord sagitta", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    const double ratio = GENERATE(0.05, 0.1, 0.2);
    const double sagittaScale = GENERATE(2.0, 4.0);
    CAPTURE(segmentCount, ratio, sagittaScale);
    constexpr double radius = 10.0;
    const double vertexSagitta = radius * (1.0 - std::cos(pi / segmentCount));
    const double inset = sagittaScale * vertexSagitta;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    RS_Ellipse cutter{nullptr, {{20.0 - inset, 0.0}, {radius, 0.0}, ratio, 0.0, 0.0, false}};

    const auto result = Trim::prepare(data, cutter, {{radius, 0.0}});
    CAPTURE(inset, result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    struct ExpectedRoot {
        std::size_t span;
        double parameter;
        RS_Vector point;
    };
    std::vector<ExpectedRoot> expectedRoots;
    const long double majorSquared = static_cast<long double>(radius) * radius;
    const long double minor = static_cast<long double>(radius) * ratio;
    const long double minorSquared = minor * minor;
    const long double cutterCenter = 2 * static_cast<long double>(radius) - inset;
    for (std::size_t span = 0; span < segmentCount; ++span) {
        const auto& start = data.controlPoints[span];
        const auto& end = data.controlPoints[span + 1];
        const long double dx = static_cast<long double>(end.x) - start.x;
        const long double dy = static_cast<long double>(end.y) - start.y;
        const long double x = static_cast<long double>(start.x) - cutterCenter;
        const long double y = start.y;
        const long double a = dx * dx / majorSquared + dy * dy / minorSquared;
        const long double b = 2 * (x * dx / majorSquared + y * dy / minorSquared);
        const long double c = x * x / majorSquared + y * y / minorSquared - 1;
        const long double discriminant = b * b - 4 * a * c;
        if (discriminant <= 0) { continue; }
        const long double squareRoot = std::sqrt(discriminant);
        for (const long double t : {(-b - squareRoot) / (2 * a),
                                    (-b + squareRoot) / (2 * a)}) {
            if (0 <= t && t <= 1) {
                expectedRoots.push_back({span, static_cast<double>(t),
                    {static_cast<double>(start.x + t * dx),
                     static_cast<double>(start.y + t * dy)}});
            }
        }
    }
    REQUIRE(expectedRoots.size() == 2);
    for (const auto& expected : expectedRoots) {
        const auto found = std::find_if(result.roots.begin(), result.roots.end(),
            [&](const auto& actual) {
                return actual.target.rawSpan == expected.span &&
                       actual.target.localParameter.contains(expected.parameter);
            });
        REQUIRE(found != result.roots.end());
        CHECK(found->worldX.contains(expected.point.x));
        CHECK(found->worldY.contains(expected.point.y));
    }
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .01) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense nonconvex cache trims one picked conic interval among many roots", tags) {
    const std::size_t segmentCount = GENERATE(256u, 1024u, 2048u);
    CAPTURE(segmentCount);
    std::vector<RS_Vector> points;
    points.reserve(segmentCount + 1);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double angle = 2 * pi * static_cast<double>(i) / segmentCount;
        const double radius = 8.0 + 2.0 * std::cos(5 * angle + .2);
        points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
    }
    points.push_back(points.front());
    const auto data = cache(std::move(points));
    const auto before = data;
    RS_Circle cutter{nullptr, {{0.0, 0.0}, 8.0}};
    struct ExpectedRoot { long double parameter, x, y; };
    std::vector<ExpectedRoot> expectedRoots;
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const auto& start = data.controlPoints[i];
        const auto& end = data.controlPoints[i + 1];
        const long double dx = static_cast<long double>(end.x) - start.x;
        const long double dy = static_cast<long double>(end.y) - start.y;
        const long double a = dx * dx + dy * dy;
        const long double b = 2 * (static_cast<long double>(start.x) * dx +
                                   static_cast<long double>(start.y) * dy);
        const long double c = static_cast<long double>(start.x) * start.x +
                              static_cast<long double>(start.y) * start.y - 64;
        const long double discriminant = b * b - 4 * a * c;
        if (!(discriminant > 0)) continue;
        for (const long double local : {(-b - std::sqrt(discriminant)) / (2 * a),
                                        (-b + std::sqrt(discriminant)) / (2 * a)}) {
            if (local > 0 && local < 1) {
                expectedRoots.push_back({static_cast<long double>(i) + local,
                    static_cast<long double>(start.x) + local * dx,
                    static_cast<long double>(start.y) + local * dy});
            }
        }
    }
    std::sort(expectedRoots.begin(), expectedRoots.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.parameter < rhs.parameter; });
    REQUIRE(expectedRoots.size() == 10);

    const auto result = Trim::prepare(data, cutter, {data.controlPoints.front()});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 10);
    REQUIRE(result.roots.size() == expectedRoots.size());
    REQUIRE(result.fragments.size() == 1);
    for (std::size_t i = 0; i < expectedRoots.size(); ++i) {
        const double parameter = static_cast<double>(expectedRoots[i].parameter);
        const double x = static_cast<double>(expectedRoots[i].x);
        const double y = static_cast<double>(expectedRoots[i].y);
        const auto& root = result.roots[i];
        CHECK(root.isolation.parameterA.lo() <= std::nextafter(parameter, INFINITY));
        CHECK(root.isolation.parameterA.hi() >= std::nextafter(parameter, -INFINITY));
        CHECK(root.worldX.contains(x));
        CHECK(root.worldY.contains(y));
    }
    geometry(data, result);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 10) + .5) == 1);
}

TEST_CASE("Dense eccentric-ellipse arc Trim scales across normalized coordinates", tags) {
    const double scale = GENERATE(1e-6, 1.0, 1e6);
    CAPTURE(scale);
    constexpr std::size_t segmentCount = 512;
    const auto data = denseCircleCache(segmentCount, 10.0 * scale);
    const auto before = data;
    const double rotation = pi / 12;
    RS_Ellipse cutter{nullptr, {{10.0 * scale, 0.0},
        {10.0 * scale * std::cos(rotation), 10.0 * scale * std::sin(rotation)},
        .8, 1.5, 4.3, false}};

    const auto result = Trim::prepare(data, cutter, {{10.0 * scale, 0.0}});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result, 2e-10 * scale);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense conic Trim is covariant across translated feature scales", tags) {
    const double scale = GENERATE(1e-6, 1.0, 1e6);
    CAPTURE(scale);
    constexpr std::size_t segmentCount = 512;
    const double frameRotation = .37;
    const double cosine = std::cos(frameRotation), sine = std::sin(frameRotation);
    const RS_Vector origin{1e6 * scale, -2e6 * scale};
    const auto transform = [&](RS_Vector point) {
        return RS_Vector{origin.x + cosine * point.x - sine * point.y,
                         origin.y + sine * point.x + cosine * point.y};
    };
    std::vector<RS_Vector> points;
    points.reserve(segmentCount + 1);
    for (std::size_t i = 0; i < segmentCount; ++i) {
        const double angle = 2 * pi * static_cast<double>(i) / segmentCount;
        points.push_back(transform({10.0 * scale * std::cos(angle),
                                    10.0 * scale * std::sin(angle)}));
    }
    points.push_back(points.front());
    const auto data = cache(std::move(points));
    const auto before = data;
    const double ellipseRotation = pi / 12;
    const RS_Vector localMajor{10.0 * scale * std::cos(ellipseRotation),
                               10.0 * scale * std::sin(ellipseRotation)};
    const RS_Vector major{cosine * localMajor.x - sine * localMajor.y,
                          sine * localMajor.x + cosine * localMajor.y};
    RS_Ellipse cutter{nullptr, {transform({10.0 * scale, 0.0}), major,
                                .8, 1.5, 4.3, false}};

    const auto result = Trim::prepare(data, cutter, {transform({10.0 * scale, 0.0})});
    CAPTURE(result.rootCount, static_cast<int>(result.refusal),
            result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result, 5e-10 * scale);
    equalData(data, before);
    CHECK(coverage(result, .5) == 0);
    CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
}

TEST_CASE("Dense cache trims against an eccentric ellipse arc crossing its angular seam", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    CAPTURE(segmentCount);
    constexpr double radius = 10.0;
    const auto data = denseCircleCache(segmentCount, radius);
    const auto before = data;
    const double rotation = pi / 12;
    const double wrappedEnd = 8.2 - 2 * pi;
    for (const bool reversed : {false, true}) {
        CAPTURE(reversed);
        RS_Ellipse cutter{nullptr, {{10.0, 0.0},
            {10.0 * std::cos(rotation), 10.0 * std::sin(rotation)}, .8,
            reversed ? wrappedEnd : 3.8, reversed ? 3.8 : wrappedEnd, reversed}};

        const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
        CAPTURE(result.rootCount, static_cast<int>(result.refusal),
                result.work.intersections.totalBoxPairs,
                result.work.intersections.generatedLeaves);
        REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.rootCount == 2);
        REQUIRE(result.fragments.size() == 1);
        geometry(data, result);
        equalData(data, before);
        CHECK(coverage(result, .5) == 0);
        CHECK(coverage(result, static_cast<double>(segmentCount / 2) + .5) == 1);
    }
}

TEST_CASE("Dense cache trim refuses near-full ellipse arc cutters atomically", tags) {
    const std::size_t segmentCount = GENERATE(128u, 512u, 2048u);
    CAPTURE(segmentCount);
    const auto data = denseCircleCache(segmentCount, 10.0);
    const auto before = data;
    RS_EllipseData cutterData;
    cutterData.center = {10.0, 0.0};
    cutterData.majorP = {10.0, 0.0};
    cutterData.ratio = .8;
    cutterData.angle2 = std::nextafter(2 * pi, 0.0);
    for (const bool reversed : {false, true}) {
        CAPTURE(reversed);
        cutterData.reversed = reversed;
        RS_Ellipse cutter{nullptr, cutterData};
        const auto result = Trim::prepare(data, cutter, {{10.0, 0.0}});
        CAPTURE(result.rootCount, static_cast<int>(result.refusal),
                result.fragments.size(), result.fragmentCount,
                result.work.intersections.totalBoxPairs,
                result.work.intersections.generatedLeaves);
        refused(result);
        CHECK(result.refusal == Trim::Refusal::UnsupportedCutter);
        equalData(data, before);
    }
}

TEST_CASE("Closed cache trim canonicalizes a proved root at the old storage seam", tags) {
    for (bool reverse : {false, true}) {
        auto data = cache({{0, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}, {0, -2}});
        if (reverse) { reversed(data); }
        RS_Line cutter{nullptr, {0, -3}, {0, 3}};
        const auto result = Trim::prepare(data, cutter, {{2, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        CHECK(result.rootCount == 2); geometry(data, result);
        const auto& f = result.fragments.front();
        CHECK(f.start.rootId != f.end.rootId); CHECK(f.sourceSections.size() == 3);
        near(reverse ? f.data.controlPoints.front() : f.data.controlPoints.back(), {0, -2});
    }
}

TEST_CASE("Closed seam identity accepts the same proved nondyadic line occurrence in both directions", tags) {
    for (bool reverse : {false, true}) for (bool cutterReverse : {false, true}) for (double extent : {3., 7.}) {
        CAPTURE(reverse, cutterReverse, extent);
        auto data = cache({{0, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}, {0, -2}});
        if (reverse) reversed(data);
        const auto before = data;
        RS_Line cutter{nullptr, {0, cutterReverse ? extent : -extent}, {0, cutterReverse ? -extent : extent}};
        const auto result = Trim::prepare(data, cutter, {{2, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        CHECK(result.rootCount == 2); geometry(data, result); equalData(data, before);
        const auto& f = result.fragments.front(); REQUIRE(f.sourceSections.size() == 3);
        CHECK(f.start.rootId != f.end.rootId);
        CHECK(f.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(f.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        near(reverse ? f.data.controlPoints.front() : f.data.controlPoints.back(), {0, -2}, 0);
        for (int n = 0; n < 500; ++n) {
            const double t = (n + .375) / 100.;
            const auto p = evaluate(data, std::size_t(t), t - std::floor(t));
            CHECK(coverage(result, t) == int(p.x < 0));
        }
    }
}

TEST_CASE("Cache trim accepts one crossing shared-span knot contact", tags) {
    const auto data = cache({{0, -1}, {1, 0}, {2, 1}});
    RS_Line cutter{nullptr, {-1, 0}, {3, 0}};
    for (const RS_Vector pick : {RS_Vector{.5, -.5}, RS_Vector{1.5, .5}}) {
        const auto result = Trim::prepare(data, cutter, {pick});
        INFO("refusal=" << int(result.refusal) << ", roots=" << result.rootCount);
        REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.rootCount == 1);
        REQUIRE(result.fragments.size() == 1);
        geometry(data, result);
        const auto& fragment = result.fragments.front();
        CHECK(fragment.sourceSections.size() == 1);
        CHECK(label(fragment.start, Trim::EndLabel::CutterRoot) !=
              label(fragment.end, Trim::EndLabel::CutterRoot));
        near(label(fragment.start, Trim::EndLabel::CutterRoot)
            ? fragment.data.controlPoints.front() : fragment.data.controlPoints.back(), {1, 0}, 0);
    }

    RS_Spline splineCutter{nullptr, data};
    const auto lineTarget = cache({{-1, 0}, {3, 0}});
    const auto reverse = Trim::prepare(lineTarget, splineCutter, {{2, 0}});
    INFO("reverse refusal=" << int(reverse.refusal) << ", roots=" << reverse.rootCount);
    REQUIRE(reverse.refusal == Trim::Refusal::None);
    REQUIRE(reverse.rootCount == 1);
    REQUIRE(reverse.fragments.size() == 1);
    geometry(lineTarget, reverse);
}

TEST_CASE("Closed seam nondyadic endpoint identity does not turn a touching corner into a crossing", tags) {
    for (bool reverse : {false, true}) for (bool cutterReverse : {false, true}) {
        CAPTURE(reverse, cutterReverse);
        auto data = cache({{0, -2}, {2, -1}, {3, -2}, {2, -3}, {0, -2}});
        if (reverse) reversed(data);
        const auto before = data;
        RS_Line cutter{nullptr, {0, cutterReverse ? 3. : -3.}, {0, cutterReverse ? -3. : 3.}};
        const auto result = Trim::prepare(data, cutter, {{3, -2}});
        refused(result); CHECK(result.refusal == Trim::Refusal::TangencyOrOverlap); equalData(data, before);
    }
}

TEST_CASE("Endpoint identity refuses distinct exact line parameters inside the same floating enclosure", tags) {
    using Rational = boost::multiprecision::cpp_rational;
    for (bool reverse : {false, true}) {
        const double nearby = std::nextafter(1., 2.);
        const Rational first = (Rational(1) + 3) / 6, second = (Rational(nearby) + 3) / 6;
        const double lo = 0x1.5555555555555p-1, hi = 0x1.5555555555556p-1;
        REQUIRE(first != second); REQUIRE(std::nextafter(lo, INFINITY) == hi);
        REQUIRE((Rational(lo) < first && first < Rational(hi)));
        REQUIRE((Rational(lo) < second && second < Rational(hi)));
        auto data = cache({{0, 1}, {2, 0}, {0, nearby}});
        if (reverse) reversed(data);
        const auto before = data;
        // The two exact cutter parameters are 2/3 and 2/3 + 2^-52/6.
        // Their binary64 outward enclosures coincide; the roots do not.
        RS_Line cutter{nullptr, {0, -3}, {0, 3}};
        const auto result = Trim::prepare(data, cutter, {{2, 0}});
        // The bounded query cannot separate these distinct occurrences under
        // the default depth/work caps. It must not merge their equal enclosures.
        refused(result); CHECK(result.refusal == Trim::Refusal::LimitExceeded);
        CHECK(result.roots.empty()); CHECK(result.rootCount == 0); equalData(data, before);
    }
}

TEST_CASE("Cache trim never extends a finite line cutter", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    RS_Line cutter{nullptr, {4, 1}, {4, 3}};
    const auto result = Trim::prepare(data, cutter, {{1, 0}});
    refused(result); CHECK(result.refusal == Trim::Refusal::NoUsableRoots);
}

TEST_CASE("Cache trim supports both directed arc cutters", tags) {
    const auto data = cache({{-3, 1}, {3, 1}});
    for (bool reverse : {false, true}) {
        RS_Arc cutter{nullptr, {{0, 0}, 2, reverse ? pi : 0, reverse ? 0 : pi, reverse}};
        const auto result = Trim::prepare(data, cutter, {{0, 1}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
        const double root = std::sqrt(3.);
        linearComplement(data, result, (3 - root) / 6, (3 + root) / 6);
    }
}

TEST_CASE("Cache trim supports an exact circle cutter rather than a display polygon", tags) {
    const auto data = cache({{-3, .5}, {3, .5}});
    RS_Circle cutter{nullptr, {{0, 0}, 2}};
    const auto result = Trim::prepare(data, cutter, {{0, .5}});
    REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
    const double root = std::sqrt(3.75);
    linearComplement(data, result, (3 - root) / 6, (3 + root) / 6);
    near(result.fragments.front().data.controlPoints.back(), {-root, .5});
}

TEST_CASE("Cache trim supports rotated ellipses including ratio greater than one", tags) {
    const auto data = cache({{-3, 0}, {3, 0}});
    for (double ratio : {.5, 2.}) {
        RS_EllipseData d; d.center = {0, 0}; d.majorP = {2, 1}; d.ratio = ratio;
        RS_Ellipse cutter{nullptr, d};
        const auto result = Trim::prepare(data, cutter, {{0, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
        const double root = ratio * 5 / std::sqrt(1 + 4 * ratio * ratio);
        linearComplement(data, result, (3 - root) / 6, (3 + root) / 6);
    }
}

TEST_CASE("Cache trim supports a normalized cubic spline cutter", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    for (bool reverse : {false, true}) {
        auto limit = twoCuts(3); if (reverse) { reversed(limit); }
        RS_Spline cutter{nullptr, limit};
        const auto result = Trim::prepare(data, cutter, {{5, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); CHECK(result.rootCount == 2);
        linearComplement(data, result, .3, .7);
    }
}

TEST_CASE("Cache trim edits the picked disconnected component and retains every other component", tags) {
    RS_SplineData data{1, false};
    data.controlPoints = {{0, 0}, {10, 0}, {0, 5}, {10, 5}};
    data.weights = {1, 1, 1, 1};
    data.knotslist = {0, 0, 1, 1, 2, 2};
    RS_Line cutter{nullptr, {5, -1}, {5, 6}};

    for (const auto& [pick, selectedSpan] : std::array<std::pair<RS_Vector, std::size_t>, 2>{{
             {{2, 0}, 0}, {{8, 5}, 1}}}) {
        const auto result = Trim::prepare(data, cutter, {pick});
        CAPTURE(pick.x, pick.y, selectedSpan, static_cast<int>(result.refusal));
        REQUIRE(result.refusal == Trim::Refusal::None);
        CHECK(result.work.failureStage == Trim::Stage::None);
        const auto& work = result.work.intersections;
        REQUIRE(work.candidateBoxPairs > 0);
        CHECK(work.bvhUnanchoredPairs + work.bvhDisjointPairs + work.bvhMonotonePathPrunes +
              work.bvhLeafCandidates + work.bvhExpandedPairs + work.bvhInterruptedPairs == work.candidateBoxPairs);
        REQUIRE(result.fragments.size() == 2);
        REQUIRE(result.roots.size() == 1);
        CHECK(result.fragmentCount == 2);
        CHECK(result.roots.front().target.rawSpan == selectedSpan);
        REQUIRE(result.removed);
        CHECK(result.removed->from.rawSpan == selectedSpan);
        CHECK(result.removed->to.rawSpan == selectedSpan);
        std::array<bool, 2> seen{};
        for (const auto& fragment : result.fragments) {
            REQUIRE(fragment.sourceSections.size() == 1);
            const auto span = fragment.sourceSections.front().rawSpan;
            REQUIRE(span < seen.size());
            seen[span] = true;
            REQUIRE(fragment.data.degree == 1);
            REQUIRE(fragment.data.controlPoints.size() == 2);
            const double y = span == 0 ? 0 : 5;
            if (span != selectedSpan) {
                CHECK(fragment.sourceSections.front().from == 0);
                CHECK(fragment.sourceSections.front().to == 1);
                near(fragment.data.controlPoints.front(), {0, y});
                near(fragment.data.controlPoints.back(), {10, y});
            } else {
                const bool retainRight = pick.x < 5;
                CHECK(std::abs(fragment.sourceSections.front().from - (retainRight ? .5 : 0)) < 1e-12);
                CHECK(std::abs(fragment.sourceSections.front().to - (retainRight ? 1 : .5)) < 1e-12);
                near(fragment.data.controlPoints.front(), {retainRight ? 5. : 0., y});
                near(fragment.data.controlPoints.back(), {retainRight ? 10. : 5., y});
            }
        }
        CHECK(seen[0]); CHECK(seen[1]);
    }
}

TEST_CASE("Cache trim preserves an unpicked cubic branch across a full-multiplicity knot break", tags) {
    RS_SplineData data{3, false};
    data.controlPoints = {{0, 0}, {2, 2}, {8, 2}, {10, 0},
                          {0, 8}, {2, 10}, {8, 10}, {10, 8}};
    data.weights.assign(data.controlPoints.size(), 1.0);
    data.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    RS_Line cutter{nullptr, {5, -1}, {5, 11}};
    const auto expectedPoint = [&](std::size_t span, long double t) {
        const std::size_t base = span * 4;
        const auto& p0 = data.controlPoints[base]; const auto& p1 = data.controlPoints[base + 1];
        const auto& p2 = data.controlPoints[base + 2]; const auto& p3 = data.controlPoints[base + 3];
        const auto u = 1 - t;
        return RS_Vector{double(u * u * u * p0.x + 3 * u * u * t * p1.x +
                                 3 * u * t * t * p2.x + t * t * t * p3.x),
                         double(u * u * u * p0.y + 3 * u * u * t * p1.y +
                                 3 * u * t * t * p2.y + t * t * t * p3.y)};
    };

    for (const auto& [pick, selectedSpan] : std::array<std::pair<RS_Vector, std::size_t>, 2>{{
             {{2, 1}, 0}, {{8, 9}, 1}}}) {
        const auto result = Trim::prepare(data, cutter, {pick});
        CAPTURE(pick.x, pick.y, selectedSpan, static_cast<int>(result.refusal));
        REQUIRE(result.refusal == Trim::Refusal::None);
        CHECK(result.work.failureStage == Trim::Stage::None);
        REQUIRE(result.fragments.size() == 2);
        REQUIRE(result.roots.size() == 1);
        CHECK(result.roots.front().target.rawSpan == selectedSpan);
        REQUIRE(result.removed);
        CHECK(result.removed->from.rawSpan == selectedSpan);
        CHECK(result.removed->to.rawSpan == selectedSpan);
        CHECK(result.fragmentCount == 2);
        std::array<bool, 2> seen{};
        bool keptUntouchedSpan = false;
        for (const auto& fragment : result.fragments) {
            REQUIRE_FALSE(fragment.sourceSections.empty());
            for (std::size_t sectionIndex = 0; sectionIndex < fragment.sourceSections.size(); ++sectionIndex) {
                const auto& section = fragment.sourceSections[sectionIndex];
                REQUIRE(section.rawSpan < seen.size());
                seen[section.rawSpan] = true;
                if (section.rawSpan != selectedSpan && section.from == 0 && section.to == 1) {
                    keptUntouchedSpan = true;
                }
                REQUIRE(section.from < section.to);
                for (int i = 0; i <= 16; ++i) {
                    const long double t = i / 16.L;
                    near(evaluate(fragment.data, sectionIndex, t),
                         expectedPoint(section.rawSpan,
                             section.from + t * (static_cast<long double>(section.to) - section.from)));
                }
            }
        }
        CHECK(seen[0]); CHECK(seen[1]); CHECK(keptUntouchedSpan);
    }
}

TEST_CASE("Cache trim reads an actually adopted native cutter without editing its cache or children", tags) {
    for (bool reverse : {false, true}) {
        const auto native = nativeRing(reverse); const auto before = native->getData();
        std::vector<const RS_Entity*> children;
        for (auto* child : *native) { children.push_back(child); }
        const auto data = cache({{-3, .3}, {3, .3}});
        const auto result = Trim::prepare(data, *native, {{0, .3}});
        REQUIRE(result.refusal == Trim::Refusal::None); CHECK(result.rootCount == 2);
        REQUIRE(result.fragments.size() == 2); geometry(data, result); equalData(native->getData(), before);
        std::size_t k = 0; for (auto* child : *native) { REQUIRE(k < children.size()); CHECK(child == children[k++]); }
        CHECK(k == children.size()); CHECK(native->definition().cacheReversed == reverse);
    }
}

TEST_CASE("Open endpoint-only roots are not unchanged trim successes", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    RS_Line cutter{nullptr, {0, -1}, {0, 1}};
    const auto result = Trim::prepare(data, cutter, {{5, 0}});
    refused(result); CHECK(result.refusal == Trim::Refusal::NoUsableRoots);
}

TEST_CASE("Preserved source ends can carry both source and cutter-root labels", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    RS_Spline cutter{nullptr, cache({{0, -2}, {0, 2}, {3, 2}, {3, -2}, {7, -2}, {7, 2}})};
    const auto result = Trim::prepare(data, cutter, {{5, 0}});
    REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
    const auto& start = result.fragments.front().start;
    CHECK(label(start, Trim::EndLabel::SourceStart)); CHECK(label(start, Trim::EndLabel::CutterRoot));
    CHECK(start.rootId); linearComplement(data, result, .3, .7);
    const auto& end = result.fragments.back().end;
    CHECK(label(end, Trim::EndLabel::SourceEnd)); CHECK_FALSE(label(end, Trim::EndLabel::CutterRoot));
    near(result.fragments.back().data.controlPoints.back(), {10, 0});
}

TEST_CASE("Cache trim refuses tangent and overlapping cutters without partial fragments", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    RS_Circle tangent{nullptr, {{5, 1}, 1}}; RS_Line overlap{nullptr, {3, 0}, {7, 0}};
    for (const RS_Entity* cutter : {static_cast<const RS_Entity*>(&tangent), static_cast<const RS_Entity*>(&overlap)}) {
        const auto result = Trim::prepare(data, *cutter, {{1, 0}}); refused(result);
        CHECK((result.refusal == Trim::Refusal::TangencyOrOverlap || result.refusal == Trim::Refusal::LimitExceeded));
    }
}

TEST_CASE("Cache trim refuses tied closest occurrences and picks on a cut boundary", tags) {
    RS_Line cutter{nullptr, {5, -1}, {5, 3}};
    for (bool reverse : {false, true}) {
        auto data = cache({{0, 0}, {10, 0}, {10, 2}, {0, 2}}); if (reverse) { reversed(data); }
        const auto result = Trim::prepare(data, cutter, {{2, 1}});
        refused(result); CHECK(result.refusal == Trim::Refusal::AmbiguousPick);
    }
    const auto result = Trim::prepare(cache({{0, 0}, {10, 0}}), cutter, {{5, 0}});
    refused(result); CHECK(result.refusal == Trim::Refusal::AmbiguousPick);
}

TEST_CASE("Cache trim preserves close distinct parameter roots", tags) {
    constexpr double a = .5, b = .5 + 0x1p-30;
    const auto data = cache({{0, 0}, {1, 0}});
    RS_Spline cutter{nullptr, twoCuts(1, a, b)};
    const auto result = Trim::prepare(data, cutter, {{(a + b) / 2, 0}});
    REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
    REQUIRE(result.roots.size() == 2); CHECK(result.rootCount == 2);
    CHECK(result.roots[0].target.localParameter.hi() < result.roots[1].target.localParameter.lo());
    near(result.fragments[0].data.controlPoints.back(), {a, 0}, 1e-12);
    near(result.fragments[1].data.controlPoints.front(), {b, 0}, 1e-12);
}

TEST_CASE("Subnormal certified roots never merge into source endpoints or lose complements", tags) {
    const double tiny = std::numeric_limits<double>::denorm_min();
    REQUIRE(tiny > 0);
    for (const bool reverse : {false, true}) for (const bool cutterReverse : {false, true}) {
        CAPTURE(reverse, cutterReverse);
        auto data = cache({{0, 0}, {1, 0}});
        if (reverse) { reversed(data); }
        const auto before = data;
        // The tiny crossing is a real stored cutter knot on the target line.
        // The provider can certify it exactly, without a numeric root seed.
        auto limit = cache({{tiny, -1}, {tiny, 0}, {tiny, 1}, {.5, 1}, {.5, 0}, {.5, -1}});
        if (cutterReverse) { reversed(limit); }
        RS_Spline cutter{nullptr, limit};
        const auto cutterBefore = cutter.getData();
        const auto result = Trim::prepare(data, cutter, {{.25, 0}});
        equalData(data, before); equalData(cutter.getData(), cutterBefore);
        if (result.refusal != Trim::Refusal::None) {
            refused(result); CHECK(result.roots.empty());
            CHECK((result.refusal == Trim::Refusal::Arithmetic || result.refusal == Trim::Refusal::AmbiguousRoots ||
                   result.refusal == Trim::Refusal::AmbiguousPick || result.refusal == Trim::Refusal::TangencyOrOverlap ||
                   result.refusal == Trim::Refusal::LimitExceeded));
            continue; // Unrepresentable/uncertain cuts must refuse the COMPLETE result.
        }
        REQUIRE(result.fragments.size() == 2); REQUIRE(result.roots.size() == 2);
        CHECK(result.fragmentCount == 2); CHECK(result.rootCount == 2);
        const auto& first = result.fragments.front(); const auto& last = result.fragments.back();
        CHECK(first.start.labels == unsigned(Trim::EndLabel::SourceStart));
        CHECK(first.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(last.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(last.end.labels == unsigned(Trim::EndLabel::SourceEnd));
        CHECK_FALSE(first.start.rootId); CHECK(first.end.rootId);
        CHECK(last.start.rootId); CHECK_FALSE(last.end.rootId);
        const auto& small = reverse ? last : first;
        REQUIRE(small.data.controlPoints.size() == 2); REQUIRE(small.sourceSections.size() == 1);
        CHECK(small.data.controlPoints.front().x == (reverse ? tiny : 0));
        CHECK(small.data.controlPoints.back().x == (reverse ? 0 : tiny));
        CHECK(small.data.controlPoints.front().y == 0); CHECK(small.data.controlPoints.back().y == 0);
        CHECK(small.data.controlPoints.front().x != small.data.controlPoints.back().x);
        CHECK(small.sourceSections.front().from < small.sourceSections.front().to);
        const auto& cut = reverse ? small.start : small.end;
        REQUIRE(cut.rootId);
        const auto& root = result.roots.at(*cut.rootId);
        CHECK(root.worldX.contains(tiny));
        const double parameter = reverse ? small.sourceSections.front().from : small.sourceSections.front().to;
        CHECK(root.isolation.parameterA.contains(parameter));
        if (!reverse) {
            CHECK(parameter == tiny);
            CHECK(root.isolation.parameterA.lo() == tiny);
            CHECK(root.isolation.parameterA.hi() == tiny);
        }
        for (const auto& fragment : result.fragments) {
            REQUIRE(fragment.data.controlPoints.size() == 2);
            CHECK(fragment.data.controlPoints.front().x != fragment.data.controlPoints.back().x);
        }
    }
}

TEST_CASE("Rounded constant retained spans are omitted only when output remains representable", tags) {
    constexpr double origin = 0x1p52;
    for (unsigned fixture = 0; fixture < 3; ++fixture)
        for (const bool reverse : {false, true}) for (const bool cutterReverse : {false, true}) {
        CAPTURE(fixture, reverse, cutterReverse);
        auto data = fixture == 1
            ? cache({{origin - 2, origin}, {origin, origin}, {origin + 1, origin + 1}})
            : cache({{origin, origin}, {origin + (fixture == 2 ? 4 : 1), origin + (fixture == 2 ? 4 : 1)}});
        if (reverse) { reversed(data); }
        const auto before = data;
        std::unique_ptr<RS_Entity> cutter;
        if (fixture == 2) {
            auto limit = cache({{origin, origin + 1}, {origin + 1, origin - 2},
                {origin + 2, origin - 2}, {origin + 2, origin + 2}, {origin + 2, origin + 3}});
            if (cutterReverse) { reversed(limit); }
            cutter = std::make_unique<RS_Spline>(nullptr, limit);
        } else {
            RS_Vector from{origin, origin + 1}, to{origin + 1, origin - 2};
            if (cutterReverse) { std::swap(from, to); }
            cutter = std::make_unique<RS_Line>(nullptr, from, to);
        }
        const auto cutterStart = cutter->getStartpoint(), cutterEnd = cutter->getEndpoint();
        const auto* spline = dynamic_cast<const RS_Spline*>(cutter.get());
        RS_SplineData cutterBefore;
        if (spline) { cutterBefore = spline->getData(); }
        // The first intersection is (origin+.25, origin+.25). Its exact
        // retained subspan rounds to (origin,origin) at BOTH output controls.
        // Fixture 1 has other representable geometry in the same fragment,
        // so the rounded-constant span is omitted. The other fixtures have no
        // representable output and must refuse atomically.
        const RS_Vector pick = fixture == 2 ? RS_Vector{origin + 1, origin + 1} : RS_Vector{origin, origin + 1};
        const auto result = Trim::prepare(data, *cutter, {pick});
        if (fixture == 1) {
            REQUIRE(result.refusal == Trim::Refusal::None);
            REQUIRE(result.fragments.size() == 1);
            CHECK(result.fragmentCount == 1); CHECK(result.removed);
            REQUIRE(result.roots.size() == 1); CHECK(result.rootCount == 1);
            CHECK(result.work.outputSpans == 1);
            CHECK(result.work.outputControls == 2);
            CHECK(result.work.outputKnots == 4);
            const auto& fragment = result.fragments.front();
            REQUIRE(fragment.sourceSections.size() == 1);
            REQUIRE(fragment.data.controlPoints.size() == 2);
            const auto& firstControl = fragment.data.controlPoints.front();
            const auto& lastControl = fragment.data.controlPoints.back();
            CHECK((firstControl.x != lastControl.x || firstControl.y != lastControl.y));
            REQUIRE((fragment.start.rootId.has_value() || fragment.end.rootId.has_value()));
            const auto rootId = fragment.start.rootId ? *fragment.start.rootId : *fragment.end.rootId;
            CHECK(result.roots.at(rootId).worldX.contains(origin));
            CHECK(result.roots.at(rootId).worldY.contains(origin));
        } else {
            refused(result); CHECK(result.refusal == Trim::Refusal::EmptyOutput);
            CHECK(result.roots.empty()); CHECK(result.rootCount == (fixture == 2 ? 2 : 1));
            CHECK(result.work.outputSpans == (fixture == 0 ? 1 : 2));
            CHECK(result.work.outputControls == (fixture == 0 ? 2 : 4));
            CHECK(result.work.outputKnots == (fixture == 0 ? 4 : 8));
        }
        equalData(data, before);
        if (spline) { equalData(spline->getData(), cutterBefore); }
        else { near(cutter->getStartpoint(), cutterStart, 0); near(cutter->getEndpoint(), cutterEnd, 0); }
    }
}

TEST_CASE("Exact singleton source and cutter endpoints keep their controls and labels", tags) {
    for (const bool reverse : {false, true}) for (const bool cutterReverse : {false, true}) {
        CAPTURE(reverse, cutterReverse);
        auto data = cache({{0, 0}, {1, 0}});
        if (reverse) { reversed(data); }
        const auto before = data;
        auto limit = cache({{0, -1}, {0, 0}, {0, 1}, {.25, 1}, {.25, 0}, {.25, -1},
                            {.75, -1}, {.75, 0}, {.75, 1}, {1, 1}, {1, 0}, {1, -1}});
        if (cutterReverse) { reversed(limit); }
        RS_Spline cutter{nullptr, limit}; const auto cutterBefore = cutter.getData();
        const auto result = Trim::prepare(data, cutter, {{.5, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
        REQUIRE(result.roots.size() == 4); CHECK(result.rootCount == 4);
        linearComplement(data, result, .25, .75);
        const std::array<double, 4> parameters{{0, .25, .75, 1}};
        for (std::size_t k = 0; k < parameters.size(); ++k) {
            CHECK(result.roots[k].isolation.parameterA.lo() == parameters[k]);
            CHECK(result.roots[k].isolation.parameterA.hi() == parameters[k]);
        }
        const auto& first = result.fragments.front(); const auto& last = result.fragments.back();
        CHECK(first.start.labels == (unsigned(Trim::EndLabel::SourceStart) | unsigned(Trim::EndLabel::CutterRoot)));
        CHECK(first.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(last.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(last.end.labels == (unsigned(Trim::EndLabel::SourceEnd) | unsigned(Trim::EndLabel::CutterRoot)));
        const std::array<const Trim::Endpoint*, 4> endpoints{{&first.start, &first.end, &last.start, &last.end}};
        const std::array<RS_Vector, 4> expected{{{reverse ? 1. : 0., 0}, {reverse ? .75 : .25, 0},
                                               {reverse ? .25 : .75, 0}, {reverse ? 0. : 1., 0}}};
        const std::array<const RS_Vector*, 4> controls{{&first.data.controlPoints.front(), &first.data.controlPoints.back(),
                                                       &last.data.controlPoints.front(), &last.data.controlPoints.back()}};
        for (std::size_t k = 0; k < endpoints.size(); ++k) {
            REQUIRE(endpoints[k]->rootId); CHECK(*endpoints[k]->rootId == k);
            CHECK(controls[k]->x == expected[k].x); CHECK(controls[k]->y == expected[k].y);
            CHECK(endpoints[k]->imageX.contains(expected[k].x)); CHECK(endpoints[k]->imageY.contains(expected[k].y));
        }
        equalData(data, before); equalData(cutter.getData(), cutterBefore);
    }
}

TEST_CASE("Paired conic preparation refuses collapsed polynomial complements in both cache orders", tags) {
    constexpr double origin = 0x1p52;
    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        auto data = cache({{origin, origin}, {origin + 4, origin + 4}});
        if (reverse) { reversed(data); }
        const auto before = data;
        RS_Circle conic{nullptr, {{origin + 1, origin + 1}, 1}};
        // The two exact circle contacts are at coordinate offsets
        // 1 +/- 1/sqrt(2). The first retained complement rounds to one point.
        // Reverse storage stages the other nonempty fragment before refusal.
        const auto result = Trim::prepareConic(data, conic,
            {{origin + 1, origin + 2}}, Trim::Pick{{origin + 1, origin + 1}});
        refused(result); CHECK(result.refusal == Trim::Refusal::EmptyOutput);
        CHECK(result.roots.empty()); CHECK(result.rootCount == 2);
        CHECK(result.work.outputSpans == 2); CHECK(result.work.outputControls == 4);
        CHECK(result.work.outputKnots == 8);
        equalData(data, before);
        CHECK(conic.getCenter().x == origin + 1); CHECK(conic.getCenter().y == origin + 1);
        CHECK(conic.getRadius() == 1);
    }
}

TEST_CASE("Conic source endpoints retain exact original angles and certified root identities", tags) {
    const auto source = cache({{-3, .5}, {3, .5}}); const auto before = source;
    for (const bool ellipse : {false, true}) for (const bool reverse : {false, true}) {
        CAPTURE(ellipse, reverse);
        const double ratio = ellipse ? .75 : 1.;
        const double start = reverse ? pi : 0, finish = reverse ? 0 : pi;
        std::unique_ptr<RS_Entity> conic;
        if (ellipse) conic = std::make_unique<RS_Ellipse>(nullptr,
            RS_EllipseData{{0, 0}, {2, 0}, ratio, start, finish, reverse});
        else conic = std::make_unique<RS_Arc>(nullptr, RS_ArcData{{0, 0}, 2, start, finish, reverse});
        const auto result = Trim::prepareConic(source, *conic, {{0, 2*ratio}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.conicFragments.size() == 2);
        CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
        REQUIRE(result.roots.size() == 2);
        const auto& first = result.conicFragments.front(); const auto& last = result.conicFragments.back();
        CHECK(first.from.lo() == 0); CHECK(first.from.hi() == 0);
        CHECK(last.to.lo() == pi); CHECK(last.to.hi() == pi);
        CHECK(first.data.angle1 == start); CHECK(last.data.angle2 == finish);
        CHECK_FALSE(first.startRoot); CHECK_FALSE(last.endRoot);
        REQUIRE(first.endRoot); REQUIRE(last.startRoot);
        CHECK(*first.endRoot != *last.startRoot);
        for (const auto& fragment : result.conicFragments) {
            CHECK(fragment.data.center.x == 0); CHECK(fragment.data.center.y == 0);
            CHECK(fragment.data.majorP.x == 2); CHECK(fragment.data.majorP.y == 0);
            CHECK(fragment.data.ratio == ratio); CHECK(fragment.data.reversed == reverse);
            const auto insideProof = [&](const LC_Interval& parameter, const std::optional<std::size_t>& id) {
                if (!id) return;
                REQUIRE(*id < result.roots.size());
                const auto& isolation = result.roots[*id].isolation.parameterB;
                CHECK(parameter.lo() >= isolation.lo()); CHECK(parameter.hi() <= isolation.hi());
            };
            insideProof(fragment.from, fragment.startRoot); insideProof(fragment.to, fragment.endRoot);
        }
        equalData(source, before);
        if (ellipse) {
            const auto& original = static_cast<const RS_Ellipse&>(*conic).getData();
            CHECK(original.angle1 == start); CHECK(original.angle2 == finish); CHECK(original.reversed == reverse);
        } else {
            const auto& original = static_cast<const RS_Arc&>(*conic).getData();
            CHECK(original.angle1 == start); CHECK(original.angle2 == finish); CHECK(original.reversed == reverse);
        }
    }
}

TEST_CASE("Trim whole reference chart zero preserves periodic bounds and native defaults", tags) {
    for (const bool reverse : {false, true}) {
        RS_EllipseData data{{0, 0}, {1, 0}, 1., 0., 0., reverse};
        const auto original = LC_EllipseOffsetGeometry::ReferenceFrame::create(data, -.25);
        REQUIRE(original); REQUIRE(original->sourceSweep().whole);
        const double oldStart = original->sourceSweep().start;
        REQUIRE(oldStart == .25*pi);
        const auto shifted = original->withWholeStart(0.);
        REQUIRE(shifted);
        CHECK(shifted->sourceSweep().start == 0.);
        CHECK(original->sourceSweep().start == oldStart);
        CHECK(shifted->parameterEnd() == original->parameterEnd());
        CHECK(shifted->scale() == original->scale());
        CHECK(shifted->sourceSweep().signedSweep == original->sourceSweep().signedSweep);
        CHECK(shifted->traversalRate().lo() == original->traversalRate().lo());
        CHECK(shifted->traversalRate().hi() == original->traversalRate().hi());
        CHECK(shifted->engineSignedDistance() == original->engineSignedDistance());
        LC_Interval firstAngle;
        REQUIRE(shifted->boundUnwrappedAngle(0., 0., firstAngle));
        CHECK(firstAngle.lo() == 0.); CHECK(firstAngle.hi() == 0.);
        LC_CurveJetBounds first, last, offsetFirst, offsetLast;
        REQUIRE(shifted->boundSourceJet(0., 0., first));
        REQUIRE(shifted->boundSourceJet(shifted->parameterEnd(), shifted->parameterEnd(), last));
        REQUIRE(shifted->boundOffsetJet(0., 0., offsetFirst));
        REQUIRE(shifted->boundOffsetJet(shifted->parameterEnd(), shifted->parameterEnd(), offsetLast));
        CHECK(first.x.contains(1.)); CHECK(first.y.contains(0.));
        CHECK(first.dx.contains(0.)); CHECK(first.ddx.hi() < 0.);
        CHECK(offsetFirst.x.contains(.75)); CHECK(offsetFirst.y.contains(0.));
        if (reverse) CHECK(first.dy.hi() < 0.);
        else CHECK(first.dy.lo() > 0.);
        const auto periodic = [](const LC_CurveJetBounds& a, const LC_CurveJetBounds& b) {
            const std::array<LC_Interval, 8> left{{a.x, a.y, a.dx, a.dy, a.ddx, a.ddy,
                a.speedSquaredProduct, a.crossProduct}};
            const std::array<LC_Interval, 8> right{{b.x, b.y, b.dx, b.dy, b.ddx, b.ddy,
                b.speedSquaredProduct, b.crossProduct}};
            for (std::size_t i = 0; i < left.size(); ++i) {
                CHECK(left[i].lo() == right[i].lo()); CHECK(left[i].hi() == right[i].hi());
            }
        };
        periodic(first, last); periodic(offsetFirst, offsetLast);
        LC_CurveJetBounds oldFirst;
        REQUIRE(original->boundSourceJet(0., 0., oldFirst));
        CHECK(oldFirst.x.lo() > 0.); CHECK(oldFirst.y.lo() > 0.);
        CHECK(original->sourceSweep().start == oldStart);
        const auto recreated = LC_EllipseOffsetGeometry::ReferenceFrame::create(data, -.25);
        REQUIRE(recreated); CHECK(recreated->sourceSweep().start == oldStart);
    }
}

TEST_CASE("Trim whole reference chart copies refuse open and noncanonical phases", tags) {
    using Frame = LC_EllipseOffsetGeometry::ReferenceFrame;
    const auto open = Frame::create(RS_EllipseData{{0, 0}, {2, 0}, .5, .1, .8, false}, 0.);
    REQUIRE(open); CHECK_FALSE(open->withWholeStart(0.)); CHECK_FALSE(open->withWholeStart(.3));
    for (const bool reverse : {false, true}) {
        const auto whole = Frame::create(RS_EllipseData{{0, 0}, {2, 0}, .5, 0., 0., reverse}, 0.);
        REQUIRE(whole);
        const double turn = 2*pi, infinity = std::numeric_limits<double>::infinity();
        for (const double invalid : {-.1, std::nextafter(0., -infinity), turn,
                std::nextafter(turn, infinity), infinity, -infinity,
                std::numeric_limits<double>::quiet_NaN()}) {
            CHECK_FALSE(whole->withWholeStart(invalid));
            CHECK(whole->sourceSweep().start == .25*pi);
        }
        for (const double phase : {0., .3, pi, std::nextafter(turn, 0.)}) {
            const auto shifted = whole->withWholeStart(phase);
            REQUIRE(shifted); CHECK(shifted->sourceSweep().start == phase);
            LC_Interval angle;
            REQUIRE(shifted->boundUnwrappedAngle(0., 0., angle));
            CHECK(angle.lo() == phase); CHECK(angle.hi() == phase);
            LC_CurveJetBounds first, last;
            REQUIRE(shifted->boundSourceJet(0., 0., first));
            REQUIRE(shifted->boundSourceJet(shifted->parameterEnd(), shifted->parameterEnd(), last));
            CHECK(first.x.lo() == last.x.lo()); CHECK(first.x.hi() == last.x.hi());
            CHECK(first.y.lo() == last.y.lo()); CHECK(first.y.hi() == last.y.hi());
            CHECK(whole->sourceSweep().start == .25*pi);
        }
    }
}

TEST_CASE("Cache trim rejects unsupported raw layouts and inconsistent closure", tags) {
    RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    const auto valid = cache({{0, 0}, {10, 0}});
    for (int mutation = 0; mutation < 8; ++mutation) {
        auto data = valid;
        if (mutation == 0) { data.weights[0] = .5; }
        if (mutation == 1) { data.degree = 2; }
        if (mutation == 2) { data.fitPoints.push_back({1, 0}); }
        if (mutation == 3) { data.savedOpenKnots.push_back(0); }
        if (mutation == 4) { data.m_closedFlag = true; }
        if (mutation == 5) { data.m_periodicFlag = true; }
        if (mutation == 6) { data.controlPoints[0].z = 1; }
        if (mutation == 7) { data.knotslist[1] = .1; }
        refused(Trim::prepare(data, cutter, {{1, 0}}));
    }
    RS_Spline rational{nullptr, valid}; rational.getData().weights[0] = .5;
    const auto before = rational.getData(); refused(Trim::prepare(valid, rational, {{1, 0}})); equalData(rational.getData(), before);
}

TEST_CASE("Cache trim rejects nonfinite picks and invalid occurrence seeds", tags) {
    const auto data = cache({{0, 0}, {10, 0}}); RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    for (double value : {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        const auto result = Trim::prepare(data, cutter, {{value, 0}}); refused(result);
        CHECK(result.work.inputSpans == 0);
    }
    refused(Trim::prepare(data, cutter, {{1, 0}, 1, .5}));
    refused(Trim::prepare(data, cutter, {{1, 0}, 0, 1.5}));
    const auto plain = Trim::prepare(data, cutter, {{1, 0}});
    const auto hinted = Trim::prepare(data, cutter, {{1, 0}, 0, .9});
    REQUIRE(plain.refusal == Trim::Refusal::None); REQUIRE(hinted.refusal == Trim::Refusal::None);
    equalData(plain.fragments.front().data, hinted.fragments.front().data);
}

TEST_CASE("Every zero cache-trim allowance is exhausted rather than unlimited", tags) {
    using Field = std::size_t Trim::Limits::*;
    const std::array<Field, 12> fields{{&Trim::Limits::maxSpansPerCurve, &Trim::Limits::maxInputSpans,
        &Trim::Limits::maxInputRecords, &Trim::Limits::maxBoxPairs, &Trim::Limits::maxLeaves,
        &Trim::Limits::maxGeneratedItems, &Trim::Limits::maxOrderingComparisons, &Trim::Limits::maxRoots,
        &Trim::Limits::maxFragments, &Trim::Limits::maxOutputSpans, &Trim::Limits::maxOutputControls,
        &Trim::Limits::maxOutputKnots}};
    const auto data = cache({{0, 0}, {10, 0}}); RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    for (auto field : fields) {
        Trim::Limits limits; limits.*field = 0;
        const auto result = Trim::prepare(data, cutter, {{1, 0}}, limits); refused(result);
        CHECK(result.refusal == Trim::Refusal::LimitExceeded);
    }
    for (bool leaf : {false, true}) {
        Trim::Limits limits; if (leaf) { limits.maxLeafDepth = 0; } else { limits.maxDepth = 0; }
        const auto result = Trim::prepare(data, cutter, {{1, 0}}, limits); refused(result);
        CHECK(result.refusal == Trim::Refusal::LimitExceeded);
    }
}

TEST_CASE("Cache trim preflights aggregate input counts and clamps raised limits", tags) {
    std::vector<RS_Vector> points(4098);
    for (std::size_t k = 0; k < points.size(); ++k) { points[k] = {double(k), 0}; }
    const auto oversized = cache(std::move(points)); RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    Trim::Limits limits; limits.maxSpansPerCurve = limits.maxInputSpans = limits.maxInputRecords = std::numeric_limits<std::size_t>::max();
    const auto result = Trim::prepare(oversized, cutter, {{1, 0}}, limits); refused(result);
    CHECK(result.refusal == Trim::Refusal::LimitExceeded); CHECK(result.work.intersections.validationSegmentVisits == 0);
    CHECK(result.work.kernelItems == 0); CHECK(result.work.inputRecords == 0);
    const auto data = cache({{0, 0}, {10, 0}}); RS_Spline spline{nullptr, twoCuts()};
    limits = {}; limits.maxInputSpans = 3; // target 1 + cutter 3, neither copied yet
    const auto aggregate = Trim::prepare(data, spline, {{5, 0}}, limits); refused(aggregate);
    CHECK(aggregate.refusal == Trim::Refusal::LimitExceeded); CHECK(aggregate.work.kernelItems == 0);
    limits = {}; limits.maxGeneratedItems = 0;
    const auto noStore = Trim::prepare(data, cutter, {{1, 0}}, limits); refused(noStore);
    CHECK(noStore.work.intersections.validationSegmentVisits == 0); CHECK(noStore.work.kernelItems == 0);
}

TEST_CASE("Cache trim admits exact output counts before allocating either fragment", tags) {
    const auto data = cache({{0, 0}, {10, 0}}); RS_Spline cutter{nullptr, twoCuts()};
    Trim::Limits exact; exact.maxFragments = 2; exact.maxOutputSpans = 2;
    exact.maxOutputControls = 4; exact.maxOutputKnots = 8;
    const auto positive = Trim::prepare(data, cutter, {{5, 0}}, exact);
    REQUIRE(positive.refusal == Trim::Refusal::None); CHECK(positive.work.outputControls == 4);
    using Field = std::size_t Trim::Limits::*;
    for (auto field : {Field{&Trim::Limits::maxFragments}, Field{&Trim::Limits::maxOutputSpans},
                       Field{&Trim::Limits::maxOutputControls}, Field{&Trim::Limits::maxOutputKnots}}) {
        auto limits = exact; --(limits.*field);
        const auto result = Trim::prepare(data, cutter, {{5, 0}}, limits); refused(result);
        CHECK(result.refusal == Trim::Refusal::LimitExceeded);
    }
}

TEST_CASE("Cache trim shares pair item and comparison work across all roots and phases", tags) {
    const auto data = cache({{0, 0}, {10, 0}}); RS_Spline cutter{nullptr, twoCuts()};
    Trim::Work observed;
    const auto baseline = Trim::prepare(data, cutter, {{5, 0}}, {}, {}, &observed);
    REQUIRE(baseline.refusal == Trim::Refusal::None);
    CHECK(observed.intersections.totalBoxPairs == baseline.work.intersections.totalBoxPairs);
    for (int resource = 0; resource < 4; ++resource) {
        Trim::Limits exact;
        if (resource == 0) { exact.maxBoxPairs = observed.intersections.totalBoxPairs; }
        if (resource == 1) { exact.maxGeneratedItems = observed.kernelItems + observed.intersections.generatedItems; }
        if (resource == 2) { exact.maxOrderingComparisons = observed.kernelComparisons + observed.intersections.orderingComparisons; }
        if (resource == 3) { exact.maxRoots = observed.rootRecords; }
        REQUIRE(Trim::prepare(data, cutter, {{5, 0}}, exact).refusal == Trim::Refusal::None);
        if (resource == 0) { --exact.maxBoxPairs; }
        if (resource == 1) { --exact.maxGeneratedItems; }
        if (resource == 2) { --exact.maxOrderingComparisons; }
        if (resource == 3) { --exact.maxRoots; }
        const auto result = Trim::prepare(data, cutter, {{5, 0}}, exact); refused(result);
        CHECK(result.refusal == Trim::Refusal::LimitExceeded);
    }
}

TEST_CASE("Cache trim cancellation before preparation publishes nothing and spends no work", tags) {
    const auto data = cache({{0, 0}, {10, 0}}); const auto before = data;
    RS_Line cutter{nullptr, {4, -2}, {4, 2}};
    auto flag = std::make_shared<std::atomic_bool>(true); Trim::Work observed;
    const auto result = Trim::prepare(data, cutter, {{1, 0}}, {}, {flag}, &observed);
    refused(result); CHECK(result.refusal == Trim::Refusal::Cancelled);
    CHECK(observed.inputSpans == 0); CHECK(observed.kernelItems == 0); CHECK(observed.intersections.totalBoxPairs == 0);
    equalData(data, before);
    flag->store(false);
    REQUIRE(Trim::prepare(data, cutter, {{1, 0}}, {}, {flag}).refusal == Trim::Refusal::None);
}

TEST_CASE("Cache trim refuses unsupported containers and leaves aliasing inputs unchanged", tags) {
    const auto data = cache({{0, 0}, {10, 0}}); RS_EntityContainer container{nullptr};
    const auto unsupported = Trim::prepare(data, container, {{1, 0}}); refused(unsupported);
    CHECK(unsupported.refusal == Trim::Refusal::UnsupportedCutter);
    RS_Spline same{nullptr, data}; const auto before = same.getData();
    const auto result = Trim::prepare(same.getData(), same, {{1, 0}}); refused(result); equalData(same.getData(), before);
}

TEST_CASE("Cache trim prepares independent connected components separately", tags) {
    RS_Line cutter{nullptr, {4, -2}, {4, 4}};
    for (double y : {0., 2.}) {
        const auto data = cache({{0, y}, {10, y}});
        const auto result = Trim::prepare(data, cutter, {{1, y}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        linearComplement(data, result, 0, .4);
        for (const auto& p : result.fragments.front().data.controlPoints) { CHECK(p.y == y); }
    }
}

TEST_CASE("Cache trim orders roots from three disconnected cutter components", tags) {
    const auto data = cache({{0, 0}, {10, 0}});
    RS_SplineData cutterData{1, false};
    cutterData.controlPoints = {{2, -1}, {2, 1}, {5, -2}, {5, 2}, {8, -1}, {8, 1}};
    cutterData.weights.assign(cutterData.controlPoints.size(), 1);
    cutterData.knotslist = {0, 0, 1, 1, 2, 2, 3, 3};
    RS_Spline cutter{nullptr, cutterData};

    const auto result = Trim::prepare(data, cutter, {{1, 0}});
    INFO("refusal=" << int(result.refusal) << ", roots=" << result.rootCount);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.rootCount == 3);
    REQUIRE(result.roots.size() == 3);
    REQUIRE(result.fragments.size() == 1);
    geometry(data, result);
    const std::array<double, 3> expectedRoots{{.2, .5, .8}};
    for (std::size_t i = 0; i < expectedRoots.size(); ++i) {
        CHECK(result.roots[i].target.rawSpan == 0);
        CHECK(std::abs(result.roots[i].target.localParameter.lo() - expectedRoots[i]) < 1e-12);
        CHECK(std::abs(result.roots[i].target.localParameter.hi() - expectedRoots[i]) < 1e-12);
    }
    REQUIRE(result.fragments.front().sourceSections.size() == 1);
    const auto& section = result.fragments.front().sourceSections.front();
    CHECK(std::abs(section.from - .2) < 1e-12);
    CHECK(section.to == 1);
}

TEST_CASE("A V-shaped cache corner touching a line is not a crossing", tags) {
    for (bool reverse : {false, true}) {
        auto data = cache({{0, 1}, {1, 0}, {2, 1}}); if (reverse) { reversed(data); }
        RS_Line cutter{nullptr, {.5, 0}, {1.5, 0}};
        const auto result = Trim::prepare(data, cutter, {{.25, .75}}); refused(result);
        CHECK(result.refusal == Trim::Refusal::TangencyOrOverlap);
    }
}

TEST_CASE("Monotone finite-line certificates keep smooth tangencies and near misses atomic", tags) {
    RS_Line cutter{nullptr, {-1, 0}, {2, 0}};
    SECTION("strictly separated cubic near miss") {
        auto data = cache({{0, 1}, {1. / 3, 1}, {2. / 3, 1}, {1, 1}}, 3);
        const auto before = data;
        CHECK(Trim::strictlySeparatedBezierFromLine(data.controlPoints, cutter.getStartpoint(), cutter.getEndpoint()));
        const auto result = Trim::prepare(data, cutter, {{.1, 1}});
        refused(result);
        CHECK(result.refusal == Trim::Refusal::NoUsableRoots);
        CHECK(result.rootCount == 0);
        equalData(data, before);
    }
    SECTION("smooth cubic tangent") {
        auto data = cache({{0, 3}, {1. / 3, -1}, {2. / 3, -1}, {1, 3}}, 3);
        const auto before = data;
        CHECK_FALSE(Trim::certifyMonotoneLineRoot(
            data.controlPoints, cutter.getStartpoint(), cutter.getEndpoint()));
        const auto result = Trim::prepare(data, cutter, {{.1, 2.43}});
        refused(result);
        CHECK((result.refusal == Trim::Refusal::TangencyOrOverlap ||
               result.refusal == Trim::Refusal::AmbiguousRoots ||
               result.refusal == Trim::Refusal::LimitExceeded));
        CHECK(std::none_of(result.roots.begin(), result.roots.end(), [](const auto& root) {
            return root.proof == LC_IntersectionProof::AnalyticMonotoneTransverse;
        }));
        equalData(data, before);
    }
}

TEST_CASE("Cache trim does not complete a near-full conic cutter or its missing half", tags) {
    const auto data = cache({{-3, -1}, {3, -1}});
    RS_Arc upper{nullptr, {{0, 0}, 2, 0, pi, false}};
    const auto missing = Trim::prepare(data, upper, {{0, -1}}); refused(missing);
    CHECK(missing.refusal == Trim::Refusal::NoUsableRoots);
    RS_EllipseData d; d.center = {0, 0}; d.majorP = {2, 0}; d.ratio = 1;
    d.angle2 = std::nextafter(2 * pi, 0.);
    RS_Ellipse nearFull{nullptr, d};
    const auto result = Trim::prepare(data, nearFull, {{0, -1}}); refused(result);
    CHECK(result.refusal == Trim::Refusal::UnsupportedCutter);
}

TEST_CASE("Raised cache-trim limits cannot raise any fixed ceiling", tags) {
    Trim::Limits limits;
    using Field = std::size_t Trim::Limits::*;
    for (auto field : {Field{&Trim::Limits::maxSpansPerCurve}, Field{&Trim::Limits::maxInputSpans},
                       Field{&Trim::Limits::maxInputRecords}, Field{&Trim::Limits::maxBoxPairs},
                       Field{&Trim::Limits::maxLeaves}, Field{&Trim::Limits::maxGeneratedItems},
                       Field{&Trim::Limits::maxOrderingComparisons}, Field{&Trim::Limits::maxRoots},
                       Field{&Trim::Limits::maxFragments}, Field{&Trim::Limits::maxOutputSpans},
                       Field{&Trim::Limits::maxOutputControls}, Field{&Trim::Limits::maxOutputKnots}}) {
        limits.*field = std::numeric_limits<std::size_t>::max();
    }
    limits.maxDepth = limits.maxLeafDepth = std::numeric_limits<unsigned>::max();
    const auto data = cache({{0, 0}, {10, 0}}); RS_Spline cutter{nullptr, twoCuts()};
    const auto baseline = Trim::prepare(data, cutter, {{5, 0}});
    const auto raised = Trim::prepare(data, cutter, {{5, 0}}, limits);
    REQUIRE(baseline.refusal == Trim::Refusal::None); REQUIRE(raised.refusal == Trim::Refusal::None);
    REQUIRE(raised.fragments.size() == baseline.fragments.size());
    for (std::size_t k = 0; k < raised.fragments.size(); ++k) { equalData(raised.fragments[k].data, baseline.fragments[k].data); }
    CHECK(raised.work.kernelItems == baseline.work.kernelItems);
    CHECK(raised.work.intersections.totalBoxPairs == baseline.work.intersections.totalBoxPairs);
    CHECK(raised.work.intersections.generatedItems == baseline.work.intersections.generatedItems);
    CHECK(raised.work.intersections.deepest() <= 48);
}

TEST_CASE("Cubic closest-occurrence ties and source self-crossings are explicit refusals", tags) {
    const auto data = cache({{0, 0}, {3, 0}, {7, 0}, {10, 0}, {10, .5}, {10, 1.5}, {10, 2},
                             {7, 2}, {3, 2}, {0, 2}}, 3);
    RS_Line cutter{nullptr, {5, -1}, {5, 3}};
    const auto tied = Trim::prepare(data, cutter, {{2, 1}}); refused(tied);
    CHECK(tied.refusal == Trim::Refusal::AmbiguousPick);
    const auto crossing = cache({{0, 0}, {2, 2}, {0, 2}, {2, 0}});
    refused(Trim::prepare(crossing, cutter, {{.5, .5}}));
}

TEST_CASE("Unproved conic boundary contacts and malformed conics never become trim roots", tags) {
    const auto data = cache({{0, 0}, {3, 0}});
    RS_Arc upper{nullptr, {{0, 0}, 2, 0, pi, false}};
    // (2,0) is exactly the finite arc's end. No approximate endpoint-on-line
    // certificate is supplied: strict full-dimensional inclusion cannot prove it.
    const auto boundary = Trim::prepare(data, upper, {{1, 0}}); refused(boundary);
    CHECK((boundary.refusal == Trim::Refusal::TangencyOrOverlap || boundary.refusal == Trim::Refusal::LimitExceeded));
    RS_Circle zero{nullptr, {{0, 0}, 0}};
    const auto degenerate = Trim::prepare(data, zero, {{1, 0}}); refused(degenerate);
    CHECK(degenerate.refusal == Trim::Refusal::UnsupportedCutter);
    RS_EllipseData d; d.center = {0, 0}; d.majorP = {2, 0, 1}; d.ratio = .5;
    RS_Ellipse spatial{nullptr, d};
    const auto nonplanar = Trim::prepare(data, spatial, {{1, 0}}); refused(nonplanar);
    CHECK(nonplanar.refusal == Trim::Refusal::UnsupportedCutter);
}

TEST_CASE("Near-tangent roots are either separated by proof or refused without output", tags) {
    constexpr double delta = 0x1p-40;
    const auto data = cache({{-2, 0}, {2, 0}});
    RS_Circle cutter{nullptr, {{0, 1 - delta}, 1}};
    const auto result = Trim::prepare(data, cutter, {{0, 0}});
    if (result.refusal == Trim::Refusal::None) {
        REQUIRE(result.roots.size() == 2); REQUIRE(result.fragments.size() == 2);
        CHECK(result.roots[0].target.localParameter.hi() < result.roots[1].target.localParameter.lo());
        const double root = std::sqrt(2 * delta - delta * delta);
        near(result.fragments[0].data.controlPoints.back(), {-root, 0});
        near(result.fragments[1].data.controlPoints.front(), {root, 0});
        geometry(data, result);
    } else {
        refused(result);
        CHECK((result.refusal == Trim::Refusal::TangencyOrOverlap || result.refusal == Trim::Refusal::AmbiguousRoots ||
               result.refusal == Trim::Refusal::LimitExceeded || result.refusal == Trim::Refusal::Arithmetic));
    }
}

TEST_CASE("An exact cubic endpoint tangent to a circle refuses atomically", tags) {
    const auto data = cache({{0, 0}, {3, 4}, {3, 4}, {0, 0}}, 3);
    const auto before = data;
    RS_Circle cutter{nullptr, {{-12, 9}, 15}};
    const auto result = Trim::prepareConic(data, cutter, {{3, 9}});
    refused(result);
    CHECK((result.refusal == Trim::Refusal::TangencyOrOverlap ||
           result.refusal == Trim::Refusal::AmbiguousRoots ||
           result.refusal == Trim::Refusal::LimitExceeded));
    equalData(data, before);
}

TEST_CASE("An actually admitted native cache trims to its retained cubic cap in both orders", tags) {
    for (bool reverse : {false, true}) {
        const auto native = nativeRing(reverse); const auto before = native->getData();
        RS_Line cutter{nullptr, {-3, .3}, {3, .3}};
        const auto result = Trim::prepare(native->getData(), cutter, {{2, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        CHECK(result.rootCount == 2); geometry(before, result); equalData(native->getData(), before);
        const auto& f = result.fragments.front();
        CHECK(f.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(f.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        for (int n = 0; n < 400; ++n) {
            const double t = (n + .375) / 100.; const auto p = evaluate(before, std::size_t(t), t - std::floor(t));
            CHECK(coverage(result, t) == int(p.y > .3));
        }
    }
}
