/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Spline-points control and fit geometry through DWG, cut pieces and ODA-converted files.

#include "lc_dxf_closed_spline_fixture.h"

#ifdef DWGSUPPORT
TEST_CASE("DWG preserves tangent-constrained spline-points as exact control splines",
          "[dwg][filter][spline-points][fit-points][roundtrip]") {
  ensureSettings();
  const std::vector<std::vector<RS_Vector>> fitPointSets{
      {{0.0, 0.0}, {2.0, 3.0}, {5.0, 0.0}},
      {{0.0, 0.0}, {2.0, 3.0}, {5.0, 4.0}, {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 4.0}, {3.0, 5.0}, {6.0, 2.0}, {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {2.0, 4.0}, {4.0, 4.0}, {6.0, 2.0},
       {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {2.0, 4.0}, {3.0, 2.0}, {4.0, 1.0},
       {5.0, 4.0}, {6.0, 3.0}, {8.0, 0.0}},
  };

  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  for (const int tangentMode : {0, 1, 2}) {
    const bool constrainStart = tangentMode != 2;
    const bool constrainEnd = tangentMode != 1;
    for (const auto& fitPoints : fitPointSets) {
      CAPTURE(fitPoints.size());
      LC_SplinePointsData initialData{false, false};
      initialData.splinePoints = fitPoints;
      initialData.fitTolerance = 1.0e-8;
      LC_SplinePoints initial{nullptr, initialData};
      LC_CurveJet startJet;
      LC_CurveJet endJet;
      REQUIRE(initial.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                     startJet));
      const double endParameter = static_cast<double>(initial.getSegmentCount());
      REQUIRE(initial.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left,
                                     endJet));

      LC_SplinePointsData sourceData = initial.getData();
      sourceData.fitTangentsConstrained = true;
      sourceData.fitStartTangent = constrainStart
          ? startJet.first : RS_Vector{0.0, 0.0, 0.0};
      sourceData.fitEndTangent = constrainEnd
          ? endJet.first : RS_Vector{0.0, 0.0, 0.0};
      LC_SplinePoints source{nullptr, sourceData};
      REQUIRE(source.fitTangentsMatchCurve());
      RS_Graphic graphic;
      graphic.initForNewDocument();
      auto* stored = new LC_SplinePoints(&graphic, source.getData());
      graphic.addEntity(stored);

      for (const auto& [format, suffix] : formats) {
        INFO(suffix);
        INFO(tangentMode);
        INFO(fitPoints.size());
        const std::string pointSuffix = std::to_string(fitPoints.size()) + "pt";
        const std::string path = tempPath("tangent_spline_points_" + suffix +
            "_mode" + std::to_string(tangentMode) + "_" + pointSuffix);
        std::remove(path.c_str());
        {
          RS_FilterDXFRW writer;
          REQUIRE(writer.fileExport(graphic, QString::fromStdString(path),
                                    format));
        }
        preserveSplineDwgFixture(
            path, "control-net-mode" + std::to_string(tangentMode) + "-" +
                      pointSuffix + "-" + suffix + ".dwg");
        RS_Graphic reopened;
        std::vector<SplineRecord> written;
        importFile(reopened, path, RS2::FormatDWG, &written);
        std::filesystem::remove(path);

        REQUIRE(written.size() == 1);
        CHECK(written.front().m_scenario == 1);
        CHECK(written.front().m_degree == 2);
        CHECK(written.front().m_fitPoints.empty());
        checkSameVectors(written.front().m_controlPoints,
                         source.getControlPoints());
        CHECK_FALSE(written.front().m_tangentStart.magnitude() > 0.0);
        CHECK_FALSE(written.front().m_tangentEnd.magnitude() > 0.0);

        REQUIRE(reopened.count() == 1);
        auto* reopenedSpline = dynamic_cast<LC_SplinePoints*>(*reopened.begin());
        REQUIRE(reopenedSpline != nullptr);
        CHECK_FALSE(reopenedSpline->getData().fitTangentsConstrained);
        CHECK(stored->fitTangentsMatchCurve());
        REQUIRE(reopenedSpline->getSegmentCount() == source.getSegmentCount());
        for (int i = 0; i <= 100; ++i) {
          const double parameter = static_cast<double>(source.getSegmentCount()) *
                                   i / 100.0;
          const auto side = i == 100 ? LC_CurveEvaluationSide::Left
                                     : LC_CurveEvaluationSide::Right;
          LC_CurveJet sourceJet;
          LC_CurveJet reopenedJet;
          REQUIRE(source.tryEvaluateJet(parameter, side, sourceJet));
          REQUIRE(reopenedSpline->tryEvaluateJet(parameter, side, reopenedJet));
          CHECK(reopenedJet.point.distanceTo(sourceJet.point) < 1.0e-10);
        }
      }
    }
  }
}

TEST_CASE("DWG round-trips closed spline-points control geometry",
          "[dwg][filter][spline-points][closed][roundtrip]") {
  ensureSettings();
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  for (const auto& controlPoints : closedSplinePointControlSets()) {
    INFO(controlPoints.size());
    LC_SplinePointsData data{true, true};
    data.useControlPoints = true;
    data.controlPoints = controlPoints;
    LC_SplinePoints source{nullptr, data};
    REQUIRE(source.getSegmentCount() == data.controlPoints.size());
    std::vector<RS_Vector> sourceCurve;
    for (int i = 0; i <= 500; ++i) {
      const double parameter =
          static_cast<double>(source.getSegmentCount()) * i / 500.0;
      const auto side = i == 500 ? LC_CurveEvaluationSide::Left
                                 : LC_CurveEvaluationSide::Right;
      LC_CurveJet jet;
      REQUIRE(source.tryEvaluateJet(parameter, side, jet));
      sourceCurve.push_back(jet.point);
    }

    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* stored = new LC_SplinePoints(&graphic, data);
    graphic.addEntity(stored);
    for (const auto& [format, version] : formats) {
      INFO(version);
      const std::string pointCount = std::to_string(controlPoints.size()) + "pt";
      const std::string path = tempPath("closed-control-net-" + pointCount +
                                        "-" + version);
      std::remove(path.c_str());
      {
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
      }
      preserveSplineDwgFixture(path, "closed-control-" + pointCount + "-" +
                                        version + ".dwg");
      RS_Graphic reopened;
      std::vector<SplineRecord> written;
      importFile(reopened, path, RS2::FormatDWG, &written);
      std::filesystem::remove(path);

      REQUIRE(written.size() == 1);
      CHECK(written.front().m_scenario == 1);
      CHECK(written.front().m_degree == 2);
      CHECK((written.front().m_flags & 0x1) != 0);
      CHECK((written.front().m_flags & 0x2) != 0);
      auto periodicControls = controlPoints;
      periodicControls.push_back(controlPoints[0]);
      periodicControls.push_back(controlPoints[1]);
      checkSameVectors(written.front().m_controlPoints, periodicControls);
      REQUIRE(written.front().m_knots.size() == periodicControls.size() + 3);
      for (size_t i = 0; i < written.front().m_knots.size(); ++i)
        CHECK(written.front().m_knots[i] == static_cast<double>(i));
      REQUIRE(reopened.count() == 1);
      auto* reopenedSpline = dynamic_cast<LC_SplinePoints*>(*reopened.begin());
      REQUIRE(reopenedSpline != nullptr);
      CHECK(reopenedSpline->isClosed());
      CHECK(reopenedSpline->getData().useControlPoints);
      CHECK_FALSE(reopenedSpline->getData().cut);
      std::vector<RS_Vector> reopenedCurve;
      for (int i = 0; i <= 500; ++i) {
        const double parameter =
            static_cast<double>(reopenedSpline->getSegmentCount()) * i / 500.0;
        const auto side = i == 500 ? LC_CurveEvaluationSide::Left
                                   : LC_CurveEvaluationSide::Right;
        LC_CurveJet jet;
        REQUIRE(reopenedSpline->tryEvaluateJet(parameter, side, jet));
        reopenedCurve.push_back(jet.point);
      }
      REQUIRE(reopenedCurve.size() == sourceCurve.size());
      for (size_t i = 0; i < sourceCurve.size(); ++i)
        CHECK(reopenedCurve[i].distanceTo(sourceCurve[i]) < 1.0e-10);
    }
  }
}

TEST_CASE("DWG round-trips both pieces of a cut spline-points curve",
          "[dwg][filter][spline-points][cut][roundtrip]") {
  ensureSettings();
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  const auto sample = [](const LC_SplinePoints& spline) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= 400; ++i) {
      const bool atEnd = i == 400;
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / 400.0,
          atEnd ? LC_CurveEvaluationSide::Left : LC_CurveEvaluationSide::Right,
          jet));
      points.push_back(jet.point);
    }
    return points;
  };
  const std::vector<std::vector<RS_Vector>> controlSets{
      {{0.0, 0.0}, {3.0, 4.0}, {7.0, 0.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {6.0, -1.0}, {10.0, 1.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, -1.0}, {8.0, 3.0}, {11.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {3.0, 5.0}, {5.0, 1.0},
       {7.0, -2.0}, {9.0, 3.0}, {12.0, 0.0}},
  };
  const std::array<double, 3> cutFractions{0.25, 0.5, 0.75};
  for (size_t caseIndex = 0; caseIndex < controlSets.size(); ++caseIndex) {
    CAPTURE(caseIndex, controlSets[caseIndex].size());
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controlSets[caseIndex];
    LC_SplinePoints original{nullptr, data};

    const double domain = static_cast<double>(original.getSegmentCount());
    for (const double usedFraction : cutFractions) {
      LC_SplinePoints candidate{nullptr, data};
      LC_CurveJet cutJet;
      REQUIRE(candidate.tryEvaluateJet(domain * usedFraction,
                                       LC_CurveEvaluationSide::Right,
                                       cutJet));
      std::unique_ptr<LC_SplinePoints> candidateRight(candidate.cut(cutJet.point));
      REQUIRE(candidateRight);
      LC_SplinePoints left{nullptr, candidate.getData()};
      CHECK(left.getData().cut);
      CHECK(candidateRight->getData().cut);
      const std::array<std::vector<RS_Vector>, 2> expected{
          sample(left), sample(*candidateRight)};

      RS_Graphic graphic;
      graphic.initForNewDocument();
      graphic.addEntity(new LC_SplinePoints(&graphic, left.getData()));
      graphic.addEntity(new LC_SplinePoints(&graphic, candidateRight->getData()));
      for (const auto& [format, version] : formats) {
        INFO(version);
        INFO(usedFraction);
        const std::string fractionLabel = std::to_string(static_cast<int>(usedFraction * 100));
        const std::string pointCount = std::to_string(data.controlPoints.size()) + "pt";
        const std::string path = tempPath("cut-control-net-" + pointCount + "-q" +
                                           fractionLabel + "-" + version);
        std::remove(path.c_str());
        {
          RS_FilterDXFRW writer;
          REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
        }
        preserveSplineDwgFixture(path, "cut-control-" + pointCount + "-q" +
                                          fractionLabel + "-" + version +
                                          ".dwg");
        RS_Graphic reopened;
        std::vector<SplineRecord> written;
        importFile(reopened, path, RS2::FormatDWG, &written);
        std::filesystem::remove(path);

        REQUIRE(written.size() == 2);
        REQUIRE(reopened.count() == 2);
        std::array<bool, 2> matched{false, false};
        for (RS_Entity* entity : reopened) {
          auto* spline = dynamic_cast<LC_SplinePoints*>(entity);
          REQUIRE(spline != nullptr);
          const auto actual = sample(*spline);
          const double d0 = curveDistance(expected[0], actual);
          const double d1 = curveDistance(expected[1], actual);
          const size_t match = d0 <= d1 ? 0 : 1;
          CHECK_FALSE(matched[match]);
          matched[match] = true;
          CHECK(std::min(d0, d1) < 1.0e-10);
        }
        CHECK(matched[0]);
        CHECK(matched[1]);
      }
    }
  }

}

TEST_CASE("DWG round-trips a closed spline-points curve cut at its seam",
          "[dwg][filter][spline-points][closed][cut][roundtrip]") {
  ensureSettings();
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  const std::array<double, 3> cutFractions{0.25, 0.5, 0.75};
  const auto sample = [](const LC_SplinePoints& spline) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= 600; ++i) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / 600.0,
          i == 600 ? LC_CurveEvaluationSide::Left
                   : LC_CurveEvaluationSide::Right, jet));
      points.push_back(jet.point);
    }
    return points;
  };

  for (const auto& controlPoints : closedSplinePointControlSets()) {
    CAPTURE(controlPoints.size());
    LC_SplinePointsData data{true, false};
    data.useControlPoints = true;
    data.controlPoints = controlPoints;
    LC_SplinePoints original{nullptr, data};
    const double domain = static_cast<double>(original.getSegmentCount());
    for (const double usedFraction : cutFractions) {
      auto candidate = std::make_unique<LC_SplinePoints>(nullptr, data);
      LC_CurveJet cutJet;
      REQUIRE(candidate->tryEvaluateJet(domain * usedFraction,
                                       LC_CurveEvaluationSide::Right, cutJet));
      const auto* right = candidate->cut(cutJet.point);
      CHECK(right == nullptr);
      delete right;
      REQUIRE_FALSE(candidate->isClosed());
      CHECK(candidate->getData().cut);
      INFO(usedFraction);
      const auto expected = sample(*candidate);

      RS_Graphic graphic;
      graphic.initForNewDocument();
      graphic.addEntity(new LC_SplinePoints(&graphic, candidate->getData()));
      for (const auto& [format, version] : formats) {
        INFO(version);
        const std::string pointCount = std::to_string(controlPoints.size()) + "pt";
        const std::string fractionLabel = std::to_string(static_cast<int>(usedFraction * 100));
        const std::string path = tempPath("closed-cut-control-" + pointCount + "-q" +
                                           fractionLabel + "-" + version);
        std::remove(path.c_str());
        {
          RS_FilterDXFRW writer;
          REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
        }
        preserveSplineDwgFixture(
            path, "closed-cut-control-" + pointCount + "-q" + fractionLabel +
                      "-" + version + ".dwg");
        RS_Graphic reopened;
        std::vector<SplineRecord> written;
        importFile(reopened, path, RS2::FormatDWG, &written);
        std::filesystem::remove(path);

        REQUIRE(written.size() == 1);
        CHECK((written.front().m_flags & 0x3) == 0);
        REQUIRE(reopened.count() == 1);
        auto* spline = dynamic_cast<LC_SplinePoints*>(*reopened.begin());
        REQUIRE(spline != nullptr);
        CHECK_FALSE(spline->isClosed());
        CHECK(curveDistance(expected, sample(*spline)) < 1.0e-10);
      }
    }
  }
}

TEST_CASE("DWG writes cut fit-point splines from their authoritative control nets",
          "[dwg][filter][spline-points][fit-points][cut][roundtrip]") {
  ensureSettings();
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  const std::vector<std::vector<RS_Vector>> fitPointSets{
      {{0.0, 0.0}, {2.0, 4.0}, {6.0, -1.0}, {10.0, 1.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, -1.0}, {8.0, 3.0}, {11.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {3.0, 5.0}, {5.0, 1.0},
       {7.0, -2.0}, {9.0, 3.0}, {12.0, 0.0}},
      {{0.0, 0.0}, {1.0, 2.0}, {2.0, 4.0}, {3.5, 3.0}, {5.0, 1.0},
       {6.5, -1.0}, {8.0, 0.0}, {10.0, 2.0}, {12.0, 0.0}},
      {{0.0, 0.0}, {1.0, 2.0}, {2.0, 4.0}, {3.5, 3.0}, {5.0, 1.0},
       {6.5, -1.0}, {8.0, 0.0}, {9.0, 2.5}, {10.0, 4.0}, {11.0, 2.0},
       {13.0, 0.0}},
  };
  const std::array<double, 3> cutFractions{0.25, 0.5, 0.75};
  const auto sample = [](const LC_SplinePoints& spline) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= 400; ++i) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / 400.0,
          i == 400 ? LC_CurveEvaluationSide::Left
                   : LC_CurveEvaluationSide::Right, jet));
      points.push_back(jet.point);
    }
    return points;
  };

  for (const auto& fitPoints : fitPointSets) {
    CAPTURE(fitPoints.size());
    LC_SplinePointsData data{false, false};
    data.splinePoints = fitPoints;
    LC_SplinePoints source{nullptr, data};
    const double domain = static_cast<double>(source.getSegmentCount());
    for (const double fraction : cutFractions) {
      INFO(fraction);
      LC_SplinePoints candidate{nullptr, data};
      LC_CurveJet cutJet;
      REQUIRE(candidate.tryEvaluateJet(domain * fraction,
                                       LC_CurveEvaluationSide::Right, cutJet));
      std::unique_ptr<LC_SplinePoints> right(candidate.cut(cutJet.point));
      REQUIRE(right);
      LC_SplinePoints left{nullptr, candidate.getData()};
      CHECK(left.getData().cut);
      CHECK(right->getData().cut);
      const std::array<std::vector<RS_Vector>, 2> expected{sample(left), sample(*right)};

      RS_Graphic graphic;
      graphic.initForNewDocument();
      graphic.addEntity(new LC_SplinePoints(&graphic, left.getData()));
      graphic.addEntity(new LC_SplinePoints(&graphic, right->getData()));
      for (const auto& [format, version] : formats) {
        INFO(version);
        const std::string pointCount = std::to_string(fitPoints.size()) + "pt";
        const std::string fractionLabel = std::to_string(static_cast<int>(fraction * 100));
        const std::string path = tempPath("cut-fit-control-net-" + pointCount + "-q" +
                                           fractionLabel + "-" + version);
        std::remove(path.c_str());
        {
          RS_FilterDXFRW writer;
          REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
        }
        preserveSplineDwgFixture(path, "cut-fit-control-" + pointCount + "-q" +
                                          fractionLabel + "-" + version +
                                          ".dwg");
        RS_Graphic reopened;
        std::vector<SplineRecord> written;
        importFile(reopened, path, RS2::FormatDWG, &written);
        std::filesystem::remove(path);

        REQUIRE(written.size() == 2);
        for (const auto& record : written) {
          CHECK(record.m_scenario == 1);
          CHECK(record.m_fitPoints.empty());
        }
        REQUIRE(reopened.count() == 2);
        std::array<bool, 2> matched{false, false};
        for (RS_Entity* entity : reopened) {
          auto* spline = dynamic_cast<LC_SplinePoints*>(entity);
          REQUIRE(spline != nullptr);
          const auto actual = sample(*spline);
          const double d0 = curveDistance(expected[0], actual);
          const double d1 = curveDistance(expected[1], actual);
          const size_t match = d0 <= d1 ? 0 : 1;
          CHECK_FALSE(matched[match]);
          matched[match] = true;
          CHECK(std::min(d0, d1) < 1.0e-10);
        }
        CHECK(matched[0]);
        CHECK(matched[1]);
      }
    }
  }
}

TEST_CASE("ODA-converted spline-point control DWGs preserve evaluated geometry",
          "[external][oda][dwg][spline-points][geometry]") {
  const char* outputDirectory =
      std::getenv("LIBRECAD_TANGENT_SPLINE_ODA_DXF_DIR");
  if (outputDirectory == nullptr || *outputDirectory == '\0')
    SKIP("Set LIBRECAD_TANGENT_SPLINE_ODA_DXF_DIR to converted ODA DXFs");
  ensureSettings();

  const std::vector<std::vector<RS_Vector>> fitPointSets{
      {{0.0, 0.0}, {2.0, 3.0}, {5.0, 0.0}},
      {{0.0, 0.0}, {2.0, 3.0}, {5.0, 4.0}, {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 4.0}, {3.0, 5.0}, {6.0, 2.0}, {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {2.0, 4.0}, {4.0, 4.0}, {6.0, 2.0},
       {8.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {2.0, 4.0}, {3.0, 2.0}, {4.0, 1.0},
       {5.0, 4.0}, {6.0, 3.0}, {8.0, 0.0}},
  };
  const std::vector<std::pair<std::string, std::string>> versions{
      {"dwg-r2000", "R2000"}, {"dwg-r2004", "R2004"},
      {"dwg-r2007", "R2007"}, {"dwg-r2010", "R2010"},
      {"dwg-r2013", "R2013"}, {"dwg-r2018", "R2018"},
  };

  for (const int tangentMode : {0, 1, 2}) {
    const bool constrainStart = tangentMode != 2;
    const bool constrainEnd = tangentMode != 1;
    for (const auto& fitPoints : fitPointSets) {
      LC_SplinePointsData initialData{false, false};
      initialData.splinePoints = fitPoints;
      initialData.fitTolerance = 1.0e-8;
      LC_SplinePoints initial{nullptr, initialData};
      LC_CurveJet startJet;
      LC_CurveJet endJet;
      REQUIRE(initial.tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right,
                                     startJet));
      const double endParameter = static_cast<double>(initial.getSegmentCount());
      REQUIRE(initial.tryEvaluateJet(endParameter, LC_CurveEvaluationSide::Left,
                                     endJet));
      LC_SplinePointsData sourceData = initial.getData();
      sourceData.fitTangentsConstrained = true;
      sourceData.fitStartTangent = constrainStart
          ? startJet.first : RS_Vector{0.0, 0.0, 0.0};
      sourceData.fitEndTangent = constrainEnd
          ? endJet.first : RS_Vector{0.0, 0.0, 0.0};
      LC_SplinePoints source{nullptr, sourceData};
      REQUIRE(source.fitTangentsMatchCurve());

      std::vector<RS_Vector> expected;
      for (int i = 0; i <= 2000; ++i) {
        const double parameter =
            static_cast<double>(source.getSegmentCount()) * i / 2000.0;
        const auto side = i == 2000 ? LC_CurveEvaluationSide::Left
                                    : LC_CurveEvaluationSide::Right;
        LC_CurveJet jet;
        REQUIRE(source.tryEvaluateJet(parameter, side, jet));
        expected.push_back(jet.point);
      }

      for (const auto& [version, label] : versions) {
        INFO(label);
        INFO(tangentMode);
        INFO(fitPoints.size());
        const std::string name = "control-net-mode" +
            std::to_string(tangentMode) + "-" +
            std::to_string(fitPoints.size()) + "pt-" + version + ".dxf";
        const auto path = std::filesystem::path(outputDirectory) / name;
        REQUIRE(std::filesystem::exists(path));
        RS_Graphic converted;
        std::vector<SplineRecord> records;
        importFile(converted, path.string(), RS2::FormatDXFRW, &records);
        REQUIRE(records.size() == 1);
        REQUIRE(converted.count() == 1);

        std::vector<RS_Vector> actual;
        auto* entity = *converted.begin();
        if (auto* splinePoints = dynamic_cast<LC_SplinePoints*>(entity)) {
          for (int i = 0; i <= 2000; ++i) {
            const double parameter =
                static_cast<double>(splinePoints->getSegmentCount()) * i / 2000.0;
            const auto side = i == 2000 ? LC_CurveEvaluationSide::Left
                                        : LC_CurveEvaluationSide::Right;
            LC_CurveJet jet;
            REQUIRE(splinePoints->tryEvaluateJet(parameter, side, jet));
            actual.push_back(jet.point);
          }
        } else if (auto* spline = dynamic_cast<RS_Spline*>(entity)) {
          actual = splineCurve(*spline, 2000);
        } else {
          FAIL("ODA-converted SPLINE imported as an unexpected entity type");
        }
        CHECK(curveDistance(expected, actual) < 1.0e-6);
      }
    }
  }

  for (const auto& controlPoints : closedSplinePointControlSets()) {
    INFO(controlPoints.size());
    LC_SplinePointsData closedData{true, true};
    closedData.useControlPoints = true;
    closedData.controlPoints = controlPoints;
    LC_SplinePoints closedSource{nullptr, closedData};
    std::vector<RS_Vector> closedExpected;
    for (int i = 0; i <= 2000; ++i) {
      const double parameter =
          static_cast<double>(closedSource.getSegmentCount()) * i / 2000.0;
      const auto side = i == 2000 ? LC_CurveEvaluationSide::Left
                                  : LC_CurveEvaluationSide::Right;
      LC_CurveJet jet;
      REQUIRE(closedSource.tryEvaluateJet(parameter, side, jet));
      closedExpected.push_back(jet.point);
    }
    const std::string pointCount = std::to_string(controlPoints.size()) + "pt";
    for (const auto& [version, label] : versions) {
      INFO(label);
      const auto path = std::filesystem::path(outputDirectory) /
                        ("closed-control-" + pointCount + "-" + version +
                         ".dxf");
      REQUIRE(std::filesystem::exists(path));
      RS_Graphic converted;
      std::vector<SplineRecord> records;
      importFile(converted, path.string(), RS2::FormatDXFRW, &records);
      REQUIRE(records.size() == 1);
      CHECK((records.front().m_flags & 0x1) != 0);
      CHECK((records.front().m_flags & 0x2) != 0);
      REQUIRE(converted.count() == 1);
      std::vector<RS_Vector> actual;
      auto* entity = *converted.begin();
      if (auto* splinePoints = dynamic_cast<LC_SplinePoints*>(entity)) {
        REQUIRE(splinePoints->isClosed());
        for (int i = 0; i <= 2000; ++i) {
          const double parameter =
              static_cast<double>(splinePoints->getSegmentCount()) * i / 2000.0;
          const auto side = i == 2000 ? LC_CurveEvaluationSide::Left
                                      : LC_CurveEvaluationSide::Right;
          LC_CurveJet jet;
          REQUIRE(splinePoints->tryEvaluateJet(parameter, side, jet));
          actual.push_back(jet.point);
        }
      } else if (auto* spline = dynamic_cast<RS_Spline*>(entity)) {
        actual = splineCurve(*spline, 2000);
      } else {
        FAIL("ODA-converted closed SPLINE imported as an unexpected entity type");
      }
      CHECK(curveDistance(closedExpected, actual) < 1.0e-5);
    }
  }
}

TEST_CASE("ODA-converted cut spline-point DWGs preserve both piece geometries",
          "[external][oda][dwg][spline-points][cut][geometry]") {
  const char* outputDirectory = std::getenv("LIBRECAD_OFFSET_CUT_ODA_DXF_DIR");
  if (outputDirectory == nullptr || *outputDirectory == '\0')
    SKIP("Set LIBRECAD_OFFSET_CUT_ODA_DXF_DIR to converted cut-spline DXFs");
  ensureSettings();

  const std::vector<std::vector<RS_Vector>> controlSets{
      {{0.0, 0.0}, {3.0, 4.0}, {7.0, 0.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {6.0, -1.0}, {10.0, 1.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, -1.0}, {8.0, 3.0}, {11.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {3.0, 5.0}, {5.0, 1.0},
       {7.0, -2.0}, {9.0, 3.0}, {12.0, 0.0}},
  };
  const std::array<double, 3> cutFractions{0.25, 0.5, 0.75};
  const std::vector<std::pair<std::string, std::string>> versions{
      {"dwg-r2000", "R2000"}, {"dwg-r2004", "R2004"},
      {"dwg-r2007", "R2007"}, {"dwg-r2010", "R2010"},
      {"dwg-r2013", "R2013"}, {"dwg-r2018", "R2018"},
  };
  const auto sampleSplinePoints = [](const LC_SplinePoints& spline) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= 1000; ++i) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / 1000.0,
          i == 1000 ? LC_CurveEvaluationSide::Left
                    : LC_CurveEvaluationSide::Right, jet));
      points.push_back(jet.point);
    }
    return points;
  };

  for (size_t caseIndex = 0; caseIndex < controlSets.size(); ++caseIndex) {
    CAPTURE(caseIndex, controlSets[caseIndex].size());
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints = controlSets[caseIndex];
    LC_SplinePoints source{nullptr, data};
    const double domain = static_cast<double>(source.getSegmentCount());
    for (const double fraction : cutFractions) {
      LC_SplinePoints candidate{nullptr, data};
      LC_CurveJet cutJet;
      REQUIRE(candidate.tryEvaluateJet(domain * fraction,
                                       LC_CurveEvaluationSide::Right, cutJet));
      std::unique_ptr<LC_SplinePoints> candidateRight(candidate.cut(cutJet.point));
      REQUIRE(candidateRight);
      LC_SplinePoints left{nullptr, candidate.getData()};
      const std::array<std::vector<RS_Vector>, 2> expected{
          sampleSplinePoints(left), sampleSplinePoints(*candidateRight)};
      const std::string pointCount = std::to_string(data.controlPoints.size()) + "pt";
      const std::string fractionLabel = std::to_string(static_cast<int>(fraction * 100));

      for (const auto& [version, label] : versions) {
        INFO(label);
        INFO(fraction);
        const auto path = std::filesystem::path(outputDirectory) /
            ("cut-control-" + pointCount + "-q" + fractionLabel + "-" + version + ".dxf");
        REQUIRE(std::filesystem::exists(path));
        RS_Graphic converted;
        std::vector<SplineRecord> records;
        importFile(converted, path.string(), RS2::FormatDXFRW, &records);
        REQUIRE(records.size() == 2);
        REQUIRE(converted.count() == 2);
        std::array<bool, 2> matched{false, false};
        for (RS_Entity* entity : converted) {
          std::vector<RS_Vector> actual;
          if (auto* splinePoints = dynamic_cast<LC_SplinePoints*>(entity)) {
            actual = sampleSplinePoints(*splinePoints);
          } else if (auto* spline = dynamic_cast<RS_Spline*>(entity)) {
            actual = splineCurve(*spline, 1000);
          } else {
            FAIL("ODA-converted cut SPLINE imported as an unexpected entity type");
          }
          const double d0 = curveDistance(expected[0], actual);
          const double d1 = curveDistance(expected[1], actual);
          const size_t match = d0 <= d1 ? 0 : 1;
          CHECK_FALSE(matched[match]);
          matched[match] = true;
          CHECK(std::min(d0, d1) < 5.0e-6);
        }
        CHECK(matched[0]);
        CHECK(matched[1]);
      }
    }
  }

  for (const auto& controlPoints : closedSplinePointControlSets()) {
    CAPTURE(controlPoints.size());
    LC_SplinePointsData data{true, false};
    data.useControlPoints = true;
    data.controlPoints = controlPoints;
    LC_SplinePoints source{nullptr, data};
    const double domain = static_cast<double>(source.getSegmentCount());
    for (const double fraction : cutFractions) {
      auto candidate = std::make_unique<LC_SplinePoints>(nullptr, data);
      LC_CurveJet cutJet;
      REQUIRE(candidate->tryEvaluateJet(domain * fraction,
                                       LC_CurveEvaluationSide::Right, cutJet));
      const auto* right = candidate->cut(cutJet.point);
      CHECK(right == nullptr);
      delete right;
      REQUIRE_FALSE(candidate->isClosed());
      CHECK(candidate->getData().cut);
      const auto expected = sampleSplinePoints(*candidate);
      const std::string pointCount = std::to_string(controlPoints.size()) + "pt";
      const std::string fractionLabel = std::to_string(static_cast<int>(fraction * 100));

      for (const auto& [version, label] : versions) {
        INFO(label);
        INFO(fraction);
        const auto path = std::filesystem::path(outputDirectory) /
            ("closed-cut-control-" + pointCount + "-q" + fractionLabel + "-" + version + ".dxf");
        REQUIRE(std::filesystem::exists(path));
        RS_Graphic converted;
        std::vector<SplineRecord> records;
        importFile(converted, path.string(), RS2::FormatDXFRW, &records);
        REQUIRE(records.size() == 1);
        CHECK((records.front().m_flags & 0x3) == 0x3);
        REQUIRE(converted.count() == 1);
        std::vector<RS_Vector> actual;
        if (auto* splinePoints = dynamic_cast<LC_SplinePoints*>(*converted.begin())) {
          CHECK_FALSE(splinePoints->isClosed());
          actual = sampleSplinePoints(*splinePoints);
        } else if (auto* spline = dynamic_cast<RS_Spline*>(*converted.begin())) {
          actual = splineCurve(*spline, 1000);
        } else {
          FAIL("ODA-converted closed-cut SPLINE imported as an unexpected entity type");
        }
        CHECK(curveDistance(expected, actual) < 1.0e-5);
      }
    }
  }
}

TEST_CASE(
    "Closed fit-point spline-points preserve geometry in file round trips",
    "[dxf][dwg][filter][spline-points][fit-points][closed][roundtrip]") {
  ensureSettings();
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},         {RS2::FormatDWG, "dwg-r2000"},
      {RS2::FormatDWG2004, "dwg-r2004"}, {RS2::FormatDWG2007, "dwg-r2007"},
      {RS2::FormatDWG2010, "dwg-r2010"}, {RS2::FormatDWG2013, "dwg-r2013"},
      {RS2::FormatDWG2018, "dwg-r2018"},
  };
  LC_SplinePointsData data{true, false};
  data.splinePoints = {
      {0.0, 0.0}, {3.0, -1.0}, {5.0, 2.0}, {3.0, 5.0}, {-1.0, 3.0}};
  LC_SplinePoints source{nullptr, data};
  REQUIRE(source.isClosed());
  const auto sampleFit = [](const LC_SplinePoints &spline, int count) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= count; ++i) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / count,
                                    i == count ? LC_CurveEvaluationSide::Left
                                               : LC_CurveEvaluationSide::Right,
                                    jet));
      points.push_back(jet.point);
    }
    return points;
  };
  const auto expected = sampleFit(source, 1200);

  RS_Graphic graphic;
  graphic.initForNewDocument();
  graphic.addEntity(new LC_SplinePoints(&graphic, data));
  for (const auto &[format, version] : formats) {
    INFO(version);
    const std::string path = tempPath("closed_fit_spline_points_" + version);
    std::remove(path.c_str());
    {
      RS_FilterDXFRW writer;
      REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
    }
    if (format != RS2::FormatDXFRW)
      preserveSplineDwgFixture(path,
                               "closed-fit-spline-points-" + version + ".dwg");
    RS_Graphic reopened;
    std::vector<SplineRecord> written;
    importFile(reopened, path,
               format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG,
               &written);
    std::filesystem::remove(path);
    REQUIRE(written.size() == 1);
    if (format != RS2::FormatDXFRW)
      CHECK(written.front().m_scenario == 1);
    CHECK((written.front().m_flags & 0x3) == 0x3);
    CHECK(written.front().m_fitPoints.empty());
    REQUIRE(reopened.count() == 1);
    auto *received = dynamic_cast<LC_SplinePoints *>(*reopened.begin());
    REQUIRE(received);
    CHECK(received->isClosed());
    CHECK(curveDistance(expected, sampleFit(*received, 1200)) < 1.0e-9);

    const char *odaDirectory =
        std::getenv("LIBRECAD_CLOSED_SPLINEPOINTS_ODA_DXF_DIR");
    if (format != RS2::FormatDXFRW && odaDirectory != nullptr &&
        *odaDirectory != '\0') {
      const auto converted = std::filesystem::path(odaDirectory) /
                             ("closed-fit-spline-points-" + version + ".dxf");
      REQUIRE(std::filesystem::exists(converted));
      RS_Graphic external;
      importFile(external, converted.string(), RS2::FormatDXFRW);
      REQUIRE(external.count() == 1);
      LC_SplinePoints *externalFit = nullptr;
      RS_Spline *externalSpline = nullptr;
      for (RS_Entity *entity : external) {
        externalFit = dynamic_cast<LC_SplinePoints *>(entity);
        externalSpline = dynamic_cast<RS_Spline *>(entity);
      }
      REQUIRE((externalFit != nullptr || externalSpline != nullptr));
      const auto actual = externalFit != nullptr
                              ? sampleFit(*externalFit, 1200)
                              : splineCurve(*externalSpline, 1200);
      CHECK(curveDistance(expected, actual) < 1.0e-5);
    }
  }
}

TEST_CASE("ODA-converted cut fit-point DWGs preserve both piece geometries",
          "[external][oda][dwg][spline-points][fit-points][cut][geometry]") {
  const char* outputDirectory = std::getenv("LIBRECAD_OFFSET_CUT_ODA_DXF_DIR");
  if (outputDirectory == nullptr || *outputDirectory == '\0')
    SKIP("Set LIBRECAD_OFFSET_CUT_ODA_DXF_DIR to converted cut-spline DXFs");
  ensureSettings();
  const std::vector<std::vector<RS_Vector>> fitPointSets{
      {{0.0, 0.0}, {2.0, 4.0}, {6.0, -1.0}, {10.0, 1.0}},
      {{0.0, 0.0}, {2.0, 4.0}, {5.0, -1.0}, {8.0, 3.0}, {11.0, 0.0}},
      {{0.0, 0.0}, {1.0, 3.0}, {3.0, 5.0}, {5.0, 1.0},
       {7.0, -2.0}, {9.0, 3.0}, {12.0, 0.0}},
      {{0.0, 0.0}, {1.0, 2.0}, {2.0, 4.0}, {3.5, 3.0}, {5.0, 1.0},
       {6.5, -1.0}, {8.0, 0.0}, {10.0, 2.0}, {12.0, 0.0}},
      {{0.0, 0.0}, {1.0, 2.0}, {2.0, 4.0}, {3.5, 3.0}, {5.0, 1.0},
       {6.5, -1.0}, {8.0, 0.0}, {9.0, 2.5}, {10.0, 4.0}, {11.0, 2.0},
       {13.0, 0.0}},
  };
  const std::array<double, 3> cutFractions{0.25, 0.5, 0.75};
  const std::vector<std::pair<std::string, std::string>> versions{
      {"dwg-r2000", "R2000"}, {"dwg-r2004", "R2004"},
      {"dwg-r2007", "R2007"}, {"dwg-r2010", "R2010"},
      {"dwg-r2013", "R2013"}, {"dwg-r2018", "R2018"},
  };
  const auto sample = [](const LC_SplinePoints& spline) {
    std::vector<RS_Vector> points;
    const double end = static_cast<double>(spline.getSegmentCount());
    for (int i = 0; i <= 1000; ++i) {
      LC_CurveJet jet;
      REQUIRE(spline.tryEvaluateJet(end * i / 1000.0,
          i == 1000 ? LC_CurveEvaluationSide::Left
                    : LC_CurveEvaluationSide::Right, jet));
      points.push_back(jet.point);
    }
    return points;
  };

  for (const auto& fitPoints : fitPointSets) {
    CAPTURE(fitPoints.size());
    LC_SplinePointsData data{false, false};
    data.splinePoints = fitPoints;
    LC_SplinePoints source{nullptr, data};
    const double domain = static_cast<double>(source.getSegmentCount());
    for (const double fraction : cutFractions) {
      INFO(fraction);
      LC_SplinePoints candidate{nullptr, data};
      LC_CurveJet cutJet;
      REQUIRE(candidate.tryEvaluateJet(domain * fraction,
                                       LC_CurveEvaluationSide::Right, cutJet));
      std::unique_ptr<LC_SplinePoints> right(candidate.cut(cutJet.point));
      REQUIRE(right);
      LC_SplinePoints left{nullptr, candidate.getData()};
      const std::array<std::vector<RS_Vector>, 2> expected{sample(left), sample(*right)};
      const std::string pointCount = std::to_string(fitPoints.size()) + "pt";
      const std::string fractionLabel = std::to_string(static_cast<int>(fraction * 100));

      for (const auto& [version, label] : versions) {
        INFO(label);
        const auto path = std::filesystem::path(outputDirectory) /
            ("cut-fit-control-" + pointCount + "-q" + fractionLabel + "-" + version + ".dxf");
        REQUIRE(std::filesystem::exists(path));
        RS_Graphic converted;
        std::vector<SplineRecord> records;
        importFile(converted, path.string(), RS2::FormatDXFRW, &records);
        REQUIRE(records.size() == 2);
        REQUIRE(converted.count() == 2);
        std::array<bool, 2> matched{false, false};
        for (RS_Entity* entity : converted) {
          std::vector<RS_Vector> actual;
          if (auto* splinePoints = dynamic_cast<LC_SplinePoints*>(entity)) {
            actual = sample(*splinePoints);
          } else if (auto* spline = dynamic_cast<RS_Spline*>(entity)) {
            actual = splineCurve(*spline, 1000);
          } else {
            FAIL("ODA-converted cut fit SPLINE imported as an unexpected entity type");
          }
          const double d0 = curveDistance(expected[0], actual);
          const double d1 = curveDistance(expected[1], actual);
          const size_t match = d0 <= d1 ? 0 : 1;
          CHECK_FALSE(matched[match]);
          matched[match] = true;
          CHECK(std::min(d0, d1) < 5.0e-6);
        }
        CHECK(matched[0]);
        CHECK(matched[1]);
      }
    }
  }
}

#endif
