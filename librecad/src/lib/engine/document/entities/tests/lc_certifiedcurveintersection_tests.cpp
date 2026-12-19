/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Certified intersection sessions, root proofs and ordering.

#include "lc_parametriccurveintersection_fixture.h"

TEST_CASE("Certified sessions charge fixed and retained metadata without changing legacy work",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto options = strictOptions();
    const auto nullProvider = findCertifiedIntersections(nullptr, options);
    CHECK(nullProvider.status == LC_IntersectionStatus::InvalidInput);
    CHECK_FALSE(nullProvider.session);
    CHECK(nullProvider.work.generatedItems == 0);
    options.tolerance = 0;
    const auto invalid = findCertifiedIntersections(endpointRefineCurves(), options);
    CHECK(invalid.status == LC_IntersectionStatus::InvalidInput);
    CHECK(invalid.work.generatedItems == 0);

    options = strictOptions();
    options.maxGeneratedItems = 4; // session + issuer + preparation root + accepted leaf, with no contacts
    const auto empty = findCertifiedIntersections(
        std::make_unique<CertifiedPolynomials>(std::vector<PolynomialPiece>{polynomialLine(0, {0, 0}, {1, 0})}), options);
    REQUIRE(empty.status == LC_IntersectionStatus::Ok);
    REQUIRE(empty.session);
    CHECK(empty.session->rootCount() == 0);
    CHECK(empty.work.generatedItems == 4);
    CHECK(empty.work.totalBoxPairs == 0);
    CHECK_FALSE(empty.session->snapshot(empty.session->rootHandle(0)));

    for (const std::size_t cap : {1u, 2u}) {
        options.maxGeneratedItems = cap;
        const auto shortMetadata = findCertifiedIntersections(
            std::make_unique<CertifiedPolynomials>(std::vector<PolynomialPiece>{polynomialLine(0, {0, 0}, {1, 0})}), options);
        CHECK(shortMetadata.status == LC_IntersectionStatus::LimitExceeded);
        CHECK_FALSE(shortMetadata.session);
        CHECK(shortMetadata.work.generatedItems == (cap == 1 ? 0 : 2));
    }

    options = strictOptions();
    auto legacyProvider = endpointRefineCurves();
    const auto legacy = findIntersections(*legacyProvider, options);
    REQUIRE(legacy.status == LC_IntersectionStatus::Ok);
    options.strict = false; // the owned factory must still issue only strict certificates
    auto owned = findCertifiedIntersections(endpointRefineCurves(), options);
    REQUIRE(owned.status == LC_IntersectionStatus::Ok);
    REQUIRE(owned.session->rootCount() == 1);
    CHECK(owned.work.generatedItems == legacy.work.generatedItems + 3);
    CHECK(owned.work.candidateBoxPairs == legacy.work.candidateBoxPairs);
    CHECK(owned.work.refinementBoxPairs == legacy.work.refinementBoxPairs);
    CHECK(owned.work.certificateBoxPairs == legacy.work.certificateBoxPairs);
    CHECK(legacy.work.deepestRootRefinement == 0);
    CHECK(owned.work.deepestRootRefinement == 0);

    options.maxGeneratedItems = owned.work.generatedItems;
    const auto exact = findCertifiedIntersections(endpointRefineCurves(), options);
    REQUIRE(exact.status == LC_IntersectionStatus::Ok);
    --options.maxGeneratedItems;
    const auto shortRoot = findCertifiedIntersections(endpointRefineCurves(), options);
    CHECK(shortRoot.status == LC_IntersectionStatus::LimitExceeded);
    CHECK_FALSE(shortRoot.session);
    CHECK(shortRoot.work.generatedItems == options.maxGeneratedItems);
}

TEST_CASE("Certified roots own provider options and issuer lifetime through moves",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto sourceProbe = std::make_shared<RefineProbe>();
    auto query = [&] {
        auto localOptions = strictOptions();
        return findCertifiedIntersections(endpointRefineCurves({0.25}, sourceProbe), localOptions);
    }();
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    const auto sourceHandle = query.session->rootHandle(0);
    const auto boundCalls = sourceProbe->bounds;
    CHECK(query.session->snapshot(sourceHandle));
    CHECK(query.session->rootCount() == 1);
    CHECK(sourceProbe->bounds == boundCalls); // cached access is not another proof query
    CHECK(sourceProbe->destroyed == 0);

    LC_CertifiedIntersectionSession moved{std::move(*query.session)};
    CHECK(query.session->rootCount() == 0);
    CHECK_FALSE(query.session->snapshot(sourceHandle));
    CHECK(query.session->contract(sourceHandle, refineAllowance()).status == LC_IntersectionStatus::InvalidInput);
    CHECK(query.session->cumulativeWork().totalBoxPairs == 0);
    REQUIRE(moved.snapshot(sourceHandle));

    auto destinationProbe = std::make_shared<RefineProbe>();
    auto destination = findCertifiedIntersections(endpointRefineCurves({0.75}, destinationProbe), strictOptions());
    REQUIRE(destination.status == LC_IntersectionStatus::Ok);
    const auto overwritten = destination.session->rootHandle(0);
    CHECK_FALSE(destination.session->snapshot(sourceHandle));
    *destination.session = std::move(moved);
    CHECK(destinationProbe->destroyed == 1);
    CHECK(moved.rootCount() == 0);
    CHECK_FALSE(destination.session->snapshot(overwritten));
    REQUIRE(destination.session->snapshot(sourceHandle));
    const auto refined = destination.session->contract(sourceHandle, refineAllowance());
    REQUIRE(refined.status == LC_IntersectionStatus::Ok);
    CHECK(refined.snapshot->event.isolation.parameterA.contains(0.25));
    destination.session.reset();
    CHECK(sourceProbe->destroyed == 1);

    auto replacement = findCertifiedIntersections(endpointRefineCurves(), strictOptions());
    REQUIRE(replacement.status == LC_IntersectionStatus::Ok);
    const auto expired = replacement.session->contract(sourceHandle, refineAllowance());
    CHECK(expired.status == LC_IntersectionStatus::InvalidInput);
    CHECK(expired.work.totalBoxPairs == 0);
    CHECK(expired.work.generatedItems == 0);
}

TEST_CASE("Snapshot copies and invalid handles cannot alter an issued root",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto query = findCertifiedIntersections(endpointRefineCurves(), strictOptions());
    auto other = findCertifiedIntersections(endpointRefineCurves(), strictOptions());
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(other.status == LC_IntersectionStatus::Ok);
    const auto handle = query.session->rootHandle(0);
    const auto original = *query.session->snapshot(handle);
    auto edited = original;
    edited.event.proof = LC_IntersectionProof::Uncertified;
    edited.event.isolation.parameterA = LC_Interval::point(0.9);
    edited.imageX = LC_Interval::entire();
    edited.admittedContractions = std::numeric_limits<unsigned>::max();
    CHECK(edited.event.proof != original.event.proof);
    const auto cumulative = query.session->cumulativeWork();
    for (const auto bad : {LC_CertifiedRootHandle{}, query.session->rootHandle(1), other.session->rootHandle(0)}) {
        const auto refused = query.session->contract(bad, refineAllowance());
        CHECK(refused.status == LC_IntersectionStatus::InvalidInput);
        CHECK_FALSE(refused.snapshot);
        CHECK(refused.work.totalBoxPairs == 0);
        CHECK(refused.work.generatedItems == 0);
        CHECK(refused.work.deepest() == 0);
        CHECK(query.session->cumulativeWork().totalBoxPairs == cumulative.totalBoxPairs);
    }
    const auto unchanged = *query.session->snapshot(handle);
    checkSameDomain(unchanged.event.isolation, original.event.isolation);
    checkSameInterval(unchanged.imageX, original.imageX);
    CHECK(unchanged.event.proof == original.event.proof);
    CHECK(unchanged.admittedContractions == 0);
    const auto refined = query.session->contract(handle, {1, 1, 1});
    REQUIRE(refined.status == LC_IntersectionStatus::Ok);
    REQUIRE(refined.snapshot);
    CHECK(refined.snapshot->event.isolation.parameterA.contains(0.25));
    CHECK_FALSE(refined.snapshot->event.isolation.parameterA.contains(0.9));
}

TEST_CASE("Issued roots contract inside original proof and cached images despite cancellation seeds",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    for (const double shift : {0.0, 1e200}) {
        CAPTURE(shift);
        auto provider = endpointRefineCurves();
        provider->curves.seedShift = shift;
        auto query = findCertifiedIntersections(std::move(provider), strictOptions());
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        const auto before = *query.session->snapshot(handle);
        const auto step = query.session->contract(handle, {1, 1, 1});
        REQUIRE(step.status == LC_IntersectionStatus::Ok);
        const auto& after = *step.snapshot;
        CHECK(after.event.proof == before.event.proof);
        CHECK(after.event.kind == before.event.kind);
        checkSameDomain(after.event.proofDomain, before.event.proofDomain);
        CHECK(after.event.isolation.parameterA.contains(0.25));
        CHECK(after.event.isolation.parameterB.contains(0.0));
        CHECK(after.event.isolation.parameterA.width() < before.event.isolation.parameterA.width());
        CHECK(after.imageX.contains(0.25));
        CHECK(after.imageY.contains(0.0));
        CHECK(after.imageX.lo() >= before.imageX.lo());
        CHECK(after.imageX.hi() <= before.imageX.hi());
        CHECK(after.imageY.lo() >= before.imageY.lo());
        CHECK(after.imageY.hi() <= before.imageY.hi());
        CHECK(after.imageX.contains(after.event.point.x));
        CHECK(after.imageY.contains(after.event.point.y));
        CHECK(step.work.certificateBoxPairs == 1);
        CHECK(step.work.totalBoxPairs == 1);
        CHECK(step.work.generatedItems == 1);
        CHECK(step.work.deepestRootRefinement == 1);
        CHECK(step.work.deepestOrderingRefinement == 0);
        CHECK(after.admittedContractions == 1);
    }
}

TEST_CASE("Owned ordering tracks root history rather than resetting each partner comparison",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto options = strictOptions();
    options.maxDepth = 1;
    auto legacyProvider = endpointRefineCurves({0.25, 0.5, 0.75});
    const auto legacy = findIntersections(*legacyProvider, options);
    REQUIRE(legacy.status == LC_IntersectionStatus::Ok);
    CHECK(legacy.work.deepestRootRefinement == 0);
    const auto shallow = findCertifiedIntersections(endpointRefineCurves({0.25, 0.5, 0.75}), options);
    CHECK(shallow.status == LC_IntersectionStatus::LimitExceeded);
    CHECK_FALSE(shallow.session);
    CHECK(shallow.work.deepestRootRefinement == 1);
    options.maxDepth = 2;
    auto query = findCertifiedIntersections(endpointRefineCurves({0.25, 0.5, 0.75}), options);
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session->rootCount() == 3);
    const auto first = *query.session->snapshot(query.session->rootHandle(0));
    CHECK(first.event.isolation.parameterA.contains(0.25));
    CHECK(first.admittedContractions == 2);
    CHECK(query.work.deepestRootRefinement == 2);
    const auto exhausted = query.session->contract(query.session->rootHandle(0), refineAllowance());
    CHECK(exhausted.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(exhausted.work.totalBoxPairs == 0);
    CHECK(exhausted.work.deepestRootRefinement == 0);
}

TEST_CASE("Close roots retain identity and per-call depth maxima are not cumulative differences",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto options = strictOptions();
    options.tolerance = 1e-2;
    auto query = findCertifiedIntersections(endpointRefineCurves({0.25, 0.2501}), options);
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session->rootCount() == 2);
    const auto a = query.session->rootHandle(0);
    const auto b = query.session->rootHandle(1);
    const auto originalA = *query.session->snapshot(a);
    const auto originalB = *query.session->snapshot(b);
    REQUIRE(originalA.admittedContractions == 1);
    REQUIRE(originalB.admittedContractions == 1);
    for (unsigned depth : {2u, 3u}) {
        const auto step = query.session->contract(a, refineAllowance());
        CHECK((step.status == LC_IntersectionStatus::Ok || step.status == LC_IntersectionStatus::AmbiguousTopology));
        CHECK(step.work.deepestRootRefinement == depth);
        CHECK(query.session->snapshot(a)->event.isolation.parameterA.contains(0.25));
        CHECK(query.session->snapshot(b)->admittedContractions == 1);
    }
    const auto otherStep = query.session->contract(b, refineAllowance());
    CHECK((otherStep.status == LC_IntersectionStatus::Ok || otherStep.status == LC_IntersectionStatus::AmbiguousTopology));
    CHECK(otherStep.work.deepestRootRefinement == 2);
    CHECK(otherStep.work.deepest() == 2);
    CHECK(query.session->cumulativeWork().deepestRootRefinement == 3);
    CHECK(query.session->snapshot(b)->event.isolation.parameterA.contains(0.2501));
    checkSameDomain(query.session->snapshot(a)->event.proofDomain, originalA.event.proofDomain);
    checkSameDomain(query.session->snapshot(b)->event.proofDomain, originalB.event.proofDomain);
}

TEST_CASE("Exact identity merges inherit parent history through compaction and sorting",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    std::vector<PolynomialPiece> pieces{
        polynomialLine(0, {0, 0}, {1, 0}, 0, 0.5), polynomialLine(0, {0, 0}, {1, 0}, 0.5, 1),
        {{1, 0, 1}, {0.5, 0, 0, 0}, {0, 0, 1, 0}}, polynomialLine(2, {0.25, 0}, {0, 1})};
    auto provider = std::make_unique<RefineCurves>(std::move(pieces), std::make_shared<RefineProbe>());
    provider->curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
        return LC_AnalyticLeafCertificate{true, segment, parameter}; // linear x, or strictly increasing y=t^2 on [0,1]
    };
    provider->curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate proof;
        if (box.segmentA > 1 || box.segmentB < 2) { return proof; }
        proof.proofDomain = box;
        const double root = box.segmentB == 2 ? 0.5 : 0.25;
        if (!box.parameterA.contains(root) || !box.parameterB.contains(0.0)) {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            proof.proof = LC_IntersectionProof::AnalyticExclusion;
        } else {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            proof.proof = LC_IntersectionProof::AnalyticEndpoint;
            proof.kind = Kind::Endpoint;
            proof.isolationA = box.segmentB == 2 && box.parameterB.lo() == 0 && box.parameterB.hi() == 0 ?
                LC_Interval::point(0.5) : box.parameterA;
            proof.isolationB = LC_Interval::point(0.0);
        }
        return proof;
    };
    auto options = strictOptions();
    options.maxDepth = 4;
    auto query = findCertifiedIntersections(std::move(provider), options);
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session->rootCount() == 2);
    const auto quarter = *query.session->snapshot(query.session->rootHandle(0));
    const auto partition = *query.session->snapshot(query.session->rootHandle(1));
    CHECK(quarter.event.isolation.parameterA.contains(0.25));
    CHECK(quarter.admittedContractions == 1);
    checkSameInterval(partition.event.isolation.parameterA, LC_Interval::point(0.5));
    CHECK(partition.admittedContractions == 2);
    CHECK(query.work.deepestRootRefinement == 2);
    const auto retained = query.session->contract(query.session->rootHandle(1), refineAllowance());
    CHECK(retained.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK_FALSE(retained.snapshot);
    CHECK(retained.work.deepestRootRefinement == 3);
    CHECK(query.session->snapshot(query.session->rootHandle(1))->admittedContractions == 3);
}

TEST_CASE("Contraction admission reports exact local charges without refunding failed publication",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    for (const unsigned mode : {0u, 1u, 2u, 3u}) {
        CAPTURE(mode);
        auto query = findCertifiedIntersections(endpointRefineCurves(), strictOptions());
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        const auto original = *query.session->snapshot(handle);
        const auto before = query.session->cumulativeWork();
        auto allowance = LC_CertifiedContractionAllowance{1, 1, 1};
        if (mode == 0) { allowance.remainingPairs = 0; }
        if (mode == 1) { allowance.remainingItems = 0; }
        if (mode == 2) { allowance.absoluteRootDepth = 0; }
        const auto step = query.session->contract(handle, allowance);
        CHECK(step.status == (mode == 3 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
        CHECK(step.snapshot.has_value() == (mode == 3));
        CHECK(step.work.totalBoxPairs == ((mode == 1 || mode == 3) ? 1 : 0));
        CHECK(step.work.generatedItems == (mode == 3 ? 1 : 0));
        CHECK(step.work.deepestRootRefinement == ((mode == 1 || mode == 3) ? 1 : 0));
        CHECK(query.session->cumulativeWork().totalBoxPairs == before.totalBoxPairs + step.work.totalBoxPairs);
        CHECK(query.session->cumulativeWork().generatedItems == before.generatedItems + step.work.generatedItems);
        REQUIRE(query.session->snapshot(handle));
        if (mode != 3) {
            checkSameDomain(query.session->snapshot(handle)->event.isolation, original.event.isolation);
            checkSameInterval(query.session->snapshot(handle)->imageX, original.imageX);
            const auto bad = query.session->contract({}, refineAllowance());
            CHECK(bad.status == LC_IntersectionStatus::InvalidInput);
            CHECK(bad.work.totalBoxPairs == 0);
            LC_CertifiedIntersectionSession moved{std::move(*query.session)};
            const auto again = moved.contract(handle, refineAllowance());
            CHECK(again.status == LC_IntersectionStatus::LimitExceeded);
            CHECK(again.work.totalBoxPairs == 0);
            CHECK(again.work.generatedItems == 0);
            CHECK(moved.snapshot(handle));
        }
    }
}

TEST_CASE("Original cumulative session ceilings cannot be reset by fresh call allowances",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto options = strictOptions();
    const auto measured = findCertifiedIntersections(endpointRefineCurves(), options);
    REQUIRE(measured.status == LC_IntersectionStatus::Ok);
    for (const std::size_t extra : {0u, 1u}) {
        CAPTURE(extra);
        options.maxBoxPairs = measured.work.totalBoxPairs + extra;
        auto query = findCertifiedIntersections(endpointRefineCurves(), options);
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        if (extra == 1) {
            REQUIRE(query.session->contract(handle, refineAllowance()).status == LC_IntersectionStatus::Ok);
        }
        const auto refused = query.session->contract(handle, refineAllowance());
        CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(refused.work.totalBoxPairs == 0);
        CHECK(refused.work.deepestRootRefinement == 0);
        CHECK(query.session->cumulativeWork().totalBoxPairs == options.maxBoxPairs);
    }

    options = strictOptions();
    const auto singularMeasured = findCertifiedIntersections(singularRefineCurves(false), options);
    REQUIRE(singularMeasured.status == LC_IntersectionStatus::Ok);
    options.maxGeneratedItems = singularMeasured.work.generatedItems + 2; // one callback record + one narrowed event
    auto items = findCertifiedIntersections(singularRefineCurves(false), options);
    REQUIRE(items.status == LC_IntersectionStatus::Ok);
    const auto handle = items.session->rootHandle(0);
    REQUIRE(items.session->contract(handle, refineAllowance()).status == LC_IntersectionStatus::Ok);
    const auto before = *items.session->snapshot(handle);
    const auto refused = items.session->contract(handle, refineAllowance());
    CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK_FALSE(refused.snapshot);
    CHECK(refused.work.totalBoxPairs == 1); // contraction enters; paired callback admission refuses before debit
    CHECK(refused.work.generatedItems == 0);
    CHECK(refused.work.deepestRootRefinement == 2);
    CHECK(items.session->cumulativeWork().generatedItems == options.maxGeneratedItems);
    checkSameDomain(items.session->snapshot(handle)->event.isolation, before.event.isolation);
    CHECK(items.session->snapshot(handle)->admittedContractions == 2);

    options = strictOptions();
    options.maxDepth = 3;
    auto depth = findCertifiedIntersections(endpointRefineCurves(), options);
    REQUIRE(depth.status == LC_IntersectionStatus::Ok);
    const auto depthHandle = depth.session->rootHandle(0);
    for (unsigned h = 1; h <= 3; ++h) {
        const auto attempt = depth.session->contract(depthHandle, refineAllowance(std::numeric_limits<unsigned>::max()));
        CHECK((attempt.status == LC_IntersectionStatus::Ok || attempt.status == LC_IntersectionStatus::AmbiguousTopology));
        CHECK(attempt.work.totalBoxPairs == 1);
        CHECK(attempt.work.deepestRootRefinement == h);
        CHECK(depth.session->snapshot(depthHandle)->admittedContractions == h);
    }
    const auto exhausted = depth.session->contract(depthHandle, refineAllowance(std::numeric_limits<unsigned>::max()));
    CHECK(exhausted.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(exhausted.work.totalBoxPairs == 0);
    CHECK(exhausted.work.deepest() == 0);
    CHECK(depth.session->snapshot(depthHandle)->admittedContractions == 3);
}

TEST_CASE("Singular issued contacts use qualified analytic contraction or honest nonterminal refusal",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    for (const bool cusp : {false, true}) {
        CAPTURE(cusp);
        auto probe = std::make_shared<RefineProbe>();
        auto query = findCertifiedIntersections(singularRefineCurves(cusp, probe), strictOptions());
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        const auto original = *query.session->snapshot(handle);
        probe->unavailable = true;
        const auto unknown = query.session->contract(handle, refineAllowance());
        CHECK(unknown.status == LC_IntersectionStatus::AmbiguousTopology);
        CHECK_FALSE(unknown.snapshot);
        CHECK(unknown.work.totalBoxPairs == 2); // contraction + unavailable certificate callback
        CHECK(unknown.work.generatedItems == 1);
        CHECK(unknown.work.deepestRootRefinement == 1);
        REQUIRE(query.session->snapshot(handle));
        checkSameDomain(query.session->snapshot(handle)->event.isolation, original.event.isolation);
        probe->unavailable = false;
        const auto step = query.session->contract(handle, {2, 2, 2});
        REQUIRE(step.status == LC_IntersectionStatus::Ok);
        CHECK(step.work.totalBoxPairs == 2);
        CHECK(step.work.generatedItems == 2); // callback record + narrowed event
        CHECK(step.work.deepestRootRefinement == 2);
        CHECK(step.snapshot->event.proof == original.event.proof);
        checkSameDomain(step.snapshot->event.proofDomain, original.event.proofDomain);
        CHECK(step.snapshot->event.isolation.parameterA.contains(0.5));
        CHECK(step.snapshot->event.isolation.parameterB.contains(0.5));
        CHECK(step.snapshot->imageX.contains(0.5));
        CHECK(step.snapshot->imageY.contains(0.0));
        CHECK(step.snapshot->event.isolation.parameterA.width() < original.event.isolation.parameterA.width());
    }
    auto shortCertificate = findCertifiedIntersections(singularRefineCurves(false), strictOptions());
    REQUIRE(shortCertificate.status == LC_IntersectionStatus::Ok);
    const auto shortWork = shortCertificate.session->contract(shortCertificate.session->rootHandle(0), {1, 1, 1});
    CHECK(shortWork.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(shortWork.work.totalBoxPairs == 1);
    CHECK(shortWork.work.deepestRootRefinement == 1);
    CHECK(shortCertificate.session->snapshot(shortCertificate.session->rootHandle(0)));
}

TEST_CASE("Malformed analytic categories terminally invalidate retained roots but not legacy policy",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    for (const bool excluded : {false, true}) {
        CAPTURE(excluded);
        auto probe = std::make_shared<RefineProbe>();
        auto query = findCertifiedIntersections(singularRefineCurves(false, probe), strictOptions());
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        probe->wrongUniqueCategory = !excluded;
        probe->wrongExcludedCategory = excluded;
        const auto refused = query.session->contract(handle, refineAllowance());
        CHECK(refused.status == LC_IntersectionStatus::InvalidInput);
        CHECK_FALSE(refused.snapshot);
        CHECK(refused.work.totalBoxPairs == 2);
        CHECK(refused.work.deepestRootRefinement == 1);
        CHECK(query.session->rootCount() == 0);
        CHECK_FALSE(query.session->snapshot(handle));
        CHECK_FALSE(query.session->snapshot(query.session->rootHandle(0)));
        const auto spent = query.session->cumulativeWork();
        const auto bad = query.session->contract({}, refineAllowance());
        CHECK(bad.status == LC_IntersectionStatus::InvalidInput);
        CHECK(bad.work.totalBoxPairs == 0);
        LC_CertifiedIntersectionSession moved{std::move(*query.session)};
        const auto again = moved.contract(handle, refineAllowance());
        CHECK(again.status == LC_IntersectionStatus::InvalidInput);
        CHECK(again.work.totalBoxPairs == 0);
        CHECK(moved.cumulativeWork().totalBoxPairs == spent.totalBoxPairs);
        CHECK(moved.rootCount() == 0);

        auto legacy = singularRefineCurves(false, probe);
        const auto oldPolicy = findIntersections(*legacy, strictOptions());
        CHECK(oldPolicy.status == LC_IntersectionStatus::AmbiguousTopology);
    }
}

TEST_CASE("An exact singular root refuses unchanged contraction without losing its existing proof",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto provider = singularRefineCurves(true);
    provider->curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate proof;
        proof.proofDomain = box;
        proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
        proof.proof = LC_IntersectionProof::AnalyticCusp;
        proof.kind = Kind::Tangent;
        proof.isolationA = proof.isolationB = LC_Interval::point(0.5);
        return proof; // exact y=(u-.5)^2=0 and x_A=t proves the unique parameter pair
    };
    auto query = findCertifiedIntersections(std::move(provider), strictOptions());
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    const auto handle = query.session->rootHandle(0);
    const auto original = *query.session->snapshot(handle);
    for (unsigned h : {1u, 2u}) {
        const auto attempt = query.session->contract(handle, refineAllowance());
        CHECK(attempt.status == LC_IntersectionStatus::AmbiguousTopology);
        CHECK_FALSE(attempt.snapshot);
        CHECK(attempt.work.totalBoxPairs == 2);
        CHECK(attempt.work.generatedItems == 1); // unchanged contraction still admitted its analytic callback
        CHECK(attempt.work.deepestRootRefinement == h);
        REQUIRE(query.session->snapshot(handle));
        CHECK(query.session->snapshot(handle)->admittedContractions == h);
        checkSameDomain(query.session->snapshot(handle)->event.isolation, original.event.isolation);
        checkSameDomain(query.session->snapshot(handle)->event.proofDomain, original.event.proofDomain);
    }
}

TEST_CASE("Provider contradictions and exceptions cannot leave a reusable trusted session",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    for (const unsigned fault : {0u, 1u, 2u}) {
        CAPTURE(fault);
        auto probe = std::make_shared<RefineProbe>();
        auto query = findCertifiedIntersections(endpointRefineCurves({0.25}, probe), strictOptions());
        REQUIRE(query.status == LC_IntersectionStatus::Ok);
        const auto handle = query.session->rootHandle(0);
        const auto before = query.session->cumulativeWork();
        probe->invalidBounds = fault == 0;
        probe->translated = fault == 1;
        probe->throwBounds = fault == 2;
        if (fault == 2) {
            REQUIRE_THROWS_AS(query.session->contract(handle, refineAllowance()), std::runtime_error);
        } else {
            const auto failed = query.session->contract(handle, refineAllowance());
            CHECK(failed.status == LC_IntersectionStatus::InvalidInput);
            CHECK_FALSE(failed.snapshot);
            CHECK(failed.work.totalBoxPairs == 1);
            CHECK(failed.work.generatedItems == (fault == 1 ? 1 : 0));
        }
        CHECK(query.session->rootCount() == 0);
        CHECK_FALSE(query.session->snapshot(handle));
        CHECK(query.session->cumulativeWork().totalBoxPairs == before.totalBoxPairs + 1);
        CHECK(query.session->cumulativeWork().deepestRootRefinement == 1);
        const auto calls = probe->bounds;
        probe->invalidBounds = probe->translated = probe->throwBounds = false;
        const auto after = query.session->contract(handle, refineAllowance());
        CHECK(after.status == LC_IntersectionStatus::InvalidInput);
        CHECK(after.work.totalBoxPairs == 0);
        CHECK(after.work.generatedItems == 0);
        CHECK(probe->bounds == calls);
    }
}

TEST_CASE("Overlapping self occurrences cannot become retained unique-root credentials",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    const auto provider = [] {
        auto curves = std::make_unique<CertifiedPolynomials>(std::vector<PolynomialPiece>{
            {{0, 0, 1}, {0, 45, -105, 70}, {0, 30, -30, 0}}});
        curves->contactProof = [](const LC_IntersectionDomain&) {
            LC_AnalyticIntersectionCertificate proof;
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            proof.proof = LC_IntersectionProof::AnalyticCusp;
            proof.proofDomain = {0, 0, LC_Interval::hull(0, 1), LC_Interval::hull(0, 1)};
            proof.isolationA = proof.isolationB = LC_Interval::point(0.5);
            return proof; // intentionally impossible: the diagonal has nonisolated equal occurrences
        };
        return curves;
    };
    auto legacy = provider();
    CHECK(findIntersections(*legacy, strictOptions()).status == LC_IntersectionStatus::AmbiguousTopology);
    const auto retained = findCertifiedIntersections(provider(), strictOptions());
    CHECK(retained.status == LC_IntersectionStatus::InvalidInput);
    CHECK_FALSE(retained.session);
}

TEST_CASE("Observed intersection depths distinguish roots from unexamined work",
          "[lc-offsetcurve][geometry][intersection-accounting]") {
    LC_IntersectionWorkStats work;
    CHECK(work.deepest() == 0);
    work.deepestPreparation = 2;
    work.deepestPairRefinement = 4;
    work.deepestOrderingRefinement = 3;
    CHECK(work.deepest() == 4);
    work.deepestOrderingRefinement = std::numeric_limits<unsigned>::max();
    CHECK(work.deepest() == std::numeric_limits<unsigned>::max());

    for (const bool strict : {false, true}) {
        CAPTURE(strict);
        auto options = strictOptions();
        options.strict = strict;
        options.maxDepth = options.maxLeafDepth = 0;
        AnalyticLines crossing{{1.0, 0.0}, {0.0, 1.0}};
        const auto result = findIntersections(crossing, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 1);
        CHECK(result.work.generatedLeaves == 2);
        CHECK(result.work.refinementBoxPairs == 1);
        CHECK(result.work.deepestPreparation == 0);
        CHECK(result.work.deepestPairRefinement == 0);
        CHECK(result.work.deepestOrderingRefinement == 0);
        CHECK(result.work.deepest() == 0);

        CertifiedPolynomials empty{{}};
        const auto invalid = findIntersections(empty, options);
        CHECK(invalid.status == LC_IntersectionStatus::InvalidInput);
        CHECK(invalid.work.totalBoxPairs == 0);
        CHECK(invalid.work.generatedLeaves == 0);
        CHECK(invalid.work.deepest() == 0);

        options.maxBoxPairs = 0;
        const auto unexamined = findIntersections(crossing, options);
        CHECK(unexamined.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(unexamined.work.totalBoxPairs == 0);
        CHECK(unexamined.work.refinementBoxPairs == 0);
        CHECK(unexamined.work.deepest() == 0);
    }
}

TEST_CASE("Preparation depths follow independently traced dyadic bounds on every exit",
          "[lc-offsetcurve][geometry][intersection-accounting]") {
    for (const bool strict : {false, true}) {
        CAPTURE(strict);
        AccountingCurves curves{{polynomialLine(0, {0, 0}, {1, 0}),
                                 polynomialLine(1, {0, 4}, {1, 0})}};
        curves.derivativeBounds = [](const std::size_t segment, const double from, const double to,
                                     LC_Interval& dx, LC_Interval& dy) {
            if (to - from > (segment == 0 ? 0.125 : 0.5)) {
                dx = dy = LC_Interval::hull(-1.0, 1.0);
            }
            return true;
        };
        auto options = strictOptions();
        options.strict = strict;
        options.maxLeafDepth = 3;
        const auto exact = findIntersections(curves, options);
        REQUIRE(exact.status == LC_IntersectionStatus::Ok);
        CHECK(exact.work.generatedLeaves == 10);
        CHECK(preparationTraceDepth(curves) == 3);
        CHECK(exact.work.deepestPreparation == preparationTraceDepth(curves));
        CHECK(exact.work.deepestPairRefinement == 0);
        CHECK(exact.work.deepestOrderingRefinement == 0);
        CHECK(exact.work.deepest() == 3);

        curves.calls.clear();
        options.maxLeafDepth = 2;
        const auto shortDepth = findIntersections(curves, options);
        CHECK(shortDepth.status == (strict ? LC_IntersectionStatus::LimitExceeded :
                                            LC_IntersectionStatus::AmbiguousTopology));
        CHECK(shortDepth.intersections.empty());
        CHECK(preparationTraceDepth(curves) == 2);
        CHECK(shortDepth.work.deepestPreparation == preparationTraceDepth(curves));
        CHECK(shortDepth.work.generatedLeaves == 0);

        curves.calls.clear();
        options.maxLeafDepth = 8;
        const auto loose = curves.derivativeBounds;
        curves.derivativeBounds = [loose](const std::size_t segment, const double from, const double to,
                                         LC_Interval& dx, LC_Interval& dy) {
            return !(from < to && to - from <= 0.125) && loose(segment, from, to, dx, dy);
        };
        const auto invalid = findIntersections(curves, options);
        CHECK(invalid.status == (strict ? LC_IntersectionStatus::InvalidInput :
                                         LC_IntersectionStatus::AmbiguousTopology));
        CHECK(invalid.intersections.empty());
        // Ordinary preparation keeps subdividing a refused bound; strict preparation stops at that examination.
        const unsigned failedDepth = strict ? 3u : options.maxLeafDepth;
        CHECK(preparationTraceDepth(curves) == failedDepth);
        CHECK(invalid.work.deepestPreparation == preparationTraceDepth(curves));
        CHECK(invalid.work.deepest() == failedDepth);
    }
}

TEST_CASE("Refused preparation children and rounded midpoint stagnation do not invent depth",
          "[lc-offsetcurve][geometry][intersection-accounting]") {
    AccountingCurves children{{polynomialLine(0, {0, 0}, {1, 0})}};
    children.derivativeBounds = [](std::size_t, const double from, const double to,
                                   LC_Interval& dx, LC_Interval& dy) {
        if (to - from > 0.125) {
            dx = dy = LC_Interval::hull(-1.0, 1.0);
        }
        return true;
    };
    auto options = strictOptions();
    options.maxGeneratedItems = 8; // root + two (callback + two children) groups + final unavailable callback
    const auto refused = findIntersections(children, options);
    CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(refused.work.generatedItems == 8);
    CHECK(refused.work.generatedLeaves == 0);
    CHECK(preparationTraceDepth(children) == 2);
    CHECK(refused.work.deepestPreparation == preparationTraceDepth(children));

    for (const bool strict : {false, true}) {
        CAPTURE(strict);
        AccountingCurves rounded{{polynomialLine(0, {-1e16, 0}, {1, 0}, 1e16, 1e16 + 16)}};
        rounded.derivativeBounds = [](std::size_t, double, double, LC_Interval& dx, LC_Interval& dy) {
            dx = dy = LC_Interval::hull(-1.0, 1.0);
            return true;
        };
        options = strictOptions();
        options.strict = strict;
        options.maxLeafDepth = 8;
        const auto stagnant = findIntersections(rounded, options);
        CHECK(stagnant.status == LC_IntersectionStatus::AmbiguousTopology);
        CHECK(stagnant.intersections.empty());
        CHECK(preparationTraceDepth(rounded) == 3);
        CHECK(stagnant.work.deepestPreparation == preparationTraceDepth(rounded));
        CHECK(stagnant.work.deepest() == 3);
    }
}

TEST_CASE("Pair depths count charged examined cells rather than pending subdivisions",
          "[lc-offsetcurve][geometry][intersection-accounting]") {
    AccountingCurves curves{{polynomialLine(0, {-0.375, 0}, {1, 0}),
                             polynomialLine(1, {0, -0.625}, {0, 1})}};
    curves.derivativeBounds = [](std::size_t, const double from, const double to,
                                 LC_Interval& dx, LC_Interval& dy) {
        if (from < to) {
            dx = dy = LC_Interval::hull(-2.0, 2.0);
        }
        return true;
    };
    curves.curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
        return LC_AnalyticLeafCertificate{true, segment, parameter}; // both exact nonconstant lines are injective
    };
    auto options = strictOptions();
    options.maxDepth = 2;
    const auto baseline = findIntersections(curves, options);
    REQUIRE(baseline.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(baseline.intersections.empty());
    CHECK(baseline.work.deepestPreparation == 0);
    CHECK(pairTraceDepth(curves) == 2);
    CHECK(baseline.work.deepestPairRefinement == pairTraceDepth(curves));
    CHECK(baseline.work.deepestOrderingRefinement == 0);
    REQUIRE(baseline.work.certificateBoxPairs == 2 + 3); // two leaf callbacks + three entered solve-cell callbacks

    for (const unsigned admitted : {1u, 2u}) {
        CAPTURE(admitted);
        curves.calls.clear();
        options.maxBoxPairs = 2 + 1 + 2 * admitted; // leaf callbacks + hierarchy pair + N (cell + callback) groups
        const auto shortWork = findIntersections(curves, options);
        CHECK(shortWork.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(shortWork.intersections.empty());
        CHECK(shortWork.work.totalBoxPairs == options.maxBoxPairs);
        CHECK(shortWork.work.refinementBoxPairs == admitted);
        CHECK(pairTraceDepth(curves) == admitted - 1);
        CHECK(shortWork.work.deepestPairRefinement == pairTraceDepth(curves));
    }

    curves.calls.clear();
    curves.derivativeBounds = [](std::size_t, const double from, const double to,
                                 LC_Interval& dx, LC_Interval& dy) {
        if (to - from > 0.25) {
            dx = dy = LC_Interval::hull(-2.0, 2.0);
        }
        return true;
    };
    options = strictOptions();
    options.maxDepth = 16;
    const auto resolved = findIntersections(curves, options);
    REQUIRE(resolved.status == LC_IntersectionStatus::Ok);
    REQUIRE(resolved.intersections.size() == 1);
    const unsigned requiredDepth = pairTraceDepth(curves);
    REQUIRE(requiredDepth > 2);
    CHECK(resolved.work.deepestPairRefinement == requiredDepth);

    curves.calls.clear();
    options.maxDepth = requiredDepth;
    const auto exactDepth = findIntersections(curves, options);
    REQUIRE(exactDepth.status == LC_IntersectionStatus::Ok);
    CHECK(exactDepth.work.deepestPairRefinement == requiredDepth);
    CHECK(pairTraceDepth(curves) == requiredDepth);

    curves.calls.clear();
    options.maxDepth = requiredDepth - 1;
    const auto shortDepth = findIntersections(curves, options);
    CHECK(shortDepth.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(shortDepth.intersections.empty());
    CHECK(pairTraceDepth(curves) == requiredDepth - 1);
    CHECK(shortDepth.work.deepestPairRefinement == pairTraceDepth(curves));

    curves.calls.clear();
    curves.derivativeBounds = [](std::size_t, const double from, const double to,
                                 LC_Interval& dx, LC_Interval& dy) {
        if (to - from == 0.5) {
            return false;
        }
        if (from < to) {
            dx = dy = LC_Interval::hull(-2.0, 2.0);
        }
        return true;
    };
    options = strictOptions();
    const auto invalid = findIntersections(curves, options);
    CHECK(invalid.status == LC_IntersectionStatus::InvalidInput);
    CHECK(invalid.intersections.empty());
    REQUIRE_FALSE(curves.calls.empty());
    unsigned failedDepth = 0;
    REQUIRE(examinedDepth(curves.calls.back(), curves.segments()[curves.calls.back().segment], failedDepth));
    CHECK(failedDepth == 1);
    CHECK(invalid.work.deepestPairRefinement == failedDepth);

    AccountingCurves ordinary{{{{0, 0, 1}, {0, 1, 0, 0}, {3.0 / 64.0, -0.25, 0.25, 0}},
                               polynomialLine(1, {0, 0}, {1, 0})}};
    options = strictOptions();
    options.strict = false;
    options.maxDepth = 2;
    const auto ordinaryResult = findIntersections(ordinary, options);
    CHECK(ordinaryResult.work.deepestPreparation == 0);
    CHECK(pairTraceDepth(ordinary) == 2);
    CHECK(ordinaryResult.work.deepestPairRefinement == pairTraceDepth(ordinary));
    CHECK(ordinaryResult.work.deepestOrderingRefinement == 0);
}

TEST_CASE("Strict ordering depths survive contraction limits invalid bounds and ambiguity",
          "[lc-offsetcurve][geometry][intersection-accounting]") {
    AccountingCurves curves{{polynomialLine(0, {0, 0}, {1, 0}),
                             polynomialLine(1, {0.25, 0}, {0, 1}),
                             polynomialLine(2, {0.5, 0}, {0, 1})}};
    curves.curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate certificate;
        if (box.segmentA != 0 || (box.segmentB != 1 && box.segmentB != 2)) {
            return certificate;
        }
        certificate.proofDomain = box;
        const double root = box.segmentB == 1 ? 0.25 : 0.5;
        if (!box.parameterA.contains(root) || !box.parameterB.contains(0.0)) {
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            certificate.proof = LC_IntersectionProof::AnalyticExclusion;
        } else {
            // Exact horizontal/vertical lines have just this one contact, at the vertical branch's free start.
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proof = LC_IntersectionProof::AnalyticEndpoint;
            certificate.kind = Kind::Endpoint;
            certificate.isolationA = LC_Interval::hull(std::max(0.125, box.parameterA.lo()),
                                                       std::min(0.625, box.parameterA.hi()));
            certificate.isolationB = LC_Interval::point(0.0);
        }
        return certificate;
    };
    auto options = strictOptions();
    options.maxDepth = 1;
    const auto baseline = findIntersections(curves, options);
    REQUIRE(baseline.status == LC_IntersectionStatus::Ok);
    REQUIRE(baseline.intersections.size() == 2);
    CHECK(orderingPointCalls(curves) == 2);
    CHECK(baseline.work.deepestPreparation == 0);
    CHECK(baseline.work.deepestPairRefinement == 0);
    CHECK(baseline.work.deepestOrderingRefinement == 1);
    CHECK(baseline.work.deepest() == 1);

    curves.calls.clear();
    options.maxDepth = 0;
    const auto shortDepth = findIntersections(curves, options);
    CHECK(shortDepth.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(shortDepth.intersections.empty());
    CHECK(orderingPointCalls(curves) == 0);
    CHECK(shortDepth.work.deepestOrderingRefinement == 0);

    for (const std::size_t admitted : {0u, 1u}) {
        CAPTURE(admitted);
        curves.calls.clear();
        options.maxDepth = 1;
        // The final comparison follows two contractions. Admit only the preceding comparison and N contractions.
        options.maxBoxPairs = baseline.work.totalBoxPairs - 3 + admitted;
        const auto shortWork = findIntersections(curves, options);
        CHECK(shortWork.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(shortWork.intersections.empty());
        CHECK(shortWork.work.totalBoxPairs == options.maxBoxPairs);
        CHECK(orderingPointCalls(curves) == admitted);
        CHECK(shortWork.work.deepestOrderingRefinement == admitted);
    }

    curves.calls.clear();
    options = strictOptions();
    curves.derivativeBounds = [](const std::size_t segment, const double from, const double to,
                                 LC_Interval&, LC_Interval&) {
        return !(segment == 0 && from == 0.375 && to == from);
    };
    const auto invalid = findIntersections(curves, options);
    CHECK(invalid.status == LC_IntersectionStatus::InvalidInput);
    CHECK(invalid.intersections.empty());
    CHECK(orderingPointCalls(curves) == 1);
    CHECK(invalid.work.deepestOrderingRefinement == 1);

    curves.calls.clear();
    curves.derivativeBounds = [](std::size_t, const double from, const double to,
                                 LC_Interval& dx, LC_Interval& dy) {
        if (from < to) {
            dx = dy = LC_Interval::hull(-2.0, 2.0);
        }
        return true;
    };
    curves.curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
        return LC_AnalyticLeafCertificate{true, segment, parameter}; // all three nonconstant lines are injective
    };
    const auto ambiguous = findIntersections(curves, options);
    CHECK(ambiguous.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(ambiguous.intersections.empty());
    CHECK(orderingPointCalls(curves) == 2);
    CHECK(ambiguous.work.deepestOrderingRefinement == 1);
}

TEST_CASE("Strict transverse certificates use outward points rather than cancellation seeds",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{polynomialLine(0, {-0.5, 0}, {1, 0}),
                                  polynomialLine(1, {0, -0.5}, {0, 1})}};
    auto options = strictOptions();
    for (const double shift : {0.0, 1e12}) {
        CAPTURE(shift);
        curves.seedShift = shift; // finite estimates are deliberately poor; the exact residual still has its own bounds
        const auto result = findIntersections(curves, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 1);
        checkStrictWork(result, options);
        const auto& root = result.intersections.front();
        CHECK(root.proof == LC_IntersectionProof::IntervalUniqueTransverse);
        CHECK(root.kind == Kind::Transverse);
        CHECK(root.isolation.segmentA == 0);
        CHECK(root.isolation.segmentB == 1);
        CHECK(root.isolation.parameterA.contains(0.5));
        CHECK(root.isolation.parameterB.contains(0.5));
        CHECK(root.point.distanceTo({0, 0}) < 1e-12);
    }
    curves.seedShift = 0.0;
    options.strict = false;
    options.maxGeneratedItems = 0; // strict-only limits/hooks cannot affect ordinary callers
    curves.contactProof = [](const auto&) {
        LC_AnalyticIntersectionCertificate invalid;
        invalid.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
        return invalid;
    };
    const auto ordinary = findIntersections(curves, options);
    REQUIRE(ordinary.status == LC_IntersectionStatus::Ok);
    REQUIRE(ordinary.intersections.size() == 1);
    CHECK(ordinary.intersections.front().proof == LC_IntersectionProof::Uncertified);
    CHECK(ordinary.work.generatedItems == 0);
    CHECK(ordinary.work.certificateBoxPairs == 0);
    checkWork(ordinary, options);
}

TEST_CASE("Strict intersections retain monotone transverse analytic proof tokens",
          "[lc-offsetcurve][geometry][intersection-strict][analytic-proof]") {
    auto curves = endpointRefineCurves({0.25});
    curves->curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate proof;
        if (box.segmentA != 0 || box.segmentB != 1) return proof;
        proof.proofDomain = box;
        if (!box.parameterA.contains(0.25) || !box.parameterB.contains(0.0)) {
            proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            proof.proof = LC_IntersectionProof::AnalyticExclusion;
            return proof;
        }
        proof.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
        proof.proof = LC_IntersectionProof::AnalyticMonotoneTransverse;
        proof.isolationA = LC_Interval::point(0.25);
        proof.isolationB = LC_Interval::point(0.0);
        proof.kind = Kind::Transverse;
        return proof;
    };
    const auto query = findCertifiedIntersections(std::move(curves), strictOptions());
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session);
    REQUIRE(query.session->hasValidProofs());
    REQUIRE(query.session->rootCount() == 1);
    const auto root = query.session->snapshot(query.session->rootHandle(0));
    REQUIRE(root);
    CHECK(root->event.proof == LC_IntersectionProof::AnalyticMonotoneTransverse);
    CHECK(root->event.kind == Kind::Transverse);
    CHECK(root->event.isolation.parameterA.contains(0.25));
    CHECK(root->event.isolation.parameterB.contains(0.0));
    CHECK(root->event.point.distanceTo({0.25, 0.0}) == 0.0);
}

TEST_CASE("Strict root contraction normalizes disparate parameter scales",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology][parameter-scale]") {
    constexpr double rootParameter = 127.430125;
    constexpr double sourceDx = 1.0 / 256.0;
    constexpr double sourceDy = 1.0 / 131072.0;
    CertifiedPolynomials curves{{
        polynomialLine(0, {-rootParameter * sourceDx, -rootParameter * sourceDy}, {sourceDx, sourceDy},
                       127.429, 127.431),
        polynomialLine(1, {-1.0, 0.0}, {2.0, 0.0})}};
    const auto options = strictOptions();
    auto query = findCertifiedIntersections(std::make_unique<CertifiedPolynomials>(curves), options);
    REQUIRE(query.status == LC_IntersectionStatus::Ok);
    REQUIRE(query.session);
    REQUIRE(query.session->rootCount() == 1);
    const auto handle = query.session->rootHandle(0);
    const auto initial = query.session->snapshot(handle);
    REQUIRE(initial);
    CHECK(initial->event.proof == LC_IntersectionProof::IntervalUniqueTransverse);
    CHECK(initial->event.isolation.parameterA.contains(rootParameter));
    CHECK(initial->event.isolation.parameterB.contains(0.5));

    CHECK(initial->event.isolation.parameterA.width() < 2e-13);
    CHECK(initial->event.isolation.parameterB.width() < 2e-13);
    CHECK(initial->imageX.width() < 1e-12);
    CHECK(initial->imageY.width() < 1e-12);
    CHECK(initial->imageX.contains(initial->event.point.x));
    CHECK(initial->imageY.contains(initial->event.point.y));

    const auto fixedPoint = query.session->contract(handle, refineAllowance());
    REQUIRE(fixedPoint.status == LC_IntersectionStatus::Ok);
    REQUIRE(fixedPoint.snapshot);
    const auto& contracted = *fixedPoint.snapshot;
    checkSameDomain(contracted.event.proofDomain, initial->event.proofDomain);
    CHECK(contracted.event.isolation.parameterA.contains(rootParameter));
    CHECK(contracted.event.isolation.parameterB.contains(0.5));
    CHECK(contracted.event.isolation.parameterA.width() <= initial->event.isolation.parameterA.width());
    CHECK(contracted.event.isolation.parameterB.width() <= initial->event.isolation.parameterB.width());
    CHECK((contracted.event.isolation.parameterA.width() < initial->event.isolation.parameterA.width() ||
           contracted.event.isolation.parameterB.width() < initial->event.isolation.parameterB.width()));
    CHECK(contracted.imageX.lo() >= initial->imageX.lo());
    CHECK(contracted.imageX.hi() <= initial->imageX.hi());
    CHECK(contracted.imageY.lo() >= initial->imageY.lo());
    CHECK(contracted.imageY.hi() <= initial->imageY.hi());
}

TEST_CASE("Strict isolation keeps nearby distinct roots below the numerical merge tolerance",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    const double lo = 0.5 - 1.0 / 1024.0;
    const double hi = 0.5 + 1.0 / 1024.0;
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}),
        {{1, 0, 1}, {0, 1, 0, 0}, {lo * hi, -1, 1, 0}}}};
    auto options = strictOptions();
    options.tolerance = 0.1;
    const auto result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 2);
    checkStrictWork(result, options);
    CHECK(result.intersections[0].isolation.parameterA.contains(lo));
    CHECK(result.intersections[1].isolation.parameterA.contains(hi));
    CHECK(result.intersections[0].isolation.parameterA.hi() < result.intersections[1].isolation.parameterA.lo());
    CHECK(result.intersections[0].isolation.parameterB.hi() < result.intersections[1].isolation.parameterB.lo());
    CHECK(result.work.certificateBoxPairs > 0);
}

TEST_CASE("Strict global ordering considers shared branches with different partners",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    const double first = 0.5 - 1.0 / 1024.0;
    const double second = 0.5 + 1.0 / 1024.0;
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}),
        polynomialLine(1, {first, -0.5}, {0, 1}), polynomialLine(2, {second, -0.5}, {0, 1})}};
    auto options = strictOptions();
    options.tolerance = 1.0;
    const auto ordered = findIntersections(curves, options);
    REQUIRE(ordered.status == LC_IntersectionStatus::Ok);
    REQUIRE(ordered.intersections.size() == 2);
    checkStrictWork(ordered, options);
    CHECK(ordered.intersections[0].branchB == 1);
    CHECK(ordered.intersections[1].branchB == 2);
    CHECK(ordered.intersections[0].isolation.parameterA.hi() < ordered.intersections[1].isolation.parameterA.lo());

    CertifiedPolynomials triple{{polynomialLine(0, {-0.5, 0}, {1, 0}),
        polynomialLine(1, {0, -0.5}, {0, 1}), polynomialLine(2, {-0.5, -0.5}, {1, 1})}};
    const auto unresolved = findIntersections(triple, options);
    CHECK(unresolved.status == LC_IntersectionStatus::AmbiguousTopology);
    checkStrictWork(unresolved, options);
    CHECK(unresolved.work.certificateBoxPairs > 0);
    options.strict = false;
    options.tolerance = 1e-9;
    const auto ordinary = findIntersections(triple, options);
    REQUIRE(ordinary.status == LC_IntersectionStatus::Ok);
    CHECK(ordinary.intersections.size() == 3);
}

TEST_CASE("Qualified partition endpoints merge by exact occurrence not spatial proximity",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}, 0.0, 0.5),
        polynomialLine(0, {0, 0}, {1, 0}, 0.5, 1.0), polynomialLine(1, {0.5, -0.5}, {0, 1})}};
    curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate certificate;
        certificate.proofDomain = box;
        if (box.parameterA.contains(0.5) && box.parameterB.contains(0.5)) {
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proof = LC_IntersectionProof::AnalyticEndpoint;
            certificate.isolationA = certificate.isolationB = LC_Interval::point(0.5);
            certificate.kind = Kind::Transverse;
        } else {
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            certificate.proof = LC_IntersectionProof::AnalyticExclusion;
        }
        return certificate;
    };
    auto options = strictOptions();
    options.maxDepth = 0;
    const auto result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    checkStrictWork(result, options);
    CHECK(result.intersections.front().isolation.parameterA.lo() == 0.5);
    CHECK(result.intersections.front().isolation.parameterA.hi() == 0.5);
    CHECK(result.intersections.front().kind == Kind::Transverse);
    CHECK(result.work.generatedItems >= 6); // three initial boxes, two event records, and their derived merge
}

TEST_CASE("Strict tiny self loops cannot disappear through small-image preparation or pruning",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    const double scale = 1e-9;
    CertifiedPolynomials loop{{{{0, 0, 1}, {0, 45 * scale, -105 * scale, 70 * scale},
                                                      {0, 30 * scale, -30 * scale, 0}}}};
    auto options = strictOptions();
    options.tolerance = 1e-3;
    const auto result = findIntersections(loop, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    checkStrictWork(result, options);
    const auto& root = result.intersections.front();
    CHECK(root.branchA == 0);
    CHECK(root.branchB == 0);
    CHECK(root.isolation.parameterA.contains(0.5 * (1.0 - std::sqrt(3.0 / 7.0))));
    CHECK(root.isolation.parameterB.contains(0.5 * (1.0 + std::sqrt(3.0 / 7.0))));
    CHECK(root.isolation.parameterA.contains(root.parameterA));
    CHECK(root.isolation.parameterB.contains(root.parameterB));
    CHECK(root.isolation.parameterA.hi() < root.isolation.parameterB.lo());
    CHECK(root.proof == LC_IntersectionProof::IntervalUniqueTransverse);
}

TEST_CASE("Strict joined-end exclusions do not suppress an adjacent segment re-crossing",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}),
                                  {{0, 1, 2}, {2, -1, 0, 0}, {1.5, -2.5, 1, 0}}}};
    curves.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate certificate;
        // The only non-construction intersection is (t,u)=(0.5,1.5).
        // Exclude the joined end only after this WHOLE box excludes that second root.
        if (!box.parameterA.contains(0.5) || !box.parameterB.contains(1.5)) {
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
            certificate.proof = LC_IntersectionProof::AnalyticExclusion;
            certificate.proofDomain = box;
        }
        return certificate;
    };
    auto options = strictOptions();
    options.tolerance = 1.0;
    const auto result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    checkStrictWork(result, options);
    CHECK(result.intersections.front().isolation.parameterA.contains(0.5));
    CHECK(result.intersections.front().isolation.parameterB.contains(1.5));
    CHECK(result.intersections.front().proof == LC_IntersectionProof::IntervalUniqueTransverse);
    CHECK(result.work.certificateBoxPairs > 0);
}

TEST_CASE("Strict analytic tangency and cusp certificates carry explicit classifications",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    for (const bool cusp : {false, true}) {
        CertifiedPolynomials curves{cusp ? std::vector<PolynomialPiece>{
            {{0, -1, 1}, {0, 0, 1, 0}, {0, 0, 0, 1}}, polynomialLine(1, {0, 0}, {0, 1}, -1, 1)} :
            std::vector<PolynomialPiece>{polynomialLine(0, {0, 0}, {1, 0}),
                                        {{1, 0, 1}, {0, 1, 0, 0}, {0.25, -1, 1, 0}}}};
        if (cusp) {
            // (t^2,t^3) is injective on the WHOLE interval despite its stationary interior point.
            curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
                return LC_AnalyticLeafCertificate{true, segment, parameter};
            };
        }
        curves.contactProof = [cusp](const LC_IntersectionDomain& box) {
            LC_AnalyticIntersectionCertificate certificate;
            certificate.proofDomain = box;
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proof = cusp ? LC_IntersectionProof::AnalyticCusp : LC_IntersectionProof::AnalyticTangency;
            certificate.isolationA = certificate.isolationB = LC_Interval::point(cusp ? 0.0 : 0.5);
            certificate.kind = Kind::Tangent;
            return certificate;
        };
        auto options = strictOptions();
        options.maxDepth = options.maxLeafDepth = 0;
        const auto qualified = findIntersections(curves, options);
        REQUIRE(qualified.status == LC_IntersectionStatus::Ok);
        REQUIRE(qualified.intersections.size() == 1);
        CHECK(qualified.intersections.front().proof ==
              (cusp ? LC_IntersectionProof::AnalyticCusp : LC_IntersectionProof::AnalyticTangency));
        CHECK(qualified.intersections.front().kind == Kind::Tangent);
        checkStrictWork(qualified, options);
        curves.contactProof = {};
        const auto unresolved = findIntersections(curves, options);
        CHECK(unresolved.status == LC_IntersectionStatus::LimitExceeded);
        checkStrictWork(unresolved, options);
    }
    CertifiedPolynomials retrace{{polynomialLine(0, {0, 0}, {1, 0}), polynomialLine(1, {0, 0}, {1, 0})}};
    auto options = strictOptions();
    options.maxDepth = 0;
    const auto unresolved = findIntersections(retrace, options);
    CHECK(unresolved.status == LC_IntersectionStatus::LimitExceeded);
    checkStrictWork(unresolved, options);
}

TEST_CASE("Strict certificates preserve distinct end occurrences and proven shared triple incidences",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    SECTION("Coincident source ends stay two occurrences against another branch") {
        CertifiedPolynomials curves{{{{0, 0, 1}, {0, 1, -1, 0}, {0, -0.5, 1.5, -1}},
                                      polynomialLine(1, {0, -1}, {0, 2})}};
        curves.successor = [](const std::size_t branch) -> std::ptrdiff_t { return branch == 0 ? 0 : -1; };
        curves.contactProof = [](const LC_IntersectionDomain& box) {
            LC_AnalyticIntersectionCertificate certificate;
            certificate.proofDomain = box;
            if (box.segmentA == box.segmentB) {
                // This simple closed polynomial has only the construction-shared seam, not another self-root.
                certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
                certificate.proof = LC_IntersectionProof::AnalyticExclusion;
            } else if ((box.parameterA.contains(0.0) || box.parameterA.contains(1.0)) && box.parameterB.contains(0.5)) {
                certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
                certificate.proof = LC_IntersectionProof::AnalyticEndpoint;
                certificate.isolationA = LC_Interval::point(box.parameterA.contains(0.0) ? 0.0 : 1.0);
                certificate.isolationB = LC_Interval::point(0.5);
                certificate.kind = Kind::Endpoint;
            } else {
                certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
                certificate.proof = LC_IntersectionProof::AnalyticExclusion;
            }
            return certificate;
        };
        auto options = strictOptions();
        const auto result = findIntersections(curves, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 2);
        checkStrictWork(result, options);
        CHECK(result.intersections[0].parameterA == 0.0);
        CHECK(result.intersections[1].parameterA == 1.0);
        CHECK(result.intersections[0].parameterB == 0.5);
        CHECK(result.intersections[1].parameterB == 0.5);
    }
    SECTION("Analytically exact common occurrences keep all branch-pair incidences") {
        CertifiedPolynomials curves{{polynomialLine(0, {-0.5, 0}, {1, 0}, 0.5, 1),
            polynomialLine(1, {0, -0.5}, {0, 1}, 0.5, 1), polynomialLine(2, {-0.5, -0.5}, {1, 1}, 0.5, 1)}};
        curves.contactProof = [](const LC_IntersectionDomain& box) {
            LC_AnalyticIntersectionCertificate certificate;
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proof = LC_IntersectionProof::AnalyticEndpoint;
            certificate.proofDomain = box;
            certificate.isolationA = certificate.isolationB = LC_Interval::point(0.5);
            return certificate;
        };
        const auto options = strictOptions();
        const auto result = findIntersections(curves, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 3);
        checkStrictWork(result, options);
        CHECK(result.intersections[0].branchA == 0);
        CHECK(result.intersections[0].branchB == 1);
        CHECK(result.intersections[1].branchA == 0);
        CHECK(result.intersections[1].branchB == 2);
        CHECK(result.intersections[2].branchA == 1);
        CHECK(result.intersections[2].branchB == 2);
    }
}

TEST_CASE("Strict stationary leaves require whole-interval analytic injectivity",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{{{0, 0, 1}, {0, 0, 1, 0}, {0, 0, 0, 0}}}};
    auto options = strictOptions();
    options.maxLeafDepth = 0;
    const auto unknown = findIntersections(curves, options);
    CHECK(unknown.status == LC_IntersectionStatus::LimitExceeded);
    checkStrictWork(unknown, options);
    curves.leafProof = [](const std::size_t segment, const LC_Interval& parameter) {
        return LC_AnalyticLeafCertificate{true, segment, parameter}; // t^2 is injective on [0,1]
    };
    options.maxGeneratedItems = 3; // preparation root + analytic leaf certificate + accepted leaf
    const auto qualified = findIntersections(curves, options);
    REQUIRE(qualified.status == LC_IntersectionStatus::Ok);
    CHECK(qualified.intersections.empty());
    CHECK(qualified.work.generatedItems == 3);
    CHECK(qualified.work.generatedLeaves == 1);
    CHECK(qualified.work.certificateBoxPairs == 1);
    checkStrictWork(qualified, options);
    for (int invalid = 0; invalid < 3; ++invalid) {
        curves.leafProof = [invalid](const std::size_t segment, const LC_Interval& parameter) {
            return LC_AnalyticLeafCertificate{true, invalid == 0 ? segment + 1 : segment,
                invalid == 1 ? LC_Interval::point(parameter.lo()) :
                invalid == 2 ? LC_Interval::hull(-1.0, parameter.hi()) : parameter};
        };
        const auto rejected = findIntersections(curves, options);
        CHECK(rejected.status == LC_IntersectionStatus::InvalidInput);
        checkStrictWork(rejected, options);
    }
}

TEST_CASE("Strict malformed contacts and missing endpoint certificates never publish partial events",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}), polynomialLine(1, {1, 0}, {0, 1})}};
    auto options = strictOptions();
    options.maxDepth = 0;
    const auto missing = findIntersections(curves, options);
    CHECK(missing.status == LC_IntersectionStatus::LimitExceeded);
    checkStrictWork(missing, options);
    for (int invalid = -1; invalid < 7; ++invalid) {
        CAPTURE(invalid);
        curves.contactProof = [invalid](const LC_IntersectionDomain& box) {
            LC_AnalyticIntersectionCertificate certificate;
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proof = LC_IntersectionProof::AnalyticEndpoint;
            certificate.proofDomain = box;
            certificate.isolationA = LC_Interval::point(1.0);
            certificate.isolationB = LC_Interval::point(0.0);
            if (invalid == 0) { certificate.proofDomain.segmentA = 100; }
            if (invalid == 1) { certificate.proofDomain.parameterA = LC_Interval::hull(-1.0, 1.0); }
            if (invalid == 2) { certificate.proofDomain.parameterA = LC_Interval::point(1.0); }
            if (invalid == 3) { certificate.isolationA = LC_Interval::point(std::numeric_limits<double>::infinity()); }
            if (invalid == 4) { certificate.isolationB = LC_Interval::point(2.0); }
            if (invalid == 5) { certificate.proof = LC_IntersectionProof::Uncertified; }
            if (invalid == 6) {
                certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Excluded;
                certificate.proof = LC_IntersectionProof::Uncertified;
            }
            return certificate;
        };
        const auto result = findIntersections(curves, options);
        CHECK(result.status == (invalid == -1 ? LC_IntersectionStatus::Ok : invalid >= 5 ?
                               LC_IntersectionStatus::AmbiguousTopology : LC_IntersectionStatus::InvalidInput));
        checkStrictWork(result, options);
        if (invalid == -1) {
            REQUIRE(result.intersections.size() == 1);
            CHECK(result.intersections.front().kind == Kind::Endpoint);
        }
    }
    CertifiedPolynomials partial{{polynomialLine(0, {0, 0}, {1, 0}),
        polynomialLine(1, {0.25, -0.5}, {0, 1}), polynomialLine(2, {0.75, -0.5}, {0, 1})}};
    partial.contactProof = [](const LC_IntersectionDomain& box) {
        LC_AnalyticIntersectionCertificate certificate;
        if (box.segmentB == 2) {
            certificate.outcome = LC_AnalyticIntersectionCertificate::Outcome::Unique;
            certificate.proofDomain.segmentA = 100;
        }
        return certificate;
    };
    const auto rejected = findIntersections(partial, options);
    CHECK(rejected.status == LC_IntersectionStatus::InvalidInput);
    CHECK(rejected.work.generatedItems > 3); // a prior certified root existed internally
    checkStrictWork(rejected, options);
}
