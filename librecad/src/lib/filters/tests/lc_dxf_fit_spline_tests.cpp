/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Fit-point SPLINE intent, tangents, edits and fit bounds through DXF and DWG files.

#include "lc_dxf_closed_spline_fixture.h"

TEST_CASE("Tangent-constrained quadratic SPLINE keeps its explicit control net",
          "[dxf][filter][spline][fit-points][control-net]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 2;
  source.m_controlPoints = {{0., 0.}, {2., 8.}, {8., 8.}, {10., 0.}};
  source.m_knots = {0., 0., 0., 0.5, 1., 1., 1.};
  source.m_fitPoints = {{0., 0.}, {3., 4.}, {7., 4.}, {10., 0.}};
  source.m_tangentStart = {1., 0., 0.};
  source.m_tangentEnd = {0., -1., 0.};

  RS_Graphic graphic;
  std::vector<SplineRecord> parsed;
  importDxf(graphic, source, "tangent_quadratic_explicit_control_net", &parsed);
  REQUIRE(parsed.size() == 1);
  CHECK(parsed.front().m_controlPoints.size() == source.m_controlPoints.size());

  RS_Spline *spline = onlySpline(graphic);
  const RS_SplineData &data = spline->getData();
  CHECK(data.degree == 2);
  CHECK(data.controlPoints.size() == source.m_controlPoints.size());
  CHECK(data.knotslist == source.m_knots);
  CHECK(data.fitPoints.size() == source.m_fitPoints.size());
  CHECK(data.fitTangentsConstrained);
  CHECK(data.fitStartTangent.x == source.m_tangentStart.x);
  CHECK(data.fitStartTangent.y == source.m_tangentStart.y);
  CHECK(data.fitEndTangent.x == source.m_tangentEnd.x);
  CHECK(data.fitEndTangent.y == source.m_tangentEnd.y);

  RS_SplineData expected(2, false);
  expected.degree = 2;
  expected.controlPoints = source.m_controlPoints;
  expected.knotslist = source.m_knots;
  expected.weights.assign(source.m_controlPoints.size(), 1.0);
  for (int i = 0; i <= 32; ++i) {
    const double t = static_cast<double>(i) / 32.0;
    const RS_Vector actual = RS_Spline::evaluateNURBS(data, t);
    const RS_Vector reference = RS_Spline::evaluateNURBS(expected, t);
    REQUIRE(actual.valid);
    REQUIRE(reference.valid);
    CHECK(actual.distanceTo(reference) <= 1.0e-12);
  }

  const std::string path = tempPath("tangent_quadratic_explicit_control_net_roundtrip.dxf");
  {
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), RS2::FormatDXFRW));
  }
  RS_Graphic reopened;
  std::vector<SplineRecord> written;
  importFile(reopened, path, RS2::FormatDXFRW, &written);
  std::filesystem::remove(path);
  REQUIRE(written.size() == 1);
  CHECK(written.front().m_tangentStart.x == source.m_tangentStart.x);
  CHECK(written.front().m_tangentStart.y == source.m_tangentStart.y);
  CHECK(written.front().m_tangentEnd.x == source.m_tangentEnd.x);
  CHECK(written.front().m_tangentEnd.y == source.m_tangentEnd.y);
  const RS_SplineData &reopenedData = onlySpline(reopened)->getData();
  CHECK(reopenedData.fitStartTangent.x == source.m_tangentStart.x);
  CHECK(reopenedData.fitStartTangent.y == source.m_tangentStart.y);
  CHECK(reopenedData.fitEndTangent.x == source.m_tangentEnd.x);
  CHECK(reopenedData.fitEndTangent.y == source.m_tangentEnd.y);
}

TEST_CASE("Cubic fit-point SPLINE intent survives file round trips",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();

  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}};
  const std::string inputPath = tempPath("cubic_fit_point_source.dxf");
  {
    std::ofstream out(inputPath);
    out << splineDxf(source);
  }

  RS_Graphic first;
  importFile(first, inputPath, RS2::FormatDXFRW);
  std::filesystem::remove(inputPath);
  RS_Spline *sourceSpline = onlySpline(first);
  REQUIRE(sourceSpline->getData().degree == 3);
  checkSameVectors(sourceSpline->getData().fitPoints, source.m_fitPoints);
  CHECK(std::abs(sourceSpline->getData().fitTolerance - 1.0e-10) < 1.0e-20);

  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("cubic_fit_point_" + suffix);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(first, QString::fromStdString(path), format));
    }

    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const RS2::FormatType readFormat =
        format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);

    REQUIRE(written.size() == 1);
    CHECK(written.front().m_controlPoints.empty());
    CHECK(written.front().m_fitPoints.size() == source.m_fitPoints.size());
    checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
    CHECK(std::abs(written.front().m_tolFit - 1.0e-10) < 1.0e-20);
    if (format != RS2::FormatDXFRW)
      CHECK(written.front().m_scenario == 2);

    RS_Spline *reopenedSpline = onlySpline(reopened);
    CHECK(reopenedSpline->getData().degree == 3);
    checkSameVectors(reopenedSpline->getData().fitPoints, source.m_fitPoints);
    const auto before = splineCurve(*sourceSpline, 100);
    const auto after = splineCurve(*reopenedSpline, 100);
    REQUIRE(before.size() == after.size());
    for (std::size_t i = 0; i < before.size(); ++i)
      CHECK(before[i].distanceTo(after[i]) < 1.0e-8);
  }
}

TEST_CASE("Coherent cubic SPLINE control and fit lists retain fit intent",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}};
  RS_SplineData generatedData(3, false);
  RS_Spline generated(nullptr, generatedData);
  generated.setFitPoints(source.m_fitPoints);
  source.m_controlPoints = generated.getData().controlPoints;
  source.m_knots = generated.getData().knotslist;

  RS_Graphic graphic;
  importDxf(graphic, source, "cubic_fit_point_both_lists");
  RS_Spline *imported = onlySpline(graphic);
  checkSameVectors(imported->getData().fitPoints, source.m_fitPoints);

  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("cubic_fit_point_both_lists_" + suffix);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
    }
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const RS2::FormatType readFormat =
        format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);
    REQUIRE(written.size() == 1);
    CHECK(written.front().m_controlPoints.empty());
    checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
    if (format != RS2::FormatDXFRW)
      CHECK(written.front().m_scenario == 2);
    checkSameVectors(onlySpline(reopened)->getData().fitPoints,
                     source.m_fitPoints);
  }
}

TEST_CASE("Closed cubic fit SPLINE safely round-trips as a control net",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 3;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 0.}, {3., 2.}, {1., 4.}, {-1., 2.}, {0., 0.}};
  RS_Graphic graphic;
  importDxf(graphic, source, "closed_cubic_fit_point_source");
  RS_Spline *imported = onlySpline(graphic);
  REQUIRE(imported->validate());
  REQUIRE(imported->isClosed());
  const auto sourceCurve = splineCurve(*imported, 100);

  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("closed_cubic_fit_point_" + suffix);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
    }
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const RS2::FormatType readFormat =
        format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);
    REQUIRE(written.size() == 1);
    CHECK(written.front().m_fitPoints.empty());
    CHECK_FALSE(written.front().m_controlPoints.empty());
    if (format != RS2::FormatDXFRW)
      CHECK(written.front().m_scenario == 1);
    RS_Spline *reopenedSpline = onlySpline(reopened);
    REQUIRE(reopenedSpline->validate());
    const auto reopenedCurve = splineCurve(*reopenedSpline, 100);
    REQUIRE(sourceCurve.size() == reopenedCurve.size());
    for (std::size_t i = 0; i < sourceCurve.size(); ++i)
      CHECK(sourceCurve[i].distanceTo(reopenedCurve[i]) < 2.5e-7);
  }
}

TEST_CASE("Edited cubic fit-point SPLINE exports its current control net",
          "[dxf][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}};
  RS_Graphic graphic;
  importDxf(graphic, source, "edited_cubic_fit_point_source");
  RS_Spline *spline = onlySpline(graphic);
  REQUIRE(spline->getData().fitPoints.size() == 4);
  const RS_Vector edited =
      spline->getData().controlPoints[1] + RS_Vector{0.25, 0.5};
  spline->getData().controlPoints[1] = edited;
  spline->update();

  const std::string path = tempPath("edited_cubic_fit_point_export.dxf");
  std::remove(path.c_str());
  {
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(graphic, QString::fromStdString(path),
                              RS2::FormatDXFRW));
  }
  RS_Graphic reopened;
  std::vector<SplineRecord> written;
  importFile(reopened, path, RS2::FormatDXFRW, &written);
  std::filesystem::remove(path);
  REQUIRE(written.size() == 1);
  CHECK(written.front().m_fitPoints.empty());
  CHECK(written.front().m_controlPoints.size() ==
        spline->getUnwrappedControlPoints().size());
  RS_Spline *reopenedSpline = onlySpline(reopened);
  CHECK(reopenedSpline->getData().fitPoints.empty());
  CHECK(reopenedSpline->getData().controlPoints[1].distanceTo(edited) <
        1.0e-12);
}

TEST_CASE("Sub-tolerance cubic control edit survives DXF save and reopen",
          "[dxf][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}};
  RS_Graphic graphic;
  importDxf(graphic, source, "small_edited_cubic_fit_point_source");
  RS_Spline *spline = onlySpline(graphic);
  REQUIRE(spline->getData().fitPoints.size() == 4);
  const RS_Vector edited = spline->getData().controlPoints[1] + RS_Vector{1e-10, 0.};
  spline->setControlPoint(1, edited);
  REQUIRE(spline->getData().fitPoints.empty());

  const std::string path = tempPath("small_edited_cubic_fit_point_export.dxf");
  std::remove(path.c_str());
  RS_FilterDXFRW writer;
  REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), RS2::FormatDXFRW));
  RS_Graphic reopened;
  std::vector<SplineRecord> written;
  importFile(reopened, path, RS2::FormatDXFRW, &written);
  std::filesystem::remove(path);
  REQUIRE(written.size() == 1);
  CHECK(written.front().m_fitPoints.empty());
  REQUIRE(written.front().m_controlPoints.size() == spline->getUnwrappedControlPoints().size());
  RS_Spline *reopenedSpline = onlySpline(reopened);
  CHECK(reopenedSpline->getData().controlPoints[1].x == edited.x);
  CHECK(reopenedSpline->getData().controlPoints[1].y == edited.y);
}

TEST_CASE("One-ULP cubic weight and knot edits survive DXF and DWG save and reopen",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}, {12., 2.}};
  RS_Graphic graphic;
  importDxf(graphic, source, "tiny_weight_knot_fit_source");
  RS_Spline *spline = onlySpline(graphic);
  REQUIRE(spline->getData().fitPoints.size() == 5);
  bool weightEdit = false;
  bool noEdit = false;
  SECTION("unit-weight and knot no-ops") {
    noEdit = true;
    spline->setWeight(1, spline->getData().weights[1]);
    spline->setWeights(spline->getData().weights);
    spline->setKnotVector(spline->getData().knotslist);
  }
  SECTION("single weight") {
    weightEdit = true;
    spline->setWeight(1, std::nextafter(spline->getData().weights[1], INFINITY));
  }
  SECTION("weight vector") {
    weightEdit = true;
    auto weights = spline->getData().weights;
    weights[1] = std::nextafter(weights[1], INFINITY);
    spline->setWeights(weights);
  }
  SECTION("interior knot vector") {
    auto knots = spline->getData().knotslist;
    knots[4] = std::nextafter(knots[4], INFINITY);
    spline->setKnotVector(knots);
  }
  const double expectedWeight = spline->getData().weights[1];
  const double expectedKnot = spline->getData().knotslist[4];
  CHECK(spline->getData().fitPoints.empty() != noEdit);
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"}, {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"}, {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"}, {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("tiny_weight_knot_fit_" + suffix);
    std::remove(path.c_str());
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const auto readFormat = format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);
    REQUIRE(written.size() == 1);
    CHECK(written.front().m_fitPoints.empty() != noEdit);
    CHECK(written.front().m_controlPoints.empty() == noEdit);
    if (weightEdit) CHECK((written.front().m_flags & 4) != 0);
    else CHECK((written.front().m_flags & 4) == 0);
    RS_Spline *result = onlySpline(reopened);
    REQUIRE(result->getData().weights.size() > 1);
    REQUIRE(result->getData().knotslist.size() > 4);
    CHECK(result->getData().weights[1] == expectedWeight);
    CHECK(result->getData().knotslist[4] == expectedKnot);
  }
}

TEST_CASE("Tangent-constrained cubic fit SPLINE preserves its verified DWG fit representation",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 3;
  source.m_fitPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.}};
  source.m_tangentStart = {1., 0., 0.};
  source.m_tangentEnd = {0., 1., 0.};
  RS_Graphic graphic;
  importDxf(graphic, source, "tangent_cubic_fit_point_source");
  RS_Spline *sourceSpline = onlySpline(graphic);
  REQUIRE(sourceSpline->getData().fitTangentsConstrained);
  const auto sourceCurve = splineCurve(*sourceSpline, 100);

  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("tangent_cubic_fit_point_" + suffix);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
    }
    if (format != RS2::FormatDXFRW)
      preserveSplineDwgFixture(path, "both-tangent-" + suffix + ".dwg");
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const RS2::FormatType readFormat =
        format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);

    REQUIRE(written.size() == 1);
    if (format == RS2::FormatDXFRW) {
      checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
      CHECK(written.front().m_tangentStart.x == source.m_tangentStart.x);
      CHECK(written.front().m_tangentEnd.y == source.m_tangentEnd.y);
    } else {
      CHECK(written.front().m_scenario == 2);
      checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
      CHECK(written.front().m_tangentStart.x == source.m_tangentStart.x);
      CHECK(written.front().m_tangentEnd.y == source.m_tangentEnd.y);
      CHECK(written.front().m_controlPoints.empty());
    }
    if (format == RS2::FormatDXFRW)
      CHECK_FALSE(written.front().m_controlPoints.empty());
    RS_Spline *reopenedSpline = onlySpline(reopened);
    const auto reopenedCurve = splineCurve(*reopenedSpline, 100);
    REQUIRE(sourceCurve.size() == reopenedCurve.size());
    for (std::size_t i = 0; i < sourceCurve.size(); ++i)
      CHECK(sourceCurve[i].distanceTo(reopenedCurve[i]) < 1.0e-8);
  }
}

TEST_CASE("Cubic fit SPLINE import honors one tangent and naturally bounds the other",
          "[dxf][filter][spline][fit-points][tangents]") {
  ensureSettings();
  const std::vector<RS_Vector> fitPoints{{0., 0.}, {2., 3.}, {6., 4.}, {9., 0.}};
  for (const bool constrainStart : {true, false}) {
    SplineRecord source;
    source.m_flags = 8;
    source.m_degree = 3;
    source.m_fitPoints = fitPoints;
    const RS_Vector requested{2., -1.};
    source.m_tangentStart = constrainStart ? requested : RS_Vector{0., 0., 0.};
    source.m_tangentEnd = constrainStart ? RS_Vector{0., 0., 0.} : requested;

    RS_Graphic graphic;
    importDxf(graphic, source, constrainStart ? "cubic_fit_start_tangent" : "cubic_fit_end_tangent");
    RS_Spline* spline = onlySpline(graphic);
    REQUIRE(spline->validate());
    CHECK(spline->getData().fitTangentsConstrained);
    CHECK(spline->getData().fitStartTangent == source.m_tangentStart);
    CHECK(spline->getData().fitEndTangent == source.m_tangentEnd);
    CHECK(spline->getData().fitPoints == fitPoints);

    LC_CurveJet startJet;
    LC_CurveJet endJet;
    REQUIRE(spline->tryEvaluateJet(0., LC_CurveEvaluationSide::Right, startJet));
    REQUIRE(spline->tryEvaluateJet(1., LC_CurveEvaluationSide::Left, endJet));
    const RS_Vector unit = requested / requested.magnitude();
    if (constrainStart) {
      CHECK(startJet.first.distanceTo(unit) < 1e-8);
      CHECK(endJet.second.magnitude() < 1e-8);
    } else {
      CHECK(startJet.second.magnitude() < 1e-8);
      CHECK(endJet.first.distanceTo(unit) < 1e-8);
    }
    for (const auto& point : fitPoints)
      CHECK(spline->getNearestPointOnEntity(point, true).distanceTo(point) < 1e-7);

    const auto expectedCurve = splineCurve(*spline, 100);
    const std::string dxfPath = tempPath(constrainStart
        ? "cubic_fit_start_tangent_roundtrip" : "cubic_fit_end_tangent_roundtrip");
    std::remove(dxfPath.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(graphic, QString::fromStdString(dxfPath), RS2::FormatDXFRW));
    }
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    importFile(reopened, dxfPath, RS2::FormatDXFRW, &written);
    std::filesystem::remove(dxfPath);
    REQUIRE(written.size() == 1);
    CHECK(written.front().m_tangentStart.x == source.m_tangentStart.x);
    CHECK(written.front().m_tangentStart.y == source.m_tangentStart.y);
    CHECK(written.front().m_tangentEnd.x == source.m_tangentEnd.x);
    CHECK(written.front().m_tangentEnd.y == source.m_tangentEnd.y);
    checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
    RS_Spline* reopenedSpline = onlySpline(reopened);
    REQUIRE(reopenedSpline->validate());
    CHECK(reopenedSpline->getData().fitStartTangent == spline->getData().fitStartTangent);
    CHECK(reopenedSpline->getData().fitEndTangent == spline->getData().fitEndTangent);
    const auto reopenedCurve = splineCurve(*reopenedSpline, 100);
    REQUIRE(expectedCurve.size() == reopenedCurve.size());
    for (std::size_t i = 0; i < expectedCurve.size(); ++i)
      CHECK(expectedCurve[i].distanceTo(reopenedCurve[i]) < 1e-8);

#ifdef DWGSUPPORT
    const std::string dwgPath = tempPath(constrainStart
        ? "cubic_fit_start_tangent_refusal" : "cubic_fit_end_tangent_refusal");
    std::remove(dwgPath.c_str());
    RS_FilterDXFRW dwgWriter;
    CHECK_FALSE(dwgWriter.fileExport(graphic, QString::fromStdString(dwgPath), RS2::FormatDWG2018));
    CHECK_FALSE(std::filesystem::exists(dwgPath));
#endif
  }
}

TEST_CASE("Fit-only cubic SPLINE import enforces fit-point bounds before publication",
          "[dxf][filter][spline][fit-points][budget][import]") {
  ensureSettings();
  using Budget = RS_SplineFitBudget;

  SplineRecord boundary;
  boundary.m_flags = 8;
  boundary.m_degree = 3;
  boundary.m_fitPoints = generatedFitPoints(Budget::MaxPointCount);
  RS_Graphic accepted;
  std::vector<SplineRecord> parsed;
  importDxf(accepted, boundary, "fit_budget_import_boundary", &parsed);
  REQUIRE(parsed.size() == 1);
  RS_Spline *spline = onlySpline(accepted);
  REQUIRE(spline->validate());
  CHECK(spline->getData().fitPoints.size() == Budget::MaxPointCount);
  CHECK(spline->getData().controlPoints.size() == Budget::MaxPointCount);

  SplineRecord oversized = boundary;
  oversized.m_fitPoints = generatedFitPoints(Budget::MaxPointCount + 1);
  RS_Graphic refused;
  importDxf(refused, oversized, "fit_budget_import_over_limit");
  CHECK(refused.count() == 0);

  SplineRecord insufficient;
  insufficient.m_flags = 8;
  insufficient.m_degree = 3;
  insufficient.m_fitPoints = {{0.0, 0.0}};
  RS_Graphic tooFew;
  const std::string insufficientPath =
      tempPath("fit_budget_import_insufficient.dxf");
  {
    std::ofstream out(insufficientPath);
    out << splineDxf(insufficient);
  }
  tooFew.initForNewDocument();
  SplineCaptureFilter insufficientFilter;
  CHECK_FALSE(insufficientFilter.fileImport(
      tooFew, QString::fromStdString(insufficientPath), RS2::FormatDXFRW));
  std::filesystem::remove(insufficientPath);
  CHECK(tooFew.count() == 0);

  SplineRecord singular;
  singular.m_flags = 8;
  singular.m_degree = 3;
  singular.m_fitPoints = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 0.0},
                          {1.0, 0.0}, {2.0, 0.0}};
  RS_Graphic unsolved;
  importDxf(unsolved, singular, "fit_budget_import_unsolved");
  CHECK(unsolved.count() == 0);

  SplineRecord incomplete;
  incomplete.m_flags = 8;
  incomplete.m_degree = 3;
  incomplete.m_fitPoints = {{0.0, 0.0}, {2.0, 3.0}, {5.0, 4.0}, {8.0, 0.0}};
  std::string incompleteDxf = splineDxf(incomplete);
  const std::size_t missingStart = incompleteDxf.rfind("11\n");
  REQUIRE(missingStart != std::string::npos);
  const std::size_t entityEnd = incompleteDxf.find("0\nENDSEC\n", missingStart);
  REQUIRE(entityEnd != std::string::npos);
  incompleteDxf.erase(missingStart, entityEnd - missingStart);
  const std::string incompletePath = tempPath("fit_budget_import_missing_point.dxf");
  {
    std::ofstream out(incompletePath);
    out << incompleteDxf;
  }
  RS_Graphic missing;
  missing.initForNewDocument();
  SplineCaptureFilter filter;
  (void)filter.fileImport(missing, QString::fromStdString(incompletePath),
                          RS2::FormatDXFRW);
  std::filesystem::remove(incompletePath);
  CHECK(missing.count() == 0);
  CHECK(filter.m_records.empty());
}

TEST_CASE("Oversized fit metadata preserves the serialized control net on import and write",
          "[dxf][dwg][filter][spline][fit-points][budget][roundtrip]") {
  ensureSettings();
  using Budget = RS_SplineFitBudget;
  const std::vector<RS_Vector> controls{{0.0, 0.0}, {2.0, 4.0},
                                        {5.0, 3.0}, {8.0, 0.0}};
  const std::vector<double> knots{0.0, 0.0, 0.0, 0.0,
                                  1.0, 1.0, 1.0, 1.0};
  const std::vector<RS_Vector> oversizedFitPoints =
      generatedFitPoints(Budget::MaxPointCount + 1);

  SplineRecord mixed;
  mixed.m_flags = 8;
  mixed.m_degree = 3;
  mixed.m_controlPoints = controls;
  mixed.m_knots = knots;
  mixed.m_fitPoints = oversizedFitPoints;
  RS_Graphic imported;
  importDxf(imported, mixed, "fit_budget_mixed_import_over_limit");
  RS_Spline *importedSpline = onlySpline(imported);
  REQUIRE(importedSpline->validate());
  CHECK(importedSpline->getData().fitPoints.empty());
  checkSameVectors(importedSpline->getData().controlPoints, controls);
  CHECK(importedSpline->getData().knotslist == knots);
  CHECK_FALSE(importedSpline->hasCurrentFitDefinition());
  const auto expected = exactCurve(mixed, 512);
  const auto importedCurve = splineCurve(*importedSpline, 512);
  CHECK(curveDistance(expected, importedCurve) < 1.0e-12);

  RS_SplineData oversizedData{3, false};
  oversizedData.controlPoints = controls;
  oversizedData.knotslist = knots;
  oversizedData.weights.assign(controls.size(), 1.0);
  oversizedData.fitPoints = oversizedFitPoints;
  RS_Spline oversizedSource{nullptr, oversizedData};
  REQUIRE(oversizedSource.validate());
  REQUIRE(oversizedSource.hasCurrentFitDefinition());
  const auto writeExpected = splineCurve(oversizedSource, 512);

  RS_Graphic sourceGraphic;
  sourceGraphic.initForNewDocument();
  sourceGraphic.addEntity(new RS_Spline(&sourceGraphic, oversizedData));
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const auto &[format, suffix] : formats) {
    INFO(suffix);
    const std::string path = tempPath("fit_budget_write_fallback_" + suffix);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(sourceGraphic, QString::fromStdString(path),
                                format));
    }
    CHECK(std::filesystem::file_size(path) > 0);

    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    const RS2::FormatType readFormat =
        format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG;
    importFile(reopened, path, readFormat, &written);
    std::filesystem::remove(path);
    REQUIRE(written.size() == 1);
    checkSameVectors(written.front().m_controlPoints, controls);
    CHECK(written.front().m_knots == knots);
    CHECK(written.front().m_fitPoints.empty());
    RS_Spline *reopenedSpline = onlySpline(reopened);
    REQUIRE(reopenedSpline->validate());
    CHECK(reopenedSpline->getData().fitPoints.empty());
    checkSameVectors(reopenedSpline->getData().controlPoints, controls);
    CHECK(curveDistance(writeExpected, splineCurve(*reopenedSpline, 512)) <
          1.0e-12);
  }
}
