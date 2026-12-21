/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Strict intersection admission, pruning and work limits.

#include "lc_parametriccurveintersection_fixture.h"

TEST_CASE("Strict preflight rejects invalid point bounds seeds and noncontiguous branch domains",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    for (const bool disjoint : {false, true}) {
        for (int invalid = 0; invalid < 4; ++invalid) {
            std::vector<PolynomialPiece> pieces{polynomialLine(0, {0, 0}, {1, 0})};
            if (disjoint) { pieces.push_back(polynomialLine(1, {0, 10}, {1, 0})); }
            CertifiedPolynomials curves{pieces};
            curves.missingPointBounds = invalid == 0;
            curves.unbounded = invalid == 1;
            curves.invalidSeed = invalid == 2;
            curves.outOfPlaneSeed = invalid == 3;
            const auto options = strictOptions();
            const auto result = findIntersections(curves, options);
            CHECK(result.status == LC_IntersectionStatus::InvalidInput);
            checkStrictWork(result, options);
        }
    }
    for (const double boundary : {0.4, 0.6}) {
        CertifiedPolynomials gap{{polynomialLine(0, {0, 0}, {1, 0}, 0.0, boundary),
                                  polynomialLine(0, {0, 0}, {1, 0}, 0.5, 1.0)}};
        const auto options = strictOptions();
        const auto result = findIntersections(gap, options);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput);
        CHECK(result.work.generatedItems == 0);
        checkStrictWork(result, options);
    }
    CertifiedPolynomials oversized{{polynomialLine(0, {0, 0}, {1, 0})}, std::numeric_limits<std::size_t>::max()};
    const auto options = strictOptions();
    const auto result = findIntersections(oversized, options);
    CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(result.work.generatedItems == 0);
    checkStrictWork(result, options);
}

TEST_CASE("Strict generated-item pair and depth allowances are checked without refunds or overflow",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    CertifiedPolynomials curves{{polynomialLine(0, {0, 0}, {1, 0}),
        polynomialLine(1, {0.25, -0.5}, {0, 1}), polynomialLine(2, {0.75, -0.5}, {0, 1})}};
    auto options = strictOptions();
    const auto baseline = findIntersections(curves, options);
    REQUIRE(baseline.status == LC_IntersectionStatus::Ok);
    REQUIRE(baseline.intersections.size() == 2);
    REQUIRE(baseline.work.certificateBoxPairs > 0);
    for (const bool generated : {false, true}) {
        options = strictOptions();
        if (generated) { options.maxGeneratedItems = baseline.work.generatedItems; }
        else { options.maxBoxPairs = baseline.work.totalBoxPairs; }
        const auto exact = findIntersections(curves, options);
        REQUIRE(exact.status == LC_IntersectionStatus::Ok);
        CHECK(exact.intersections.size() == 2);
        checkStrictWork(exact, options);
        if (generated) { --options.maxGeneratedItems; } else { --options.maxBoxPairs; }
        const auto shortBudget = findIntersections(curves, options);
        CHECK(shortBudget.status == LC_IntersectionStatus::LimitExceeded);
        checkStrictWork(shortBudget, options);
    }
    options = strictOptions();
    options.maxGeneratedItems = 0;
    const auto zeroGenerated = findIntersections(curves, options);
    CHECK(zeroGenerated.status == LC_IntersectionStatus::InvalidInput);
    checkStrictWork(zeroGenerated, options);
    options = strictOptions();
    options.maxBoxPairs = 0;
    const auto noPairs = findIntersections(curves, options);
    CHECK(noPairs.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(noPairs.work.totalBoxPairs == 0);
    checkStrictWork(noPairs, options);
    options = strictOptions();
    options.maxLeaves = 0;
    const auto noLeaves = findIntersections(curves, options);
    CHECK(noLeaves.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(noLeaves.work.generatedItems == 0); // mandatory leaf capacity is checked before preparation
    checkStrictWork(noLeaves, options);
    CertifiedPolynomials stationary{{{{0, 0, 1}, {0, 0, 1, 0}, {0, 0, 0, 0}}}};
    options = strictOptions();
    options.maxGeneratedItems = 1;
    const auto noChildren = findIntersections(stationary, options);
    CHECK(noChildren.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(noChildren.work.generatedItems == 1);
    checkStrictWork(noChildren, options);
    options = strictOptions();
    options.maxDepth = 0;
    const auto provedWithoutSubdivision = findIntersections(curves, options);
    CHECK(provedWithoutSubdivision.status == LC_IntersectionStatus::Ok);
    checkStrictWork(provedWithoutSubdivision, options);
    options.maxBoxPairs = options.maxGeneratedItems = options.maxLeaves = std::numeric_limits<std::size_t>::max();
    const auto enormousAllowances = findIntersections(curves, options);
    CHECK(enormousAllowances.status == LC_IntersectionStatus::Ok);
    checkStrictWork(enormousAllowances, options);
}

TEST_CASE("Strict hierarchy prunes separated two-axis and unanchored clouds within linear work",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    constexpr std::size_t count = 512;
    for (const bool separateY : {false, true}) {
        std::vector<PolynomialPiece> pieces;
        for (std::size_t i = 0; i < count; ++i) {
            const double offset = 4.0 * static_cast<double>(i);
            pieces.push_back(polynomialLine(i, separateY ? RS_Vector{0, offset} : RS_Vector{offset, 0}, {1, 0}));
        }
        auto options = strictOptions();
        options.maxBoxPairs = 4 * count;
        options.maxGeneratedItems = 2 * count; // one preparation root and one accepted leaf per source segment
        const auto result = findIntersections(CertifiedPolynomials{pieces}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.intersections.empty());
        CHECK(result.work.refinementBoxPairs == 0);
        checkStrictWork(result, options);
    }
    for (const std::size_t cloudCount : {128u, 256u, 512u, 1024u}) {
        CAPTURE(cloudCount);
        std::vector<PolynomialPiece> pieces{polynomialLine(0, {0, 1e6}, {1, 0})};
        for (std::size_t i = 1; i <= cloudCount; ++i) {
            pieces.push_back(polynomialLine(i, {0, 0}, {1, 0})); // all unanchored images overlap
        }
        auto options = strictOptions();
        options.maxBoxPairs = 8 * pieces.size();
        options.maxGeneratedItems = 2 * pieces.size(); // distinct mandatory roots and accepted leaves
        options.anchoredBranches = 1;
        const auto result = findIntersections(CertifiedPolynomials{pieces}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.intersections.empty());
        CHECK(result.work.refinementBoxPairs == 0);
        CHECK(result.work.totalBoxPairs < options.maxBoxPairs);
        checkStrictWork(result, options);
    }
    SECTION("bit-reversed y separation keeps the adaptive hierarchy within its linear pair envelope") {
        constexpr std::size_t n = 128;
        std::vector<PolynomialPiece> pieces;
        for (std::size_t i = 0; i < n; ++i) {
            std::size_t reversed = 0;
            for (unsigned bit = 0; bit < 7; ++bit) { reversed = 2 * reversed + ((i >> bit) & 1u); }
            pieces.push_back(polynomialLine(i, {std::ldexp(double(i), -20), 4.0 * double(reversed)}, {1, 0}));
        }
        auto options = strictOptions();
        options.maxGeneratedItems = 2 * n;
        options.maxBoxPairs = 4 * n;
        const auto result = findIntersections(CertifiedPolynomials{pieces}, options);
        CAPTURE(result.work.candidateBoxPairs, result.work.generatedItems, result.work.orderingComparisons);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.intersections.empty());
        // Every adaptive split separates y ranges, so only the n-1 internal sibling pairs are examined.
        CHECK(result.work.candidateBoxPairs == n - 1);
        CHECK(result.work.refinementBoxPairs == 0);
        // Seven levels scan 7*n-(n-1) additional centres: four reductions each, one axis and two index reductions/node.
        CHECK(result.work.orderingComparisons >= 4 * (7 * n - (n - 1)) + 3 * (n - 1));
        CHECK(result.work.orderingComparisons <= 4 * (7 * n - (n - 1)) + 3 * (n - 1) + 2 * n * 28);
        checkStrictWork(result, options);
    }
}

TEST_CASE("Strict cached full-path projection qualifies contiguous multi-segment branches",
          "[lc-offsetcurve][geometry][intersection-strict][curve-offset][topology]") {
    for (const std::size_t count : {255u, 256u, 257u}) {
        std::vector<PolynomialPiece> pieces;
        for (std::size_t i = 0; i < count; ++i) {
            pieces.push_back(polynomialLine(0, {0, 0}, {1, 0}, static_cast<double>(i), static_cast<double>(i + 1)));
        }
        auto options = strictOptions();
        options.maxBoxPairs = 2 * count;
        options.maxGeneratedItems = 2 * count; // distinct mandatory roots and accepted leaves
        const auto result = findIntersections(CertifiedPolynomials{pieces}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        CHECK(result.intersections.empty());
        CHECK(result.work.generatedLeaves == count);
        CHECK(result.work.generatedItems == 2 * count);
        CHECK(result.work.refinementBoxPairs == 0);
        CHECK(result.work.certificateBoxPairs == 0);
        checkStrictWork(result, options);
    }
}

TEST_CASE("Dense overlapping leaves exhaust the shared budget during hierarchy traversal",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const RS_Spline segment = line({0, 0}, {1, 1});
    // More than 130000 possible pairs, but only the permitted prefix may be examined or retained.
    const SplineCurves curves{std::vector<const RS_Spline*>(512, &segment)};
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    for (const std::size_t cap : {0u, 1u, 7u}) {
        CAPTURE(cap);
        options.maxBoxPairs = cap;
        const LC_IntersectionResult result = findIntersections(curves, options);
        REQUIRE(result.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(result.intersections.empty());
        checkWork(result, options);
        CHECK(result.work.candidateBoxPairs == cap);
        CHECK(result.work.refinementBoxPairs == 0);
        CHECK(result.work.totalBoxPairs == cap);
        CHECK(result.work.generatedLeaves == curves.segments().size());
    }
}

TEST_CASE("An exact shared intersection budget succeeds and one less discards partial roots",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const RS_Spline a = line({0, 0}, {2, 2});
    const RS_Spline b = line({0, 2}, {2, 0});
    const RS_Spline c = line({1, -1}, {1, 3});
    const SplineCurves curves{{&a, &b, &c}};
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    const LC_IntersectionResult baseline = findIntersections(curves, options);
    REQUIRE(baseline.status == LC_IntersectionStatus::Ok);
    REQUIRE(baseline.intersections.size() == 3);
    checkWork(baseline, options);
    CHECK(baseline.work.candidateBoxPairs >= 3);
    REQUIRE(baseline.work.refinementBoxPairs >= 3);
    CHECK(baseline.work.generatedLeaves == 3);

    for (const std::size_t cap : {baseline.work.totalBoxPairs, std::numeric_limits<std::size_t>::max()}) {
        CAPTURE(cap);
        options.maxBoxPairs = cap;
        const LC_IntersectionResult exact = findIntersections(curves, options);
        REQUIRE(exact.status == LC_IntersectionStatus::Ok);
        checkWork(exact, options);
        CHECK(exact.work.candidateBoxPairs == baseline.work.candidateBoxPairs);
        CHECK(exact.work.refinementBoxPairs == baseline.work.refinementBoxPairs);
        CHECK(exact.work.totalBoxPairs == baseline.work.totalBoxPairs);
        CHECK(exact.work.generatedLeaves == baseline.work.generatedLeaves);
        REQUIRE(exact.intersections.size() == baseline.intersections.size());
        for (std::size_t i = 0; i < exact.intersections.size(); ++i) {
            const LC_ParametricIntersection& x = exact.intersections[i];
            const LC_ParametricIntersection& expected = baseline.intersections[i];
            CHECK(x.branchA == expected.branchA);
            CHECK(x.parameterA == expected.parameterA);
            CHECK(x.branchB == expected.branchB);
            CHECK(x.parameterB == expected.parameterB);
            CHECK(x.point == expected.point);
            CHECK(x.kind == expected.kind);
        }
    }

    options.maxBoxPairs = baseline.work.totalBoxPairs - 1;
    const LC_IntersectionResult refused = findIntersections(curves, options);
    REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(refused.intersections.empty());
    checkWork(refused, options);
    CHECK(refused.work.candidateBoxPairs == baseline.work.candidateBoxPairs);
    CHECK(refused.work.refinementBoxPairs == baseline.work.refinementBoxPairs - 1);
    CHECK(refused.work.totalBoxPairs == options.maxBoxPairs);
    CHECK(refused.work.generatedLeaves == 3);
}

TEST_CASE("Overlapping X bounds separated on Y are pruned with a linear pair budget",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    constexpr std::size_t count = 256;
    std::vector<RS_Spline> splines;
    splines.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double y = 4.0 * static_cast<double>(i);
        splines.push_back(line({0.0, y}, {1.0, y}));
    }
    std::vector<const RS_Spline*> branches;
    for (const RS_Spline& spline : splines) {
        branches.push_back(&spline);
    }
    const SplineCurves curves{branches};
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.maxBoxPairs = count - 1;
    const LC_IntersectionResult result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    checkWork(result, options);
    CHECK(result.intersections.empty());
    CHECK(result.work.candidateBoxPairs == count - 1);
    CHECK(result.work.refinementBoxPairs == 0);
    CHECK(result.work.generatedLeaves == count);

    --options.maxBoxPairs;
    const LC_IntersectionResult refused = findIntersections(curves, options);
    REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
    checkWork(refused, options);
    CHECK(refused.work.totalBoxPairs == options.maxBoxPairs);
    CHECK(refused.work.refinementBoxPairs == 0);
    CHECK(refused.intersections.empty());
}

TEST_CASE("An anchored cloud does not enumerate the unanchored cloud's internal pairs",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    constexpr std::size_t count = 256;
    const RS_Spline anchor = line({-1, 0}, {1, 0});
    const RS_Spline crossing = line({0, -1}, {0, 1});
    std::vector<const RS_Spline*> branches(count, &crossing);
    branches.front() = &anchor;
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.anchoredBranches = 1;
    options.maxBoxPairs = 8 * count;
    const LC_IntersectionResult result = findIntersections(SplineCurves{branches}, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    checkWork(result, options);
    REQUIRE(result.intersections.size() == count - 1);
    CHECK(result.work.generatedLeaves == count);
    CHECK(result.work.totalBoxPairs < options.maxBoxPairs);
    for (std::size_t i = 0; i < result.intersections.size(); ++i) {
        const LC_ParametricIntersection& x = result.intersections[i];
        CHECK(x.branchA == 0);
        CHECK(x.branchB == i + 1);
        CHECK(x.kind == Kind::Transverse);
        CHECK(x.point.distanceTo(RS_Vector{0, 0}) < options.tolerance);
    }
}

TEST_CASE("Hierarchy intersections match a brute-force walk over eligible branch pairs",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const std::vector<RS_Spline> splines{
        line({-3, 0}, {3, 0}), line({0, -3}, {0, 3}), line({-2, -2}, {2, 2}),
        line({-2, 2}, {2, -2}), line({5, 5}, {6, 6}), line({-3, 1}, {3, 1})};
    std::vector<const RS_Spline*> branches;
    for (const RS_Spline& spline : splines) {
        branches.push_back(&spline);
    }
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    for (const std::size_t anchored : {std::size_t{2}, std::numeric_limits<std::size_t>::max()}) {
        CAPTURE(anchored);
        options.anchoredBranches = anchored;
        const LC_IntersectionResult result = findIntersections(SplineCurves{branches}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        checkWork(result, options);
        std::vector<LC_ParametricIntersection> expected;
        for (std::size_t a = 0; a < branches.size(); ++a) {
            for (std::size_t b = a + 1; b < branches.size(); ++b) {
                if (a >= anchored && b >= anchored) {
                    continue;
                }
                const LC_IntersectionResult pair = intersect({branches[a], branches[b]}, options.tolerance);
                REQUIRE(pair.status == LC_IntersectionStatus::Ok);
                for (LC_ParametricIntersection x : pair.intersections) {
                    REQUIRE(x.branchA == 0);
                    REQUIRE(x.branchB == 1);
                    x.branchA = a;
                    x.branchB = b;
                    expected.push_back(x);
                }
            }
        }
        const auto key = [](const LC_ParametricIntersection& x) {
            return std::make_tuple(x.branchA, x.parameterA, x.branchB, x.parameterB);
        };
        std::sort(expected.begin(), expected.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
        REQUIRE_FALSE(expected.empty());
        REQUIRE(result.intersections.size() == expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const LC_ParametricIntersection& x = result.intersections[i];
            CHECK(x.branchA == expected[i].branchA);
            CHECK(x.parameterA == Approx(expected[i].parameterA).margin(1e-12));
            CHECK(x.branchB == expected[i].branchB);
            CHECK(x.parameterB == Approx(expected[i].parameterB).margin(1e-12));
            CHECK(x.kind == expected[i].kind);
            CHECK(x.point.distanceTo(expected[i].point) < options.tolerance);
        }
    }
}

TEST_CASE("Aggregate bridge pruning requires a complete single-branch proof",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;

    SECTION("Many monotone segments with overlapping loose boxes use a linear pair budget") {
        for (const std::size_t count : {255u, 256u, 257u}) {
            CAPTURE(count);
            std::vector<RS_Vector> controls;
            std::vector<double> knots{0.0};
            for (std::size_t i = 0; i <= count; ++i) {
                controls.emplace_back(static_cast<double>(i), 0.0);
                knots.push_back(static_cast<double>(i));
            }
            knots.push_back(static_cast<double>(count));
            const RS_Spline chain = makeSpline(1, controls, knots);
            REQUIRE(chain.validate());
            const SplineCurves curves{{&chain}, true};
            REQUIRE(curves.segments().size() == count);
            options.maxBoxPairs = count - 1;
            const LC_IntersectionResult result = findIntersections(curves, options);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            checkWork(result, options);
            CHECK(result.intersections.empty());
            CHECK(result.work.candidateBoxPairs == count - 1);
            CHECK(result.work.refinementBoxPairs == 0);
            CHECK(result.work.generatedLeaves == count);

            --options.maxBoxPairs;
            const LC_IntersectionResult refused = findIntersections(curves, options);
            REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
            checkWork(refused, options);
            CHECK(refused.work.totalBoxPairs == options.maxBoxPairs);
            CHECK(refused.work.refinementBoxPairs == 0);
            CHECK(refused.intersections.empty());
        }
    }

    SECTION("Separate monotone branches still report their crossing") {
        const RS_Spline a = line({-1, 0}, {1, 0});
        const RS_Spline b = line({0, -1}, {0, 1});
        const LC_IntersectionResult result = findIntersections(SplineCurves{{&a, &b}, true}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        checkWork(result, options);
        REQUIRE(result.intersections.size() == 1);
        CHECK(result.intersections.front().kind == Kind::Transverse);
        CHECK(result.intersections.front().point.distanceTo(RS_Vector{0, 0}) < options.tolerance);
        CHECK(result.work.candidateBoxPairs == 1);
        CHECK(result.work.refinementBoxPairs == 1);
    }

    SECTION("A wide tangent range is monotone when one projected derivative stays positive") {
        for (const double scale : {1e-100, 1.0, 1e100}) {
            CAPTURE(scale);
            const RS_Spline curve = makeSpline(2, {{0, 0}, {scale, 10 * scale}, {2 * scale, 0}}, {0, 0, 0, 1, 1, 1});
            LC_IntersectionOptions scaledOptions = options;
            scaledOptions.tolerance = 1e-8 * scale;
            const LC_IntersectionResult result = findIntersections(SplineCurves{{&curve}}, scaledOptions);
            REQUIRE(result.status == LC_IntersectionStatus::Ok);
            checkWork(result, scaledOptions);
            CHECK(result.intersections.empty());
            CHECK(result.work.generatedLeaves == 1);
            CHECK(result.work.refinementBoxPairs == 0);
        }
    }

    SECTION("A nonmonotone intervening span prevents pruning a self-crossing") {
        const RS_Spline chain = makeSpline(1, {{0, 0}, {2, 2}, {0, 2}, {2, 0}}, {0, 0, 1, 2, 3, 3});
        const RS_Spline first = line({0, 0}, {2, 2});
        const RS_Spline last = line({0, 2}, {2, 0});
        const LC_IntersectionResult pair = intersect({&first, &last}, options.tolerance);
        REQUIRE(pair.status == LC_IntersectionStatus::Ok);
        REQUIRE(pair.intersections.size() == 1);
        const LC_IntersectionResult result = findIntersections(SplineCurves{{&chain}, true}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        checkWork(result, options);
        REQUIRE(result.intersections.size() == 1);
        const LC_ParametricIntersection& x = result.intersections.front();
        CHECK(x.branchA == 0);
        CHECK(x.branchB == 0);
        CHECK(x.parameterA == Approx(pair.intersections.front().parameterA).margin(1e-12));
        CHECK(x.parameterB == Approx(2.0 + pair.intersections.front().parameterB).margin(1e-12));
        CHECK(x.kind == Kind::Transverse);
        CHECK(x.point.distanceTo(pair.intersections.front().point) < options.tolerance);
    }
}

TEST_CASE("Intersection broad-phase rejections consume work but absent pairs do not",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const RS_Spline a = line({0, 0}, {1, 0});
    const RS_Spline xSeparated = line({2, 0}, {3, 0});
    const RS_Spline ySeparated = line({0, 2}, {1, 2});
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;

    for (const RS_Spline* other : {&xSeparated, &ySeparated}) {
        const SplineCurves curves{{&a, other}};
        options.maxBoxPairs = 0;
        const LC_IntersectionResult refused = findIntersections(curves, options);
        REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
        checkWork(refused, options);
        CHECK(refused.work.totalBoxPairs == 0);
        CHECK(refused.work.generatedLeaves == 2);
        CHECK(refused.intersections.empty());

        options.maxBoxPairs = 1;
        const LC_IntersectionResult excluded = findIntersections(curves, options);
        REQUIRE(excluded.status == LC_IntersectionStatus::Ok);
        checkWork(excluded, options);
        CHECK(excluded.work.candidateBoxPairs == 1);
        CHECK(excluded.work.refinementBoxPairs == 0);
        CHECK(excluded.work.totalBoxPairs == 1);
        CHECK(excluded.work.generatedLeaves == 2);
        CHECK(excluded.intersections.empty());
    }

    options.maxBoxPairs = 0;
    const LC_IntersectionResult single = findIntersections(SplineCurves{{&a}}, options);
    REQUIRE(single.status == LC_IntersectionStatus::Ok);
    checkWork(single, options);
    CHECK(single.work.totalBoxPairs == 0);
    CHECK(single.work.generatedLeaves == 1);
    CHECK(single.intersections.empty());

    options.anchoredBranches = 0;
    const LC_IntersectionResult unanchored = findIntersections(SplineCurves{{&a, &a}}, options);
    REQUIRE(unanchored.status == LC_IntersectionStatus::Ok);
    checkWork(unanchored, options);
    CHECK(unanchored.work.totalBoxPairs == 0);
    CHECK(unanchored.work.generatedLeaves == 2);
    CHECK(unanchored.intersections.empty());
}

TEST_CASE("provider analytic scans are covered by query debit",
          "[lc-offsetcurve][geometry][cache-budget-accounting][strict-budget]") {
    using Shape = StrictBudgetCurves::Shape;
    auto options = strictOptions();
    options.analyticOccurrenceIdentity = true;
    options.maxDepth = 0;
    // Three roots + three leaves; three candidate records; three solve cells/certificates/events;
    // three order-scratch records; three identity records = 24 items. BVH visits four distinct pairs.
    // Three solves + three order attempts + three identity callbacks give certificate=9, total=16.
    // BVH nodes of sizes 3/2 use (8+1+3+2)/(4+1+1+2) scan/axis/heap/index predicates = 22.
    // Candidate/event canonicalization and pair/event heapsorts add 3 each: 34 total.
    options.maxGeneratedItems = 24; options.maxBoxPairs = 16; options.maxOrderingComparisons = 34;
    SECTION("wide analytic isolations share true parameter occurrences without duplicate helper debits") {
        auto probe = std::make_shared<StrictBudgetProbe>();
        const auto result = findIntersections(StrictBudgetCurves{Shape::Triple, probe}, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 3);
        CHECK(result.work.generatedItems == 24);
        CHECK(result.work.candidateBoxPairs == 4);
        CHECK(result.work.refinementBoxPairs == 3);
        CHECK(result.work.certificateBoxPairs == 9);
        CHECK(result.work.totalBoxPairs == 16);
        CHECK(result.work.orderingComparisons == 34);
        CHECK(probe->identities == 3);
        CHECK(probe->certificates == 3 + 2 * 3);
        for (const auto& event : result.intersections) {
            CHECK(event.isolation.parameterA.contains(0.5));
            CHECK(event.isolation.parameterB.contains(0.5));
            CHECK(event.isolation.parameterA.width() > 0);
            CHECK(event.isolation.parameterB.width() > 0);
            CHECK(event.point.x >= 0.5); CHECK(event.point.x <= 0.75); // qualified seed, not an exact root coordinate
            CHECK(event.point.y == Approx(0));
        }
        CHECK(result.intersections[0].branchA == 0); CHECK(result.intersections[0].branchB == 1);
        CHECK(result.intersections[1].branchA == 0); CHECK(result.intersections[1].branchB == 2);
        CHECK(result.intersections[2].branchA == 1); CHECK(result.intersections[2].branchB == 2);
        checkStrictWork(result, options);
    }
    SECTION("direct and identity pair/item preflight refuses before callback execution") {
        for (const bool identity : {false, true}) {
            for (const bool itemShort : {false, true}) {
                CAPTURE(identity, itemShort);
                auto limited = options;
                // Before first direct certificate: 6 preparation + 3 candidates + 1 solve cell;
                // before first identity: 18 solved records + 3 scratch, and its order-attempt pair.
                if (itemShort) { limited.maxGeneratedItems = identity ? 21 : 10; }
                else { limited.maxBoxPairs = identity ? 11 : 5; }
                auto probe = std::make_shared<StrictBudgetProbe>();
                const auto result = findIntersections(StrictBudgetCurves{Shape::Triple, probe}, limited);
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
                CHECK(probe->identities == 0);
                CHECK(probe->certificates == (identity ? 3 : 0));
                CHECK(result.work.generatedItems == (identity ? 21 : 10));
                CHECK(result.work.totalBoxPairs == (identity ? 11 : 5));
                CHECK(result.work.certificateBoxPairs == (identity ? 4 : 0));
                checkStrictWork(result, limited);
            }
        }
    }
    SECTION("unavailable certificates are admitted once including provider-internal helpers") {
        for (const bool identity : {false, true}) {
            auto probe = std::make_shared<StrictBudgetProbe>();
            probe->unavailable = !identity; probe->identityUnavailable = identity;
            const auto result = findIntersections(StrictBudgetCurves{Shape::Triple, probe}, options);
            CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
            CHECK(probe->identities == (identity ? 1 : 0));
            CHECK(probe->certificates == (identity ? 5 : 1));
            CHECK(result.work.generatedItems == (identity ? 22 : 11));
            CHECK(result.work.totalBoxPairs == (identity ? 12 : 6));
            CHECK(result.work.certificateBoxPairs == (identity ? 5 : 1));
            checkStrictWork(result, options);
        }
    }
    SECTION("throwing direct certificates report their pre-callback debit on factory exit") {
        for (const bool identity : {false, true}) {
            auto probe = std::make_shared<StrictBudgetProbe>();
            probe->exception = std::make_exception_ptr(std::runtime_error("analytic callback failure"));
            probe->throwAt = identity ? StrictBudgetProbe::ThrowAt::Identity : StrictBudgetProbe::ThrowAt::Certificate;
            LC_IntersectionWorkStats exit;
            auto retainedOptions = options; retainedOptions.maxGeneratedItems = 29; // 24 ordinary + session/issuer + 3 roots
            try {
                findCertifiedIntersections(std::make_unique<StrictBudgetCurves>(Shape::Triple, probe), retainedOptions, &exit);
                FAIL("certificate did not throw");
            } catch (...) { CHECK(std::current_exception() == probe->exception); }
            CHECK(probe->certificates == (identity ? 3 : 1)); CHECK(probe->identities == (identity ? 1 : 0));
            CHECK(exit.generatedItems == (identity ? 27 : 13));
            CHECK(exit.candidateBoxPairs == 4); CHECK(exit.refinementBoxPairs == (identity ? 3 : 1));
            CHECK(exit.certificateBoxPairs == (identity ? 5 : 1)); CHECK(exit.totalBoxPairs == (identity ? 12 : 6));
            CHECK(exit.generatedLeaves == 3);
        }
    }
}

TEST_CASE("strict-core seed and split admissions precede queue mutation",
          "[lc-offsetcurve][geometry][cache-budget-accounting][strict-budget]") {
    using Shape = StrictBudgetCurves::Shape;
    SECTION("preparation children are indivisible and unentered children do not raise depth") {
        for (const std::size_t cap : {3u, 4u, 6u}) {
            CAPTURE(cap);
            auto options = strictOptions(); options.maxGeneratedItems = cap; options.maxLeafDepth = 1;
            auto probe = std::make_shared<StrictBudgetProbe>();
            const auto result = findIntersections(StrictBudgetCurves{Shape::LeafSplit, probe, 1}, options);
            // Root + unavailable leaf certificate = 2; split adds 2; accepted leaves add 1 each.
            CHECK(result.status == (cap == 6 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
            CHECK(result.work.generatedItems == (cap == 3 ? 2 : cap));
            CHECK(result.work.generatedLeaves == (cap == 6 ? 2 : 0));
            CHECK(result.work.deepestPreparation == (cap == 3 ? 0 : 1));
            CHECK(probe->bounds == (cap == 3 ? 4 : cap == 4 ? 5 : 6));
            CHECK(probe->leaves == 1); CHECK(result.work.certificateBoxPairs == 1);
            checkStrictWork(result, options);
        }
    }
    SECTION("remaining mandatory seeds cannot be spent on an earlier segment split") {
        auto options = strictOptions(); options.maxGeneratedItems = 4;
        auto probe = std::make_shared<StrictBudgetProbe>();
        const auto result = findIntersections(StrictBudgetCurves{Shape::LeafSplit, probe, 2}, options);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
        CHECK(result.work.generatedItems == 2); // root + callback, with one untouched mandatory seed reserved
        CHECK(result.work.deepestPreparation == 0); CHECK(probe->bounds == 4);
        CHECK(result.work.validationSegmentVisits == 2); CHECK(probe->evaluations == 3);
    }
    SECTION("pair cells charge roots and atomic children before queue insertion") {
        for (const std::size_t cap : {8u, 9u}) {
            CAPTURE(cap);
            auto options = strictOptions(); options.maxGeneratedItems = cap; options.maxDepth = 1;
            auto probe = std::make_shared<StrictBudgetProbe>();
            const auto result = findIntersections(StrictBudgetCurves{Shape::PairSplit, probe}, options);
            CHECK(result.status == LC_IntersectionStatus::LimitExceeded);
            // Four preparation records + candidate + solve root + unavailable certificate = 7.
            CHECK(result.work.generatedItems == (cap == 8 ? 7 : 9));
            CHECK(result.work.deepestPairRefinement == (cap == 8 ? 0 : 1));
            CHECK(result.work.refinementBoxPairs == (cap == 8 ? 1 : 2));
            CHECK(result.work.certificateBoxPairs == 1); CHECK(probe->certificates == 1);
            CHECK(result.work.totalBoxPairs == (cap == 8 ? 3 : 4));
            checkStrictWork(result, options);
        }
    }
}

TEST_CASE("strict queue capacity follows admitted work instead of configured depth ceilings",
          "[lc-offsetcurve][geometry][cache-budget-accounting][strict-budget]") {
    auto options = strictOptions();
    options.maxLeafDepth = std::numeric_limits<unsigned>::max();
    options.maxDepth = std::numeric_limits<unsigned>::max();
    options.maxGeneratedItems = std::numeric_limits<std::size_t>::max();
    options.maxBoxPairs = std::numeric_limits<std::size_t>::max();
    options.maxOrderingComparisons = std::numeric_limits<std::size_t>::max();

    const auto result = findIntersections(AnalyticLines{{1, 0}, {0, 1}}, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    CHECK(result.intersections.front().point.x == Approx(0.0).margin(1e-12));
    CHECK(result.intersections.front().point.y == Approx(0.0).margin(1e-12));
    CHECK(result.work.deepestPreparation == 0);
    CHECK(result.work.deepestPairRefinement == 0);
    CHECK(result.work.generatedItems < 64);
    CHECK(result.work.totalBoxPairs < 64);
    checkStrictWork(result, options);
}

TEST_CASE("strict-core validation, pair work, ordering comparisons and output scratch are bounded",
          "[lc-offsetcurve][geometry][cache-budget-accounting][strict-budget]") {
    using Shape = StrictBudgetCurves::Shape;
    SECTION("two straight pieces have separate root and accepted-leaf records") {
        for (const bool retained : {false, true}) {
            for (const bool shortCap : {false, true}) {
                CAPTURE(retained, shortCap);
                auto options = strictOptions(); options.maxGeneratedItems = (retained ? 6 : 4) - shortCap;
                options.maxBoxPairs = 1; options.maxOrderingComparisons = 10;
                auto probe = std::make_shared<StrictBudgetProbe>();
                LC_IntersectionWorkStats work;
                LC_IntersectionStatus status;
                if (retained) {
                    const auto result = findCertifiedIntersections(
                        std::make_unique<StrictBudgetCurves>(Shape::Straight, probe), options, &work);
                    status = result.status; checkSameStrictWork(result.work, work);
                    CHECK(bool(result.session) == !shortCap);
                    if (result.session) { CHECK(result.session->rootCount() == 0); }
                } else {
                    const auto result = findIntersections(StrictBudgetCurves{Shape::Straight, probe}, options);
                    status = result.status; work = result.work; CHECK(result.intersections.empty());
                }
                CHECK(status == (shortCap ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                CHECK(work.generatedItems == options.maxGeneratedItems);
                CHECK(work.generatedLeaves == (shortCap ? 1 : 2));
                CHECK(work.validationSegmentVisits == 2); CHECK(work.validationNextCalls == 1);
                CHECK(probe->segments == 1); CHECK(probe->branches == 1); CHECK(probe->next == 1);
                CHECK(probe->evaluations == 6); CHECK(probe->bounds == 8);
                CHECK(probe->leaves == 0); CHECK(probe->certificates == 0);
                CHECK(work.totalBoxPairs == (shortCap ? 0 : 1));
                CHECK(work.orderingComparisons == (shortCap ? 0 : 10));
            }
        }
    }
    SECTION("root-cap refusal precedes scans and retained zero/one precedes all accessors") {
        for (const std::size_t cap : {0u, 1u, 3u}) {
            auto options = strictOptions(); options.maxGeneratedItems = cap;
            auto probe = std::make_shared<StrictBudgetProbe>();
            LC_IntersectionWorkStats work; work.generatedItems = 999;
            const auto result = findCertifiedIntersections(
                std::make_unique<StrictBudgetCurves>(Shape::Straight, probe), options, &work);
            CHECK(result.status == (cap == 0 ? LC_IntersectionStatus::InvalidInput : LC_IntersectionStatus::LimitExceeded));
            CHECK_FALSE(result.session); checkSameStrictWork(work, result.work);
            CHECK(work.generatedItems == (cap < 2 ? 0 : 2));
            CHECK(work.validationSegmentVisits == 0); CHECK(work.validationNextCalls == 0);
            CHECK(probe->segments == (cap < 2 ? 0 : 1)); CHECK(probe->branches == (cap < 2 ? 0 : 1));
            CHECK(probe->next == 0); CHECK(probe->evaluations == 0); CHECK(probe->bounds == 0);
        }
        auto options = strictOptions(); options.maxGeneratedItems = 1;
        auto probe = std::make_shared<StrictBudgetProbe>();
        const auto result = findIntersections(StrictBudgetCurves{Shape::Straight, probe}, options);
        CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK(result.work.generatedItems == 0);
        CHECK(result.work.validationSegmentVisits == 0); CHECK(probe->next == 0); CHECK(probe->bounds == 0);
    }
    SECTION("malformed and oversized metadata are distinct from exhausted geometry work") {
        for (const bool retained : {false, true}) {
            for (const bool oversized : {false, true}) {
                auto probe = std::make_shared<StrictBudgetProbe>();
                probe->malformed = !oversized; probe->oversizedBranches = oversized;
                auto options = strictOptions();
                LC_IntersectionWorkStats work; LC_IntersectionStatus status;
                if (retained) {
                    const auto result = findCertifiedIntersections(
                        std::make_unique<StrictBudgetCurves>(Shape::Straight, probe), options, &work);
                    status = result.status; CHECK_FALSE(result.session); checkSameStrictWork(result.work, work);
                } else {
                    const auto result = findIntersections(StrictBudgetCurves{Shape::Straight, probe}, options);
                    status = result.status; work = result.work;
                }
                CHECK(status == (oversized ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::InvalidInput));
                CHECK(work.generatedItems == (retained ? 2 : 0));
                CHECK(work.validationSegmentVisits == (oversized ? 0 : 2));
                CHECK(work.validationNextCalls == (oversized ? 0 : 1));
                CHECK(probe->bounds == 0); CHECK(probe->evaluations == 0);
            }
        }
    }
    SECTION("pair and ordering zero exact and one-short caps are independent") {
        for (const std::size_t ordering : {0u, 9u, 10u}) {
            for (const std::size_t pairs : {0u, 1u}) {
                auto options = strictOptions(); options.maxOrderingComparisons = ordering; options.maxBoxPairs = pairs;
                auto probe = std::make_shared<StrictBudgetProbe>();
                const auto result = findIntersections(StrictBudgetCurves{Shape::Straight, probe}, options);
                CHECK(result.status == (ordering == 10 && pairs == 1 ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
                // Four axis reductions + axis choice + heap predicate + two index reductions precede the pair;
                // two parameter-range reductions follow its admission.
                CHECK(result.work.orderingComparisons == (pairs == 0 ? std::min(ordering, std::size_t{8}) : ordering));
                CHECK(result.work.totalBoxPairs == (ordering == 0 ? 0 : pairs));
                CHECK(result.work.generatedItems == 4); CHECK(probe->evaluations == 6); CHECK(probe->bounds == 8);
                checkStrictWork(result, options);
            }
        }
        auto options = strictOptions(); options.maxOrderingComparisons = 0;
        auto probe = std::make_shared<StrictBudgetProbe>();
        const auto singleton = findIntersections(StrictBudgetCurves{Shape::Straight, probe, 1}, options);
        CHECK(singleton.status == LC_IntersectionStatus::Ok); CHECK(singleton.work.orderingComparisons == 0);
        options.strict = false; options.maxGeneratedItems = 0;
        const auto ordinary = findIntersections(StrictBudgetCurves{Shape::Straight, probe}, options);
        CHECK(ordinary.status == LC_IntersectionStatus::Ok);
        CHECK(ordinary.work.orderingComparisons == 0); CHECK(ordinary.work.validationSegmentVisits == 0);
        CHECK(ordinary.work.validationNextCalls == 0);
    }
    SECTION("order scratch is reserved and admitted as a complete event-sized batch") {
        for (const bool retained : {false, true}) {
            auto probe = std::make_shared<StrictBudgetProbe>();
            auto options = strictOptions(); options.analyticOccurrenceIdentity = true;
            // Before order: 6 roots/leaves + 3 candidates + 9 solve/certificate/event records.
            // Retention additionally owns 2 metadata and 3 root records. Three scratch tokens are required together.
            options.maxGeneratedItems = retained ? 25 : 20;
            LC_IntersectionWorkStats work;
            if (retained) {
                const auto result = findCertifiedIntersections(
                    std::make_unique<StrictBudgetCurves>(Shape::Triple, probe), options, &work);
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.session);
                checkSameStrictWork(result.work, work);
            } else {
                const auto result = findIntersections(StrictBudgetCurves{Shape::Triple, probe}, options);
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK(result.intersections.empty());
                work = result.work;
            }
            CHECK(work.generatedItems == (retained ? 23 : 18));
            CHECK(work.totalBoxPairs == 10); CHECK(work.certificateBoxPairs == 3);
            CHECK(probe->certificates == 3); CHECK(probe->identities == 0);
        }
    }
    SECTION("final output heapsort refuses one-short without publishing a partial result or owner") {
        for (const bool retained : {false, true}) {
            for (const bool oneShort : {false, true}) {
                auto options = strictOptions(); options.analyticOccurrenceIdentity = true;
                options.maxGeneratedItems = retained ? 29 : 24; options.maxBoxPairs = 16;
                options.maxOrderingComparisons = oneShort ? 33 : 34;
                auto probe = std::make_shared<StrictBudgetProbe>();
                LC_IntersectionWorkStats work;
                if (retained) {
                    const auto result = findCertifiedIntersections(
                        std::make_unique<StrictBudgetCurves>(Shape::Triple, probe), options, &work);
                    CHECK(result.status == (oneShort ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                    CHECK(bool(result.session) == !oneShort); checkSameStrictWork(work, result.work);
                    if (result.session) {
                        REQUIRE(result.session->rootCount() == 3);
                        for (std::size_t i = 0; i < 3; ++i) {
                            const auto event = result.session->snapshot(result.session->rootHandle(i))->event;
                            CHECK(event.branchA == (i == 2 ? 1 : 0)); CHECK(event.branchB == (i == 0 ? 1 : 2));
                        }
                    }
                } else {
                    const auto result = findIntersections(StrictBudgetCurves{Shape::Triple, probe}, options);
                    CHECK(result.status == (oneShort ? LC_IntersectionStatus::LimitExceeded : LC_IntersectionStatus::Ok));
                    CHECK(result.intersections.size() == (oneShort ? 0 : 3)); work = result.work;
                }
                CHECK(work.generatedItems == options.maxGeneratedItems);
                CHECK(work.orderingComparisons == options.maxOrderingComparisons);
                CHECK(work.totalBoxPairs == 16); CHECK(probe->identities == 3); CHECK(probe->certificates == 9);
            }
        }
    }
    SECTION("oversized segment inventories refuse before validation in either entry point") {
        for (const bool retained : {false, true}) {
            auto options = strictOptions(); options.maxGeneratedItems = retained ? 4 : 2;
            auto probe = std::make_shared<StrictBudgetProbe>();
            LC_IntersectionWorkStats work;
            if (retained) {
                const auto result = findCertifiedIntersections(
                    std::make_unique<StrictBudgetCurves>(Shape::Straight, probe, 3), options, &work);
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded); CHECK_FALSE(result.session);
            } else {
                const auto result = findIntersections(StrictBudgetCurves{Shape::Straight, probe, 3}, options);
                CHECK(result.status == LC_IntersectionStatus::LimitExceeded); work = result.work;
            }
            CHECK(work.generatedItems == (retained ? 2 : 0)); CHECK(work.validationSegmentVisits == 0);
            CHECK(work.validationNextCalls == 0); CHECK(probe->bounds == 0); CHECK(probe->evaluations == 0);
        }
    }
    SECTION("appended fields preserve legacy aggregates and unconstrained caps do not size scratch") {
        static_assert(std::is_aggregate_v<LC_IntersectionOptions>);
        static_assert(std::is_aggregate_v<LC_IntersectionWorkStats>);
        const LC_IntersectionOptions legacy{1e-9, 3, 4, 5, 6, 7, true, 8, true};
        CHECK(legacy.maxDepth == 3); CHECK(legacy.maxLeafDepth == 4); CHECK(legacy.maxLeaves == 5);
        CHECK(legacy.maxBoxPairs == 6); CHECK(legacy.anchoredBranches == 7);
        CHECK(legacy.strict); CHECK(legacy.maxGeneratedItems == 8); CHECK(legacy.analyticOccurrenceIdentity);
        CHECK(legacy.maxOrderingComparisons == (std::size_t{1} << 20));
        const LC_IntersectionWorkStats old{1, 2, 3, 6, 7, 8, 9, 10, 11, 12};
        CHECK(old.deepestRootRefinement == 12); CHECK(old.orderingComparisons == 0);
        CHECK(old.validationSegmentVisits == 0); CHECK(old.validationNextCalls == 0);
        const LC_CertifiedContractionAllowance oldAllowance{3, 4, 5};
        CHECK(oldAllowance.remainingPairs == 3); CHECK(oldAllowance.remainingItems == 4);
        CHECK(oldAllowance.absoluteRootDepth == 5);
        CHECK(oldAllowance.remainingOrderingComparisons == std::numeric_limits<std::size_t>::max());
        auto options = strictOptions();
        options.maxGeneratedItems = options.maxLeaves = options.maxBoxPairs =
            options.maxOrderingComparisons = std::numeric_limits<std::size_t>::max();
        auto probe = std::make_shared<StrictBudgetProbe>();
        const auto result = findCertifiedIntersections(
            std::make_unique<StrictBudgetCurves>(Shape::Straight, probe), options);
        CHECK(result.status == LC_IntersectionStatus::Ok); CHECK(result.work.generatedItems == 6);
        CHECK(result.work.orderingComparisons == 10); CHECK(result.work.totalBoxPairs == 1);
    }
    SECTION("retained ordering honors both current shared allowance and original cumulative ceiling") {
        const auto measured = findCertifiedIntersections(endpointRefineCurves(), strictOptions());
        REQUIRE(measured.status == LC_IntersectionStatus::Ok);
        for (const bool cumulativeCeiling : {false, true}) {
            for (const std::size_t extra : {0u, 1u}) {
                CAPTURE(cumulativeCeiling, extra);
                auto options = strictOptions();
                options.maxOrderingComparisons = measured.work.orderingComparisons + (cumulativeCeiling ? extra : 3);
                auto query = findCertifiedIntersections(endpointRefineCurves(), options);
                REQUIRE(query.status == LC_IntersectionStatus::Ok);
                const auto handle = query.session->rootHandle(0);
                const auto original = *query.session->snapshot(handle);
                auto allowance = refineAllowance();
                allowance.remainingOrderingComparisons = cumulativeCeiling ? 100 : extra;
                const auto step = query.session->contract(handle, allowance);
                CHECK(step.status == (extra ? LC_IntersectionStatus::Ok : LC_IntersectionStatus::LimitExceeded));
                CHECK(bool(step.snapshot) == bool(extra));
                CHECK(step.work.orderingComparisons == extra);
                // The contraction and staged event precede canonicalization; refusal cannot refund either.
                CHECK(step.work.totalBoxPairs == 1); CHECK(step.work.generatedItems == 1);
                CHECK(step.work.deepestRootRefinement == 1);
                CHECK(query.session->cumulativeWork().orderingComparisons == measured.work.orderingComparisons + extra);
                if (extra) {
                    CHECK(step.snapshot->event.isolation.parameterA.width() < original.event.isolation.parameterA.width());
                    allowance.remainingOrderingComparisons = cumulativeCeiling ? 100 : 0;
                    const auto next = query.session->contract(handle, allowance);
                    CHECK(next.status == LC_IntersectionStatus::LimitExceeded);
                    CHECK(next.work.orderingComparisons == 0); CHECK_FALSE(next.snapshot);
                } else {
                    checkSameDomain(query.session->snapshot(handle)->event.isolation, original.event.isolation);
                }
                const auto stopped = query.session->cumulativeWork();
                const auto retry = query.session->contract(handle, refineAllowance());
                CHECK(retry.status == LC_IntersectionStatus::LimitExceeded);
                checkSameStrictWork(retry.work, {});
                checkSameStrictWork(query.session->cumulativeWork(), stopped);
            }
        }
    }
    SECTION("factory exit snapshots preserve original setup and provider exceptions") {
        using At = StrictBudgetProbe::ThrowAt;
        for (const auto at : {At::Segments, At::Branches, At::Next, At::Bound, At::Evaluate, At::Leaf}) {
            auto probe = std::make_shared<StrictBudgetProbe>();
            probe->throwAt = at; probe->exception = std::make_exception_ptr(std::runtime_error("provider failure"));
            LC_IntersectionWorkStats exit;
            try {
                findCertifiedIntersections(std::make_unique<StrictBudgetCurves>(
                    at == At::Leaf ? Shape::LeafSplit : Shape::Straight, probe), strictOptions(), &exit);
                FAIL("provider did not throw");
            } catch (...) { CHECK(std::current_exception() == probe->exception); }
            CHECK(exit.generatedItems == (at == At::Leaf ? 4 : at == At::Bound || at == At::Evaluate ? 3 : 2));
            CHECK(exit.certificateBoxPairs == (at == At::Leaf ? 1 : 0));
            CHECK(exit.totalBoxPairs == exit.certificateBoxPairs); CHECK(exit.generatedLeaves == 0);
        }
        LC_IntersectionWorkStats exit; exit.generatedItems = 999;
        const auto invalid = findCertifiedIntersections(nullptr, strictOptions(), &exit);
        CHECK(invalid.status == LC_IntersectionStatus::InvalidInput); checkSameStrictWork(exit, {});
    }
}

TEST_CASE("retained certificate callback throw preserves admitted work",
          "[lc-offsetcurve][geometry][intersection-refine]") {
    auto probe = std::make_shared<RefineProbe>();
    auto provider = singularRefineCurves(false, probe); // A(t)=(t,0), B(u)=(u,(u-.5)^2)
    for (const std::size_t segment : {0u, 1u}) {
        RS_Vector p, d;
        REQUIRE(provider->evaluate(segment, 0.5, p, d));
        CHECK(p.x == 0.5); CHECK(p.y == 0); CHECK(d.x == 1); CHECK(d.y == 0);
    }
    LC_IntersectionWorkStats exit;
    auto query = findCertifiedIntersections(std::move(provider), strictOptions(), &exit);
    REQUIRE(query.status == LC_IntersectionStatus::Ok); REQUIRE(query.session);
    REQUIRE(query.session->rootCount() == 1); checkSameStrictWork(exit, query.work);
    CHECK(query.session->hasValidProofs());
    const auto handle = query.session->rootHandle(0);
    REQUIRE(query.session->snapshot(handle));
    const auto before = query.session->cumulativeWork();
    const auto callbacks = probe->certificates;
    probe->certificateException = std::make_exception_ptr(std::runtime_error("retained analytic failure"));
    LC_IntersectionWorkStats callExit;
    try {
        query.session->contract(handle, refineAllowance(), &callExit);
        FAIL("retained callback did not throw");
    } catch (...) { CHECK(std::current_exception() == probe->certificateException); }
    const auto after = query.session->cumulativeWork();
    CHECK(probe->certificates == callbacks + 1);
    CHECK(after.certificateBoxPairs == before.certificateBoxPairs + 2);
    CHECK(after.totalBoxPairs == before.totalBoxPairs + 2);
    CHECK(after.generatedItems == before.generatedItems + 1);
    CHECK(after.deepestRootRefinement == before.deepestRootRefinement + 1);
    CHECK(callExit.totalBoxPairs == 2); CHECK(callExit.certificateBoxPairs == 2);
    CHECK(callExit.generatedItems == 1);
    CHECK(callExit.deepestRootRefinement == after.deepestRootRefinement);
    CHECK(query.session->rootCount() == 0); CHECK_FALSE(query.session->snapshot(handle));
    CHECK_FALSE(query.session->hasValidProofs());
    const auto bounds = probe->bounds, evaluations = probe->evaluations;
    const auto retry = query.session->contract(handle, refineAllowance());
    CHECK(retry.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(retry.snapshot);
    checkSameStrictWork(retry.work, {}); checkSameStrictWork(query.session->cumulativeWork(), after);
    CHECK(probe->bounds == bounds); CHECK(probe->evaluations == evaluations); CHECK(probe->certificates == callbacks + 1);
}

TEST_CASE("Strict proof-domain padding is bounded and opt in", "[lc-offsetcurve][geometry][strict-proof-domain]") {
    LC_IntersectionOptions options; options.strict = true; options.tolerance = 1e-6;
    CHECK(options.strictProofDomainPadding == 0.001);
    const AnalyticLines lines{{1, 0}, {0, 1}};
    for (const double padding : {0.0, 0.001, 1.0 / 16.0, 0.25}) {
        CAPTURE(padding); options.strictProofDomainPadding = padding;
        const auto result = findIntersections(lines, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok); REQUIRE(result.intersections.size() == 1);
        const auto& root = result.intersections[0];
        CHECK(root.proof == LC_IntersectionProof::IntervalUniqueTransverse);
        CHECK(root.isolation.parameterA.contains(.5)); CHECK(root.isolation.parameterB.contains(.5));
        LC_IntersectionWorkStats entered;
        const auto owned = findCertifiedIntersections(std::make_unique<AnalyticLines>(RS_Vector{1, 0}, RS_Vector{0, 1}), options, &entered);
        REQUIRE(owned.status == LC_IntersectionStatus::Ok); REQUIRE(owned.session); CHECK(owned.session->rootCount() == 1);
        checkSameStrictWork(entered, owned.work);
    }
    for (const double padding : {-0.001, std::nextafter(.25, 1.0),
                                 std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        CAPTURE(padding); options.strictProofDomainPadding = padding;
        const auto result = findIntersections(lines, options);
        CHECK(result.status == LC_IntersectionStatus::InvalidInput); CHECK(result.intersections.empty());
        checkSameStrictWork(result.work, {});
        LC_IntersectionWorkStats entered;
        const auto owned = findCertifiedIntersections(std::make_unique<AnalyticLines>(RS_Vector{1, 0}, RS_Vector{0, 1}), options, &entered);
        CHECK(owned.status == LC_IntersectionStatus::InvalidInput); CHECK_FALSE(owned.session);
        checkSameStrictWork(entered, {}); checkSameStrictWork(owned.work, {});
    }
    options.strict = false;
    const auto ordinary = findIntersections(lines, options);
    CHECK(ordinary.status == LC_IntersectionStatus::Ok); CHECK(ordinary.intersections.size() == 1);
}
