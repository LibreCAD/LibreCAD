/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_DXF_CLOSED_SPLINE_FIXTURE_H
#define LC_DXF_CLOSED_SPLINE_FIXTURE_H

// Shared by dxf_closed_spline_tests.cpp, lc_dxf_spline_points_dwg_tests.cpp and
// lc_dxf_fit_spline_tests.cpp.

/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License
** as published by the Free Software Foundation; either version 2
** of the License, or (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
**********************************************************************/

// Closed and periodic SPLINE entities read through RS_FilterDXFRW.
//
// A SPLINE is the curve its control points, weights and knots draw over
// [knots[degree], knots[count]], whatever its closed (group 70 bit 0) and
// periodic (bit 1) flags say. AutoCAD writes closed and periodic splines with a
// clamped knot vector and the last control point on the first. addSpline()
// made every flagged spline Standard and closed it with setClosed(), which
// wrapped those clamped control points into a periodic spline: a different
// curve, and whenever the first inner knot is repeated (as it is for AutoCAD's
// fit-point splines) one that RS_Spline::validate() rejects, so that nothing
// was drawn. 888 of the 1044 splines of one DWG sample were invisible.

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <QCryptographicHash>
#include <QCoreApplication>

#include "drw_entities.h"
#include "lc_splinepoints.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_polyline.h"
#include "rs_settings.h"
#include "rs_spline.h"

namespace {

using SplineFormats = std::vector<std::pair<RS2::FormatType, std::string>>;

inline SplineFormats splineDwgFormats() {
  return {
#ifdef DWGSUPPORT
      {RS2::FormatDWG, "dwg-r2000"},     {RS2::FormatDWG2004, "dwg-r2004"},
      {RS2::FormatDWG2007, "dwg-r2007"}, {RS2::FormatDWG2010, "dwg-r2010"},
      {RS2::FormatDWG2013, "dwg-r2013"}, {RS2::FormatDWG2018, "dwg-r2018"},
#endif
  };
}

inline SplineFormats splineRoundTripFormats() {
  auto formats = splineDwgFormats();
  formats.insert(formats.begin(), {RS2::FormatDXFRW, "dxf"});
  return formats;
}

void ensureSettings() {
  static int argc = 1;
  static char arg0[] = "librecad_tests";
  static char *argv[] = {arg0, nullptr};
  static QCoreApplication *app = QCoreApplication::instance()
                                     ? QCoreApplication::instance()
                                     : new QCoreApplication(argc, argv);
  static bool ready = [] {
    QCoreApplication::setOrganizationName("LibreCAD");
    QCoreApplication::setApplicationName("LibreCAD-tests");
    RS_Settings::init("LibreCAD", "LibreCAD-tests");
    return true;
  }();
  (void)app;
  (void)ready;
}

std::string tempPath(const std::string &name) {
  return (std::filesystem::temp_directory_path() / ("closed_spline_" + name))
      .string();
}

void preserveSplineDwgFixture(const std::string &source,
                              const std::string &fileName) {
  const char *directory = std::getenv("LIBRECAD_TANGENT_SPLINE_DWG_DIR");
  if (directory == nullptr || *directory == '\0') return;
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  REQUIRE_FALSE(error);
  REQUIRE(std::filesystem::copy_file(
      source, std::filesystem::path(directory) / fileName,
      std::filesystem::copy_options::overwrite_existing, error));
  REQUIRE_FALSE(error);
}

const std::vector<std::vector<RS_Vector>> &closedSplinePointControlSets() {
  static const std::vector<std::vector<RS_Vector>> controlSets{
      {{0.0, 0.0}, {4.0, 0.0}, {2.0, 3.5}},
      {{0.0, 0.0}, {4.0, 0.0}, {4.0, 3.0}, {0.0, 3.0}},
      {{0.0, 0.0}, {4.0, 0.0}, {5.0, 3.0}, {2.0, 5.0}, {-1.0, 2.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {5.0, 2.0},
       {4.0, 4.0},
       {2.0, 5.0},
       {0.0, 4.0},
       {-1.0, 2.0}},
      {{0.0, 0.0}, {2.0, -1.0}, {4.0, 0.0}, {5.0, 2.0}, {4.0, 4.0}, {1.0, 3.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {5.0, 2.0},
       {4.0, 4.0},
       {2.0, 5.0},
       {0.0, 4.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {5.0, 2.0},
       {6.0, 4.0},
       {4.0, 6.0},
       {2.0, 5.0},
       {0.0, 4.0},
       {-1.0, 2.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {5.0, 2.0},
       {6.0, 4.0},
       {4.0, 6.0},
       {2.0, 5.0},
       {0.0, 4.0},
       {-1.0, 2.0},
       {-2.0, 1.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {6.0, 1.0},
       {7.0, 3.0},
       {6.0, 5.0},
       {4.0, 6.0},
       {2.0, 5.0},
       {0.0, 4.0},
       {-1.0, 3.0},
       {-2.0, 1.0}},
      {{0.0, 0.0},
       {2.0, -1.0},
       {4.0, 0.0},
       {6.0, 1.0},
       {7.0, 3.0},
       {6.0, 5.0},
       {4.0, 6.0},
       {2.0, 5.0},
       {0.0, 4.0},
       {-1.0, 3.0},
       {-2.0, 2.0},
       {-1.0, 1.0}},
  };
  return controlSets;
}

/** What a SPLINE record carries. */
struct SplineRecord {
  int m_flags = 0;
  int m_degree = 3;
  std::vector<RS_Vector> m_controlPoints;
  std::vector<double> m_knots;
  std::vector<RS_Vector> m_fitPoints;
  int m_scenario = 0;
  double m_tolFit = 0.0;
  RS_Vector m_tangentStart;
  RS_Vector m_tangentEnd;
  std::vector<double> m_weights;
  std::vector<std::shared_ptr<DRW_Variant>> m_extData;
};

std::vector<RS_Vector> generatedFitPoints(std::size_t count) {
  std::vector<RS_Vector> points;
  points.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const double x = static_cast<double>(i);
    points.emplace_back(x, std::sin(x * 0.03));
  }
  return points;
}

/** A DXF holding one SPLINE; no HEADER, so no $ACADVER. */
std::string splineDxf(const SplineRecord &spline) {
  std::ostringstream out;
  out.precision(17);
  out << "0\nSECTION\n2\nENTITIES\n0\nSPLINE\n8\n0\n100\nAcDbEntity\n100\nAcDbS"
         "pline\n"
      << "70\n"
      << spline.m_flags << "\n71\n"
      << spline.m_degree << "\n72\n"
      << spline.m_knots.size() << "\n73\n"
      << spline.m_controlPoints.size() << "\n74\n"
      << spline.m_fitPoints.size() << "\n42\n1e-10\n43\n1e-10\n44\n1e-10\n";
  for (const double k : spline.m_knots)
    out << "40\n" << k << "\n";
  for (const RS_Vector &p : spline.m_controlPoints)
    out << "10\n" << p.x << "\n20\n" << p.y << "\n30\n0\n";
  for (const double weight : spline.m_weights)
    out << "41\n" << weight << "\n";
  for (const RS_Vector &p : spline.m_fitPoints)
    out << "11\n" << p.x << "\n21\n" << p.y << "\n31\n0\n";
  if (spline.m_tangentStart.magnitude() > 0.0)
    out << "12\n"
        << spline.m_tangentStart.x << "\n22\n"
        << spline.m_tangentStart.y << "\n32\n"
        << spline.m_tangentStart.z << "\n";
  if (spline.m_tangentEnd.magnitude() > 0.0)
    out << "13\n"
        << spline.m_tangentEnd.x << "\n23\n"
        << spline.m_tangentEnd.y << "\n33\n"
        << spline.m_tangentEnd.z << "\n";
  for (const auto &tag : spline.m_extData) {
    if (!tag)
      continue;
    if (tag->type() == DRW_Variant::STRING && tag->content.s &&
        (tag->code() == 1000 || tag->code() == 1001 ||
         tag->code() == 1002 || tag->code() == 1003))
      out << tag->code() << "\n" << *tag->content.s << "\n";
    else if (tag->code() == 1070 &&
             tag->type() == DRW_Variant::INTEGER)
      out << "1070\n" << tag->content.i << "\n";
  }
  out << "0\nENDSEC\n0\nEOF\n";
  return out.str();
}

/** Keeps the SPLINE records a file hands the filter. */
class SplineCaptureFilter : public RS_FilterDXFRW {
public:
  std::vector<SplineRecord> m_records;

  void addSpline(const DRW_Spline *data) override {
    SplineRecord record;
    record.m_flags = data->flags;
    record.m_degree = data->degree;
    record.m_scenario = data->m_scenario;
    record.m_tolFit = data->tolfit;
    record.m_tangentStart = {data->tgStart.x, data->tgStart.y, data->tgStart.z};
    record.m_tangentEnd = {data->tgEnd.x, data->tgEnd.y, data->tgEnd.z};
    for (const auto &p : data->controllist)
      record.m_controlPoints.emplace_back(p->x, p->y);
    for (const auto &p : data->fitlist)
      record.m_fitPoints.emplace_back(p->x, p->y);
    record.m_knots = data->knotslist;
    record.m_weights = data->weightlist;
    record.m_extData = data->extData;
    m_records.push_back(record);
    RS_FilterDXFRW::addSpline(data);
  }
};

RS_Spline *onlySpline(RS_Graphic &graphic) {
  std::vector<RS_Spline *> splines;
  for (RS_Entity *e : graphic)
    if (e->rtti() == RS2::EntitySpline)
      splines.push_back(static_cast<RS_Spline *>(e));
  REQUIRE(splines.size() == 1);
  REQUIRE(graphic.count() == 1);
  return splines.front();
}

LC_SplinePoints *onlySplinePoints(RS_Graphic &graphic) {
  std::vector<LC_SplinePoints *> splines;
  for (RS_Entity *e : graphic)
    if (e->rtti() == RS2::EntitySplinePoints)
      splines.push_back(static_cast<LC_SplinePoints *>(e));
  REQUIRE(splines.size() == 1);
  REQUIRE(graphic.count() == 1);
  return splines.front();
}

void importFile(RS_Graphic &graphic, const std::string &path, RS2::FormatType format,
                std::vector<SplineRecord> *records = nullptr) {
  graphic.initForNewDocument();
  SplineCaptureFilter filter;
  REQUIRE(filter.fileImport(graphic, QString::fromStdString(path), format));
  if (records != nullptr)
    *records = filter.m_records;
}

void importDxf(RS_Graphic &graphic, const SplineRecord &spline,
               const std::string &name,
               std::vector<SplineRecord> *records = nullptr) {
  const std::string path = tempPath(name + ".dxf");
  {
    std::ofstream out(path);
    out << splineDxf(spline);
  }
  importFile(graphic, path, RS2::FormatDXFRW, records);
  std::filesystem::remove(path);
}

/** The curve of the file's data, evaluated as a plain B-spline. */
std::vector<RS_Vector> exactCurve(const SplineRecord &spline, int samples) {
  RS_SplineData data(spline.m_degree, false);
  data.controlPoints = spline.m_controlPoints;
  data.weights = spline.m_weights;
  if (data.weights.size() != spline.m_controlPoints.size())
    data.weights.assign(spline.m_controlPoints.size(), 1.0);
  data.knotslist = spline.m_knots;
  const double start = spline.m_knots[spline.m_degree];
  const double end = spline.m_knots[spline.m_controlPoints.size()];
  std::vector<RS_Vector> points;
  for (int i = 0; i <= samples; ++i)
    points.push_back(RS_Spline::evaluateNURBS(data, start + (end - start) * i / samples));
  return points;
}

/** The curve of an RS_Spline over its own parameter range. */
std::vector<RS_Vector> splineCurve(const RS_Spline &spline, int samples) {
  const RS_SplineData &data = spline.getData();
  const double start = data.knotslist[data.degree];
  const double end = data.knotslist[data.knotslist.size() - data.degree - 1];
  std::vector<RS_Vector> points;
  for (int i = 0; i <= samples; ++i)
    points.push_back(spline.getPointAt(start + (end - start) * i / samples));
  return points;
}

double distanceToPolyline(const RS_Vector &p, const std::vector<RS_Vector> &polyline) {
  double best = RS_MAXDOUBLE;
  for (size_t i = 0; i + 1 < polyline.size(); ++i) {
    const RS_Vector a = polyline[i];
    const RS_Vector ab = polyline[i + 1] - a;
    const double t = std::clamp(RS_Vector::dotP(p - a, ab) / std::max(ab.squared(), RS_TOLERANCE2), 0., 1.);
    best = std::min(best, (a + ab * t).distanceTo(p));
  }
  return best;
}

/** The largest distance between the two curves, sampled densely in both directions. */
double curveDistance(const std::vector<RS_Vector> &a, const std::vector<RS_Vector> &b) {
  double worst = 0.;
  for (const RS_Vector &p : a)
    worst = std::max(worst, distanceToPolyline(p, b));
  for (const RS_Vector &p : b)
    worst = std::max(worst, distanceToPolyline(p, a));
  return worst;
}

void checkSameVectors(const std::vector<RS_Vector> &actual, const std::vector<RS_Vector> &expected) {
  REQUIRE(actual.size() == expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    INFO("control point " << i);
    CHECK(actual[i].distanceTo(expected[i]) < 1e-12);
  }
}

void checkSameKnots(const std::vector<double> &actual, const std::vector<double> &expected) {
  REQUIRE(actual.size() == expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    INFO("knot " << i);
    CHECK(std::abs(actual[i] - expected[i]) < 1e-12);
  }
}

RS_SplineData uniformWrappedRationalData() {
  RS_SplineData data{3, true};
  data.controlPoints = {{0., 0.}, {2., 1.}, {3., 4.}, {1., 5.},
                        {-1., 3.}, {0., 0.}, {2., 1.}, {3., 4.}};
  data.weights = {1., 2., 1.5, .75, 1.25, 1., 2., 1.5};
  data.knotslist = {0., 1., 2., 3., 4., 5., 6., 7., 8., 9., 10., 11.};
  return data;
}

RS_SplineData nonuniformWrappedRationalData() {
  RS_Spline open{nullptr, RS_SplineData{3, false}};
  for (const RS_Vector &point :
       {RS_Vector{0., 0.}, RS_Vector{30., -15.}, RS_Vector{60., 0.},
        RS_Vector{55., 35.}, RS_Vector{20., 50.}, RS_Vector{-15., 25.}})
    open.addControlPoint(point);
  open.setKnotVector({0., 0., 0., 0., 0.5, 2., 3., 3., 3., 3.});
  if (!open.validate())
    return {};
  open.setClosed(true);
  RS_SplineData data = open.getData();
  const std::vector<double> baseWeights{0.65, 1.2, 0.85, 1.4, 0.95, 1.1};
  data.weights = baseWeights;
  data.weights.insert(data.weights.end(), baseWeights.begin(),
                      baseWeights.begin() + data.degree);
  return data;
}

RS_SplineData noncanonicalWrappedRationalData() {
  RS_SplineData data{3, true};
  data.controlPoints = {{0., 0.}, {2., 4.}, {5., 3.}, {8., 0.},
                        {12., 2.}, {0., 0.}, {2., 4.}, {5., 3.}};
  data.weights = {1., 2., 1.5, .75, 1.25, 1., 2., 1.5};
  data.knotslist = {0., 1., 2., 3., 4., 4., 7., 9., 11., 13., 15., 17.};
  return data;
}

std::vector<double> splineProbeParameters(const RS_SplineData &data) {
  std::vector<double> parameters;
  if (data.controlPoints.empty() || data.degree >= data.knotslist.size())
    return parameters;
  const double start = data.knotslist[data.degree];
  const double end = data.knotslist[data.controlPoints.size()];
  parameters.push_back(start);
  parameters.push_back(end);
  for (size_t i = data.degree; i < data.controlPoints.size(); ++i) {
    const double left = data.knotslist[i];
    const double right = data.knotslist[i + 1];
    if (!(right > left))
      continue;
    parameters.push_back(left);
    parameters.push_back(std::nextafter(left, right));
    parameters.push_back(left + (right - left) * 0.5);
    parameters.push_back(std::nextafter(right, left));
    parameters.push_back(right);
  }
  std::sort(parameters.begin(), parameters.end());
  parameters.erase(std::unique(parameters.begin(), parameters.end()),
                   parameters.end());
  return parameters;
}

std::string sha256File(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>{input},
                          std::istreambuf_iterator<char>{}};
  const QByteArray content(bytes.data(), static_cast<qsizetype>(bytes.size()));
  return QCryptographicHash::hash(content, QCryptographicHash::Sha256)
      .toHex()
      .toStdString();
}

bool isSplineRawNetAppId(const DRW_Variant *tag) {
  constexpr char appId[] = "LIBRECAD_SPLINE_RAW_NET";
  return tag && tag->code() == 1001 &&
         tag->type() == DRW_Variant::STRING && tag->content.s &&
         tag->content.s->size() == sizeof(appId) - 1 &&
         std::equal(tag->content.s->begin(), tag->content.s->end(), appId,
                    [](unsigned char lhs, unsigned char rhs) {
                      return std::toupper(lhs) == std::toupper(rhs);
                    });
}

std::vector<std::int32_t>
splineRawNetMarkerVersions(const SplineRecord &record) {
  std::vector<std::int32_t> versions;
  for (std::size_t i = 0; i < record.m_extData.size(); ++i) {
    if (!isSplineRawNetAppId(record.m_extData[i].get()))
      continue;
    if (i + 1 < record.m_extData.size() && record.m_extData[i + 1] &&
        record.m_extData[i + 1]->code() == 1070 &&
        record.m_extData[i + 1]->type() == DRW_Variant::INTEGER)
      versions.push_back(record.m_extData[i + 1]->content.i);
    else
      versions.push_back(-1);
  }
  return versions;
}

/** A closed loop of 8 control points, the last on the first. */
const std::vector<RS_Vector> kClampedLoop = {{0., 0.},   {10., -5.}, {20., 0.},  {25., 10.},
                                             {20., 20.}, {10., 25.}, {-5., 10.}, {0., 0.}};

/**
 * AutoCAD's closed spline: clamped knots, the first inner knot repeated as for
 * a spline AutoCAD fits through points.
 */
SplineRecord autocadClosed(int flags) {
  return {flags, 3, kClampedLoop, {0., 0., 0., 0., 0.25, 0.25, 0.5, 0.75, 1., 1., 1., 1.}};
}

/** 5 distinct control points of a periodic cubic. */
const std::vector<RS_Vector> kPeriodicPoints = {
    {0., 0.}, {20., -5.}, {30., 15.}, {15., 30.}, {-5., 15.}};

/**
 * A truly periodic spline: the first 3 control points repeated at the end,
 * uniform knots.
 */
SplineRecord periodicWrapped() {
  std::vector<RS_Vector> points = kPeriodicPoints;
  points.insert(points.end(), kPeriodicPoints.begin(), kPeriodicPoints.begin() + 3);
  return {11, 3, points, {0., 1., 2., 3., 4., 5., 6., 7., 8., 9., 10., 11.}};
}

/**
 * The same spline as LibreCAD writes it since 75c48f9ac (unreleased master):
 * without the repeated control points, and with the first knots only.
 */
SplineRecord periodicAsLibreCadWrites() {
  return {11, 3, kPeriodicPoints, {0., 1., 2., 3., 4., 5., 6., 7., 8.}};
}

/** 6 control points of a closed spline drawn in LibreCAD, its first not on its last. */
const std::vector<RS_Vector> kOlderLibreCadPoints = {
    {55.25, 72.5}, {90., 110.}, {140., 95.}, {150., 40.}, {110., 5.}, {124.25, 16.}};

/**
 * A closed spline as LibreCAD 2.0 to 2.2.0 wrote it: group 70 = 11, the
 * control points unwrapped, and clamped knots: uniform ones for a spline drawn
 * in LibreCAD, the file's own for an imported spline closed with the Closed
 * check box. LibreCAD ignored those knots for a closed spline and drew the
 * uniform periodic spline of its control points.
 */
SplineRecord closedAsLibreCad220Wrote(std::vector<RS_Vector> points, std::vector<double> knots) {
  return {11, 3, std::move(points), std::move(knots)};
}

/** The uniform periodic cubic of @p points, wrapped: the curve LibreCAD 2.2.0 drew. */
SplineRecord uniformPeriodic(const std::vector<RS_Vector> &points, int flags = 11) {
  std::vector<RS_Vector> wrapped = points;
  wrapped.insert(wrapped.end(), points.begin(), points.begin() + 3);
  std::vector<double> knots(wrapped.size() + 4);
  for (size_t i = 0; i < knots.size(); ++i)
    knots[i] = static_cast<double>(i);
  return {flags, 3, wrapped, knots};
}

/** A hatch boundary's spline edge with the data of @p record. */
DRW_Spline hatchEdge(const SplineRecord &record) {
  DRW_Spline edge;
  edge.flags = record.m_flags;
  edge.degree = record.m_degree;
  edge.knotslist = record.m_knots;
  edge.nknots = static_cast<std::int32_t>(record.m_knots.size());
  for (const RS_Vector &p : record.m_controlPoints)
    edge.controllist.push_back(std::make_shared<DRW_Coord>(p.x, p.y, 0.));
  edge.ncontrol = static_cast<std::int32_t>(record.m_controlPoints.size());
  return edge;
}

} // namespace

#endif
