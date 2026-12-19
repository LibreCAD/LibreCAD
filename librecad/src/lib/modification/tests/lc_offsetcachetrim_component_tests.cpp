/*******************************************************************************
 * This file is part of LibreCAD, distributed under GPL version 2 or later.
 * Copyright (C) 2026 LibreCAD.org
 ******************************************************************************/
#include "lc_offsetcachetrim_fixture.h"

namespace {

// Same fixed producer input as C's "cache topology selects separate paths from
// two component producer". No fitted substitute, candidate search or C token.
std::array<std::unique_ptr<LC_OffsetCurve>, 2> producedNativeComponents(bool reverse) {
    const RS_EllipseData basis{{0, 0}, {100, 0}, .05, pi / 12, 7 * pi / 4, false};
    const RS_Ellipse source{nullptr, basis};
    auto options = LC_CurveOffset::makeDirectOptions(source, 4, 1e-4);
    options.mode = LC_CurveOffsetMode::Trimmed;
    auto made = LC_CurveOffset::createEntities(source,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 4),
        options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(made.entities.size() == 2);
    std::array<std::unique_ptr<LC_OffsetCurve>, 2> result;
    for (const auto& entity : made.entities) {
        const auto* spline = dynamic_cast<const RS_Spline*>(entity.get());
        REQUIRE(spline != nullptr);
        auto data = spline->getData();
        REQUIRE_FALSE(data.controlPoints.empty());
        const bool closed = data.controlPoints.front().x == data.controlPoints.back().x &&
                            data.controlPoints.front().y == data.controlPoints.back().y;
        const std::size_t component = closed ? 1 : 0;
        REQUIRE_FALSE(result[component]);
        // Preserve every produced array and flag; only reverse stored controls
        // for the opposite-order case, with the matching real C definition.
        if (reverse) { reversed(data); }
        LC_EllipseOffsetDefinition definition;
        definition.basis = basis; definition.distance = 4; definition.towardCentre = true;
        definition.relTolerance = .01; definition.cacheReversed = reverse;
        RS_Spline candidate{nullptr, data};
        LC_OffsetCheckResult check;
        result[component] = LC_OffsetCurve::adopt(candidate, definition, .001, &check);
        CAPTURE(component, reverse, check.reason);
        REQUIRE(check);
        REQUIRE(check.analysis);
        REQUIRE(check.analysis->reference().edges().size() == 3);
        REQUIRE(result[component]);
        REQUIRE(result[component]->cacheFormsClosedChain() == closed);
        equalData(result[component]->getData(), data);
    }
    REQUIRE(result[0]); REQUIRE(result[1]);
    // This is the real producer convention, not a test-side flag repair.
    REQUIRE_FALSE(result[1]->getData().m_closedFlag);
    return result;
}

long double componentCoordinate(const RS_SplineData& data, std::size_t span,
                                 long double t, unsigned axis) {
    std::array<long double, 4> net{};
    for (std::size_t i = 0; i <= data.degree; ++i) {
        const auto& p = data.controlPoints[span * data.degree + i];
        net[i] = axis == 0 ? p.x : p.y;
    }
    for (std::size_t n = data.degree; n != 0; --n) {
        for (std::size_t i = 0; i < n; ++i) { net[i] = (1 - t) * net[i] + t * net[i + 1]; }
    }
    return net[0];
}

struct ComponentCut {
    double x = 0, lowY = 0, highY = 0;
    std::vector<long double> parameters, ordinates;
};

// Independent one-dimensional Bezier oracle. A convex hull excludes a span,
// or monotone scalar controls and opposite endpoint signs prove one crossing.
// An uncertain fixture fails here; it is never skipped or delegated to T.
ComponentCut componentCut(const RS_SplineData& data) {
    REQUIRE((data.degree == 1 || data.degree == 3));
    const auto spans = (data.controlPoints.size() - 1) / data.degree;
    REQUIRE(spans > 0); REQUIRE(spans <= 4096);
    long double minX = data.controlPoints.front().x, maxX = minX;
    long double minY = data.controlPoints.front().y, maxY = minY;
    for (const auto& p : data.controlPoints) {
        minX = std::min(minX, static_cast<long double>(p.x));
        maxX = std::max(maxX, static_cast<long double>(p.x));
        minY = std::min(minY, static_cast<long double>(p.y));
        maxY = std::max(maxY, static_cast<long double>(p.y));
    }
    REQUIRE(minX < maxX);
    ComponentCut out;
    out.x = double(minX + (maxX - minX) * (95.L / 256));
    const long double margin = std::max(1.L, maxY - minY);
    out.lowY = double(minY - margin); out.highY = double(maxY + margin);
    REQUIRE(std::isfinite(out.x)); REQUIRE(std::isfinite(out.lowY)); REQUIRE(std::isfinite(out.highY));
    REQUIRE(out.lowY < minY); REQUIRE(out.highY > maxY);
    out.parameters.reserve(spans); out.ordinates.reserve(spans);
    for (std::size_t span = 0; span < spans; ++span) {
        const auto base = span * data.degree;
        long double lo = data.controlPoints[base].x, hi = lo;
        for (std::size_t i = 1; i <= data.degree; ++i) {
            lo = std::min(lo, static_cast<long double>(data.controlPoints[base + i].x));
            hi = std::max(hi, static_cast<long double>(data.controlPoints[base + i].x));
        }
        if (hi < out.x || lo > out.x) { continue; }
        const long double first = data.controlPoints[base].x, last = data.controlPoints[base + data.degree].x;
        CAPTURE(span, first, last, out.x);
        REQUIRE(((first < out.x && out.x < last) || (last < out.x && out.x < first)));
        const bool increasing = first < last;
        for (std::size_t i = 1; i <= data.degree; ++i) {
            const double previous = data.controlPoints[base + i - 1].x;
            const double current = data.controlPoints[base + i].x;
            REQUIRE((increasing ? previous <= current : current <= previous));
        }
        long double a = 0, b = 1;
        for (unsigned step = 0; step < 80; ++step) {
            const long double t = (a + b) / 2;
            const long double x = componentCoordinate(data, span, t, 0);
            if ((x < out.x) == increasing) { a = t; } else { b = t; }
        }
        const long double t = (a + b) / 2;
        out.parameters.push_back(span + t);
        out.ordinates.push_back(componentCoordinate(data, span, t, 1));
    }
    REQUIRE_FALSE(out.parameters.empty());
    return out;
}

RS_Vector componentPoint(const RS_SplineData& data, long double parameter) {
    const auto span = std::size_t(std::floor(parameter));
    REQUIRE(span * data.degree + data.degree < data.controlPoints.size());
    return evaluate(data, span, parameter - span);
}

void componentComplement(const RS_SplineData& source, const Trim::Result& result,
                           long double left, long double right, bool closed) {
    geometry(source, result);
    const auto spans = (source.controlPoints.size() - 1) / source.degree;
    REQUIRE(result.removed);
    CHECK_FALSE(result.removed->crossesStorageSeam);
    REQUIRE(result.fragments.size() == (closed || left == 0 ? 1u : 2u));
    // Every original span is sampled, independent of T's removed/retained ranges.
    for (std::size_t span = 0; span < spans; ++span) for (unsigned n = 0; n < 9; ++n) {
        const long double t = span + (n + .375L) / 9;
        CHECK(coverage(result, double(t)) == int(t < left || t > right));
    }
    const auto checkCut = [&](const Trim::Endpoint& endpoint, const RS_Vector& actual,
                               long double parameter) {
        REQUIRE(label(endpoint, Trim::EndLabel::CutterRoot)); REQUIRE(endpoint.rootId);
        const auto expected = componentPoint(source, parameter);
        near(actual, expected, 1e-7);
        const auto error = [](double value) { return 128 * std::numeric_limits<double>::epsilon() * std::max(1., std::abs(value)); };
        CHECK(endpoint.imageX.lo() <= expected.x + error(expected.x));
        CHECK(endpoint.imageX.hi() >= expected.x - error(expected.x));
        CHECK(endpoint.imageY.lo() <= expected.y + error(expected.y));
        CHECK(endpoint.imageY.hi() >= expected.y - error(expected.y));
    };
    const auto& first = result.fragments.front(); const auto& last = result.fragments.back();
    if (closed) {
        CHECK(first.start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(last.end.labels == unsigned(Trim::EndLabel::CutterRoot));
        checkCut(first.start, first.data.controlPoints.front(), right);
        checkCut(last.end, last.data.controlPoints.back(), left);
    } else {
        CHECK(last.end.labels == unsigned(Trim::EndLabel::SourceEnd));
        near(last.data.controlPoints.back(), source.controlPoints.back(), 0);
        if (left == 0) {
            CHECK(first.start.labels == unsigned(Trim::EndLabel::CutterRoot));
            checkCut(first.start, first.data.controlPoints.front(), right);
        } else {
            CHECK(first.start.labels == unsigned(Trim::EndLabel::SourceStart));
            near(first.data.controlPoints.front(), source.controlPoints.front(), 0);
            checkCut(first.end, first.data.controlPoints.back(), left);
            checkCut(last.start, last.data.controlPoints.front(), right);
        }
    }
}

} // namespace

TEST_CASE("Cache trim recognizes exact closed producer geometry without a DXF closed flag", tags) {
    for (bool reverse : {false, true}) {
        auto data = cache({{-2, -2}, {2, -2}, {2, 2}, {-2, 2}, {-2, -2}});
        data.m_closedFlag = false;
        if (reverse) { reversed(data); }
        const auto before = data;
        RS_Line cutter{nullptr, {0, -3}, {0, 3}};
        const auto result = Trim::prepare(data, cutter, {{2, 0}});
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 1);
        REQUIRE(result.rootCount == 2); geometry(data, result); equalData(data, before);
        CHECK(result.fragments[0].start.labels == unsigned(Trim::EndLabel::CutterRoot));
        CHECK(result.fragments[0].end.labels == unsigned(Trim::EndLabel::CutterRoot));
        for (int n = 0; n < 400; ++n) {
            const double t = (n + .375) / 100.;
            const auto point = evaluate(data, std::size_t(t), t - std::floor(t));
            CHECK(coverage(result, t) == int(point.x < 0));
        }
    }
}

TEST_CASE("Actual C-admitted two-component producer natives trim independently in both cache orders", tags) {
    for (bool reverse : {false, true}) {
        auto native = producedNativeComponents(reverse);
        const std::array<RS_SplineData, 2> before{{native[0]->getData(), native[1]->getData()}};
        std::array<std::vector<const RS_Entity*>, 2> children;
        for (unsigned k = 0; k < 2; ++k) for (const auto* child : *native[k]) { children[k].push_back(child); }
        for (unsigned k = 0; k < 2; ++k) {
            CAPTURE(reverse, k);
            const auto oracle = componentCut(before[k]);
            const bool closed = k == 1;
            if (closed) { REQUIRE(oracle.parameters.size() == 2); }
            const long double left = oracle.parameters.size() > 1 ? oracle.parameters[0] : 0;
            const long double right = oracle.parameters.size() > 1 ? oracle.parameters[1] : oracle.parameters[0];
            REQUIRE(left < right);
            const auto pick = componentPoint(before[k], (left + right) / 2);
            RS_Line cutter{nullptr, {oracle.x, oracle.lowY}, {oracle.x, oracle.highY}};
            const auto result = Trim::prepare(native[k]->getData(), cutter, {pick});
            REQUIRE(result.refusal == Trim::Refusal::None);
            CHECK(result.rootCount == oracle.parameters.size());
            for (const auto& root : result.roots) {
                CHECK(root.proof != LC_IntersectionProof::Uncertified);
                CHECK(root.worldX.contains(oracle.x));
            }
            componentComplement(before[k], result, left, right, closed);
            for (unsigned j = 0; j < 2; ++j) {
                equalData(native[j]->getData(), before[j]);
                REQUIRE(native[j]->hasEditableDefinition());
                CHECK(native[j]->definition().cacheReversed == reverse);
                std::size_t i = 0;
                for (const auto* child : *native[j]) { REQUIRE(i < children[j].size()); CHECK(child == children[j][i++]); }
                CHECK(i == children[j].size());
            }
        }
    }
}

TEST_CASE("Both actual C-admitted producer components also act as native cache cutters", tags) {
    for (bool reverse : {false, true}) {
        auto native = producedNativeComponents(reverse);
        for (unsigned k = 0; k < 2; ++k) {
            CAPTURE(reverse, k);
            const auto before = native[k]->getData();
            auto oracle = componentCut(before);
            std::sort(oracle.ordinates.begin(), oracle.ordinates.end());
            for (std::size_t i = 1; i < oracle.ordinates.size(); ++i) { REQUIRE(oracle.ordinates[i - 1] < oracle.ordinates[i]); }
            const auto target = cache({{oracle.x, oracle.lowY}, {oracle.x, oracle.highY}});
            const auto parameter = [&](long double y) { return (y - oracle.lowY) / (oracle.highY - oracle.lowY); };
            const long double left = oracle.ordinates.size() > 1 ? parameter(oracle.ordinates[0]) : 0;
            const long double right = parameter(oracle.ordinates[oracle.ordinates.size() > 1 ? 1 : 0]);
            const auto result = Trim::prepare(target, *native[k], {componentPoint(target, (left + right) / 2)});
            REQUIRE(result.refusal == Trim::Refusal::None);
            CHECK(result.rootCount == oracle.ordinates.size());
            componentComplement(target, result, left, right, false);
            equalData(native[k]->getData(), before);
            REQUIRE(native[k]->hasEditableDefinition());
        }
    }
}

namespace {
double conicAlong(double from, double to, bool reverse) {
    double value = std::fmod((reverse ? from - to : to - from), 2*pi);
    return value < 0 ? value + 2*pi : value;
}
bool angularMember(const RS_EllipseData& d, double theta) {
    if (d.angle1 == 0 && d.angle2 == 0) return true;
    return conicAlong(d.angle1, theta, d.reversed) < conicAlong(d.angle1, d.angle2, d.reversed);
}
}

TEST_CASE("Conic paired preparation retains analytic complements in either traversal without refitting", tags) {
    const auto source = cache({{-3, .5}, {3, .5}}); const auto before = source;
    for (unsigned kind = 0; kind < 4; ++kind) for (bool reverse : {false, true}) {
        std::unique_ptr<RS_Entity> cutter;
        const bool ellipse = kind >= 2, open = kind == 1 || kind == 3;
        const double ratio = ellipse ? .75 : 1.;
        const double a = open && reverse ? pi : 0, b = open && !reverse ? pi : 0;
        if (kind == 0) cutter = std::make_unique<RS_Circle>(nullptr, RS_CircleData{{0, 0}, 2});
        if (kind == 1) cutter = std::make_unique<RS_Arc>(nullptr, RS_ArcData{{0, 0}, 2, a, b, reverse});
        if (ellipse) cutter = std::make_unique<RS_Ellipse>(nullptr, RS_EllipseData{{0, 0}, {2, 0}, ratio, a, b, reverse});
        const auto result = Trim::prepareConic(source, *cutter, {{0, 2*ratio}}, Trim::Pick{{0, .5}});
        CAPTURE(kind, reverse, result.refusal);
        REQUIRE(result.refusal == Trim::Refusal::None); REQUIRE(result.fragments.size() == 2);
        REQUIRE(result.conicFragments.size() == (open ? 2u : 1u));
        geometry(before, result); equalData(source, before);
        for (const auto& fragment : result.conicFragments) {
            CHECK(fragment.data.center == RS_Vector(0, 0)); CHECK(fragment.data.majorP == RS_Vector(2, 0));
            CHECK(fragment.data.ratio == ratio); CHECK(fragment.data.reversed == (kind == 0 ? false : reverse));
            for (const auto& id : {fragment.startRoot, fragment.endRoot}) if (id) REQUIRE(*id < result.roots.size());
        }
        // Independent membership oracle: the horizontal cutter removes the
        // portion ABOVE y=.5 from the original conic, not its clicked complement.
        // No selected ranges, root labels or helper-generated cut angles define expectation.
        for (unsigned i = 0; i < 256; ++i) {
            const double theta = (i + .375) * (2*pi/256), y = 2*ratio*std::sin(theta);
            if (std::abs(y - .5) < 1e-8) continue;
            const bool original = !open || (theta > 0 && theta < pi);
            unsigned actual = 0;
            for (const auto& fragment : result.conicFragments) actual += unsigned(angularMember(fragment.data, theta));
            CHECK(actual == unsigned(original && y < .5));
        }
    }
}

TEST_CASE("Conic only preparation has no polynomial output and preserves the read only cache", tags) {
    const auto source = cache({{-3, .5}, {3, .5}}); const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 2}};
    const auto result = Trim::prepareConic(source, cutter, {{0, 2}});
    REQUIRE(result.refusal == Trim::Refusal::None); CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0);
    CHECK_FALSE(result.removed); REQUIRE(result.conicFragments.size() == 1); equalData(source, before);
    CHECK(cutter.getCenter() == RS_Vector(0, 0)); CHECK(cutter.getRadius() == 2);
}

TEST_CASE("Conic-only trim combines contacts from disconnected cache components", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {{-3, .5}, {3, .5}, {0, -1}, {0, 1}, {-3, 1}, {3, 1}, {-3, 5}, {3, 5}};
    source.weights = {1, 1, 1, 1, 1, 1, 1, 1};
    source.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 2}};

    const auto result = Trim::prepareConic(source, cutter, {{0, 2}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
        result.work.rootRecords, result.work.kernelComparisons,
        result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
        result.work.intersections.generatedItems, result.work.intersections.orderingComparisons,
        result.work.intersections.deepestPreparation, result.work.intersections.deepestPairRefinement,
        result.work.intersections.deepestOrderingRefinement, result.work.intersections.deepestRootRefinement,
        result.work.intersections.validationSegmentVisits, result.work.intersections.validationNextCalls);
    REQUIRE(result.refusal == Trim::Refusal::None);
    CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
    REQUIRE(result.roots.size() == 4);
    CHECK(result.roots[0].target.rawSpan == 0); CHECK(result.roots[1].target.rawSpan == 0);
    CHECK(result.roots[2].target.rawSpan == 2); CHECK(result.roots[3].target.rawSpan == 2);
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(cutter.getCenter() == RS_Vector(0, 0)); CHECK(cutter.getRadius() == 2);
}

TEST_CASE("Conic-only trim accounts for crossings and misses across four disconnected spans", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {
        {-3, .25}, {3, .25}, {.5, -2}, {.5, 2},
        {-3, 5}, {3, 5}, {0, 4}, {0, 6}
    };
    source.weights.assign(source.controlPoints.size(), 1.0);
    source.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 2}};
    const auto cutterBefore = cutter.getData();

    const auto result = Trim::prepareConic(source, cutter, {{0, 2}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount,
        result.work.intersections.totalBoxPairs,
        result.work.intersections.generatedLeaves,
        result.work.intersections.generatedItems);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.roots.size() == 4);
    std::array<unsigned, 4> rootsBySpan{};
    const double horizontalRoot = std::sqrt(4.0 - .25 * .25);
    const double verticalRoot = std::sqrt(4.0 - .5 * .5);
    const std::array<std::array<double, 2>, 2> expectedParameters{{
        {{(3.0 - horizontalRoot) / 6.0, (3.0 + horizontalRoot) / 6.0}},
        {{(2.0 - verticalRoot) / 4.0, (2.0 + verticalRoot) / 4.0}}
    }};
    const std::array<std::array<RS_Vector, 2>, 2> expectedPoints{{
        {{{-horizontalRoot, .25}, {horizontalRoot, .25}}},
        {{{.5, -verticalRoot}, {.5, verticalRoot}}}
    }};
    std::array<std::vector<const Trim::RootProvenance*>, 2> rootsByCrossingSpan;
    for (const auto& root : result.roots) {
        REQUIRE(root.target.rawSpan < rootsBySpan.size());
        ++rootsBySpan[root.target.rawSpan];
        CHECK(root.proof != LC_IntersectionProof::Uncertified);
        if (root.target.rawSpan < rootsByCrossingSpan.size()) {
            rootsByCrossingSpan[root.target.rawSpan].push_back(&root);
        }
    }
    CHECK(rootsBySpan == std::array<unsigned, 4>{2, 2, 0, 0});
    for (std::size_t span = 0; span < rootsByCrossingSpan.size(); ++span) {
        auto& roots = rootsByCrossingSpan[span];
        std::sort(roots.begin(), roots.end(), [](const auto* lhs, const auto* rhs) {
            return lhs->target.localParameter.lo() < rhs->target.localParameter.lo();
        });
        REQUIRE(roots.size() == 2);
        for (std::size_t i = 0; i < roots.size(); ++i) {
            CHECK(roots[i]->target.localParameter.contains(expectedParameters[span][i]));
            CHECK(roots[i]->worldX.contains(expectedPoints[span][i].x));
            CHECK(roots[i]->worldY.contains(expectedPoints[span][i].y));
        }
    }
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(cutter.getData().center == cutterBefore.center);
    CHECK(cutter.getData().radius == cutterBefore.radius);
}

TEST_CASE("Conic-only trim isolates disconnected cubic cache branches", tags) {
    RS_SplineData source{3, false};
    source.controlPoints = {
        {-3, .5}, {-1, .5}, {1, .5}, {3, .5},
        {1, -3}, {1, -1}, {1, 1}, {1, 3},
        {-3, 5}, {-1, 5}, {1, 5}, {3, 5},
        {0, 4}, {0, 14.0 / 3.0}, {0, 16.0 / 3.0}, {0, 6}
    };
    source.weights.assign(source.controlPoints.size(), 1);
    for (unsigned component = 0; component <= 4; ++component) {
        for (unsigned multiplicity = 0; multiplicity < 4; ++multiplicity) {
            source.knotslist.push_back(component);
        }
    }
    const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 2}};

    const auto result = Trim::prepareConic(source, cutter, {{0, 2}});
    REQUIRE(result.refusal == Trim::Refusal::None);
    CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
    REQUIRE(result.roots.size() == 4);
    std::array<unsigned, 2> rootsBySpan{};
    for (const auto& root : result.roots) {
        REQUIRE(root.target.rawSpan < rootsBySpan.size());
        ++rootsBySpan[root.target.rawSpan];
        if (root.target.rawSpan == 0) {
            CHECK(root.worldY.lo() <= .5); CHECK(root.worldY.hi() >= .5);
        } else {
            CHECK(root.worldX.lo() <= 1); CHECK(root.worldX.hi() >= 1);
        }
    }
    CHECK(rootsBySpan == std::array<unsigned, 2>{2, 2});
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(cutter.getCenter() == RS_Vector(0, 0)); CHECK(cutter.getRadius() == 2);
}

TEST_CASE("Conic-only trim isolates curved cubic branches with outside cache crossings", tags) {
    RS_SplineData source{3, false};
    source.controlPoints = {
        {-3, 0}, {-1, 1.5}, {1, 1.5}, {3, 0},
        {-3, 0}, {-1, -1.5}, {1, -1.5}, {3, 0}
    };
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 2}};

    const auto result = Trim::prepareConic(source, cutter, {{0, 2}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
        result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
        result.work.intersections.generatedItems);
    REQUIRE(result.refusal == Trim::Refusal::None);
    CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
    REQUIRE(result.roots.size() == 4);
    std::array<unsigned, 2> rootsBySpan{};
    for (const auto& root : result.roots) {
        REQUIRE(root.target.rawSpan < rootsBySpan.size());
        ++rootsBySpan[root.target.rawSpan];
        if (root.target.rawSpan == 0) CHECK(root.worldY.lo() > 0);
        else CHECK(root.worldY.hi() < 0);
    }
    CHECK(rootsBySpan == std::array<unsigned, 2>{2, 2});
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(cutter.getCenter() == RS_Vector(0, 0)); CHECK(cutter.getRadius() == 2);
}

TEST_CASE("Conic-only trim isolates curved cubic branches against an ellipse", tags) {
    RS_SplineData source{3, false};
    source.controlPoints = {
        {-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
        {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}
    };
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const auto before = source;
    RS_Ellipse cutter{nullptr, {{0, 0}, {2, 0}, .5, 0, 0, false}};
    const auto cutterBefore = cutter.getData();

    const auto result = Trim::prepareConic(source, cutter, {{0, 1}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
        result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
        result.work.intersections.generatedItems);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.roots.size() == 4);
    std::array<unsigned, 2> rootsBySpan{};
    for (const auto& root : result.roots) {
        REQUIRE(root.target.rawSpan < rootsBySpan.size());
        ++rootsBySpan[root.target.rawSpan];
        if (root.target.rawSpan == 0) CHECK(root.worldY.lo() > 0);
        else CHECK(root.worldY.hi() < 0);
    }
    CHECK(rootsBySpan == std::array<unsigned, 2>{2, 2});
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(cutter.getData().center == cutterBefore.center);
    CHECK(cutter.getData().majorP == cutterBefore.majorP);
    CHECK(cutter.getData().ratio == cutterBefore.ratio);
    CHECK(cutter.getData().angle1 == cutterBefore.angle1);
    CHECK(cutter.getData().angle2 == cutterBefore.angle2);
}

TEST_CASE("Conic-only trim clips curved cubic contacts to an elliptic arc", tags) {
    RS_SplineData source{3, false};
    source.controlPoints = {
        {-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
        {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}
    };
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const auto before = source;

    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        const double start = reverse ? pi : 0;
        const double finish = reverse ? 0 : pi;
        RS_Ellipse arc{nullptr, {{0, 0}, {2, 0}, .5, start, finish, reverse}};
        const auto arcBefore = arc.getData();

        const auto result = Trim::prepareConic(source, arc, {{.1, .9}});
        CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
            result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
            result.work.intersections.generatedItems);
        REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.roots.size() == 2);
        CHECK(result.roots[0].target.rawSpan == 0); CHECK(result.roots[1].target.rawSpan == 0);
        REQUIRE(result.conicFragments.size() == 2);
        const auto retained = [&](double angle) {
            unsigned count = 0;
            for (const auto& fragment : result.conicFragments)
                count += unsigned(angularMember(fragment.data, angle));
            return count;
        };
        CHECK(retained(.1) == 1);
        CHECK(retained(1.5) == 0);
        CHECK(retained(3.1) == 1);
        equalData(source, before);
        CHECK(arc.getData().center == arcBefore.center);
        CHECK(arc.getData().majorP == arcBefore.majorP);
        CHECK(arc.getData().ratio == arcBefore.ratio);
        CHECK(arc.getData().angle1 == arcBefore.angle1);
        CHECK(arc.getData().angle2 == arcBefore.angle2);
        CHECK(arc.getData().reversed == arcBefore.reversed);
    }
}

TEST_CASE("Conic-only trim preserves curved contacts in a translated rotated frame", tags) {
    const double rotation = .37, cosine = std::cos(rotation), sine = std::sin(rotation);
    const RS_Vector center{1e9, -2e9};
    const auto transform = [&](RS_Vector p) {
        return RS_Vector{center.x + cosine * p.x - sine * p.y,
                         center.y + sine * p.x + cosine * p.y};
    };
    RS_SplineData source{3, false};
    for (const RS_Vector point : std::array<RS_Vector, 8>{
            RS_Vector{-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
            {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}}) {
        source.controlPoints.push_back(transform(point));
    }
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
    const auto before = source;
    RS_Ellipse ellipse{nullptr, {center, {2 * cosine, 2 * sine}, .5, 0, 0, false}};
    const auto ellipseBefore = ellipse.getData();
    const RS_Vector pick{center.x - .5 * sine, center.y + .5 * cosine};

    const auto result = Trim::prepareConic(source, ellipse, {pick});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
        result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
        result.work.intersections.generatedItems);
    REQUIRE(result.refusal == Trim::Refusal::None);
    REQUIRE(result.roots.size() == 4);
    std::array<unsigned, 2> rootsBySpan{};
    for (const auto& root : result.roots) {
        REQUIRE(root.target.rawSpan < rootsBySpan.size());
        ++rootsBySpan[root.target.rawSpan];
    }
    CHECK(rootsBySpan == std::array<unsigned, 2>{2, 2});
    REQUIRE(result.conicFragments.size() == 1);
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    equalData(source, before);
    CHECK(ellipse.getData().center == ellipseBefore.center);
    CHECK(ellipse.getData().majorP == ellipseBefore.majorP);
    CHECK(ellipse.getData().ratio == ellipseBefore.ratio);
    CHECK(ellipse.getData().angle1 == ellipseBefore.angle1);
    CHECK(ellipse.getData().angle2 == ellipseBefore.angle2);
}

TEST_CASE("Conic-only trim scales curved disconnected geometry across magnitudes", tags) {
    const double rotation = .37, cosine = std::cos(rotation), sine = std::sin(rotation);
    for (const double scale : {1e-12, 1e-6, 1e6, 1e12}) {
        CAPTURE(scale);
        const auto transform = [&](RS_Vector p) {
            return RS_Vector{scale * (cosine * p.x - sine * p.y),
                             scale * (sine * p.x + cosine * p.y)};
        };
        RS_SplineData source{3, false};
        for (const RS_Vector point : std::array<RS_Vector, 8>{
                RS_Vector{-3, 0}, {-1, 1.0}, {1, 1.0}, {3, 0},
                {-3, 0}, {-1, -1.0}, {1, -1.0}, {3, 0}}) {
            source.controlPoints.push_back(transform(point));
        }
        source.weights.assign(source.controlPoints.size(), 1);
        source.knotslist = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
        const auto before = source;
        RS_Ellipse ellipse{nullptr, {{0, 0}, {2 * scale * cosine, 2 * scale * sine}, .5, 0, 0, false}};
        const RS_Vector pick{-scale * .5 * sine, scale * .5 * cosine};

        const auto result = Trim::prepareConic(source, ellipse, {pick});
        CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
            result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
            result.work.intersections.generatedItems);
        REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.roots.size() == 4);
        std::array<unsigned, 2> rootsBySpan{};
        for (const auto& root : result.roots) {
            REQUIRE(root.target.rawSpan < rootsBySpan.size());
            ++rootsBySpan[root.target.rawSpan];
        }
        CHECK(rootsBySpan == std::array<unsigned, 2>{2, 2});
        REQUIRE(result.conicFragments.size() == 1);
        CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
        CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
        equalData(source, before);
        CHECK(ellipse.getData().center == RS_Vector(0, 0));
        CHECK(ellipse.getData().majorP == RS_Vector(2 * scale * cosine, 2 * scale * sine));
        CHECK(ellipse.getData().ratio == .5);
    }
}

TEST_CASE("Conic-only trim refuses overlapping duplicate contacts without singleton proofs", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {{-6, 4}, {6, 4}, {4, 7}, {-1, -8}};
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 1, 1, 2, 2};
    const auto before = source;
    RS_Circle cutter{nullptr, {{0, 0}, 5}};

    const auto result = Trim::prepareConic(source, cutter, {{0, 5}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
        result.work.kernelComparisons, result.work.intersections.totalBoxPairs,
        result.work.intersections.generatedLeaves, result.work.intersections.generatedItems);
    CHECK(result.refusal == Trim::Refusal::AmbiguousRoots);
    refused(result);
    CHECK(result.rootCount == 4);
    equalData(source, before);
    CHECK(cutter.getCenter() == RS_Vector(0, 0)); CHECK(cutter.getRadius() == 5);
}

TEST_CASE("Conic-only trim certifies near-tangent degree-one circle contacts", tags) {
    using Exact = boost::multiprecision::cpp_rational;
    RS_Circle cutter{nullptr, {{0, 0}, 1}};
    for (const bool reverse : {false, true}) {
        for (const double inward : {1e-8, 1e-10, 1e-12, 1e-14}) {
            CAPTURE(reverse, inward);
            const double y = 1 - inward;
            const Exact exactY{y};
            const Exact exactOffsetSquared = 1 - exactY * exactY;
            REQUIRE(exactOffsetSquared > 0);
            auto source = cache({{-2, y}, {2, y}});
            if (reverse) reversed(source);
            const double offset = std::sqrt(exactOffsetSquared.convert_to<double>());
            REQUIRE(offset > 0);
            const auto before = source;
            const double expectedLeft = (2 - offset) / 4;
            const double expectedRight = (2 + offset) / 4;
            const auto result = Trim::prepareConic(source, cutter, {{0, -2}});
            CAPTURE(static_cast<int>(result.refusal), result.rootCount,
                    result.work.failureStage,
                    result.work.intersections.deepestPairRefinement,
                    result.work.intersections.totalBoxPairs,
                    result.work.intersections.generatedLeaves);
            if (inward == 1e-14) {
                CHECK(result.refusal == Trim::Refusal::LimitExceeded);
                CHECK(result.work.failureStage == Trim::Stage::IntersectionQuery);
                CHECK(result.rootCount == 0);
                refused(result);
                equalData(source, before);
                continue;
            }
            REQUIRE(result.refusal == Trim::Refusal::None);
            REQUIRE(result.roots.size() == 2);
            CHECK(std::abs(result.roots[0].target.localParameter.lo() - expectedLeft) < 2e-7);
            CHECK(std::abs(result.roots[1].target.localParameter.lo() - expectedRight) < 2e-7);
            REQUIRE(result.conicFragments.size() == 1);
            equalData(source, before);
        }
    }
}

TEST_CASE("Conic-only trim certifies near-tangent degree-one rotated ellipse contacts", tags) {
    using Exact = boost::multiprecision::cpp_rational;
    struct Profile {
        RS_Vector center;
        double scale;
        std::vector<double> inwardFractions;
    };
    const std::array<Profile, 3> profiles{{
        {{0, 0}, 1, {1e-8, 1e-10, 1e-12}},
        {{1e6, -2e6}, 10, {1e-8, 1e-9, 1e-10}},
        {{1e9, -2e9}, 1e3, {1e-8}}
    }};
    for (const auto& profile : profiles) {
        const RS_Vector center = profile.center;
        const double scale = profile.scale;
        const RS_Vector major{2 * scale, scale};
        for (const double ratio : {.5, 2.}) {
            RS_Ellipse cutter{nullptr, {center, major, ratio}};
            const RS_Vector minor{-major.y * ratio, major.x * ratio};
            for (const bool reverse : {false, true}) {
                for (const double inward : profile.inwardFractions) {
                    CAPTURE(center.x, center.y, scale, ratio, reverse, inward);
                    const RS_Vector base = center + minor * (1 - inward);
                    auto source = cache({base - major * 2, base + major * 2});
                    if (reverse)
                        reversed(source);
                    const auto before = source;

                    const Exact ax{major.x}, ay{major.y}, exactRatio{ratio};
                    const Exact axisSquared = ax * ax + ay * ay;
                    const auto normalized = [&](const RS_Vector& point) {
                        const Exact x = Exact{point.x} - Exact{center.x};
                        const Exact y = Exact{point.y} - Exact{center.y};
                        return std::pair<Exact, Exact>{
                            (x * ax + y * ay) / axisSquared,
                            (-x * ay + y * ax) / (axisSquared * exactRatio)};
                    };
                    const auto [u0, v0] = normalized(source.controlPoints[0]);
                    const auto [u1, v1] = normalized(source.controlPoints[1]);
                    const Exact f0 = u0 * u0 + v0 * v0 - 1;
                    const Exact f1 = u0 * u1 + v0 * v1 - 1;
                    const Exact f2 = u1 * u1 + v1 * v1 - 1;
                    const Exact quadratic = f0 - 2 * f1 + f2;
                    const Exact linear = 2 * (f1 - f0);
                    const Exact discriminant = linear * linear - 4 * quadratic * f0;
                    REQUIRE(quadratic > 0);
                    REQUIRE(discriminant > 0);
                    const double a = quadratic.convert_to<double>();
                    const double b = linear.convert_to<double>();
                    const double root = std::sqrt(discriminant.convert_to<double>());
                    std::array<double, 2> expected{
                        {(-b - root) / (2 * a), (-b + root) / (2 * a)}};
                    std::sort(expected.begin(), expected.end());

                    const auto result = Trim::prepareConic(
                        source, cutter, {cutter.getData().center - major});
                    CAPTURE(static_cast<int>(result.refusal), result.rootCount,
                            result.work.failureStage,
                            result.work.intersections.deepestPairRefinement);
                    REQUIRE(result.refusal == Trim::Refusal::None);
                    CHECK(result.work.intersections.deepestPairRefinement >= 24);
                    REQUIRE(result.roots.size() == 2);
                    CHECK(std::abs(result.roots[0].target.localParameter.lo() - expected[0]) < 2e-7);
                    CHECK(std::abs(result.roots[1].target.localParameter.lo() - expected[1]) < 2e-7);
                    REQUIRE(result.conicFragments.size() == 1);
                    equalData(source, before);
                }
            }
        }
    }
}

TEST_CASE("Conic-only trim combines disconnected contacts on an ellipse", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {{-3, .25}, {3, .25}, {.5, -2}, {.5, 2}, {-3, 5}, {3, 5}, {0, 4}, {0, 6}};
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const auto before = source;
    RS_Ellipse ellipse{nullptr, {{0, 0}, {2, 0}, .5, 0, 0, false}};
    const auto ellipseBefore = ellipse.getData();

    const auto result = Trim::prepareConic(source, ellipse, {{.1, .9}});
    CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems, result.work.intersections.totalBoxPairs,
            result.work.intersections.generatedLeaves, result.work.intersections.generatedItems);
    REQUIRE(result.refusal == Trim::Refusal::None);
    CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
    REQUIRE(result.roots.size() == 4);
    CHECK(result.roots[0].target.rawSpan == 0); CHECK(result.roots[1].target.rawSpan == 0);
    CHECK(result.roots[2].target.rawSpan == 1); CHECK(result.roots[3].target.rawSpan == 1);
    REQUIRE(result.conicFragments.size() == 1);
    CHECK_FALSE(angularMember(result.conicFragments.front().data, pi / 2));
    CHECK(angularMember(result.conicFragments.front().data, pi));
    CHECK(angularMember(result.conicFragments.front().data, 3 * pi / 2));
    equalData(source, before);
    CHECK(ellipse.getData().center == ellipseBefore.center);
    CHECK(ellipse.getData().majorP == ellipseBefore.majorP);
    CHECK(ellipse.getData().ratio == ellipseBefore.ratio);
    CHECK(ellipse.getData().angle1 == ellipseBefore.angle1);
    CHECK(ellipse.getData().angle2 == ellipseBefore.angle2);
}

TEST_CASE("Conic-only trim preserves an arc domain across disconnected components", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {{-3, .25}, {3, .25}, {.5, -2}, {.5, 2},
                            {-3, 5}, {3, 5}, {0, 4}, {0, 6}};
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const auto before = source;
    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        const double start = reverse ? pi : 0;
        const double finish = reverse ? 0 : pi;
        RS_Arc arc{nullptr, {{0, 0}, 2, start, finish, reverse}};
        const auto arcBefore = arc.getData();

        const auto result = Trim::prepareConic(source, arc, {{.1, .9}});
        CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
            result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
            result.work.intersections.generatedItems);
        REQUIRE(result.refusal == Trim::Refusal::None);
        CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
        REQUIRE(result.roots.size() == 3);
        CHECK(result.roots[0].target.rawSpan == 0); CHECK(result.roots[1].target.rawSpan == 0);
        CHECK(result.roots[2].target.rawSpan == 1);
        REQUIRE(result.conicFragments.size() == 2);
        const auto retained = [&](double angle) {
            unsigned count = 0;
            for (const auto& fragment : result.conicFragments)
                count += unsigned(angularMember(fragment.data, angle));
            return count;
        };
        CHECK(retained(.1) == 1);
        CHECK(retained(.9) == 1);
        CHECK(retained(1.5) == 0);
        CHECK(retained(3.1) == 1);
        equalData(source, before);
        CHECK(arc.getData().center == arcBefore.center);
        CHECK(arc.getData().radius == arcBefore.radius);
        CHECK(arc.getData().angle1 == arcBefore.angle1);
        CHECK(arc.getData().angle2 == arcBefore.angle2);
        CHECK(arc.getData().reversed == arcBefore.reversed);
    }
}

TEST_CASE("Conic-only trim preserves elliptic-arc domains across disconnected components", tags) {
    RS_SplineData source{1, false};
    source.controlPoints = {{-3, .25}, {3, .25}, {.5, -2}, {.5, 2},
                            {-3, 5}, {3, 5}, {0, 4}, {0, 6}};
    source.weights.assign(source.controlPoints.size(), 1);
    source.knotslist = {0, 0, 1, 1, 2, 2, 3, 3, 4, 4};
    const auto before = source;

    for (const bool reverse : {false, true}) {
        CAPTURE(reverse);
        const double start = reverse ? pi : 0;
        const double finish = reverse ? 0 : pi;
        RS_Ellipse ellipse{nullptr, {{0, 0}, {2, 0}, .5, start, finish, reverse}};
        const auto ellipseBefore = ellipse.getData();

        const auto result = Trim::prepareConic(source, ellipse, {{.1, .9}});
        CAPTURE(static_cast<int>(result.refusal), result.rootCount, result.work.kernelItems,
            result.work.intersections.totalBoxPairs, result.work.intersections.generatedLeaves,
            result.work.intersections.generatedItems);
        REQUIRE(result.refusal == Trim::Refusal::None);
        CHECK(result.fragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
        REQUIRE(result.roots.size() == 3);
        CHECK(result.roots[0].target.rawSpan == 0); CHECK(result.roots[1].target.rawSpan == 0);
        CHECK(result.roots[2].target.rawSpan == 1);
        REQUIRE(result.conicFragments.size() == 2);
        const auto retained = [&](double angle) {
            unsigned count = 0;
            for (const auto& fragment : result.conicFragments)
                count += unsigned(angularMember(fragment.data, angle));
            return count;
        };
        CHECK(retained(.1) == 1);
        CHECK(retained(.9) == 1);
        CHECK(retained(1.5) == 0);
        CHECK(retained(3.1) == 1);
        equalData(source, before);
        CHECK(ellipse.getData().center == ellipseBefore.center);
        CHECK(ellipse.getData().majorP == ellipseBefore.majorP);
        CHECK(ellipse.getData().ratio == ellipseBefore.ratio);
        CHECK(ellipse.getData().angle1 == ellipseBefore.angle1);
        CHECK(ellipse.getData().angle2 == ellipseBefore.angle2);
        CHECK(ellipse.getData().reversed == ellipseBefore.reversed);
    }
}

TEST_CASE("Conic endpoint certificates use the actual whole frame chart and refuse symmetric closest ties", tags) {
    const auto source = cache({{-6, .5}, {6, .5}}); const auto before = source;
    for (bool reverse : {false, true}) {
        RS_Ellipse ellipse{nullptr, {{0, 0}, {2, 0}, .5, 0, 0, reverse}};
        const auto frame = LC_EllipseOffsetGeometry::ReferenceFrame::create(ellipse.getData(), 0.);
        REQUIRE(frame); REQUIRE(frame->sourceSweep().whole);
        REQUIRE(frame->sourceSweep().start != ellipse.getAngle1());
        // At P=(1,0), x=4/3, y=+/-sqrt(5)/3 are two distinct global
        // closest occurrences, both with squared distance 2/3. The actual
        // pi/4 chart endpoint is NOT stationary: F=sin(theta)*(2-3*cos(theta)).
        const auto result = Trim::prepareConic(source, ellipse, {{1, 0}}, Trim::Pick{{0, .5}});
        CHECK((result.refusal == Trim::Refusal::AmbiguousPick || result.refusal == Trim::Refusal::LimitExceeded));
        CHECK(result.fragments.empty()); CHECK(result.conicFragments.empty()); CHECK(result.fragmentCount == 0);
        CHECK_FALSE(result.removed); equalData(source, before);
    }
}

TEST_CASE("Conic exact storage seam stationary roots do not turn axis clicks into unsupported positive cases", tags) {
    const auto source = cache({{-6, .5}, {6, .5}}); const auto before = source;
    for (bool rotated : {false, true}) for (bool reverse : {false, true}) {
        const RS_Vector major = rotated ? RS_Vector{2, 1} : RS_Vector{2, 0};
        RS_Ellipse ellipse{nullptr, {{1, 0}, major, .75, 0, 0, reverse}};
        const auto result = Trim::prepareConic(source, ellipse, {{1 - major.x, -major.y}}, Trim::Pick{{0, .5}});
        CAPTURE(rotated, reverse, result.refusal); REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.conicFragments.size() == 1); REQUIRE(result.fragments.size() == 2);
        for (unsigned i = 0; i < 256; ++i) {
            const double theta = (i + .375) * (2*pi/256);
            const double y = major.y*std::cos(theta) + .75*major.x*std::sin(theta);
            if (std::abs(y - .5) < 1e-8) continue;
            CHECK(angularMember(result.conicFragments.front().data, theta) == (y > .5));
        }
        equalData(source, before);
    }
}

TEST_CASE("Conic typed staging preserves rotated and exchanged axes without normalization drift", tags) {
    const auto source = cache({{-6, 0}, {6, 0}});
    for (double ratio : {.5, 2.}) {
        RS_Ellipse ellipse{nullptr, {{0, 0}, {2, 1}, ratio}};
        const auto result = Trim::prepareConic(source, ellipse, {{-ratio, 2*ratio}}, Trim::Pick{{0, 0}});
        CAPTURE(ratio, result.refusal); REQUIRE(result.refusal == Trim::Refusal::None);
        REQUIRE(result.conicFragments.size() == 1); CHECK(result.conicFragments.front().data.majorP == RS_Vector(2, 1));
        CHECK(result.conicFragments.front().data.ratio == ratio);
        for (unsigned i = 0; i < 256; ++i) {
            const double theta = (i + .375) * (2*pi/256), y = std::cos(theta) + 2*ratio*std::sin(theta);
            if (std::abs(y) < 1e-8) continue;
            CHECK(angularMember(result.conicFragments.front().data, theta) == (y < 0));
        }
    }
}

TEST_CASE("Conic paired preparation shares output and root limits and never publishes its first prepared side", tags) {
    const auto source = cache({{-3, .5}, {3, .5}}); RS_Circle cutter{nullptr, {{0, 0}, 2}};
    const auto baseline = Trim::prepareConic(source, cutter, {{0, 2}}, Trim::Pick{{0, .5}});
    REQUIRE(baseline.refusal == Trim::Refusal::None); REQUIRE(baseline.work.outputSpans > 1); REQUIRE(baseline.work.rootRecords > 1);
    for (bool roots : {false, true}) {
        Trim::Limits limits;
        if (roots) limits.maxRoots = baseline.work.rootRecords - 1;
        else limits.maxOutputSpans = baseline.work.outputSpans - 1;
        const auto result = Trim::prepareConic(source, cutter, {{0, 2}}, Trim::Pick{{0, .5}}, limits);
        REQUIRE(result.refusal == Trim::Refusal::LimitExceeded);
        CHECK(result.fragments.empty()); CHECK(result.conicFragments.empty()); CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
        CHECK(result.work.outputSpans > 0); // Native side was private, not published as partial success.
        CHECK(result.work.outputSpans <= limits.maxOutputSpans); CHECK(result.work.rootRecords <= limits.maxRoots);
    }
}

TEST_CASE("Conic ambiguous picks cancellation and tangent contacts expose neither replacement set", tags) {
    RS_Circle cutter{nullptr, {{0, 0}, 2}};
    for (unsigned defect = 0; defect < 3; ++defect) {
        const auto source = cache({{-3, defect == 2 ? 2. : .5}, {3, defect == 2 ? 2. : .5}});
        Trim::Cancellation cancellation;
        if (defect == 1) cancellation.requested = std::make_shared<std::atomic_bool>(true);
        const auto result = Trim::prepareConic(source, cutter, {{0, defect == 0 ? 0. : 2.}}, Trim::Pick{{0, .5}}, {}, cancellation);
        CHECK(result.refusal != Trim::Refusal::None); CHECK(result.fragments.empty()); CHECK(result.conicFragments.empty());
        CHECK(result.fragmentCount == 0); CHECK_FALSE(result.removed);
    }
}
