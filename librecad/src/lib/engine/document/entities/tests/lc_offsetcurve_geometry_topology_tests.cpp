/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Local topology and path selection for ellipse offset caches.

#include "lc_offsetcurve_geometry_fixture.h"

TEST_CASE("Local topology certifies linear arc-cache forward alternatives", "[lc-offsetcurve][geometry][cache-topology-local]") {
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<geo::CacheLocalTopologyResult>);
    STATIC_REQUIRE(std::is_move_constructible_v<geo::CacheLocalTopologyResult>);
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 1);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .05, budget);
    checkLocalTopologyAccepted(result, budget); checkLocalWitnessIdentities(*result.analysis);
}

TEST_CASE("Local topology certifies generated cubic arc-cache forward alternatives", "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 3);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyAccepted(result, budget); checkLocalWitnessIdentities(*result.analysis);
}

TEST_CASE("Local topology permits zero derivative at an internal knot without changing forward orientation",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .26); const auto cache = stationaryKnotArcCache(source, 1, 0, 1);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .05, budget);
    checkLocalTopologyAccepted(result, budget);
    CHECK(result.analysis->bounds().analysis->layout().spanCount() == 2);
}

TEST_CASE("Local topology preserves forward orientation when the cache is already normalized",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 3);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, 1, false), .01, budget);
    checkLocalTopologyAccepted(result, budget);
}

TEST_CASE("Cache dyadic reflection maps refined cells and rejects malformed domains",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    geo::CacheDyadicDomain whole;
    whole.span = 3; whole.parameter = LC_Interval::hull(0, 1);
    geo::CacheDyadicDomain wholeReflected;
    REQUIRE(geo::reflectCacheDyadicDomain(whole, wholeReflected));
    CHECK(wholeReflected.span == whole.span);
    CHECK(wholeReflected.depth == 0);
    CHECK(wholeReflected.index == 0);
    CHECK(wholeReflected.parameter.lo() == 0);
    CHECK(wholeReflected.parameter.hi() == 1);

    for (unsigned depth = 1; depth <= 8; ++depth) {
        const std::size_t denominator = std::size_t{1} << depth;
        for (std::size_t index = 0; index < denominator; ++index) {
            geo::CacheDyadicDomain input;
            input.span = 3; input.depth = depth; input.index = index;
            input.parameter = LC_Interval::hull(static_cast<double>(index) / denominator,
                                                 static_cast<double>(index + 1) / denominator);
            geo::CacheDyadicDomain reflected;
            REQUIRE(geo::reflectCacheDyadicDomain(input, reflected));
            CHECK(reflected.span == input.span);
            CHECK(reflected.depth == depth);
            CHECK(reflected.index == denominator - 1 - index);
            CHECK(reflected.parameter.lo() == static_cast<double>(denominator - 1 - index) / denominator);
            CHECK(reflected.parameter.hi() == static_cast<double>(denominator - index) / denominator);
            geo::CacheDyadicDomain restored;
            REQUIRE(geo::reflectCacheDyadicDomain(reflected, restored));
            CHECK(restored.span == input.span);
            CHECK(restored.depth == input.depth);
            CHECK(restored.index == input.index);
            CHECK(restored.parameter.lo() == input.parameter.lo());
            CHECK(restored.parameter.hi() == input.parameter.hi());
        }
    }
    geo::CacheDyadicDomain output;
    geo::CacheDyadicDomain invalid;
    invalid.span = 2; invalid.depth = 2; invalid.index = 4;
    invalid.parameter = LC_Interval::hull(0, 1);
    CHECK_FALSE(geo::reflectCacheDyadicDomain(invalid, output));
    CHECK(output.span == std::size_t(-1));
    CHECK_FALSE(output.parameter.isValid());
    invalid.index = 0; invalid.parameter = LC_Interval::hull(.125, .375);
    CHECK_FALSE(geo::reflectCacheDyadicDomain(invalid, output));
    CHECK(output.span == std::size_t(-1));
    CHECK_FALSE(output.parameter.isValid());

    invalid.depth = 2; invalid.parameter = LC_Interval::hull(-.25, 0);
    CHECK_FALSE(geo::reflectCacheDyadicDomain(invalid, output));
    CHECK(output.span == std::size_t(-1));
    CHECK_FALSE(output.parameter.isValid());

    invalid.depth = std::numeric_limits<double>::digits;
    invalid.index = 0;
    invalid.parameter = LC_Interval::hull(0, std::ldexp(1.0, -std::numeric_limits<double>::digits));
    CHECK_FALSE(geo::reflectCacheDyadicDomain(invalid, output));
    CHECK(output.span == std::size_t(-1));
    CHECK_FALSE(output.parameter.isValid());

    invalid.depth = std::numeric_limits<std::size_t>::digits;
    invalid.parameter = LC_Interval::hull(0, 1);
    CHECK_FALSE(geo::reflectCacheDyadicDomain(invalid, output));
    CHECK(output.span == std::size_t(-1));
    CHECK_FALSE(output.parameter.isValid());
}

TEST_CASE("Whole-circle seam uses a quarter-span chord to certify its one-sided tangent",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1);
    const auto frame = geo::ReferenceFrame::create(source, 1);
    REQUIRE(frame);
    geo::WorkBudget budget;
    const auto reference = geo::analyseReferenceComponents(source, 1, .01, budget);
    REQUIRE(reference.status == LC_IntersectionStatus::Ok);
    REQUIRE(reference.analysis);
    REQUIRE(reference.analysis->events().seam());
    REQUIRE(reference.analysis->spans().size() == 1);
    const auto& span = reference.analysis->spans().front();
    const double width = span.interior.hi() - span.interior.lo();
    const double quarter = width / 4.0;
    geo::CurveChordBounds half, firstQuarter, lastQuarter;
    REQUIRE(geo::boundReferenceChord(*frame, span.interior.lo(), span.interior.lo() + 2 * quarter, half));
    REQUIRE(geo::boundReferenceChord(*frame, span.interior.lo(), span.interior.lo() + quarter, firstQuarter));
    REQUIRE(geo::boundReferenceChord(*frame, span.interior.hi() - quarter, span.interior.hi(), lastQuarter));
    LC_CurveJetBounds startJet, endJet;
    REQUIRE(frame->boundOffsetJet(span.interior.lo(), span.interior.lo(), startJet));
    REQUIRE(frame->boundOffsetJet(span.interior.hi(), span.interior.hi(), endJet));
    const auto project = [](const LC_CurveJetBounds& jet, const geo::CurveChordBounds& chord) {
        return jet.dx * (chord.endX - chord.startX) + jet.dy * (chord.endY - chord.startY);
    };
    const auto oldStartProjection = project(startJet, half);
    const auto newStartProjection = project(startJet, firstQuarter);
    const auto newEndProjection = project(endJet, lastQuarter);
    CHECK_FALSE(oldStartProjection.lo() > 0);
    CHECK_FALSE(oldStartProjection.hi() < 0);
    CHECK(newStartProjection.lo() > 0);
    CHECK(newEndProjection.lo() > 0);
}

TEST_CASE("Local topology applies cacheReversed once to whole span order and cell endpoints",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501);
    const std::vector<double> breaks{0, .1, .3, .6, 1};
    const auto original = arcCache(source, 1, 3);
    std::array<RS_Vector, 4> remaining;
    std::copy_n(original.controlPoints.begin(), remaining.size(), remaining.begin());
    const auto split = [](const std::array<RS_Vector, 4>& points, const double t) {
        const auto lerp = [t](const RS_Vector& a, const RS_Vector& b) { return a + (b - a) * t; };
        const RS_Vector a = lerp(points[0], points[1]);
        const RS_Vector b = lerp(points[1], points[2]);
        const RS_Vector c = lerp(points[2], points[3]);
        const RS_Vector d = lerp(a, b), e = lerp(b, c);
        const RS_Vector middle = lerp(d, e);
        return std::pair<std::array<RS_Vector, 4>, std::array<RS_Vector, 4>>{
            {{points[0], a, d, middle}}, {{middle, e, c, points[3]}}};
    };
    auto cache = cacheLayoutFixture(3, breaks);
    for (std::size_t span = 0; span + 1 < breaks.size(); ++span) {
        const double relativeEnd = (breaks[span + 1] - breaks[span]) / (1.0 - breaks[span]);
        auto [piece, rest] = split(remaining, relativeEnd);
        const std::size_t first = 3 * span;
        std::copy(piece.begin(), piece.end(), cache.controlPoints.begin() + static_cast<std::ptrdiff_t>(first));
        remaining = rest;
    }
    geo::WorkBudget forwardBoundsBudget;
    const auto forwardBounds = geo::analyseCacheBounds(cache, source, 1, .0001, forwardBoundsBudget);
    CAPTURE(static_cast<int>(forwardBounds.status), forwardBounds.work.cacheSpans,
            forwardBounds.work.vertices, forwardBounds.work.distancePairs, forwardBounds.work.deepest);
    REQUIRE(forwardBounds.status == geo::CacheBoundsStatus::Ok);
    std::reverse(cache.controlPoints.begin(), cache.controlPoints.end());
    std::reverse(cache.weights.begin(), cache.weights.end());
    std::reverse(cache.knotslist.begin(), cache.knotslist.end());
    for (auto& knot : cache.knotslist) { knot = 1.0 - knot; }
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, 1, true), .0001, budget);
    checkLocalTopologyAccepted(result, budget); checkLocalWitnessIdentities(*result.analysis, .0001);
    const auto& layout = result.analysis->bounds().analysis->layout();
    REQUIRE(layout.spanCount() == breaks.size() - 1);
    std::vector<bool> sawNormalizedSpan(layout.spanCount(), false);
    bool sawRefinedCell = false;
    for (const auto& witness : result.analysis->witnesses()) {
        REQUIRE(witness.cache.span < layout.spanCount());
        CHECK(witness.normalizedSpan == layout.spanCount() - 1 - witness.cache.span);
        sawNormalizedSpan[witness.normalizedSpan] = true;
        const double denominator = std::ldexp(1.0, static_cast<int>(witness.cache.depth));
        CHECK(witness.cache.parameter.lo() == static_cast<double>(witness.cache.index) / denominator);
        CHECK(witness.cache.parameter.hi() == static_cast<double>(witness.cache.index + 1) / denominator);
        sawRefinedCell = sawRefinedCell || witness.cache.depth > 0;
    }
    CHECK(std::all_of(sawNormalizedSpan.begin(), sawNormalizedSpan.end(), [](const bool value) { return value; }));
    CHECK(sawRefinedCell);
}

TEST_CASE("Local topology refuses reversed controls when cacheReversed is absent",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 3);
    std::reverse(cache.controlPoints.begin(), cache.controlPoints.end());
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    REQUIRE(result.boundsStatus == geo::CacheBoundsStatus::Ok);
    checkLocalTopologyRefused(result, budget);
}

TEST_CASE("Local topology rejects an exact-binary folded cubic whose set image matches a short circular offset",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    auto source = basis(1000, 1, 2 * M_PI - .000004, .000004); auto cache = arcCache(source, 1, 3);
    source.center.y = -cache.controlPoints.front().y;
    cache = arcCache(source, 1, 3);
    const double x = cache.controlPoints.front().x, y0 = cache.controlPoints.front().y;
    const double dy = cache.controlPoints.back().y - y0;
    REQUIRE(y0 == 0); REQUIRE(dy > 0);
    cache.controlPoints = {{x, y0}, {x, y0 + dy}, {x, y0 - dy / 4}, {x, y0 + dy}};

    const std::array<EventRational, 4> control{{0, 1, EventRational(cache.controlPoints[2].y - y0) / EventRational(dy), 1}};
    const EventRational a = 3 * control[1];
    const EventRational b = -6 * control[1] + 3 * control[2];
    const EventRational c = 3 * control[1] - 3 * control[2] + control[3];
    const auto derivative = [&](const EventRational& t) {
        EventRational value = a;
        EventRational term = b;
        term *= t; term *= 2; value += term;
        term = c; term *= t; term *= t; term *= 3; value += term;
        return value;
    };
    const auto polynomial = [&](const EventRational& t) {
        EventRational value = a, term = b;
        value *= t;
        term *= t; term *= t; value += term;
        term = c; term *= t; term *= t; term *= t; value += term;
        return value;
    };
    const auto valueRange = [&](const EventRational& lo, const EventRational& hi) {
        EventRational lower = a, upper = a, term = b;
        lower *= lo; upper *= hi;
        term *= hi; term *= hi; lower += term;
        term = b; term *= lo; term *= lo; upper += term;
        term = c; term *= lo; term *= lo; term *= lo; lower += term;
        term = c; term *= hi; term *= hi; term *= hi; upper += term;
        return std::pair<EventRational, EventRational>{lower, upper};
    };
    CHECK(control[1] - control[0] > 0); CHECK(control[2] - control[1] < 0); CHECK(control[3] - control[2] > 0);
    const EventRational quarterNegative = EventRational{-1} / 4;
    CHECK(control[2] == quarterNegative);
    const EventRational halfSweep = EventRational{1} / 250000;
    EventRational sagittaUpper = EventRational{1001};
    sagittaUpper *= halfSweep; sagittaUpper *= halfSweep; sagittaUpper /= 2;
    const EventRational sagittaLimit = EventRational{1} / 100000000;
    CHECK(sagittaUpper < sagittaLimit);
    EventRational controlDifferenceBound = EventRational{11};
    controlDifferenceBound *= EventRational(dy); controlDifferenceBound /= 12;
    const EventRational geometryThreshold = EventRational{1} / 100;
    EventRational totalErrorBound = controlDifferenceBound;
    totalErrorBound += sagittaUpper;
    CHECK(controlDifferenceBound < geometryThreshold);
    CHECK(totalErrorBound < geometryThreshold);
    EventRational clearanceLowerBound = EventRational{1};
    clearanceLowerBound -= sagittaUpper;
    const EventRational clearanceFloor = EventRational{79} / 80;
    CHECK(clearanceLowerBound > clearanceFloor);
    CHECK(a > 0); CHECK(b < 0); CHECK(c > 0);
    const EventRational r0lo = EventRational{355} / 1000;
    const EventRational r0hi = EventRational{356} / 1000;
    const EventRational r1lo = EventRational{591} / 1000;
    const EventRational r1hi = EventRational{592} / 1000;
    CHECK(derivative(r0lo) > 0); CHECK(derivative(r0hi) < 0);
    CHECK(derivative(r1lo) < 0); CHECK(derivative(r1hi) > 0);
    const EventRational atZero = polynomial(EventRational{0});
    const EventRational atOne = polynomial(EventRational{1});
    CHECK(atZero == EventRational{0}); CHECK(atOne == EventRational{1});
    const auto bernstein = [&](const EventRational& t) {
        const EventRational u = 1 - t;
        EventRational first = u; first *= u; first *= t; first *= control[1]; first *= 3;
        EventRational second = u; second *= t; second *= t; second *= control[2]; second *= 3;
        EventRational third = t; third *= t; third *= t; third *= control[3];
        first += second; first += third;
        return first;
    };
    for (const EventRational t : {EventRational{1} / 4, EventRational{1} / 2, EventRational{3} / 4}) {
        CHECK(bernstein(t) == polynomial(t));
    }
    const auto maximumRange = valueRange(r0lo, r0hi), minimumRange = valueRange(r1lo, r1hi);
    CHECK(minimumRange.first > 0); CHECK(minimumRange.second < 1);
    CHECK(maximumRange.first > 0); CHECK(maximumRange.second < 1);

    const auto diagnosticFrame = geo::ReferenceFrame::create(source, 1);
    REQUIRE(diagnosticFrame);
    geo::WorkBudget diagnosticBudget;
    const auto diagnosticLayout = geo::inspectCacheLayout(cache, diagnosticBudget);
    REQUIRE(diagnosticLayout.status == geo::CacheLayoutStatus::Ok);
    geo::CurveChordBounds diagnosticChord;
    REQUIRE(geo::boundCacheChord(diagnosticLayout.spans.front(), *diagnosticFrame, 0, 1, diagnosticChord));
    CAPTURE(dy, diagnosticFrame->scale(), diagnosticChord.deviation.lo(), diagnosticChord.deviation.hi(),
            diagnosticChord.startY.lo(), diagnosticChord.startY.hi(), diagnosticChord.endY.lo(),
            diagnosticChord.endY.hi(), diagnosticChord.y.lo(), diagnosticChord.y.hi());

    geo::WorkBudget referenceBudget;
    const auto reference = geo::analyseReferenceComponents(source, 1, .01, referenceBudget);
    CAPTURE(static_cast<int>(reference.status), static_cast<int>(reference.reason),
            static_cast<int>(reference.eventReason), reference.work.deepest);
    REQUIRE(reference.status == LC_IntersectionStatus::Ok);
    geo::WorkBudget boundsBudget;
    const auto bounds = geo::analyseCacheBounds(cache, source, 1, .005, boundsBudget);
    CAPTURE(static_cast<int>(bounds.status), static_cast<int>(bounds.referenceStatus),
            static_cast<int>(bounds.referenceReason), bounds.referenceWork.deepest,
            bounds.work.cacheSpans, bounds.work.vertices, bounds.work.distancePairs, bounds.work.deepest);
    REQUIRE(bounds.status == geo::CacheBoundsStatus::Ok);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .005, budget);
    REQUIRE(result.boundsStatus == geo::CacheBoundsStatus::Ok);
    checkLocalTopologyRefused(result, budget);
}

TEST_CASE("Local topology rejects the rounded legacy folded-cubic discriminator",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1000, 1, 2 * M_PI - .000005, .000005); auto cache = arcCache(source, 1, 3);
    const double x = cache.controlPoints.front().x, y0 = cache.controlPoints.front().y;
    const double dy = cache.controlPoints.back().y - y0;
    cache.controlPoints = {{x, y0}, {x, y0 + (4.0 / 3.0) * dy},
                           {x, y0 - dy / 3.0}, {x, y0 + dy}};
    geo::WorkBudget boundsBudget;
    const auto bounds = geo::analyseCacheBounds(cache, source, 1, .01, boundsBudget);
    CAPTURE(static_cast<int>(bounds.status), static_cast<int>(bounds.referenceStatus),
            static_cast<int>(bounds.referenceReason), bounds.referenceWork.deepest,
            bounds.work.cacheSpans, bounds.work.vertices, bounds.work.distancePairs, bounds.work.deepest);
    REQUIRE(bounds.status == geo::CacheBoundsStatus::Ok);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyRefused(result, budget);
}

TEST_CASE("Local topology refuses a constant positive-length cache span", "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = cacheLayoutFixture(1, {0, 1});
    const auto endpoint = arcCache(source, 1, 1).controlPoints.front();
    cache.controlPoints = {endpoint, endpoint};
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), 2.5, budget);
    checkLocalTopologyRefused(result, budget);
    CHECK(result.status == geo::CacheLocalTopologyStatus::Topology);
}

TEST_CASE("Local topology pairs candidate start only with reference lower endpoint",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 3);
    const auto start = cache.controlPoints.front(), end = cache.controlPoints.back();
    cache.controlPoints = {end, start, start, end};
    geo::WorkBudget boundsBudget;
    const auto bounds = geo::analyseCacheBounds(cache, source, 1, .01, boundsBudget);
    REQUIRE(bounds.status == geo::CacheBoundsStatus::Ok);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyRefused(result, budget);
}

TEST_CASE("Local topology pairs candidate end only with reference upper endpoint",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 3);
    const auto start = cache.controlPoints.front(), end = cache.controlPoints.back();
    cache.controlPoints = {start, end, end, start};
    geo::WorkBudget boundsBudget;
    const auto bounds = geo::analyseCacheBounds(cache, source, 1, .01, boundsBudget);
    REQUIRE(bounds.status == geo::CacheBoundsStatus::Ok);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyRefused(result, budget);
}

TEST_CASE("Local topology preserves exact event-root edge occurrence node and fringe roles",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(100, .05, M_PI / 12, 7 * M_PI / 4);
    const double distance = -4, tolerance = 500;
    geo::WorkBudget referenceBudget;
    const auto prepared = geo::analyseReferenceComponents(source, distance, tolerance, referenceBudget);
    REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
    REQUIRE(prepared.analysis);
    const auto& reference = *prepared.analysis;
    const auto& events = reference.events();
    const auto validEdgeEnd = [&](const std::size_t edgeIndex, const bool start, const geo::ReferenceNodeId node) {
        if (edgeIndex >= reference.edges().size()) { return false; }
        const auto& edge = reference.edges()[edgeIndex];
        if (edge.span >= reference.spans().size()) { return false; }
        const auto& span = reference.spans()[edge.span];
        const auto occurrence = start ? span.start : span.end;
        return (start ? edge.start.value : edge.end.value) == node.value &&
            occurrence.value < events.occurrences().size() &&
            events.occurrences()[occurrence.value].role == geo::ReferenceRole::Own &&
            events.occurrences()[occurrence.value].node.value == node.value;
    };
    const auto root = std::find_if(reference.incidence().begin(), reference.incidence().end(), [&](const auto& row) {
        if (!row.trimBoundary || row.sourceStart || row.sourceEnd ||
            row.incoming.empty() == row.outgoing.empty()) { return false; }
        return std::all_of(row.incoming.begin(), row.incoming.end(), [&](const auto edge) {
                   return validEdgeEnd(edge, false, row.node);
               }) &&
            std::all_of(row.outgoing.begin(), row.outgoing.end(), [&](const auto edge) {
                   return validEdgeEnd(edge, true, row.node);
               });
    });
    REQUIRE(root != reference.incidence().end());
    const bool rootAtStart = !root->outgoing.empty();
    const auto selectedEdgeIndex = rootAtStart ? root->outgoing.front() : root->incoming.front();
    const auto& selectedEdge = reference.edges()[selectedEdgeIndex];
    const auto& selectedSpan = reference.spans()[selectedEdge.span];
    const auto& startOccurrence = events.occurrences()[selectedSpan.start.value];
    const auto& endOccurrence = events.occurrences()[selectedSpan.end.value];
    const double startParameter = startOccurrence.parameter.lo() +
        (startOccurrence.parameter.hi() - startOccurrence.parameter.lo()) / 2;
    const double endParameter = endOccurrence.parameter.lo() +
        (endOccurrence.parameter.hi() - endOccurrence.parameter.lo()) / 2;
    const auto& frame = events.providers().frame();
    LC_CurveJet startJet, endJet;
    REQUIRE(frame.offsetJet(startParameter, startJet));
    REQUIRE(frame.offsetJet(endParameter, endJet));
    const auto worldPoint = [&](const RS_Vector& local) -> std::optional<RS_Vector> {
        LC_Interval x, y;
        if (!frame.pointToWorld(local, x, y)) { return std::nullopt; }
        return RS_Vector{x.lo() + (x.hi() - x.lo()) / 2, y.lo() + (y.hi() - y.lo()) / 2};
    };
    const auto worldStart = worldPoint(startJet.point);
    const auto worldControl1 = worldPoint({startJet.point.x + (endParameter - startParameter) * startJet.first.x / 3,
                                           startJet.point.y + (endParameter - startParameter) * startJet.first.y / 3});
    const auto worldControl2 = worldPoint({endJet.point.x - (endParameter - startParameter) * endJet.first.x / 3,
                                           endJet.point.y - (endParameter - startParameter) * endJet.first.y / 3});
    const auto worldEnd = worldPoint(endJet.point);
    REQUIRE(worldStart); REQUIRE(worldControl1); REQUIRE(worldControl2); REQUIRE(worldEnd);
    auto cache = cacheLayoutFixture(3, {0, 1});
    cache.controlPoints = {*worldStart, *worldControl1, *worldControl2, *worldEnd};
    geo::WorkBudget boundsBudget;
    const auto bounds = geo::analyseCacheBounds(cache, source, distance, tolerance, boundsBudget);
    CAPTURE(bounds.status, bounds.referenceStatus, bounds.referenceReason, bounds.eventReason,
            bounds.work.vertices, bounds.work.distancePairs, bounds.work.deepest);
    REQUIRE(bounds.status == geo::CacheBoundsStatus::Ok);
    const auto selectedOccurrence = rootAtStart ? selectedSpan.start : selectedSpan.end;
    const auto selectedKind = rootAtStart ? geo::CacheWitnessKind::StartFringe : geo::CacheWitnessKind::EndFringe;
    REQUIRE(selectedOccurrence.value < events.occurrences().size());
    CHECK(events.occurrences()[selectedOccurrence.value].role == geo::ReferenceRole::Own);
    CHECK(events.occurrences()[selectedOccurrence.value].node.value == root->node.value);
    CHECK(std::any_of(bounds.analysis->witnesses().begin(), bounds.analysis->witnesses().end(), [&](const auto& witness) {
        return witness.kind == selectedKind && witness.edge == selectedEdgeIndex &&
            witness.occurrence.value == selectedOccurrence.value && witness.node.value == root->node.value &&
            witness.referenceParameter.lo() == events.occurrences()[selectedOccurrence.value].parameter.lo() &&
            witness.referenceParameter.hi() == events.occurrences()[selectedOccurrence.value].parameter.hi();
    }));
    CHECK(std::any_of(events.pairs().begin(), events.pairs().end(), [&](const auto& pair) {
        const auto nodeOf = [&](const geo::ReferenceOccurrenceId id) {
            return id.value < events.occurrences().size() ? events.occurrences()[id.value].node.value :
                std::size_t(-1);
        };
        return nodeOf(pair.first) == root->node.value || nodeOf(pair.second) == root->node.value;
    }));

    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, distance), tolerance, budget);
    CHECK(result.boundsStatus == geo::CacheBoundsStatus::Ok);
    CHECK(result.work.distancePairs > bounds.work.distancePairs);
    if (result.analysis) {
        CHECK(std::any_of(result.analysis->witnesses().begin(), result.analysis->witnesses().end(), [&](const auto& witness) {
            return witness.kind == selectedKind && witness.edge == selectedEdgeIndex &&
                witness.occurrence.value == selectedOccurrence.value && witness.node.value == root->node.value &&
                (rootAtStart ? witness.cache.parameter.lo() == 0.0 : witness.cache.parameter.hi() == 1.0);
        }));
    } else {
        CHECK((result.status == geo::CacheLocalTopologyStatus::Topology ||
               result.status == geo::CacheLocalTopologyStatus::Ambiguous ||
               result.status == geo::CacheLocalTopologyStatus::LimitExceeded));
    }
}

TEST_CASE("Local topology resolves a zero endpoint derivative from the first inward control",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 3);
    cache.controlPoints[1] = cache.controlPoints.front();
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyAccepted(result, budget); checkLocalWitnessIdentities(*result.analysis);
}

TEST_CASE("Local topology does not promote hidden cusp roots into reference alternatives",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(10, .5); const auto cache = cacheLayoutFixture(1, {0, 1});
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, -5), 1e-5, budget);
    checkLocalTopologyRefused(result, budget);
    CHECK((result.status == geo::CacheLocalTopologyStatus::BoundsRefusal ||
           result.status == geo::CacheLocalTopologyStatus::Topology));
}

TEST_CASE("Local topology is invariant under affine and narrow normalized knot domains",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 3);
    const std::array<std::array<double, 8>, 2> knotSets{{
        {{-7, -7, -7, -7, -6, -6, -6, -6}},
        {{-7, -7, -7, -7, std::nextafter(-7.0, 0.0), std::nextafter(-7.0, 0.0),
          std::nextafter(-7.0, 0.0), std::nextafter(-7.0, 0.0)}}}};
    for (const auto& knots : knotSets) {
        auto affine = cache; affine.knotslist.assign(knots.begin(), knots.end());
        geo::WorkBudget budget;
        const auto result = geo::analyseCacheTopologyLocally(affine, localTopologyDefinition(source), .01, budget);
        checkLocalTopologyAccepted(result, budget);
    }
}

TEST_CASE("Local topology stays atomic for extreme finite coordinates", "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1e300, 1, .25, .2501); const auto cache = arcCache(source, 1, 3);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkWork(result.work, budget.consumed());
    if (result.status == geo::CacheLocalTopologyStatus::Ok) {
        REQUIRE(result.analysis);
        for (const auto& witness : result.analysis->witnesses()) {
            CHECK(witness.clearanceLowerBound.isValid());
            CHECK(witness.startEndpointError.isValid()); CHECK(witness.endEndpointError.isValid());
        }
    } else {
        CHECK_FALSE(result.analysis);
    }
}

TEST_CASE("Local topology shares its exact work ledger across bounds and refinement",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 1);
    geo::WorkBudget budget;
    const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
    checkLocalTopologyAccepted(result, budget);
    CHECK(result.work.distancePairs > result.analysis->bounds().work.distancePairs);
    CHECK(result.work.vertices >= result.analysis->bounds().work.vertices);
}

TEST_CASE("Local topology exact budgets succeed and one-less pair vertex and depth budgets refuse atomically",
          "[lc-offsetcurve][geometry][cache-topology-local]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 3);
    const auto start = cache.controlPoints.front(), end = cache.controlPoints.back();
    const auto chord = end - start;
    cache.controlPoints = {start, start + chord * (7.0 / 6.0), start + chord * (23.0 / 24.0), end};
    geo::WorkBudget baseline;
    const auto complete = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, baseline);
    checkLocalTopologyAccepted(complete, baseline);
    const auto used = complete.work;
    REQUIRE(used.deepest > 1);
    LC_OffsetCheckLimits exact{used.cacheSpans, used.vertices, used.distancePairs, used.deepest};
    geo::WorkBudget exactBudget{exact};
    const auto exactResult = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, exactBudget);
    checkLocalTopologyAccepted(exactResult, exactBudget);
    for (const int resource : {1, 2, 3}) {
        CAPTURE(resource, used.cacheSpans, used.vertices, used.distancePairs, used.deepest);
        auto oneLess = exact;
        if (resource == 1 && oneLess.maxVertices > 0) { --oneLess.maxVertices; }
        if (resource == 2 && oneLess.maxDistancePairs > 0) { --oneLess.maxDistancePairs; }
        if (resource == 3 && oneLess.maxDepth > 0) { --oneLess.maxDepth; }
        geo::WorkBudget limited{oneLess};
        const auto refused = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, limited);
        checkLocalTopologyRefused(refused, limited);
        CHECK(refused.status == geo::CacheLocalTopologyStatus::LimitExceeded);
    }
    for (const int invalidLimit : {0, 1}) {
        auto limits = exact;
        if (invalidLimit == 0) { limits.maxCacheSpans = 0; }
        else { limits.maxDepth = 0; }
        geo::WorkBudget invalid{limits};
        const auto rejected = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, invalid);
        checkLocalTopologyRefused(rejected, invalid);
        CHECK(rejected.status == geo::CacheLocalTopologyStatus::InvalidInput);
    }
    for (const bool spendPair : {false, true}) {
        geo::WorkBudget spent{exact};
        const bool consumed = spendPair ? spent.consumePairs(1) : spent.consumeVertices(1);
        REQUIRE(consumed);
        const auto refused = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, spent);
        checkLocalTopologyRefused(refused, spent);
        CHECK(refused.status == geo::CacheLocalTopologyStatus::LimitExceeded);
    }
    geo::WorkBudget sticky{exact}; sticky.latchLimitExceeded();
    const auto refused = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, sticky);
    checkLocalTopologyRefused(refused, sticky);
    CHECK(refused.status == geo::CacheLocalTopologyStatus::LimitExceeded);
}

TEST_CASE("cache split atomically charges two children",
          "[lc-offsetcurve][geometry][cache-budget-accounting][cache-accounting]") {
    SECTION("the production admission operation never recreates the popped parent") {
        geo::WorkBudget candidate{LC_OffsetCheckLimits{3, 3, 7, 20}};
        REQUIRE(candidate.consumePieces(1)); REQUIRE(candidate.consumeVertices(1));
        REQUIRE(candidate.admitSubdivision(geo::SubdivisionKind::Candidate));
        checkWork(candidate.consumed(), {3, 3});
        geo::WorkBudget proof{LC_OffsetCheckLimits{1, 3, 7, 20}};
        REQUIRE(proof.consumePieces(1)); REQUIRE(proof.consumeVertices(1));
        REQUIRE(proof.admitSubdivision(geo::SubdivisionKind::Proof));
        checkWork(proof.consumed(), {1, 3});
    }
    SECTION("the bounds call site charges candidate child spans") {
        const auto source = basis(1, 1, .25, .2501);
        const auto cache = accountingBulgeCache(source);
        geo::WorkBudget budget;
        const auto result = geo::analyseCacheBounds(cache, source, 1, .01, budget);
        checkBoundsRelation(result, 1, .01);
        CHECK(result.work.cacheSpans > result.layoutWork.cacheSpans);
        CHECK(std::any_of(result.analysis->witnesses().begin(), result.analysis->witnesses().end(),
            [](const auto& witness) { return witness.cache.depth > 0; }));
    }
    SECTION("the local-topology call site charges its own candidate children") {
        const auto source = basis(1, 1, .25, .2501);
        auto cache = arcCache(source, 1, 3);
        const auto start = cache.controlPoints.front(), chord = cache.controlPoints.back() - start;
        cache.controlPoints = {start, start + chord * (7.0 / 6.0), start + chord * (23.0 / 24.0), start + chord};
        geo::WorkBudget budget;
        const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source), .01, budget);
        checkLocalTopologyAccepted(result, budget);
        const auto added = result.work.cacheSpans - result.analysis->bounds().work.cacheSpans;
        CHECK(added >= 2); CHECK(added % 2 == 0);
    }
    SECTION("critical proof-only callers cannot spend candidate spans") {
        geo::WorkBudget budget{LC_OffsetCheckLimits{1, 65536, 1u << 20, 20}};
        const auto result = geo::analyseCritical(basis(100, .5), -30, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.work.deepest > 0); CHECK(result.work.cacheSpans == 0);
    }
}

TEST_CASE("one-less split budget refuses without partial debit",
          "[lc-offsetcurve][geometry][cache-budget-accounting][cache-accounting]") {
    for (const bool shortSpans : {false, true}) {
        LC_OffsetCheckLimits limits{3, 3, 7, 20};
        if (shortSpans) { --limits.maxCacheSpans; } else { --limits.maxVertices; }
        geo::WorkBudget budget{limits};
        REQUIRE(budget.consumePieces(1)); REQUIRE(budget.consumeVertices(1));
        const auto before = budget.consumed();
        CHECK_FALSE(budget.admitSubdivision(geo::SubdivisionKind::Candidate));
        CHECK(budget.status() == geo::BudgetStatus::LimitExceeded);
        checkWork(budget.consumed(), before);
        CHECK_FALSE(budget.admitSubdivision(geo::SubdivisionKind::Proof));
        checkWork(budget.consumed(), before);
    }
    const auto maximum = std::numeric_limits<std::size_t>::max();
    geo::WorkBudget overflow{LC_OffsetCheckLimits{maximum, maximum, 7, 20}};
    REQUIRE(overflow.consumePieces(maximum - 1)); REQUIRE(overflow.consumeVertices(maximum - 2));
    const auto before = overflow.consumed();
    CHECK_FALSE(overflow.admitSubdivision(geo::SubdivisionKind::Candidate));
    checkWork(overflow.consumed(), before);
    geo::WorkBudget invalid;
    CHECK_FALSE(invalid.admitSubdivision(static_cast<geo::SubdivisionKind>(99)));
    CHECK(invalid.status() == geo::BudgetStatus::InvalidInput); checkWork(invalid.consumed(), {});

    // A real bounds refinement must stop before the last two-span admission, not after its first child.
    const auto source = basis(1, 1, .25, .2501); const auto cache = accountingBulgeCache(source);
    geo::WorkBudget baseline;
    const auto complete = geo::analyseCacheBounds(cache, source, 1, .01, baseline);
    REQUIRE(complete.status == geo::CacheBoundsStatus::Ok);
    REQUIRE(complete.work.cacheSpans > complete.layoutWork.cacheSpans);
    for (const bool shortCap : {false, true}) {
        LC_OffsetCheckLimits limits; limits.maxCacheSpans = complete.work.cacheSpans - shortCap;
        geo::WorkBudget budget{limits};
        const auto result = geo::analyseCacheBounds(cache, source, 1, .01, budget);
        CHECK(result.status == (shortCap ? geo::CacheBoundsStatus::LimitExceeded : geo::CacheBoundsStatus::Ok));
        CHECK(bool(result.analysis) == !shortCap);
        CHECK(result.work.cacheSpans == complete.work.cacheSpans - (shortCap ? 2 : 0));
        if (shortCap) {
            const auto stopped = budget.consumed();
            CHECK(geo::analyseCacheBounds(cache, source, 1, .01, budget).status == geo::CacheBoundsStatus::LimitExceeded);
            checkWork(budget.consumed(), stopped);
        }
    }
}

TEST_CASE("reference depth survives subdivision and enforces combined depth",
          "[lc-offsetcurve][geometry][cache-budget-accounting][cache-accounting]") {
    SECTION("combined admission is exact overflow-safe and sticky without observing an unentered child") {
        geo::WorkBudget budget{LC_OffsetCheckLimits{4096, 65536, 1u << 20, 7}};
        REQUIRE(budget.checkDepth(2, 5)); CHECK(budget.consumed().deepest == 7);
        const auto before = budget.consumed();
        CHECK_FALSE(budget.checkDepth(2, 6)); checkWork(budget.consumed(), before);
        CHECK_FALSE(budget.checkDepth(0, 0)); checkWork(budget.consumed(), before);
        LC_OffsetCheckLimits limits; limits.maxDepth = std::numeric_limits<unsigned>::max();
        geo::WorkBudget large{limits};
        REQUIRE(large.checkDepth(limits.maxDepth - 1, 1));
        const auto stopped = large.consumed();
        CHECK_FALSE(large.checkDepth(1, limits.maxDepth)); checkWork(large.consumed(), stopped);
    }
    SECTION("published local witnesses retain the bounds reference history in both cache orders") {
        const auto source = basis(100, .01, 0, .1);
        for (const bool reversed : {false, true}) {
            // A straight chord has a strictly forward derivative; the high-curvature
            // reference needs genuine refinement even under this coarse internal-layer tolerance.
            auto cache = arcCache(source, 1, 1);
            if (reversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
            geo::WorkBudget budget;
            const auto result = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, 1, reversed), 2, budget);
            checkLocalTopologyAccepted(result, budget);
            const auto& bounds = result.analysis->bounds();
            bool inherited = false;
            for (const auto& local : result.analysis->witnesses()) {
                CHECK(local.cache.depth <= budget.depthLimit());
                CHECK(local.referenceDepth <= budget.depthLimit() - local.cache.depth);
                CHECK(local.cache.depth + local.referenceDepth <= result.work.deepest);
                for (const auto& input : bounds.analysis->witnesses()) {
                    geo::CacheDyadicDomain domain = input.cache;
                    if (reversed) { REQUIRE(geo::reflectCacheDyadicDomain(input.cache, domain)); }
                    if (local.kind == geo::CacheWitnessKind::Interior && input.kind == local.kind && input.edge == local.edge &&
                        local.cache.span == domain.span && local.cache.parameter.lo() >= domain.parameter.lo() &&
                        local.cache.parameter.hi() <= domain.parameter.hi() &&
                        local.referenceParameter.lo() >= input.referenceParameter.lo() &&
                        local.referenceParameter.hi() <= input.referenceParameter.hi() && input.referenceDepth != 0) {
                        CHECK(local.referenceDepth >= input.referenceDepth);
                        inherited = true;
                    }
                }
            }
            CHECK(inherited);
            LC_OffsetCheckLimits limits{result.work.cacheSpans, result.work.vertices, result.work.distancePairs,
                result.work.deepest - 1, result.work.orderingComparisons};
            geo::WorkBudget limited{limits};
            const auto refused = geo::analyseCacheTopologyLocally(cache, localTopologyDefinition(source, 1, reversed), 2, limited);
            CHECK(refused.status == geo::CacheLocalTopologyStatus::LimitExceeded); CHECK_FALSE(refused.analysis);
            CHECK(refused.work.deepest <= limits.maxDepth);
        }
    }
    SECTION("a one-short combined depth refuses inside local topology after bounds succeeded") {
        const auto source = basis(100, .01, 0, .1);
        auto original = arcCache(source, 1, 3);
        const auto start = original.controlPoints.front(), chord = original.controlPoints.back() - start;
        const double epsilon = std::ldexp(1.0, -18);
        const double scale = 1.0 / 9.0 + epsilon;
        original.controlPoints[1] = start + chord / 3;
        original.controlPoints[2] = start + chord * (1.0 / 3.0 + (-2.0 / 9.0 + epsilon) / (3 * scale));
        // Its ideal scalar derivative is proportional to (t-1/3)^2+epsilon.
        // Prove positivity for the actual rounded world controls, not only the ideal polynomial.
        std::array<EventRational, 3> projected;
        const EventRational cx(chord.x), cy(chord.y);
        for (std::size_t i = 0; i < projected.size(); ++i) {
            projected[i] = 3 * ((EventRational(original.controlPoints[i + 1].x) - EventRational(original.controlPoints[i].x)) * cx +
                (EventRational(original.controlPoints[i + 1].y) - EventRational(original.controlPoints[i].y)) * cy);
        }
        const EventRational a = projected[0] - 2 * projected[1] + projected[2];
        const EventRational b = 2 * (projected[1] - projected[0]);
        REQUIRE(a > 0); REQUIRE(4 * a * projected[0] - b * b > 0);
        for (const bool reversed : {false, true}) {
            auto cache = original;
            if (reversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
            geo::WorkBudget budget;
            const auto definition = localTopologyDefinition(source, 1, reversed);
            const auto complete = geo::analyseCacheTopologyLocally(cache, definition, 2, budget);
            checkLocalTopologyAccepted(complete, budget);
            const auto& bounds = complete.analysis->bounds();
            REQUIRE(complete.work.deepest > bounds.work.deepest);
            LC_OffsetCheckLimits limits{complete.work.cacheSpans, complete.work.vertices, complete.work.distancePairs,
                complete.work.deepest - 1, complete.work.orderingComparisons};
            REQUIRE(limits.maxDepth >= bounds.work.deepest);
            geo::WorkBudget limited{limits};
            const auto refused = geo::analyseCacheTopologyLocally(cache, definition, 2, limited);
            REQUIRE(refused.boundsStatus == geo::CacheBoundsStatus::Ok);
            CHECK(refused.status == geo::CacheLocalTopologyStatus::LimitExceeded); CHECK_FALSE(refused.analysis);
            CHECK(refused.work.deepest == limits.maxDepth);
        }
    }
}

TEST_CASE("bounds dispatch and coverage advancement charge before work",
          "[lc-offsetcurve][geometry][cache-budget-accounting][cache-accounting]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 3);
    geo::WorkBudget baseline;
    const auto complete = geo::analyseCacheBounds(cache, source, 1, .01, baseline);
    REQUIRE(complete.status == geo::CacheBoundsStatus::Ok); REQUIRE(complete.analysis);
    const auto& reference = complete.analysis->reference();
    REQUIRE(reference.edges().size() == 1); REQUIRE(reference.fringes().size() == 2);
    REQUIRE(reference.events().occurrences().size() == 4); REQUIRE(complete.analysis->witnesses().size() == 3);
    for (const auto& witness : complete.analysis->witnesses()) {
        REQUIRE(witness.cache.depth == 0); REQUIRE(witness.referenceDepth == 0);
    }
    // Prepare: two fringe-index visits, one edge, two fringe fragments = five pairs.
    // Compare: one span + three (dispatch, examination) pairs. Coverage: span, advance, three witnesses.
    CHECK(complete.work.distancePairs == complete.referenceWork.distancePairs + 5 + 1 + 6 + 5);
    CHECK(complete.work.vertices == complete.referenceWork.vertices + 1 + 4 + 3 + 6);
    const std::array<std::size_t, 18> generated{{5, 5, 5, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 14, 14, 14, 14, 14}};
    for (const bool prespent : {false, true}) {
        for (std::size_t pairs = 0; pairs <= 17; ++pairs) {
            CAPTURE(prespent, pairs);
            LC_OffsetCheckLimits limits;
            limits.maxDistancePairs = complete.referenceWork.distancePairs + pairs + (prespent ? 3 : 0);
            geo::WorkBudget budget{limits};
            if (prespent) { REQUIRE(budget.consumeVertices(2)); REQUIRE(budget.consumePairs(3)); }
            const auto result = geo::analyseCacheBounds(cache, source, 1, .01, budget);
            REQUIRE(result.referenceStatus == LC_IntersectionStatus::Ok);
            CHECK(result.status == (pairs == 17 ? geo::CacheBoundsStatus::Ok : geo::CacheBoundsStatus::LimitExceeded));
            CHECK(bool(result.analysis) == (pairs == 17)); CHECK(result.work.distancePairs == limits.maxDistancePairs);
            CHECK(result.work.vertices == complete.referenceWork.vertices + generated[pairs] + (prespent ? 2 : 0));
            checkWork(result.work, budget.consumed());
            if (pairs != 17) {
                const auto stopped = budget.consumed();
                CHECK(geo::analyseCacheBounds(cache, source, 1, .01, budget).status == geo::CacheBoundsStatus::LimitExceeded);
                checkWork(budget.consumed(), stopped);
            }
        }
    }
}

TEST_CASE("cache topology accepts degree one complete path", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget;
    const auto result = publicArc(1, false, budget);
    checkPublicPath(result, budget, 1, .01);
    CHECK(result.analysis->layout().spans[0].degree == 1);
}

TEST_CASE("cache topology accepts generated cubic complete path", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .5); const RS_Ellipse ellipse{nullptr, source};
    const auto made = LC_CurveOffset::createEntities(ellipse,
        LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, 1),
        LC_CurveOffset::makeDirectOptions(ellipse, 1, 1e-4), LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(made.status == LC_CurveOffsetStatus::Ok); REQUIRE(made.entities.size() == 1);
    const auto* spline = dynamic_cast<const RS_Spline*>(made.entities[0].get()); REQUIRE(spline);
    REQUIRE(spline->getData().degree == 3);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(spline->getData(), localTopologyDefinition(source), 1e-4, budget);
    checkPublicPath(result, budget, 1, 1e-4);
}

TEST_CASE("cache topology accepts monotone cubic with stationary endpoint", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501);
    auto cache = arcCache(source, 1, 3); cache.controlPoints[1] = cache.controlPoints[0];
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    checkPublicPath(result, budget, 1, .01);
}

TEST_CASE("cache topology accepts forward cache orientation", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget; const auto result = publicArc(3, false, budget);
    checkPublicPath(result, budget, 1, .01);
}

TEST_CASE("cache topology accepts reversed cache orientation", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget; const auto result = publicArc(3, true, budget);
    checkPublicPath(result, budget, 1, .01);
    CHECK(result.analysis->pieces().front().span == 0);
}

TEST_CASE("cache topology directly asserts None reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget; const auto result = publicArc(1, false, budget);
    REQUIRE(result.reason == LC_OffsetCheckResult::Reason::None); REQUIRE(result.analysis); REQUIRE(bool(result));
    CHECK(result.span == std::size_t(-1)); checkWork(result.work, budget.consumed());
}

TEST_CASE("cache topology directly asserts InvalidInput reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 1);
    for (unsigned kind = 0; kind < 5; ++kind) {
        auto definition = localTopologyDefinition(source); double tolerance = .01;
        if (kind == 0) { tolerance = 0; }
        if (kind == 1) { tolerance = std::numeric_limits<double>::quiet_NaN(); }
        if (kind == 2) { definition.distance = -1; }
        if (kind == 3) { definition.relTolerance = 0; }
        if (kind == 4) { definition.basis.center.z = 1; }
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, definition, tolerance, budget);
        CHECK(result.reason == LC_OffsetCheckResult::Reason::InvalidInput); CHECK_FALSE(result.analysis); CHECK_FALSE(bool(result));
        checkWork(result.work, {}); checkWork(result.work, budget.consumed());
    }
}

TEST_CASE("cache topology directly asserts Layout reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 1); cache.weights[0] = .5;
    geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    CHECK(result.reason == LC_OffsetCheckResult::Reason::Layout); CHECK_FALSE(result.analysis); checkWork(result.work, budget.consumed());
}

TEST_CASE("cache topology directly asserts TooSmall reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, .01, 1);
    for (const double tolerance : {.01, .02}) {
        geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source, .01), tolerance, budget);
        CHECK(result.reason == LC_OffsetCheckResult::Reason::TooSmall); CHECK_FALSE(result.analysis);
        CHECK(result.work.cacheSpans == 1); checkWork(result.work, budget.consumed());
    }
}

TEST_CASE("cache topology directly asserts OffCurve reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 1);
    cache.controlPoints = {{100, 100}, {101, 100}};
    geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    CHECK(result.reason == LC_OffsetCheckResult::Reason::OffCurve); CHECK_FALSE(result.analysis);
    CHECK(result.span == 0); checkWork(result.work, budget.consumed());
}

TEST_CASE("cache topology directly asserts LimitExceeded reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); const auto cache = arcCache(source, 1, 1);
    LC_OffsetCheckLimits limits; limits.maxVertices = 1;
    geo::WorkBudget budget{limits}; const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    CHECK(result.reason == LC_OffsetCheckResult::Reason::LimitExceeded); CHECK_FALSE(result.analysis);
    CHECK(budget.status() == geo::BudgetStatus::LimitExceeded); checkWork(result.work, {});
}

TEST_CASE("cache topology closed metadata requires exact closure", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 1); cache.m_closedFlag = true;
    geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    CHECK(result.reason == LC_OffsetCheckResult::Reason::Topology); CHECK_FALSE(result.analysis); checkWork(result.work, budget.consumed());
}

TEST_CASE("cache topology periodic metadata requires closed metadata", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501); auto cache = arcCache(source, 1, 1); cache.m_periodicFlag = true;
    geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source), .01, budget);
    CHECK(result.reason == LC_OffsetCheckResult::Reason::Topology); CHECK_FALSE(result.analysis); checkWork(result.work, budget.consumed());
}

TEST_CASE("cache topology accepts retained seam whole source cycle", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(10, .5);
    const auto cache = materializedCache(source, 3, 1e-3);
    geo::WorkBudget budget; const auto result = geo::checkCache(cache, localTopologyDefinition(source, 3), .01, budget);
    checkPublicPath(result, budget, 3, .01);
    REQUIRE(result.analysis->closed()); REQUIRE(result.analysis->reference().events().seam());
    CHECK(std::count_if(result.analysis->joins().begin(), result.analysis->joins().end(), [](const auto& join) {
        return join.kind == geo::CachePathJoinKind::Seam;
    }) == 1);
}

TEST_CASE("cache topology aligns phase at existing knot", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    for (const bool reversed : {false, true}) {
        geo::WorkBudget budget;
        const auto result = geo::checkCache(phaseRing(false, false, reversed, true),
            localTopologyDefinition(basis(1, 1), 1, reversed), .02, budget);
        checkPublicPath(result, budget, 1, .02); checkPhaseOracle(result, false, false, true);
    }
}

TEST_CASE("cache topology aligns forward dyadic interior phase", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    for (const bool sourceReversed : {false, true}) for (const bool cacheReversed : {false, true}) {
        auto source = basis(1, 1); source.reversed = sourceReversed;
        const auto cache = phaseRing(true, sourceReversed, cacheReversed);
        REQUIRE(cache.controlPoints.front().x == 945.0 / 512); REQUIRE(cache.controlPoints.front().y == 403.0 / 512);
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source, 1, cacheReversed), .02, budget);
        checkPublicPath(result, budget, 1, .02); checkPhaseOracle(result, sourceReversed, true);
    }
}

TEST_CASE("cache topology aligns reversed dyadic interior phase", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    for (const bool sourceReversed : {false, true}) for (const bool cacheReversed : {false, true}) {
        auto source = basis(1, 1); source.reversed = sourceReversed;
        auto cache = phaseRing(true, sourceReversed, cacheReversed);
        std::reverse(cache.controlPoints.begin(), cache.controlPoints.end());
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source, 1, !cacheReversed), .02, budget);
        checkPublicPath(result, budget, 1, .02); checkPhaseOracle(result, sourceReversed, true);
    }
}

TEST_CASE("cache topology rejects missing reference tail", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto full = phaseRing(false);
    const auto prefix = cachePieces(full, 0, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(prefix, localTopologyDefinition(basis(1, 1)), .02, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology rejects repeated reference tail", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto full = phaseRing(false);
    auto cache = cacheLayoutFixture(3, {0, 1, 2, 3, 4, 5, 6, 7, 8});
    std::copy(full.controlPoints.begin(), full.controlPoints.end(), cache.controlPoints.begin());
    std::copy(full.controlPoints.begin() + 1, full.controlPoints.end(), cache.controlPoints.begin() + 13);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(basis(1, 1)), .02, budget);
    checkPublicRefusal(result, LC_OffsetCheckResult::Reason::Topology, budget); CHECK(result.span == 4);
}

TEST_CASE("cache topology rejects candidate loop and retrace", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    SECTION("exact retrace is independent of tolerance") {
        auto cache = cacheLayoutFixture(1, {0, 1, 2});
        cache.controlPoints = {{2, 0}, {2, .001}, {2, 0}};
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(basis(1, 1)), .02, budget);
        checkPublicRefusal(result, LC_OffsetCheckResult::Reason::Topology, budget); CHECK(result.span == 1);
    }
    SECTION("adjacent monotone quadratic pieces still have a transverse interior contact") {
        const auto source = basis(1, 1, .25, .2501);
        const auto baseline = arcCache(source, 1, 1);
        const auto origin = baseline.controlPoints.front();
        auto cache = cacheLayoutFixture(3, {0, 1, 2});
        // Exact degree elevations of (3t-2t^2,2t^2-t), then (1-s+2s^2,1-3s+2s^2).
        const std::array<RS_Vector, 7> net{{{0,0},{1,-1.0/3},{4.0/3,0},{1,1},
            {2.0/3,0},{1,-1.0/3},{2,0}}};
        for (std::size_t i = 0; i < net.size(); ++i) { cache.controlPoints[i] = origin + net[i] * 1e-5; }
        geo::WorkBudget budget;
        checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(source), .01, budget),
            LC_OffsetCheckResult::Reason::Topology, budget);
    }
}

TEST_CASE("cache topology accepts exact event fringe join", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(100, .5);
    const auto full = materializedCache(source, -49, 1e-3);
    for (const bool reversed : {false, true}) {
        auto cache = full;
        if (reversed) { std::reverse(cache.controlPoints.begin(), cache.controlPoints.end()); }
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source, -49, reversed), .01, budget);
        checkPublicPath(result, budget, 49, .01);
        REQUIRE(result.analysis->joins().size() == 2);
        for (const auto& join : result.analysis->joins()) {
            CHECK(join.kind == geo::CachePathJoinKind::PairEvent);
            CHECK(join.from.value != join.to.value);
        }
    }
}

TEST_CASE("cache topology accepts closed trimmed cycle", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(100, .5, 10 * M_PI / 180, 350 * M_PI / 180);
    const auto cache = materializedCache(source, -49.5, 1e-3);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(source, -49.5), .01, budget);
    checkPublicPath(result, budget, 49.5, .01);
    CHECK(result.analysis->closed()); CHECK_FALSE(result.analysis->reference().events().seam());
    CHECK(result.analysis->edges().size() == 2);
}

TEST_CASE("cache topology rejects open endpoint mismatch", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, 1.25);
    const auto cache = arcCache(basis(1, 1, .5, 1), 1, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(source), .001, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology closure metadata false false permits open and closed geometry", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    for (const bool closed : {false, true}) {
        const auto source = closed ? basis(1, 1) : basis(1, 1, .25, .2501);
        auto cache = closed ? phaseRing(false) : arcCache(source, 1, 1);
        cache.m_closedFlag = cache.m_periodicFlag = false;
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source), .02, budget);
        checkPublicPath(result, budget, 1, .02); CHECK(result.analysis->closed() == closed);
    }
}

TEST_CASE("cache topology periodic metadata does not infer derivative continuity", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = phaseRing(true);
    cache.m_closedFlag = cache.m_periodicFlag = true;
    // One-sided speeds at this exact split are unequal; periodic metadata is not a C1 proof.
    const auto first = cache.controlPoints[1] - cache.controlPoints[0];
    const auto last = cache.controlPoints.back() - cache.controlPoints[cache.controlPoints.size() - 2];
    REQUIRE(first.squared() != last.squared());
    geo::WorkBudget budget;
    checkPublicPath(geo::checkCache(cache, localTopologyDefinition(basis(1, 1)), .02, budget), budget, 1, .02);
}

TEST_CASE("cache topology directly asserts Topology reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, 1.25);
    const auto cache = arcCache(basis(1, 1, .5, 1), 1, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(source), .001, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology accepts source start terminal", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget; const auto result = publicArc(1, false, budget);
    checkPublicPath(result, budget, 1, .01);
    REQUIRE(result.analysis->startTerminal());
    CHECK(result.analysis->startTerminal()->kind == geo::ReferenceTerminalKind::SourceStart);
    CHECK(result.analysis->startTerminal()->occurrence.value == result.analysis->endpoints().front().occurrence.value);
}

TEST_CASE("cache topology accepts source end terminal", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    geo::WorkBudget budget; const auto result = publicArc(3, true, budget);
    checkPublicPath(result, budget, 1, .01);
    REQUIRE(result.analysis->endTerminal());
    CHECK(result.analysis->endTerminal()->kind == geo::ReferenceTerminalKind::SourceEnd);
    CHECK(result.analysis->endTerminal()->occurrence.value == result.analysis->endpoints().back().occurrence.value);
}

TEST_CASE("cache topology rejects through event endpoint", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1);
    const auto cache = arcCache(basis(1, 1, .25, .2501), 1, 1);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(source), .01, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology rejects arbitrary interior endpoint", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, 1.25);
    auto cache = arcCache(basis(1, 1, .5, 1.25), 1, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(source), .001, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology rejects hidden cusp endpoint", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = cacheLayoutFixture(1, {0, 1});
    cache.controlPoints = {{-0x1.8700a72e08b38p+6, -0x1.8c704c47d1742p+1},
        {-0x1.8700a72e08b38p+6, 0x1.8c704c47d1742p+1}};
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(basis(100, .05, M_PI / 12, 7 * M_PI / 4), -4),
        1e-5, budget);
    checkPublicRefusal(result, LC_OffsetCheckResult::Reason::OffCurve, budget); CHECK(result.span == 0);
}

TEST_CASE("cache topology directly asserts ReferenceUnresolved reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = cacheLayoutFixture(1, {0, 1}); cache.controlPoints = {{1, 0}, {2, 0}};
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(1, 1), -1), .01, budget),
        LC_OffsetCheckResult::Reason::ReferenceUnresolved, budget);
    CHECK(budget.status() == geo::BudgetStatus::Ok);
}

TEST_CASE("cache topology refuses unresolved cut correspondence", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = cacheLayoutFixture(1, {0, 1, 2, 3, 4});
    cache.controlPoints = {{0,0},{.1,-.1},{.2,0},{.1,.1},{0,0}};
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(1, 1), -.5), .49, budget),
        LC_OffsetCheckResult::Reason::Ambiguous, budget);
    CHECK(budget.status() == geo::BudgetStatus::Ok);
}

TEST_CASE("cache topology directly asserts Ambiguous reason", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = cacheLayoutFixture(1, {0, 1, 2, 3, 4});
    cache.controlPoints = {{0,0},{.1,-.1},{.2,0},{.1,.1},{0,0}};
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(1, 1), -.5), .49, budget),
        LC_OffsetCheckResult::Reason::Ambiguous, budget);
}

TEST_CASE("cache topology attributes original spans deterministically", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(1, 1, .25, .2501);
    const auto full = arcCache(source, 1, 1);
    auto cache = cacheLayoutFixture(1, {0, 1, 2});
    cache.controlPoints = {full.controlPoints[0], full.controlPoints[1], full.controlPoints[0]};
    for (const bool reversed : {false, true}) {
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source, 1, reversed), .01, budget);
        checkPublicRefusal(result, LC_OffsetCheckResult::Reason::Topology, budget);
        CHECK(result.span == 1); // original raw order, not normalized traversal order
    }
}

TEST_CASE("cache topology canonicalizes nearby same edge cut frontiers", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    for (const bool reversed : {false, true}) {
        geo::WorkBudget aBudget, bBudget;
        auto split = phaseRing(true, false, reversed);
        auto nearby = phaseRing(true, false, reversed, false, .25 + 0x1p-12);
        const auto definition = localTopologyDefinition(basis(1, 1), 1, reversed);
        const auto a = geo::checkCache(split, definition, .02, aBudget);
        const auto b = geo::checkCache(nearby, definition, .02, bBudget);
        checkPublicPath(a, aBudget, 1, .02); checkPublicPath(b, bBudget, 1, .02);
        CHECK(a.analysis->edges() == b.analysis->edges());
        REQUIRE(a.analysis->joins().size() == 1); REQUIRE(b.analysis->joins().size() == 1);
        CHECK(a.analysis->joins()[0].from.value == b.analysis->joins()[0].from.value);
        CHECK(a.analysis->joins()[0].to.value == b.analysis->joins()[0].to.value);
        REQUIRE(a.analysis->cut()); REQUIRE(b.analysis->cut());
        REQUIRE_FALSE(a.analysis->cut()->transition); REQUIRE_FALSE(b.analysis->cut()->transition);
        const auto& p = a.analysis->cut()->referenceParameter;
        const auto& q = b.analysis->cut()->referenceParameter;
        CHECK(p.hi() < q.lo()); CHECK(q.hi() - p.lo() < .01);
    }
}

TEST_CASE("cache topology admits deterministic 64 span cycle", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto base = phaseRing(false);
    geo::WorkBudget layoutBudget;
    const auto layout = geo::inspectCacheLayout(base, layoutBudget);
    REQUIRE(layout.status == geo::CacheLayoutStatus::Ok);
    std::vector<std::array<RS_Vector, 4>> nets;
    for (const auto& span : layout.spans) { nets.push_back(span.controls); }
    for (unsigned level = 0; level < 4; ++level) {
        std::vector<std::array<RS_Vector, 4>> children;
        for (auto net : nets) {
            std::array<RS_Vector, 4> left, right; left[0] = net[0]; right[3] = net[3];
            for (unsigned row = 1; row <= 3; ++row) {
                for (unsigned i = 0; i <= 3 - row; ++i) { net[i] = (net[i] + net[i+1]) * .5; }
                left[row] = net[0]; right[3-row] = net[3-row];
            }
            children.push_back(left); children.push_back(right);
        }
        nets = std::move(children);
    }
    REQUIRE(nets.size() == 64);
    std::vector<double> knots; for (unsigned i = 0; i <= 64; ++i) { knots.push_back(double(i)); }
    auto cache = cacheLayoutFixture(3, knots);
    for (std::size_t i = 0; i < nets.size(); ++i) {
        for (unsigned j = 0; j <= 3; ++j) { cache.controlPoints[3*i+j] = nets[i][j]; }
    }
    geo::WorkBudget aBudget, bBudget;
    const auto a = geo::checkCache(cache, localTopologyDefinition(basis(1, 1)), .02, aBudget);
    const auto b = geo::checkCache(cache, localTopologyDefinition(basis(1, 1)), .02, bBudget);
    checkPublicPath(a, aBudget, 1, .02); checkPublicPath(b, bBudget, 1, .02);
    CHECK(a.work.cacheSpans >= 64); checkWork(a.work, b.work);
    CHECK(a.analysis->pieces().size() == b.analysis->pieces().size());
}

TEST_CASE("cache topology follows source continuation without hidden interval", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto source = basis(100, .5, 2.6, 3.6);
    const auto cache = materializedCache(source, -25, 1e-3);
    geo::WorkBudget diagnosticBudget;
    const auto diagnostic = geo::analyseReferenceComponents(source, -25, .01, diagnosticBudget);
    CAPTURE(diagnostic.status, diagnostic.reason, diagnostic.eventReason, diagnostic.work.distancePairs,
        diagnostic.work.vertices, diagnostic.work.deepest);
    REQUIRE(diagnostic.status == LC_IntersectionStatus::Ok); REQUIRE(diagnostic.analysis);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(source, -25), .01, budget);
    checkPublicPath(result, budget, 25, .01);
    REQUIRE(std::any_of(result.analysis->joins().begin(), result.analysis->joins().end(), [](const auto& join) {
        return join.kind == geo::CachePathJoinKind::SourceContinuation && join.from.value == join.to.value;
    }));
    for (const auto& join : result.analysis->joins()) {
        if (join.kind != geo::CachePathJoinKind::SourceContinuation) { continue; }
        CHECK_FALSE(result.analysis->reference().terminal(join.incoming, geo::ReferenceEdgeSide::End));
        CHECK_FALSE(result.analysis->reference().terminal(join.outgoing, geo::ReferenceEdgeSide::Start));
    }
}

TEST_CASE("cache topology selects separate paths from two component producer", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto caches = twoComponentCaches();
    const auto definition = localTopologyDefinition(basis(100, .05, M_PI / 12, 7 * M_PI / 4), -4);
    for (unsigned i = 0; i < 2; ++i) {
        geo::WorkBudget budget;
        const auto result = geo::checkCache(caches[i], definition, .001, budget);
        checkPublicPath(result, budget, 4, .001);
        CHECK(result.analysis->closed() == (i == 1));
        CHECK(result.analysis->edges().size() == (i == 0 ? 1 : 2));
        CHECK(result.analysis->reference().edges().size() == 3);
    }
}

TEST_CASE("cache topology accepts pair trim without retained continuation", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto cache = twoComponentCaches()[0];
    const auto source = basis(100, .05, M_PI / 12, 7 * M_PI / 4);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(source, -4), .001, budget);
    checkPublicPath(result, budget, 4, .001);
    REQUIRE(result.analysis->endTerminal());
    const auto& terminal = *result.analysis->endTerminal();
    CHECK(terminal.kind == geo::ReferenceTerminalKind::PairTrim);
    CHECK(result.analysis->reference().events().occurrences()[terminal.partner.value].role == geo::ReferenceRole::EndCutter);
    CHECK(result.analysis->reference().occurrenceIncidence()[terminal.occurrence.value].outgoing == noTerminal);
}

TEST_CASE("cache topology rejects wrong paired terminal orientation", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    auto cache = twoComponentCaches()[0];
    std::reverse(cache.controlPoints.begin(), cache.controlPoints.end());
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(100, .05, M_PI / 12, 7 * M_PI / 4), -4), .001, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology rejects G2 upper lens E0 only path", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto cache = upperLensCache();
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(100, .5), -49), .01, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
    const auto reference = terminalGraph(basis(100, .5), -49);
    REQUIRE(reference.analysis->edges().size() == 2);
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK_FALSE(reference.analysis->terminal(i, geo::ReferenceEdgeSide::Start));
        CHECK_FALSE(reference.analysis->terminal(i, geo::ReferenceEdgeSide::End));
    }
}

TEST_CASE("Public cache search proves a non-nearest certified start cut in every directed cache order",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    for (const bool sourceReversed : {false,true}) for (const bool cacheReversed : {false,true}) {
        auto source = basis(1,1); source.reversed = sourceReversed;
        const auto cache = nonNearestCutCache(sourceReversed, cacheReversed);
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache, localTopologyDefinition(source, 3, cacheReversed), 2.5, budget);
        checkPublicPath(result, budget, 3, 2.5); checkStartCutInventory(*result.analysis, 2.5);
        const auto& proof = *result.analysis; const auto& stats = proof.searchStats();
        REQUIRE(stats.selectedCut != stats.nearestCut);
        const auto& nearest = proof.startCuts()[stats.nearestCut];
        REQUIRE_FALSE(nearest.transition); CHECK(proof.startCutPieces(stats.nearestCut).empty());
        // Reference circle radius 4: nearest radial foot is (4,0), distance
        // 15/4 from P=(1/4,0). Its north/south phase axis is perpendicular to
        // BOTH nonzero horizontal cache seam derivatives, so that cut refuses.
        // A farther exact seam or upper/lower transverse cut still proves one lap.
        const auto& frame = proof.reference().events().providers().frame();
        const Quad pi = boost::math::constants::pi<Quad>();
        const Quad angle = sourceReversed ? Quad(0) : 2*pi;
        const Quad parameter = (angle - Quad(frame.sourceSweep().start)) * Quad(frame.parameterEnd()) /
            (sourceReversed ? -2*pi : 2*pi);
        checkEnclosure(nearest.referenceParameter, parameter);
        CHECK(nearest.axisX.lo() == 0); CHECK(nearest.axisX.hi() == 0);
        CHECK(proof.startCuts()[stats.selectedCut].geometryError.hi() > nearest.geometryError.lo());
        CHECK(stats.acceptedRoutes == 1); // never count equivalent cuts as another cycle
    }
}

TEST_CASE("Public cache search retains exhaustive cut covers and independent equivalent full laps",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    for (const bool reversed : {false,true}) {
        geo::WorkBudget budget;
        const auto result = geo::checkCache(phaseRing(true, false, reversed),
            localTopologyDefinition(basis(1,1), 1, reversed), .02, budget);
        checkPublicPath(result, budget, 1, .02); checkPhaseOracle(result, false, true);
        checkStartCutInventory(*result.analysis, .02);
        REQUIRE(result.analysis->searchStats().cutsProved >= 2);
        std::size_t proved = 0;
        for (std::size_t i = 0; i < result.analysis->startCuts().size(); ++i) {
            if (!result.analysis->startCutPieces(i).empty()) { ++proved; }
        }
        CHECK(proved == result.analysis->searchStats().cutsProved);
        CHECK(result.analysis->searchStats().acceptedRoutes == 1);
    }
}

TEST_CASE("Public root-straddling inventory cannot borrow an earlier node lap",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    // The exact band is 1. This distance enclosure contains 1 but lies above
    // the outward threshold's lower endpoint: that is NOT negative evidence.
    const auto band = LC_Interval::point(2)*LC_Interval::point(.5)/LC_Interval::point(1);
    const auto gray = LC_Interval::hull(std::nextafter(1.,0.),std::nextafter(1.,2.));
    CHECK(Quad(gray.lo()) < Quad(1)); CHECK(Quad(gray.hi()) > Quad(1));
    CHECK(gray.lo() > band.lo()); CHECK_FALSE(gray.lo() > band.hi());
    const auto source = basis(1,1); const auto cache = nonNearestCutCache();
    const auto definition = localTopologyDefinition(source,3);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, definition, 2.5, budget);
    checkPublicPath(result, budget, 3, 2.5); checkStartCutInventory(*result.analysis, 2.5);
    const auto& proof = *result.analysis;
    const auto& frame = proof.reference().events().providers().frame();
    const auto selected = proof.searchStats().selectedCut;
    REQUIRE(proof.startCuts()[selected].transition);
    const auto earlier = proof.startCutLapAdmission(selected); REQUIRE(earlier);

    // On the FIRST quarter of the stored whole chart, west projection has
    // opposite endpoint signs and strictly positive derivative. Its actual
    // interior root is theta=acos(1/16), not the retained theta=pi/4 node.
    const double a = 0, b = frame.parameterEnd()/4;
    LC_CurveJetBounds first, last;
    REQUIRE(frame.boundOffsetJet(a,a,first)); REQUIRE(frame.boundOffsetJet(b,b,last));
    LC_Interval px, py; REQUIRE(frame.pointToFrame(cache.controlPoints.front(),px,py));
    CHECK((px-first.x).hi() < 0); CHECK((px-last.x).lo() > 0);
    LC_Interval derivative;
    REQUIRE(proof.reference().events().providers().boundOwnProjectedDerivative(
        a,b,LC_Interval::point(-1),LC_Interval::point(0),derivative));
    REQUIRE(derivative.lo() > 0);
    const Quad pi = boost::math::constants::pi<Quad>();
    const Quad expected = (acos(Quad(1)/16)-Quad(frame.sourceSweep().start))*
        Quad(frame.parameterEnd())/(2*pi);
    std::size_t target = std::size_t(-1), matches = 0;
    for (std::size_t i = 0; i < proof.startCuts().size(); ++i) {
        const auto& cut = proof.startCuts()[i];
        if (!cut.transition && cut.axisX.hi() < 0 && cut.axisY.lo() == 0 && cut.axisY.hi() == 0 &&
            Quad(cut.referenceParameter.lo()) <= expected && expected <= Quad(cut.referenceParameter.hi())) {
            target = i; ++matches;
        }
    }
    REQUIRE(matches == 1); REQUIRE(target != selected);
    REQUIRE_FALSE(proof.startCutPieces(target).empty());
    CHECK(proof.startCutExclusion(target).kind == geo::CacheStartCutExclusionKind::None);
    const auto admission = proof.startCutLapAdmission(target); REQUIRE(admission);
    REQUIRE(admission->vertices > earlier->vertices);

    // Leave exactly the actually entered prefix up to this root's own lap.
    // A successful earlier node packet MUST NOT make this incomplete run None.
    LC_OffsetCheckLimits limits; limits.maxVertices = admission->vertices;
    geo::WorkBudget limited{limits};
    const auto refused = geo::checkCache(cache,definition,2.5,limited);
    CHECK(refused.reason == LC_OffsetCheckResult::Reason::LimitExceeded); CHECK_FALSE(refused.analysis);
    CHECK(refused.work.vertices <= admission->vertices); checkWork(refused.work,limited.consumed());
    const auto retry = geo::checkCache(cache,definition,2.5,limited);
    CHECK(retry.reason == LC_OffsetCheckResult::Reason::LimitExceeded); CHECK_FALSE(retry.analysis);
    checkWork(retry.work,refused.work);
}

TEST_CASE("Public curved endpoint cut receives an own lap despite negative leading tangent dot",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    using Net = std::array<RS_Vector,4>;
    const RS_Vector p{3,2.5};
    // eps=1/4 times (1,0),(1,3),(1,3) derivative controls. The
    // finite first chord is parallel to A=(1,2), NOT the leading (1,0).
    const std::array<Net,6> nets{{
        Net{{p,{3.25,2.5},{3.5,3.25},{3.75,4}}},
        Net{{{3.75,4},{3.75,4},{-4,0},{-4,0}}},
        Net{{{-4,0},{-4,0},{0,-4},{0,-4}}},
        Net{{{0,-4},{0,-4},{4,0},{4,0}}},
        Net{{{4,0},{4,0},{3.75,1.5},{3.75,1.5}}},
        Net{{{3.75,1.5},{3.75,1.5},p,p}}
    }};
    auto cache = cacheLayoutFixture(3,{0,1,2,3,4,5,6});
    for (std::size_t k = 0; k < nets.size(); ++k) for (std::size_t j = 0; j <= 3; ++j) {
        cache.controlPoints[3*k+j] = nets[k][j];
    }
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache,localTopologyDefinition(basis(1,1),3),2.5,budget);
    checkPublicPath(result,budget,3,2.5); checkStartCutInventory(*result.analysis,2.5);
    const auto& proof = *result.analysis;
    const auto nearest = proof.searchStats().nearestCut;
    const auto& cut = proof.startCuts()[nearest]; REQUIRE_FALSE(cut.transition);
    const auto& frame = proof.reference().events().providers().frame();
    std::array<geo::CacheBezierPoint,4> derivatives; std::size_t degree = 0;
    REQUIRE(geo::boundCacheDerivativeControls(proof.layout().spans.front(),frame,0,1,derivatives,degree));
    for (std::size_t j = 0; j <= degree; ++j) {
        CHECK((derivatives[j].x+LC_Interval::point(2)*derivatives[j].y).lo() > 0);
    }
    LC_CurveJetBounds root;
    REQUIRE(frame.boundOffsetJet(cut.referenceParameter.lo(),cut.referenceParameter.hi(),root));
    CHECK((root.dx*derivatives[0].x+root.dy*derivatives[0].y).hi() < 0);
    CHECK((root.dx+LC_Interval::point(2)*root.dy).lo() > 0);
    REQUIRE_FALSE(proof.startCutPieces(nearest).empty());
    CHECK(proof.startCutLapAdmission(nearest).has_value());
    CHECK(proof.startCutExclusion(nearest).kind == geo::CacheStartCutExclusionKind::None);
    // The issued root precedes the retained seam. Both sides of that seam
    // must use the SAME nonempty interior candidate frontier, not cache u=0.
    const auto& referenceSpan = proof.reference().spans()[proof.reference().edges()[cut.edge].span];
    std::optional<double> incomingSeam, outgoingSeam;
    for (const auto& piece : proof.startCutPieces(nearest)) {
        if (piece.edge != cut.edge || piece.normalizedSpan != 0) { continue; }
        if (piece.referenceParameter.hi() == referenceSpan.interior.hi()) {
            REQUIRE_FALSE(incomingSeam); incomingSeam = piece.candidateParameter.hi();
        }
        if (piece.referenceParameter.lo() == referenceSpan.interior.lo()) {
            REQUIRE_FALSE(outgoingSeam); outgoingSeam = piece.candidateParameter.lo();
        }
    }
    REQUIRE(incomingSeam); REQUIRE(outgoingSeam);
    CHECK(*incomingSeam > 0); CHECK(*incomingSeam < 1);
    CHECK(*incomingSeam == *outgoingSeam);
}

TEST_CASE("Public circle support exclusion keeps world axes under rotated translated source bases",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    for (const bool sourceReversed : {false,true}) for (const bool cacheReversed : {false,true}) {
        RS_EllipseData source{{16,-32},{3,4},1,0,0,sourceReversed}; // exact radius 5, rotated basis
        auto cache = nonNearestCutCache(sourceReversed,cacheReversed);
        for (auto& point : cache.controlPoints) { point = {16+5*point.x,-32+5*point.y}; }
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache,localTopologyDefinition(source,15,cacheReversed),12.5,budget);
        checkPublicPath(result,budget,15,12.5); checkStartCutInventory(*result.analysis,12.5);
        const auto& proof = *result.analysis;
        const auto& frame = proof.reference().events().providers().frame();
        LC_Interval x,y; REQUIRE(frame.pointToFrame({21,-32},x,y));
        checkEnclosure(x,Quad(5)/Quad(frame.scale())); checkEnclosure(y,Quad(0));
        CHECK(x.lo() > 0); CHECK(y.width() < std::numeric_limits<double>::epsilon());
        const auto nearest = proof.searchStats().nearestCut;
        const auto& cut = proof.startCuts()[nearest]; REQUIRE_FALSE(cut.transition);
        const auto evidence = proof.startCutExclusion(nearest);
        REQUIRE(evidence.kind == geo::CacheStartCutExclusionKind::CircleSupport);
        CHECK(evidence.centre.x == 16); CHECK(evidence.centre.y == -32);
        CHECK(evidence.point.x == 17.25); CHECK(evidence.point.y == -32);
        CHECK(cut.axisX.lo() == 0); CHECK(cut.axisX.hi() == 0);
        CHECK(evidence.bound.lo() > 0); CHECK(proof.startCutPieces(nearest).empty());
        CHECK_FALSE(proof.startCutLapAdmission(nearest));
        CHECK(proof.searchStats().acceptedRoutes == 1);
    }
}

TEST_CASE("Public nonaxis radial support retains an exactly orthogonal unnormalized circle axis",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    // Independently show why the old blanket normalization cannot confer an
    // exact support-plane credential, even for a dyadic 3-4-5 direction.
    const double length = std::hypot(-1,.75);
    const Quad normalizedDot = Quad(.75)*Quad(-1/length)+Quad(.75/length);
    CHECK(normalizedDot == -Quad(0x1p-54));
    for (const bool sourceReversed : {false,true}) for (const bool cacheReversed : {false,true}) {
        RS_EllipseData source{{16,-32},{3,4},1,0,0,sourceReversed};
        auto cache = nonNearestCutCache(sourceReversed,cacheReversed);
        // Exact dyadic similarity [[3,-4],[4,3]], not a rounded trig rotation.
        // Rotate BOTH geometry and cache: P-centre=(.75,1), not a world axis.
        for (auto& point : cache.controlPoints) {
            const double x = point.x, y = point.y;
            point = {16+3*x-4*y,-32+4*x+3*y};
        }
        geo::WorkBudget budget;
        const auto result = geo::checkCache(cache,localTopologyDefinition(source,15,cacheReversed),12.5,budget);
        checkPublicPath(result,budget,15,12.5); checkStartCutInventory(*result.analysis,12.5);
        const auto& proof = *result.analysis;
        const auto& frame = proof.reference().events().providers().frame();
        const auto nearest = proof.searchStats().nearestCut;
        const auto& cut = proof.startCuts()[nearest]; REQUIRE_FALSE(cut.transition);
        const auto evidence = proof.startCutExclusion(nearest);
        REQUIRE(evidence.kind == geo::CacheStartCutExclusionKind::CircleSupport);
        CHECK(evidence.point.x == 16.75); CHECK(evidence.point.y == -31);
        const double direction = sourceReversed ? -1 : 1;
        CHECK(cut.axisX.lo() == -direction/frame.scale());
        CHECK(cut.axisX.hi() == cut.axisX.lo());
        CHECK(cut.axisY.lo() == direction*.75/frame.scale());
        CHECK(cut.axisY.hi() == cut.axisY.lo());
        CHECK(Quad(.75)*Quad(cut.axisX.lo())+Quad(cut.axisY.lo()) == 0);
        CHECK(evidence.bound.lo() > 0);
        CHECK(proof.startCutPieces(nearest).empty()); CHECK_FALSE(proof.startCutLapAdmission(nearest));
        CHECK(proof.searchStats().acceptedRoutes == 1);
    }
}

TEST_CASE("Source projection bounds tighten rotated cancellation only with a monotone sinusoid proof",
          "[lc-offsetcurve][geometry][source-projection-tightening]") {
    RS_EllipseData source{{16,-32},{3,4},1,0,0,false};
    auto frame = geo::ReferenceFrame::create(source,15); REQUIRE(frame);
    LC_CurveJetBounds jet; LC_Interval tight;
    REQUIRE(frame->boundSourceJet(2.125,2.35,jet));
    const auto independentXY = LC_Interval::point(-3)*jet.dx+LC_Interval::point(-4)*jet.dy;
    REQUIRE(independentXY.lo() < 0);
    REQUIRE(frame->boundSourceProjectedDerivative(2.125,2.35,LC_Interval::point(-3),LC_Interval::point(-4),tight));
    CHECK(tight.lo() > 0); // same true projection, not a clipped negative bound
    for (unsigned k = 0; k <= 16; ++k) {
        const double t = 2.125+(2.35-2.125)*double(k)/16;
        const auto oracle = referenceOracle(source,*frame,15,t,false);
        checkEnclosure(tight,-3*oracle[2]-4*oracle[3]);
    }
    source.reversed = true; frame = geo::ReferenceFrame::create(source,15); REQUIRE(frame);
    REQUIRE(frame->boundSourceJet(.3125,.625,jet));
    const auto naive = -jet.dx; // world-X projection: no X/Y dependency to remove
    REQUIRE(frame->boundSourceProjectedDerivative(.3125,.625,LC_Interval::point(-1),LC_Interval::point(0),tight));
    CHECK(tight.hi() < 0); CHECK(tight.width() < naive.width()); // endpoint tightening itself is exercised
    for (unsigned k = 0; k <= 16; ++k) {
        const double t = .3125+(.625-.3125)*double(k)/16;
        checkEnclosure(tight,-referenceOracle(source,*frame,15,t,false)[2]);
    }
    const auto ax = LC_Interval::hull(-1,-.5), ay = LC_Interval::hull(0,.25);
    REQUIRE(frame->boundSourceProjectedDerivative(.1,.2,ax,ay,tight));
    for (unsigned k = 0; k <= 8; ++k) for (const double x : {-1.,-.5}) for (const double y : {0.,.25}) {
        const auto oracle = referenceOracle(source,*frame,15,.1+.1*double(k)/8,false);
        checkEnclosure(tight,Quad(x)*oracle[2]+Quad(y)*oracle[3]);
    }
    REQUIRE(frame->boundSourceProjectedDerivative(0,frame->parameterEnd(),LC_Interval::point(-1),LC_Interval::point(0),tight));
    CHECK(tight.lo() < 0); CHECK(tight.hi() > 0); // equal whole-turn endpoints MUST NOT collapse its range
    CHECK_FALSE(frame->boundSourceProjectedDerivative(.2,.1,ax,ay,tight)); CHECK_FALSE(tight.isValid());
}

TEST_CASE("Source position projection tightens a monotone ellipse coordinate",
          "[lc-offsetcurve][geometry][source-position-projection]") {
    RS_EllipseData source{{16,-32},{3,4},1,2.125,2.35,false};
    auto frame = geo::ReferenceFrame::create(source,0); REQUIRE(frame);
    LC_CurveJetBounds jet;
    REQUIRE(frame->boundSourceJet(0,frame->parameterEnd(),jet));
    const auto naive = LC_Interval::point(-3)*jet.x+LC_Interval::point(-4)*jet.y;
    LC_Interval tight;
    REQUIRE(frame->boundSourceProjectedPosition(0,frame->parameterEnd(),
        LC_Interval::point(-3),LC_Interval::point(-4),tight));
    CHECK(tight.width() < naive.width());
    for (unsigned k = 0; k <= 32; ++k) {
        const double t = frame->parameterEnd()*double(k)/32;
        const auto oracle = referenceOracle(source,*frame,0,t,false);
        checkEnclosure(tight,-3*oracle[0]-4*oracle[1]);
    }
    const auto axisX = LC_Interval::hull(-3,-2.5);
    const auto axisY = LC_Interval::hull(-4,-3.5);
    REQUIRE(frame->boundSourceProjectedPosition(0,frame->parameterEnd(),axisX,axisY,tight));
    for (unsigned k = 0; k <= 16; ++k) {
        const double t = frame->parameterEnd()*double(k)/16;
        const auto oracle = referenceOracle(source,*frame,0,t,false);
        for (const double x : {-3.,-2.5}) for (const double y : {-4.,-3.5})
            checkEnclosure(tight,Quad(x)*oracle[0]+Quad(y)*oracle[1]);
    }
    CHECK_FALSE(frame->boundSourceProjectedPosition(.2,.1,axisX,axisY,tight));
    CHECK_FALSE(tight.isValid());

    source.reversed = true;
    frame = geo::ReferenceFrame::create(source,0); REQUIRE(frame);
    REQUIRE(frame->boundSourceProjectedPosition(0,frame->parameterEnd(),
        LC_Interval::point(-3),LC_Interval::point(-4),tight));
    for (unsigned k = 0; k <= 32; ++k) {
        const double t = frame->parameterEnd()*double(k)/32;
        const auto oracle = referenceOracle(source,*frame,0,t,false);
        checkEnclosure(tight,-3*oracle[0]-4*oracle[1]);
    }
    REQUIRE(frame->boundSourceProjectedPosition(0,0,
        LC_Interval::point(-3),LC_Interval::point(-4),tight));
    checkEnclosure(tight,-3*referenceOracle(source,*frame,0,0,false)[0]-
                         4*referenceOracle(source,*frame,0,0,false)[1]);

    source.angle1 = 0;
    source.angle2 = 0;
    frame = geo::ReferenceFrame::create(source,0); REQUIRE(frame);
    REQUIRE(frame->boundSourceProjectedPosition(0,frame->parameterEnd(),axisX,axisY,tight));
    for (unsigned k = 0; k <= 64; ++k) {
        const double t = frame->parameterEnd()*double(k)/64;
        const auto oracle = referenceOracle(source,*frame,0,t,false);
        for (const double x : {-3.,-2.5}) for (const double y : {-4.,-3.5})
            checkEnclosure(tight,Quad(x)*oracle[0]+Quad(y)*oracle[1]);
    }
}

TEST_CASE("Public complete cut search accepts exact caps and refuses every one-less ledger without a certificate",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    const auto source = basis(1,1); const auto cache = nonNearestCutCache();
    const auto definition = localTopologyDefinition(source, 3);
    const geo::CheckWork before{2,3,5,1,7};
    geo::WorkBudget measured; REQUIRE(measured.adoptWork(before));
    const auto baseline = geo::checkCache(cache, definition, 2.5, measured);
    checkPublicPath(baseline, measured, 3, 2.5); checkStartCutInventory(*baseline.analysis, 2.5);
    const auto work = baseline.work;
    const LC_OffsetCheckLimits exact{work.cacheSpans, work.vertices, work.distancePairs, work.deepest, work.orderingComparisons};
    geo::WorkBudget exactBudget{exact}; REQUIRE(exactBudget.adoptWork(before));
    const auto accepted = geo::checkCache(cache, definition, 2.5, exactBudget);
    checkPublicPath(accepted, exactBudget, 3, 2.5); checkWork(accepted.work, work);
    for (unsigned dimension = 0; dimension < 5; ++dimension) {
        CAPTURE(dimension); auto limits = exact;
        if (dimension == 0) { REQUIRE(work.cacheSpans > before.cacheSpans); --limits.maxCacheSpans; }
        if (dimension == 1) { REQUIRE(work.vertices > before.vertices); --limits.maxVertices; }
        if (dimension == 2) { REQUIRE(work.distancePairs > before.distancePairs); --limits.maxDistancePairs; }
        if (dimension == 3) { REQUIRE(work.deepest > before.deepest); --limits.maxDepth; }
        if (dimension == 4) { REQUIRE(work.orderingComparisons > before.orderingComparisons); --limits.maxOrderingComparisons; }
        geo::WorkBudget budget{limits}; REQUIRE(budget.adoptWork(before));
        const auto refused = geo::checkCache(cache, definition, 2.5, budget);
        CHECK(refused.reason == LC_OffsetCheckResult::Reason::LimitExceeded); CHECK_FALSE(refused.analysis);
        checkWork(refused.work, budget.consumed()); const auto stopped = refused.work;
        const auto retry = geo::checkCache(cache, definition, 2.5, budget);
        CHECK(retry.reason == LC_OffsetCheckResult::Reason::LimitExceeded); CHECK_FALSE(retry.analysis);
        checkWork(retry.work, stopped);
        CHECK(cache.controlPoints.front().x == .25); CHECK(cache.controlPoints.front().y == 0);
        CHECK(cache.knotslist == nonNearestCutCache().knotslist);
    }
}

TEST_CASE("Public cut inventory and memo diagnostics own no caller graph frame or budget",
          "[lc-offsetcurve][geometry][cache-topology-chain][cache-search-completion]") {
    std::unique_ptr<const geo::CacheTopologyAnalysis> proof;
    {
        auto source = basis(1,1); auto cache = nonNearestCutCache(); geo::WorkBudget budget;
        auto result = geo::checkCache(cache, localTopologyDefinition(source,3), 2.5, budget);
        REQUIRE(result); proof = std::move(result.analysis);
    }
    REQUIRE(proof); checkStartCutInventory(*proof, 2.5);
    CHECK(proof->searchStats().acceptedRoutes == 1); CHECK_FALSE(proof->pieces().empty());
}

TEST_CASE("cache topology rejects crossing branch switch", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto upper = upperLensCache();
    std::vector<double> knots; for (unsigned i = 0; i <= 32; ++i) { knots.push_back(double(i)); }
    auto cache = cacheLayoutFixture(3, knots);
    std::copy(upper.controlPoints.begin(), upper.controlPoints.end(), cache.controlPoints.begin());
    // At the left crossing, the incoming upper occurrence must continue through its paired
    // lower outgoing occurrence, not reverse along the same incoming upper edge.
    std::reverse_copy(upper.controlPoints.begin(), upper.controlPoints.end() - 1, cache.controlPoints.begin() + 49);
    geo::WorkBudget budget;
    const auto result = geo::checkCache(cache, localTopologyDefinition(basis(100, .5), -49), .01, budget);
    checkPublicRefusal(result, LC_OffsetCheckResult::Reason::Topology, budget); CHECK(result.span == 16);
}

TEST_CASE("cache topology rejects wrong event occurrence identity", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto upper = upperLensCache();
    const auto reference = terminalGraph(basis(100, .5), -49);
    const auto& edge = reference.analysis->edges()[0];
    const auto& span = reference.analysis->spans()[edge.span];
    REQUIRE(reference.analysis->occurrenceIncidence()[span.end.value].outgoing == noTerminal);
    bool pairedOutgoing = false;
    for (const auto& event : reference.analysis->events().pairs()) {
        if (event.first.value != span.end.value && event.second.value != span.end.value) { continue; }
        const auto partner = event.first.value == span.end.value ? event.second : event.first;
        pairedOutgoing = reference.analysis->occurrenceIncidence()[partner.value].outgoing != noTerminal;
        CHECK(partner.value != span.end.value);
    }
    REQUIRE(pairedOutgoing);
    geo::WorkBudget budget;
    // Its endpoints have correct physical node images but not a terminal return credential.
    checkPublicRefusal(geo::checkCache(upper, localTopologyDefinition(basis(100, .5), -49), .01, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}

TEST_CASE("cache topology rejects continuation across hidden interval", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    // The untrimmed major-axis neighbourhood is hidden for this inward whole source.
    const auto cache = arcCache(basis(100, .5, 0, .1), -49, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(100, .5), -49), .01, budget),
        LC_OffsetCheckResult::Reason::OffCurve, budget);
}

TEST_CASE("cache topology rejects hidden seam inward lens shortcut", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    // A source-wrap shortcut through theta=0 cannot supply G2's hidden seam.
    const auto cache = arcCache(basis(100, .5, 6.2, .1), -49, 3);
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(100, .5), -49), .01, budget),
        LC_OffsetCheckResult::Reason::OffCurve, budget);
}

TEST_CASE("cache topology rejects unauthorized disconnected component join", "[lc-offsetcurve][geometry][cache-topology-chain]") {
    const auto caches = twoComponentCaches();
    const auto openSpans = (caches[0].controlPoints.size()-1)/3;
    const auto closedSpans = (caches[1].controlPoints.size()-1)/3;
    std::vector<double> knots;
    for (std::size_t i = 0; i <= openSpans + 1 + closedSpans; ++i) { knots.push_back(double(i)); }
    auto cache = cacheLayoutFixture(3, knots);
    std::copy(caches[0].controlPoints.begin(), caches[0].controlPoints.end(), cache.controlPoints.begin());
    const auto a = caches[0].controlPoints.back(), b = caches[1].controlPoints.front();
    REQUIRE(a != b);
    cache.controlPoints[3*openSpans+1] = a + (b-a)/3;
    cache.controlPoints[3*openSpans+2] = b - (b-a)/3;
    std::copy(caches[1].controlPoints.begin(), caches[1].controlPoints.end(), cache.controlPoints.begin() + 3*(openSpans+1));
    geo::WorkBudget budget;
    checkPublicRefusal(geo::checkCache(cache, localTopologyDefinition(basis(100, .05, M_PI/12, 7*M_PI/4), -4), .001, budget),
        LC_OffsetCheckResult::Reason::Topology, budget);
}
