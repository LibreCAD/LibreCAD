/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Ellipse offset reference providers and contacts.

#include "lc_offsetcurve_geometry_fixture.h"

TEST_CASE("Reference providers own contiguous role layouts without exposing construction credentials",
          "[lc-offsetcurve][geometry][reference-providers]") {
    static_assert(!std::is_default_constructible_v<geo::ReferenceProviders>);
    static_assert(!std::is_copy_constructible_v<geo::ReferenceProviders>);
    static_assert(!std::is_move_constructible_v<geo::ReferenceProviders>);
    static_assert(!std::is_constructible_v<geo::ReferenceProviders, geo::CriticalOccurrenceSnapshot>);
    static_assert(std::is_convertible_v<std::unique_ptr<const geo::ReferenceProviders>,
                                        std::unique_ptr<const LC_ParametricCurves>>);
    for (const bool reversed : {false, true}) {
        for (const bool whole : {false, true}) {
            for (const double delta : {-1.0, 1.0}) {
                const auto data = whole ? basis(10.0, 0.5, 0.0, 0.0, reversed) :
                    reversed ? basis(10.0, 0.5, 2.0, 0.2, true) : basis(10.0, 0.5, 0.2, 2.0);
                CAPTURE(reversed, whole, delta);
                geo::WorkBudget budget;
                const auto result = geo::prepareReferenceProviders(data, delta, budget);
                REQUIRE(result.status == LC_IntersectionStatus::Ok);
                REQUIRE(result.provider);
                REQUIRE(result.ownCritical);
                REQUIRE(result.oppositeCritical);
                CHECK(result.reason == geo::ReferencePreparationReason::None);
                checkProviderLayout(*result.provider, whole, false);
                checkWork(result.work, budget.consumed());
            }
        }
    }
}

TEST_CASE("Reference cutter jets enclose independent exact geometry over points and partial ranges",
          "[lc-offsetcurve][geometry][reference-providers]") {
    for (const double magnitude : {1e-280, 10.0, 1e280}) {
        for (const bool reversed : {false, true}) {
            for (const bool wrapped : {false, true}) {
                auto data = wrapped ? (reversed ? basis(magnitude, 0.5, 0.2, 5.8, true) :
                                                    basis(magnitude, 0.5, 5.8, 0.2)) :
                    reversed ? basis(magnitude, 0.5, 2.0, 0.2, true) : basis(magnitude, 0.5, 0.2, 2.0);
                data.majorP = {0.6 * magnitude, 0.8 * magnitude};
                data.center = {1e300, -1e300};
                const double delta = 0.1 * magnitude;
                CAPTURE(magnitude, reversed, wrapped);
                geo::WorkBudget budget;
                const auto prepared = geo::prepareReferenceProviders(data, delta, budget);
                REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
                const auto& provider = *prepared.provider;
                for (const bool start : {false, true}) {
                    const auto role = start ? geo::ReferenceRole::StartCutter : geo::ReferenceRole::EndCutter;
                    const auto indices = roleSegments(provider, role);
                    REQUIRE(indices.size() == 2);
                    for (const std::size_t index : indices) {
                        const auto segment = provider.segments()[index];
                        for (unsigned i = 0; i <= 32; ++i) {
                            const double u = segment.t0 + (segment.t1 - segment.t0) * (double(i) / 32.0);
                            LC_CurveJetBounds point;
                            REQUIRE(provider.boundJet(index, u, u, point));
                            checkCutterEnclosure(point, cutterOracle(data, provider.frame().scale(), delta, start, u));
                            RS_Vector seed, derivative;
                            REQUIRE(provider.evaluate(index, u, seed, derivative));
                            REQUIRE(geo::isFinite2D(seed));
                            REQUIRE(geo::isFinite2D(derivative));
                            CHECK(point.x.contains(seed.x));
                            CHECK(point.y.contains(seed.y));
                            CHECK(point.dx.contains(derivative.x));
                            CHECK(point.dy.contains(derivative.y));
                            if (i == 32) { continue; }
                            const double end = segment.t0 + (segment.t1 - segment.t0) * (double(i + 1) / 32.0);
                            LC_CurveJetBounds range;
                            REQUIRE(provider.boundJet(index, u, end, range));
                            for (const double t : {u, 0.5 * u + 0.5 * end, end}) {
                                checkCutterEnclosure(range, cutterOracle(data, provider.frame().scale(), delta, start, t));
                            }
                        }
                        LC_CurveJetBounds wholePiece;
                        REQUIRE(provider.boundJet(index, segment.t0, segment.t1, wholePiece));
                        for (unsigned i = 0; i <= 16; ++i) {
                            const double u = segment.t0 + (segment.t1 - segment.t0) * (double(i) / 16.0);
                            checkCutterEnclosure(wholePiece, cutterOracle(data, provider.frame().scale(), delta, start, u));
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Reference cutter true pi endpoints and half join have continuous two sided jet limits",
          "[lc-offsetcurve][geometry][reference-providers]") {
    for (const bool reversed : {false, true}) {
        const auto data = reversed ? basis(10.0, 0.5, 2.0, 0.0, true) : basis(10.0, 0.5, 0.0, 2.0);
        geo::WorkBudget budget;
        const auto result = geo::prepareReferenceProviders(data, -1.0, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        const auto& provider = *result.provider;
        for (const bool start : {false, true}) {
            const auto indices = roleSegments(provider, start ? geo::ReferenceRole::StartCutter :
                                                               geo::ReferenceRole::EndCutter);
            REQUIRE(indices.size() == 2);
            for (const double u : {0.0, 0.5, 1.0}) {
                const std::size_t index = indices[u <= 0.5 ? 0 : 1];
                LC_CurveJetBounds point, neighborhood;
                REQUIRE(provider.boundJet(index, u, u, point));
                const double lo = u == 0.0 ? u : std::nextafter(u, 0.0);
                const double hi = u == 0.5 ? u : u == 1.0 ? u : std::nextafter(u, 1.0);
                REQUIRE(provider.boundJet(index, lo, hi, neighborhood));
                const auto oracle = cutterOracle(data, provider.frame().scale(), -1.0, start, u);
                checkCutterEnclosure(point, oracle);
                checkCutterEnclosure(neighborhood, oracle);
            }
            LC_CurveJetBounds left, right;
            REQUIRE(provider.boundJet(indices[0], std::nextafter(0.5, 0.0), 0.5, left));
            REQUIRE(provider.boundJet(indices[1], 0.5, std::nextafter(0.5, 1.0), right));
            const auto join = cutterOracle(data, provider.frame().scale(), -1.0, start, 0.5);
            checkCutterEnclosure(left, join);
            checkCutterEnclosure(right, join);
            const double endpointT = start ? 0.0 : provider.frame().parameterEnd();
            for (const double u : {0.0, 1.0}) {
                const double physical = u == 0.0 ? 1.0 : -1.0;
                const auto endpoint = referenceOracle(data, provider.frame(), physical, endpointT, true);
                const auto cap = cutterOracle(data, provider.frame().scale(), -1.0, start, u);
                CHECK(abs(cap[0] - CriticalFloat(endpoint[0])) < CriticalFloat("1e-30"));
                CHECK(abs(cap[1] - CriticalFloat(endpoint[1])) < CriticalFloat("1e-30"));
            }
        }
    }
}

TEST_CASE("Reference provider strict hooks remap both directions without leaking local segment indices",
          "[lc-offsetcurve][geometry][reference-providers]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const auto data = basis(100.0, 0.5, 0.0, 2.0);
    geo::WorkBudget budget;
    const auto prepared = geo::prepareReferenceProviders(data, 30.0, budget);
    REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
    const auto& provider = *prepared.provider;
    for (const bool own : {false, true}) {
        geo::WorkBudget separate;
        const auto child = geo::analyseCritical(data, own ? 30.0 : -30.0, separate);
        REQUIRE(child.status == LC_IntersectionStatus::Ok);
        const auto indices = roleSegments(provider, own ? geo::ReferenceRole::Own : geo::ReferenceRole::Opposite);
        REQUIRE(indices.size() == child.adapter->segments().size());
        std::size_t certified = 0;
        for (std::size_t i = 0; i < indices.size(); ++i) {
            const auto piece = child.adapter->segments()[i];
            const LC_Interval interval = LC_Interval::hull(piece.t0, piece.t1);
            const auto localLeaf = child.adapter->certifyInjective(i, interval);
            const auto globalLeaf = provider.certifyInjective(indices[i], interval);
            REQUIRE(localLeaf.available);
            REQUIRE(globalLeaf.available);
            CHECK(globalLeaf.segment == indices[i]);
            CHECK(globalLeaf.parameter.lo() == localLeaf.parameter.lo());
            CHECK(globalLeaf.parameter.hi() == localLeaf.parameter.hi());
            LC_CurveJetBounds bounds;
            const double middle = 0.5 * piece.t0 + 0.5 * piece.t1;
            REQUIRE(provider.boundJet(indices[i], middle, middle, bounds));
            checkEnclosure(bounds, referenceOracle(data, provider.frame(), own ? 30.0 : -30.0, middle, true));
            if (i + 1 == indices.size()) { continue; }
            const double end = piece.t1;
            LC_IntersectionDomain local{i, i + 1,
                LC_Interval::hull(std::nextafter(end, piece.t0), end),
                LC_Interval::hull(end, std::nextafter(end, child.adapter->segments()[i + 1].t1))};
            for (const bool swap : {false, true}) {
                if (swap) {
                    std::swap(local.segmentA, local.segmentB);
                    std::swap(local.parameterA, local.parameterB);
                }
                const auto expected = child.adapter->certifyIntersection(local);
                const LC_IntersectionDomain global{indices[local.segmentA], indices[local.segmentB],
                    local.parameterA, local.parameterB};
                const auto actual = provider.certifyIntersection(global);
                CHECK(actual.outcome == expected.outcome);
                if (expected.outcome == Outcome::Unavailable) { continue; }
                ++certified;
                CHECK(actual.proof == expected.proof);
                CHECK(actual.proofDomain.segmentA == global.segmentA);
                CHECK(actual.proofDomain.segmentB == global.segmentB);
                CHECK(actual.proofDomain.parameterA.lo() == expected.proofDomain.parameterA.lo());
                CHECK(actual.proofDomain.parameterA.hi() == expected.proofDomain.parameterA.hi());
                CHECK(actual.proofDomain.parameterB.lo() == expected.proofDomain.parameterB.lo());
                CHECK(actual.proofDomain.parameterB.hi() == expected.proofDomain.parameterB.hi());
            }
        }
        CHECK(certified > 0);
    }
    for (const auto role : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
        const auto indices = roleSegments(provider, role);
        REQUIRE(indices.size() == 2);
        const auto first = provider.certifyInjective(indices[0], LC_Interval::hull(0.0, 0.5));
        const auto second = provider.certifyInjective(indices[1], LC_Interval::hull(0.5, 1.0));
        CHECK(first.available);
        CHECK(second.available);
        for (const bool swap : {false, true}) {
            const LC_IntersectionDomain joint{indices[swap ? 1 : 0], indices[swap ? 0 : 1],
                LC_Interval::hull(swap ? 0.5 : 0.0, swap ? 1.0 : 0.5),
                LC_Interval::hull(swap ? 0.0 : 0.5, swap ? 0.5 : 1.0)};
            const auto proof = provider.certifyIntersection(joint);
            REQUIRE(proof.outcome == Outcome::Excluded);
            CHECK(proof.proof == LC_IntersectionProof::AnalyticExclusion);
            CHECK(proof.proofDomain.segmentA == joint.segmentA);
            CHECK(proof.proofDomain.segmentB == joint.segmentB);
        }
        const LC_IntersectionDomain diagonal{indices[0], indices[0], LC_Interval::hull(0.1, 0.3),
                                             LC_Interval::hull(0.2, 0.4)};
        CHECK(provider.certifyIntersection(diagonal).outcome == Outcome::Unavailable);
    }
}

TEST_CASE("Reference support exclusions cover only factory qualified opposite roles",
          "[lc-offsetcurve][geometry][reference-providers]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    for (const bool reversed : {false, true}) {
        for (const double delta : {-1.0, 1.0}) {
            const auto data = reversed ? basis(10.0, 0.5, 0.2, 5.8, true) : basis(10.0, 0.5, 5.8, 0.2);
            geo::WorkBudget budget;
            const auto result = geo::prepareReferenceProviders(data, delta, budget);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            const auto& provider = *result.provider;
            const auto own = roleSegments(provider, geo::ReferenceRole::Own);
            const auto opposite = roleSegments(provider, geo::ReferenceRole::Opposite);
            for (const auto i : own) {
                for (const auto j : opposite) {
                    for (const bool swap : {false, true}) {
                        const auto a = swap ? j : i, b = swap ? i : j;
                        const auto sa = provider.segments()[a], sb = provider.segments()[b];
                        const LC_IntersectionDomain domain{a, b, LC_Interval::hull(sa.t0, sa.t1),
                                                               LC_Interval::hull(sb.t0, sb.t1)};
                        const auto certificate = provider.certifyIntersection(domain);
                        REQUIRE(certificate.outcome == Outcome::Excluded);
                        CHECK(certificate.proof == LC_IntersectionProof::AnalyticExclusion);
                        CHECK(certificate.proofDomain.segmentA == a);
                        CHECK(certificate.proofDomain.segmentB == b);
                        CHECK(certificate.proofDomain.parameterA.lo() == sa.t0);
                        CHECK(certificate.proofDomain.parameterA.hi() == sa.t1);
                        CHECK(certificate.proofDomain.parameterB.lo() == sb.t0);
                        CHECK(certificate.proofDomain.parameterB.hi() == sb.t1);
                    }
                }
            }
            const auto cap = roleSegments(provider, geo::ReferenceRole::StartCutter);
            REQUIRE_FALSE(cap.empty());
            for (const auto offset : {own.front(), opposite.front()}) {
                const auto piece = provider.segments()[offset];
                const LC_IntersectionDomain box{offset, cap[0], LC_Interval::hull(piece.t0, piece.t1),
                                                LC_Interval::hull(0.0, 0.5)};
                CHECK(provider.certifyIntersection(box).outcome == Outcome::Unavailable);
            }
            const auto otherCap = roleSegments(provider, geo::ReferenceRole::EndCutter);
            CHECK(provider.certifyIntersection({cap[0], otherCap[0], LC_Interval::hull(0.0, 0.5),
                LC_Interval::hull(0.0, 0.5)}).outcome == Outcome::Unavailable);
        }
    }
}

TEST_CASE("Reference providers clear every output on invalid indices and parameter domains",
          "[lc-offsetcurve][geometry][reference-providers]") {
    const auto data = basis(10.0, 0.5, 0.0, 2.0);
    geo::WorkBudget budget;
    const auto result = geo::prepareReferenceProviders(data, 1.0, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    const auto& provider = *result.provider;
    const auto saved = budget.consumed();
    const auto cap = roleSegments(provider, geo::ReferenceRole::StartCutter);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    struct Request { std::size_t index; double a, b; };
    const std::array<Request, 8> invalid{{
        {provider.segments().size(), 0.0, 0.0}, {std::size_t(-1), 0.0, 0.0},
        {cap[0], nan, 0.1}, {cap[0], 0.0, inf}, {cap[0], -0.1, 0.1},
        {cap[0], 0.4, 0.6}, {cap[1], 0.4, 0.6}, {cap[0], 0.3, 0.1}}};
    for (const auto request : invalid) {
        CAPTURE(request.index, request.a, request.b);
        LC_CurveJetBounds bounds;
        REQUIRE(provider.boundJet(cap[0], 0.2, 0.3, bounds));
        CHECK_FALSE(provider.boundJet(request.index, request.a, request.b, bounds));
        checkCleared(bounds);
        LC_Interval x = LC_Interval::point(1.0), y = x, dx = x, dy = x;
        CHECK_FALSE(provider.bound(request.index, request.a, request.b, x, y, dx, dy));
        CHECK_FALSE(x.isValid());
        CHECK_FALSE(y.isValid());
        CHECK_FALSE(dx.isValid());
        CHECK_FALSE(dy.isValid());
    }
    for (const auto request : {Request{provider.segments().size(), 0.0, 0.0}, Request{cap[0], nan, nan},
                               Request{cap[0], -0.1, -0.1}, Request{cap[0], 0.6, 0.6}}) {
        RS_Vector point{1.0, 2.0}, derivative{3.0, 4.0};
        CHECK_FALSE(provider.evaluate(request.index, request.a, point, derivative));
        CHECK_FALSE(point.valid);
        CHECK_FALSE(derivative.valid);
    }
    for (const auto interval : {LC_Interval{}, LC_Interval::hull(-0.1, 0.1), LC_Interval::hull(0.4, 0.6),
                                LC_Interval::hull(0.0, inf)}) {
        const auto leaf = provider.certifyInjective(cap[0], interval);
        CHECK_FALSE(leaf.available);
        CHECK_FALSE(leaf.parameter.isValid());
        checkUnavailableProviderProof(provider.certifyIntersection({cap[0], cap[1], interval,
                                                                   LC_Interval::hull(0.5, 0.6)}));
    }
    CHECK_FALSE(provider.certifyInjective(std::size_t(-1), LC_Interval::point(0.0)).available);
    checkUnavailableProviderProof(provider.certifyIntersection({std::size_t(-1), cap[0], LC_Interval::point(0.0),
                                                                LC_Interval::point(0.0)}));
    checkWork(budget.consumed(), saved); // Prepared hooks/queries never spend a second hidden budget.
}

TEST_CASE("Reference providers omit only the exact trusted collapsed opposite circle",
          "[lc-offsetcurve][geometry][reference-providers]") {
    for (const bool reversed : {false, true}) {
        for (const bool whole : {false, true}) {
            auto data = whole ? basis(5.0, 1.0, 0.0, 0.0, reversed) :
                reversed ? basis(5.0, 1.0, 2.0, 0.2, true) : basis(5.0, 1.0, 0.2, 2.0);
            data.majorP = {3.0, 4.0};
            geo::WorkBudget budget;
            const auto result = geo::prepareReferenceProviders(data, 5.0, budget);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            REQUIRE(result.provider);
            REQUIRE(result.ownCritical);
            CHECK_FALSE(result.oppositeCritical);
            checkProviderLayout(*result.provider, whole, true);
            geo::WorkBudget collapseBudget;
            const auto ownCollapse = geo::prepareReferenceProviders(data, -5.0, collapseBudget);
            CHECK(ownCollapse.status == LC_IntersectionStatus::AmbiguousTopology);
            CHECK(ownCollapse.reason == geo::ReferencePreparationReason::CollapsedCircle);
            checkNoProviders(ownCollapse, collapseBudget);
        }
    }
    for (const double delta : {std::nextafter(5.0, 0.0), std::nextafter(5.0, 10.0)}) {
        auto data = basis(5.0, 1.0);
        data.majorP = {3.0, 4.0};
        geo::WorkBudget budget;
        const auto result = geo::prepareReferenceProviders(data, delta, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.oppositeCritical);
        checkProviderLayout(*result.provider, true, false);
    }
    geo::WorkBudget nonunitBudget;
    const auto nonunit = geo::prepareReferenceProviders(basis(5.0, 0.5), 5.0, nonunitBudget);
    REQUIRE(nonunit.status == LC_IntersectionStatus::Ok);
    REQUIRE(nonunit.oppositeCritical);
    CHECK(nonunit.provider->oppositeDisposition() == geo::OppositeDisposition::Present);
    CHECK(nonunit.provider->branchFor(geo::ReferenceRole::Opposite));
}

TEST_CASE("Reference provider failures never masquerade as qualified collapsed omission",
          "[lc-offsetcurve][geometry][reference-providers]") {
    auto data = basis(5.0, 1.0);
    data.majorP = {3.0, 4.0};
    geo::WorkBudget measure;
    const auto own = geo::analyseCriticalRetained(data, 5.0, measure);
    REQUIRE(own.status == LC_IntersectionStatus::Ok);
    LC_OffsetCheckLimits limits;
    limits.maxVertices = own.work.vertices;
    limits.maxDistancePairs = own.work.distancePairs;
    geo::WorkBudget exhausted{limits};
    const auto failed = geo::prepareReferenceProviders(data, 5.0, exhausted);
    CHECK(failed.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(failed.reason == geo::ReferencePreparationReason::None);
    checkNoProviders(failed, exhausted);
    checkWork(failed.work, own.work);
    geo::WorkBudget invalidBudget;
    for (const double delta : {0.0, -0.0, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()}) {
        const auto invalid = geo::prepareReferenceProviders(data, delta, invalidBudget);
        CHECK(invalid.status == LC_IntersectionStatus::InvalidInput);
        checkNoProviders(invalid, invalidBudget);
        checkWork(invalid.work, {});
    }
    auto invalid = data;
    invalid.ratio = 2.0;
    const auto invalidBasis = geo::prepareReferenceProviders(invalid, 5.0, invalidBudget);
    CHECK(invalidBasis.status == LC_IntersectionStatus::InvalidInput);
    checkNoProviders(invalidBasis, invalidBudget);
    CHECK(invalidBasis.reason == geo::ReferencePreparationReason::None);
    geo::WorkBudget invalidLimits{LC_OffsetCheckLimits{1, 1, 1, 0}};
    const auto invalidAllowance = geo::prepareReferenceProviders(data, 5.0, invalidLimits);
    CHECK(invalidAllowance.status == LC_IntersectionStatus::InvalidInput);
    checkNoProviders(invalidAllowance, invalidLimits);
}

TEST_CASE("Reference provider metadata obeys exact one less and pre spent shared ceilings",
          "[lc-offsetcurve][geometry][reference-providers]") {
    for (const bool whole : {false, true}) {
        for (const bool collapsed : {false, true}) {
            const auto data = collapsed ? (whole ? basis(5.0, 1.0) : basis(5.0, 1.0, 0.0, 2.0)) :
                whole ? basis(10.0, 0.5) : basis(10.0, 0.5, 0.0, 2.0);
            const double distance = collapsed ? 5.0 : 1.0;
            geo::WorkBudget analyses;
            const auto own = geo::analyseCriticalRetained(data, distance, analyses);
            REQUIRE(own.status == LC_IntersectionStatus::Ok);
            const auto opposite = geo::analyseCriticalRetained(data, -distance, analyses);
            REQUIRE(opposite.status == (collapsed ? LC_IntersectionStatus::AmbiguousTopology : LC_IntersectionStatus::Ok));
            const auto before = analyses.consumed();
            geo::WorkBudget measured;
            const auto baseline = geo::prepareReferenceProviders(data, distance, measured);
            REQUIRE(baseline.status == LC_IntersectionStatus::Ok);
            const std::size_t c = whole ? 0 : 2;
            const std::size_t s = baseline.provider->segments().size();
            CHECK(baseline.work.vertices == before.vertices + 3 + c + s);
            CHECK(baseline.work.distancePairs == before.distancePairs + 1 + 4 * c + s);
            CHECK(baseline.work.deepest == before.deepest);
            CHECK(baseline.work.cacheSpans == before.cacheSpans);
            for (const bool prespent : {false, true}) {
                const std::size_t spentV = prespent ? 5 : 0, spentP = prespent ? 7 : 0;
                for (int cap = 0; cap < 3; ++cap) {
                    CAPTURE(whole, collapsed, prespent, cap, s);
                    LC_OffsetCheckLimits limits;
                    limits.maxCacheSpans = 2;
                    limits.maxVertices = baseline.work.vertices + spentV - (cap == 1 ? 1 : 0);
                    limits.maxDistancePairs = baseline.work.distancePairs + spentP - (cap == 2 ? 1 : 0);
                    geo::WorkBudget budget{limits};
                    if (prespent) {
                        REQUIRE(budget.consumePieces(1));
                        REQUIRE(budget.consumeVertices(spentV));
                        REQUIRE(budget.consumePairs(spentP));
                        REQUIRE(budget.checkDepth(15));
                    }
                    const auto result = geo::prepareReferenceProviders(data, distance, budget);
                    CHECK(result.status == (cap == 0 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
                    CHECK(result.work.vertices <= limits.maxVertices);
                    CHECK(result.work.distancePairs <= limits.maxDistancePairs);
                    CHECK(result.work.deepest == (prespent ? 15 : before.deepest));
                    checkWork(result.work, budget.consumed());
                    if (cap == 0) {
                        REQUIRE(result.provider);
                        CHECK(result.work.vertices == baseline.work.vertices + spentV);
                        CHECK(result.work.distancePairs == baseline.work.distancePairs + spentP);
                        CHECK(result.work.cacheSpans == std::size_t(prespent));
                    } else {
                        checkNoProviders(result, budget);
                        const auto saved = budget.consumed();
                        const auto again = geo::prepareReferenceProviders(data, distance, budget);
                        CHECK(again.status == LC_IntersectionStatus::LimitExceeded);
                        checkNoProviders(again, budget);
                        checkWork(again.work, saved);
                    }
                }
            }
        }
    }
}

TEST_CASE("Reference provider failed entered stages retain only actual admitted pair work",
          "[lc-offsetcurve][geometry][reference-providers][budget-core]") {
    const auto data = basis(10.0, 0.5, 0.0, 2.0);
    geo::WorkBudget measure;
    REQUIRE(geo::analyseCriticalRetained(data, 1.0, measure).status == LC_IntersectionStatus::Ok);
    REQUIRE(geo::analyseCriticalRetained(data, -1.0, measure).status == LC_IntersectionStatus::Ok);
    const auto before = measure.consumed();
    geo::WorkBudget completeBudget;
    const auto complete = geo::prepareReferenceProviders(data, 1.0, completeBudget);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok);
    const auto s = complete.provider->segments().size();
    // P1 common proof; two groups of normalization + three fixed cap checks; then S map validations.
    for (std::size_t allowed = 0; allowed < 9 + s; ++allowed) {
        CAPTURE(allowed, s);
        LC_OffsetCheckLimits limits;
        limits.maxDistancePairs = before.distancePairs + allowed;
        geo::WorkBudget budget{limits};
        const auto result = geo::prepareReferenceProviders(data, 1.0, budget);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
        checkNoProviders(result, budget);
        auto expected = before;
        auto remaining = allowed;
        const auto admit = [&](const std::size_t vertices, const std::size_t pairs) {
            if (pairs > remaining) { return false; }
            remaining -= pairs;
            expected.vertices += vertices;
            expected.distancePairs += pairs;
            return true;
        };
        bool completePrefix = admit(3, 1);
        for (std::size_t cap = 0; completePrefix && cap < 2; ++cap) {
            completePrefix = admit(1, 1);
            for (std::size_t check = 0; completePrefix && check < 3; ++check) {
                if (remaining == 0) { completePrefix = false; break; }
                --remaining;
                ++expected.distancePairs;
            }
        }
        if (completePrefix) {
            expected.vertices += s;
            for (std::size_t segment = 0; segment < s; ++segment) {
                if (remaining == 0) { break; }
                --remaining;
                ++expected.distancePairs;
            }
        }
        checkWork(result.work, expected);
    }
    for (const std::size_t allowed : {std::size_t{2}, std::size_t{3}, std::size_t{4}, std::size_t{4} + s}) {
        LC_OffsetCheckLimits limits;
        limits.maxVertices = before.vertices + allowed;
        geo::WorkBudget budget{limits};
        const auto result = geo::prepareReferenceProviders(data, 1.0, budget);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
        checkNoProviders(result, budget);
        const std::size_t admittedV = allowed == 2 ? 0 : allowed == 3 ? 3 : allowed == 4 ? 4 : 5;
        const std::size_t admittedP = allowed == 2 ? 0 : allowed == 3 ? 1 : allowed == 4 ? 5 : 9;
        CHECK(result.work.vertices == before.vertices + admittedV);
        CHECK(result.work.distancePairs == before.distancePairs + admittedP);
        CHECK(result.work.deepest == before.deepest);
    }
}

TEST_CASE("Reference collapsed omission verification is admitted after trusted critical analysis",
          "[lc-offsetcurve][geometry][reference-providers][budget-core]") {
    auto data = basis(5.0, 1.0);
    data.majorP = {3.0, 4.0};
    geo::WorkBudget base;
    REQUIRE(geo::analyseCriticalRetained(data, 5.0, base).status == LC_IntersectionStatus::Ok);
    const auto collapsed = geo::analyseCriticalRetained(data, -5.0, base);
    REQUIRE(collapsed.status == LC_IntersectionStatus::AmbiguousTopology);
    REQUIRE(collapsed.reason == geo::CriticalAnalysis::Reason::CollapsedCircle);
    LC_OffsetCheckLimits limits;
    limits.maxDistancePairs = base.consumed().distancePairs;
    geo::WorkBudget budget{limits};
    const auto result = geo::prepareReferenceProviders(data, 5.0, budget);
    CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(result.reason == geo::ReferencePreparationReason::None);
    checkNoProviders(result, budget);
    checkWork(result.work, base.consumed());
    CHECK(result.work.distancePairs == base.consumed().distancePairs);
}

TEST_CASE("Reference provider ownership can enter core while critical refiners remain independently alive",
          "[lc-offsetcurve][geometry][reference-providers]") {
    const auto data = basis(100.0, 0.5);
    geo::WorkBudget budget;
    auto prepared = geo::prepareReferenceProviders(data, 30.0, budget);
    REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
    REQUIRE(prepared.ownCritical);
    REQUIRE(prepared.oppositeCritical);
    REQUIRE(prepared.oppositeCritical->occurrenceCount() == 4);
    const auto handle = prepared.oppositeCritical->occurrenceHandle(0);
    const auto original = prepared.oppositeCritical->snapshot(handle);
    REQUIRE(original);
    const auto frame = prepared.provider->frame();
    const auto* view = prepared.provider.get();
    LC_IntersectionOptions options;
    options.tolerance = 1e-8;
    options.maxDepth = budget.depthLimit();
    options.maxLeafDepth = budget.depthLimit();
    options.maxBoxPairs = budget.remainingPairs();
    options.maxGeneratedItems = budget.remainingVertices();
    options.maxLeaves = budget.remainingVertices();
    options.anchoredBranches = 1;
    auto core = findCertifiedIntersections(std::move(prepared.provider), options);
    REQUIRE(budget.consumePairs(core.work.totalBoxPairs));
    REQUIRE(budget.consumeVertices(core.work.generatedItems));
    REQUIRE(budget.checkDepth(core.work.deepest()));
    REQUIRE(core.status == LC_IntersectionStatus::Ok);
    REQUIRE(core.session);
    CHECK(core.session->rootCount() == 0);
    LC_CurveJetBounds bounds;
    REQUIRE(view->boundJet(0, view->segments()[0].t0, view->segments()[0].t0, bounds));
    checkCriticalSnapshot(data, -30.0, frame, *original);
    core.session.reset(); // No borrowed composite/adapters survive in the critical session.
    const auto result = prepared.oppositeCritical->contract(handle, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.snapshot);
    CHECK(result.workSource == geo::CriticalWorkSource::CurrentBudget);
    checkCriticalSnapshot(data, -30.0, frame, *result.snapshot);
    CHECK(prepared.ownCritical->occurrenceCount() == 0);
    checkWork(result.work, budget.consumed());
}

TEST_CASE("Reference providers do not borrow input fields or require their issuing budget to stay alive",
          "[lc-offsetcurve][geometry][reference-providers]") {
    std::unique_ptr<const geo::ReferenceProviders> provider;
    std::unique_ptr<geo::CriticalRefinementSession> retained;
    geo::CriticalOccurrenceHandle handle;
    {
        auto data = basis(100.0, 0.5, 0.0, 2.0);
        geo::WorkBudget budget;
        auto result = geo::prepareReferenceProviders(data, 30.0, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.oppositeCritical->occurrenceCount() == 1);
        handle = result.oppositeCritical->occurrenceHandle(0);
        provider = std::move(result.provider);
        retained = std::move(result.oppositeCritical);
        data.majorP = {0.0, 0.0};
        data.ratio = -1.0;
        data.angle1 = std::numeric_limits<double>::quiet_NaN();
    }
    const auto cap = roleSegments(*provider, geo::ReferenceRole::EndCutter);
    LC_CurveJetBounds bounds;
    REQUIRE(provider->boundJet(cap[1], 0.75, 0.75, bounds));
    checkCutterEnclosure(bounds, cutterOracle(basis(100.0, 0.5, 0.0, 2.0), provider->frame().scale(), 30.0, false, 0.75));
    const auto snapshot = retained->snapshot(handle);
    REQUIRE(snapshot);
    geo::WorkBudget foreign;
    const auto rejected = retained->contract(handle, foreign);
    CHECK(rejected.status == LC_IntersectionStatus::InvalidInput);
    CHECK(rejected.workSource == geo::CriticalWorkSource::LastMatchingBudget);
    checkWork(rejected.entered, {});
    checkWork(foreign.consumed(), {});
    REQUIRE(retained->snapshot(handle));
    CHECK(retained->snapshot(handle)->occurrence.parameter.lo() == snapshot->occurrence.parameter.lo());
    CHECK(retained->snapshot(handle)->occurrence.parameter.hi() == snapshot->occurrence.parameter.hi());
}

TEST_CASE("Reference provider refusal preserves valid thin frame diagnostics without publishing geometry",
          "[lc-offsetcurve][geometry][reference-providers]") {
    const auto data = basis(1.0, 1e-300);
    REQUIRE(geo::ReferenceFrame::create(data, 1.0));
    geo::WorkBudget budget;
    const auto result = geo::prepareReferenceProviders(data, 1.0, budget);
    CHECK(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.reason == geo::ReferencePreparationReason::UnresolvedGeometry);
    checkNoProviders(result, budget);
    CHECK(result.work.vertices > 0);
    CHECK(result.work.distancePairs > 0);
}

TEST_CASE("Reference provider preparation carries actual critical depth and refuses one less without owners",
          "[lc-offsetcurve][geometry][reference-providers]") {
    for (const bool reversed : {false, true}) {
        const auto data = reversed ? basis(100.0, 0.5, 3.0, 0.0, true) : basis(100.0, 0.5, 0.0, 2.0);
        geo::WorkBudget baselineBudget;
        const auto baseline = geo::prepareReferenceProviders(data, 100.0, baselineBudget);
        REQUIRE(baseline.status == LC_IntersectionStatus::Ok);
        REQUIRE(baseline.work.deepest > 0);
        for (const bool oneLess : {false, true}) {
            LC_OffsetCheckLimits limits;
            limits.maxVertices = baseline.work.vertices;
            limits.maxDistancePairs = baseline.work.distancePairs;
            limits.maxDepth = baseline.work.deepest - (oneLess ? 1 : 0);
            geo::WorkBudget budget{limits};
            const auto result = geo::prepareReferenceProviders(data, 100.0, budget);
            CHECK(result.status == (oneLess ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
            CHECK(result.work.deepest <= limits.maxDepth);
            checkWork(result.work, budget.consumed());
            if (oneLess) {
                checkNoProviders(result, budget);
                CHECK(result.reason == geo::ReferencePreparationReason::None);
            } else {
                REQUIRE(result.provider);
                checkWork(result.work, baseline.work);
            }
        }
    }
}

TEST_CASE("Reference provider raw validation never repairs malformed source definitions",
          "[lc-offsetcurve][geometry][reference-providers]") {
    const auto original = basis(10.0, 0.5, 0.0, 2.0);
    for (int field = 0; field < 8; ++field) {
        auto data = original;
        switch (field) {
        case 0: data.majorP = {0.0, 0.0}; break;
        case 1: data.majorP.z = 1.0; break;
        case 2: data.center.z = 1.0; break;
        case 3: data.majorP.x = std::numeric_limits<double>::infinity(); break;
        case 4: data.ratio = 0.0; break;
        case 5: data.ratio = 1.5; break;
        case 6: data.angle1 = std::numeric_limits<double>::quiet_NaN(); break;
        case 7: data.angle2 = 7.0; break;
        }
        CAPTURE(field);
        const auto before = data;
        geo::WorkBudget budget;
        const auto result = geo::prepareReferenceProviders(data, 1.0, budget);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput);
        CHECK(result.reason == geo::ReferencePreparationReason::None);
        checkNoProviders(result, budget);
        checkWork(result.work, {});
        if (field != 6) { checkSameFields(data, before); }
        else { CHECK(std::isnan(data.angle1)); }
        CHECK(data.center.z == before.center.z);
        CHECK(data.majorP.z == before.majorP.z);
    }
}

TEST_CASE("Contact prepared providers certify both offset roles and ends without changing legacy hooks",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const bool reversed : {false, true}) {
        for (const double delta : {-1.0, 1.0}) {
            const auto data = reversed ? basis(10.0, 0.5, 2.0, 0.0, true) : basis(10.0, 0.5, 0.0, 2.0);
            geo::WorkBudget oldBudget, newBudget;
            const auto legacy = geo::prepareReferenceProviders(data, delta, oldBudget);
            auto contact = geo::prepareReferenceContactProviders(data, delta, newBudget);
            REQUIRE(legacy.status == LC_IntersectionStatus::Ok);
            REQUIRE(contact.status == LC_IntersectionStatus::Ok);
            checkProviderLayout(*contact.provider, false, false);
            for (const auto offset : {geo::ReferenceRole::Own, geo::ReferenceRole::Opposite}) {
                for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
                    CHECK_FALSE(legacy.provider->contactProofInterval(offset, cutter));
                    const auto box = constructionBox(*contact.provider, offset, cutter, delta);
                    checkConstructionProof(*contact.provider, box);
                    checkUnavailableProviderProof(legacy.provider->certifyIntersection(box.box));
                    const bool outer = offset == geo::ReferenceRole::Own ? delta > 0.0 : delta < 0.0;
                    const auto range = contact.provider->contactProofInterval(offset, cutter);
                    if (outer) {
                        CHECK(range->lo() == 0.0);
                        CHECK(range->hi() == contact.provider->frame().parameterEnd());
                    } else {
                        checkWholeRadialProof(*contact.provider, offset, cutter);
                    }
                }
            }
            checkWork(contact.work, newBudget.consumed());
        }
    }
}

TEST_CASE("Contact certificates exclude only complete cached boxes without the known construction point",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    geo::WorkBudget budget;
    const auto prepared = geo::prepareReferenceContactProviders(basis(10.0, 0.5, 0.0, 2.0), -1.0, budget);
    REQUIRE(prepared.status == LC_IntersectionStatus::Ok);
    const auto& provider = *prepared.provider;
    const auto work = budget.consumed();
    for (const auto offset : {geo::ReferenceRole::Own, geo::ReferenceRole::Opposite}) {
        for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
            const auto target = constructionBox(provider, offset, cutter, -1.0);
            for (const bool omitSource : {false, true}) {
                auto request = target.box;
                auto& interval = omitSource ? request.parameterA : request.parameterB;
                const double middle = 0.5 * interval.lo() + 0.5 * interval.hi();
                REQUIRE(interval.lo() < middle);
                REQUIRE(middle < interval.hi());
                const double endpoint = omitSource ? target.sourceEnd : target.capEnd;
                interval = endpoint == interval.lo() ? LC_Interval::hull(middle, interval.hi()) :
                    LC_Interval::hull(interval.lo(), middle);
                for (const bool swapped : {false, true}) {
                    const auto proof = provider.certifyIntersection(request);
                    REQUIRE(proof.outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded);
                    CHECK(proof.proof == LC_IntersectionProof::AnalyticExclusion);
                    CHECK(proof.proofDomain.segmentA == request.segmentA);
                    CHECK(proof.proofDomain.segmentB == request.segmentB);
                    CHECK(proof.proofDomain.parameterA.lo() == request.parameterA.lo());
                    CHECK(proof.proofDomain.parameterA.hi() == request.parameterA.hi());
                    CHECK(proof.proofDomain.parameterB.lo() == request.parameterB.lo());
                    CHECK(proof.proofDomain.parameterB.hi() == request.parameterB.hi());
                    if (!swapped) {
                        std::swap(request.segmentA, request.segmentB);
                        std::swap(request.parameterA, request.parameterB);
                    }
                }
            }
        }
    }
    checkWork(budget.consumed(), work);
}

TEST_CASE("Contact diagnostics are unavailable for invalid absent whole and legacy roles",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const bool collapsed : {false, true}) {
        for (const bool whole : {false, true}) {
            const auto data = collapsed ? (whole ? basis(5.0, 1.0) : basis(5.0, 1.0, 0.0, 2.0)) :
                whole ? basis() : basis(10.0, 0.5, 0.0, 2.0);
            geo::WorkBudget budget;
            const auto result = geo::prepareReferenceContactProviders(data, collapsed ? 5.0 : 1.0, budget);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            checkProviderLayout(*result.provider, whole, collapsed);
            for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
                CHECK(bool(result.provider->contactProofInterval(geo::ReferenceRole::Own, cutter)) == !whole);
                CHECK(bool(result.provider->contactProofInterval(geo::ReferenceRole::Opposite, cutter)) ==
                      (!whole && !collapsed));
            }
            CHECK_FALSE(result.provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::Own));
            CHECK_FALSE(result.provider->contactProofInterval(geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter));
            CHECK_FALSE(result.provider->contactProofInterval(static_cast<geo::ReferenceRole>(-1), geo::ReferenceRole::EndCutter));
            CHECK_FALSE(result.provider->contactProofInterval(geo::ReferenceRole::Own, static_cast<geo::ReferenceRole>(-1)));
            if (!whole) {
                auto copied = result.provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter);
                REQUIRE(copied);
                const auto original = *copied;
                copied = LC_Interval::hull(-100.0, 100.0);
                CHECK(result.provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter)->lo() == original.lo());
                CHECK(result.provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter)->hi() == original.hi());
            }
        }
    }
}

TEST_CASE("Contact radial neighborhoods qualify exact threshold and ULP adjacent minimum endpoints",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const double distance : {25.0, std::nextafter(25.0, 100.0)}) {
        for (const bool reversed : {false, true}) {
            const auto data = reversed ? basis(100.0, 0.5, 2.0, 0.0, true) : basis(100.0, 0.5, 0.0, 2.0);
            geo::WorkBudget budget;
            const auto result = geo::prepareReferenceContactProviders(data, -distance, budget);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            const auto& provider = *result.provider;
            const auto cutter = reversed ? geo::ReferenceRole::EndCutter : geo::ReferenceRole::StartCutter;
            const double endpoint = reversed ? provider.frame().parameterEnd() : 0.0;
            LC_Interval f, df;
            REQUIRE(provider.frame().boundOffsetFactor(endpoint, endpoint, f, df));
            CHECK(f.contains(0.0));
            const auto cache = provider.contactProofInterval(geo::ReferenceRole::Own, cutter);
            REQUIRE(cache);
            REQUIRE(cache->lo() < cache->hi());
            checkWholeRadialProof(provider, geo::ReferenceRole::Own, cutter);
            checkConstructionProof(provider, constructionBox(provider, geo::ReferenceRole::Own, cutter, -distance));
            for (unsigned i = 0; i <= 16; ++i) {
                const double t = cache->lo() + (cache->hi() - cache->lo()) * double(i) / 16.0;
                CHECK(radialDerivativeOracle(data, provider.frame(), !reversed, t) > 0);
            }
            if (distance > 25.0) {
                REQUIRE(result.ownCritical->occurrenceCount() == 1);
                const auto root = result.ownCritical->snapshot(result.ownCritical->occurrenceHandle(0));
                REQUIRE(root);
                if (reversed) { CHECK(root->occurrence.parameter.hi() < cache->lo()); }
                else { CHECK(cache->hi() < root->occurrence.parameter.lo()); }
            } else {
                REQUIRE(result.ownCritical->occurrenceCount() == 1);
                const auto stationary = result.ownCritical->snapshot(result.ownCritical->occurrenceHandle(0));
                REQUIRE(stationary);
                CHECK(stationary->occurrence.kind == geo::CriticalKind::CriticalStationary);
                CHECK(stationary->occurrence.parameter.lo() == endpoint);
                CHECK(stationary->occurrence.parameter.hi() == endpoint);
            }
        }
    }
}

TEST_CASE("Contact preparation refines clipped critical gaps without resetting canonical history",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const bool reversed : {false, true}) {
        const auto data = reversed ? basis(100.0, 0.5, 2.0, 0.7, true) : basis(100.0, 0.5, 0.7, 2.0);
        geo::WorkBudget oldBudget;
        const auto old = geo::prepareReferenceProviders(data, -100.0, oldBudget);
        REQUIRE(old.status == LC_IntersectionStatus::Ok);
        REQUIRE(old.ownCritical->occurrenceCount() == 1);
        const auto before = old.ownCritical->snapshot(old.ownCritical->occurrenceHandle(0));
        REQUIRE(before);
        const double end = old.provider->frame().parameterEnd();
        if (reversed) { REQUIRE(before->occurrence.parameter.hi() == end); }
        else { REQUIRE(before->occurrence.parameter.lo() == 0.0); }
        geo::WorkBudget budget;
        REQUIRE(budget.checkDepth(15)); // An unrelated maximum is not the canonical starting history.
        const auto result = geo::prepareReferenceContactProviders(data, -100.0, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        const auto after = result.ownCritical->snapshot(result.ownCritical->occurrenceHandle(0));
        REQUIRE(after);
        CHECK(after->admittedRounds > before->admittedRounds);
        CHECK(after->admittedRounds < 15);
        CHECK(result.work.deepest == 15);
        checkNested(after->occurrence.parameter, before->occurrence.parameter);
        const auto cutter = reversed ? geo::ReferenceRole::EndCutter : geo::ReferenceRole::StartCutter;
        const auto cache = result.provider->contactProofInterval(geo::ReferenceRole::Own, cutter);
        REQUIRE(cache);
        if (reversed) { CHECK(after->occurrence.parameter.hi() < cache->lo()); }
        else { CHECK(cache->hi() < after->occurrence.parameter.lo()); }
        checkWholeRadialProof(*result.provider, geo::ReferenceRole::Own, cutter);
        checkConstructionProof(*result.provider, constructionBox(*result.provider, geo::ReferenceRole::Own, cutter, -100.0));
        checkCriticalSnapshot(data, -100.0, result.provider->frame(), *after);
        checkWork(result.work, budget.consumed());
    }
}

TEST_CASE("Contact hooks never extend an inner endpoint certificate across a nearby transverse recrossing",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    const auto data = basis(10.0, 0.5, 0.0, 1.0);
    geo::WorkBudget budget;
    auto result = geo::prepareReferenceContactProviders(data, -3.0, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    const auto* provider = result.provider.get();
    const auto cache = provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter);
    REQUIRE(cache);
    const auto target = constructionBox(*provider, geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter, -3.0);
    checkConstructionProof(*provider, target);
    auto broad = target.box;
    broad.parameterA = LC_Interval::hull(provider->segments()[broad.segmentA].t0,
                                        provider->segments()[broad.segmentA].t1);
    checkUnavailableProviderProof(provider->certifyIntersection(broad));
    std::swap(broad.segmentA, broad.segmentB);
    std::swap(broad.parameterA, broad.parameterB);
    checkUnavailableProviderProof(provider->certifyIntersection(broad));
    // Exact-positive-factor squaring gives this monotone quartic in x=cos(theta).
    const auto polynomial = [](const CriticalFloat& x) {
        const CriticalFloat a = CriticalFloat("1.25") - CriticalFloat(".75") * x;
        return CriticalFloat(25) * a * a * (1 - CriticalFloat(".75") * x * x) - CriticalFloat("2.25");
    };
    CriticalFloat lo(".95"), hi(".96");
    REQUIRE(polynomial(lo) > 0);
    REQUIRE(polynomial(hi) < 0);
    for (unsigned i = 0; i < 180; ++i) {
        const CriticalFloat middle = (lo + hi) / 2;
        if (polynomial(middle) > 0) { lo = middle; }
        else { hi = middle; }
    }
    const CriticalFloat x = (lo + hi) / 2, theta = acos(x), s = sqrt(1 - x * x);
    const CriticalFloat h = sqrt(CriticalFloat(".25") * x * x + s * s);
    const CriticalFloat qx = 10 * x - CriticalFloat("1.5") * x / h;
    const CriticalFloat qy = 5 * s - 3 * s / h;
    REQUIRE(qy < 0);
    REQUIRE(qx < 10);
    const CriticalFloat u = atan2(-qy, qx - 10) / boost::math::constants::pi<CriticalFloat>();
    REQUIRE(u > CriticalFloat(".5"));
    REQUIRE(u < 1);
    CHECK(CriticalFloat(cache->hi()) < theta);
    const auto ownBranch = provider->branchFor(geo::ReferenceRole::Own);
    const auto capBranch = provider->branchFor(geo::ReferenceRole::StartCutter);
    REQUIRE(ownBranch);
    REQUIRE(capBranch);
    const double scale = provider->frame().scale();
    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    options.maxDepth = budget.depthLimit();
    options.maxLeafDepth = budget.depthLimit();
    options.maxBoxPairs = budget.remainingPairs();
    options.maxGeneratedItems = budget.remainingVertices();
    options.maxLeaves = budget.remainingVertices();
    options.anchoredBranches = 1;
    const auto query = findCertifiedIntersections(std::move(result.provider), options);
    REQUIRE(budget.consumePairs(query.work.totalBoxPairs));
    REQUIRE(budget.consumeVertices(query.work.generatedItems));
    REQUIRE(budget.checkDepth(query.work.deepest()));
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session);
    std::size_t matched = 0, endpoints = 0, crossings = 0;
    for (std::size_t i = 0; i < query.session->rootCount(); ++i) {
        const auto root = query.session->snapshot(query.session->rootHandle(i));
        REQUIRE(root);
        const auto& event = root->event;
        if (event.branchA != *ownBranch || event.branchB != *capBranch) { continue; }
        ++matched;
        if (event.isolation.parameterA.lo() == 0.0 && event.isolation.parameterA.hi() == 0.0) {
            ++endpoints;
            CHECK(event.proof == LC_IntersectionProof::AnalyticEndpoint);
            CHECK(event.isolation.parameterB.lo() == 1.0);
            CHECK(event.isolation.parameterB.hi() == 1.0);
        } else {
            ++crossings;
            CHECK(event.proof == LC_IntersectionProof::IntervalUniqueTransverse);
            CHECK(event.kind == LC_ParametricIntersection::Kind::Transverse);
            checkCriticalEnclosure(event.isolation.parameterA, theta);
            checkCriticalEnclosure(event.isolation.parameterB, u);
            checkCriticalEnclosure(root->imageX, qx / scale);
            checkCriticalEnclosure(root->imageY, qy / scale);
        }
    }
    CHECK(matched == 2);
    CHECK(endpoints == 1);
    CHECK(crossings == 1);
}

TEST_CASE("Contact prepared geometry qualifies the six required source families without publishing events",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    struct Fixture { RS_EllipseData source; double delta; };
    const std::array<Fixture, 6> fixtures{{
        {basis(10.0, 0.5), 3.0}, {basis(10.0, 0.5), -1.0},
        {basis(100.0, 0.6), -36.036}, {basis(10.0, 0.5, M_PI / 3, 2 * M_PI / 3), -2.0},
        {basis(100.0, 0.5, M_PI / 18, 35 * M_PI / 18), -49.5},
        {basis(100.0, 0.05, M_PI / 12, 7 * M_PI / 4), -4.0}}};
    for (std::size_t f = 0; f < fixtures.size(); ++f) {
        for (const bool reversed : {false, true}) {
            auto data = fixtures[f].source;
            if (reversed) {
                std::swap(data.angle1, data.angle2);
                data.reversed = true;
            }
            // Exact ninety-degree rotation does not introduce an unrelated norm perturbation at thresholds.
            data.majorP = {0.0, data.majorP.x};
            data.center = {1e200, -1e200};
            CAPTURE(f, reversed);
            geo::WorkBudget budget;
            const auto result = geo::prepareReferenceContactProviders(data, fixtures[f].delta, budget);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            REQUIRE(result.provider);
            if (result.provider->frame().sourceSweep().whole) {
                CHECK_FALSE(result.provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter));
                continue;
            }
            for (const auto offset : {geo::ReferenceRole::Own, geo::ReferenceRole::Opposite}) {
                for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
                    const auto target = constructionBox(*result.provider, offset, cutter, fixtures[f].delta);
                    checkConstructionProof(*result.provider, target);
                    const bool inner = offset == geo::ReferenceRole::Own ? fixtures[f].delta < 0.0 : fixtures[f].delta > 0.0;
                    if (inner) {
                        checkWholeRadialProof(*result.provider, offset, cutter);
                        const auto interval = result.provider->contactProofInterval(offset, cutter);
                        for (unsigned i = 0; i <= 8; ++i) {
                            const double t = interval->lo() + (interval->hi() - interval->lo()) * double(i) / 8;
                            CHECK(radialDerivativeOracle(data, result.provider->frame(),
                                cutter == geo::ReferenceRole::StartCutter, t) > 0);
                        }
                    }
                }
            }
            checkWork(result.work, budget.consumed());
        }
    }
}

TEST_CASE("Contact metadata costs match construction pairs and actual radial examinations",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const bool whole : {false, true}) {
        for (const bool collapsed : {false, true}) {
            const auto data = collapsed ? (whole ? basis(5.0, 1.0) : basis(5.0, 1.0, 0.0, 2.0)) :
                whole ? basis(10.0, 0.5) : basis(10.0, 0.5, 0.0, 2.0);
            const double delta = collapsed ? 5.0 : 1.0;
            geo::WorkBudget oldBudget, budget;
            const auto old = geo::prepareReferenceProviders(data, delta, oldBudget);
            const auto contact = geo::prepareReferenceContactProviders(data, delta, budget);
            REQUIRE(old.status == LC_IntersectionStatus::Ok);
            REQUIRE(contact.status == LC_IntersectionStatus::Ok);
            const std::size_t c = whole ? 0 : collapsed ? 2 : 4;
            std::size_t j = 0;
            unsigned deepest = old.work.deepest;
            if (!whole && !collapsed) {
                for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
                    const auto depth = radialDepth(*contact.provider, geo::ReferenceRole::Opposite, cutter);
                    j += depth + 1;
                    deepest = std::max(deepest, depth);
                }
            }
            CHECK(contact.work.vertices == old.work.vertices + 1 + c + j);
            CHECK(contact.work.distancePairs == old.work.distancePairs + 1 + c + j);
            CHECK(contact.work.deepest == deepest);
            CHECK(contact.work.cacheSpans == old.work.cacheSpans);
            checkWork(contact.work, budget.consumed());
            for (const bool prespent : {false, true}) {
                for (int cap = 0; cap < 3; ++cap) {
                    LC_OffsetCheckLimits limits;
                    limits.maxVertices = contact.work.vertices + (prespent ? 5 : 0) - (cap == 1 ? 1 : 0);
                    limits.maxDistancePairs = contact.work.distancePairs + (prespent ? 7 : 0) - (cap == 2 ? 1 : 0);
                    geo::WorkBudget bounded{limits};
                    if (prespent) {
                        REQUIRE(bounded.consumeVertices(5));
                        REQUIRE(bounded.consumePairs(7));
                        REQUIRE(bounded.checkDepth(15));
                    }
                    const auto result = geo::prepareReferenceContactProviders(data, delta, bounded);
                    CHECK(result.status == (cap == 0 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
                    checkWork(result.work, bounded.consumed());
                    if (cap == 0) {
                        REQUIRE(result.provider);
                        CHECK(result.work.vertices == limits.maxVertices);
                        CHECK(result.work.distancePairs == limits.maxDistancePairs);
                        CHECK(result.work.deepest == (prespent ? 15 : deepest));
                    } else {
                        checkNoProviders(result, bounded);
                        const auto work = bounded.consumed();
                        const auto again = geo::prepareReferenceContactProviders(data, delta, bounded);
                        CHECK(again.status == LC_IntersectionStatus::LimitExceeded);
                        checkNoProviders(again, bounded);
                        checkWork(again.work, work);
                    }
                }
            }
        }
    }
}

TEST_CASE("Contact failed item pair and depth admission retains the exact entered stage prefix",
          "[lc-offsetcurve][geometry][reference-contacts][budget-core]") {
    const auto data = basis(10.0, 0.5, 0.0, 2.0);
    geo::WorkBudget oldBudget, completeBudget;
    const auto old = geo::prepareReferenceProviders(data, 1.0, oldBudget);
    const auto complete = geo::prepareReferenceContactProviders(data, 1.0, completeBudget);
    REQUIRE(old.status == LC_IntersectionStatus::Ok);
    REQUIRE(complete.status == LC_IntersectionStatus::Ok);
    struct Stage { std::optional<unsigned> depth; };
    std::vector<Stage> stages{Stage{std::nullopt}}; // Contact control; item precedes its pair.
    for (const auto offset : {geo::ReferenceRole::Own, geo::ReferenceRole::Opposite}) {
        for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
            stages.push_back({std::nullopt}); // Construction record/initial examination.
            if (offset == geo::ReferenceRole::Own) { continue; } // Positive own, negative opposite.
            const auto last = radialDepth(*complete.provider, offset, cutter);
            for (unsigned depth = 0; depth <= last; ++depth) { stages.push_back({depth}); }
        }
    }
    REQUIRE(complete.work.vertices == old.work.vertices + stages.size());
    REQUIRE(complete.work.distancePairs == old.work.distancePairs + stages.size());
    for (const bool pairs : {false, true}) {
        unsigned observed = old.work.deepest;
        for (std::size_t entered = 0; entered < stages.size(); ++entered) {
            CAPTURE(pairs, entered);
            LC_OffsetCheckLimits limits;
            if (pairs) { limits.maxDistancePairs = old.work.distancePairs + entered; }
            else { limits.maxVertices = old.work.vertices + entered; }
            geo::WorkBudget budget{limits};
            const auto failed = geo::prepareReferenceContactProviders(data, 1.0, budget);
            CHECK(failed.status == LC_IntersectionStatus::LimitExceeded);
            checkNoProviders(failed, budget);
            const bool itemAdmittedBeforePair = pairs && !stages[entered].depth;
            CHECK(failed.work.vertices == old.work.vertices + entered + (itemAdmittedBeforePair ? 1 : 0));
            CHECK(failed.work.distancePairs == old.work.distancePairs + entered);
            CHECK(failed.work.deepest == observed); // An admitted item with a failed pair is not examined.
            if (stages[entered].depth) { observed = std::max(observed, *stages[entered].depth); }
        }
    }
    REQUIRE(complete.work.deepest > old.work.deepest);
    for (const bool oneLess : {false, true}) {
        LC_OffsetCheckLimits limits;
        limits.maxDepth = complete.work.deepest - (oneLess ? 1 : 0);
        geo::WorkBudget budget{limits};
        const auto result = geo::prepareReferenceContactProviders(data, 1.0, budget);
        CHECK(result.status == (oneLess ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
        CHECK(result.work.deepest <= limits.maxDepth);
        checkWork(result.work, budget.consumed());
        if (oneLess) { checkNoProviders(result, budget); }
        else { checkWork(result.work, complete.work); }
    }
}

TEST_CASE("Contact clipped gap retries spend critical work once with persistent root depth",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    const auto data = basis(100.0, 0.5, 0.7, 2.0);
    geo::WorkBudget oldBudget, budget;
    const auto old = geo::prepareReferenceProviders(data, -100.0, oldBudget);
    const auto result = geo::prepareReferenceContactProviders(data, -100.0, budget);
    REQUIRE(old.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    const auto a = old.ownCritical->snapshot(old.ownCritical->occurrenceHandle(0));
    const auto b = result.ownCritical->snapshot(result.ownCritical->occurrenceHandle(0));
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(b->admittedRounds > a->admittedRounds);
    const std::size_t rounds = b->admittedRounds - a->admittedRounds;
    const std::size_t n = result.ownCritical->occurrenceCount();
    REQUIRE(n == 1);
    const std::size_t extraV = result.work.vertices - old.work.vertices;
    const std::size_t extraP = result.work.distancePairs - old.work.distancePairs;
    // One contact control + four pairs, J radial exams; each successful canonical round V1+N/P3+N,
    // followed by one pair-only gap retry. No metadata/leaf count is debited a second time.
    REQUIRE(extraV >= 5 + rounds * (1 + n));
    const std::size_t radial = extraV - 5 - rounds * (1 + n);
    CHECK(radial >= 2);
    CHECK(extraP == 5 + radial + rounds * (3 + n) + rounds);
    for (int cap = 0; cap < 3; ++cap) {
        LC_OffsetCheckLimits limits;
        limits.maxVertices = result.work.vertices - (cap == 1 ? 1 : 0);
        limits.maxDistancePairs = result.work.distancePairs - (cap == 2 ? 1 : 0);
        geo::WorkBudget bounded{limits};
        const auto next = geo::prepareReferenceContactProviders(data, -100.0, bounded);
        CHECK(next.status == (cap == 0 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
        checkWork(next.work, bounded.consumed());
        if (cap != 0) { checkNoProviders(next, bounded); }
    }
}

TEST_CASE("Contact refusal inside a clipped canonical round retains actual scalar inverse and map charges",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    const auto data = basis(100.0, 0.5, 0.7, 2.0);
    geo::WorkBudget baseBudget;
    const auto base = geo::prepareReferenceProviders(data, -100.0, baseBudget);
    REQUIRE(base.status == LC_IntersectionStatus::Ok);
    REQUIRE(base.ownCritical->occurrenceCount() == 1);
    const auto initial = base.ownCritical->snapshot(base.ownCritical->occurrenceHandle(0));
    REQUIRE(initial);
    REQUIRE(initial->occurrence.parameter.lo() == 0.0);
    for (std::size_t extraPairs = 2; extraPairs <= 6; ++extraPairs) {
        CAPTURE(extraPairs);
        LC_OffsetCheckLimits limits;
        limits.maxDistancePairs = base.work.distancePairs + extraPairs;
        geo::WorkBudget budget{limits};
        const auto result = geo::prepareReferenceContactProviders(data, -100.0, budget);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
        checkNoProviders(result, budget);
        // Control/record V2P2, scalar V1P1, inverse P1, common P1, occurrence V1P1, gap retry P1.
        CHECK(result.work.vertices == base.work.vertices + (extraPairs < 5 ? 3 : 4));
        CHECK(result.work.distancePairs == base.work.distancePairs + extraPairs);
        CHECK(result.work.deepest == std::max(base.work.deepest,
            initial->admittedRounds + (extraPairs >= 3 ? 1u : 0u)));
    }
}

TEST_CASE("Contact global weak factor signs allow isolated stationary zeros without scalar refinement",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const double distance : {1.0, 1.25, 10.0, 11.0}) {
        geo::WorkBudget baseBudget, budget;
        const auto data = basis(5.0, 0.5, 0.0, 2.0);
        const auto old = geo::prepareReferenceProviders(data, -distance, baseBudget);
        const auto result = geo::prepareReferenceContactProviders(data, -distance, budget);
        REQUIRE(old.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.work.vertices - old.work.vertices == result.work.distancePairs - old.work.distancePairs);
        for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
            checkWholeRadialProof(*result.provider, geo::ReferenceRole::Own, cutter);
            checkConstructionProof(*result.provider, constructionBox(*result.provider, geo::ReferenceRole::Own, cutter, -distance));
        }
        for (std::size_t i = 0; i < result.ownCritical->occurrenceCount(); ++i) {
            const auto root = result.ownCritical->snapshot(result.ownCritical->occurrenceHandle(i));
            REQUIRE(root);
            CHECK(root->admittedRounds == 0);
        }
    }
}

TEST_CASE("Contact unavailable near critical endpoint evidence cannot mint a construction certificate",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    // A genuine raw endpoint within interval-predicate uncertainty, not a fabricated provider/certificate.
    const double endpoint = 0.7;
    const CriticalFloat angle = endpoint, r(".5");
    const CriticalFloat h2 = r * r * cos(angle) * cos(angle) + sin(angle) * sin(angle);
    const double distance = (CriticalFloat(100) * h2 * sqrt(h2) / r).convert_to<double>();
    const auto data = basis(100.0, 0.5, 0.0, endpoint);
    geo::WorkBudget oldBudget, budget;
    const auto old = geo::prepareReferenceProviders(data, -distance, oldBudget);
    const auto result = geo::prepareReferenceContactProviders(data, -distance, budget);
    REQUIRE(old.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.reason == geo::ReferencePreparationReason::UnresolvedGeometry);
    checkNoProviders(result, budget);
    checkWork(result.work, old.work); // Unavailable base evidence is not upgraded merely by opting into contacts.
}

TEST_CASE("Contact hook refusals clear proof outputs and cannot be enlarged by diagnostic copies",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    geo::WorkBudget budget;
    const auto result = geo::prepareReferenceContactProviders(basis(10.0, 0.5, 0.0, 1.0), -3.0, budget);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    const auto& provider = *result.provider;
    const auto work = budget.consumed();
    const auto target = constructionBox(provider, geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter, -3.0);
    auto copied = *provider.contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter);
    copied = LC_Interval::hull(0.0, 1.0);
    auto outside = target.box;
    outside.parameterA = copied;
    checkUnavailableProviderProof(provider.certifyIntersection(outside));
    auto invalid = target.box;
    invalid.segmentA = provider.segments().size();
    checkUnavailableProviderProof(provider.certifyIntersection(invalid));
    invalid = target.box;
    invalid.parameterB = LC_Interval{};
    checkUnavailableProviderProof(provider.certifyIntersection(invalid));
    invalid = target.box;
    invalid.parameterB = LC_Interval::hull(0.4, 1.0); // Named cap piece is [.5,1].
    checkUnavailableProviderProof(provider.certifyIntersection(invalid));
    const auto actual = provider.contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter);
    REQUIRE(actual);
    CHECK(actual->hi() < copied.hi());
    checkWork(budget.consumed(), work);
}

TEST_CASE("Contact provider and issued critical state survive independent ownership and budget lifetimes",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    std::unique_ptr<const geo::ReferenceProviders> provider;
    std::unique_ptr<geo::CriticalRefinementSession> critical;
    geo::CriticalOccurrenceHandle handle;
    std::optional<ConstructionBox> box;
    {
        auto data = basis(100.0, 0.5, 0.7, 2.0);
        geo::WorkBudget budget;
        auto result = geo::prepareReferenceContactProviders(data, -100.0, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        box = constructionBox(*result.provider, geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter, -100.0);
        handle = result.ownCritical->occurrenceHandle(0);
        critical = std::move(result.ownCritical);
        provider = std::move(result.provider);
        data.majorP = {0.0, 0.0};
    }
    REQUIRE(box);
    checkConstructionProof(*provider, *box);
    REQUIRE(critical->snapshot(handle));
    const auto* borrowed = provider.get();
    const auto proof = provider->contactProofInterval(geo::ReferenceRole::Own, geo::ReferenceRole::StartCutter);
    REQUIRE(proof);
    std::unique_ptr<const LC_ParametricCurves> owned = std::move(provider);
    checkConstructionProof(*borrowed, *box);
    owned.reset();
    REQUIRE(critical->snapshot(handle));
    geo::WorkBudget foreign;
    const auto rejected = critical->contract(handle, foreign);
    CHECK(rejected.status == LC_IntersectionStatus::InvalidInput);
    CHECK(rejected.workSource == geo::CriticalWorkSource::LastMatchingBudget);
    checkWork(rejected.entered, {});
    checkWork(foreign.consumed(), {});
    REQUIRE(critical->snapshot(handle));
}

TEST_CASE("Contact radial proofs respect true wrapped traversal rates under rotation and reversal",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const bool reversed : {false, true}) {
        auto data = reversed ? basis(100.0, 0.5, 0.2, 5.8, true) : basis(100.0, 0.5, 5.8, 0.2);
        data.majorP = {60.0, 80.0};
        data.center = {-1e200, 1e200};
        geo::WorkBudget budget;
        const auto result = geo::prepareReferenceContactProviders(data, -1.0, budget);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        for (const auto offset : {geo::ReferenceRole::Own, geo::ReferenceRole::Opposite}) {
            for (const auto cutter : {geo::ReferenceRole::StartCutter, geo::ReferenceRole::EndCutter}) {
                checkConstructionProof(*result.provider, constructionBox(*result.provider, offset, cutter, -1.0));
                if (offset != geo::ReferenceRole::Own) { continue; }
                checkWholeRadialProof(*result.provider, offset, cutter);
                const auto interval = result.provider->contactProofInterval(offset, cutter);
                for (unsigned i = 0; i <= 16; ++i) {
                    const double t = interval->lo() + (interval->hi() - interval->lo()) * double(i) / 16.0;
                    CHECK(radialDerivativeOracle(data, result.provider->frame(),
                        cutter == geo::ReferenceRole::StartCutter, t) > 0);
                }
            }
        }
    }
}

TEST_CASE("Contact request failures never publish partially prepared geometry or proof metadata",
          "[lc-offsetcurve][geometry][reference-contacts]") {
    for (const double delta : {0.0, std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity()}) {
        geo::WorkBudget budget;
        const auto result = geo::prepareReferenceContactProviders(basis(), delta, budget);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput);
        checkNoProviders(result, budget);
        checkWork(result.work, {});
    }
    geo::WorkBudget collapsedBudget;
    const auto collapsed = geo::prepareReferenceContactProviders(basis(5.0, 1.0), -5.0, collapsedBudget);
    CHECK(collapsed.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(collapsed.reason == geo::ReferencePreparationReason::CollapsedCircle);
    checkNoProviders(collapsed, collapsedBudget);
    geo::WorkBudget invalid{LC_OffsetCheckLimits{1, 1, 1, 0}};
    const auto bad = geo::prepareReferenceContactProviders(basis(), 1.0, invalid);
    CHECK(bad.status == LC_IntersectionStatus::InvalidInput);
    checkNoProviders(bad, invalid);
    geo::WorkBudget exhausted{LC_OffsetCheckLimits{1, 1, 1, 20}};
    REQUIRE(exhausted.consumeVertices(1));
    const auto limited = geo::prepareReferenceContactProviders(basis(), 1.0, exhausted);
    CHECK(limited.status == LC_IntersectionStatus::LimitExceeded);
    checkNoProviders(limited, exhausted);
    CHECK(limited.work.vertices == 1);
    CHECK(limited.work.distancePairs == 0);
}
