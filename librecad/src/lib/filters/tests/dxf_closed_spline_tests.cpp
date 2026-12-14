/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Closed, periodic and rational splines through DXF, DWG and R12 files, and their raw-net markers.

#include "lc_dxf_closed_spline_fixture.h"

TEST_CASE("A closed spline AutoCAD writes clamped keeps its curve",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  for (const int flags : {1, 9, 3, 11}) {
    INFO("group 70 flags " << flags);
    const SplineRecord source = autocadClosed(flags);
    RS_Graphic graphic;
    importDxf(graphic, source, "clamped_" + std::to_string(flags));
    RS_Spline *spline = onlySpline(graphic);

    // drawn at all
    CHECK(spline->validate());
    CHECK(spline->count() > 0);

    // as the clamped spline the data is, its ends meeting
    CHECK(spline->getData().type == RS_SplineData::SplineType::ClampedOpen);
    CHECK_FALSE(spline->isClosed());
    checkSameVectors(spline->getControlPoints(), source.m_controlPoints);
    checkSameKnots(spline->getKnotVector(), source.m_knots);
    CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(source, 2000)) < 1e-9);
    CHECK(spline->getData().m_closedFlag == ((flags & 0x1) != 0));
    CHECK(spline->getData().m_periodicFlag == ((flags & 0x2) != 0));
  }
}

TEST_CASE("A closed spline AutoCAD writes with uniform clamped knots keeps its curve",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  // validate() accepted what setClosed() made of this one, but that periodic
  // spline was another curve
  const SplineRecord source{9, 3, kClampedLoop, {0., 0., 0., 0., 0.2, 0.4, 0.6, 0.8, 1., 1., 1., 1.}};
  RS_Graphic graphic;
  importDxf(graphic, source, "clamped_uniform");
  RS_Spline *spline = onlySpline(graphic);

  CHECK(spline->validate());
  CHECK(spline->count() > 0);
  checkSameVectors(spline->getControlPoints(), source.m_controlPoints);
  checkSameKnots(spline->getKnotVector(), source.m_knots);
  CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(source, 2000)) < 1e-9);
}

TEST_CASE("A periodic spline with wrapped control points is read as a closed spline",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  const SplineRecord source = periodicWrapped();
  RS_Graphic graphic;
  importDxf(graphic, source, "periodic_wrapped");
  RS_Spline *spline = onlySpline(graphic);

  CHECK(spline->validate());
  CHECK(spline->count() > 0);
  CHECK(spline->isClosed());
  // the data is already what WrappedClosed keeps: not wrapped a second time
  checkSameVectors(spline->getControlPoints(), kPeriodicPoints);
  checkSameVectors(spline->getData().controlPoints, source.m_controlPoints);
  checkSameKnots(spline->getData().knotslist, source.m_knots);
  CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(source, 2000)) < 1e-9);
}

TEST_CASE("A closed spline LibreCAD wrote is still read as a closed spline",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  RS_Graphic graphic;
  importDxf(graphic, periodicAsLibreCadWrites(), "librecad_closed");
  RS_Spline *spline = onlySpline(graphic);

  CHECK(spline->validate());
  CHECK(spline->count() > 0);
  CHECK(spline->isClosed());
  const SplineRecord wrapped = periodicWrapped();
  checkSameVectors(spline->getData().controlPoints, wrapped.m_controlPoints);
  checkSameKnots(spline->getData().knotslist, wrapped.m_knots);
  CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(wrapped, 2000)) < 1e-9);
}

TEST_CASE("A closed spline LibreCAD 2.2.0 wrote is read as the curve it drew",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  const std::vector<RS_Vector> four(kOlderLibreCadPoints.begin(), kOlderLibreCadPoints.begin() + 4);
  struct Case {
    std::string name;
    SplineRecord source;
    std::vector<RS_Vector> points;
  };
  const std::vector<Case> cases{
      {"drawn", closedAsLibreCad220Wrote(kOlderLibreCadPoints, {0., 0., 0., 0., 1., 2., 3., 3., 3., 3.}),
       kOlderLibreCadPoints},
      {"drawn_4_points", closedAsLibreCad220Wrote(four, {0., 0., 0., 0., 1., 1., 1., 1.}), four},
      {"imported_then_closed",
       closedAsLibreCad220Wrote(kOlderLibreCadPoints, {0., 0., 0., 0., 10., 50., 60., 60., 60., 60.}),
       kOlderLibreCadPoints},
  };
  for (const Case &c : cases) {
    INFO(c.name);
    RS_Graphic graphic;
    importDxf(graphic, c.source, "librecad_2_2_0_" + c.name);
    RS_Spline *spline = onlySpline(graphic);

    CHECK(spline->validate());
    CHECK(spline->count() > 0);
    CHECK(spline->isClosed());
    CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(uniformPeriodic(c.points), 2000)) < 1e-9);
  }
}

TEST_CASE("A closed spline LibreCAD 2.2.1 wrote is read as a closed spline",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  // released 2.2.1 writes the control points wrapped, with uniform knots and
  // flags 0x1011
  const SplineRecord source = uniformPeriodic(kOlderLibreCadPoints, 4113);
  RS_Graphic graphic;
  importDxf(graphic, source, "librecad_2_2_1");
  RS_Spline *spline = onlySpline(graphic);

  CHECK(spline->validate());
  CHECK(spline->count() > 0);
  CHECK(spline->isClosed());
  checkSameVectors(spline->getData().controlPoints, source.m_controlPoints);
  CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(source, 2000)) < 1e-9);
}

TEST_CASE("An open spline with unclamped knots is drawn as its data",
          "[dxf][filter][spline][regression]") {
  ensureSettings();

  // Master read every open spline as ClampedOpen, which validate() rejects
  // for these knots, so that nothing was drawn.
  struct Case {
    std::string name;
    SplineRecord source;
  };
  const std::vector<RS_Vector> points = {{0., 0.}, {10., 15.}, {20., -5.}, {30., 10.}, {40., 0.}, {50., 20.}};
  const std::vector<Case> cases{
      {"unclamped", {8, 3, points, {0., 1., 2., 3., 4., 5., 6., 7., 8., 9.}}},
      {"clamped_at_start", {8, 3, points, {0., 0., 0., 0., 1., 3., 4., 6., 7., 9.}}},
  };
  for (const Case &c : cases) {
    INFO(c.name);
    RS_Graphic graphic;
    importDxf(graphic, c.source, "open_" + c.name);
    RS_Spline *spline = onlySpline(graphic);

    CHECK(spline->validate());
    CHECK(spline->count() > 0);
    CHECK_FALSE(spline->isClosed());
    CHECK(curveDistance(splineCurve(*spline, 2000), exactCurve(c.source, 2000)) < 1e-9);
  }
}

TEST_CASE("A closed hatch boundary spline edge is sampled on its curve",
          "[dxf][filter][spline][hatch][regression]") {
  ensureSettings();

  // DXF sets bit 0 for a closed edge, DWG bit 1 for a periodic one
  for (const int flags : {1, 2}) {
    INFO("flags " << flags);
    const SplineRecord source = autocadClosed(flags);
    const DRW_Spline data = hatchEdge(source);
    std::unique_ptr<LC_SplinePoints> edge{RS_FilterDXFRW::buildHatchSplineEdge(nullptr, &data)};
    REQUIRE(edge != nullptr);
    CHECK(edge->isClosed());
    const std::vector<RS_Vector> curve = exactCurve(source, 20000);
    REQUIRE(edge->getPoints().size() > 16);
    for (const RS_Vector &p : edge->getPoints()) {
      INFO("sample " << p);
      CHECK(distanceToPolyline(p, curve) < 1e-6);
    }
  }
}

TEST_CASE("A cubic hatch boundary spline edge with too few control points passes through them",
          "[dxf][filter][spline][hatch]") {
  ensureSettings();

  // a cubic needs 4 control points; evaluating this one read outside its
  // arrays. With 2 points the edge is their segment.
  const SplineRecord source{0, 3, {{0., 0.}, {10., 5.}}, {0., 0., 0., 0., 1., 1.}};
  const DRW_Spline data = hatchEdge(source);
  std::unique_ptr<LC_SplinePoints> edge{RS_FilterDXFRW::buildHatchSplineEdge(nullptr, &data)};
  REQUIRE(edge != nullptr);
  checkSameVectors(edge->getPoints(), source.m_controlPoints);
}

TEST_CASE("Closed splines survive a DXF and DWG round trip",
          "[dxf][dwg][filter][spline][roundtrip]") {
  ensureSettings();

  struct Case {
    std::string name;
    SplineRecord source;
  };
  const std::vector<Case> cases{{"closed", autocadClosed(9)},
                                {"periodic_clamped", autocadClosed(11)},
                                {"open_meeting_ends", autocadClosed(8)},
                                {"periodic_wrapped", periodicWrapped()},
                                {"librecad_closed", periodicAsLibreCadWrites()},
                                {"librecad_2_2_0_closed",
                                 closedAsLibreCad220Wrote(kOlderLibreCadPoints,
                                                          {0., 0., 0., 0., 1., 2., 3., 3., 3., 3.})},
                                {"librecad_2_2_1_closed", uniformPeriodic(kOlderLibreCadPoints, 4113)}};
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, ".dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, ".dwg"},
      {RS2::FormatDWG2013, "_2013.dwg"},
#endif
  };

  for (const Case &c : cases) {
    RS_Graphic first;
    importDxf(first, c.source, "rt_" + c.name);
    const RS_SplineData imported = onlySpline(first)->getData();

    for (const auto &[format, suffix] : formats) {
      INFO(c.name << suffix);
      const std::string path = tempPath("rt_" + c.name + suffix);
      std::remove(path.c_str());
      {
        RS_FilterDXFRW filter;
        REQUIRE(filter.fileExport(first, QString::fromStdString(path), format));
      }
      RS_Graphic second;
      std::vector<SplineRecord> written;
      importFile(second, path, format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG,
                 &written);
      std::remove(path.c_str());

      // what the file says: a spline LibreCAD keeps WrappedClosed is written
      // closed and periodic, any other with the flags it was read with
      REQUIRE(written.size() == 1);
      const int flags = imported.type == RS_SplineData::SplineType::WrappedClosed
                            ? 0x3
                            : (c.source.m_flags & 0x3);
      CHECK((written.front().m_flags & 0x3) == flags);
      if (imported.type != RS_SplineData::SplineType::WrappedClosed) {
        checkSameVectors(written.front().m_controlPoints, c.source.m_controlPoints);
        checkSameKnots(written.front().m_knots, c.source.m_knots);
      }

      // and what LibreCAD makes of it again
      RS_Spline *spline = onlySpline(second);
      CHECK(spline->validate());
      CHECK(spline->count() > 0);
      CHECK(spline->getData().type == imported.type);
      checkSameVectors(spline->getData().controlPoints, imported.controlPoints);
      checkSameKnots(spline->getData().knotslist, imported.knotslist);
      CHECK(spline->getData().m_closedFlag == imported.m_closedFlag);
      CHECK(spline->getData().m_periodicFlag == imported.m_periodicFlag);
    }
  }
}

TEST_CASE("High-degree rational open splines survive DXF and DWG round trips",
          "[dxf][dwg][filter][spline][high-degree][roundtrip]") {
  ensureSettings();
  struct Layout {
    int degree;
    std::vector<RS_Vector> controls;
    std::vector<double> knots;
  };
  const std::vector<Layout> layouts{
      {4,
       {{0, 0}, {18, -12}, {42, 7}, {58, 39}, {21, 54}, {-9, 24}},
       {0, 0, 0, 0, 0, 0.35, 1, 1, 1, 1, 1}},
      {6,
       {{0, 0}, {12, -8}, {26, 4}, {41, 23}, {57, 46}, {38, 61}, {9, 50},
        {-7, 19}},
       {0, 0, 0, 0, 0, 0, 0, 0.45, 1, 1, 1, 1, 1, 1, 1}},
  };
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
  for (const Layout &layout : layouts) {
    INFO("degree " << layout.degree);
    RS_SplineData data{layout.degree, false};
    data.controlPoints = layout.controls;
    data.knotslist = layout.knots;
    for (std::size_t i = 0; i < layout.controls.size(); ++i)
      data.weights.push_back(0.65 + 0.17 * static_cast<double>(i));
    RS_Spline source{nullptr, data};
    REQUIRE(source.validate());
    const auto expected = splineCurve(source, 1000);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.addEntity(new RS_Spline(&graphic, data));
    for (const auto &[format, suffix] : formats) {
      INFO(suffix);
      const std::string path =
          tempPath("high-degree-open-" + std::to_string(layout.degree) + "-" +
                   suffix);
      std::remove(path.c_str());
      {
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(graphic, QString::fromStdString(path), format));
      }
      RS_Graphic reopened;
      std::vector<SplineRecord> written;
      importFile(reopened, path,
                 format == RS2::FormatDXFRW ? RS2::FormatDXFRW
                                             : RS2::FormatDWG,
                 &written);
      std::remove(path.c_str());
      REQUIRE(written.size() == 1);
      CHECK(written.front().m_degree == layout.degree);
      checkSameVectors(written.front().m_controlPoints, layout.controls);
      checkSameKnots(written.front().m_knots, layout.knots);
      RS_Spline *received = onlySpline(reopened);
      REQUIRE(received->validate());
      CHECK(received->getDegree() == layout.degree);
      CHECK(curveDistance(expected, splineCurve(*received, 1000)) < 1.0e-9);
    }
  }
}

TEST_CASE(
    "Nonuniform rational periodic RS_Spline survives DXF and DWG round trips",
    "[dxf][dwg][filter][spline][periodic][roundtrip]") {
  ensureSettings();
  struct Layout {
    std::string name;
    int degree;
    std::vector<RS_Vector> controls;
    std::vector<double> knots;
    std::vector<double> weights;
  };
  const std::vector<Layout> layouts{
      {"linear-5ctrl",
       1,
       {{0, 0}, {20, -10}, {45, 5}, {30, 35}, {-10, 20}},
       {0, 0, 0.5, 1.1, 2.5, 4, 4}},
      {"quadratic-5ctrl",
       2,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}},
       {0, 0, 0, 0.5, 1.5, 3, 3, 3}},
      {"cubic-5ctrl",
       3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}},
       {0, 0, 0, 0, 0.4, 1, 1, 1, 1}},
      {"cubic-6ctrl",
       3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}},
       {0, 0, 0, 0, 0.5, 2, 3, 3, 3, 3}},
      {"cubic-6ctrl-wide-weights",
       3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}},
       {0, 0, 0, 0, 0.5, 2, 3, 3, 3, 3},
       {0.01, 100.0, 0.1, 10.0, 0.5, 2.0}},
      {"cubic-6ctrl-conditioned-weights",
       3,
       {{0, 0}, {30, -15}, {60, 0}, {55, 35}, {20, 50}, {-15, 25}},
       {0, 0, 0, 0, 0.5, 2, 3, 3, 3, 3},
       {1.0e-6, 1.0e6, 1.0e-4, 1.0e4, 1.0e-2, 1.0e2}},
      {"cubic-8ctrl",
       3,
       {{0, 0},
        {30, -15},
        {60, 0},
        {55, 35},
        {35, 55},
        {5, 60},
        {-15, 25},
        {-10, 5}},
       {0, 0, 0, 0, 0.25, 0.75, 2.5, 3.5, 4, 4, 4, 4}},
      {"quartic-6ctrl",
       4,
       {{0, 0}, {18, -12}, {42, 7}, {58, 39}, {21, 54}, {-9, 24}},
       {0, 0, 0, 0, 0, 0.35, 1, 1, 1, 1, 1}},
      {"sextic-8ctrl",
       6,
       {{0, 0}, {12, -8}, {26, 4}, {41, 23}, {57, 46}, {38, 61}, {9, 50},
        {-7, 19}},
       {0, 0, 0, 0, 0, 0, 0, 0.45, 1, 1, 1, 1, 1, 1, 1}},
  };
  const std::vector<std::pair<RS2::FormatType, std::string>> formats{
      {RS2::FormatDXFRW, "dxf"},
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},     {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"}, {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"}, {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
  for (const Layout &layout : layouts) {
    INFO(layout.name);
    RS_Spline open{nullptr, RS_SplineData{layout.degree, false}};
    for (const RS_Vector &point : layout.controls)
      open.addControlPoint(point);
    open.setKnotVector(layout.knots);
    REQUIRE(open.validate());
    open.setClosed(true);
    RS_SplineData sourceData = open.getData();
    std::vector<double> baseWeights = layout.weights;
    if (baseWeights.empty()) {
      for (size_t i = 0; i < layout.controls.size(); ++i)
        baseWeights.push_back(0.85 + 0.05 * static_cast<double>(i % 6));
    }
    REQUIRE(baseWeights.size() == layout.controls.size());
    sourceData.weights = baseWeights;
    sourceData.weights.insert(sourceData.weights.end(), baseWeights.begin(),
                              baseWeights.begin() + sourceData.degree);
    RS_Spline source{nullptr, sourceData};
    REQUIRE(source.validate());
    REQUIRE(source.hasWrappedControlPoints());
    bool hasNonuniformIntervals = false;
    for (size_t i = 2; i < sourceData.knotslist.size(); ++i) {
      if (std::abs((sourceData.knotslist[i] - sourceData.knotslist[i - 1]) -
                   (sourceData.knotslist[1] - sourceData.knotslist[0])) >
          1.0e-12) {
        hasNonuniformIntervals = true;
        break;
      }
    }
    CHECK(hasNonuniformIntervals);
    const auto expected = splineCurve(source, 2000);

    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.addEntity(new RS_Spline(&graphic, sourceData));
    for (const auto &[format, suffix] : formats) {
      INFO(suffix);
      const std::string fixture =
          "nonuniform-periodic-rational-" + layout.name + "-" + suffix;
      const std::string path = tempPath(fixture);
      std::remove(path.c_str());
      {
        RS_FilterDXFRW writer;
        REQUIRE(
            writer.fileExport(graphic, QString::fromStdString(path), format));
      }
#ifdef DWGSUPPORT
      if (format != RS2::FormatDXFRW)
        preserveSplineDwgFixture(path, fixture + ".dwg");
#endif
      RS_Graphic reopened;
      std::vector<SplineRecord> written;
      importFile(reopened, path,
                 format == RS2::FormatDXFRW ? RS2::FormatDXFRW : RS2::FormatDWG,
                 &written);
      std::filesystem::remove(path);
      REQUIRE(written.size() == 1);
      CHECK((written.front().m_flags & 0x3) == 0x3);
      CHECK((written.front().m_flags & 0x4) != 0);
      checkSameVectors(written.front().m_controlPoints,
                       sourceData.controlPoints);
      checkSameKnots(written.front().m_knots, sourceData.knotslist);
      RS_Spline *received = onlySpline(reopened);
      REQUIRE(received->validate());
      CHECK(received->isClosed());
      CHECK(received->hasWrappedControlPoints());
      CHECK(curveDistance(expected, splineCurve(*received, 2000)) < 1.0e-9);

      const char *odaDirectory =
          std::getenv("LIBRECAD_NONUNIFORM_PERIODIC_ODA_DXF_DIR");
      if (format != RS2::FormatDXFRW && odaDirectory != nullptr &&
          *odaDirectory != '\0') {
        const auto converted =
            std::filesystem::path(odaDirectory) / (fixture + ".dxf");
        REQUIRE(std::filesystem::exists(converted));
        RS_Graphic external;
        importFile(external, converted.string(), RS2::FormatDXFRW);
        RS_Spline *externalSpline = onlySpline(external);
        REQUIRE(externalSpline->validate());
        CHECK(curveDistance(expected, splineCurve(*externalSpline, 2000)) <
              1.0e-5);
      }
    }
  }
}

TEST_CASE("Edited closed wrapped splines survive file save and reopen",
          "[dxf][dwg][filter][spline][periodic][roundtrip][knot-edit]") {
  ensureSettings();

  struct EditCase {
    std::string name;
    RS_SplineData data;
    size_t index;
    double replacement;
  };
  const RS_SplineData uniform = uniformWrappedRationalData();
  const RS_SplineData nonuniform = nonuniformWrappedRationalData();
  const RS_SplineData noncanonical = noncanonicalWrappedRationalData();
  REQUIRE((RS_Spline{nullptr, uniform}.validate()));
  REQUIRE((RS_Spline{nullptr, nonuniform}.validate()));
  REQUIRE((RS_Spline{nullptr, noncanonical}.validate()));
  const double interior = std::nextafter(nonuniform.knotslist[4], INFINITY);
  const double tail = nonuniform.knotslist[11] +
                      (nonuniform.knotslist[12] - nonuniform.knotslist[11]) * 0.5;
  const std::vector<EditCase> cases{
      {"uniform-noop", uniform, 0, uniform.knotslist[0]},
      {"uniform-first", uniform, 0, -0.25},
      {"nonuniform-interior", nonuniform, 4, interior},
      {"nonuniform-wrapped-tail", nonuniform, 11, tail},
      {"nonuniform-period-boundary", nonuniform, 12,
       nonuniform.knotslist[12] + 0.5},
      {"noncanonical-tail", noncanonical, 10, 15.25},
  };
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

  for (const EditCase &edit : cases) {
    INFO(edit.name << " stored knot " << edit.index);
    RS_Graphic sourceGraphic;
    sourceGraphic.initForNewDocument();
    auto *source = new RS_Spline(&sourceGraphic, edit.data);
    sourceGraphic.addEntity(source);
    REQUIRE(source->validate());
    source->setKnot(edit.index, edit.replacement);
    REQUIRE(source->validate());
    REQUIRE(source->count() > 0);
    source->setDrwExtData({
        std::make_shared<DRW_Variant>(1001, std::string{"FOREIGN_SPLINE_APP"}),
        std::make_shared<DRW_Variant>(1000, std::string{"preserve-this"}),
        std::make_shared<DRW_Variant>(1001,
                                      std::string{"librecad_spline_raw_net"}),
        std::make_shared<DRW_Variant>(1070, std::int32_t{1}),
        std::make_shared<DRW_Variant>(1001,
                                      std::string{"LIBRECAD_SPLINE_RAW_NET"}),
        std::make_shared<DRW_Variant>(1070, std::int32_t{9}),
    });
    const RS_SplineData sourceData = source->getData();
    SplineRecord expectedRecord;
    expectedRecord.m_flags = 0x3;
    expectedRecord.m_degree = static_cast<int>(sourceData.degree);
    expectedRecord.m_controlPoints = sourceData.controlPoints;
    expectedRecord.m_knots = sourceData.knotslist;
    expectedRecord.m_weights = sourceData.weights;
    const std::vector<RS_Vector> expectedCurve = exactCurve(expectedRecord, 4000);

    for (const auto &[format, suffix] : formats) {
      INFO(suffix);
      const std::string path =
          tempPath("knot-edit-" + edit.name + "-" + suffix);
      std::remove(path.c_str());
      {
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(sourceGraphic, QString::fromStdString(path),
                                  format));
      }
      const std::string outputHash = sha256File(path);
      RS_Graphic reopened;
      std::vector<SplineRecord> written;
      importFile(reopened, path,
                 format == RS2::FormatDXFRW ? RS2::FormatDXFRW
                                             : RS2::FormatDWG,
                 &written);
      REQUIRE(written.size() == 1);
      INFO(suffix << " SHA-256 " << outputHash);
      const bool rawNetMarkerExpected = edit.name == "noncanonical-tail";
      const auto markerVersions = splineRawNetMarkerVersions(written.front());
      if (rawNetMarkerExpected)
        CHECK(markerVersions == std::vector<std::int32_t>{1});
      else
        CHECK(markerVersions.empty());
      CHECK(std::any_of(written.front().m_extData.begin(),
                        written.front().m_extData.end(),
                        [](const auto &tag) {
                          return tag && tag->code() == 1001 &&
                                 tag->type() == DRW_Variant::STRING &&
                                 tag->content.s &&
                                 *tag->content.s == "FOREIGN_SPLINE_APP";
                        }));
      if (rawNetMarkerExpected && format == RS2::FormatDXFRW) {
        std::ifstream saved(path, std::ios::binary);
        const std::string savedBytes{std::istreambuf_iterator<char>{saved},
                                     std::istreambuf_iterator<char>{}};
        std::string normalizedSavedBytes = savedBytes;
        normalizedSavedBytes.erase(
            std::remove(normalizedSavedBytes.begin(), normalizedSavedBytes.end(),
                        '\r'),
            normalizedSavedBytes.end());
        const auto trim = [](std::string value) {
          const auto first = std::find_if_not(
              value.begin(), value.end(), [](unsigned char ch) {
                return std::isspace(ch) != 0;
              });
          const auto last = std::find_if_not(
              value.rbegin(), value.rend(), [](unsigned char ch) {
                return std::isspace(ch) != 0;
              }).base();
          return first < last ? std::string(first, last) : std::string{};
        };
        std::istringstream lines(normalizedSavedBytes);
        std::vector<std::pair<int, std::string>> groups;
        std::string codeLine;
        std::string valueLine;
        while (std::getline(lines, codeLine) &&
               std::getline(lines, valueLine)) {
          try {
            groups.emplace_back(std::stoi(trim(codeLine)), trim(valueLine));
          } catch (const std::exception &) {
            groups.emplace_back(-1, trim(valueLine));
          }
        }
        bool registeredAppId = false;
        for (std::size_t i = 0; i + 1 < groups.size(); ++i) {
          if (groups[i] != std::pair<int, std::string>{0, "TABLE"} ||
              groups[i + 1] != std::pair<int, std::string>{2, "APPID"})
            continue;
          for (std::size_t j = i + 2;
               j < groups.size() &&
               groups[j] != std::pair<int, std::string>{0, "ENDTAB"};
               ++j) {
            registeredAppId = registeredAppId ||
                groups[j] == std::pair<int, std::string>{
                                 2, "LIBRECAD_SPLINE_RAW_NET"};
          }
        }
        bool serializedMarker = false;
        for (std::size_t i = 0; i + 1 < groups.size(); ++i) {
          serializedMarker = serializedMarker ||
              (groups[i] == std::pair<int, std::string>{
                                1001, "LIBRECAD_SPLINE_RAW_NET"} &&
               groups[i + 1] == std::pair<int, std::string>{1070, "1"});
        }
        CHECK(registeredAppId);
        CHECK(serializedMarker);
      }
      CHECK((written.front().m_flags & 0x3) == 0x3);
      CHECK(written.front().m_degree == expectedRecord.m_degree);
      CHECK(written.front().m_controlPoints.size() ==
            expectedRecord.m_controlPoints.size());
      if (written.front().m_controlPoints.size() ==
          expectedRecord.m_controlPoints.size())
        checkSameVectors(written.front().m_controlPoints,
                         expectedRecord.m_controlPoints);
      CHECK(written.front().m_knots.size() == expectedRecord.m_knots.size());
      if (written.front().m_knots.size() == expectedRecord.m_knots.size())
        checkSameKnots(written.front().m_knots, expectedRecord.m_knots);
      CHECK(written.front().m_weights.size() == expectedRecord.m_weights.size());
      if (written.front().m_weights.size() == expectedRecord.m_weights.size())
        CHECK(written.front().m_weights == expectedRecord.m_weights);

      RS_Spline *received = onlySpline(reopened);
      CHECK(received->validate());
      CHECK(received->count() > 0);
      CHECK(received->getData().type == sourceData.type);
      CHECK(received->getData().m_closedFlag == sourceData.m_closedFlag);
      CHECK(received->getData().m_periodicFlag == sourceData.m_periodicFlag);
      CHECK(received->getData().controlPoints.size() ==
            sourceData.controlPoints.size());
      if (received->getData().controlPoints.size() ==
          sourceData.controlPoints.size())
        checkSameVectors(received->getData().controlPoints,
                         sourceData.controlPoints);
      CHECK(received->getData().knotslist.size() == sourceData.knotslist.size());
      if (received->getData().knotslist.size() == sourceData.knotslist.size())
        checkSameKnots(received->getData().knotslist, sourceData.knotslist);
      CHECK(received->getData().weights == sourceData.weights);
      CHECK(received->count() == source->count());
      CHECK(received->getMin().distanceTo(source->getMin()) < 1e-9);
      CHECK(received->getMax().distanceTo(source->getMax()) < 1e-9);
      CHECK(curveDistance(expectedCurve, splineCurve(*received, 4000)) < 1e-9);
      for (const double parameter : splineProbeParameters(sourceData)) {
        const RS_Vector expected =
            RS_Spline::evaluateNURBS(sourceData, parameter);
        const RS_Vector actual = received->getPointAt(parameter);
        REQUIRE(expected.valid);
        REQUIRE(actual.valid);
        CHECK(actual.distanceTo(expected) < 1e-9);
      }
      std::filesystem::remove(path);
    }
  }
}

TEST_CASE("Closed spline raw-net marker requires one supported complete group",
          "[dxf][filter][spline][xdata][roundtrip]") {
  ensureSettings();
  const RS_SplineData data = noncanonicalWrappedRationalData();
  SplineRecord raw;
  raw.m_flags = 0x3;
  raw.m_degree = static_cast<int>(data.degree);
  raw.m_controlPoints = data.controlPoints;
  raw.m_knots = data.knotslist;
  raw.m_weights = data.weights;
  const std::vector<DRW_Variant> foreign{
      DRW_Variant(1001, std::string{"FOREIGN_SPLINE_APP"}),
      DRW_Variant(1000, std::string{"preserve-this"})};
  struct MarkerCase {
    std::string name;
    std::vector<DRW_Variant> marker;
    bool supported;
  };
  const std::vector<MarkerCase> cases{
      {"unmarked", {}, false},
      {"supported", {DRW_Variant(1001, std::string{"LIBRECAD_SPLINE_RAW_NET"}),
                      DRW_Variant(1070, std::int32_t{1})},
       true},
      {"unknown-version",
       {DRW_Variant(1001, std::string{"LIBRECAD_SPLINE_RAW_NET"}),
        DRW_Variant(1070, std::int32_t{2})},
       false},
      {"malformed-payload",
       {DRW_Variant(1001, std::string{"LIBRECAD_SPLINE_RAW_NET"}),
        DRW_Variant(1000, std::string{"1"})},
       false},
      {"duplicate",
       {DRW_Variant(1001, std::string{"LIBRECAD_SPLINE_RAW_NET"}),
        DRW_Variant(1070, std::int32_t{1}),
        DRW_Variant(1001, std::string{"LIBRECAD_SPLINE_RAW_NET"}),
        DRW_Variant(1070, std::int32_t{1})},
       false},
  };
  for (const MarkerCase &marker : cases) {
    INFO(marker.name);
    SplineRecord source = raw;
    for (const DRW_Variant &tag : foreign)
      source.m_extData.push_back(std::make_shared<DRW_Variant>(tag));
    for (const DRW_Variant &tag : marker.marker)
      source.m_extData.push_back(std::make_shared<DRW_Variant>(tag));
    RS_Graphic graphic;
    std::vector<SplineRecord> captured;
    importDxf(graphic, source, "raw-net-marker-" + marker.name, &captured);
    REQUIRE(captured.size() == 1);
    RS_Spline *received = onlySpline(graphic);
    REQUIRE(received->validate());
    CHECK(received->count() > 0);
    CHECK(received->getData().type == RS_SplineData::SplineType::WrappedClosed);
    if (marker.supported) {
      CHECK(received->getData().controlPoints.size() ==
            data.controlPoints.size());
      CHECK(received->getData().knotslist == data.knotslist);
      CHECK(received->getData().weights == data.weights);
      CHECK(curveDistance(exactCurve(raw, 2000), splineCurve(*received, 2000)) <
            1e-9);
    } else {
      // The unsupported marker leaves the established legacy import policy
      // in force, including its periodic rewrap of this ambiguous record.
      CHECK(received->getData().controlPoints.size() ==
            data.controlPoints.size() + data.degree);
      CHECK(received->getData().knotslist.size() ==
            data.knotslist.size() + data.degree);
    }
    CHECK(std::any_of(received->getDrwExtData().begin(),
                      received->getDrwExtData().end(),
                      [](const auto &tag) {
                        return tag && tag->code() == 1001 &&
                               tag->type() == DRW_Variant::STRING &&
                               tag->content.s &&
                               *tag->content.s == "FOREIGN_SPLINE_APP";
                      }));
  }
}

TEST_CASE("A spline read closed whose ends are moved apart is written open",
          "[dxf][filter][spline][roundtrip]") {
  ensureSettings();

  RS_Graphic first;
  importDxf(first, autocadClosed(11), "opened");
  RS_Spline *spline = onlySpline(first);
  spline->setControlPoint(7, RS_Vector(1., 1.));

  const std::string path = tempPath("opened_out.dxf");
  std::remove(path.c_str());
  {
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(first, QString::fromStdString(path),
                              RS2::FormatDXFRW));
  }
  RS_Graphic second;
  std::vector<SplineRecord> written;
  importFile(second, path, RS2::FormatDXFRW, &written);
  std::remove(path.c_str());
  REQUIRE(written.size() == 1);
  CHECK((written.front().m_flags & 0x3) == 0);
}

TEST_CASE("A closed spline written to R12 is a polyline on its curve",
          "[dxf][filter][spline][r12]") {
  ensureSettings();

  // away from the origin, where the polyline of an open spline used to end
  SplineRecord source = autocadClosed(9);
  for (RS_Vector &p : source.m_controlPoints)
    p += RS_Vector(100., 50.);
  RS_Graphic first;
  importDxf(first, source, "r12_source");

  const std::string path = tempPath("r12_out.dxf");
  std::remove(path.c_str());
  {
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileExport(first, QString::fromStdString(path), RS2::FormatDXFRW12));
  }
  RS_Graphic second;
  importFile(second, path, RS2::FormatDXFRW);
  std::remove(path.c_str());

  const std::vector<RS_Vector> curve = exactCurve(source, 20000);
  std::vector<RS_Vector> vertices;
  for (RS_Entity *e : second) {
    REQUIRE(e->rtti() == RS2::EntityPolyline);
    // closed, as the R2000 and later SPLINE is
    CHECK(static_cast<RS_Polyline *>(e)->isClosed());
    for (RS_Entity *segment : *static_cast<RS_EntityContainer *>(e)) {
      vertices.push_back(segment->getStartpoint());
      vertices.push_back(segment->getEndpoint());
    }
  }
  REQUIRE(vertices.size() > 2);
  for (const RS_Vector &v : vertices) {
    INFO("vertex " << v);
    CHECK(distanceToPolyline(v, curve) < 1e-6);
  }
  CHECK(vertices.front().distanceTo(curve.front()) < 1e-9);
  CHECK(vertices.back().distanceTo(curve.back()) < 1e-9);
}

TEST_CASE("R12 export refuses a spline with a sub-tolerance gap",
          "[dxf][filter][spline][r12][stroke-small-gap]") {
  ensureSettings();
  RS_SplineData data(1, false);
  data.controlPoints = {{0, 0}, {1, 0}, {1, 5.0e-11}, {2, 5.0e-11}};
  data.knotslist = {0, 0, 1, 1, 2, 2};
  data.weights = {1, 1, 1, 1};
  RS_Graphic drawing;
  drawing.initForNewDocument();
  auto *spline = new RS_Spline(&drawing, data);
  REQUIRE(spline->validate());
  drawing.addEntity(spline);
  const auto path = tempPath("r12_small_gap.dxf");
  const std::string existing = "original drawing bytes\n";
  {
    std::ofstream out(path, std::ios::binary);
    out << existing;
    REQUIRE(out.good());
  }
  RS_FilterDXFRW writer;
  CHECK_FALSE(writer.fileExport(drawing, QString::fromStdString(path), RS2::FormatDXFRW12));
  {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.is_open());
    const std::string actual((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(actual == existing);
  }
  CHECK(drawing.count() == 1);
  CHECK(spline->getData().controlPoints[2].y == 5.0e-11);
  std::filesystem::remove(path);
}

TEST_CASE("Fit-point SPLINE intent survives DXF and DWG file round trips",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();

  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 2;
  source.m_fitPoints = {{0., 0.}, {2., 3.}, {5., 4.}, {8., 0.}};
  const std::string inputPath = tempPath("fit_point_source.dxf");
  {
    std::ofstream out(inputPath);
    out << splineDxf(source);
  }

  RS_Graphic first;
  importFile(first, inputPath, RS2::FormatDXFRW);
  std::filesystem::remove(inputPath);
  LC_SplinePoints *sourcePoints = onlySplinePoints(first);
  REQUIRE_FALSE(sourcePoints->getData().useControlPoints);
  checkSameVectors(sourcePoints->getData().splinePoints, source.m_fitPoints);
  CHECK(std::abs(sourcePoints->getData().fitTolerance - 1.0e-10) < 1.0e-20);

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
    const std::string path = tempPath("fit_point_" + suffix);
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
    checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
    CHECK(std::abs(written.front().m_tolFit - 1.0e-10) < 1.0e-20);
    if (format != RS2::FormatDXFRW)
      CHECK(written.front().m_scenario == 2);

    LC_SplinePoints *reopenedPoints = onlySplinePoints(reopened);
    CHECK_FALSE(reopenedPoints->getData().useControlPoints);
    CHECK(std::abs(reopenedPoints->getData().fitTolerance - 1.0e-10) < 1.0e-20);
    checkSameVectors(reopenedPoints->getData().splinePoints,
                     sourcePoints->getData().splinePoints);
  }
}

TEST_CASE("Tangent-constrained quadratic fit SPLINE preserves DXF fit data and DWG control net",
          "[dxf][dwg][filter][spline][fit-points][roundtrip]") {
  ensureSettings();
  SplineRecord source;
  source.m_flags = 8;
  source.m_degree = 2;
  source.m_fitPoints = {{0., 0.}, {2., 3.}, {5., 4.}, {8., 0.}};
  source.m_tangentStart = {1., 0., 0.};
  source.m_tangentEnd = {0., 1., 0.};
  RS_Graphic graphic;
  importDxf(graphic, source, "tangent_quadratic_fit_point_source");

  LC_SplinePoints *sourceSpline = onlySplinePoints(graphic);
  REQUIRE_FALSE(sourceSpline->getData().useControlPoints);
  REQUIRE(sourceSpline->getData().fitTangentsConstrained);
  CHECK(sourceSpline->getData().fitStartTangent.x == source.m_tangentStart.x);
  CHECK(sourceSpline->getData().fitStartTangent.y == source.m_tangentStart.y);
  CHECK(sourceSpline->getData().fitEndTangent.x == source.m_tangentEnd.x);
  CHECK(sourceSpline->getData().fitEndTangent.y == source.m_tangentEnd.y);
  CHECK_FALSE(sourceSpline->fitTangentsMatchCurve());
  const auto sourceControls = sourceSpline->getControlPoints();
  REQUIRE(sourceControls.size() >= 3);
  std::vector<RS_Vector> sourceCurve;
  for (int i = 0; i <= 200; ++i) {
    const double parameter =
        static_cast<double>(sourceSpline->getSegmentCount()) * i / 200.0;
    const auto side = i == 200 ? LC_CurveEvaluationSide::Left
                               : LC_CurveEvaluationSide::Right;
    LC_CurveJet jet;
    REQUIRE(sourceSpline->tryEvaluateJet(parameter, side, jet));
    sourceCurve.push_back(jet.point);
  }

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
    const std::string path = tempPath("tangent_quadratic_fit_point_" + suffix);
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
    if (format == RS2::FormatDXFRW) {
      CHECK(written.front().m_controlPoints.empty());
      checkSameVectors(written.front().m_fitPoints, source.m_fitPoints);
      CHECK(written.front().m_tangentStart.x == source.m_tangentStart.x);
      CHECK(written.front().m_tangentEnd.y == source.m_tangentEnd.y);
      LC_SplinePoints *reopenedSpline = onlySplinePoints(reopened);
      CHECK_FALSE(reopenedSpline->getData().useControlPoints);
      CHECK(reopenedSpline->getData().fitTangentsConstrained);
      checkSameVectors(reopenedSpline->getData().splinePoints, source.m_fitPoints);
      CHECK(reopenedSpline->getData().fitStartTangent.x == source.m_tangentStart.x);
      CHECK(reopenedSpline->getData().fitEndTangent.y == source.m_tangentEnd.y);
    } else {
      CHECK_FALSE(written.front().m_controlPoints.empty());
      CHECK(written.front().m_fitPoints.empty());
      CHECK(written.front().m_tangentStart.magnitude() == 0.0);
      CHECK(written.front().m_tangentEnd.magnitude() == 0.0);
      CHECK(written.front().m_scenario == 1);
      LC_SplinePoints *reopenedSpline = onlySplinePoints(reopened);
      checkSameVectors(reopenedSpline->getControlPoints(), sourceControls);
      CHECK_FALSE(reopenedSpline->getData().fitTangentsConstrained);
      std::vector<RS_Vector> reopenedCurve;
      for (int i = 0; i <= 200; ++i) {
        const double parameter =
            static_cast<double>(reopenedSpline->getSegmentCount()) * i / 200.0;
        const auto side = i == 200 ? LC_CurveEvaluationSide::Left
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
