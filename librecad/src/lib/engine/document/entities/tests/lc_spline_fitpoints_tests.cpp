/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_Spline fit points: interpolation, refusals and fit tolerance under transforms.

#include "lc_spline_test_fixture.h"

// Regression: setFitPoints with num == p+1 (single Bezier patch) used to
// short-circuit before solving the interior system, leaving interior control
// points as RS_Vector(false) (which read back as (0,0)).
//
// Reproduces the bug seen in ~/doc/dwg/Pool_Detail.dwg where a degree-3
// scenario-2 spline with 4 fit points rendered with control-point list
// [(223.754,152.933), (0,0), (0,0), (221.427,150.761)].
TEST_CASE("RS_Spline::setFitPoints fills interior CPs for num == p+1",
          "[RS_Spline][regression][fitpoints]") {
  SECTION("Pool_Detail.dwg cubic, 4 fit points") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{223.754, 152.933},
                                  {221.937, 153.336},
                                  {221.244, 152.653},
                                  {221.427, 150.761}};
    spline.setFitPoints(fps);

    REQUIRE(spline.getNumberOfControlPoints() == 4);
    const auto &cps = spline.getData().controlPoints;

    // Endpoints: must equal the first/last fit points.
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));

    // Interior: must be valid (was the bug — left as RS_Vector(false))
    // and must lie within a reasonable bounding box of the fit points.
    for (size_t i = 1; i + 1 < cps.size(); ++i) {
      REQUIRE(cps[i].valid);
      REQUIRE(std::abs(cps[i].x) > 1.0); // definitely not (0, 0)
      REQUIRE(std::abs(cps[i].y) > 1.0);
    }

    // Spline must actually pass through every fit point.
    for (const auto &fp : fps) {
      const RS_Vector nearest = spline.getNearestPointOnEntity(fp, true);
      REQUIRE(compareVector(nearest, fp, 1e-3));
    }
  }

  SECTION("Quadratic, 3 fit points (num == p+1)") {
    RS_SplineData d(2, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}};
    REQUIRE(spline.trySetFitPoints(fps, false));

    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 3);
    REQUIRE(cps[1].valid);
    // Equal chord lengths place the middle fit sample at t=0.5. Solve the
    // quadratic Bezier equation independently for its only interior control.
    CHECK(compareVector(cps[1], RS_Vector(5.0, 20.0), 1e-12));
    CHECK(compareVector(spline.getPointAt(0.5), fps[1], 1e-12));
  }

  // Degenerate inputs: degree higher than num-1.  Without the
  // degree-clamping in setFitPoints, the basis-function loop indexes
  // A[row][idx-1] past sys=num-2 and corrupts memory / segfaults.
  SECTION("Cubic, 3 fit points (num == p) — degree clamped to 2") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}};
    REQUIRE(spline.trySetFitPoints(fps, false));

    // Degree must have been lowered so the spline is well-formed.
    REQUIRE(spline.getDegree() == 2);
    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 3);
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));
    REQUIRE(cps[1].valid);
    CHECK(compareVector(cps[1], RS_Vector(5.0, 20.0), 1e-12));
    CHECK(compareVector(spline.getPointAt(0.5), fps[1], 1e-12));
  }

  SECTION("Cubic, 2 fit points (num < p) — degree clamped to 1") {
    RS_SplineData d(3, false);
    RS_Spline spline(nullptr, d);

    std::vector<RS_Vector> fps = {{0.0, 0.0}, {10.0, 5.0}};
    spline.setFitPoints(fps);

    REQUIRE(spline.getDegree() == 1);
    const auto &cps = spline.getData().controlPoints;
    REQUIRE(cps.size() == 2);
    REQUIRE(compareVector(cps.front(), fps.front()));
    REQUIRE(compareVector(cps.back(), fps.back()));
  }

  SECTION("Two identical fit points produce a valid constant curve") {
    RS_Spline spline(nullptr, RS_SplineData{3, false});
    const RS_Vector point{7.0, -3.0};
    REQUIRE(spline.trySetFitPoints({point, point}, false));
    REQUIRE(spline.getDegree() == 1);
    REQUIRE(spline.validate());
    REQUIRE(spline.getData().controlPoints.size() == 2);
    CHECK(compareVector(spline.getData().controlPoints[0], point, 0.0));
    CHECK(compareVector(spline.getData().controlPoints[1], point, 0.0));
    CHECK(compareVector(spline.getPointAt(0.37), point, 1e-12));
    CHECK(spline.hasCurrentFitDefinition());
  }
}

TEST_CASE("RS_Spline::setFitPoints refuses singular interpolation atomically",
          "[RS_Spline][fitpoints][transaction]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  spline.setFitPoints({{0.0, 0.0}, {2.0, 4.0}, {5.0, 3.0}, {8.0, 0.0}});
  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  // The second-order centripetal term still assigns identical parameters to
  // the two repeated interior points, making the cubic interpolation matrix
  // singular. No part of this candidate may replace the live spline.
  CHECK_FALSE(spline.trySetFitPoints({{0.0, 0.0}, {1.0, 0.0}, {1.0, 0.0},
                                      {1.0, 0.0}, {2.0, 0.0}}));

  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }

}

TEST_CASE("RS_Spline fit-point budget accepts its boundary and refuses atomically",
          "[RS_Spline][fitpoints][budget]") {
  using Budget = RS_SplineFitBudget;
  CHECK(Budget::allows(Budget::MaxPointCount, Budget::MaxSystemSize));
  CHECK_FALSE(Budget::allows(Budget::MaxPointCount + 1, 1));
  CHECK_FALSE(Budget::allows(Budget::MaxPointCount,
                             Budget::MaxSystemSize + 1));
  CHECK_FALSE(Budget::allows(std::numeric_limits<size_t>::max(),
                             std::numeric_limits<size_t>::max()));

  std::vector<RS_Vector> boundaryPoints;
  boundaryPoints.reserve(Budget::MaxPointCount);
  for (size_t i = 0; i < Budget::MaxPointCount; ++i) {
    const double x = static_cast<double>(i);
    boundaryPoints.emplace_back(x, std::sin(x * 0.03));
  }

  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.trySetFitPoints(boundaryPoints));
  REQUIRE(spline.validate());
  CHECK(spline.getData().fitPoints.size() == Budget::MaxPointCount);
  CHECK(spline.getData().controlPoints.size() == Budget::MaxPointCount);
  REQUIRE(spline.count() > 0);

  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  auto oversizedPoints = boundaryPoints;
  oversizedPoints.emplace_back(static_cast<double>(Budget::MaxPointCount),
                               std::sin(Budget::MaxPointCount * 0.03));
  CHECK_FALSE(spline.trySetFitPoints(oversizedPoints));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }

  RS_Spline tangentSpline{nullptr, RS_SplineData{3, false}};
  REQUIRE(tangentSpline.setFitPointsWithTangents(
      boundaryPoints, {1.0, 0.0}, {1.0, 0.0}));
  REQUIRE(tangentSpline.validate());
  CHECK(tangentSpline.getData().fitPoints.size() == Budget::MaxPointCount);
  const RS_SplineData tangentBefore = tangentSpline.getData();
  const RS_Vector tangentMinBefore = tangentSpline.getMin();
  const RS_Vector tangentMaxBefore = tangentSpline.getMax();
  std::vector<const RS_Entity*> tangentChildrenBefore;
  for (int i = 0; i < tangentSpline.count(); ++i) {
    tangentChildrenBefore.push_back(tangentSpline.entityAt(i));
  }

  CHECK_FALSE(tangentSpline.setFitPointsWithTangents(
      oversizedPoints, {1.0, 0.0}, {1.0, 0.0}));
  CHECK(sameSplineDataBits(tangentSpline.getData(), tangentBefore));
  CHECK(samePointBits(tangentSpline.getMin(), tangentMinBefore));
  CHECK(samePointBits(tangentSpline.getMax(), tangentMaxBefore));
  REQUIRE(tangentSpline.count() ==
          static_cast<int>(tangentChildrenBefore.size()));
  for (int i = 0; i < tangentSpline.count(); ++i) {
    CHECK(tangentSpline.entityAt(i) ==
          tangentChildrenBefore[static_cast<size_t>(i)]);
  }
}

TEST_CASE("RS_Spline fit-point interpolation honors endpoint tangents",
          "[RS_Spline][fitpoints][tangents]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  const RS_Vector startTangent{2.0, 1.0};
  const RS_Vector endTangent{1.0, -3.0};

  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, startTangent, endTangent));
  REQUIRE(spline.validate());
  CHECK(spline.getData().fitTangentsConstrained);
  CHECK(spline.getData().fitStartTangent == startTangent);
  CHECK(spline.getData().fitEndTangent == endTangent);
  CHECK(spline.getData().fitPoints == fitPoints);

  LC_CurveJet startJet;
  LC_CurveJet endJet;
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(compareVector(startJet.point, fitPoints.front(), 1e-9));
  CHECK(compareVector(endJet.point, fitPoints.back(), 1e-9));
  CHECK(compareVector(startJet.first, startTangent / startTangent.magnitude(),
                      1e-8));
  CHECK(compareVector(endJet.first, endTangent / endTangent.magnitude(), 1e-8));
  for (const RS_Vector &fitPoint : fitPoints) {
    CHECK(compareVector(spline.getNearestPointOnEntity(fitPoint, true), fitPoint,
                        1e-7));
  }
}

TEST_CASE("RS_Spline validates constrained tangent metadata against its curve",
          "[RS_Spline][fitpoints][tangents][consistency]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, {2.0, 1.0}, {1.0, -3.0}));
  CHECK(spline.fitTangentsMatchCurve());

  RS_SplineData misplacedFit = spline.getData();
  misplacedFit.fitPoints[1].y += 1.0;
  RS_Spline badFit{nullptr, misplacedFit};
  CHECK_FALSE(badFit.fitTangentsMatchCurve());

  RS_SplineData opposingTangent = spline.getData();
  opposingTangent.fitStartTangent *= -1.0;
  RS_Spline badTangent{nullptr, opposingTangent};
  CHECK_FALSE(badTangent.fitTangentsMatchCurve());

  RS_SplineData rational = spline.getData();
  rational.weights[1] = 0.75;
  rational.weights[2] = 0.8;
  rational.fitPoints.clear();
  rational.fitTolerance = 1e-2;
  RS_Spline rationalCurve{nullptr, rational};
  for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
    LC_CurveJet jet;
    REQUIRE(rationalCurve.tryEvaluateJet(parameter,
                                         parameter == 1.0
                                             ? LC_CurveEvaluationSide::Left
                                             : LC_CurveEvaluationSide::Right,
                                         jet));
    rational.fitPoints.push_back(jet.point);
  }
  rational.fitStartTangent = rational.controlPoints[1] - rational.controlPoints[0];
  rational.fitEndTangent = rational.controlPoints.back() -
                           rational.controlPoints[rational.controlPoints.size() - 2];
  RS_Spline consistentRational{nullptr, rational};
  CHECK(consistentRational.validate());
  LC_CurveJet rationalStartJet;
  LC_CurveJet rationalEndJet;
  REQUIRE(consistentRational.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                            rationalStartJet));
  REQUIRE(consistentRational.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left,
                                           rationalEndJet));
  CHECK((rationalStartJet.first / rationalStartJet.first.magnitude()) ==
        (rational.fitStartTangent / rational.fitStartTangent.magnitude()));
  CHECK((rationalEndJet.first / rationalEndJet.first.magnitude()) ==
        (rational.fitEndTangent / rational.fitEndTangent.magnitude()));
  double maxFitResidual = 0.0;
  for (const auto& point : rational.fitPoints) {
    maxFitResidual = std::max(maxFitResidual,
        consistentRational.getNearestPointOnEntity(point, true).distanceTo(point));
  }
  INFO("rational fit residual=" << maxFitResidual);
  CHECK(maxFitResidual <= rational.fitTolerance);
  CHECK(consistentRational.fitTangentsMatchCurve());

  rational.fitEndTangent *= -1.0;
  RS_Spline inconsistentRational{nullptr, rational};
  CHECK_FALSE(inconsistentRational.fitTangentsMatchCurve());

  rational.fitEndTangent *= -1.0;
  rational.weights[2] = std::numeric_limits<double>::quiet_NaN();
  RS_Spline invalidWeight{nullptr, rational};
  CHECK_FALSE(invalidWeight.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent metadata verification respects the fit-point budget",
          "[RS_Spline][fitpoints][tangents][budget]") {
  using Budget = RS_SplineFitBudget;
  RS_SplineData boundary{1, false};
  boundary.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  boundary.knotslist = {0.0, 0.0, 1.0, 1.0};
  boundary.weights = {1.0, 1.0};
  boundary.fitPoints.reserve(Budget::MaxPointCount);
  for (std::size_t index = 0; index < Budget::MaxPointCount; ++index) {
    boundary.fitPoints.emplace_back(
        4.0 * static_cast<double>(index) /
            static_cast<double>(Budget::MaxPointCount - 1),
        0.0);
  }
  boundary.fitTangentsConstrained = true;
  boundary.fitTolerance = 1e-12;
  boundary.fitStartTangent = {1.0, 0.0};
  boundary.fitEndTangent = {1.0, 0.0};

  RS_Spline accepted{nullptr, boundary};
  REQUIRE(accepted.validate());
  CHECK(accepted.fitTangentsMatchCurve());

  RS_SplineData oversized = boundary;
  oversized.fitPoints.emplace_back(2.0, 0.0);
  REQUIRE(oversized.fitPoints.size() == Budget::MaxPointCount + 1);
  RS_Spline refused{nullptr, oversized};
  REQUIRE(refused.validate());
  const auto geometryBefore = RS_Spline::geometryFingerprint(refused.getData());
  const auto countBefore = refused.count();
  CHECK_FALSE(refused.fitTangentsMatchCurve());
  CHECK(RS_Spline::geometryFingerprint(refused.getData()) == geometryBefore);
  CHECK(refused.count() == countBefore);
  CHECK(sameSplineDataBits(refused.getData(), oversized));
}

TEST_CASE("RS_Spline tangent verification is independent of display children",
          "[RS_Spline][fitpoints][tangents][budget][display]") {
  struct RestoreDebugLevel {
    RS_Debug::RS_DebugLevel level;
    ~RestoreDebugLevel() { RS_DEBUG->setLevel(level); }
  } restoreDebugLevel{RS_DEBUG->getLevel()};
  RS_DEBUG->setLevel(RS_Debug::D_WARNING);
  RS_SplineData data{1, false};
  data.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.knotslist = {0.0, 0.0, 1.0, 1.0};
  data.weights = {1.0, 1.0};
  data.fitPoints.assign(RS_SplineFitBudget::MaxPointCount, {2.0, 0.0});
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-12;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  RS_Spline spline{nullptr, data};
  spline.setAutoUpdateBorders(false);
  spline.clear();
  constexpr std::size_t displayLimit = 4096;
  for (std::size_t i = 0; i < displayLimit; ++i) {
    spline.addEntity(new RS_Line(&spline, {0.0, 0.0}, {4.0, 0.0}));
  }
  REQUIRE(spline.count() == displayLimit);
  REQUIRE(spline.validate());
  CHECK(spline.fitTangentsMatchCurve());

  spline.addEntity(new RS_Line(&spline, {0.0, 0.0}, {4.0, 0.0}));
  REQUIRE(spline.count() == displayLimit + 1);
  const auto before = spline.getData();
  const auto minBefore = spline.getMin();
  const auto maxBefore = spline.getMax();
  const auto* firstBefore = spline.entityAt(0);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == displayLimit + 1);
  CHECK(spline.entityAt(0) == firstBefore);
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));

  spline.clear();
  spline.addEntity(new RS_Spline(&spline, data));
  REQUIRE(spline.count() == 1);
  const auto* nestedBefore = spline.entityAt(0);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == 1);
  CHECK(spline.entityAt(0) == nestedBefore);
  CHECK(sameSplineDataBits(spline.getData(), before));

  spline.clear();
  auto* hiddenLine = new RS_Line(&spline, {0.0, 9.0}, {4.0, 9.0});
  spline.addEntity(hiddenLine);
  hiddenLine->setVisible(false);
  hiddenLine->setFlag(RS2::FlagDeleted);
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.count() == 1);
  CHECK(spline.entityAt(0) == hiddenLine);
  spline.clear();
  CHECK(spline.fitTangentsMatchCurve());
  spline.setVisible(false);
  CHECK(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent verification rejects nonfinite interior knots",
          "[RS_Spline][fitpoints][tangents][budget][knots]") {
  RS_SplineData data{1, false};
  data.knotslist.push_back(0.0);
  for (int i = 0; i < 16; ++i) {
    data.controlPoints.emplace_back(i, 0.0);
    data.knotslist.push_back(i);
  }
  data.knotslist.push_back(15.0);
  data.weights.assign(data.controlPoints.size(), 1.0);
  data.fitPoints = {{0.0, 0.0}, {15.0, 0.0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-10;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  const double invalidValues[] = {std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity(),
                                  -std::numeric_limits<double>::infinity()};
  for (const double invalid : invalidValues) {
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());
    // The cached display remains from the finite spline. Neither it nor the
    // endpoint jets can certify a mutated interior knot vector.
    spline.getData().knotslist[7] = invalid;
    const auto before = spline.getData();
    const auto minBefore = spline.getMin();
    const auto maxBefore = spline.getMax();
    const auto childCount = spline.count();
    const auto* firstChild = spline.entityAt(0);
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(samePointBits(spline.getMin(), minBefore));
    CHECK(samePointBits(spline.getMax(), maxBefore));
    CHECK(spline.count() == childCount);
    CHECK(spline.entityAt(0) == firstChild);
  }
}

TEST_CASE("RS_Spline tangent verification refuses malformed knot and weight counts",
          "[RS_Spline][fitpoints][tangents][budget][shape]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.knotslist = {0.0, 0.0, 1.0, 1.0};
  data.weights = {1.0, 1.0};
  data.fitPoints = {{0.0, 0.0}, {4.0, 0.0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-10;
  data.fitStartTangent = {1.0, 0.0};
  data.fitEndTangent = {1.0, 0.0};

  for (const int mutation : {0, 1, 2, 3}) {
    INFO("mutation=" << mutation);
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    REQUIRE(spline.fitTangentsMatchCurve());
    // Alter data directly so the original display lines and bounds remain.
    if (mutation == 0) spline.getData().knotslist.clear();
    if (mutation == 1) spline.getData().knotslist.resize(65536, 1.0);
    if (mutation == 2) spline.getData().weights.clear();
    if (mutation == 3) spline.getData().weights.resize(65536, 1.0);
    const auto before = spline.getData();
    const auto minBefore = spline.getMin();
    const auto maxBefore = spline.getMax();
    const auto childCount = spline.count();
    const auto* firstChild = spline.entityAt(0);
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(samePointBits(spline.getMin(), minBefore));
    CHECK(samePointBits(spline.getMax(), maxBefore));
    CHECK(spline.count() == childCount);
    CHECK(spline.entityAt(0) == firstChild);
  }
}

TEST_CASE("RS_Spline validates rational quadratic tangent metadata",
          "[RS_Spline][fitpoints][tangents][rational][quadratic]") {
  RS_SplineData data{2, false};
  data.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
  data.knotslist = {0, 0, 0, 1, 1, 1};
  data.weights = {1.0, 0.7, 1.0};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-2;
  data.fitStartTangent = {2, 3};
  data.fitEndTangent = {3, -3};
  RS_Spline evaluator{nullptr, data};
  for (const double parameter : {0.0, 0.2, 0.5, 0.8, 1.0}) {
    LC_CurveJet jet;
    REQUIRE(evaluator.tryEvaluateJet(parameter,
        parameter == 1.0 ? LC_CurveEvaluationSide::Left
                         : LC_CurveEvaluationSide::Right, jet));
    data.fitPoints.push_back(jet.point);
  }

  RS_Spline matched{nullptr, data};
  CHECK(matched.validate());
  CHECK(matched.fitTangentsMatchCurve());
  data.fitEndTangent *= -1.0;
  RS_Spline opposing{nullptr, data};
  CHECK_FALSE(opposing.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline validates degree-one tangent metadata",
          "[RS_Spline][fitpoints][tangents][linear]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0, 0}, {4, 0}};
  data.knotslist = {0, 0, 1, 1};
  data.weights = {1.0, 0.5};
  data.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-8;
  data.fitStartTangent = {1, 0};
  data.fitEndTangent = {3, 0};

  RS_Spline matched{nullptr, data};
  CHECK(matched.validate());
  CHECK(matched.fitTangentsMatchCurve());

  data.fitEndTangent = {-1, 0};
  RS_Spline opposing{nullptr, data};
  CHECK_FALSE(opposing.fitTangentsMatchCurve());

  data.fitEndTangent = {1, 0};
  data.fitPoints[1].y = 1e-3;
  RS_Spline misplacedFit{nullptr, data};
  CHECK_FALSE(misplacedFit.fitTangentsMatchCurve());

  data = RS_SplineData{1, false};
  data.controlPoints = {{0, 0}, {4, 2}};
  data.knotslist = {0, 0, 1, 1};
  data.weights = {1.0, 0.5};
  data.fitPoints = {{0, 0}, {4, 2}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-8;
  data.fitStartTangent = {2, 1};
  RS_Spline oneEnded{nullptr, data};
  REQUIRE(oneEnded.fitTangentsMatchCurve());

  oneEnded.rotate({0, 0}, 0.37);
  oneEnded.scale({0, 0}, {2.0, 0.5});
  CHECK(oneEnded.fitTangentsMatchCurve());
  oneEnded.revertDirection();
  CHECK(oneEnded.fitTangentsMatchCurve());
  CHECK(oneEnded.getData().fitStartTangent.magnitude() == 0.0);
  CHECK(oneEnded.getData().fitEndTangent.x < 0.0);
}

TEST_CASE("RS_Spline fit interpolation uses a natural unconstrained end",
          "[RS_Spline][fitpoints][tangents]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  for (const bool constrainStart : {true, false}) {
    const RS_Vector requested{2.0, -1.0};
    const RS_Vector absent{0.0, 0.0};
    const RS_Vector start = constrainStart ? requested : absent;
    const RS_Vector end = constrainStart ? absent : requested;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents(fitPoints, start, end));
    REQUIRE(spline.validate());
    CHECK(spline.getData().fitTangentsConstrained);
    CHECK(spline.getData().fitStartTangent == start);
    CHECK(spline.getData().fitEndTangent == end);

    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                  startJet));
    REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
    const RS_Vector unit = requested / requested.magnitude();
    if (constrainStart) {
      CHECK(compareVector(startJet.first, unit, 1e-8));
      CHECK(endJet.second.magnitude() < 1e-8);
    } else {
      CHECK(startJet.second.magnitude() < 1e-8);
      CHECK(compareVector(endJet.first, unit, 1e-8));
    }
    for (const RS_Vector &fitPoint : fitPoints) {
      CHECK(compareVector(spline.getNearestPointOnEntity(fitPoint, true),
                          fitPoint, 1e-7));
    }
  }

  for (const bool constrainStart : {true, false}) {
    const RS_Vector requested{0.0, 3.0};
    const RS_Vector absent{0.0, 0.0};
    const RS_Vector start = constrainStart ? requested : absent;
    const RS_Vector end = constrainStart ? absent : requested;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents({{0.0, 0.0}, {4.0, 2.0}}, start, end));
    REQUIRE(spline.validate());
    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
    const RS_Vector unit = requested / requested.magnitude();
    if (constrainStart) {
      CHECK(compareVector(startJet.first, unit, 1e-8));
      CHECK(endJet.second.magnitude() < 1e-8);
    } else {
      CHECK(startJet.second.magnitude() < 1e-8);
      CHECK(compareVector(endJet.first, unit, 1e-8));
    }
  }
}

TEST_CASE("RS_Spline constrained fit directions survive transforms and reversal",
          "[RS_Spline][fitpoints][tangents][transform]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {2.0, 3.0}, {6.0, 4.0}, {9.0, 0.0}};
  const RS_Vector requestedStart{2.0, -1.0};
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.setFitPointsWithTangents(fitPoints, requestedStart, {0.0, 0.0}));

  constexpr double angle = 0.37;
  RS_Vector expectedTangent = requestedStart;
  expectedTangent.rotate({std::cos(angle), std::sin(angle)});
  spline.rotate({0.0, 0.0}, angle);
  expectedTangent = {2.0 * expectedTangent.x, 3.0 * expectedTangent.y};
  spline.scale({0.0, 0.0}, {2.0, 3.0});

  LC_CurveJet startJet;
  LC_CurveJet endJet;
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(compareVector(startJet.first / startJet.first.magnitude(),
                      expectedTangent / expectedTangent.magnitude(), 1e-8));
  CHECK(endJet.second.magnitude() < 1e-7);
  CHECK(spline.getData().fitStartTangent.distanceTo(expectedTangent) < 1e-12);
  CHECK(spline.getData().fitEndTangent.magnitude() == 0.0);
  for (const auto& point : spline.getData().fitPoints)
    CHECK(compareVector(spline.getNearestPointOnEntity(point, true), point, 1e-7));

  spline.revertDirection();
  REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
  REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left, endJet));
  CHECK(startJet.second.magnitude() < 1e-7);
  CHECK(compareVector(endJet.first / endJet.first.magnitude(),
                      -expectedTangent / expectedTangent.magnitude(), 1e-8));
  CHECK(spline.getData().fitStartTangent.magnitude() == 0.0);
  CHECK(spline.getData().fitEndTangent.distanceTo(-expectedTangent) < 1e-12);
  const RS_Vector transformedLast = fitPoints.back().rotated({std::cos(angle), std::sin(angle)});
  CHECK(spline.getData().fitPoints.front().distanceTo(
            RS_Vector{2.0 * transformedLast.x, 3.0 * transformedLast.y}) < 1e-7);
}

TEST_CASE("RS_Spline tangent interpolation is stable at large coordinates and short spans",
          "[RS_Spline][fitpoints][tangents][conditioning]") {
  const std::vector<RS_Vector> fitPoints = {
      {0.0, 0.0}, {1.0e-6, 2.0e-6}, {2.0, 1.0}, {4.0, 0.0}};
  const RS_Vector offset{1.0e8, -1.0e8};
  std::vector<RS_Vector> translatedFitPoints;
  for (const auto& point : fitPoints) translatedFitPoints.push_back(point + offset);

  RS_Spline local{nullptr, RS_SplineData{3, false}};
  RS_Spline translated{nullptr, RS_SplineData{3, false}};
  REQUIRE(local.setFitPointsWithTangents(fitPoints, {1.0, 0.25}, {0.0, 0.0}));
  REQUIRE(translated.setFitPointsWithTangents(translatedFitPoints, {1.0, 0.25}, {0.0, 0.0}));
  REQUIRE(local.validate());
  REQUIRE(translated.validate());
  REQUIRE(local.getData().controlPoints.size() == translated.getData().controlPoints.size());
  for (std::size_t i = 0; i < local.getData().controlPoints.size(); ++i) {
    CHECK((translated.getData().controlPoints[i] - local.getData().controlPoints[i])
              .distanceTo(offset) < 1e-4);
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation preserves a tiny local curve at a high origin",
          "[RS_Spline][fitpoints][conditioning]") {
  const std::vector<RS_Vector> localFitPoints{{0.0, 0.0}, {-36.0, -124.0},
                                               {2.0, 132.0}};
  const RS_Vector origin{1.0e16, -1.0e16};
  std::vector<RS_Vector> translatedFitPoints;
  for (const RS_Vector& point : localFitPoints) {
    translatedFitPoints.push_back(point + origin);
  }

  RS_Spline local{nullptr, RS_SplineData{3, false}};
  RS_Spline translated{nullptr, RS_SplineData{3, false}};
  REQUIRE(local.trySetFitPoints(localFitPoints, false));
  REQUIRE(translated.trySetFitPoints(translatedFitPoints, false));
  REQUIRE(local.getDegree() == 2);
  REQUIRE(translated.getDegree() == 2);
  REQUIRE(local.getData().controlPoints.size() == 3);
  REQUIRE(translated.getData().controlPoints.size() == 3);

  // Three fit points produce one quadratic Bezier span. With chord-length
  // parameters, the middle fit point must lie on that span at t = d0 / (d0+d1).
  const double firstChord = localFitPoints[0].distanceTo(localFitPoints[1]);
  const double secondChord = localFitPoints[1].distanceTo(localFitPoints[2]);
  const double parameter = firstChord / (firstChord + secondChord);
  const auto quadraticBezierAt = [parameter](const RS_SplineData& data,
                                              const RS_Vector& localOrigin) {
    const double remaining = 1.0 - parameter;
    return (data.controlPoints[0] - localOrigin) * (remaining * remaining) +
           (data.controlPoints[1] - localOrigin) *
               (2.0 * remaining * parameter) +
           (data.controlPoints[2] - localOrigin) *
               (parameter * parameter) +
           localOrigin;
  };

  const RS_Vector localCurvePoint =
      quadraticBezierAt(local.getData(), RS_Vector{0.0, 0.0});
  const RS_Vector translatedCurvePoint =
      quadraticBezierAt(translated.getData(), origin);
  CAPTURE(parameter, localCurvePoint.x, localCurvePoint.y,
          translatedCurvePoint.x, translatedCurvePoint.y,
          translatedFitPoints[1].x, translatedFitPoints[1].y);
  CHECK(localCurvePoint.distanceTo(localFitPoints[1]) < 1e-12);
  CHECK(translatedCurvePoint.distanceTo(translatedFitPoints[1]) < 1.5);
  for (std::size_t i = 0; i < local.getData().controlPoints.size(); ++i) {
    CHECK((translated.getData().controlPoints[i] - origin)
              .distanceTo(local.getData().controlPoints[i]) < 2.0);
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation matches fractional chord parameters across scales",
          "[RS_Spline][fitpoints][conditioning][fractional]") {
  const std::vector<RS_Vector> baseFitPoints{{0.0, 0.0}, {2.0, 0.0},
                                              {4.0, 0.001}, {6.0, 0.003}};
  std::vector<double> parameters{0.0};
  for (size_t i = 1; i < baseFitPoints.size(); ++i) {
    double step = std::sqrt(baseFitPoints[i].distanceTo(baseFitPoints[i - 1]));
    if (i >= 2) {
      const double secondDifference =
          ((baseFitPoints[i] - baseFitPoints[i - 1]) -
           (baseFitPoints[i - 1] - baseFitPoints[i - 2]))
              .magnitude();
      if (secondDifference > 0.0) {
        step += 2.9 * std::sqrt(secondDifference);
      }
    }
    parameters.push_back(parameters.back() + step);
  }
  const double parameterTotal = parameters.back();
  for (double& parameter : parameters) {
    parameter /= parameterTotal;
  }
  const double t1 = parameters[1];
  const double t2 = parameters[2];

  // Independent cubic Bezier inversion: the 4 fit points define one span,
  // and the two internal control points follow from a 2x2 linear system.
  const auto coefficients = [](const double t) {
    const double s = 1.0 - t;
    return std::pair{3.0 * s * s * t, 3.0 * s * t * t};
  };
  const auto [a1, b1] = coefficients(t1);
  const auto [a2, b2] = coefficients(t2);
  const auto residual = [&baseFitPoints](const double t,
                                         const RS_Vector& fitPoint) {
    const double s = 1.0 - t;
    return fitPoint - baseFitPoints.front() * (s * s * s) -
           baseFitPoints.back() * (t * t * t);
  };
  const RS_Vector r1 = residual(t1, baseFitPoints[1]);
  const RS_Vector r2 = residual(t2, baseFitPoints[2]);
  const double determinant = a1 * b2 - a2 * b1;
  REQUIRE(std::abs(determinant) > 0.01);
  const RS_Vector expectedC1 = (r1 * b2 - r2 * b1) / determinant;
  const RS_Vector expectedC2 = (r2 * a1 - r1 * a2) / determinant;

  for (const double scale : {1.0e-9, 1.0, 1.0e9}) {
    CAPTURE(scale, t1, t2, expectedC1.x, expectedC1.y,
            expectedC2.x, expectedC2.y);
    std::vector<RS_Vector> fitPoints;
    for (const RS_Vector& point : baseFitPoints) {
      fitPoints.push_back(point * scale);
    }

    RS_Spline spline(nullptr, RS_SplineData{3, false});
    REQUIRE(spline.trySetFitPoints(fitPoints, true));
    REQUIRE(spline.getDegree() == 3);
    REQUIRE(spline.getData().controlPoints.size() == 4);
    const double tolerance =
        128.0 * std::numeric_limits<double>::epsilon() * scale;
    CHECK((spline.getData().controlPoints[1] - expectedC1 * scale)
              .magnitude() <= tolerance);
    CHECK((spline.getData().controlPoints[2] - expectedC2 * scale)
              .magnitude() <= tolerance);
    for (size_t i = 0; i < fitPoints.size(); ++i) {
      const double parameter = i == 0 ? 0.0 : i == 1 ? t1 : i == 2 ? t2 : 1.0;
      CHECK((spline.getPointAt(parameter) - fitPoints[i]).magnitude() <=
            tolerance);
    }
  }
}

TEST_CASE("RS_Spline ordinary fit interpolation refuses nonfinite and overflowing inputs atomically",
          "[RS_Spline][fitpoints][conditioning][transaction]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  REQUIRE(spline.trySetFitPoints(
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, 3.0}, {8.0, 0.0}}));
  const RS_SplineData before = spline.getData();
  const RS_Vector minBefore = spline.getMin();
  const RS_Vector maxBefore = spline.getMax();
  std::vector<const RS_Entity*> childrenBefore;
  for (int i = 0; i < spline.count(); ++i) {
    childrenBefore.push_back(spline.entityAt(i));
  }
  REQUIRE(spline.hasCurrentFitDefinition());

  CHECK_FALSE(spline.trySetFitPoints(
      {{0.0, 0.0},
       {std::numeric_limits<double>::infinity(), 1.0}}));
  CHECK_FALSE(spline.trySetFitPoints(
      {{std::numeric_limits<double>::max(), 0.0},
       {-std::numeric_limits<double>::max(), 1.0}}));

  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.hasCurrentFitDefinition());
  CHECK(samePointBits(spline.getMin(), minBefore));
  CHECK(samePointBits(spline.getMax(), maxBefore));
  REQUIRE(spline.count() == static_cast<int>(childrenBefore.size()));
  for (int i = 0; i < spline.count(); ++i) {
    CHECK(spline.entityAt(i) == childrenBefore[static_cast<size_t>(i)]);
  }
}

TEST_CASE("RS_Spline tangent interpolation covers representable short-span grid",
          "[RS_Spline][fitpoints][tangents][conditioning][matrix]") {
  for (const double firstSpan : {1.0e-4, 1.0e-6, 1.0e-8}) {
    for (const RS_Vector offset : {RS_Vector{0.0, 0.0},
                                   RS_Vector{1.0e8, -1.0e8}}) {
      CAPTURE(firstSpan, offset.x, offset.y);
      std::vector<RS_Vector> fitPoints{
          offset,
          offset + RS_Vector{firstSpan, firstSpan * 0.25},
          offset + RS_Vector{2.0, 1.0},
          offset + RS_Vector{4.0, 0.0}};
      REQUIRE(fitPoints.front().distanceTo(fitPoints[1]) > 0.0);

      RS_Spline spline{nullptr, RS_SplineData{3, false}};
      REQUIRE(spline.setFitPointsWithTangents(
          fitPoints, {1.0, 0.25}, {0.0, 0.0}));
      REQUIRE(spline.validate());
      LC_CurveJet startJet;
      LC_CurveJet endJet;
      REQUIRE(spline.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                    startJet));
      REQUIRE(spline.tryEvaluateJet(1.0, LC_CurveEvaluationSide::Left,
                                    endJet));
      const RS_Vector expectedDirection{1.0 / std::sqrt(1.0625),
                                        0.25 / std::sqrt(1.0625)};
      const RS_Vector actualDirection =
          startJet.first / startJet.first.magnitude();
      const double tangentHandle =
          spline.getData().controlPoints[1].distanceTo(
              spline.getData().controlPoints[0]);
      const double coordinateScale = std::max(
          {1.0, std::abs(offset.x), std::abs(offset.y)});
      const double directionTolerance = std::max(
          1e-7, 8.0 * std::numeric_limits<double>::epsilon() * coordinateScale /
                    tangentHandle);
      const double directionError = actualDirection.distanceTo(expectedDirection);
      CAPTURE(directionTolerance, directionError);
      CHECK(directionError <= directionTolerance);
      CHECK(endJet.second.magnitude() < 1e-6);
      for (const RS_Vector& fitPoint : fitPoints) {
        CHECK(spline.getNearestPointOnEntity(fitPoint, true)
                  .distanceTo(fitPoint) < 1e-5);
      }
    }
  }
}

TEST_CASE("RS_Spline tangent interpolation rejects unsupported inputs atomically",
          "[RS_Spline][fitpoints][tangents]") {
  RS_Spline spline{nullptr, RS_SplineData{3, false}};
  spline.setFitPoints({{0.0, 0.0}, {1.0, 2.0}, {3.0, 0.0}});
  const RS_SplineData before = spline.getData();

  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}}, {}, {}));
  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}}, {1.0e308, 1.0e308}, {}));
  CHECK(spline.getData().controlPoints == before.controlPoints);
  CHECK(spline.getData().knotslist == before.knotslist);
  CHECK(spline.getData().fitPoints == before.fitPoints);
  CHECK_FALSE(spline.getData().fitTangentsConstrained);

  CHECK_FALSE(spline.setFitPointsWithTangents(
      {{0.0, 0.0}, {1.0, 2.0}, {1.0, 2.0}}, {1.0, 0.0}, {0.0, 1.0}));
  CHECK(spline.getData().controlPoints == before.controlPoints);
  CHECK(spline.getData().knotslist == before.knotslist);
  CHECK(spline.getData().fitPoints == before.fitPoints);
}

TEST_CASE("Spline XY scaling transports fit tolerance without rebinding stale intent",
          "[RS_Spline][fitpoints][scale-tolerance]") {
    using Exact = boost::multiprecision::cpp_rational;
    const auto makeData = [] {
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.weights = {1, 1};
        data.knotslist = {0, 0, 1, 1};
        data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
        data.fitTolerance = .1;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1, 0};
        data.fitEndTangent = {1, 0};
        return data;
    };
    const auto checkOutward = [](double value, double factor, double result) {
        const Exact exact = Exact(value) * Exact(factor);
        REQUIRE(std::isfinite(result));
        REQUIRE(result > 0.0);
        CHECK(Exact(result) >= exact);
        CHECK(Exact(std::nextafter(result, 0.0)) < exact);
    };
    for (const bool stale : {false, true}) {
        for (const double xFactor : {10.0, -10.0}) {
            INFO("stale=" << stale << ", x factor=" << xFactor);
            RS_Spline spline(nullptr, makeData());
            REQUIRE(spline.validate());
            REQUIRE(spline.hasCurrentFitDefinition());
            REQUIRE(spline.fitTangentsMatchCurve());
            if (stale) {
                spline.getData().fitPoints[1].y = .06;
                REQUIRE_FALSE(spline.hasCurrentFitDefinition());
            }
            const auto before = spline.getData();
            REQUIRE(spline.tryScale({0, 0}, {xFactor, 10}));
            const auto& actual = spline.getData();
            CHECK(spline.hasCurrentFitDefinition() == !stale);
            checkOutward(before.fitTolerance, 10.0, actual.fitTolerance);
            CHECK(actual.controlPoints[1].x == 2 * xFactor);
            CHECK(actual.fitPoints[1].x == xFactor);
            CHECK(actual.fitPoints[1].y == before.fitPoints[1].y * 10.0);
            CHECK(actual.fitStartTangent.x == xFactor);
            CHECK(actual.fitEndTangent.x == xFactor);
            CHECK(spline.fitTangentsMatchCurve());
        }
    }
    SECTION("representable tiny scale") {
        RS_Spline spline(nullptr, makeData());
        spline.scale({0, 0}, {1e-100, 1e-100});
        CHECK(spline.hasCurrentFitDefinition());
        checkOutward(.1, 1e-100, spline.getData().fitTolerance);
        CHECK(spline.getData().controlPoints[1].x == 2e-100);
    }
    SECTION("unrepresentable tolerance refuses without publication") {
        for (const bool overflow : {false, true}) {
            auto data = makeData();
            data.fitTolerance = overflow ? std::numeric_limits<double>::max()
                                         : std::numeric_limits<double>::denorm_min();
            RS_Spline spline(nullptr, data);
            REQUIRE(spline.hasCurrentFitDefinition());
            const auto before = spline.getData();
            const auto low = spline.getMin(), high = spline.getMax();
            const auto count = spline.count();
            std::vector<const RS_Entity*> children(spline.begin(), spline.end());
            const double factor = overflow ? 2.0 : .25;
            CHECK_FALSE(spline.tryScale({0, 0}, {factor, factor}));
            spline.scale({0, 0}, {factor, factor});
            CHECK(sameSplineDataBits(spline.getData(), before));
            CHECK(spline.hasCurrentFitDefinition());
            CHECK(samePointBits(spline.getMin(), low));
            CHECK(samePointBits(spline.getMax(), high));
            CHECK(spline.count() == count);
            CHECK(std::vector<const RS_Entity*>(spline.begin(), spline.end()) == children);
        }
    }
    SECTION("inert or invalid tolerances retain legacy behavior") {
        for (const int kind : {0, 1, 2, 3, 4}) {
            auto data = makeData();
            if (kind == 0) { data.fitPoints.clear(); data.fitTangentsConstrained = false; }
            if (kind == 1) data.fitTolerance = 0.0;
            if (kind == 2) data.fitTolerance = -1.0;
            if (kind == 3) data.fitTolerance = std::numeric_limits<double>::quiet_NaN();
            if (kind == 4) data.fitTolerance = std::numeric_limits<double>::infinity();
            RS_Spline spline(nullptr, data);
            const auto before = spline.getData();
            spline.scale({0, 0}, {2, 2});
            CHECK(sameDoubleBits(spline.getData().fitTolerance, before.fitTolerance));
            CHECK(spline.getData().controlPoints[1].x == 4.0);
        }
    }
    SECTION("inverse scale cannot revive stale binding") {
        RS_Spline spline(nullptr, makeData());
        REQUIRE(spline.hasCurrentFitDefinition());
        const auto original = spline.getData();
        auto& stale = spline.getData();
        for (auto& p : stale.controlPoints) p.scale(.5);
        for (auto& p : stale.fitPoints) p.scale(.5);
        stale.fitStartTangent.scale(.5);
        stale.fitEndTangent.scale(.5);
        stale.fitTolerance *= .5;
        REQUIRE_FALSE(spline.hasCurrentFitDefinition());
        spline.scale({0, 0}, {2, 2});
        CHECK(sameSplineDataBits(spline.getData(), original));
        CHECK_FALSE(spline.hasCurrentFitDefinition());
    }
    SECTION("nonuniform scale uses its largest absolute XY factor") {
        for (const RS_Vector factor : {RS_Vector{2, 0.5}, RS_Vector{0.5, 10},
                                       RS_Vector{-0.5, -10}, RS_Vector{0, 2},
                                       RS_Vector{2, 0}, RS_Vector{0.5, 0}}) {
            INFO("factor=" << factor.x << ", " << factor.y);
            for (const bool stale : {false, true}) {
                RS_Spline spline(nullptr, makeData());
                if (stale) {
                    spline.getData().fitPoints[1].y = .06;
                    REQUIRE_FALSE(spline.hasCurrentFitDefinition());
                }
                const auto before = spline.getData();
                REQUIRE(spline.tryScale({0, 0}, factor));
                const auto& actual = spline.getData();
                CHECK(spline.hasCurrentFitDefinition() == !stale);
                checkOutward(before.fitTolerance,
                             std::max(std::abs(factor.x), std::abs(factor.y)),
                             actual.fitTolerance);
                CHECK(actual.controlPoints[1].x == 2 * factor.x);
                CHECK(actual.fitPoints[1].y == before.fitPoints[1].y * factor.y);
                CHECK(actual.fitStartTangent.x == factor.x);
                if (factor.x != 0 && factor.y != 0)
                    CHECK(spline.fitTangentsMatchCurve());
            }
        }
    }
    SECTION("nonuniform unrepresentable tolerance refuses without publication") {
        for (const bool overflow : {false, true}) {
            auto data = makeData();
            data.fitTolerance = overflow ? std::numeric_limits<double>::max() / 3.0
                                         : std::numeric_limits<double>::denorm_min();
            RS_Spline spline(nullptr, data);
            const auto before = spline.getData();
            const auto low = spline.getMin(), high = spline.getMax();
            const auto count = spline.count();
            std::vector<const RS_Entity*> children(spline.begin(), spline.end());
            const RS_Vector factor = overflow ? RS_Vector{2, 4} : RS_Vector{.25, .125};
            CHECK_FALSE(spline.tryScale({0, 0}, factor));
            CHECK(sameSplineDataBits(spline.getData(), before));
            CHECK(spline.hasCurrentFitDefinition());
            CHECK(samePointBits(spline.getMin(), low));
            CHECK(samePointBits(spline.getMax(), high));
            CHECK(spline.count() == count);
            CHECK(std::vector<const RS_Entity*>(spline.begin(), spline.end()) == children);
        }
    }
    SECTION("zero scale retains existing tolerance") {
        RS_Spline spline(nullptr, makeData());
        const auto tolerance = spline.getData().fitTolerance;
        spline.scale({0, 0}, {0, 0});
        CHECK(sameDoubleBits(spline.getData().fitTolerance, tolerance));
        CHECK(spline.getData().controlPoints[1].x == 0.0);
    }
    SECTION("identity preserves exact metadata") {
        RS_Spline spline(nullptr, makeData());
        const auto before = spline.getData();
        spline.scale({0, 0}, {1, 1});
        CHECK(sameSplineDataBits(spline.getData(), before));
        CHECK(spline.hasCurrentFitDefinition());
    }
}

TEST_CASE("Spline transforms cannot revive a stale fit binding",
          "[RS_Spline][fitpoints][transform-freshness]") {
    const auto makeOpenData = [] {
        RS_SplineData data{2, false};
        data.controlPoints = {{0, 1}, {2, 3}, {4, 5}};
        data.weights = {1, 2, 1};
        data.knotslist = {0, 0, 0, 1, 1, 1};
        data.fitPoints = {{1, 1}, {3, 3}};
        data.fitTolerance = 0.125;
        data.fitTangentsConstrained = true;
        data.fitStartTangent = {1, 2};
        data.fitEndTangent = {3, 4};
        data.savedOpenKnots = {0, 0, 0, 1, 1, 1};
        return data;
    };
    const auto exercise = [](const RS_SplineData& data, const auto& inverse,
                             const auto& transform, bool transportsTolerance = false) {
        for (const bool stale : {false, true}) {
            INFO("stale=" << stale);
            RS_Spline spline(nullptr, data);
            REQUIRE(spline.validate());
            REQUIRE(spline.hasCurrentFitDefinition());
            const RS_SplineData original = spline.getData();
            if (stale) {
                inverse(spline.getData());
                REQUIRE_FALSE(spline.hasCurrentFitDefinition());
            }
            transform(spline);
            if (stale) {
                RS_SplineData expected = original;
                if (transportsTolerance) {
                    CHECK(spline.getData().fitTolerance > original.fitTolerance);
                    expected.fitTolerance = spline.getData().fitTolerance;
                }
                CHECK(sameSplineDataBits(spline.getData(), expected));
                CHECK_FALSE(spline.hasCurrentFitDefinition());
            } else {
                CHECK(spline.hasCurrentFitDefinition());
            }
        }
    };
    const auto points = [](RS_SplineData& data, const auto& operation) {
        for (auto& point : data.controlPoints) operation(point);
        for (auto& point : data.fitPoints) operation(point);
    };
    const auto vectors = [&](RS_SplineData& data, const auto& operation) {
        points(data, operation);
        operation(data.fitStartTangent);
        operation(data.fitEndTangent);
    };
    const RS_SplineData open = makeOpenData();
    SECTION("move") {
        exercise(open, [&](RS_SplineData& data) {
            points(data, [](RS_Vector& point) { point -= RS_Vector{8, 4}; });
        }, [](RS_Spline& spline) { spline.move({8, 4}); });
    }
    SECTION("vector rotation") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { point.rotate(RS_Vector{0, -1}); });
        }, [](RS_Spline& spline) { spline.rotate({0, 0}, RS_Vector{0, 1}); });
    }
    SECTION("shear") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { point.shear(-0.5); });
        }, [](RS_Spline& spline) { spline.shear(0.5); }, true);
    }
    SECTION("mirror") {
        exercise(open, [&](RS_SplineData& data) {
            vectors(data, [](RS_Vector& point) { std::swap(point.x, point.y); });
        }, [](RS_Spline& spline) { spline.mirror({0, 0}, {1, 1}); });
    }
    const auto reverseData = [](RS_SplineData& data) {
        const auto reverseKnots = [](std::vector<double>& knots) {
            if (knots.empty()) return;
            const double sum = knots.front() + knots.back();
            std::reverse(knots.begin(), knots.end());
            for (double& knot : knots) knot = sum - knot;
        };
        std::reverse(data.controlPoints.begin(), data.controlPoints.end());
        std::reverse(data.weights.begin(), data.weights.end());
        std::reverse(data.fitPoints.begin(), data.fitPoints.end());
        std::swap(data.fitStartTangent, data.fitEndTangent);
        data.fitStartTangent *= -1.0;
        data.fitEndTangent *= -1.0;
        reverseKnots(data.knotslist);
        reverseKnots(data.savedOpenKnots);
    };
    SECTION("reverse open") {
        exercise(open, reverseData, [](RS_Spline& spline) { spline.revertDirection(); });
    }
    SECTION("reverse wrapped") {
        RS_SplineData wrapped = makeCanonicalWrappedData();
        wrapped.fitPoints = {{1, 1}, {2, 3}, {4, 5}};
        wrapped.fitTangentsConstrained = true;
        wrapped.fitStartTangent = {1, 2};
        wrapped.fitEndTangent = {3, 4};
        wrapped.savedOpenKnots = {0, 0, 0, 1, 1, 1};
        exercise(wrapped, reverseData, [](RS_Spline& spline) { spline.revertDirection(); });
    }
}

TEST_CASE("RS_Spline tangent verification detects a stale display after direct net mutation",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{3, false};
  data.controlPoints = {{0,0}, {1,0}, {2,0}, {3,0}, {4,0}, {5,0}};
  data.knotslist = {0,0,0,0, 1.0/3.0,2.0/3.0, 1,1,1,1};
  data.weights = {1,1,1,1,1,1};
  data.fitPoints = {{0,0}, {2.5,0}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  REQUIRE(spline.fitTangentsMatchCurve());
  REQUIRE(spline.count() > 0);
  const auto* firstChild = spline.entityAt(0);
  spline.getData().controlPoints[2].y = 10;
  LC_CurveJet jet;
  REQUIRE(spline.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
  REQUIRE(jet.point.y > 1.0);
  CHECK(spline.entityAt(0) == firstChild);
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline tangent verification ignores an injected display line",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {5,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = {{0,0}, {2.5,10}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  REQUIRE_FALSE(spline.fitTangentsMatchCurve());
  spline.addEntity(new RS_Line(&spline, {2,10}, {3,10}));
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline validates a current fit with a stale display",
          "[RS_Spline][fitpoints][tangents][stale-display]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {5,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = {{0,0}, {2.5,0}, {5,0}};
  data.fitTangentsConstrained = true;
  data.fitTolerance = 1e-4;
  data.fitStartTangent = {1,0};
  data.fitEndTangent = {1,0};
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.fitTangentsMatchCurve());
  REQUIRE(spline.count() > 0);
  const auto* child = spline.entityAt(0);
  for (auto& point : spline.getData().controlPoints) point.y = 2;
  for (auto& point : spline.getData().fitPoints) point.y = 2;
  CHECK(spline.fitTangentsMatchCurve());
  CHECK(spline.entityAt(0) == child);
}

TEST_CASE("RS_Spline fit verification uses the curve rather than display snap semantics",
          "[RS_Spline][fitpoints][tangents][stale-display][segment-semantics]") {
  const auto makeData = [](double length, double tolerance) {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {length,0}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{0,0}, {length,0}};
    data.fitTangentsConstrained = true;
    data.fitTolerance = tolerance;
    data.fitStartTangent = {1,0};
    data.fitEndTangent = {1,0};
    return data;
  };
  SECTION("projection beyond the endpoint cannot establish a curve match") {
    RS_Spline spline{nullptr, makeData(5.0, 1e-14)};
    REQUIRE(spline.count() > 0);
    const auto* line = dynamic_cast<const RS_Line*>(spline.entityAt(0));
    REQUIRE(line);
    const double segmentLength = line->getStartpoint().distanceTo(line->getEndpoint());
    const double offset = segmentLength * RS_TOLERANCE * 0.5;
    REQUIRE(offset > 128.0 * std::numeric_limits<double>::epsilon() * 5.0);
    const RS_Vector probe{-offset, 0};
    CHECK(line->getNearestPointOnEntity(probe, true).distanceTo(probe) < offset * 0.01);
    spline.getData().fitPoints.front() = probe;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("very short curves do not inherit the display midpoint fallback") {
    RS_Spline spline{nullptr, makeData(1e-9, 1e-13)};
    REQUIRE(spline.count() > 0);
    const auto* line = dynamic_cast<const RS_Line*>(spline.entityAt(0));
    REQUIRE(line);
    REQUIRE(line->getStartpoint().distanceTo(line->getEndpoint()) < std::sqrt(RS_TOLERANCE2));
    CHECK(line->getNearestPointOnEntity({0,0}, true).x == Approx(line->getMiddlePoint().x));
    CHECK(spline.fitTangentsMatchCurve());
  }
}

TEST_CASE("RS_Spline fit verification rejects a chord-only hit and accepts curve points",
          "[RS_Spline][fitpoints][tangents][certificate]") {
  RS_SplineData data{3, false};
  data.controlPoints = {{0,0}, {0.25,0.5}, {0.75,0.5}, {1,0}};
  data.knotslist = {0,0,0,0,1,1,1,1};
  data.weights = {1,1,1,1};
  data.fitPoints = {{0,0}, {1583.0/131072.0, 93.0/4096.0}, {1,0}};
  data.fitTangentsConstrained = true;
  data.fitStartTangent = {1,2};
  data.fitEndTangent = {1,-2};
  data.fitTolerance = 1e-10;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  const auto before = spline.getData();
  const auto* child = spline.entityAt(0);
  // The middle point lies on a display chord, but independently has distance
  // at least (3/262144)/sqrt(5) from this whole cubic.
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);

  LC_CurveJet jet;
  REQUIRE(spline.tryEvaluateJet(0.2718281828459045,
                                LC_CurveEvaluationSide::Interior, jet));
  spline.getData().fitPoints[1] = jet.point;
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitPoints[1].y += 1e-4;
  CHECK_FALSE(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline interval bounds preserve weight-scale invariance",
          "[RS_Spline][fitpoints][tangents][certificate][weights]") {
  for (const double weight : {0.5, 1.0, 2.0}) {
    INFO("uniform weight=" << weight);
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {2,0}};
    data.knotslist = {0,0,1,1};
    data.weights = {weight, weight};
    data.fitPoints = {{0,0}, {1,0}, {2,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-10;
    RS_Spline spline{nullptr, data};
    LC_CurveJetBounds bounds;
    REQUIRE(spline.tryBoundJet(0.4, 0.6, bounds));
    CHECK(bounds.x.contains(1.0));
    CHECK(bounds.y.contains(0.0));
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1] = {3,0};
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  RS_SplineData rational{1, false};
  rational.controlPoints = {{0,0}, {2,0}};
  rational.knotslist = {0,0,1,1};
  rational.weights = {0.5, 2};
  RS_Spline spline{nullptr, rational};
  LC_CurveJetBounds bounds;
  REQUIRE(spline.tryBoundJet(0.4, 0.6, bounds));
  CHECK(bounds.x.contains(1.6)); // C(0.5) = 2 * 2 / (0.5 + 2)
  CHECK(bounds.y.contains(0.0));
}

TEST_CASE("RS_Spline certificate handles rational spans, breaks and high origins",
          "[RS_Spline][fitpoints][tangents][certificate][coverage]") {
  SECTION("unequal rational weights and non-knot fit points") {
    RS_SplineData data{3, false};
    data.controlPoints = {{0,0}, {1,2}, {3,2}, {4,0}};
    data.knotslist = {0,0,0,0,1,1,1,1};
    data.weights = {0.01,1,4,0.5};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1,2};
    data.fitEndTangent = {1,-2};
    data.fitTolerance = 1e-8;
    RS_Spline spline{nullptr, data};
    for (const double t : {0.0, 0.17, 0.6, 1.0}) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(t, t == 1.0 ? LC_CurveEvaluationSide::Left :
                                                  LC_CurveEvaluationSide::Right, jet));
      spline.getData().fitPoints.push_back(jet.point);
    }
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].y += 0.1;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("a full-multiplicity knot does not connect the gap") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0}, {1,0}, {10,0}, {11,0}};
    data.knotslist = {0,0,1,1,2,2};
    data.weights = {1,1,1,1};
    data.fitPoints = {{0,0}, {10.5,0}, {11,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-8;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1] = {5,0};
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("small accepted z coordinates participate in curve distance") {
    RS_SplineData data{1, false};
    data.controlPoints = {{0,0,0}, {4,0,1e-11}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{0,0,0}, {2,0,5e-12}, {4,0,1e-11}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-13;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].z = 3e-11;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    spline.getData().controlPoints[1].z = 0;
    spline.getData().fitPoints = {{0,0,0}, {2,0,1e-11}, {4,0,0}};
    CHECK_FALSE(spline.fitTangentsMatchCurve());

    spline.getData().controlPoints[1].z = 8e-11;
    spline.getData().weights = {1,4};
    spline.getData().fitPoints = {{0,0,0}, {3.2,0,6.4e-11}, {4,0,8e-11}};
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].z = 2e-11;
    CHECK_FALSE(spline.fitTangentsMatchCurve());

    spline.getData().controlPoints[1].z = 0;
    spline.getData().weights = {1,1};
    spline.getData().fitTolerance = 1e-12;
    spline.getData().fitPoints = {{0,0,0}, {2,8e-13,8e-13}, {4,0,0}};
    // Each individual deviation is below tolerance, but their 3D norm is not.
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
  SECTION("large drawing coordinates use the documented effective tolerance") {
    const double origin = 1e12;
    RS_SplineData data{1, false};
    data.controlPoints = {{origin,origin}, {origin+4,origin}};
    data.knotslist = {0,0,1,1};
    data.weights = {1,1};
    data.fitPoints = {{origin,origin}, {origin+2,origin+0.01}, {origin+4,origin}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-5;
    RS_Spline spline{nullptr, data};
    REQUIRE(spline.validate());
    // The representation floor is about 0.0284 here, above fitTolerance.
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[1].y = origin + 1.0;
    CHECK_FALSE(spline.fitTangentsMatchCurve());
  }
}

TEST_CASE("RS_Spline verifies constant spans at exact tolerance boundaries",
          "[RS_Spline][fitpoints][tangents][certificate][constant-span]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {0,0}, {0,0}, {1,0}};
  data.knotslist = {0,0,1,1,2,2};
  // Unequal positive weights still describe the same constant first span.
  data.weights = {0.5,2,1,1};
  data.fitPoints = {{0,1e-8}, {1,0}};
  data.fitTangentsConstrained = true;
  data.fitStartTangent = {0,0};
  data.fitEndTangent = {1,0};
  data.fitTolerance = 1e-8;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  const auto* child = spline.entityAt(0);
  SECTION("exact and adjacent XY distances") {
    const auto original = spline.getData();
    CHECK(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), original));
    CHECK(spline.entityAt(0) == child);
    spline.getData().fitPoints[0].y = std::nextafter(data.fitTolerance, 0.0);
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[0].y = std::nextafter(data.fitTolerance,
        std::numeric_limits<double>::infinity());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == child);
  }
  SECTION("exact and adjacent Z distances") {
    spline.getData().fitTolerance = 1e-11;
    spline.getData().fitPoints[0] = {0,0,1e-11};
    CHECK(spline.fitTangentsMatchCurve());
    spline.getData().fitPoints[0].z = std::nextafter(1e-11,
        std::numeric_limits<double>::infinity());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == child);
  }
}

TEST_CASE("RS_Spline compares tiny tangent directions as unit vectors",
          "[RS_Spline][fitpoints][tangents][certificate][tiny-direction]") {
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1e-11,0}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTangentsConstrained = true;
  data.fitStartTangent = data.fitEndTangent = {1e-11,0};
  data.fitTolerance = 1e-13;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.validate());
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitStartTangent = {-1e-11,0};
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  spline.getData().fitStartTangent = {1,0};
  CHECK(spline.fitTangentsMatchCurve());
  spline.getData().fitEndTangent = {-1e-11,0};
  CHECK_FALSE(spline.fitTangentsMatchCurve());
  spline.getData().fitEndTangent = {1,0};
  CHECK(spline.fitTangentsMatchCurve());
}

TEST_CASE("RS_Spline data-only fit verification bounds current-net work",
          "[RS_Spline][fitpoints][tangents][stale-display][net-budget]") {
  struct RestoreDebugLevel { RS_Debug::RS_DebugLevel level; ~RestoreDebugLevel() { RS_DEBUG->setLevel(level); } } restore{RS_DEBUG->getLevel()};
  RS_DEBUG->setLevel(RS_Debug::D_WARNING);
  auto dataFor = [](std::size_t spans, std::size_t degree) {
    RS_SplineData data{static_cast<int>(degree), false};
    const std::size_t order = degree + 1;
    for (std::size_t span = 0; span < spans; ++span)
      for (std::size_t i = 0; i < order; ++i) {
        data.controlPoints.emplace_back(static_cast<double>(span) + static_cast<double>(i) / degree, 0.0);
        data.weights.push_back(1.0);
      }
    for (std::size_t knot = 0; knot <= spans; ++knot)
      for (std::size_t i = 0; i < order; ++i) data.knotslist.push_back(static_cast<double>(knot));
    data.fitPoints = {{0,0}, {static_cast<double>(spans),0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = data.fitEndTangent = RS_Vector{1,0};
    data.fitTolerance = 1e-6;
    return data;
  };
  RS_Spline spline{nullptr, dataFor(1, 3)};
  const auto* oldChild = spline.entityAt(0);
  SECTION("maximum control and segment budget") {
    spline.getData() = dataFor(4096, 3);
    REQUIRE(spline.getData().controlPoints.size() == 16384);
    REQUIRE(spline.validate());
    CHECK(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
    spline.getData().controlPoints.emplace_back(4096, 0);
    spline.getData().weights.push_back(1.0);
    spline.getData().knotslist.insert(spline.getData().knotslist.end() - 4, 4095.5);
    REQUIRE(spline.getData().controlPoints.size() == 16385);
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("over-budget spans yield no approximation") {
    RS_SplineData many{1, false};
    for (std::size_t i = 0; i <= 4097; ++i) { many.controlPoints.emplace_back(static_cast<double>(i), 0.0); many.weights.push_back(1.0); }
    many.knotslist.push_back(0.0);
    for (std::size_t i = 0; i <= 4097; ++i) many.knotslist.push_back(static_cast<double>(i));
    many.knotslist.push_back(4097.0);
    many.fitPoints = {{0,0}, {4097,0}};
    many.fitTangentsConstrained = true;
    many.fitStartTangent = many.fitEndTangent = RS_Vector{1,0};
    many.fitTolerance = 1e-6;
    spline.getData() = std::move(many);
    REQUIRE(spline.getData().controlPoints.size() < 8192);
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("point and span product exceeds interval work budget") {
    spline.getData() = dataFor(513, 1);
    spline.getData().fitPoints.assign(RS_SplineFitBudget::MaxPointCount, {0,0});
    const auto before = spline.getData();
    REQUIRE(spline.validate());
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), before));
    CHECK(spline.entityAt(0) == oldChild);
  }
  SECTION("nonfinite controls preserve display") {
    spline.getData().controlPoints[2].x = std::numeric_limits<double>::infinity();
    CHECK_FALSE(spline.fitTangentsMatchCurve());
    CHECK(spline.entityAt(0) == oldChild);
  }
}

TEST_CASE("RS_Spline fit verification handles extreme rational curvature without unsafe conversion",
          "[RS_Spline][fitpoints][tangents][stale-display][extreme]") {
  RS_SplineData seed{1, false};
  seed.controlPoints = {{0,0}, {2,0}};
  seed.knotslist = {0,0,1,1};
  seed.weights = {1,1};
  RS_Spline spline{nullptr, seed};
  REQUIRE(spline.count() > 0);
  const auto* oldChild = spline.entityAt(0);
  for (double weight : {1e-8, 1e-12, 1e-14, 1e-16}) {
    INFO("weight=" << weight);
    RS_SplineData data{2, false};
    data.controlPoints = {{0,0}, {1,100}, {2,0}};
    data.knotslist = {0,0,0,1,1,1};
    data.weights = {1, weight, 1};
    data.fitPoints = {{0,0}, {2,0}};
    data.fitTangentsConstrained = true;
    data.fitStartTangent = {1,100};
    data.fitEndTangent = {1,-100};
    data.fitTolerance = 1e-3;
    spline.getData() = data;
    REQUIRE(spline.validate());
    LC_CurveJet jet;
    REQUIRE(spline.tryEvaluateJet(0.5, LC_CurveEvaluationSide::Interior, jet));
    CHECK(std::isfinite(jet.point.x));
    CHECK(std::isfinite(jet.point.y));
    CHECK_NOTHROW(spline.fitTangentsMatchCurve());
    CHECK(sameSplineDataBits(spline.getData(), data));
    CHECK(spline.entityAt(0) == oldChild);
  }
}

TEST_CASE("Spline rotation transports fit tolerance outward and refuses atomically",
          "[RS_Spline][fitpoints][rotation-tolerance]") {
  using Exact = boost::multiprecision::cpp_rational;
  const auto encloses = [](double q, double tolerance, double a, double b) {
    const Exact x{q}, t{tolerance}, aa{a}, bb{b};
    const Exact norm2 = aa*aa + bb*bb;
    return x*x >= t*t*(norm2 > 1 ? norm2 : Exact{1});
  };
  for (const double tolerance : {0.5, 1e-200, std::numeric_limits<double>::denorm_min()}) {
    for (const auto v : {RS_Vector{3,4}, RS_Vector{0.5,0}, RS_Vector{0,0},
                         RS_Vector{-3,-4}, RS_Vector{std::nextafter(1.0, 2.0),0}}) {
      double result = tolerance;
      REQUIRE(LC_ScaledTolerance::rotationToleranceOutward(result, v.x, v.y));
      CHECK(encloses(result, tolerance, v.x, v.y));
      CHECK_FALSE(encloses(std::nextafter(result, 0.0), tolerance, v.x, v.y));
    }
  }
  double overflow = std::numeric_limits<double>::max();
  CHECK_FALSE(LC_ScaledTolerance::rotationToleranceOutward(overflow, 3, 4));
  CHECK(overflow == std::numeric_limits<double>::max());

  RS_SplineData data{2, false};
  data.controlPoints = {{0,0}, {1,2}, {3,0}};
  data.knotslist = {0,0,0,1,1,1};
  data.weights = {1,1,1};
  data.fitPoints = {{0,0}, {3,0}};
  data.fitTolerance = 0.5;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.hasCurrentFitDefinition());
  spline.getData().controlPoints[0].x = -0.0;
  const auto identity = spline.getData();
  const auto* child = spline.entityAt(0);
  REQUIRE(spline.tryRotate({0,0}, -0.0));
  CHECK(sameSplineDataBits(spline.getData(), identity));
  CHECK(spline.entityAt(0) == child);
  CHECK_FALSE(spline.hasCurrentFitDefinition());
  spline.getData().controlPoints[0].x = 0.0;
  REQUIRE(spline.tryRotate({0,0}, RS_Vector{3,4}));
  CHECK(spline.getData().fitTolerance == 2.5);
  CHECK(spline.getData().controlPoints[1].distanceTo({-5,10}) < 1e-12);

  spline.getData().fitTolerance = std::numeric_limits<double>::max();
  const auto before = spline.getData();
  child = spline.entityAt(0);
  const auto minimum = spline.getMin(), maximum = spline.getMax();
  CHECK_FALSE(spline.tryRotate({0,0}, RS_Vector{3,4}));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);
  CHECK(samePointBits(spline.getMin(), minimum));
  CHECK(samePointBits(spline.getMax(), maximum));
  CHECK_FALSE(spline.tryRotate({0,0}, std::numeric_limits<double>::infinity()));
}

TEST_CASE("Spline shear transports fit tolerance by an outward operator norm",
          "[RS_Spline][fitpoints][shear-tolerance]") {
  using Exact = boost::multiprecision::cpp_rational;
  const auto encloses = [](double q, double tolerance, double factor) {
    const Exact x{q}, t{tolerance}, k{factor};
    const Exact x2 = x*x, t2 = t*t, k2 = k*k;
    return x2 >= t2*(1+k2) && (x2-t2)*(x2-t2*(1+k2)) >= t2*t2*k2;
  };
  for (const double tolerance : {0.5, 1e-200, std::numeric_limits<double>::denorm_min()}) {
    for (const double factor : {0.0, 0.25, 1.0, -1.5, 1e150}) {
      INFO("tolerance=" << tolerance << ", shear=" << factor);
      double result = tolerance;
      REQUIRE(LC_ScaledTolerance::shearToleranceOutward(result, factor));
      CHECK(encloses(result, tolerance, factor));
      CHECK_FALSE(encloses(std::nextafter(result, 0.0), tolerance, factor));
    }
  }
  double overflow = std::numeric_limits<double>::max();
  CHECK_FALSE(LC_ScaledTolerance::shearToleranceOutward(overflow, 1.0));
  CHECK(overflow == std::numeric_limits<double>::max());
  double invalid = 1.0;
  CHECK_FALSE(LC_ScaledTolerance::shearToleranceOutward(invalid,
      std::numeric_limits<double>::infinity()));
  CHECK(invalid == 1.0);

  RS_SplineData data{2, false};
  data.controlPoints = {{0,0}, {1,2}, {3,0}};
  data.knotslist = {0,0,0,1,1,1};
  data.weights = {1,1,1};
  data.fitPoints = {{0,0}, {3,0}};
  data.fitTolerance = 0.5;
  RS_Spline spline{nullptr, data};
  REQUIRE(spline.hasCurrentFitDefinition());
  const auto unchanged = spline.getData();
  const auto* originalChild = spline.entityAt(0);
  const auto originalMin = spline.getMin(), originalMax = spline.getMax();
  REQUIRE(spline.tryShear(-0.0));
  CHECK(sameSplineDataBits(spline.getData(), unchanged));
  CHECK(spline.entityAt(0) == originalChild);
  CHECK(samePointBits(spline.getMin(), originalMin));
  CHECK(samePointBits(spline.getMax(), originalMax));
  REQUIRE(spline.tryShear(1.5)); // ||[[1,1.5],[0,1]]|| = 2 exactly
  CHECK(spline.getData().fitTolerance == 1.0);
  CHECK(spline.getData().controlPoints[1].distanceTo({4,2}) < 1e-12);
  CHECK(spline.hasCurrentFitDefinition());

  spline.getData().fitTolerance = std::numeric_limits<double>::max();
  const auto before = spline.getData();
  const auto* child = spline.entityAt(0);
  const auto minimum = spline.getMin(), maximum = spline.getMax();
  CHECK_FALSE(spline.tryShear(1.0));
  CHECK(sameSplineDataBits(spline.getData(), before));
  CHECK(spline.entityAt(0) == child);
  CHECK(samePointBits(spline.getMin(), minimum));
  CHECK(samePointBits(spline.getMax(), maximum));
  CHECK_FALSE(spline.tryShear(std::numeric_limits<double>::infinity()));
  CHECK(sameSplineDataBits(spline.getData(), before));
}

TEST_CASE("Staged shear propagates spline tolerance refusal through owned groups",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = std::numeric_limits<double>::max();
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line);
  source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  const auto result = tx::prepare(source, {tx::Step::shear(1.0)});
  CHECK_FALSE(result);
  CHECK(result.refusal == tx::Refusal::InvalidResult);
  CHECK_FALSE(result.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
}

TEST_CASE("Staged rotation propagates spline refusal through owned groups",
          "[RS_Spline][fitpoints][rotation-tolerance][staging]") {
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = 0.5;
  RS_EntityContainer source{nullptr};
  auto* line = new RS_Line(&source, {0,0}, {1,2});
  auto* spline = new RS_Spline(&source, data);
  source.addEntity(line);
  source.addEntity(spline);
  const auto before = spline->getData();
  const auto start = line->getStartpoint(), end = line->getEndpoint();
  const auto result = tx::prepare(source, {tx::Step::rotate(
      {std::numeric_limits<double>::max(), 0}, 3.141592653589793)});
  CHECK_FALSE(result);
  CHECK_FALSE(result.entity);
  CHECK(sameSplineDataBits(spline->getData(), before));
  CHECK(samePointBits(line->getStartpoint(), start));
  CHECK(samePointBits(line->getEndpoint(), end));
}

TEST_CASE("Modification staging reports ordinary spline shear refusal",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  struct Access final : RS_Modification {
    using RS_Modification::getTransformedClone;
  };
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  data.fitTolerance = std::numeric_limits<double>::max();
  RS_Spline source{nullptr, data};
  const auto before = source.getData();
  std::unique_ptr<RS_Entity> refused{Access::getTransformedClone(false, &source, {tx::Step::shear(1.0)})};
  CHECK_FALSE(refused);
  CHECK(sameSplineDataBits(source.getData(), before));
  source.getData().fitTolerance = 0.5;
  std::unique_ptr<RS_Entity> accepted{Access::getTransformedClone(false, &source, {tx::Step::shear(1.5)})};
  auto* spline = dynamic_cast<RS_Spline*>(accepted.get());
  REQUIRE(spline);
  CHECK(spline->getData().fitTolerance == 1.0);
  CHECK(spline->getData().controlPoints.back().distanceTo({2.5,1}) < 1e-12);
}

TEST_CASE("Staged shear respects specialized container overrides",
          "[RS_Spline][fitpoints][shear-tolerance][staging]") {
  struct CustomGroup final : RS_EntityContainer {
    using RS_EntityContainer::RS_EntityContainer;
    bool called = false;
    RS_Entity& shear(double) override { called = true; return *this; }
  };
  CustomGroup empty{nullptr};
  REQUIRE(LC_OffsetCurveTransform::shearStagedEntity(empty, 1.0));
  CHECK(empty.called);

  CustomGroup withSpline{nullptr};
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  data.fitPoints = data.controlPoints;
  auto* spline = new RS_Spline(&withSpline, data);
  withSpline.addEntity(spline);
  const auto before = spline->getData();
  CHECK_FALSE(LC_OffsetCurveTransform::shearStagedEntity(withSpline, 1.0));
  CHECK_FALSE(withSpline.called);
  CHECK(sameSplineDataBits(spline->getData(), before));
}

TEST_CASE("Staged shear never bypasses a custom spline override",
          "[RS_Spline][fitpoints][shear-tolerance][custom-subclass]") {
  struct CustomSpline final : RS_Spline {
    using RS_Spline::RS_Spline;
    CustomSpline(const CustomSpline& other) : RS_Spline(other), calls(other.calls) {}
    RS_Entity* clone() const override { return new CustomSpline(*this); }
    RS_Entity& shear(double k) override {
      ++calls;
      return RS_Spline::shear(2 * k);
    }
    int calls = 0;
  };
  struct Access final : RS_Modification {
    using RS_Modification::getTransformedClone;
  };
  namespace tx = LC_OffsetCurveTransform;
  RS_SplineData data{1, false};
  data.controlPoints = {{0,0}, {1,1}};
  data.knotslist = {0,0,1,1};
  data.weights = {1,1};
  for (const bool nested : {false, true}) {
    INFO("custom spline nested=" << nested);
    RS_EntityContainer root;
    CustomSpline direct{nullptr, data};
    CustomSpline* source = &direct;
    if (nested) {
      source = new CustomSpline(&root, data);
      root.addEntity(source);
    }
    const auto original = source->getData();
    const RS_Entity* entity = nested ? static_cast<const RS_Entity*>(&root)
                                     : static_cast<const RS_Entity*>(source);
    REQUIRE_FALSE(tx::needsStaging(*entity));
    std::unique_ptr<RS_Entity> made{Access::getTransformedClone(false, entity,
        {tx::Step::shear(0.5)})};
    // Unknown subtype semantics may be refused. If accepted, the subtype's
    // override must run on the clone and define its transformed geometry.
    if (made) {
      const auto* custom = nested
          ? dynamic_cast<const CustomSpline*>(static_cast<const RS_EntityContainer*>(made.get())->entityAt(0))
          : dynamic_cast<const CustomSpline*>(made.get());
      REQUIRE(custom);
      CHECK(custom->calls == 1);
      CHECK(custom->getData().controlPoints.back().distanceTo({2,1}) < 1e-12);
    }
    CHECK(source->calls == 0);
    CHECK(sameSplineDataBits(source->getData(), original));
  }
}
