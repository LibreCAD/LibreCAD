/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse offset reference events, components and terminals.

#include "lc_offsetcurve_geometry_fixture.h"

TEST_CASE("Reference event analysis is factory owned and diagnostic identities start invalid",
          "[lc-offsetcurve][geometry][reference-events]") {
    STATIC_REQUIRE_FALSE(std::is_default_constructible_v<geo::ReferenceEventAnalysis>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<geo::ReferenceEventAnalysis>);
    CHECK(geo::ReferenceOccurrenceId{}.value == std::size_t(-1));
    CHECK(geo::ReferenceNodeId{}.value == std::size_t(-1));
    geo::ReferenceEventResult result;
    CHECK(result.status == LC_IntersectionStatus::InvalidInput);
    CHECK_FALSE(result.analysis);
}

TEST_CASE("Reference events enumerate and order all six required combined families with accurate world nodes",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto fixtures = eventFixtures();
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        CAPTURE(i);
        geo::WorkBudget budget;
        const double tolerance = 1e-5;
        const auto result = geo::analyseReferenceEvents(fixtures[i].source, fixtures[i].distance, tolerance, budget);
        CAPTURE(result.status, result.reason, result.work.vertices, result.work.distancePairs, result.work.deepest);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.analysis);
        CHECK(result.analysis->pairs().size() == fixtures[i].pairs);
        CHECK(result.analysis->criticals().size() == fixtures[i].criticals);
        checkEventRecords(*result.analysis, tolerance);
        checkWork(result.work, budget.consumed());
        CHECK(result.work.deepest <= budget.depthLimit());
    }
}

TEST_CASE("Reference combined records survive reversed rotated and representable translated families",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto fixtures = eventFixtures();
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        for (const bool reversed : {false, true}) {
            auto source = fixtures[i].source;
            source.majorP = {0.0, source.majorP.x};
            source.center = {1048576.0, -2097152.0};
            if (reversed) {
                std::swap(source.angle1, source.angle2);
                source.reversed = true;
            }
            CAPTURE(i, reversed);
            geo::WorkBudget budget;
            const auto result = geo::analyseReferenceEvents(source, fixtures[i].distance, 1e-5, budget);
            CAPTURE(result.status, result.reason);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            REQUIRE(result.analysis);
            CHECK(result.analysis->pairs().size() == fixtures[i].pairs);
            CHECK(result.analysis->criticals().size() == fixtures[i].criticals);
            checkEventRecords(*result.analysis, 1e-5);
            checkWork(result.work, budget.consumed());
        }
    }
}

TEST_CASE("Reference seam shares a physical node without collapsing its two parameter occurrences",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto source = basis(5.0, 1.0);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(source, 3.0, 1e-6, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.analysis);
    CHECK(result.analysis->ownOccurrences().size() == 2);
    CHECK(result.analysis->nodes().size() == 1);
    CHECK(result.analysis->pairs().empty());
    checkEventRecords(*result.analysis, 1e-6);
    const auto& frame = result.analysis->providers().frame();
    const auto exact = referenceOracle(source, frame, 3.0, 0.0, true);
    const auto& seam = *result.analysis->seam();
    const auto& node = result.analysis->nodes()[result.analysis->occurrences()[seam.start.value].node.value];
    CHECK(abs(Quad(node.world.x) - (Quad(source.center.x) + Quad(frame.scale()) * exact[0])) <= Quad(1e-6) / 16);
    CHECK(abs(Quad(node.world.y) - (Quad(source.center.y) + Quad(frame.scale()) * exact[1])) <= Quad(1e-6) / 16);
}

TEST_CASE("Reference event analysis handles a wrapped source arc",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto source = basis(100.0, 0.5, 5.6, 0.7);
    const auto sourceSweep = geo::sweep(source);
    REQUIRE(sourceSweep);
    CHECK(sourceSweep->start == source.angle1);
    CHECK(sourceSweep->signedSweep > 0.0);
    CHECK(sourceSweep->signedSweep < 2.0 * M_PI);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(source, -5.0, 1e-5, budget);
    CAPTURE(result.status, result.reason);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.analysis);
    REQUIRE_FALSE(result.analysis->seam());
    REQUIRE(result.analysis->freeEnds().size() == 2);
    checkEventRecords(*result.analysis, 1e-5);
}

TEST_CASE("Reference lens crossings retain two own occurrences per physical node independently of tolerance",
          "[lc-offsetcurve][geometry][reference-events]") {
    for (const double multiplier : {1.0, 1024.0}) {
        auto source = basis(100.0 * multiplier, 0.6);
        const double tolerance = 10.0 * multiplier;
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceEvents(source, -36.036 * multiplier, tolerance, budget);
        CAPTURE(multiplier, result.status, result.reason);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.analysis);
        const auto& a = *result.analysis;
        REQUIRE(a.pairs().size() == 2);
        REQUIRE(a.criticals().size() == 4);
        CHECK(a.localTolerance() == tolerance / a.providers().frame().scale());
        CHECK(a.localTolerance() != tolerance);
        const auto& p = a.pairs();
        CHECK(p[0].first.value != p[0].second.value);
        CHECK(p[1].first.value != p[1].second.value);
        CHECK(a.occurrences()[p[0].first.value].node.value != a.occurrences()[p[1].first.value].node.value);
        CHECK(a.ownOccurrences().size() == 10);
        for (const auto& critical : a.criticals()) {
            for (const auto& pair : a.pairs()) {
                CHECK(a.occurrences()[critical.occurrence.value].node.value !=
                      a.occurrences()[pair.first.value].node.value);
                CHECK(a.occurrences()[critical.occurrence.value].node.value !=
                      a.occurrences()[pair.second.value].node.value);
            }
        }
        checkEventRecords(a, tolerance);
    }
}

TEST_CASE("Reference tangent strict search stops at the shared depth limit without publishing partial events",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto source = basis(10.0, 0.5, 0.0, M_PI);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(source, -10.0, 1e-5, budget);
    CAPTURE(result.status, result.reason, result.work.vertices, result.work.distancePairs, result.work.deepest);
    CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(result.reason == geo::ReferenceEventReason::None);
    CHECK_FALSE(result.analysis);
    CHECK(result.work.deepest == budget.depthLimit());
    checkWork(result.work, budget.consumed());
}

TEST_CASE("Reference construction endpoints share occurrences while additional inner cap crossings remain distinct",
          "[lc-offsetcurve][geometry][reference-events]") {
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(basis(10.0, 0.5, 0.0, 1.0), -3.0, 1e-6, budget);
    CAPTURE(result.status, result.reason);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.analysis);
    const auto& a = *result.analysis;
    REQUIRE(a.freeEnds().size() == 2);
    std::size_t extra = 0, construction = 0;
    for (const auto& p : a.pairs()) {
        const auto& first = a.occurrences()[p.first.value];
        const auto& second = a.occurrences()[p.second.value];
        const auto own = first.role == geo::ReferenceRole::Own ? p.first : p.second;
        const auto cutter = first.role == geo::ReferenceRole::Own ? second.role : first.role;
        if (own.value == a.freeEnds()[0].occurrence.value || own.value == a.freeEnds()[1].occurrence.value) {
            ++construction;
            CHECK(p.proof == LC_IntersectionProof::AnalyticEndpoint);
        } else if (cutter == geo::ReferenceRole::StartCutter) {
            ++extra;
            CHECK(p.proof == LC_IntersectionProof::IntervalUniqueTransverse);
            const auto interval = a.occurrences()[own.value].parameter;
            CHECK(interval.lo() < std::acos(0.95));
            CHECK(interval.hi() > std::acos(0.96));
        }
    }
    CHECK(construction == 2);
    CHECK(extra == 1);
    checkEventRecords(a, 1e-6);
}

TEST_CASE("Reference critical stationary endpoints preserve both critical and free end records",
          "[lc-offsetcurve][geometry][reference-events]") {
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(basis(100.0, 0.5, 0.0, 1.0), -25.0, 1e-5, budget);
    CAPTURE(result.status, result.reason);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.analysis);
    const auto& a = *result.analysis;
    REQUIRE_FALSE(a.criticals().empty());
    REQUIRE(a.freeEnds().size() == 2);
    CHECK(a.criticals()[0].kind == geo::CriticalKind::CriticalStationary);
    CHECK(a.criticals()[0].occurrence.value == a.freeEnds()[0].occurrence.value);
    checkEventRecords(a, 1e-5);
}

TEST_CASE("Reference event limits are exact irreversible and never expose partial topology",
          "[lc-offsetcurve][geometry][reference-events]") {
    const auto source = basis(100.0, 0.6);
    geo::WorkBudget completeBudget;
    const auto complete = geo::analyseReferenceEvents(source, -36.036, 1e-5, completeBudget);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok);
    const auto used = complete.work;
    REQUIRE(used.vertices > 1); REQUIRE(used.distancePairs > 1); REQUIRE(used.deepest > 0);
    for (const unsigned dimension : {0u, 1u, 2u}) {
        for (const bool oneLess : {false, true}) {
            LC_OffsetCheckLimits limits;
            if (dimension == 0) { limits.maxVertices = used.vertices - (oneLess ? 1 : 0); }
            if (dimension == 1) { limits.maxDistancePairs = used.distancePairs - (oneLess ? 1 : 0); }
            if (dimension == 2) { limits.maxDepth = used.deepest - (oneLess ? 1 : 0); }
            geo::WorkBudget budget{limits};
            const auto result = geo::analyseReferenceEvents(source, -36.036, 1e-5, budget);
            CAPTURE(dimension, oneLess, result.status, result.reason);
            checkWork(result.work, budget.consumed());
            if (!oneLess) {
                REQUIRE(result.status == LC_IntersectionStatus::Ok);
                REQUIRE(result.analysis);
                checkEventRecords(*result.analysis, 1e-5);
            } else {
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
                CHECK_FALSE(result.analysis);
                const auto spent = budget.consumed();
                const auto again = geo::analyseReferenceEvents(source, -36.036, 1e-5, budget);
                CHECK(again.status == LC_IntersectionStatus::LimitExceeded);
                CHECK_FALSE(again.analysis);
                checkWork(again.work, spent);
            }
        }
    }
}

TEST_CASE("Reference publication charges honor pre spent and failed metadata boundaries",
          "[lc-offsetcurve][geometry][reference-events]") {
    geo::WorkBudget baseline;
    const auto complete = geo::analyseReferenceEvents(basis(), 3.0, 1e-6, baseline);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok);
    for (const bool enough : {false, true}) {
        LC_OffsetCheckLimits limits;
        limits.maxVertices = complete.work.vertices + (enough ? 1 : 0);
        limits.maxDistancePairs = complete.work.distancePairs + 1;
        geo::WorkBudget budget{limits};
        REQUIRE(budget.consumeVertices(1)); REQUIRE(budget.consumePairs(1));
        const auto result = geo::analyseReferenceEvents(basis(), 3.0, 1e-6, budget);
        CHECK(result.status == (enough ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
        CHECK(bool(result.analysis) == enough);
        checkWork(result.work, budget.consumed());
        CHECK(result.work.vertices <= limits.maxVertices);
        CHECK(result.work.distancePairs <= limits.maxDistancePairs);
    }
}

TEST_CASE("Reference events retain their owned provider after input and budget lifetimes end",
          "[lc-offsetcurve][geometry][reference-events]") {
    geo::ReferenceEventResult retained;
    {
        auto source = basis(100.0, 0.6);
        geo::WorkBudget budget;
        retained = geo::analyseReferenceEvents(source, -36.036, 1e-5, budget);
        REQUIRE(retained.status == LC_IntersectionStatus::Ok);
        source.majorP = {0.0, 0.0};
        source.center = {std::numeric_limits<double>::infinity(), 0.0};
    }
    REQUIRE(retained.analysis);
    auto copy = retained.analysis->occurrences();
    copy[0].node.value = std::size_t(-1);
    copy[0].parameter = {};
    CHECK(retained.analysis->occurrences()[0].node.value != std::size_t(-1));
    const auto& segments = retained.analysis->providers().segments();
    REQUIRE_FALSE(segments.empty());
    LC_CurveJetBounds jet;
    REQUIRE(retained.analysis->providers().boundJet(0, segments[0].t0, segments[0].t1, jet));
    checkEventRecords(*retained.analysis, 1e-5);
}

TEST_CASE("Reference event world rounding and unavailable conversion refuse rather than accepting a coarse node",
          "[lc-offsetcurve][geometry][reference-events]") {
    auto source = basis();
    source.center = {1e200, -1e200};
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(source, 3.0, 1e-6, budget);
    CHECK(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.reason == geo::ReferenceEventReason::NodeAccuracy);
    CHECK_FALSE(result.analysis);
    checkWork(result.work, budget.consumed());
    REQUIRE(result.work.vertices > 0);
}

TEST_CASE("Reference event subnormal world bounds use a finite in interval rounded node",
          "[lc-offsetcurve][geometry][reference-events]") {
    const double tiny = std::numeric_limits<double>::denorm_min();
    auto source = basis(tiny, 1.0);
    source.center = {tiny, tiny};
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceEvents(source, tiny, 1e-300, budget);
    CAPTURE(result.status, result.reason);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.analysis);
    checkEventRecords(*result.analysis, 1e-300);
    for (const auto& n : result.analysis->nodes()) {
        CHECK(std::isfinite(n.world.x)); CHECK(std::isfinite(n.world.y));
    }
}

TEST_CASE("Reference event invalid collapsed and sticky limit requests publish no analysis",
          "[lc-offsetcurve][geometry][reference-events]") {
    for (const double tolerance : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
                                   std::numeric_limits<double>::infinity()}) {
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceEvents(basis(), 1.0, tolerance, budget);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput);
        CHECK_FALSE(result.analysis);
        checkWork(result.work, {});
    }
    geo::WorkBudget budget;
    const auto collapsed = geo::analyseReferenceEvents(basis(5.0, 1.0), -5.0, 1e-6, budget);
    CHECK(collapsed.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(collapsed.reason == geo::ReferenceEventReason::CollapsedCircle);
    CHECK_FALSE(collapsed.analysis);
    geo::WorkBudget limited{LC_OffsetCheckLimits{1, 1, 1, 20}};
    REQUIRE(limited.consumeVertices(1));
    const auto refused = geo::analyseReferenceEvents(basis(), 1.0, 1e-6, limited);
    CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK_FALSE(refused.analysis);
    checkWork(refused.work, limited.consumed());

    LC_OffsetCheckLimits preparationLimits;
    preparationLimits.maxVertices = 1;
    geo::WorkBudget preparationBudget{preparationLimits};
    const auto preparationLimited = geo::analyseReferenceEvents(basis(), 1.0, 1e-6, preparationBudget);
    CHECK(preparationLimited.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(preparationLimited.reason == geo::ReferenceEventReason::None);
    CHECK_FALSE(preparationLimited.analysis);
    checkWork(preparationLimited.work, preparationBudget.consumed());
}

TEST_CASE("Reference components expose an immutable exact graph rather than a fabricated crossing walk",
          "[lc-offsetcurve][geometry][reference-components]") {
    STATIC_REQUIRE_FALSE(std::is_default_constructible_v<geo::ReferenceComponentAnalysis>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<geo::ReferenceComponentAnalysis>);
    geo::ReferenceComponentResult result;
    CHECK(result.status == LC_IntersectionStatus::InvalidInput);
    CHECK_FALSE(result.analysis);
    CHECK(geo::ReferenceEdge{}.span == std::size_t(-1));
}

TEST_CASE("Reference components retain the six exact mathematical fixture outcomes and every fringe",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto fixtures = eventFixtures();
    bool sourceStart = false, sourceEnd = false, cusp = false, stationary = false;
    bool crossing = false, tangency = false, construction = false, trimBoundary = false;
    std::size_t hiddenOwnNodes = 0;
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        CAPTURE(i);
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceComponents(fixtures[i].source, fixtures[i].distance, 1e-5, budget);
        CAPTURE(result.status, result.reason, result.eventReason, result.work.vertices,
                result.work.distancePairs, result.work.deepest);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.analysis);
        const auto& a = *result.analysis;
        REQUIRE(a.components().size() == (i == 5 ? 2 : 1));
        std::size_t open = 0;
        for (const auto& c : a.components()) { open += !c.endpointFree; CHECK_FALSE(c.branching); }
        CHECK(open == (i == 3 || i == 5 ? 1 : 0));
        CHECK(a.events().pairs().size() == fixtures[i].pairs);
        checkComponentAnalysis(a, fixtures[i].source, fixtures[i].distance, 1e-5);
        checkWork(result.work, budget.consumed());
        for (const auto& row : a.incidence()) {
            sourceStart = sourceStart || row.sourceStart; sourceEnd = sourceEnd || row.sourceEnd;
            cusp = cusp || row.cusp;
            stationary = stationary || row.stationary;
            crossing = crossing || row.crossing; tangency = tangency || row.tangency;
            construction = construction || row.construction; trimBoundary = trimBoundary || row.trimBoundary;
            hiddenOwnNodes += row.hiddenPoint;
        }
    }
    CHECK(sourceStart); CHECK(sourceEnd); CHECK(cusp);
    CHECK(crossing); CHECK(construction); CHECK(trimBoundary);
    // None of these six distances is an exact curvature threshold or a tangent contact.
    CHECK_FALSE(stationary); CHECK_FALSE(tangency);
    CHECK(hiddenOwnNodes > 0);
}

TEST_CASE("Reference exact graphs preserve rotated reversed and representably translated nontrivial families",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto fixtures = eventFixtures();
    for (std::size_t i = 2; i < fixtures.size(); ++i) {
        for (const bool reversed : {false, true}) {
            auto data = fixtures[i].source;
            data.majorP = {0.0, data.majorP.x}; data.center = {4096.0, -8192.0};
            if (reversed) { std::swap(data.angle1, data.angle2); data.reversed = true; }
            CAPTURE(i, reversed);
            geo::WorkBudget budget;
            const auto result = geo::analyseReferenceComponents(data, fixtures[i].distance, 1e-5, budget);
            CAPTURE(result.status, result.reason, result.eventReason);
            REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
            CHECK(result.analysis->components().size() == (i == 5 ? 2 : 1));
            checkComponentAnalysis(*result.analysis, data, fixtures[i].distance, 1e-5);
            checkWork(result.work, budget.consumed());
        }
    }
}

TEST_CASE("Reference whole seam is an explicit two occurrence incidence on one physical node",
          "[lc-offsetcurve][geometry][reference-components]") {
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(basis(), 3.0, 1e-6, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
    const auto& a = *result.analysis;
    REQUIRE(a.events().seam());
    CHECK(a.events().seam()->start.value != a.events().seam()->end.value);
    REQUIRE(a.edges().size() == 1);
    CHECK(a.edges()[0].start.value == a.edges()[0].end.value);
    const auto& n = a.incidence()[a.edges()[0].start.value];
    CHECK(n.seam); CHECK(n.incoming.size() == 1); CHECK(n.outgoing.size() == 1);
    CHECK_FALSE(n.trimBoundary);
    checkComponentAnalysis(a, basis(), 3.0, 1e-6);
}

TEST_CASE("Reference restricted source visibility does not use the supporting whole ellipse",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto data = basis(100.0, 0.05, M_PI / 12, 7 * M_PI / 4);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(data, -4.0, 1e-5, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
    REQUIRE(result.analysis->components().size() == 2);
    bool restrictedOnly = false;
    const double r = data.ratio;
    for (const auto& span : result.analysis->spans()) {
        if (span.visibility != geo::ReferenceVisibility::Visible) { continue; }
        const double t = span.interior.lo() + (span.interior.hi() - span.interior.lo()) / 2;
        const Quad theta = Quad(data.angle1) + idealDirectedSweep(data, false) * Quad(t) /
            Quad(result.analysis->events().providers().frame().parameterEnd());
        const Quad h = sqrt(Quad(r * r) * cos(theta) * cos(theta) + sin(theta) * sin(theta));
        if (Quad(4) > Quad(100) * Quad(r) * h) { restrictedOnly = true; }
    }
    CHECK(restrictedOnly);
    checkComponentAnalysis(*result.analysis, data, -4.0, 1e-5);
}

TEST_CASE("Reference component analysis refuses an isolated whole-source equality point",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto data = basis(10.0, 0.5);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(data, -5.0, 1e-5, budget);
    CAPTURE(result.status, result.reason, result.eventReason, result.work.deepest);
    CHECK(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.reason == geo::ReferenceComponentReason::UnresolvedVisibility);
    CHECK_FALSE(result.analysis);
    checkWork(result.work, budget.consumed());
}

TEST_CASE("Reference exact threshold stationary incidence survives without epsilon visibility",
          "[lc-offsetcurve][geometry][reference-components]") {
    for (const double d : {std::nextafter(25.0, 0.0), 25.0}) {
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceComponents(basis(100.0, 0.5, 0.0, 1.0), -d, 1e-5, budget);
        CAPTURE(d, result.status, result.reason, result.eventReason);
        REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
        CHECK(result.analysis->components().size() == 1);
        if (d == 25.0) {
            REQUIRE_FALSE(result.analysis->events().criticals().empty());
            const auto id = result.analysis->events().criticals()[0].occurrence;
            const auto node = result.analysis->events().occurrences()[id.value].node;
            CHECK(result.analysis->incidence()[node.value].stationary);
            CHECK(result.analysis->incidence()[node.value].sourceStart);
        }
        checkComponentAnalysis(*result.analysis, basis(100.0, 0.5, 0.0, 1.0), -d, 1e-5);
        checkWork(result.work, budget.consumed());
    }

    geo::WorkBudget budget;
    const double justBeyond = std::nextafter(25.0, 30.0);
    const auto refused = geo::analyseReferenceComponents(basis(100.0, 0.5, 0.0, 1.0), -justBeyond, 1e-5, budget);
    CAPTURE(justBeyond, refused.status, refused.reason, refused.eventReason, refused.work.deepest);
    CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK_FALSE(refused.analysis);
    CHECK(refused.work.deepest == budget.depthLimit());
    checkWork(refused.work, budget.consumed());
}

TEST_CASE("Reference component shared own occurrence retains every centre tangency pair",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto data = basis(10.0, 0.5, 0.0, 4.0);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(data, -10.0, 1e-5, budget);
    CAPTURE(result.status, result.reason, result.eventReason, result.work.deepest);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
    std::vector<unsigned> pairCount(result.analysis->events().occurrences().size());
    for (const auto& pair : result.analysis->events().pairs()) {
        ++pairCount[pair.first.value]; ++pairCount[pair.second.value];
    }
    bool shared = false;
    for (const auto id : result.analysis->events().ownOccurrences()) { shared = shared || pairCount[id.value] > 1; }
    CHECK(shared);
    const auto& events = result.analysis->events();
    const auto start = std::find_if(events.freeEnds().begin(), events.freeEnds().end(), [](const auto& end) {
        return end.atStart;
    });
    REQUIRE(start != events.freeEnds().end());
    const auto centre = events.occurrences()[start->occurrence.value].node;
    std::size_t centrePairs = 0, tangencies = 0, centreOwn = 0;
    for (const auto& pair : events.pairs()) {
        if (events.occurrences()[pair.first.value].node.value != centre.value) { continue; }
        ++centrePairs; tangencies += pair.kind == LC_ParametricIntersection::Kind::Tangent;
        CHECK(events.occurrences()[pair.second.value].node.value == centre.value);
    }
    for (const auto id : events.ownOccurrences()) {
        const auto& occurrence = events.occurrences()[id.value];
        if (occurrence.node.value != centre.value) { continue; }
        ++centreOwn;
        if (id.value != start->occurrence.value) {
            checkEnclosure(occurrence.parameter, boost::math::constants::pi<Quad>());
            CHECK(occurrence.parameter.lo() > 3.0); // Not the same parameter as the centre at t=0.
        }
    }
    CHECK(centrePairs == 3); CHECK(tangencies == 2); CHECK(centreOwn == 2);
    CHECK(result.analysis->incidence()[centre.value].hiddenPoint);
    checkComponentAnalysis(*result.analysis, data, -10.0, 1e-5);
}

TEST_CASE("Reference whole major radius contact preserves the seam apart from its centre pair",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto data = basis(10.0, 0.5);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(data, -10.0, 1e-5, budget);
    CAPTURE(result.status, result.reason, result.eventReason, result.work.deepest);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.analysis);
    const auto& events = result.analysis->events();
    REQUIRE(events.seam()); REQUIRE(events.pairs().size() == 1);
    const auto& pair = events.pairs()[0];
    REQUIRE(pair.kind == LC_ParametricIntersection::Kind::Tangent);
    const auto& a = events.occurrences()[pair.first.value];
    const auto& b = events.occurrences()[pair.second.value];
    CHECK(pair.first.value != pair.second.value); CHECK(a.node.value == b.node.value);
    CHECK(a.parameter.hi() < b.parameter.lo());
    CHECK(events.occurrences()[events.seam()->start.value].node.value != a.node.value);
    CHECK(result.analysis->incidence()[a.node.value].hiddenPoint);
    checkComponentAnalysis(*result.analysis, data, -10.0, 1e-5);
}

TEST_CASE("Reference component caps are shared exact and irreversible across every stage",
          "[lc-offsetcurve][geometry][reference-components]") {
    const auto data = basis(100.0, 0.6);
    geo::WorkBudget baseline;
    const auto complete = geo::analyseReferenceComponents(data, -36.036, 1e-5, baseline);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok); REQUIRE(complete.analysis);
    const auto used = complete.work;
    REQUIRE(used.vertices > 0); REQUIRE(used.distancePairs > 0); REQUIRE(used.deepest > 1);
    for (unsigned dimension = 0; dimension < 3; ++dimension) {
        for (const bool less : {false, true}) {
            LC_OffsetCheckLimits limits;
            if (dimension == 0) { limits.maxVertices = used.vertices - (less ? 1 : 0); }
            if (dimension == 1) { limits.maxDistancePairs = used.distancePairs - (less ? 1 : 0); }
            if (dimension == 2) { limits.maxDepth = used.deepest - (less ? 1 : 0); }
            geo::WorkBudget budget{limits};
            const auto result = geo::analyseReferenceComponents(data, -36.036, 1e-5, budget);
            CAPTURE(dimension, less, result.status, result.reason, result.eventReason);
            CHECK(result.status == (less ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(bool(result.analysis) == !less);
            checkWork(result.work, budget.consumed());
            CHECK(result.work.vertices <= limits.maxVertices); CHECK(result.work.distancePairs <= limits.maxDistancePairs);
            if (less) {
                const auto spent = budget.consumed();
                const auto again = geo::analyseReferenceComponents(data, -36.036, 1e-5, budget);
                CHECK(again.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(again.analysis);
                checkWork(again.work, spent);
            }
        }
    }
}

TEST_CASE("Reference components count pre spent work once and preserve owned geometry lifetime",
          "[lc-offsetcurve][geometry][reference-components]") {
    geo::WorkBudget baseline;
    const auto complete = geo::analyseReferenceComponents(basis(), 3.0, 1e-6, baseline);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok);
    for (const bool enough : {false, true}) {
        LC_OffsetCheckLimits limits;
        limits.maxVertices = complete.work.vertices + (enough ? 1 : 0);
        limits.maxDistancePairs = complete.work.distancePairs + 1;
        geo::WorkBudget budget{limits};
        REQUIRE(budget.consumeVertices(1)); REQUIRE(budget.consumePairs(1));
        const auto result = geo::analyseReferenceComponents(basis(), 3.0, 1e-6, budget);
        CHECK(result.status == (enough ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
        CHECK(bool(result.analysis) == enough); checkWork(result.work, budget.consumed());
    }
    geo::ReferenceComponentResult retained;
    {
        auto data = basis(); geo::WorkBudget budget;
        retained = geo::analyseReferenceComponents(data, 3.0, 1e-6, budget);
        REQUIRE(retained.status == LC_IntersectionStatus::Ok);
        data.majorP = {0.0, 0.0};
    }
    REQUIRE(retained.analysis);
    auto diagnostic = retained.analysis->spans(); diagnostic[0].start.value = std::size_t(-1);
    CHECK(retained.analysis->spans()[0].start.value != std::size_t(-1));
    checkComponentAnalysis(*retained.analysis, basis(), 3.0, 1e-6);
}

TEST_CASE("Reference component invalid collapsed and unrepresentable requests expose no partial graph",
          "[lc-offsetcurve][geometry][reference-components]") {
    for (const double tolerance : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceComponents(basis(), 3.0, tolerance, budget);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(result.analysis);
        checkWork(result.work, {});
    }
    for (const double distance : {0.0, -0.0, std::numeric_limits<double>::infinity(),
                                  -std::numeric_limits<double>::infinity(),
                                  std::numeric_limits<double>::quiet_NaN()}) {
        geo::WorkBudget componentBudget;
        const auto components = geo::analyseReferenceComponents(basis(10, 0.5), distance, 1e-6, componentBudget);
        CHECK(components.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(components.analysis);
        checkWork(components.work, {});

        geo::WorkBudget eventBudget;
        const auto events = geo::analyseReferenceEvents(basis(10, 0.5), distance, 1e-6, eventBudget);
        CHECK(events.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(events.analysis);
        checkWork(events.work, {});
    }
    geo::WorkBudget collapsedBudget;
    const auto collapsed = geo::analyseReferenceComponents(basis(5, 1), -5, 1e-6, collapsedBudget);
    CHECK(collapsed.status == LC_IntersectionStatus::AmbiguousTopology); CHECK_FALSE(collapsed.analysis);
    CHECK(collapsed.eventReason == geo::ReferenceEventReason::CollapsedCircle);
    auto huge = basis(); huge.center = {1e200, -1e200};
    geo::WorkBudget budget;
    const auto refused = geo::analyseReferenceComponents(huge, 3.0, 1e-6, budget);
    CHECK(refused.status == LC_IntersectionStatus::AmbiguousTopology); CHECK_FALSE(refused.analysis);
    checkWork(refused.work, budget.consumed());
}

TEST_CASE("Reference shared occurrence proof orders two roots without deleting either pair",
          "[lc-offsetcurve][geometry][reference-components][intersection-identity]") {
    LC_IntersectionOptions options;
    options.tolerance = 1e-6; options.anchoredBranches = 1; options.maxDepth = 20;
    options.analyticOccurrenceIdentity = true;
    auto calls = std::make_shared<unsigned>(0);
    const auto result = findCertifiedIntersections(std::make_unique<SharedAlgebraicOccurrence>(
        SharedAlgebraicOccurrence::Evidence::Valid, calls), options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.session);
    REQUIRE(result.session->rootCount() == 2); REQUIRE(*calls > 0);
    const Quad root = sqrt(Quad(2));
    std::array<bool, 3> seen{};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto snapshot = result.session->snapshot(result.session->rootHandle(i));
        REQUIRE(snapshot);
        CHECK(snapshot->event.branchA == 0); REQUIRE(snapshot->event.branchB > 0);
        REQUIRE(snapshot->event.branchB < seen.size()); seen[snapshot->event.branchB] = true;
        checkEnclosure(snapshot->event.isolation.parameterA, root);
        CHECK(snapshot->event.isolation.parameterB.contains(0));
    }
    CHECK(seen[1]); CHECK(seen[2]);
    auto legacyOptions = options; legacyOptions.strict = true;
    const SharedAlgebraicOccurrence legacyProvider{SharedAlgebraicOccurrence::Evidence::Valid,
                                                    std::make_shared<unsigned>(0)};
    const auto legacy = findIntersections(legacyProvider, legacyOptions);
    CHECK(legacy.status == LC_IntersectionStatus::Ok); CHECK(legacy.intersections.size() == 2);
    for (const bool itemCap : {false, true}) {
        for (const bool less : {false, true}) {
            auto limited = options;
            if (itemCap) { limited.maxGeneratedItems = result.work.generatedItems - unsigned(less); }
            else { limited.maxBoxPairs = result.work.totalBoxPairs - unsigned(less); }
            const auto replay = findCertifiedIntersections(std::make_unique<SharedAlgebraicOccurrence>(
                SharedAlgebraicOccurrence::Evidence::Valid, std::make_shared<unsigned>(0)), limited);
            CHECK(replay.status == (less ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(bool(replay.session) == !less);
            CHECK(replay.work.generatedItems <= limited.maxGeneratedItems);
            CHECK(replay.work.totalBoxPairs <= limited.maxBoxPairs);
        }
    }
}

TEST_CASE("Reference shared occurrence evidence is opt in and malformed domains fail closed",
          "[lc-offsetcurve][geometry][reference-components][intersection-identity]") {
    LC_IntersectionOptions options;
    options.tolerance = 1e-6; options.anchoredBranches = 1; options.maxDepth = 4;
    std::optional<LC_IntersectionWorkStats> legacyWork;
    for (const auto evidence : {SharedAlgebraicOccurrence::Evidence::Valid,
                                SharedAlgebraicOccurrence::Evidence::Unavailable}) {
        auto calls = std::make_shared<unsigned>(0);
        const auto legacy = findCertifiedIntersections(std::make_unique<SharedAlgebraicOccurrence>(evidence, calls), options);
        CHECK(legacy.status != LC_IntersectionStatus::Ok); CHECK_FALSE(legacy.session); CHECK(*calls == 0);
        if (legacyWork) {
            CHECK(legacy.work.totalBoxPairs == legacyWork->totalBoxPairs);
            CHECK(legacy.work.generatedItems == legacyWork->generatedItems);
            CHECK(legacy.work.deepest() == legacyWork->deepest());
        } else { legacyWork = legacy.work; }
    }
    options.analyticOccurrenceIdentity = true;
    const auto unavailable = findCertifiedIntersections(std::make_unique<SharedAlgebraicOccurrence>(
        SharedAlgebraicOccurrence::Evidence::Unavailable, std::make_shared<unsigned>(0)), options);
    CHECK(unavailable.status != LC_IntersectionStatus::Ok); CHECK_FALSE(unavailable.session);
    for (const auto evidence : {SharedAlgebraicOccurrence::Evidence::WrongSegment,
                                SharedAlgebraicOccurrence::Evidence::EmptyDomain,
                                SharedAlgebraicOccurrence::Evidence::WrongParameter}) {
        auto calls = std::make_shared<unsigned>(0);
        const auto invalid = findCertifiedIntersections(std::make_unique<SharedAlgebraicOccurrence>(evidence, calls), options);
        CAPTURE(evidence, invalid.status);
        CHECK(invalid.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(invalid.session);
        CHECK(*calls > 0); CHECK(invalid.work.certificateBoxPairs > 0);
    }
}

TEST_CASE("Reference zero edge own nodes require strict hidden point evidence",
          "[lc-offsetcurve][geometry][reference-components]") {
    // F<0 makes every open span hidden, but a span decision does NOT dispose of
    // its endpoint. At this scale the true endpoint clearance deficit is below
    // the certified image arithmetic: the point must remain unresolved, not disappear.
    const auto data = basis(1.0, 1.0, 0.0, 2e-8);
    geo::WorkBudget budget;
    const auto result = geo::analyseReferenceComponents(data, -2.0, 1e-6, budget);
    CAPTURE(result.status, result.reason, result.eventReason, result.work.deepest);
    CHECK(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.reason == geo::ReferenceComponentReason::UnresolvedEventPoint);
    CHECK_FALSE(result.analysis); checkWork(result.work, budget.consumed());
}

TEST_CASE("Reference true axis mapping covers admitted near minimum wrapped sweeps",
          "[lc-offsetcurve][geometry][reference-components]") {
    for (const bool reversed : {false, true}) {
        auto data = basis(10.0, 0.5, 2 * M_PI - 2e-8, 0.0);
        if (reversed) { std::swap(data.angle1, data.angle2); data.reversed = true; }
        const auto admitted = geo::sweep(data);
        REQUIRE(admitted); CHECK_FALSE(admitted->whole);
        CHECK(std::abs(admitted->signedSweep) > RS_TOLERANCE_ANGLE);
        geo::WorkBudget budget;
        const auto result = geo::analyseReferenceComponents(data, -10.0, 1e-5, budget);
        CAPTURE(reversed, result.status, result.reason, result.eventReason);
        // This is a valid near-minimum sweep, not an ambiguous pi bracket. The
        // denominator-sign guard is the safety proof; successful geometry is
        // independently checked here without requiring numerical acceptance.
        if (result.status == LC_IntersectionStatus::Ok) {
            REQUIRE(result.analysis);
            checkComponentAnalysis(*result.analysis, data, -10.0, 1e-5);
        } else { CHECK_FALSE(result.analysis); }
        checkWork(result.work, budget.consumed());
    }
}

TEST_CASE("source start maps to exact terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    for (const bool reversed : {false, true}) {
        const auto source = terminalSource(basis(1, 1, .25, .2501), reversed);
        const auto result = terminalGraph(source, 1);
        const auto& analysis = *result.analysis; REQUIRE(analysis.edges().size() == 1);
        const auto* terminal = analysis.terminal(0, geo::ReferenceEdgeSide::Start); REQUIRE(terminal);
        CHECK(terminal->kind == geo::ReferenceTerminalKind::SourceStart);
        checkTerminalMetadata(analysis);
    }
    SECTION("terminal tables and all scan prefixes have exact cumulative caps") {
        const auto source = basis(1, 1, .25, .2501);
        const auto measured = terminalGraph(source, 1);
        REQUIRE(measured.analysis->events().occurrences().size() == 4);
        REQUIRE(measured.analysis->edges().size() == 1);
        // Four occurrence slots + two edge-side slots, admitted together after the graph.
        LC_OffsetCheckLimits limits;
        limits.maxVertices = measured.work.vertices - 1;
        geo::WorkBudget shortRecords{limits};
        const auto refused = geo::analyseReferenceComponents(source, 1, 1e-5, shortRecords);
        CHECK(refused.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(refused.analysis);
        CHECK(refused.work.vertices == measured.work.vertices - 6);
        // Incidence: edge + two ends = 3 pairs. Classification: edge + two ends + 2*two free ends = 7.
        for (std::size_t pairs = 0; pairs <= 10; ++pairs) {
            limits = {}; limits.maxVertices = measured.work.vertices;
            limits.maxDistancePairs = measured.work.distancePairs - 10 + pairs;
            geo::WorkBudget budget{limits};
            const auto result = geo::analyseReferenceComponents(source, 1, 1e-5, budget);
            CHECK(result.status == (pairs == 10 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
            CHECK(bool(result.analysis) == (pairs == 10));
            CHECK(result.work.distancePairs == limits.maxDistancePairs); CHECK(result.work.vertices == measured.work.vertices);
            checkWork(result.work, budget.consumed());
            if (pairs != 10) {
                const auto stopped = budget.consumed();
                CHECK(geo::analyseReferenceComponents(source, 1, 1e-5, budget).status == LC_IntersectionStatus::LimitExceeded);
                checkWork(budget.consumed(), stopped);
            }
        }
    }
}

TEST_CASE("source end maps to exact terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    for (const bool reversed : {false, true}) {
        const auto source = terminalSource(basis(1, 1, .25, .2501), reversed);
        auto result = terminalGraph(source, 1); // The helper's source budget has already died.
        const auto* terminal = result.analysis->terminal(0, geo::ReferenceEdgeSide::End); REQUIRE(terminal);
        CHECK(terminal->kind == geo::ReferenceTerminalKind::SourceEnd);
        checkTerminalMetadata(*result.analysis);
        LC_OffsetCheckLimits limits{1, result.work.vertices + 3, result.work.distancePairs + 7, 20, result.work.orderingComparisons + 5};
        geo::WorkBudget prespent{limits};
        REQUIRE(prespent.consumePieces(1)); REQUIRE(prespent.consumeVertices(3)); REQUIRE(prespent.consumePairs(7));
        REQUIRE(prespent.consumeOrderingComparisons(5)); REQUIRE(prespent.checkDepth(15));
        const auto again = geo::analyseReferenceComponents(source, 1, 1e-5, prespent);
        REQUIRE(again.status == LC_IntersectionStatus::Ok);
        checkWork(again.work, {1, result.work.vertices + 3, result.work.distancePairs + 7,
            std::max(15u, result.work.deepest), result.work.orderingComparisons + 5});
        CHECK(again.analysis->terminal(0, geo::ReferenceEdgeSide::End)->kind == geo::ReferenceTerminalKind::SourceEnd);
    }
}

TEST_CASE("pair trim terminates without paired continuation", "[lc-offsetcurve][geometry][reference-terminals]") {
    const auto original = basis(100, .05, M_PI / 12, 7 * M_PI / 4);
    const Quad cx = Quad(100) * cos(Quad(original.angle2)), cy = Quad(5) * sin(Quad(original.angle2));
    const auto point = [](const Quad& theta) -> std::array<Quad, 2> {
        const Quad c = cos(theta), s = sin(theta), speed = sqrt(Quad(25) * c * c + Quad(10000) * s * s);
        return {Quad(100) * c - Quad(20) * c / speed, Quad(5) * s - Quad(400) * s / speed};
    };
    const auto residual = [&](const Quad& theta) -> Quad {
        const auto p = point(theta); const Quad x = p[0] - cx, y = p[1] - cy;
        return x * x + y * y - 16;
    };
    Quad lo(".7"), hi(".75"); REQUIRE(residual(lo) > 0); REQUIRE(residual(hi) < 0);
    // F>0 and h<0 make this first endpoint-circle crossing unique on [.7,.75].
    CHECK(sin(lo) > Quad(".64")); CHECK(cos(hi) > Quad(".73")); CHECK(cx < 71); CHECK(abs(cy) < 5);
    CHECK(Quad(".64") * (7100 - Quad(9975) * Quad(".73")) + 25 < 0);
    CHECK(Quad(64) * 64 * 64 / 500 > 4);
    for (unsigned i = 0; i < 80; ++i) {
        const Quad mid = (lo + hi) / 2;
        if (residual(mid) > 0) { lo = mid; } else { hi = mid; }
    }
    const auto p = point((lo + hi) / 2);
    CHECK((p[0] - cx) * (-Quad(100) * sin(Quad(original.angle2))) +
          (p[1] - cy) * (Quad(5) * cos(Quad(original.angle2))) > 0); // Actual end-cutter half-space.
    for (const bool reversed : {false, true}) {
        const auto source = terminalSource(original, reversed); const auto result = terminalGraph(source, -4);
        const auto& analysis = *result.analysis; checkTerminalMetadata(analysis);
        std::size_t found = 0;
        for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
            for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
                const auto* terminal = analysis.terminal(e, side);
                if (!terminal || terminal->kind != geo::ReferenceTerminalKind::PairTrim) { continue; }
                ++found; CHECK(side == (reversed ? geo::ReferenceEdgeSide::Start : geo::ReferenceEdgeSide::End));
                const auto& occurrences = analysis.events().occurrences();
                CHECK(occurrences[terminal->partner.value].role ==
                    (reversed ? geo::ReferenceRole::StartCutter : geo::ReferenceRole::EndCutter));
                const Quad duration(analysis.events().providers().frame().parameterEnd());
                const Quad sweep = idealDirectedSweep(source, false);
                const Quad a = (lo - Quad(source.angle1)) * duration / sweep;
                const Quad b = (hi - Quad(source.angle1)) * duration / sweep;
                checkEnclosure(occurrences[terminal->occurrence.value].parameter, a);
                checkEnclosure(occurrences[terminal->occurrence.value].parameter, b);
                const auto& own = analysis.occurrenceIncidence()[terminal->occurrence.value];
                CHECK((side == geo::ReferenceEdgeSide::Start ? own.incoming : own.outgoing) == noTerminal);
            }
        }
        CHECK(found == 1);
    }
}

TEST_CASE("paired retained continuation blocks trim terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    const Quad pi = boost::math::constants::pi<Quad>();
    const Quad alpha = asin(sqrt(Quad(7104) / 7500)); // s=98 for E(100,50), D=-49.
    for (const bool reversed : {false, true}) {
        const auto source = terminalSource(basis(100, .5), reversed); const auto result = terminalGraph(source, -49);
        const auto& analysis = *result.analysis; checkTerminalMetadata(analysis);
        REQUIRE(analysis.edges().size() == 2); REQUIRE(analysis.events().pairs().size() == 2);
        const auto& frame = analysis.events().providers().frame();
        const Quad phase(frame.sourceSweep().start), duration(frame.parameterEnd());
        std::array<Quad, 4> parameters{{alpha, pi - alpha, pi + alpha, 2 * pi - alpha}};
        for (auto& theta : parameters) {
            if (reversed && theta > phase) { theta -= 2 * pi; }
            if (!reversed && theta < phase) { theta += 2 * pi; }
            theta = (theta - phase) * duration / (reversed ? -2 * pi : 2 * pi);
        }
        std::sort(parameters.begin(), parameters.end());
        for (std::size_t e = 0; e < 2; ++e) {
            const auto& span = analysis.spans()[analysis.edges()[e].span];
            for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
                const bool start = side == geo::ReferenceEdgeSide::Start;
                const auto id = start ? span.start : span.end;
                checkEnclosure(analysis.events().occurrences()[id.value].parameter, parameters[2 * e + (start ? 0 : 1)]);
                CHECK_FALSE(analysis.terminal(e, side)); // In particular, E0 alone has no authorized trim ends.
                bool paired = false;
                for (const auto& event : analysis.events().pairs()) {
                    if (event.first.value != id.value && event.second.value != id.value) { continue; }
                    const auto partner = event.first.value == id.value ? event.second : event.first;
                    REQUIRE(analysis.events().occurrences()[partner.value].role == geo::ReferenceRole::Own);
                    const auto& incidence = analysis.occurrenceIncidence()[partner.value];
                    CHECK((start ? incidence.incoming : incidence.outgoing) != noTerminal); paired = true;
                }
                CHECK(paired);
            }
        }
        REQUIRE(analysis.events().seam());
        const auto node = analysis.events().occurrences()[analysis.events().seam()->start.value].node;
        CHECK(analysis.incidence()[node.value].hiddenPoint);
    }
}

TEST_CASE("through event is not a terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    for (const double ratio : {1.0, .5}) {
        for (const bool reversed : {false, true}) {
            const auto source = terminalSource(basis(5, ratio), reversed);
            const auto result = terminalGraph(source, 3);
            const auto& analysis = *result.analysis; checkTerminalMetadata(analysis);
            REQUIRE(analysis.events().seam());
            REQUIRE(analysis.events().freeEnds().empty());
            REQUIRE(analysis.edges().size() == 1);
            const auto& seam = *analysis.events().seam();
            const auto& first = analysis.occurrenceIncidence()[seam.start.value];
            const auto& last = analysis.occurrenceIncidence()[seam.end.value];
            REQUIRE(first.outgoing == 0); REQUIRE(last.incoming == 0);
            CHECK(first.incoming == noTerminal); CHECK(last.outgoing == noTerminal);
            const auto& start = analysis.events().occurrences()[seam.start.value];
            const auto& end = analysis.events().occurrences()[seam.end.value];
            REQUIRE(start.node.value == end.node.value);
            const auto& physical = analysis.incidence()[start.node.value];
            REQUIRE(physical.incoming.size() == 1); REQUIRE(physical.outgoing.size() == 1);
            CHECK_FALSE(physical.hiddenPoint); CHECK_FALSE(physical.trimBoundary);
            CHECK_FALSE(analysis.terminal(0, geo::ReferenceEdgeSide::Start));
            CHECK_FALSE(analysis.terminal(0, geo::ReferenceEdgeSide::End));
        }
    }
}

TEST_CASE("wrong paired occurrence orientation is not a terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    const auto result = terminalGraph(basis(100, .05, M_PI / 12, 7 * M_PI / 4), -4);
    const auto& analysis = *result.analysis;
    std::size_t checked = 0;
    for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
        for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
            const auto* terminal = analysis.terminal(e, side);
            if (!terminal || terminal->kind != geo::ReferenceTerminalKind::PairTrim) { continue; }
            const auto wrongSide = side == geo::ReferenceEdgeSide::Start ? geo::ReferenceEdgeSide::End : geo::ReferenceEdgeSide::Start;
            const auto* wrong = analysis.terminal(e, wrongSide);
            CHECK((!wrong || wrong->occurrence.value != terminal->occurrence.value));
            const auto& partner = analysis.occurrenceIncidence()[terminal->partner.value];
            CHECK(partner.incoming == noTerminal); CHECK(partner.outgoing == noTerminal);
            CHECK_FALSE(analysis.terminal(partner.incoming, wrongSide)); ++checked;
        }
    }
    CHECK(checked == 1);
}

TEST_CASE("hidden simple cusp is not a terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    const auto source = basis(100, .05, M_PI / 12, 7 * M_PI / 4);
    const auto result = terminalGraph(source, -4); const auto& analysis = *result.analysis;
    std::size_t hidden = 0;
    for (const auto& critical : analysis.events().criticals()) {
        if (critical.kind != geo::CriticalKind::SimpleCusp) { continue; }
        const auto& occurrence = analysis.events().occurrences()[critical.occurrence.value];
        REQUIRE(analysis.incidence()[occurrence.node.value].hiddenPoint);
        const auto& incidence = analysis.occurrenceIncidence()[critical.occurrence.value];
        CHECK(incidence.incoming == noTerminal); CHECK(incidence.outgoing == noTerminal);
        const double t = occurrence.parameter.lo() + (occurrence.parameter.hi() - occurrence.parameter.lo()) / 2;
        CHECK_FALSE(componentVisibilityOracle(source, -4, analysis.events().providers().frame(), t));
        for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
            for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
                const auto* terminal = analysis.terminal(e, side);
                CHECK((!terminal || terminal->occurrence.value != critical.occurrence.value));
            }
        }
        ++hidden;
    }
    CHECK(hidden > 0);
}

TEST_CASE("arbitrary interior point is not a terminal", "[lc-offsetcurve][geometry][reference-terminals]") {
    const auto result = terminalGraph(basis(1, 1, .25, .2501), 1); const auto& analysis = *result.analysis;
    const double interior = analysis.events().providers().frame().parameterEnd() / 2;
    for (const auto& occurrence : analysis.events().occurrences()) {
        if (occurrence.role == geo::ReferenceRole::Own) { CHECK_FALSE(occurrence.parameter.contains(interior)); }
    }
    for (std::size_t e = 0; e < analysis.edges().size(); ++e) {
        for (const auto side : {geo::ReferenceEdgeSide::Start, geo::ReferenceEdgeSide::End}) {
            const auto* terminal = analysis.terminal(e, side); REQUIRE(terminal);
            CHECK_FALSE(analysis.events().occurrences()[terminal->occurrence.value].parameter.contains(interior));
        }
    }
    // Only issued edge/side identities can be queried; no coordinate-based promotion exists.
    CHECK_FALSE(analysis.terminal(analysis.edges().size(), geo::ReferenceEdgeSide::Start));
    CHECK_FALSE(analysis.terminal(0, static_cast<geo::ReferenceEdgeSide>(99)));
}

TEST_CASE("Reference stationary root bands retain a complete weak-monotone projection proof",
          "[lc-offsetcurve][geometry][reference-projection]") {
    const auto source = basis(100, .5, 2.6, 3.6);
    geo::WorkBudget budget;
    const auto prepared = geo::prepareReferenceProviders(source, -25, budget);
    REQUIRE(prepared.status == LC_IntersectionStatus::Ok); REQUIRE(prepared.provider);
    const auto& provider = *prepared.provider;
    LC_Interval bound;
    REQUIRE(provider.boundOwnProjectedDerivative(0, 1, LC_Interval::point(0), LC_Interval::point(-1), bound));
    CHECK(bound.lo() == 0); CHECK(bound.hi() > 0);
    for (unsigned i = 0; i <= 128; ++i) {
        checkEnclosure(bound, -referenceOracle(source, provider.frame(), -25, double(i)/128, true)[3]);
    }
    for (const auto& bad : {LC_Interval{}, LC_Interval::point(std::numeric_limits<double>::infinity())}) {
        bound = LC_Interval::point(123);
        CHECK_FALSE(provider.boundOwnProjectedDerivative(0, 1, bad, LC_Interval::point(1), bound));
        CHECK_FALSE(bound.isValid());
    }
    CHECK_FALSE(provider.boundOwnProjectedDerivative(-1, 1, LC_Interval::point(0), LC_Interval::point(-1), bound));
    CHECK_FALSE(bound.isValid());
}

TEST_CASE("Critical constant-factor exclusion spans nonadjacent stationary regions but no diagonal continuum",
          "[lc-offsetcurve][geometry][reference-projection]") {
    const auto source = basis(100, .5, 2.6, 3.6);
    geo::WorkBudget budget;
    const auto critical = geo::analyseCritical(source, -25, budget);
    REQUIRE(critical.status == LC_IntersectionStatus::Ok); REQUIRE(critical.adapter);
    REQUIRE(critical.adapter->regime() == geo::CriticalRegime::MinimumStationary);
    const auto& segments = critical.adapter->segments(); REQUIRE(segments.size() == 3);
    const auto domain = LC_IntersectionDomain{0, 2, LC_Interval::hull(segments[0].t0, segments[0].t1),
        LC_Interval::hull(segments[2].t0, segments[2].t1)};
    const auto certificate = critical.adapter->certifyIntersection(domain);
    CHECK(certificate.outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded);
    CHECK(certificate.proof == LC_IntersectionProof::AnalyticExclusion);
    const auto continuum = critical.adapter->certifyIntersection({0, 0, domain.parameterA, domain.parameterA});
    CHECK(continuum.outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    const Quad pi = boost::math::constants::pi<Quad>();
    CHECK(Quad(source.angle2)-Quad(source.angle1) < pi);
    // F=1-25*5000/s^3 >=0 because s>=50, with only the isolated major-axis zero.
    CHECK(Quad(25)*5000 == Quad(50)*50*50);
    CHECK(-sin(Quad(source.angle1)) < 0); CHECK(-sin(Quad(source.angle2)) > 0);
    CHECK(cos(Quad(source.angle1)) < 0); CHECK(cos(Quad(source.angle2)) < 0);
}
