/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Parametric curve intersections: broad phase, contacts and offset topology.

#include "lc_parametriccurveintersection_fixture.h"

TEST_CASE("Intersection work is reported for invalid input and leaf or topology refusals",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const RS_Spline a = line({0, 0}, {4, 0});
    const RS_Spline overlapping = line({2, 0}, {6, 0});
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;

    SECTION("Invalid tolerance and empty input consume no work") {
        for (const double tolerance : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                                       std::numeric_limits<double>::quiet_NaN()}) {
            options.tolerance = tolerance;
            const LC_IntersectionResult invalid = findIntersections(SplineCurves{{&a}}, options);
            REQUIRE(invalid.status == LC_IntersectionStatus::InvalidInput);
            checkWork(invalid, options);
            CHECK(invalid.work.totalBoxPairs == 0);
            CHECK(invalid.work.generatedLeaves == 0);
            CHECK(invalid.intersections.empty());
        }
        options.tolerance = 1e-9;
        const LC_IntersectionResult empty = findIntersections(SplineCurves{std::vector<const RS_Spline*>{}}, options);
        REQUIRE(empty.status == LC_IntersectionStatus::InvalidInput);
        checkWork(empty, options);
        CHECK(empty.work.totalBoxPairs == 0);
        CHECK(empty.work.generatedLeaves == 0);
        CHECK(empty.intersections.empty());
    }

    SECTION("A leaf cap reports the generated prefix without any pair work") {
        for (const std::size_t cap : {0u, 1u}) {
            CAPTURE(cap);
            options.maxLeaves = cap;
            const LC_IntersectionResult refused = findIntersections(SplineCurves{{&a, &overlapping}}, options);
            REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
            checkWork(refused, options);
            CHECK(refused.work.generatedLeaves == cap);
            CHECK(refused.work.totalBoxPairs == 0);
            CHECK(refused.intersections.empty());
        }
    }

    SECTION("An unresolvable leaf reports no generated leaves or pair work") {
        const RS_Spline loop = makeSpline(3, {{0, 0}, {15, 10}, {-5, 10}, {10, 0}},
                                         {0, 0, 0, 0, 1, 1, 1, 1});
        options.maxLeafDepth = 0;
        const LC_IntersectionResult ambiguous = findIntersections(SplineCurves{{&loop}}, options);
        REQUIRE(ambiguous.status == LC_IntersectionStatus::AmbiguousTopology);
        checkWork(ambiguous, options);
        CHECK(ambiguous.work.generatedLeaves == 0);
        CHECK(ambiguous.work.totalBoxPairs == 0);
        CHECK(ambiguous.intersections.empty());
    }

    SECTION("An ambiguous contact reports both phases of pair work") {
        options.maxDepth = 0;
        const LC_IntersectionResult ambiguous = findIntersections(SplineCurves{{&a, &overlapping}}, options);
        REQUIRE(ambiguous.status == LC_IntersectionStatus::AmbiguousTopology);
        checkWork(ambiguous, options);
        CHECK(ambiguous.work.generatedLeaves == 2);
        CHECK(ambiguous.work.candidateBoxPairs == 1);
        CHECK(ambiguous.work.refinementBoxPairs == 1);
        CHECK(ambiguous.work.totalBoxPairs == 2);
        CHECK(ambiguous.intersections.empty());
    }
}

TEST_CASE("Contact classification refuses an underflowed initial probe step",
          "[lc-offsetcurve][geometry][intersection-progress][curve-offset][topology]") {
    const double scale = 1e200;
    const RS_Vector direction{scale, scale};
    const AnalyticLines curves{{scale, 0.0}, direction};
    LC_IntersectionOptions options;
    options.tolerance = 1e-200;
    options.maxDepth = 0;
    REQUIRE(std::isfinite(direction.magnitude()));
    REQUIRE(8.0 * options.tolerance / direction.magnitude() == 0.0);

    const LC_IntersectionResult result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.intersections.empty());
    CHECK(result.work.refinementBoxPairs == 1);
    checkWork(result, options);
}

TEST_CASE("Contact classification refuses a nonfinite speed with finite derivative components",
          "[lc-offsetcurve][geometry][intersection-progress][curve-offset][topology]") {
    const double scale = 1.4e308;
    const RS_Vector direction{scale, scale};
    const AnalyticLines curves{{scale, 0.0}, direction};
    LC_IntersectionOptions options;
    options.tolerance = 1.0;
    options.maxDepth = 0;
    REQUIRE(std::isfinite(direction.x));
    REQUIRE(std::isfinite(direction.y));
    REQUIRE_FALSE(std::isfinite(direction.magnitude()));

    const LC_IntersectionResult result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.intersections.empty());
    CHECK(result.work.refinementBoxPairs == 1);
    checkWork(result, options);
}

TEST_CASE("Contact classification refuses an overflowed initial probe step",
          "[lc-offsetcurve][geometry][intersection-progress][curve-offset][topology]") {
    const double scale = 1e308;
    const RS_Vector direction{0.0, scale};
    const AnalyticLines curves{{scale, 0.0}, direction};
    LC_IntersectionOptions options;
    options.tolerance = 3e307;
    options.maxDepth = 0;
    REQUIRE(std::isfinite(direction.magnitude()));
    REQUIRE_FALSE(std::isfinite(8.0 * options.tolerance / direction.magnitude()));
    REQUIRE(RS_Vector(-0.5 * scale, 0.0).distanceTo({0.0, -0.5 * scale}) > options.tolerance);

    const LC_IntersectionResult result = findIntersections(curves, options);
    REQUIRE(result.status == LC_IntersectionStatus::AmbiguousTopology);
    CHECK(result.intersections.empty());
    CHECK(result.work.refinementBoxPairs == 1);
    checkWork(result, options);
}

TEST_CASE("Positive contact probe steps grow through rounded parameters to a shallow crossing",
          "[lc-offsetcurve][geometry][intersection-progress][curve-offset][topology]") {
    const double t0 = 1e16;
    const double t1 = t0 + 16.0;
    const double middle = t0 + 8.0;
    const RS_Vector direction{1.0, 1e-14};
    const AnalyticLines curves{{1.0, 0.0}, direction, t0, t1};
    LC_IntersectionOptions options;
    options.maxDepth = 0;
    for (const double tolerance : {1e-16, std::numeric_limits<double>::denorm_min()}) {
        CAPTURE(tolerance);
        options.tolerance = tolerance;
        const double step = 8.0 * tolerance / direction.magnitude();
        REQUIRE(std::isfinite(step));
        REQUIRE(step > 0.0);
        REQUIRE(middle + step == middle);
        REQUIRE(middle - step == middle);
        REQUIRE(8.0 * direction.y > tolerance);

        const LC_IntersectionResult result = findIntersections(curves, options);
        REQUIRE(result.status == LC_IntersectionStatus::Ok);
        REQUIRE(result.intersections.size() == 1);
        checkWork(result, options);
        CHECK(result.work.refinementBoxPairs == 1);
        const LC_ParametricIntersection& contact = result.intersections.front();
        CHECK(contact.kind == Kind::Transverse);
        CHECK(contact.branchA == 0);
        CHECK(contact.branchB == 1);
        CHECK(contact.parameterA == middle);
        CHECK(contact.parameterB == middle);
        CHECK(contact.parameterA > t0);
        CHECK(contact.parameterA < t1);
        CHECK(contact.parameterB > t0);
        CHECK(contact.parameterB < t1);
        CHECK(contact.point.x == 0.0);
        CHECK(contact.point.y == 0.0);
    }
}

TEST_CASE("A loop crosses itself once, found as two occurrences on one branch", "[curve-offset][topology]") {
    const RS_Spline loop = makeSpline(3, {{0, 0}, {15, 10}, {-5, 10}, {10, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    REQUIRE(sampledCrossings({&loop}) == 1);
    const LC_IntersectionResult result = intersect({&loop});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    const LC_ParametricIntersection& x = result.intersections.front();
    CHECK(x.branchA == 0);
    CHECK(x.branchB == 0);
    CHECK(x.parameterA < x.parameterB);
    CHECK(x.kind == Kind::Transverse);
    // both occurrences are the point, to the tolerance
    CHECK(loop.getPointAt(x.parameterA).distanceTo(x.point) < 1e-9);
    CHECK(loop.getPointAt(x.parameterB).distanceTo(x.point) < 1e-9);
    // by symmetry about x = 5
    CHECK(x.point.x == Approx(5.0).margin(1e-9));
    CHECK(x.parameterA + x.parameterB == Approx(1.0).margin(1e-9));
}

TEST_CASE("A closed figure eight crosses itself at its waist", "[curve-offset][topology]") {
    RS_Spline eight(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{20, 10}, RS_Vector{20, -10}, RS_Vector{-20, 10}, RS_Vector{-20, -10}}) {
        eight.addControlPoint(p);
    }
    eight.setClosed(true);
    REQUIRE(eight.validate());
    const size_t sampled = sampledCrossings({&eight});
    const LC_IntersectionResult result = intersect({&eight});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    CHECK(result.intersections.size() == sampled);
    REQUIRE_FALSE(result.intersections.empty());
    CHECK(result.intersections.front().point.distanceTo(RS_Vector{0.0, 0.0}) < 1e-9);
}

TEST_CASE("A touch is a tangency; a near touch that crosses is two crossings", "[curve-offset][topology]") {
    const RS_Spline parabola = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1}); // y = x^2
    const RS_Spline axis = line({-3, 0}, {3, 0});
    const LC_IntersectionResult touch = intersect({&parabola, &axis});
    REQUIRE(touch.status == LC_IntersectionStatus::Ok);
    REQUIRE(touch.intersections.size() == 1);
    CHECK(touch.intersections.front().kind == Kind::Tangent);
    CHECK(touch.intersections.front().point.distanceTo(RS_Vector{0.0, 0.0}) < 1e-6);

    // y = x^2 against y = 1e-4: crossings at x = -0.01 and 0.01
    const RS_Spline raised = line({-3, 1e-4}, {3, 1e-4});
    const LC_IntersectionResult crossing = intersect({&parabola, &raised});
    REQUIRE(crossing.status == LC_IntersectionStatus::Ok);
    REQUIRE(crossing.intersections.size() == 2);
    CHECK(crossing.intersections[0].point.x == Approx(-0.01).margin(1e-9));
    CHECK(crossing.intersections[1].point.x == Approx(0.01).margin(1e-9));
    for (const LC_ParametricIntersection& x : crossing.intersections) {
        CHECK(x.kind == Kind::Transverse);
    }
}

TEST_CASE("A triple point keeps all three incident pairs", "[curve-offset][topology]") {
    const RS_Spline a = line({0, 0}, {2, 2});
    const RS_Spline b = line({0, 2}, {2, 0});
    const RS_Spline c = line({1, -1}, {1, 3});
    const LC_IntersectionResult result = intersect({&a, &b, &c});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 3);
    CHECK((result.intersections[0].branchA == 0 && result.intersections[0].branchB == 1));
    CHECK((result.intersections[1].branchA == 0 && result.intersections[1].branchB == 2));
    CHECK((result.intersections[2].branchA == 1 && result.intersections[2].branchB == 2));
    for (const LC_ParametricIntersection& x : result.intersections) {
        CHECK(x.point.distanceTo(RS_Vector{1.0, 1.0}) < 1e-12);
        CHECK(x.kind == Kind::Transverse);
    }
}

TEST_CASE("A branch that ends on another meets it at an endpoint", "[curve-offset][topology]") {
    const RS_Spline base = line({0, 0}, {4, 0});
    const RS_Spline post = line({2, 0}, {2, 3});
    const LC_IntersectionResult result = intersect({&base, &post});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    CHECK(result.intersections.front().kind == Kind::Endpoint);
    CHECK(result.intersections.front().point.distanceTo(RS_Vector{2.0, 0.0}) < 1e-12);
}

TEST_CASE("Branches that retrace each other are ambiguous, not a crossing", "[curve-offset][topology]") {
    const RS_Spline curve = makeSpline(3, {{0, 0}, {4, 6}, {8, -6}, {12, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    const RS_Spline copy = makeSpline(3, {{0, 0}, {4, 6}, {8, -6}, {12, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    CHECK(intersect({&curve, &copy}).status == LC_IntersectionStatus::AmbiguousTopology);
    const RS_Spline first = line({0, 0}, {4, 0});
    const RS_Spline overlapping = line({2, 0}, {6, 0});
    CHECK(intersect({&first, &overlapping}).status == LC_IntersectionStatus::AmbiguousTopology);
}

TEST_CASE("The two sides of a corner in a branch may cross again", "[curve-offset][topology]") {
    // As trimming joins the offsets on the two sides of a swallowtail where
    // they cross: one quadratic piece on each side of the corner (-10, 0),
    // each monotone, consecutive along the branch, and meeting again on the
    // axis at x = 7.6. Consecutive leaves were taken to share their end only.
    const RS_Spline lens = makeSpline(2, {{12, -2}, {1, 4}, {-10, 0}, {1, -4}, {12, 2}}, {0, 0, 0, 1, 1, 2, 2, 2});
    REQUIRE(sampledCrossings({&lens}) == 1);
    const LC_IntersectionResult result = intersect({&lens});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1); // not the corner itself
    CHECK(result.intersections.front().kind == Kind::Transverse);
    CHECK(result.intersections.front().point.distanceTo(RS_Vector{7.6, 0.0}) < 1e-9);
}

TEST_CASE("A branch that turns back along itself at a corner does not cross itself", "[curve-offset][topology]") {
    // within the tolerance of its other side all the way, the side after the
    // corner is the corner: no crossing, and no box-by-box search of it
    const RS_Spline spike = makeSpline(1, {{10, 0}, {0, 0}, {10, 1e-12}}, {0, 0, 1, 2, 2});
    const LC_IntersectionResult result = intersect({&spike});
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    CHECK(result.intersections.empty());
    // turned back at a small angle, it leaves the tolerance and is a corner only
    const RS_Spline wedge = makeSpline(1, {{10, 0}, {0, 0}, {10, 1}}, {0, 0, 1, 2, 2});
    const LC_IntersectionResult open = intersect({&wedge});
    REQUIRE(open.status == LC_IntersectionStatus::Ok);
    CHECK(open.intersections.empty());
}

TEST_CASE("Strict output topology does not prune sub-tolerance self-crossings",
          "[curve-offset][topology][precision]") {
    constexpr double origin = 1e6;
    constexpr double extent = 1e-7;
    const std::array<RS_Vector, 5> points{{{origin, origin},
                                           {origin + extent, origin + extent},
                                           {origin, origin + extent},
                                           {origin + extent, origin},
                                           {origin, origin}}};
    std::vector<PolynomialPiece> pieces;
    pieces.reserve(points.size() - 1);
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const RS_Vector direction = points[i + 1] - points[i];
        const double t0 = static_cast<double>(i);
        const RS_Vector intercept = points[i] - direction * t0;
        pieces.push_back(polynomialLine(0, intercept, direction, t0, t0 + 1.0));
    }
    CertifiedPolynomials curves{std::move(pieces), 1};
    curves.closed = true;

    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    const LC_IntersectionResult approximate = findIntersections(curves, options);
    REQUIRE(approximate.status == LC_IntersectionStatus::Ok);
    CHECK(approximate.intersections.empty());

    options.allowSubToleranceSelfLoops = false;
    const LC_IntersectionResult strict = findIntersections(curves, options);
    CAPTURE(strict.status, strict.intersections.size(), strict.work.totalBoxPairs,
            strict.work.deepestPairRefinement, strict.work.bvhLeafCandidates,
            strict.work.bvhMonotonePathPrunes, strict.work.bvhDisjointPairs);
    const bool crossingWasNotSilentlyPruned =
        strict.status != LC_IntersectionStatus::Ok || !strict.intersections.empty();
    CHECK(crossingWasNotSilentlyPruned);
}

TEST_CASE("Strict topology detects a sub-tolerance crossing on one segment",
          "[curve-offset][topology][precision]") {
    constexpr double origin = 1e6;
    constexpr double scale = 1e-7;
    // x(t) = (t - 1/4)(t - 3/4), y(t) = (t - 1/2)x(t).
    // The distinct parameters 1/4 and 3/4 meet with different tangents.
    CertifiedPolynomials curves{{{{0, 0, 1},
                                   {origin + .1875 * scale, -scale, scale, 0},
                                   {origin - .09375 * scale, .6875 * scale, -1.5 * scale, scale}}}};
    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    options.allowSubToleranceSelfLoops = false;
    const LC_IntersectionResult result = findIntersections(curves, options);
    CAPTURE(result.status, result.intersections.size(), result.work.totalBoxPairs);
    CHECK((result.status != LC_IntersectionStatus::Ok || !result.intersections.empty()));

    CertifiedPolynomials monotone{{polynomialLine(0, {origin, origin}, {scale, scale})}};
    const LC_IntersectionResult control = findIntersections(monotone, options);
    CHECK(control.status == LC_IntersectionStatus::Ok);
    CHECK(control.intersections.empty());
}

TEST_CASE("Strict topology checks crossings across ordered piece ranges",
          "[curve-offset][topology][precision]") {
    // The first and third pieces cross at parameters .2 and 2.21. The middle
    // piece turns back outside the corresponding local-parameter interval.
    CertifiedPolynomials curves{{
        {{0, 0, 1}, {0, 1, 0, 0}, {0, 0, 0, 0}},
        {{0, 1, 2}, {-2.22, 5.44, -2.22, 0}, {.21, -.21, 0, 0}},
        {{0, 2, 3}, {-4.22, 2, 0, 0}, {-2.21, 1, 0, 0}}}};
    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    options.allowSubToleranceSelfLoops = false;
    const LC_IntersectionResult result = findIntersections(curves, options);
    CAPTURE(result.status, result.intersections.size(), result.work.totalBoxPairs);
    CHECK(result.status != LC_IntersectionStatus::InvalidInput);
    CHECK((result.status != LC_IntersectionStatus::Ok || !result.intersections.empty()));
}

TEST_CASE("Strict topology does not hide a crossing near a join",
          "[curve-offset][topology][precision]") {
    constexpr double origin = 1e6;
    constexpr double scale = 0x1p-33; // One double ULP at origin.
    // The two quadratic arcs share their endpoint and cross again at t=.2, u=.8.
    CertifiedPolynomials curves{{
        {{0, 0, 1}, {origin + 12 * scale, -22 * scale, 0, 0},
         {origin - 2 * scale, 12 * scale, -10 * scale, 0}},
        {{0, 1, 2}, {origin - 32 * scale, 22 * scale, 0, 0},
         {origin + 18 * scale, -28 * scale, 10 * scale, 0}}}};
    RS_Vector end, endDerivative, start, startDerivative;
    REQUIRE(curves.evaluate(0, 1, end, endDerivative));
    REQUIRE(curves.evaluate(1, 1, start, startDerivative));
    REQUIRE(end.x == start.x);
    REQUIRE(end.y == start.y);
    // Compare y at equal x using the stored double coefficients, in wide arithmetic.
    const auto difference = [&](const long double t) {
        const long double x0 = static_cast<double>(origin + 12 * scale);
        const long double x1 = static_cast<double>(origin - 32 * scale);
        const long double y0 = static_cast<double>(origin - 2 * scale);
        const long double y1 = static_cast<double>(origin + 18 * scale);
        const long double s = scale;
        const long double u = (x0 - x1 - 22 * s * t) / (22 * s);
        return (y0 - y1) + 12 * s * t - 10 * s * t * t + 28 * s * u - 10 * s * u * u;
    };
    CHECK(difference(.1L) < 0);
    CHECK(difference(.3L) > 0);
    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    options.allowSubToleranceSelfLoops = false;
    const LC_IntersectionResult result = findIntersections(curves, options);
    CAPTURE(result.status, result.intersections.size(), result.work.totalBoxPairs);
    CHECK(result.status != LC_IntersectionStatus::InvalidInput);
    checkWork(result, options);
    const bool crossingReported = std::any_of(result.intersections.begin(), result.intersections.end(),
        [](const auto& crossing) { return crossing.point.x > origin + 4 * scale; });
    CHECK((result.status != LC_IntersectionStatus::Ok || crossingReported));

    CertifiedPolynomials corner{{polynomialLine(0, {origin, origin}, {1, 0}, 0, 1),
                                  polynomialLine(0, {origin + 1, origin - 1}, {0, 1}, 1, 2)}};
    const LC_IntersectionResult control = findIntersections(corner, options);
    CHECK(control.status == LC_IntersectionStatus::Ok);
    CHECK(control.intersections.empty());

    // At equal x the first arc is above the second by 8 * scale * (1 - t^2),
    // so they meet only at the common endpoint.
    CertifiedPolynomials separated{{
        {{0, 0, 1}, {origin + 12 * scale, -22 * scale, 0, 0},
         {origin - 2 * scale, 12 * scale, -10 * scale, 0}},
        {{0, 1, 2}, {origin - 32 * scale, 22 * scale, 0, 0},
         {origin + 6 * scale, -4 * scale, -2 * scale, 0}}}};
    const LC_IntersectionResult separatedResult = findIntersections(separated, options);
    CAPTURE(separatedResult.status, separatedResult.work.totalBoxPairs);
    CHECK(separatedResult.status == LC_IntersectionStatus::Ok);
    CHECK(separatedResult.intersections.empty());
}

TEST_CASE("Strict topology checks connected branch tails for another crossing",
          "[curve-offset][topology][precision]") {
    constexpr double origin = 1e6;
    constexpr double scale = 0x1p-33;
    CertifiedPolynomials curves{{
        {{0, 0, 1}, {origin + 12 * scale, -22 * scale, 0, 0},
         {origin - 2 * scale, 12 * scale, -10 * scale, 0}},
        {{1, 0, 1}, {origin - 10 * scale, 22 * scale, 0, 0},
         {origin, -8 * scale, 10 * scale, 0}}}, 2};
    curves.successor = [](std::size_t branch) -> std::ptrdiff_t { return branch == 0 ? 1 : -1; };
    RS_Vector end, endDerivative, start, startDerivative;
    REQUIRE(curves.evaluate(0, 1, end, endDerivative));
    REQUIRE(curves.evaluate(1, 0, start, startDerivative));
    REQUIRE(end.x == start.x);
    REQUIRE(end.y == start.y);
    LC_IntersectionOptions options;
    options.tolerance = 1e-6;
    options.allowSubToleranceSelfLoops = false;
    const LC_IntersectionResult result = findIntersections(curves, options);
    CAPTURE(result.status, result.intersections.size(), result.work.totalBoxPairs);
    const bool crossingReported = std::any_of(result.intersections.begin(), result.intersections.end(),
        [](const auto& crossing) { return crossing.point.x > origin + 4 * scale; });
    CHECK(result.status != LC_IntersectionStatus::InvalidInput);
    CHECK((result.status != LC_IntersectionStatus::Ok || crossingReported));
}

TEST_CASE("A corner exclusion does not hide later crossings on its branch", "[curve-offset][topology]") {
    const RS_Spline branch = makeSpline(2,
        {{8, 1}, {1, 0}, {0, 0}, {1, 0}, {8, -1}, {8, -2}, {4, -2}, {4, 0}, {4, 2}},
        {0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 4});
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.maxDepth = 80;
    const LC_IntersectionResult result = findIntersections(SplineCurves{{&branch}}, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    CHECK(std::any_of(result.intersections.begin(), result.intersections.end(), [](const auto& crossing) {
        return crossing.parameterA < 1.0 && crossing.parameterB > 3.0 && crossing.kind == Kind::Transverse &&
               crossing.point.distanceTo(RS_Vector{4, 4.0 / 9.0}) < 1e-9;
    }));
}

TEST_CASE("Unresolved corner intersections respect the depth limit",
          "[lc-offsetcurve][geometry][intersection-budget][curve-offset][topology]") {
    const RS_Spline lens = makeSpline(2, {{12, -2}, {1, 4}, {-10, 0}, {1, -4}, {12, 2}},
                                     {0, 0, 0, 1, 1, 2, 2, 2});
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.maxDepth = 0;
    const LC_IntersectionResult refused = findIntersections(SplineCurves{{&lens}}, options);
    REQUIRE(refused.status == LC_IntersectionStatus::LimitExceeded);
    checkWork(refused, options);
    CHECK(refused.work.generatedLeaves > 0);
    CHECK(refused.work.candidateBoxPairs > 0);
    CHECK(refused.work.refinementBoxPairs > 0);
    CHECK(refused.intersections.empty());
}

TEST_CASE("Curved sides of a tangent corner can separate and cross again", "[curve-offset][topology]") {
    const RS_Spline branch = makeSpline(3,
        {{8, -0.8}, {5, 1.0 / 15.0}, {1, 0}, {0, 0}, {1, 0}, {5, -1.0 / 15.0}, {8, 0.8}},
        {0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2});
    LC_IntersectionOptions options;
    options.tolerance = 1e-9;
    options.maxDepth = 80;
    const LC_IntersectionResult result = findIntersections(SplineCurves{{&branch}}, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    CHECK(std::any_of(result.intersections.begin(), result.intersections.end(), [](const auto& crossing) {
        return crossing.kind == Kind::Transverse && crossing.point.distanceTo(RS_Vector{0.928, 0}) < 1e-9;
    }));
}

TEST_CASE("The intersections do not depend on the order of the branches", "[curve-offset][topology]") {
    const RS_Spline loop = makeSpline(3, {{0, 0}, {15, 10}, {-5, 10}, {10, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    const RS_Spline a = line({-1, 3}, {11, 3});
    const RS_Spline b = line({5, -2}, {5, 12});
    const LC_IntersectionResult forward = intersect({&loop, &a, &b});
    const LC_IntersectionResult backward = intersect({&b, &a, &loop});
    REQUIRE(forward.status == LC_IntersectionStatus::Ok);
    REQUIRE(backward.status == LC_IntersectionStatus::Ok);
    REQUIRE(forward.intersections.size() == backward.intersections.size());
    REQUIRE(forward.intersections.size() == sampledCrossings({&loop, &a, &b}));
    // the same incidences, with branch k of one order being branch 2 - k of the other
    for (const LC_ParametricIntersection& x : forward.intersections) {
        const bool found = std::any_of(backward.intersections.begin(), backward.intersections.end(),
                                       [&x](const LC_ParametricIntersection& y) {
                                           return y.point.distanceTo(x.point) < 1e-9 && y.kind == x.kind &&
                                                  ((2 - y.branchA == x.branchA && 2 - y.branchB == x.branchB) ||
                                                   (2 - y.branchA == x.branchB && 2 - y.branchB == x.branchA));
                                       });
        CHECK(found);
    }
}

TEST_CASE("A noded offset ends pieces at its crossing", "[curve-offset][topology]") {
    // Inside y = x^2 at distance 1 the offset has cusps at x = -0.383 and 0.383,
    // and its two outer branches cross on the axis where sqrt(1 + 4x^2) = 2:
    // at x = -+sqrt(3) / 2, in the point (0, 1.25).
    const RS_Spline parabola = makeSpline(2, {{-2, 4}, {0, -4}, {2, 4}}, {0, 0, 0, 1, 1, 1});
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(parabola, 1.0);
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0);

    const LC_CurveOffsetGeometryResult plain =
        LC_CurveOffset::buildDirectBranches(parabola, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(plain.status == LC_CurveOffsetStatus::Ok);
    CHECK(plain.intersections.empty());

    options.nodeIntersections = true;
    const LC_CurveOffsetGeometryResult noded =
        LC_CurveOffset::buildDirectBranches(parabola, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(noded.status == LC_CurveOffsetStatus::Ok);
    CHECK(noded.sourceIntersections == 0);
    REQUIRE(noded.branches.size() == 3);
    REQUIRE(noded.intersections.size() == 1);
    CHECK(noded.offsetIntersections == 1);
    const LC_ParametricIntersection& x = noded.intersections.front();
    CHECK(x.branchA == 0);
    CHECK(x.branchB == 2);
    CHECK(x.point.distanceTo(RS_Vector{0.0, 1.25}) < options.tolerance.requestedGeometry);
    CHECK(x.parameterA == Approx((2.0 - std::sqrt(3.0) / 2.0) / 4.0).margin(1e-9));
    CHECK(x.parameterB == Approx((2.0 + std::sqrt(3.0) / 2.0) / 4.0).margin(1e-9));
    // each occurrence is where two of its branch's pieces meet
    for (const auto& [branch, t] : {std::pair{x.branchA, x.parameterA}, std::pair{x.branchB, x.parameterB}}) {
        const std::vector<LC_OffsetCubicPiece>& pieces = noded.branches[branch].cubicPieces;
        size_t ends = 0;
        for (size_t k = 0; k + 1 < pieces.size(); ++k) {
            if (pieces[k].provenance.sourceT1 == t) {
                CHECK(pieces[k].bezier[3] == x.point);
                CHECK(pieces[k + 1].bezier[0] == x.point);
                ++ends;
            }
        }
        CHECK(ends == 1);
    }

    // The entities pass the check that their fits add no crossing: four piece ends meet at the node.
    const LC_CurveOffsetMaterializationResult entities = LC_CurveOffset::materializeBranches(
        parabola, noded, options, LC_CurveOffset::makeDirectSourceBudget());
    CAPTURE(entities.intersectionDiagnostics.stage, entities.intersectionDiagnostics.status,
            entities.intersectionDiagnostics.work.totalBoxPairs, entities.intersectionDiagnostics.hasFailureDomain,
            entities.intersectionDiagnostics.failureDepth, entities.intersectionDiagnostics.failureDomain.segmentA,
            entities.intersectionDiagnostics.failureDomain.parameterA.lo(), entities.intersectionDiagnostics.failureDomain.parameterA.hi(),
            entities.intersectionDiagnostics.failureDomain.segmentB, entities.intersectionDiagnostics.failureDomain.parameterB.lo(),
            entities.intersectionDiagnostics.failureDomain.parameterB.hi());
    REQUIRE(entities.status == LC_CurveOffsetStatus::Ok);
    CHECK(endsAt(entities.entities, x.point) == 4);

    LC_CurveOffsetGeometryResult corrupted = noded;
    corrupted.intersections.front().parameterA =
        std::nextafter(corrupted.intersections.front().parameterB,
                       std::numeric_limits<double>::infinity());
    const LC_CurveOffsetMaterializationResult ambiguous = LC_CurveOffset::materializeBranches(
        parabola, corrupted, options, LC_CurveOffset::makeDirectSourceBudget());
    CHECK(ambiguous.status == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(ambiguous.entities.empty());
}

TEST_CASE("A noded offset of a crossing source keeps every crossing", "[curve-offset][topology]") {
    // Offsets of a loop on either side cross themselves near the source's crossing.
    const RS_Spline loop = makeSpline(3, {{0, 0}, {15, 10}, {-5, 10}, {10, 0}}, {0, 0, 0, 0, 1, 1, 1, 1});
    for (const LC_CurveOffsetSide side : {LC_CurveOffsetSide::Left, LC_CurveOffsetSide::Right}) {
        LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(loop, 0.2);
        options.nodeIntersections = true;
        const LC_CurveOffsetMaterializationResult result = LC_CurveOffset::createEntities(
            loop, LC_CurveOffset::makeSideRequest(side, 0.2), options, LC_CurveOffset::makeDirectSourceBudget());
        const LC_CurveOffsetGeometryResult geometry = LC_CurveOffset::buildDirectBranches(
            loop, LC_CurveOffset::makeSideRequest(side, 0.2), options, LC_CurveOffset::makeDirectSourceBudget());
        INFO("side " << static_cast<int>(side));
        REQUIRE(result.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
        CHECK(geometry.intersections.size() >= 1);
        CHECK(geometry.sourceIntersections == 1);
        for (const LC_ParametricIntersection& x : geometry.intersections) {
            CHECK(endsAt(result.entities, x.point) == 4);
        }
    }
}

TEST_CASE("A closed source's cusped offset is noded across its branch joins", "[curve-offset][topology]") {
    RS_Spline ring(nullptr, RS_SplineData(3, false));
    for (const RS_Vector& p : {RS_Vector{0, 0}, RS_Vector{40, -10}, RS_Vector{60, 30}, RS_Vector{20, 50},
                               RS_Vector{-15, 25}}) {
        ring.addControlPoint(p);
    }
    ring.setClosed(true);
    double t0 = 0.0;
    double t1 = 0.0;
    REQUIRE(ring.getParameterDomain(t0, t1));
    double tightest = RS_MAXDOUBLE;
    for (int i = 0; i < 2000; ++i) {
        LC_CurveJet j;
        REQUIRE(ring.tryEvaluateJet(t0 + (t1 - t0) * i / 2000.0, LC_CurveEvaluationSide::Interior, j));
        const double s = j.first.magnitude();
        tightest = std::min(tightest, s * s * s / std::abs(j.first.x * j.second.y - j.first.y * j.second.x));
    }
    const double d = 1.5 * tightest;
    LC_CurveOffsetOptions options = LC_CurveOffset::makeDirectOptions(ring, d);
    options.nodeIntersections = true;
    const LC_CurveOffsetRequest request = LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, d);
    const LC_CurveOffsetGeometryResult geometry =
        LC_CurveOffset::buildDirectBranches(ring, request, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(geometry.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(geometry.branches.size() >= 2);
    const LC_CurveOffsetMaterializationResult entities =
        LC_CurveOffset::materializeBranches(ring, geometry, options, LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(entities.status == LC_CurveOffsetStatus::Ok);
    for (const LC_ParametricIntersection& x : geometry.intersections) {
        CHECK(endsAt(entities.entities, x.point) == 4);
    }
    // the swallowtail between each pair of cusps crosses the rest of the offset
    CHECK(geometry.intersections.size() >= geometry.branches.size() / 2);
}
