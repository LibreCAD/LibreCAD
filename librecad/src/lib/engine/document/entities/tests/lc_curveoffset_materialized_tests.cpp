/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Topology and intersection proofs for materialized Bezier pieces.

#include "lc_curveoffset_fixture.h"

TEST_CASE("Materialized join uses a correlated separating projection",
          "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{101.07246693651793, -99.38081092550442};
    const LC_CurveOffsetInternal::BezierBranches pieces{{
        {{{101.07426619905667, -99.385411481408013},
          {101.07270850964295, -99.38074823276672},
          {101.07246693651794, -99.380810925504434}, join}},
        {{join, {101.07246693651788, -99.380810925504406},
          {101.0726420165839, -99.380633063410102},
          {101.06938236950323, -99.376952440485965}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(pieces, {-1});
    REQUIRE(curves);
    const LC_IntersectionDomain local{0, 1, LC_Interval::hull(.9999999962747097, 1),
                                      LC_Interval::hull(1, 1.0000009536743164)};
    const LC_IntersectionDomain reverse{1, 0, local.parameterB, local.parameterA};
    CHECK(curves->certifyIntersection(local).outcome == Outcome::Excluded);
    CHECK(curves->certifyIntersection(reverse).outcome == Outcome::Excluded);
    const LC_IntersectionDomain whole{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(1, 2)};
    CHECK(curves->certifyIntersection(whole).outcome == Outcome::Unavailable);
}

TEST_CASE("Materialized non-cusp join preserves correlated direction bounds",
          "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{164.95190528383293, -62.500000000000007};
    const LC_CurveOffsetInternal::BezierBranches pieces{{
        {{{164.95245224688207, -62.501035107738197},
          {164.95191858049108, -62.499993889016636},
          {164.95190528383307, -62.500000000000242}, join}},
        {{join, {164.95190528383279, -62.499999999999766},
          {164.95191722442883, -62.499991540247926},
          {164.95128233576057, -62.499008762235405}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(pieces, {-1});
    REQUIRE(curves);
    const LC_IntersectionDomain restricted{0, 1,
        LC_Interval::hull(.99999995902180672, .99999996088445187),
        LC_Interval::hull(1, 1.0000019073486328)};
    const LC_IntersectionDomain reverse{1, 0, restricted.parameterB, restricted.parameterA};
    CHECK(curves->certifyIntersection(restricted).outcome == Outcome::Excluded);
    CHECK(curves->certifyIntersection(reverse).outcome == Outcome::Excluded);
    const LC_CurveOffsetInternal::BezierBranches crossingPieces{{
        {{{0, 0}, {.25, 0}, {.75, 0}, {1, 0}}},
        {{{1, 0}, {.75, 1}, {.25, -1}, {0, 0}}}}};
    const auto crossing = LC_CurveOffsetInternal::makePieceCurves(crossingPieces, {-1});
    REQUIRE(crossing);
    RS_Vector a, b, derivative;
    REQUIRE(crossing->evaluate(0, .5, a, derivative));
    REQUIRE(crossing->evaluate(1, 1.5, b, derivative));
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    const LC_IntersectionDomain box{0, 1, LC_Interval::hull(.49, .51),
                                    LC_Interval::hull(1.49, 1.51)};
    CHECK(crossing->certifyIntersection(box).outcome == Outcome::Unavailable);
}

TEST_CASE("Materialized asymmetric cusp retains the actual endpoint direction",
          "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{186.60245377590351, -50.000050000000009};
    const LC_CurveOffsetInternal::BezierBranches pieces{{
        {{{186.60245391119801, -50.00005034011896},
          {186.60245379357156, -50.000049997507531}, join, join}},
        {{join, {186.60245377590348, -50.000050000000009},
          {186.60245378689606, -50.000049985945267},
          {186.60245354899911, -50.000049712772039}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(pieces, {-1});
    REQUIRE(curves);
    const LC_IntersectionDomain local{0, 1, LC_Interval::hull(.99999999953433871, 1),
                                      LC_Interval::hull(1, 1.00000762939453125)};
    const LC_IntersectionDomain reverse{1, 0, local.parameterB, local.parameterA};
    CHECK(curves->certifyIntersection(local).outcome == Outcome::Excluded);
    CHECK(curves->certifyIntersection(reverse).outcome == Outcome::Excluded);
    const LC_IntersectionDomain whole{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(1, 2)};
    CHECK(curves->certifyIntersection(whole).outcome == Outcome::Unavailable);

    const LC_CurveOffsetInternal::BezierBranches crossingPieces{{
        {{{0, -3}, {1, 1}, {0, 0}, {0, 0}}},
        {{{0, 0}, {0, .25}, {1, -1.25}, {0, 3}}}}};
    const auto crossing = LC_CurveOffsetInternal::makePieceCurves(crossingPieces, {-1});
    REQUIRE(crossing);
    RS_Vector a, b, derivative;
    REQUIRE(crossing->evaluate(0, .5, a, derivative));
    REQUIRE(crossing->evaluate(1, 1.5, b, derivative));
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    const LC_IntersectionDomain box{0, 1, LC_Interval::hull(.49, .51),
                                    LC_Interval::hull(1.49, 1.51)};
    CHECK(crossing->certifyIntersection(box).outcome == Outcome::Unavailable);
    for (double scale : {.25, 1., 8.}) {
        for (double sign : {-1., 1.}) {
            for (bool swap : {false, true}) {
                auto transformed = crossingPieces;
                for (auto& branch : transformed) for (auto& piece : branch) for (auto& point : piece) {
                    const double x = point.x, y = point.y;
                    point.x = 16. + sign * scale * (swap ? y : x);
                    point.y = -8. + scale * (swap ? x : y);
                }
                const auto mapped = LC_CurveOffsetInternal::makePieceCurves(transformed, {-1});
                REQUIRE(mapped);
                REQUIRE(mapped->evaluate(0, .5, a, derivative));
                REQUIRE(mapped->evaluate(1, 1.5, b, derivative));
                CHECK(a.x == b.x);
                CHECK(a.y == b.y);
                CHECK(mapped->certifyIntersection(box).outcome == Outcome::Unavailable);
            }
        }
    }
}

TEST_CASE("Materialized cusp exclusion narrows directions to the requested box",
          "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{-86.602539512418474, -49.999999499999994};
    const LC_CurveOffsetInternal::BezierBranches pieces{{
        {{{-86.602539514696417, -49.999999493691895},
          {-86.602539512818566, -49.999999500022831}, join, join}},
        {{join, join, {-86.602539512638288, -49.999999500335065},
          {-86.602539508094466, -49.999999505126802}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(pieces, {-1});
    REQUIRE(curves);
    const LC_IntersectionDomain local{0, 1, LC_Interval::hull(.99999999976716936, 1),
                                      LC_Interval::hull(1, 1.0000152587890625)};
    const LC_IntersectionDomain reverse{1, 0, local.parameterB, local.parameterA};
    CHECK(curves->certifyIntersection(local).outcome == Outcome::Excluded);
    CHECK(curves->certifyIntersection(reverse).outcome == Outcome::Excluded);
    const LC_IntersectionDomain whole{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(1, 2)};
    CHECK(curves->certifyIntersection(whole).outcome == Outcome::Unavailable);

    const LC_CurveOffsetInternal::BezierBranches crossingPieces{{
        {{{0, -3}, {1, 1}, {0, 0}, {0, 0}}},
        {{{0, 0}, {0, 0}, {1, -1}, {0, 3}}}}};
    const auto crossing = LC_CurveOffsetInternal::makePieceCurves(crossingPieces, {-1});
    REQUIRE(crossing);
    RS_Vector a, b, derivative;
    REQUIRE(crossing->evaluate(0, .5, a, derivative));
    REQUIRE(crossing->evaluate(1, 1.5, b, derivative));
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    const LC_IntersectionDomain crossingBox{0, 1, LC_Interval::hull(.49, .51),
                                            LC_Interval::hull(1.49, 1.51)};
    const LC_IntersectionDomain crossingReverse{1, 0, crossingBox.parameterB, crossingBox.parameterA};
    CHECK(crossing->certifyIntersection(crossingBox).outcome == Outcome::Unavailable);
    CHECK(crossing->certifyIntersection(crossingReverse).outcome == Outcome::Unavailable);
}

TEST_CASE("Materialized closed pair considers both joins without hiding crossings",
          "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const LC_CurveOffsetInternal::BezierBranches closed{{
        {{{0.84850692395510485, 0}, {0.28314153378821894, 0.010663327812672721},
          {-0.28314153378782358, 0.010663327812667853}, {-0.84850692395470984, 0}}},
        {{{-0.84850692395470984, 0}, {-0.28314153378782103, -0.010663327812667815},
          {0.28314153378821649, -0.010663327812672865}, {0.84850692395510485, 0}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(closed, {0});
    REQUIRE(curves);
    const LC_IntersectionDomain closing{0, 1, LC_Interval::hull(0, 0.00000005960464478),
                                        LC_Interval::hull(1.99999994039535522, 2)};
    const LC_IntersectionDomain closingReversed{1, 0, closing.parameterB, closing.parameterA};
    CHECK(curves->certifyIntersection(closing).outcome == Outcome::Excluded);
    CHECK(curves->certifyIntersection(closingReversed).outcome == Outcome::Excluded);
    const LC_IntersectionDomain whole{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(1, 2)};
    CHECK(curves->certifyIntersection(whole).outcome == Outcome::Unavailable);

    const LC_CurveOffsetInternal::BezierBranches crossed{{
        {{{0, 0}, {0, 0}, {1, 0}, {1, 0}}},
        {{{1, 0}, {1, 1}, {0, -1}, {0, 0}}}}};
    const auto crossing = LC_CurveOffsetInternal::makePieceCurves(crossed, {0});
    REQUIRE(crossing);
    RS_Vector a, b, derivative;
    REQUIRE(crossing->evaluate(0, .5, a, derivative));
    REQUIRE(crossing->evaluate(1, 1.5, b, derivative));
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    const LC_IntersectionDomain crossingBox{0, 1, LC_Interval::hull(.499999, .500001),
                                            LC_Interval::hull(1.499999, 1.500001)};
    const LC_IntersectionDomain crossingReversed{1, 0, crossingBox.parameterB, crossingBox.parameterA};
    CHECK(crossing->certifyIntersection(whole).outcome == Outcome::Unavailable);
    CHECK(crossing->certifyIntersection(crossingBox).outcome == Outcome::Unavailable);
    CHECK(crossing->certifyIntersection(crossingReversed).outcome == Outcome::Unavailable);
}

TEST_CASE("Materialized Bezier adapter orders branch parameters", "[curve-offset][topology][materialized]") {
    const LC_CurveOffsetInternal::BezierBranches branches{
        {{{{0, 0}, {1, 0}, {2, 0}, {3, 0}}}, {{{3, 0}, {3, 1}, {3, 2}, {3, 3}}}},
        {{{{3, 3}, {4, 3}, {5, 3}, {6, 3}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(branches, {1, -1});
    REQUIRE(curves);
    REQUIRE(curves->branchCount() == 2);
    REQUIRE(curves->segments().size() == 3);
    CHECK(curves->segments()[0].branch == 0);
    CHECK(curves->segments()[0].t0 == 0);
    CHECK(curves->segments()[0].t1 == 1);
    CHECK(curves->segments()[1].branch == 0);
    CHECK(curves->segments()[1].t0 == 1);
    CHECK(curves->segments()[1].t1 == 2);
    CHECK(curves->segments()[2].branch == 1);
    CHECK(curves->segments()[2].t0 == 0);
    CHECK(curves->segments()[2].t1 == 1);
    CHECK(curves->next(0) == 1);
    CHECK(curves->next(1) == -1);

    RS_Vector point, derivative;
    REQUIRE(curves->evaluate(1, 1.25, point, derivative));
    CHECK(point.x == Approx(3));
    CHECK(point.y == Approx(.75));
    CHECK(derivative.x == Approx(0));
    CHECK(derivative.y == Approx(3));
    LC_Interval x, y, dx, dy;
    REQUIRE(curves->bound(1, 1.25, 1.75, x, y, dx, dy));
    CHECK(x.contains(3));
    CHECK(y.contains(.75));
    CHECK(y.contains(2.25));
    CHECK(dx.contains(0));
    CHECK(dy.contains(3));

    const auto straight = [](const RS_Vector& a, const RS_Vector& b) {
        return std::array<RS_Vector, 4>{{a, a + (b - a) / 3.0, a + (b - a) * (2.0 / 3.0), b}};
    };
    const auto crossing = LC_CurveOffsetInternal::makePieceCurves(
        {{straight({0, 0}, {2, 2}), straight({2, 2}, {0, 2}), straight({0, 2}, {2, 0})}}, {-1});
    LC_IntersectionOptions options;
    options.tolerance = 1e-8;
    const LC_IntersectionResult result = findIntersections(*crossing, options);
    REQUIRE(result.status == LC_IntersectionStatus::Ok);
    REQUIRE(result.intersections.size() == 1);
    CHECK(result.intersections[0].parameterA == Approx(.5).margin(1e-6));
    CHECK(result.intersections[0].parameterB == Approx(2.5).margin(1e-6));
    CHECK(result.intersections[0].point.distanceTo({1, 1}) < 1e-6);
}

TEST_CASE("Materialized cusp exclusion requires separated Bezier directions", "[curve-offset][topology][materialized]") {
    const RS_Vector join{0.22509823218728275, 0.94055078897614952};
    const LC_CurveOffsetInternal::BezierBranches branches{
        {{{{0.22486931160331847, 0.94073008928991197},
           {0.22502119615931856, 0.94060984482750365}, join, join}}},
        {{{join, join, {0.22502898764663537, 0.94060387027748715},
           {0.22488868693287323, 0.94070803938803738}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(branches, {1, -1});
    const LC_IntersectionDomain domain{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(0, 1)};
    const auto leaf = curves->certifyInjective(0, domain.parameterA);
    CHECK(leaf.available);
    RS_Vector endpoint, endpointDerivative;
    REQUIRE(curves->evaluate(0, 1, endpoint, endpointDerivative));
    CHECK(endpointDerivative.x == 0);
    CHECK(endpointDerivative.y == 0);
    const LC_CurveOffsetInternal::BezierBranches degenerate{{{{{0, 0}, {0, 0}, {0, 0}, {0, 0}}}},
                                                             {{{{0, 0}, {1, 0}, {-1, 0}, {0, 0}}}}};
    const auto noninjective = LC_CurveOffsetInternal::makePieceCurves(degenerate, {-1, -1});
    CHECK_FALSE(noninjective->certifyInjective(0, LC_Interval::hull(0, 1)).available);
    CHECK_FALSE(noninjective->certifyInjective(1, LC_Interval::hull(0, 1)).available);
    const auto certificate = curves->certifyIntersection(domain);
    CHECK(certificate.outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded);
    CHECK(certificate.proof == LC_IntersectionProof::AnalyticExclusion);
    for (const double sign : {-1.0, 1.0}) {
        auto transformed = branches;
        for (auto& branch : transformed) {
            for (auto& piece : branch) {
                for (auto& point : piece) {
                    point = {sign * 2.0 * point.x + 4.0, 3.0 * point.y - 5.0};
                }
            }
        }
        const auto reflected = LC_CurveOffsetInternal::makePieceCurves(transformed, {1, -1});
        CHECK(reflected->certifyInjective(0, domain.parameterA).available);
        CHECK(reflected->certifyIntersection(domain).outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded);
    }
    const LC_IntersectionDomain reversed{1, 0, LC_Interval::hull(0, 1), LC_Interval::hull(0, 1)};
    CHECK(curves->certifyIntersection(reversed).outcome == LC_AnalyticIntersectionCertificate::Outcome::Excluded);
    const LC_IntersectionDomain outside{0, 1, LC_Interval::hull(-.1, 1), LC_Interval::hull(0, 1)};
    CHECK(curves->certifyIntersection(outside).outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    const auto unjoined = LC_CurveOffsetInternal::makePieceCurves(branches, {-1, -1});
    CHECK(unjoined->certifyIntersection(domain).outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    LC_IntersectionOptions options;
    options.tolerance = 1e-8;
    options.strict = true;
    const auto cusp = findIntersections(*curves, options);
    CHECK(cusp.status == LC_IntersectionStatus::Ok);
    CHECK(cusp.intersections.empty());
    CHECK(cusp.work.certificateBoxPairs > 0);
    CHECK(cusp.work.totalBoxPairs <= options.maxBoxPairs);
    CHECK(cusp.work.totalBoxPairs == cusp.work.candidateBoxPairs + cusp.work.refinementBoxPairs +
                                        cusp.work.certificateBoxPairs);
    REQUIRE(cusp.work.totalBoxPairs > 0);
    auto limited = options;
    limited.maxBoxPairs = cusp.work.totalBoxPairs - 1;
    const auto refused = findIntersections(*curves, limited);
    CHECK(refused.status == LC_IntersectionStatus::LimitExceeded);
    CHECK(refused.work.totalBoxPairs <= limited.maxBoxPairs);

    const RS_Vector origin{0, 0};
    const LC_CurveOffsetInternal::BezierBranches crossing{
        {{{{2, 0}, {1, 0}, origin, origin}}},
        {{{origin, origin, {1, 1}, {1, -2}}}}};
    const LC_CurveOffsetInternal::BezierBranches collinear{
        {{{{2, 0}, {1, 0}, origin, origin}}},
        {{{origin, origin, {-1, 0}, {-2, 0}}}}};
    const auto collinearCurves = LC_CurveOffsetInternal::makePieceCurves(collinear, {1, -1});
    CHECK(collinearCurves->certifyIntersection(domain).outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    const auto crossingCurves = LC_CurveOffsetInternal::makePieceCurves(crossing, {1, -1});
    // The second piece crosses y=0 again at u=.6 and x=.648, within the first piece's range.
    RS_Vector point, derivative;
    REQUIRE(crossingCurves->evaluate(1, .6, point, derivative));
    CHECK(point.y == Approx(0).margin(1e-14));
    CHECK(point.x == Approx(.648));
    CHECK(crossingCurves->certifyIntersection(domain).outcome == LC_AnalyticIntersectionCertificate::Outcome::Unavailable);
    const auto crossingResult = findIntersections(*crossingCurves, options);
    CHECK((crossingResult.status != LC_IntersectionStatus::Ok || !crossingResult.intersections.empty()));
}

TEST_CASE("Materialized join exclusion proves separated restricted factors", "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{185.73651497465946, -50.500000000000007};
    const LC_CurveOffsetInternal::BezierBranches ellipse{
        {{{{185.73651590013253, -50.500001647256774},
           {185.73651498138889, -50.49999999691267},
           {185.73651497465951, -50.500000000000107}, join}}},
        {{{join, {185.7365149746594, -50.499999999999908},
           {185.73651498069788, -50.499999995715804},
           {185.73651401082978, -50.499998374888435}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(ellipse, {1, -1});
    const LC_IntersectionDomain restricted{0, 1,
        LC_Interval::hull(16.99998382048215717 - 16.0, 16.99998382049670909 - 16.0),
        LC_Interval::hull(17.0029296875 - 17.0, 17.003173828125 - 17.0)};
    const auto proof = curves->certifyIntersection(restricted);
    CHECK(proof.outcome == Outcome::Excluded);
    CHECK(proof.proof == LC_IntersectionProof::AnalyticExclusion);
    const LC_IntersectionDomain angular{0, 1,
        LC_Interval::hull(16.99996759361238219 - 16.0, 16.9999675936269341 - 16.0),
        restricted.parameterB};
    CHECK(curves->certifyIntersection(angular).outcome == Outcome::Excluded);
    const LC_IntersectionDomain reversed{1, 0, restricted.parameterB, restricted.parameterA};
    CHECK(curves->certifyIntersection(reversed).outcome == Outcome::Excluded);
    LC_CurveOffsetInternal::BezierBranches ordered(1);
    for (int i = 0; i < 16; ++i) ordered[0].push_back(ellipse[0][0]);
    ordered[0].push_back(ellipse[0][0]);
    ordered[0].push_back(ellipse[1][0]);
    const auto indexed = LC_CurveOffsetInternal::makePieceCurves(ordered, {-1});
    const LC_IntersectionDomain originalParameters{16, 17,
        LC_Interval::hull(16.99998382048215717, 16.99998382049670909),
        LC_Interval::hull(17.0029296875, 17.003173828125)};
    CHECK(indexed->certifyIntersection(originalParameters).outcome == Outcome::Excluded);
    for (const int transform : {0, 1, 2, 3}) {
        auto transformed = ellipse;
        for (auto& branch : transformed) {
            for (auto& piece : branch) {
                for (auto& point : piece) {
                    if (transform & 1) std::swap(point.x, point.y);
                    if (transform & 2) point.x = -point.x;
                }
            }
        }
        const auto mapped = LC_CurveOffsetInternal::makePieceCurves(transformed, {1, -1});
        CHECK(mapped->certifyIntersection(restricted).outcome == Outcome::Excluded);
        CHECK(mapped->certifyIntersection(angular).outcome == Outcome::Excluded);
    }
    const LC_IntersectionDomain whole{0, 1, LC_Interval::hull(0, 1), LC_Interval::hull(0, 1)};
    CHECK(curves->certifyIntersection(whole).outcome == Outcome::Unavailable);

    const RS_Vector origin{0, 0};
    const LC_CurveOffsetInternal::BezierBranches crossing{
        {{{{-1, 0}, {-2.0 / 3.0, 0}, {-1.0 / 3.0, 0}, origin}}},
        {{{origin, {1, 1}, {-1, -1}, {-1, 0}}}}};
    const auto intersecting = LC_CurveOffsetInternal::makePieceCurves(crossing, {1, -1});
    RS_Vector a, da, b, db;
    REQUIRE(intersecting->evaluate(0, .875, a, da));
    REQUIRE(intersecting->evaluate(1, .5, b, db));
    CHECK(a.distanceTo(b) < 1e-14);
    CHECK(intersecting->certifyIntersection(whole).outcome == Outcome::Unavailable);
    const LC_IntersectionDomain crossingBox{0, 1, LC_Interval::hull(.8, .95), LC_Interval::hull(.4, .6)};
    CHECK(intersecting->certifyIntersection(crossingBox).outcome == Outcome::Unavailable);
    const LC_IntersectionDomain tightCrossing{0, 1, LC_Interval::hull(.874999, .875001),
                                               LC_Interval::hull(.499999, .500001)};
    CHECK(intersecting->certifyIntersection(tightCrossing).outcome == Outcome::Unavailable);
    const LC_IntersectionDomain separatedBox{0, 1, LC_Interval::hull(.5, 1), LC_Interval::hull(0, .1)};
    CHECK(intersecting->certifyIntersection(separatedBox).outcome == Outcome::Excluded);
    const auto unjoined = LC_CurveOffsetInternal::makePieceCurves(crossing, {-1, -1});
    CHECK(unjoined->certifyIntersection(separatedBox).outcome == Outcome::Unavailable);
}

TEST_CASE("Restricted join proofs retain constructed second crossings", "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector origin{0, 0};
    for (const double x : {.125, 1.0, 16.0}) {
        for (const double y : {.125, 1.0, 128.0}) {
            for (const double end : {.125, 1.0, 4.0, 7.0}) {
                for (const int transform : {0, 1, 2, 3}) {
                    CAPTURE(x, y, end, transform);
                    LC_CurveOffsetInternal::BezierBranches branches{
                        {{{{-1, 0}, {-2.0 / 3.0, 0}, {-1.0 / 3.0, 0}, origin}}},
                        {{{origin, {x, y}, {-x, -y}, {-end, 0}}}}};
                    for (auto& branch : branches) {
                        for (auto& piece : branch) {
                            for (auto& point : piece) {
                                if (transform & 1) std::swap(point.x, point.y);
                                if (transform & 2) point.x = -point.x;
                            }
                        }
                    }
                    const auto curves = LC_CurveOffsetInternal::makePieceCurves(branches, {1, -1});
                    // At t=.5 the second curve is (-end/8, 0); the first spans [-1, 0].
                    const double firstParameter = 1.0 - end / 8.0;
                    RS_Vector a, da, b, db;
                    REQUIRE(curves->evaluate(0, firstParameter, a, da));
                    REQUIRE(curves->evaluate(1, .5, b, db));
                    CHECK(a.distanceTo(b) < 1e-12);
                    const LC_IntersectionDomain box{0, 1,
                        LC_Interval::hull(firstParameter - 1e-9, firstParameter + 1e-9),
                        LC_Interval::hull(.5 - 1e-9, .5 + 1e-9)};
                    CHECK(curves->certifyIntersection(box).outcome == Outcome::Unavailable);
                }
            }
        }
    }
}

TEST_CASE("Materialized join proof separates tiny relative displacement", "[curve-offset][topology][materialized]") {
    using Outcome = LC_AnalyticIntersectionCertificate::Outcome;
    const RS_Vector join{176.98003589195014, -55.555555555555564};
    const LC_CurveOffsetInternal::BezierBranches branches{
        {{{{176.98003790227219, -55.555559094779625},
           {176.98003590054191, -55.555555551367611},
           {176.98003589195017, -55.555555555555614}, join}}},
        {{{join, {176.98003589195011, -55.555555555555507},
           {176.98003589987286, -55.555555550208801},
           {176.98003383205318, -55.555552044953522}}}}};
    const auto curves = LC_CurveOffsetInternal::makePieceCurves(branches, {1, -1});
    const LC_IntersectionDomain box{0, 1,
        LC_Interval::hull(15.99931323528289795 - 15.0, 15.99931324273347855 - 15.0),
        LC_Interval::hull(0, 16.000030517578125 - 16.0)};
    const auto proof = curves->certifyIntersection(box);
    CHECK(proof.outcome == Outcome::Excluded);
    CHECK(proof.proof == LC_IntersectionProof::AnalyticExclusion);
    const LC_IntersectionDomain reversed{1, 0, box.parameterB, box.parameterA};
    CHECK(curves->certifyIntersection(reversed).outcome == Outcome::Excluded);
    for (const int transform : {0, 1, 2, 3}) {
        auto transformed = branches;
        for (auto& branch : transformed) {
            for (auto& piece : branch) {
                for (auto& point : piece) {
                    if (transform & 1) std::swap(point.x, point.y);
                    if (transform & 2) point.x = -point.x;
                    point.x *= 0x1p-20;
                    point.y *= 0x1p-20;
                }
            }
        }
        const auto mapped = LC_CurveOffsetInternal::makePieceCurves(transformed, {1, -1});
        CHECK(mapped->certifyIntersection(box).outcome == Outcome::Excluded);
    }
}

TEST_CASE("Materialized Bezier derivative bounds enclose high-precision values",
          "[curve-offset][topology][materialized][bounds]") {
    using High = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<256>>;
    const std::array<std::array<double, 4>, 5> controls{{
        {{0x1p54, 1.0, 0x1p54 + 4.0, -3.0}},
        {{1.0, 0x1p-54, -1.0, 0x1p-100}},
        {{0x1p-400, -0x1p-450, 0x1p-399, -0x1p-410}},
        {{1e150, -1e-150, -1e150, 1.0}},
        {{1e-150, 1e-145, -1e-145, 1e-149}}
    }};
    const std::array<std::pair<double, double>, 5> ranges{{
        {0.0, 0.0}, {.5, .5}, {.125, .125 + 0x1p-40}, {.001, .999}, {1.0, 1.0}
    }};
    REQUIRE(High(controls[0][1]) - High(controls[0][0]) != High(controls[0][1] - controls[0][0]));
    for (const auto& xs : controls) {
        for (const auto& ys : controls) {
            LC_CurveOffsetInternal::BezierBranches branches(1);
            std::array<RS_Vector, 4> piece;
            for (std::size_t i = 0; i < piece.size(); ++i) piece[i] = {xs[i], ys[i]};
            branches[0].push_back(piece);
            const auto curves = LC_CurveOffsetInternal::makePieceCurves(branches, {-1});
            for (const auto& range : ranges) {
                CAPTURE(xs, ys, range);
                LC_Interval x, y, dx, dy;
                REQUIRE(curves->bound(0, range.first, range.second, x, y, dx, dy));
                const High first(range.first), last(range.second);
                const std::array<High, 3> samples{{first, (first + last) / 2, last}};
                const auto derivative = [](const std::array<double, 4>& c, const High& t) -> High {
                    const High u = 1 - t;
                    return 3 * ((High(c[1]) - High(c[0])) * u * u +
                                2 * (High(c[2]) - High(c[1])) * t * u +
                                (High(c[3]) - High(c[2])) * t * t);
                };
                for (const High& t : samples) {
                    const High expectedX = derivative(xs, t);
                    const High expectedY = derivative(ys, t);
                    CHECK(High(dx.lo()) <= expectedX);
                    CHECK(High(dx.hi()) >= expectedX);
                    CHECK(High(dy.lo()) <= expectedY);
                    CHECK(High(dy.hi()) >= expectedY);
                }
            }
        }
    }
}

TEST_CASE("Materialized Bezier bounds reject invalid inputs",
          "[curve-offset][topology][materialized][bounds]") {
    LC_Interval x, y, dx, dy;
    const std::array<RS_Vector, 4> valid{{{0, 0}, {1, 2}, {2, 1}, {3, 0}}};
    LC_CurveOffsetInternal::BezierBranches branches{{valid}};
    const auto ordinary = LC_CurveOffsetInternal::makePieceCurves(branches, {-1});
    REQUIRE(ordinary->bound(0, 0, 1, x, y, dx, dy));
    CHECK_FALSE(ordinary->bound(1, 0, 1, x, y, dx, dy));
    CHECK_FALSE(ordinary->bound(0, .8, .2, x, y, dx, dy));
    CHECK_FALSE(ordinary->bound(0, -.1, .5, x, y, dx, dy));
    CHECK_FALSE(ordinary->bound(0, .5, 1.1, x, y, dx, dy));
    CHECK_FALSE(ordinary->bound(0, std::numeric_limits<double>::quiet_NaN(), 1, x, y, dx, dy));
    for (const double invalid : {std::numeric_limits<double>::quiet_NaN(),
                                 std::numeric_limits<double>::infinity(),
                                 -std::numeric_limits<double>::infinity()}) {
        for (std::size_t index = 0; index < valid.size(); ++index) {
            for (const bool useX : {false, true}) {
                CAPTURE(invalid, index, useX);
                auto damaged = valid;
                if (useX) damaged[index].x = invalid;
                else damaged[index].y = invalid;
                LC_CurveOffsetInternal::BezierBranches input{{damaged}};
                const auto curves = LC_CurveOffsetInternal::makePieceCurves(input, {-1});
                for (const auto& range : {std::pair{0.0, 0.0}, std::pair{0.0, 1.0}, std::pair{1.0, 1.0}})
                    CHECK_FALSE(curves->bound(0, range.first, range.second, x, y, dx, dy));
            }
        }
    }
}

TEST_CASE("Materialized cubic injectivity uses exact root constraints",
          "[curve-offset][topology][materialized][injectivity]") {
    using Rational = boost::multiprecision::cpp_rational;
    const std::array<RS_Vector, 4> cusp{{
        {4.1999999992000001, 0},
        {4.1999999991999992, -1.5028605106349777e-14},
        {4.2000011797215677, 1.7333987927651054e-07},
        {4.1999964308989668, 7.7517159554625625e-05}
    }};
    const auto exactCoefficients = [](const std::array<RS_Vector, 4>& piece, bool useX) {
        const auto value = [&](std::size_t i) { return Rational(useX ? piece[i].x : piece[i].y); };
        const Rational d0 = value(1) - value(0);
        const Rational d1 = value(2) - value(1);
        const Rational d2 = value(3) - value(2);
        return std::array<Rational, 3>{{3 * d0, 3 * (d1 - d0), d2 - 2 * d1 + d0}};
    };
    const auto x = exactCoefficients(cusp, true), y = exactCoefficients(cusp, false);
    const Rational denominator = x[1] * y[2] - y[1] * x[2];
    REQUIRE(denominator != 0);
    REQUIRE(x[2] != 0);
    const Rational sum = -(x[0] * y[2] - y[0] * x[2]) / denominator;
    const Rational product = sum * sum + (x[0] + x[1] * sum) / x[2];
    CHECK(product < 0); // Two parameters in [0, 1] cannot have this product.
    const auto cuspCurves = LC_CurveOffsetInternal::makePieceCurves({{cusp}}, {-1});
    CHECK(cuspCurves->certifyInjective(0, LC_Interval::hull(0, 1)).available);
    const std::array<RS_Vector, 4> otherEndpoint{{
        {-4.1999964308989668, 7.7517159554618686e-05},
        {-4.2000011797215677, 1.7333987926992402e-07},
        {-4.1999999991999992, -1.5024968573994213e-14},
        {-4.1999999992000001, -2.449293795499327e-25}
    }};
    auto reversedOther = otherEndpoint;
    std::reverse(reversedOther.begin(), reversedOther.end());
    const auto rx = exactCoefficients(reversedOther, true), ry = exactCoefficients(reversedOther, false);
    const Rational reversedDenominator = rx[1] * ry[2] - ry[1] * rx[2];
    REQUIRE(reversedDenominator != 0);
    REQUIRE(rx[2] != 0);
    const Rational reversedSum = -(rx[0] * ry[2] - ry[0] * rx[2]) / reversedDenominator;
    CHECK(reversedSum * reversedSum + (rx[0] + rx[1] * reversedSum) / rx[2] < 0);
    const auto otherCurves = LC_CurveOffsetInternal::makePieceCurves({{otherEndpoint}}, {-1});
    CHECK(otherCurves->certifyInjective(0, LC_Interval::hull(0, 1)).available);

    const std::array<RS_Vector, 4> crossing{{{0, 0}, {-13, -16}, {-26, -16}, {9, 0}}};
    constexpr std::array<double, 3> scales{{0x1p-12, 1.0, 0x1p12}};
    for (int scenario = 0; scenario < 72; ++scenario) {
        const int transform = scenario / 9;
        const double sx = scales[(scenario / 3) % 3], sy = scales[scenario % 3];
        CAPTURE(transform, sx, sy);
        auto piece = crossing;
        if (transform & 4) std::reverse(piece.begin(), piece.end());
        for (auto& point : piece) {
            if (transform & 1) std::swap(point.x, point.y);
            if (transform & 2) point.x = -point.x;
            point.x = point.x * sx + 0x1p20;
            point.y = point.y * sy - 0x1p20;
        }
        const auto curves = LC_CurveOffsetInternal::makePieceCurves({{piece}}, {-1});
        const auto exactPoint = [&](bool useX, const Rational& t) {
            const Rational u = 1 - t;
            const auto coordinate = [&](std::size_t i) { return Rational(useX ? piece[i].x : piece[i].y); };
            return Rational(coordinate(0) * u * u * u + 3 * coordinate(1) * u * u * t +
                            3 * coordinate(2) * u * t * t + coordinate(3) * t * t * t);
        };
        CHECK(exactPoint(true, Rational(1) / 4) == exactPoint(true, Rational(3) / 4));
        CHECK(exactPoint(false, Rational(1) / 4) == exactPoint(false, Rational(3) / 4));
        CHECK_FALSE(curves->certifyInjective(0, LC_Interval::hull(0, 1)).available);
        CHECK(curves->certifyInjective(0, LC_Interval::hull(0, .4)).available);
        CHECK(curves->certifyInjective(0, LC_Interval::hull(.6, 1)).available);
    }
    std::array<RS_Vector, 4> invalid{{{0, 0}, {1, 0}, {2, 0}, {3, 0}}};
    invalid[1].z = std::numeric_limits<double>::quiet_NaN();
    auto invalidCurves = LC_CurveOffsetInternal::makePieceCurves({{invalid}}, {-1});
    CHECK_FALSE(invalidCurves->certifyInjective(0, LC_Interval::hull(0, 1)).available);
    invalid[1].z = 0;
    invalid[1].valid = false;
    invalidCurves = LC_CurveOffsetInternal::makePieceCurves({{invalid}}, {-1});
    CHECK_FALSE(invalidCurves->certifyInjective(0, LC_Interval::hull(0, 1)).available);
}
