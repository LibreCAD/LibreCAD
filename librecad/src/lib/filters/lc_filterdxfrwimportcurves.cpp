/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's import of polylines, multilines, underlays, shapes and splines.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

constexpr int kImportedSplineFallbackSamples = 96;

bool differsFromUnitWeight(double weight) {
  return std::fabs(weight - 1.0) > 1e-12;
}

bool hasRationalSplineWeights(const DRW_Spline *data) {
  if (data == nullptr)
    return false;
  return (data->flags & 0x4) != 0 ||
         std::any_of(data->weightlist.begin(), data->weightlist.end(),
                     differsFromUnitWeight);
}

bool buildSplineDataFromDrw(const DRW_Spline *source, RS_SplineData &target) {
  if (source == nullptr || source->degree < 1 || source->controllist.empty())
    return false;

  const size_t degree = static_cast<size_t>(source->degree);
  const size_t controlCount = source->controllist.size();
  if (controlCount < degree + 1)
    return false;

  const size_t requiredKnots = controlCount + degree + 1;
  if (source->knotslist.size() < requiredKnots)
    return false;

  const bool closed = (source->flags & 0x3) != 0;
  target = RS_SplineData(source->degree, closed);
  target.type = closed ? RS_SplineData::SplineType::WrappedClosed
                       : RS_SplineData::SplineType::ClampedOpen;

  target.knotslist.assign(source->knotslist.begin(),
                          source->knotslist.begin() + requiredKnots);

  target.controlPoints.reserve(controlCount);
  target.weights.reserve(controlCount);
  const bool rational = hasRationalSplineWeights(source);
  for (size_t i = 0; i < controlCount; ++i) {
    const auto &control = source->controllist[i];
    if (!control)
      return false;
    target.controlPoints.push_back({control->x, control->y});
    double weight = 1.0;
    if (rational && i < source->weightlist.size())
      weight = source->weightlist[i];
    if (weight <= 0.0 || !std::isfinite(weight))
      return false;
    target.weights.push_back(weight);
  }

  return true;
}

std::unique_ptr<LC_SplinePoints>
approximateDrwSpline(RS_EntityContainer *parent, const DRW_Spline *data) {
  RS_SplineData splineData;
  if (!buildSplineDataFromDrw(data, splineData))
    return nullptr;

  const size_t degree = static_cast<size_t>(data->degree);
  const size_t controlCount = splineData.controlPoints.size();
  const double tmin = splineData.knotslist[degree];
  const double tmax = splineData.knotslist[controlCount];
  if (!std::isfinite(tmin) || !std::isfinite(tmax) || tmax <= tmin)
    return nullptr;

  LC_SplinePointsData sampled((data->flags & 0x3) != 0, false);
  sampled.useControlPoints = false;
  sampled.splinePoints.reserve(kImportedSplineFallbackSamples + 1);
  for (int i = 0; i <= kImportedSplineFallbackSamples; ++i) {
    const double u = tmin + (tmax - tmin) * (static_cast<double>(i) /
                                             kImportedSplineFallbackSamples);
    const RS_Vector point = RS_Spline::evaluateNURBS(splineData, u);
    if (!point.valid)
      return nullptr;
    sampled.splinePoints.push_back(point);
  }

  if (sampled.closed && sampled.splinePoints.size() > 1 &&
      sampled.splinePoints.front().distanceTo(sampled.splinePoints.back()) <=
          1e-8) {
    sampled.splinePoints.pop_back();
  }

  if (sampled.splinePoints.size() < 2)
    return nullptr;

  return std::make_unique<LC_SplinePoints>(parent, std::move(sampled));
}

bool unprojectPolylineOcsPoint(const DRW_Coord &normal, double elevation,
                               double x, double y, DRW_Coord &source) {
  DRW_Coord axisX, axisY;
  if (!ocsBasis(normal, axisX, axisY) || !std::isfinite(elevation) ||
      !std::isfinite(x) || !std::isfinite(y))
    return false;
  const double length = std::hypot(normal.x, normal.y, normal.z);
  if (!std::isfinite(length) || length == 0.0) return false;
  const double nx = normal.x / length;
  const double ny = normal.y / length;
  const double determinant = axisX.x * axisY.y - axisY.x * axisX.y;
  if (!std::isfinite(determinant) ||
      std::abs(determinant) <= 1024.0 *
          std::numeric_limits<double>::epsilon())
    return false;
  const double projectedX = x - nx * elevation;
  const double projectedY = y - ny * elevation;
  source.x = (projectedX * axisY.y - axisY.x * projectedY) / determinant;
  source.y = (axisX.x * projectedY - projectedX * axisX.y) / determinant;
  source.z = 0.0;
  return std::isfinite(source.x) && std::isfinite(source.y);
}

struct ProjectedPolylineSegment {
  std::unique_ptr<RS_Entity> entity;
  std::size_t ordinal = 0;
  double bulge = 0.0;
  bool conic = false;
  DRW_Coord center{};
  DRW_Coord axisU{};
  DRW_Coord axisV{};
  double start = 0.0;
  double end = 0.0;
};

struct PolylineVertexInput {
  double x = 0.0;
  double y = 0.0;
  double bulge = 0.0;
};

std::optional<std::vector<ProjectedPolylineSegment>>
projectBulgedPolylineOcs(const DRW_Coord &normal, double elevation,
                        const std::vector<PolylineVertexInput> &vertices,
                        bool closed, bool verticesAreProjected,
                        RS_EntityContainer *parent) {
  if (vertices.size() < 2 || vertices.size() > 65536 ||
      !std::isfinite(elevation))
    return std::nullopt;

  DRW_Coord axisX, axisY;
  if (!ocsBasis(normal, axisX, axisY)) return std::nullopt;
  std::vector<PolylineVertexInput> sourceVertices;
  sourceVertices.reserve(vertices.size());
  for (const auto &vertex : vertices) {
    if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) ||
        !std::isfinite(vertex.bulge))
      return std::nullopt;
    if (!verticesAreProjected) {
      sourceVertices.push_back(vertex);
      continue;
    }
    DRW_Coord source;
    if (!unprojectPolylineOcsPoint(normal, elevation, vertex.x, vertex.y,
                                   source))
      return std::nullopt;
    sourceVertices.push_back({source.x, source.y, vertex.bulge});
  }
  const std::size_t segmentCount = closed ? vertices.size() : vertices.size() - 1;
  std::vector<ProjectedPolylineSegment> result;
  result.reserve(segmentCount);

  for (std::size_t i = 0; i < segmentCount; ++i) {
    const auto &first = sourceVertices[i];
    const auto &second = sourceVertices[(i + 1) % sourceVertices.size()];
    if (!std::isfinite(first.x) || !std::isfinite(first.y) ||
        !std::isfinite(first.bulge) || !std::isfinite(second.x) ||
        !std::isfinite(second.y))
      return std::nullopt;

    const double dx = second.x - first.x;
    const double dy = second.y - first.y;
    const double chord = std::hypot(dx, dy);
    if (!std::isfinite(chord) || chord == 0.0) return std::nullopt;

    ProjectedPolylineSegment segment;
    segment.ordinal = i;
    segment.bulge = first.bulge;
    if (first.bulge == 0.0) {
      DRW_Coord start, end;
      if (!projectPolylineOcsPoint(normal, elevation, first.x, first.y, start) ||
          !projectPolylineOcsPoint(normal, elevation, second.x, second.y, end))
        return std::nullopt;
      const double projectedLength = std::hypot(end.x - start.x, end.y - start.y);
      if (!std::isfinite(projectedLength) || projectedLength == 0.0)
        return std::nullopt;
      segment.entity = std::make_unique<RS_Line>(
          parent, RS_LineData{RS_Vector{start.x, start.y},
                              RS_Vector{end.x, end.y}});
    } else {
      const double inverseBulge = 1.0 / first.bulge;
      const double radius = 0.25 * chord *
                            (std::abs(first.bulge) + std::abs(inverseBulge));
      const double centerOffset = 0.25 * chord *
                                  (inverseBulge - first.bulge);
      const double startX = (first.x + second.x) / 2.0 - (dy / chord) * centerOffset;
      const double startY = (first.y + second.y) / 2.0 + (dx / chord) * centerOffset;
      if (!std::isfinite(radius) || radius <= 0.0 ||
          !std::isfinite(startX) || !std::isfinite(startY))
        return std::nullopt;

      DRW_Coord center;
      if (!projectPolylineOcsPoint(normal, elevation, startX, startY, center))
        return std::nullopt;
      segment.center = center;
      segment.axisU = {axisX.x * radius, axisX.y * radius, axisX.z * radius};
      segment.axisV = {axisY.x * radius, axisY.y * radius, axisY.z * radius};
      segment.start = std::atan2(first.y - startY, first.x - startX);
      segment.end = segment.start + 4.0 * std::atan(first.bulge);
      RS_EllipseData projected;
      if (!projectConicToEllipse(center, segment.axisU, segment.axisV,
                                 segment.start, segment.end, false,
                                 first.bulge < 0.0, projected))
        return std::nullopt;
      segment.entity = std::make_unique<RS_Ellipse>(parent, projected);
      segment.conic = true;
    }
    result.push_back(std::move(segment));
  }
  return result;
}

void appendPolylineProjectionMarker(RS_Entity *entity,
                                    const DRW_Coord &normal,
                                    double elevation,
                                    std::size_t ordinal,
                                    std::size_t segmentCount,
                                    double bulge) {
  auto ext = entity->getDrwExtData();
  ext.push_back(std::make_shared<DRW_Variant>(
      1001, std::string("LibreCAD_POLYLINE_OCS")));
  ext.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(ordinal)));
  ext.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(segmentCount)));
  ext.push_back(std::make_shared<DRW_Variant>(1010, normal));
  ext.push_back(std::make_shared<DRW_Variant>(1040, elevation));
  ext.push_back(std::make_shared<DRW_Variant>(1041, bulge));
  entity->setDrwExtData(std::move(ext));
}

// Keep imported XDATA, replacing only the polyline metadata we regenerate.
std::vector<std::shared_ptr<DRW_Variant>>
polylineXDataWithoutSidecar(const RS_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> ext;
  bool inSidecar = false;
  for (const auto &value : entity.getDrwExtData()) {
    if (value && value->code() == 1001) {
      std::string marker;
      inSidecar = readXDataMarker(value.get(), marker) == XDataReadResult::Valid &&
                  normalizeDwgTableName(marker) == "LIBRECAD_LWPOLYLINE";
    }
    if (!inSidecar)
      ext.push_back(value);
  }
  return ext;
}

} // namespace

/**
 * Implementation of the method which handles lightweight polyline entities.
 */
void RS_FilterDXFRW::addLWPolyline(const DRW_LWPolyline &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addLWPolyline");
  if (data.vertlist.empty()) {
    return;
  }

  const double extrusionMagnitude =
      std::hypot(data.extPoint.x, data.extPoint.y, data.extPoint.z);
  if (!std::isfinite(extrusionMagnitude) || extrusionMagnitude == 0.0) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::addLWPolyline: invalid extrusion normal");
    return;
  }

  // libdxfrw has already applied the OCS frame before this callback. Keep a
  // visible XY projection for non-axial planes, but mark it as lossy so it
  // cannot be edited as a native offset source or mistaken for source OCS.
  const bool projectedOcs = !hasNormalizedAxialExtrusion(data);
  if (projectedOcs && std::any_of(data.vertlist.cbegin(), data.vertlist.cend(),
                                  [](const auto& vertex) {
                                    return vertex && vertex->bulge != 0.0;
                                  })) {
    std::vector<PolylineVertexInput> vertices;
    vertices.reserve(data.vertlist.size());
    for (const auto &vertex : data.vertlist) {
      if (!vertex) return;
      vertices.push_back({vertex->x, vertex->y, vertex->bulge});
    }
    auto projected = projectBulgedPolylineOcs(
        data.extPoint, data.elevation, vertices, (data.flags & 0x1) != 0,
        true,
        m_currentContainer);
    if (!projected) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addLWPolyline: invalid bulged OCS projection");
      return;
    }
    const auto segmentCount = projected->size();
    for (auto &segment : *projected) {
      setEntityAttributes(segment.entity.get(), &data);
      segment.entity->setSourceHandle(0);
      segment.entity->setReactorHandles({});
      segment.entity->setXDictHandle(0);
      if (segment.conic)
        appendConicProjectionMarker(segment.entity.get(), 3, data.extPoint,
                                    segment.center, segment.axisU,
                                    segment.axisV, segment.start, segment.end);
      appendPolylineProjectionMarker(segment.entity.get(), data.extPoint,
                                     data.elevation, segment.ordinal,
                                     segmentCount, segment.bulge);
      m_currentContainer->addEntity(segment.entity.release());
    }
    return;
  }
  const bool reflectedOcs = data.extPoint.z < 0.0;
  RS_PolylineData d(RS_Vector{}, RS_Vector{}, data.flags & 0x1);
  auto polyline = std::make_unique<RS_Polyline>(m_currentContainer, d);
  setEntityAttributes(polyline.get(), &data);
  if (projectedOcs) {
    auto ext = polyline->getDrwExtData();
    ext.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("LibreCAD_POLYLINE_OCS")));
    ext.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord{data.extPoint.x, data.extPoint.y, data.extPoint.z}));
    ext.push_back(std::make_shared<DRW_Variant>(1040, data.elevation));
    polyline->setDrwExtData(std::move(ext));
  }

  std::vector<std::pair<RS_Vector, double>> verList;
  for (const auto &v : data.vertlist) {
    verList.emplace_back(std::make_pair(RS_Vector{v->x, v->y},
                                        reflectedOcs ? -v->bulge : v->bulge));
  }

  polyline->appendVertexs(verList);
  const bool defaultExtrusion = !projectedOcs && !reflectedOcs;
  bool hasVertexMetadata = false;
  for (const auto &v : data.vertlist) {
    if (v && (v->stawidth != 0.0 || v->endwidth != 0.0 || v->identifier != 0)) {
      hasVertexMetadata = true;
      break;
    }
  }
  if (data.width != 0.0 || data.elevation != 0.0 || data.thickness != 0.0 ||
      !defaultExtrusion || hasVertexMetadata) {
    auto ext = polylineXDataWithoutSidecar(*polyline);
    ext.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("LibreCAD_LWPOLYLINE")));
    ext.push_back(std::make_shared<DRW_Variant>(1040, data.width));
    ext.push_back(std::make_shared<DRW_Variant>(
        1040, projectedOcs ? 0.0
                           : (reflectedOcs ? -data.elevation : data.elevation)));
    ext.push_back(std::make_shared<DRW_Variant>(
        1040, projectedOcs ? 0.0
                           : (reflectedOcs ? -data.thickness : data.thickness)));
    ext.push_back(
        std::make_shared<DRW_Variant>(1010, DRW_Coord{0.0, 0.0, 1.0}));
    ext.push_back(std::make_shared<DRW_Variant>(
        1070, std::int32_t{static_cast<int>(data.vertlist.size())}));
    for (const auto &v : data.vertlist) {
      ext.push_back(std::make_shared<DRW_Variant>(1040, v ? v->stawidth : 0.0));
      ext.push_back(std::make_shared<DRW_Variant>(1040, v ? v->endwidth : 0.0));
      ext.push_back(std::make_shared<DRW_Variant>(
          1071, std::int32_t{v ? v->identifier : 0}));
    }
    polyline->setDrwExtData(std::move(ext));
  }
  m_currentContainer->addEntity(polyline.release());
}

/**
 * Implementation of the method which handles MLINESTYLE table entries.
 * Cache by name so a later addMLine can resolve element offsets/colors.
 */
void RS_FilterDXFRW::addMLineStyle(const DRW_MLineStyle &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addMLineStyle: %s (%zu elements)",
                  data.name.c_str(), data.elements.size());
  QString key = QString::fromUtf8(data.name.c_str());
  if (!key.isEmpty()) {
    m_mlineStyleCache[key] = data;
  }
  // Durable metadata (in ADDITION to the transient cache addMLine uses to
  // decompose). The DWG reader populates ONLY this; the DXF->DXF path keeps
  // MLINESTYLE in the raw net, so writeObjects dedups by handle to avoid a
  // double-emit.
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addMLineStyle(data);
  }
}

void RS_FilterDXFRW::addWipeoutVariables(const DRW_WipeoutVariables &data) {
  // DWG read populates only this typed metadata; DXF read also keeps it in the
  // raw net (writeObjects dedups by handle). Enables DWG->DXF typed re-emit.
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addWipeoutVariables(data);
  }
}

/**
 * Implementation of the method which handles MLINE entities.
 *
 * LibreCAD has no native multiline. Decompose each MLINE into N parallel
 * RS_Polylines (one per element in the referenced MLINESTYLE), with
 * round-trip metadata stored on each polyline's drwExtData so the export
 * path can reconstruct an MLINE on save.
 */
void RS_FilterDXFRW::addMLine(const DRW_MLine *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addMLine");
  if (!data || data->vertlist.empty() || data->numLines == 0)
    return;

  const int N = data->numLines;
  QString styleName = QString::fromUtf8(data->styleName.c_str());
  auto styleIt = m_mlineStyleCache.find(styleName);
  const DRW_MLineStyle *style =
      (styleIt != m_mlineStyleCache.end()) ? &styleIt->second : nullptr;

  // Compute effective per-element offsets after justification + scale.
  // Justification: 0=top, 1=zero/middle, 2=bottom. The reference offset
  // is removed from each element's offset so the chosen line aligns
  // with the baseline polyline path.
  std::vector<double> effOffsets(N, 0.0);
  if (style && static_cast<int>(style->elements.size()) == N) {
    double ref = 0.0;
    if (data->justification == 0) { // top
      for (auto &e : style->elements)
        ref = std::max(ref, e.offset);
    } else if (data->justification == 2) { // bottom
      for (auto &e : style->elements)
        ref = std::min(ref, e.offset);
    }
    for (int i = 0; i < N; ++i) {
      effOffsets[i] = (style->elements[i].offset - ref) * data->scale;
    }
  } else {
    // Fallback: evenly spaced [-(N-1)/2 .. +(N-1)/2] * scale.
    for (int i = 0; i < N; ++i) {
      effOffsets[i] = (i - 0.5 * (N - 1)) * data->scale;
    }
  }

  const QString mlineId = QStringLiteral("mline_%1").arg(data->handle);
  const bool closed = (data->openClosed & 0x1) != 0;

  for (int i = 0; i < N; ++i) {
    RS_PolylineData pd(RS_Vector{}, RS_Vector{}, closed);
    auto polyline = std::make_unique<RS_Polyline>(m_currentContainer, pd);
    setEntityAttributes(polyline.get(), data);

    for (const auto &v : data->vertlist) {
      RS_Vector miter(v.miterDir.x, v.miterDir.y);
      const double mlen = miter.magnitude();
      RS_Vector pos;
      if (mlen < RS_TOLERANCE) {
        pos = RS_Vector{v.position.x, v.position.y};
      } else {
        miter /= mlen;
        pos = RS_Vector{v.position.x + miter.x * effOffsets[i],
                        v.position.y + miter.y * effOffsets[i]};
      }
      polyline->addVertex(pos, 0.0, false);
    }

    // Round-trip metadata as XDATA. Schema per the implementation plan:
    //   1001 "LibreCAD_MLINE", 1000 mlineId, 1000 styleName,
    //   1071 styleHandle, 1040 scale, 1070 justification, 1070 elementCount,
    //   1070 elementIndex, 1040 offset, 1070 flags.
    // Anchor (i==0) additionally stores per-vertex baseline + miter
    // so the export side can reconstruct without averaging.
    std::vector<std::shared_ptr<DRW_Variant>> ext;
    ext.push_back(
        std::make_shared<DRW_Variant>(1001, std::string("LibreCAD_MLINE")));
    ext.push_back(std::make_shared<DRW_Variant>(1000, mlineId.toStdString()));
    ext.push_back(std::make_shared<DRW_Variant>(1000, data->styleName));
    ext.push_back(std::make_shared<DRW_Variant>(
        1071, static_cast<std::int32_t>(data->styleHandle)));
    ext.push_back(std::make_shared<DRW_Variant>(1040, data->scale));
    ext.push_back(
        std::make_shared<DRW_Variant>(1070, std::int32_t{data->justification}));
    ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{N}));
    ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{i}));
    ext.push_back(std::make_shared<DRW_Variant>(1040, effOffsets[i]));
    ext.push_back(
        std::make_shared<DRW_Variant>(1070, std::int32_t{data->openClosed}));
    if (i == 0) {
      // Anchor carries baseline + miter for each vertex.
      for (const auto &v : data->vertlist) {
        ext.push_back(std::make_shared<DRW_Variant>(
            1011, DRW_Coord(v.position.x, v.position.y, v.position.z)));
        ext.push_back(std::make_shared<DRW_Variant>(
            1013, DRW_Coord(v.miterDir.x, v.miterDir.y, v.miterDir.z)));
      }
    }
    polyline->setDrwExtData(std::move(ext));

    m_currentContainer->addEntity(polyline.release());
  }
}

/**
 * Implementation of the UNDERLAYDEFINITION callback.
 * Caches by handle so addUnderlay (entities arrive earlier) and the
 * export reconstruction can resolve filename + sheet on demand.
 */
void RS_FilterDXFRW::linkUnderlay(const DRW_UnderlayDefinition *d) {
  if (!d)
    return;
  RS_DEBUG->print("RS_FilterDXFRW::linkUnderlay: %s", d->filename.c_str());
  m_underlayDefMap[d->handle] = *d;
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addUnderlayDefinition(*d);
}

void RS_FilterDXFRW::addShape(const DRW_Shape &data) {
  if (m_graphic != nullptr) {
    const auto *block = dynamic_cast<const RS_Block *>(m_currentContainer);
    m_graphic->dwgAdvancedMetadata().addShape(
        data, QFileInfo(m_file).absolutePath().toStdString(),
        block != nullptr ? block->getName().toStdString() : std::string{});
  }
  RS_DEBUG->print("RS_FilterDXFRW::addShape: index %d style %d",
                  static_cast<int>(data.m_shapeIndex),
                  static_cast<int>(data.m_shapeFileHandle));
}

void RS_FilterDXFRW::addOle2Frame(const DRW_Ole2Frame &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addOle2Frame(data);
  RS_DEBUG->print("RS_FilterDXFRW::addOle2Frame: bytes %d declared %d",
                  static_cast<int>(data.m_payloadByteCount),
                  static_cast<int>(data.m_declaredPayloadLength));
}

void RS_FilterDXFRW::addOleFrame(const DRW_OleFrame &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addOleFrame(data);
  RS_DEBUG->print("RS_FilterDXFRW::addOleFrame: bytes %d declared %d",
                  static_cast<int>(data.m_payloadByteCount),
                  static_cast<int>(data.m_declaredPayloadLength));
}

/**
 * Implementation of the UNDERLAY entity callback (PDFUNDERLAY/DGNUNDERLAY/
 * DWFUNDERLAY).  Decomposes the underlay into a single closed RS_Polyline
 * showing the clip-boundary placeholder.  The filename + kind ride along
 * in XDATA so the export side can reconstruct the original UNDERLAY entity.
 *
 * Filename resolution: OBJECTS are parsed AFTER ENTITIES in libdxfrw, so
 * m_underlayDefMap may be empty here.  We store the definitionHandle in
 * XDATA only; on-demand lookups (UI tooltip, export reconstruction) use
 * the cache once it's populated by linkUnderlay.
 */
void RS_FilterDXFRW::addUnderlay(const DRW_Underlay *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addUnderlay");
  if (!data)
    return;

  // Build clip polygon in WCS. clipBoundary is in OCS-2D; for a typical
  // 2D extrusion (extPoint == (0,0,1)), OCS == WCS modulo position +
  // scale + rotation. LibreCAD is 2D so we project z-up regardless.
  std::vector<RS_Vector> verts;
  const bool fallbackPreviewGenerated = true;
  if (data->clipBoundary.size() >= 3) {
    verts.reserve(data->clipBoundary.size());
    for (const auto &v : data->clipBoundary) {
      verts.emplace_back(v.x, v.y);
    }
  } else if (data->clipBoundary.size() == 2) {
    // Two corners of an axis-aligned rectangle (in OCS).
    const auto &a = data->clipBoundary[0];
    const auto &b = data->clipBoundary[1];
    verts.emplace_back(a.x, a.y);
    verts.emplace_back(b.x, a.y);
    verts.emplace_back(b.x, b.y);
    verts.emplace_back(a.x, b.y);
  } else {
    // No clip — synthesize a unit-square placeholder centered on origin.
    // Real underlay sizes need PDF page dims we don't have access to.
    verts.emplace_back(-0.5, -0.5);
    verts.emplace_back(0.5, -0.5);
    verts.emplace_back(0.5, 0.5);
    verts.emplace_back(-0.5, 0.5);
  }

  // Apply scale, rotation, translation (rotation is in radians per DWG).
  const double cs = std::cos(data->rotation);
  const double sn = std::sin(data->rotation);
  for (auto &p : verts) {
    const double sx = p.x * data->scale.x;
    const double sy = p.y * data->scale.y;
    const double rx = sx * cs - sy * sn;
    const double ry = sx * sn + sy * cs;
    p = RS_Vector{rx + data->position.x, ry + data->position.y};
  }

  RS_PolylineData pd(RS_Vector{}, RS_Vector{}, /*closed=*/true);
  auto polyline = new RS_Polyline(m_currentContainer, pd);
  setEntityAttributes(polyline, data);
  for (const auto &p : verts)
    polyline->addVertex(p, 0.0, false);

  // Round-trip metadata as XDATA. App marker LibreCAD_UNDERLAY.
  const QString underlayId = QStringLiteral("underlay_%1").arg(data->handle);
  const char *kindStr = (data->kind == DRW_Underlay::DGN)   ? "DGN"
                        : (data->kind == DRW_Underlay::DWF) ? "DWF"
                                                            : "PDF";
  std::vector<std::shared_ptr<DRW_Variant>> ext;
  ext.push_back(
      std::make_shared<DRW_Variant>(1001, std::string("LibreCAD_UNDERLAY")));
  ext.push_back(std::make_shared<DRW_Variant>(1000, underlayId.toStdString()));
  ext.push_back(std::make_shared<DRW_Variant>(1000, std::string(kindStr)));
  ext.push_back(std::make_shared<DRW_Variant>(
      1071, std::int32_t{static_cast<int>(data->definitionHandle)}));
  ext.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data->position.x, data->position.y, data->position.z)));
  ext.push_back(std::make_shared<DRW_Variant>(1000, std::string("EXTRUSION")));
  ext.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data->extPoint.x, data->extPoint.y, data->extPoint.z)));
  ext.push_back(std::make_shared<DRW_Variant>(1000, std::string("SCALE3")));
  ext.push_back(std::make_shared<DRW_Variant>(1040, data->scale.x));
  ext.push_back(std::make_shared<DRW_Variant>(1040, data->scale.y));
  ext.push_back(std::make_shared<DRW_Variant>(1040, data->scale.z));
  ext.push_back(std::make_shared<DRW_Variant>(1040, data->rotation));
  ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{data->flags}));
  ext.push_back(
      std::make_shared<DRW_Variant>(1070, std::int32_t{data->contrast}));
  ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{data->fade}));
  if (data->clipBoundary.empty()) {
    ext.push_back(std::make_shared<DRW_Variant>(1000, std::string("NO_CLIP")));
  } else {
    ext.push_back(
        std::make_shared<DRW_Variant>(1000, std::string("CLIP_ORIGINAL")));
    for (const DRW_Coord &point : data->clipBoundary) {
      ext.push_back(std::make_shared<DRW_Variant>(
          1010, DRW_Coord(point.x, point.y, point.z)));
    }
  }
  if (!data->inverseClipBoundary.empty() || (data->flags & 0x10) != 0) {
    ext.push_back(
        std::make_shared<DRW_Variant>(1000, std::string("INVERSE_CLIP")));
    for (const DRW_Coord &point : data->inverseClipBoundary) {
      ext.push_back(std::make_shared<DRW_Variant>(
          1010, DRW_Coord(point.x, point.y, point.z)));
    }
  }
  polyline->setDrwExtData(std::move(ext));

  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addUnderlay(*data,
                                                 fallbackPreviewGenerated);
  m_currentContainer->addEntity(polyline);
}

/**
 * Implementation of the method which handles polyline entities.
 */
void RS_FilterDXFRW::addPolyline(const DRW_Polyline &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addPolyline");
  if (data.flags & 0x10) {
    // the polyline is a polygon mesh
    int M = data.vertexcount;
    int N = data.facecount;
    const bool canRenderFallback =
        M > 0 && N > 0 && data.vertlist.size() == static_cast<size_t>(M * N) &&
        data.curvetype == 0;
    if (m_graphic != nullptr)
      m_graphic->dwgAdvancedMetadata().addMeshPolyline(data, canRenderFallback);
    if (M <= 0 || N <= 0 ||
        data.vertlist.size() != static_cast<size_t>(M * N)) {
      return; // invalid mesh
    }
    if (data.curvetype != 0) {
      return; // smooth surfaces not handled
    }
    bool closedM = (data.flags & 0x1);  // closed in M direction
    bool closedN = (data.flags & 0x20); // closed in N direction
    const std::string meshId =
        std::string("polyline_mesh_") + std::to_string(data.handle);
    const int meshElementCount = M + N;
    auto makeMeshExtData = [&](int elementIndex, const std::string &role,
                               int roleIndex, bool anchor) {
      std::vector<std::shared_ptr<DRW_Variant>> ext;
      ext.push_back(std::make_shared<DRW_Variant>(
          1001, std::string("LibreCAD_POLYLINE_MESH")));
      ext.push_back(std::make_shared<DRW_Variant>(1000, meshId));
      ext.push_back(std::make_shared<DRW_Variant>(1000, role));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{elementIndex}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{meshElementCount}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{roleIndex}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.flags}));
      ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{M}));
      ext.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{N}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.smoothM}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.smoothN}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.curvetype}));
      if (anchor) {
        for (const auto &vertex : data.vertlist) {
          if (!vertex) {
            continue;
          }
          ext.push_back(std::make_shared<DRW_Variant>(
              1010, DRW_Coord{vertex->basePoint.x, vertex->basePoint.y,
                              vertex->basePoint.z}));
        }
      }
      return ext;
    };
    auto addMeshSidecarMetadata = [&](const RS_Entity *entity, int elementIndex,
                                      const std::string &role, int roleIndex,
                                      bool anchor) {
      if (m_graphic == nullptr || entity == nullptr)
        return;
      LC_DwgAdvancedMetadata::MeshSidecarRecord record;
      record.sourceHandle = data.handle;
      record.fallbackEntityId = entity->getId();
      record.meshId = meshId;
      record.role = role;
      record.elementIndex = elementIndex;
      record.elementCount = meshElementCount;
      record.roleIndex = roleIndex;
      record.flags = data.flags;
      record.mCount = M;
      record.nCount = N;
      record.smoothM = data.smoothM;
      record.smoothN = data.smoothN;
      record.curveType = data.curvetype;
      record.sourceVertexCount = anchor ? data.vertlist.size() : 0u;
      record.anchor = anchor;
      m_graphic->dwgAdvancedMetadata().addMeshSidecar(std::move(record));
    };

    // Add row polylines (along N direction)
    for (int i = 0; i < M; i++) {
      RS_PolylineData pd(RS_Vector(), RS_Vector(), closedN);
      auto pl = std::make_unique<RS_Polyline>(m_currentContainer, pd);
      setEntityAttributes(pl.get(), &data);
      for (int j = 0; j < N; j++) {
        auto v = data.vertlist.at(i * N + j);
        auto basePoint = v->basePoint;
        RS_Vector pos(basePoint.x, basePoint.y);
        pl->addVertex(pos, 0.0, false);
      }
      pl->setDrwExtData(makeMeshExtData(i, "row", i, i == 0));
      addMeshSidecarMetadata(pl.get(), i, "row", i, i == 0);
      m_currentContainer->addEntity(pl.release());
    }

    // Add column polylines (along M direction)
    for (int j = 0; j < N; j++) {
      RS_PolylineData pd(RS_Vector(), RS_Vector(), closedM);
      auto pl = std::make_unique<RS_Polyline>(m_currentContainer, pd);
      setEntityAttributes(pl.get(), &data);
      for (int i = 0; i < M; i++) {
        auto v = data.vertlist.at(i * N + j);
        RS_Vector pos(v->basePoint.x, v->basePoint.y);
        pl->addVertex(pos, 0.0, false);
      }
      pl->setDrwExtData(makeMeshExtData(M + j, "column", j, false));
      addMeshSidecarMetadata(pl.get(), M + j, "column", j, false);
      m_currentContainer->addEntity(pl.release());
    }
    return;
  }

  if (data.flags & 0x40) {
    // the polyline is a polyface mesh
    std::vector<RS_Vector> vertices;
    std::vector<DRW_Coord> sourceVertices;
    std::vector<std::shared_ptr<DRW_Vertex>> faceRecords;
    for (const std::shared_ptr<DRW_Vertex> &v : data.vertlist) {
      if (!v) {
        continue;
      }
      const bool coordinateVertex =
          v->dwgSubtype() == DRW_Vertex::DwgSubtype::Polyface ||
          ((v->flags & 0x40) != 0 && (v->flags & 0x80) != 0);
      const bool faceRecord =
          v->dwgSubtype() == DRW_Vertex::DwgSubtype::PolyfaceFace ||
          ((v->flags & 0x80) != 0 && (v->flags & 0x40) == 0);
      if (coordinateVertex) {
        vertices.emplace_back(v->basePoint.x, v->basePoint.y);
        sourceVertices.emplace_back(v->basePoint.x, v->basePoint.y,
                                    v->basePoint.z);
      } else if (faceRecord) {
        faceRecords.push_back(v);
      }
    }
    const std::string polyfaceId =
        std::string("polyline_pface_") + std::to_string(data.handle);
    auto makePolyfaceExtData = [&](const DRW_Vertex &face, int faceIndex,
                                   bool anchor) {
      std::vector<std::shared_ptr<DRW_Variant>> ext;
      ext.push_back(std::make_shared<DRW_Variant>(
          1001, std::string("LibreCAD_POLYLINE_PFACE")));
      ext.push_back(std::make_shared<DRW_Variant>(1000, polyfaceId));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{faceIndex}));
      ext.push_back(std::make_shared<DRW_Variant>(
          1070, std::int32_t{static_cast<int>(faceRecords.size())}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.flags}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.vertexcount}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{data.facecount}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{face.vindex1}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{face.vindex2}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{face.vindex3}));
      ext.push_back(
          std::make_shared<DRW_Variant>(1070, std::int32_t{face.vindex4}));
      if (anchor) {
        for (const auto &coord : sourceVertices) {
          ext.push_back(std::make_shared<DRW_Variant>(1010, coord));
        }
      }
      return ext;
    };
    // add faces as closed polylines
    for (size_t faceIndex = 0; faceIndex < faceRecords.size(); ++faceIndex) {
      const auto &f = faceRecords[faceIndex];
      std::vector<int> indices = {
          {f->vindex1, f->vindex2, f->vindex3, f->vindex4}};
      int num_points = (f->vindex4 == 0) ? 3 : 4;
      RS_PolylineData pd(RS_Vector(), RS_Vector(), true); // closed
      auto pl = std::make_unique<RS_Polyline>(m_currentContainer, pd);
      setEntityAttributes(pl.get(), &data);
      bool valid = true;
      for (int k = 0; k < num_points; ++k) {
        int idx = std::abs(indices[k]);
        if (idx < 1 || idx > static_cast<int>(vertices.size())) {
          valid = false;
          break;
        }
        pl->addVertex(vertices[idx - 1], 0.0);
      }
      if (valid) {
        pl->setDrwExtData(makePolyfaceExtData(*f, static_cast<int>(faceIndex),
                                              faceIndex == 0));
        m_currentContainer->addEntity(pl.release());
      }
    }
    return;
  }

  const bool is2dPolyline = (data.flags & (8 | 16 | 64)) == 0;
  const bool projectedOcs =
      is2dPolyline && !hasNormalizedAxialExtrusion(data);
  const bool reflectedOcs =
      is2dPolyline && !projectedOcs && data.extPoint.z < 0.0;
  if (projectedOcs && std::any_of(data.vertlist.cbegin(), data.vertlist.cend(),
                                  [](const auto &vertex) {
                                    return vertex && vertex->bulge != 0.0;
                                  })) {
    std::vector<PolylineVertexInput> vertices;
    vertices.reserve(data.vertlist.size());
    for (const auto &vertex : data.vertlist) {
      if (!vertex) return;
      vertices.push_back({vertex->basePoint.x, vertex->basePoint.y,
                          vertex->bulge});
    }
    auto projected = projectBulgedPolylineOcs(
        data.extPoint, data.basePoint.z, vertices, (data.flags & 0x1) != 0,
        false,
        m_currentContainer);
    if (!projected) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addPolyline: invalid bulged OCS projection");
      return;
    }
    const auto segmentCount = projected->size();
    for (auto &segment : *projected) {
      setEntityAttributes(segment.entity.get(), &data);
      segment.entity->setSourceHandle(0);
      segment.entity->setReactorHandles({});
      segment.entity->setXDictHandle(0);
      if (segment.conic)
        appendConicProjectionMarker(segment.entity.get(), 3, data.extPoint,
                                    segment.center, segment.axisU,
                                    segment.axisV, segment.start, segment.end);
      appendPolylineProjectionMarker(segment.entity.get(), data.extPoint,
                                     data.basePoint.z, segment.ordinal,
                                     segmentCount, segment.bulge);
      m_currentContainer->addEntity(segment.entity.release());
    }
    return;
  }
  std::vector<RS_Vector> positions;
  if (projectedOcs) {
    if (std::any_of(data.vertlist.cbegin(), data.vertlist.cend(),
                    [](const auto& vertex) {
                      return !vertex || vertex->bulge != 0.0;
                    })) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW::addPolyline: skipped non-axial bulged projection");
      return;
    }
    positions.reserve(data.vertlist.size());
    for (const auto& vertex : data.vertlist) {
      DRW_Coord projected;
      if (!vertex ||
          !projectPolylineOcsPoint(data.extPoint, data.basePoint.z,
                                   vertex->basePoint.x, vertex->basePoint.y,
                                   projected)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW::addPolyline: invalid non-axial OCS projection");
        return;
      }
      positions.emplace_back(projected.x, projected.y);
    }
  } else {
    positions.reserve(data.vertlist.size());
    for (const auto& vertex : data.vertlist) {
      if (!vertex) return;
      positions.emplace_back(reflectedOcs ? -vertex->basePoint.x
                                          : vertex->basePoint.x,
                             vertex->basePoint.y);
    }
  }

  RS_PolylineData pd(RS_Vector{}, RS_Vector{}, data.flags & 0x1);
  auto polyline = std::make_unique<RS_Polyline>(m_currentContainer, pd);
  setEntityAttributes(polyline.get(), &data);
  if (projectedOcs) {
    auto ext = polyline->getDrwExtData();
    ext.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("LibreCAD_POLYLINE_OCS")));
    ext.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord{data.extPoint.x, data.extPoint.y, data.extPoint.z}));
    ext.push_back(std::make_shared<DRW_Variant>(1040, data.basePoint.z));
    polyline->setDrwExtData(std::move(ext));
  }
  if (data.flags & 8) {
    auto ext = polyline->getDrwExtData();
    ext.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("LibreCAD_POLYLINE_3D")));
    ext.push_back(std::make_shared<DRW_Variant>(
        1000, std::string("projected-to-xy")));
    polyline->setDrwExtData(std::move(ext));
  }

  if (data.vertlist.empty()) {
    m_currentContainer->addEntity(polyline.release());
    return;
  }

  auto vert0 = data.vertlist[0];
  RS_Vector first_pos = positions[0];
  const double firstBulge =
      projectedOcs ? 0.0 : reflectedOcs ? -vert0->bulge : vert0->bulge;
  polyline->addVertex(first_pos, firstBulge, false);
  RS_Vector prev_pos = first_pos;

  bool closed = (data.flags & 0x1) != 0;
  size_t num_segments =
      closed ? data.vertlist.size() : data.vertlist.size() - 1;

  for (size_t i = 0; i < num_segments; ++i) {
    size_t vert_idx = (i + 1) % data.vertlist.size();
    auto vert = data.vertlist[vert_idx];
    RS_Vector curr_pos = positions[vert_idx];

    size_t bulge_idx = i % data.vertlist.size();
    double segmentBulge =
        projectedOcs ? 0.0 : data.vertlist[bulge_idx]->bulge;
    if (reflectedOcs)
      segmentBulge = -segmentBulge;
    double nextBulge = projectedOcs ? 0.0 : vert->bulge;
    if (reflectedOcs)
      nextBulge = -nextBulge;
    const auto &extData = data.vertlist[bulge_idx]->extData;

    addPolylineSegment(*polyline, prev_pos, curr_pos, segmentBulge, nextBulge,
                       extData);

    prev_pos = curr_pos;
  }

  if (closed) {
    polyline->setFlag(RS2::FlagClosed);
    polyline->getData().endpoint = polyline->getData().startpoint;
  } else {
    polyline->endPolyline();
  }

  bool hasVertexMetadata = data.defstawidth != 0.0 || data.defendwidth != 0.0;
  for (const auto &vertex : data.vertlist) {
    if (vertex && (vertex->stawidth != 0.0 || vertex->endwidth != 0.0 ||
                   vertex->identifier != 0)) {
      hasVertexMetadata = true;
      break;
    }
  }
  if (is2dPolyline && (projectedOcs || data.basePoint.z != 0.0 ||
                       data.thickness != 0.0 || reflectedOcs ||
                       hasVertexMetadata)) {
    auto ext = polylineXDataWithoutSidecar(*polyline);
    ext.push_back(std::make_shared<DRW_Variant>(
        1001, std::string("LibreCAD_LWPOLYLINE")));
    ext.push_back(std::make_shared<DRW_Variant>(1040, 0.0));
    ext.push_back(std::make_shared<DRW_Variant>(
        1040, projectedOcs ? 0.0
                           : reflectedOcs ? -data.basePoint.z
                                          : data.basePoint.z));
    ext.push_back(std::make_shared<DRW_Variant>(
        1040, projectedOcs ? 0.0
                           : reflectedOcs ? -data.thickness
                                          : data.thickness));
    ext.push_back(
        std::make_shared<DRW_Variant>(1010, DRW_Coord{0.0, 0.0, 1.0}));
    ext.push_back(std::make_shared<DRW_Variant>(
        1070, std::int32_t{static_cast<int>(data.vertlist.size())}));
    for (const auto &vertex : data.vertlist) {
      const double startWidth = vertex && vertex->stawidth != 0.0
                                    ? vertex->stawidth
                                    : data.defstawidth;
      const double endWidth = vertex && vertex->endwidth != 0.0
                                  ? vertex->endwidth
                                  : data.defendwidth;
      ext.push_back(std::make_shared<DRW_Variant>(1040, startWidth));
      ext.push_back(std::make_shared<DRW_Variant>(1040, endWidth));
      ext.push_back(std::make_shared<DRW_Variant>(
          1071, std::int32_t{vertex ? vertex->identifier : 0}));
    }
    polyline->setDrwExtData(std::move(ext));
  }

  m_currentContainer->addEntity(polyline.release());
}

bool RS_FilterDXFRW::handleQuadraticConicSpline(
    const DRW_Spline *data, const LC_OffsetCurveXData::XData *remaining) {
  if (data->degree != 2 || data->controllist.size() != 3) {
    return false;
  }

  // Three explicit branches by middle weight: hyperbola (w>1), parabola
  // (weights absent or w=1), or fall-through for ellipse arc (w<1) and
  // anything else the dispatcher can't classify cleanly.
  std::unique_ptr<RS_Entity> en =
      LC_HyperbolaSpline::splineToHyperbola(*data, m_currentContainer);
  if (en == nullptr) {
    en = LC_ParabolaSpline::splineToParabola(*data, m_currentContainer);
  }
  if (en == nullptr) {
    // Not a hyperbola or parabola — likely an ellipse arc (w<1), a
    // collinear/degenerate spline, or a non-canonical knot vector. Let
    // the caller fall through to the generic addSpline path so the
    // entity isn't silently mis-classified as a parabola.
    RS_DEBUG->print("RS_FilterDXFRW::handleQuadraticConicSpline: "
                    "degree-2/3-control spline not classified as "
                    "parabola or hyperbola; falling through to addSpline");
    return false;
  }
  applyImportedSplineAttributes(en.get(), data, remaining);
  en->update();
  m_currentContainer->addEntity(en.release());

  return true;
}

std::unique_ptr<RS_Spline> RS_FilterDXFRW::ordinarySpline(const DRW_Spline &data) {
  return makeSplineFromDrw(m_currentContainer, data, data.weightlist);
}

/**
 * Implementation of the method which handles splines.
 */
void RS_FilterDXFRW::addSpline(const DRW_Spline *data) {
  if (data == nullptr) return;
  RS_DEBUG->print("RS_FilterDXFRW::addSpline: degree: %d", data->degree);
  namespace xd = LC_OffsetCurveXData;
  const auto context = offsetInputContext();
  const auto parsed = xd::parseAndStrip(data->extData,
      context ? context->options : xd::Options{});
  const xd::XData *remaining = parsed.remaining ? &*parsed.remaining : nullptr;
  if (addOffsetSpline(*data, parsed, context.has_value(), remaining)) return;

  // Special case: rational quadratic conic (hyperbola or parabola)
  if (handleQuadraticConicSpline(data, remaining)) {
    return; // Conic handled successfully
  }

  // Spline points case. Weighted degree-2 splines are exact rational conics
  // or NURBS segments; keep them on the RS_Spline path so weights survive.
  const auto nonzeroTangent = [](const DRW_Coord &tangent) {
    return tangent.x != 0.0 || tangent.y != 0.0 || tangent.z != 0.0;
  };
  const bool hasFitTangents = nonzeroTangent(data->tgStart) ||
                              nonzeroTangent(data->tgEnd);
  const bool splineClosed = (data->flags & 0x1) != 0;
  const bool splinePeriodic = (data->flags & 0x2) != 0;
  size_t splineControlCount = data->controllist.size();
  bool validPeriodicControlNet = !splinePeriodic;
  if (splinePeriodic && splineClosed && data->degree == 2 &&
      splineControlCount > 2 &&
      data->knotslist.size() == splineControlCount + 3) {
    validPeriodicControlNet = true;
    const auto samePoint = [&](size_t a, size_t b) {
      const auto& lhs = data->controllist[a];
      const auto& rhs = data->controllist[b];
      if (!lhs || !rhs) return false;
      const double scale = std::max({1.0, std::abs(lhs->x), std::abs(lhs->y),
                                     std::abs(rhs->x), std::abs(rhs->y)});
      return std::hypot(lhs->x - rhs->x, lhs->y - rhs->y) <= 1.0e-12 * scale;
    };
    for (size_t i = 0; i < 2; ++i) {
      validPeriodicControlNet = validPeriodicControlNet &&
          samePoint(i, splineControlCount - 2 + i);
    }
    if (validPeriodicControlNet) {
      const double knotStep = data->knotslist[1] - data->knotslist[0];
      validPeriodicControlNet = std::isfinite(knotStep) && knotStep > 0.0;
      for (size_t i = 1; validPeriodicControlNet &&
                          i < data->knotslist.size(); ++i) {
        const double step = data->knotslist[i] - data->knotslist[i - 1];
        validPeriodicControlNet = std::isfinite(step) &&
            std::abs(step - knotStep) <= 1.0e-12 * std::max(1.0, knotStep);
      }
    }
    if (validPeriodicControlNet)
      splineControlCount -= 2;
  }
  const bool validSplinePointsLayout = validPeriodicControlNet &&
      (!splineClosed || splinePeriodic || data->controllist.empty());
  if (data->degree == 2 && !hasRationalSplineWeights(data) &&
      !hasSupportedSplineRawNetMarker(data->extData) &&
      validSplinePointsLayout &&
      (!hasFitTangents || data->controllist.empty()) &&
      (data->controllist.empty() || data->fitlist.empty())) {
    const bool controlOnly = data->nfit == 0;
    LC_SplinePointsData d(splineClosed, false);
    d.useControlPoints = controlOnly;
    const auto splinePoints = new LC_SplinePoints(m_currentContainer, d);
    applyImportedSplineAttributes(splinePoints, data, remaining);

    for (size_t i = 0; i < splineControlCount; ++i) {
      const auto& vert = data->controllist[i];
      if (vert) {
        splinePoints->addControlPoint({vert->x, vert->y});
      }
    }
    for (const auto &vert : data->fitlist) {
      if (vert) {
        splinePoints->addPoint({vert->x, vert->y});
      }
    }
    if (std::isfinite(data->tolfit) && data->tolfit > 0.0)
      splinePoints->getData().fitTolerance = data->tolfit;
    splinePoints->getData().fitTangentsConstrained =
        hasFitTangents;
    splinePoints->getData().fitStartTangent =
        {data->tgStart.x, data->tgStart.y, data->tgStart.z};
    splinePoints->getData().fitEndTangent =
        {data->tgEnd.x, data->tgEnd.y, data->tgEnd.z};

    splinePoints->update();
    m_currentContainer->addEntity(splinePoints);
    return;
  }

  // General spline (degree 1-MaxSupportedDegree)
  if (data->degree < 1) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::addSpline: unsupported spline degree %d",
                    data->degree);
    return;
  }
  if (data->degree > RS_Spline::MaxSupportedDegree) {
    std::unique_ptr<LC_SplinePoints> sampled =
        approximateDrwSpline(m_currentContainer, data);
    if (sampled) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addSpline: approximating unsupported "
                      "spline degree %d",
                      data->degree);
      applyImportedSplineAttributes(sampled.get(), data, remaining);
      sampled->update();
      m_currentContainer->addEntity(sampled.release());
      return;
    }

    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::addSpline: unsupported spline degree %d",
                    data->degree);
    return;
  }

  // Control points and weights. Non-rational B-splines have no weight array
  // (weight=1.0 implied); only warn for rational splines (flag bit 2).
  size_t numCtrl = data->controllist.size();
  bool isRational = (data->flags & 0x4) != 0;
  if (isRational && numCtrl != data->weightlist.size()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::addSpline: rational spline control "
                    "points (%zu) != weights (%zu)",
                    numCtrl, data->weightlist.size());
  }

  const auto preserveFitMetadata = [data, hasFitTangents](RS_Spline *spline) {
    if (spline == nullptr) return;
    RS_SplineData &target = spline->getData();
    target.fitTangentsConstrained =
        hasFitTangents;
    target.fitStartTangent =
        {data->tgStart.x, data->tgStart.y, data->tgStart.z};
    target.fitEndTangent =
        {data->tgEnd.x, data->tgEnd.y, data->tgEnd.z};
    if (data->fitlist.empty()) {
      spline->bindFitDefinitionToCurrentData();
      return;
    }
    if (data->fitlist.size() > RS_SplineFitBudget::MaxPointCount) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW::addSpline: dropping over-limit fit metadata; "
          "keeping serialized control net");
      target.clearFitDefinition();
      spline->bindFitDefinitionToCurrentData();
      return;
    }
    std::vector<RS_Vector> fitPoints;
    fitPoints.reserve(data->fitlist.size());
    for (const auto &coord : data->fitlist) {
      if (!coord)
        return;
      fitPoints.emplace_back(coord->x, coord->y);
    }
    target.fitPoints = std::move(fitPoints);
    if (std::isfinite(data->tolfit) && data->tolfit > 0.0)
      target.fitTolerance = data->tolfit;
    spline->bindFitDefinitionToCurrentData();
  };

  if (numCtrl != 0) {
    std::unique_ptr<RS_Spline> spline =
        makeSplineFromDrw(m_currentContainer, *data, data->weightlist);
    preserveFitMetadata(spline.get());
    applyImportedSplineAttributes(spline.get(), data, remaining);
    m_currentContainer->addEntity(spline.release());
    return;
  }

  // Fit points fallback
  const bool isClosed = (data->flags & 0x1) == 0x1;
  RS_SplineData d(data->degree, false);
  d.type = isClosed ? RS_SplineData::SplineType::Standard
                    : RS_SplineData::SplineType::ClampedOpen;

  auto spline = std::make_unique<RS_Spline>(m_currentContainer, d);
  applyImportedSplineAttributes(spline.get(), data, remaining);

  if (data->degree != 2) {
    if (data->fitlist.size() < 2 ||
        data->fitlist.size() > RS_SplineFitBudget::MaxPointCount) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW::addSpline: refusing fit-only spline outside "
          "supported point-count bounds");
      return;
    }
    std::vector<RS_Vector> fitPoints;
    fitPoints.reserve(data->fitlist.size());
    for (const auto &coord : data->fitlist) {
      if (!coord) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW::addSpline: refusing fit-only spline with a "
            "missing fit point");
        return;
      }
      fitPoints.emplace_back(coord->x, coord->y);
    }
    const RS_Vector startTangent{data->tgStart.x, data->tgStart.y,
                                 data->tgStart.z};
    const RS_Vector endTangent{data->tgEnd.x, data->tgEnd.y,
                               data->tgEnd.z};
    const bool tangentInterpolationSucceeded =
        data->degree == 3 && !isClosed && hasFitTangents &&
        spline->setFitPointsWithTangents(fitPoints, startTangent,
                                         endTangent);
    if (tangentInterpolationSucceeded) {
      if (std::isfinite(data->tolfit) && data->tolfit > 0.0)
        spline->getData().fitTolerance = data->tolfit;
    } else {
      if (!spline->trySetFitPoints(fitPoints)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW::addSpline: refusing fit-only interpolation "
            "that exceeds limits or is not solvable");
        return;
      }
      preserveFitMetadata(spline.get());
    }
  }

  if (isClosed) {
    spline->setClosed(true);
  }

  spline->bindFitDefinitionToCurrentData();
  spline->update();
  m_currentContainer->addEntity(spline.release());
}

/**
 * Handles a HELIX entity. LibreCAD has no native helix; the entity is mapped
 * to its spline approximation via addSpline. The AcDbHelix axis/turns metadata
 * (radius, turns, turnHeight, axisVector, ...) is preserved across a DWG
 * round-trip but is not represented in the RS entity model, so it is dropped
 * on import.
 */
void RS_FilterDXFRW::addHelix(const DRW_Helix *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addHelix: mapping HELIX to spline "
                  "approximation (axis/turns metadata dropped)");
  addSpline(data);
}
