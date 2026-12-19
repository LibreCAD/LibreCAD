/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's import of points, lines, circles, arcs, ellipses, solids and modeler geometry.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

bool needsWcsThicknessSidecar(const DRW_Point &entity) {
  return entity.basePoint.z != 0.0 || entity.thickness != 0.0 ||
         entity.extPoint.x != 0.0 || entity.extPoint.y != 0.0 ||
         entity.extPoint.z != 1.0 || entity.xAxisAngle != 0.0;
}

bool needsWcsThicknessSidecar(const DRW_Line &entity) {
  return needsWcsThicknessSidecar(static_cast<const DRW_Point &>(entity)) ||
         entity.secPoint.z != 0.0;
}

bool needsArcOcsSidecar(const DRW_Arc &entity) {
  return entity.basePoint.z != 0.0 || entity.thickness != 0.0 ||
         entity.extPoint.x != 0.0 || entity.extPoint.y != 0.0 ||
         entity.extPoint.z != 1.0;
}

bool needsCircleOcsSidecar(const DRW_Circle &entity) {
  return entity.basePoint.z != 0.0 || entity.thickness != 0.0 ||
         entity.extPoint.x != 0.0 || entity.extPoint.y != 0.0 ||
         entity.extPoint.z != 1.0;
}

DRW_Coord sourceAxialOcsCenter(const DRW_Circle &entity) {
  DRW_Coord center = entity.basePoint;
  if (entity.extPoint.z < 0.0) {
    center.x = -center.x;
    center.z = -center.z;
  }
  return center;
}

} // namespace

/**
 * Implementation of the method which handles point entities.
 */
void RS_FilterDXFRW::addPoint(const DRW_Point &data) {
  const RS_Vector v(data.basePoint.x, data.basePoint.y);
  const auto entity = new RS_Point(m_currentContainer, RS_PointData(v));
  setEntityAttributes(entity, &data);
  if (needsWcsThicknessSidecar(data)) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1011, DRW_Coord(data.extPoint.x, data.extPoint.y, data.extPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
    payload.push_back(std::make_shared<DRW_Variant>(1041, data.xAxisAngle));
    appendTypeSidecar(entity, kPointExtrusionMarker, std::move(payload));
  }
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles line entities.
 */
void RS_FilterDXFRW::addLine(const DRW_Line &data) {
  RS_DEBUG->print("RS_FilterDXF::addLine");

  RS_Vector v1(data.basePoint.x, data.basePoint.y);
  RS_Vector v2(data.secPoint.x, data.secPoint.y);

  RS_DEBUG->print("RS_FilterDXF::addLine: create line");

  if (!m_currentContainer) {
    RS_DEBUG->print("RS_FilterDXF::addLine: currentContainer is nullptr");
  }

  const auto entity = new RS_Line{m_currentContainer, {v1, v2}};
  RS_DEBUG->print("RS_FilterDXF::addLine: set attributes");
  setEntityAttributes(entity, &data);
  if (needsWcsThicknessSidecar(data)) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1012, DRW_Coord(data.extPoint.x, data.extPoint.y, data.extPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
    appendTypeSidecar(entity, kLineExtrusionMarker, std::move(payload));
  }

  RS_DEBUG->print("RS_FilterDXF::addLine: add entity");

  if (m_currentContainer) {
    m_currentContainer->addEntity(entity);
  }

  RS_DEBUG->print("RS_FilterDXF::addLine: OK");
}

void RS_FilterDXFRW::add3DLine(const DRW_3DLine &data) {
  RS_DEBUG->print("RS_FilterDXF::add3DLine");

  const auto entity =
      new RS_Line{m_currentContainer,
                  {RS_Vector(data.basePoint.x, data.basePoint.y),
                   RS_Vector(data.secPoint.x, data.secPoint.y)}};
  setEntityAttributes(entity, &data);

  // Preserve the entity kind and all fields because RS_Line cannot retain
  // 3D coordinates or distinguish a modern 3DLINE from an ordinary LINE.
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1012, DRW_Coord(data.extPoint.x, data.extPoint.y, data.extPoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
  appendTypeSidecar(entity, k3DLineMarker, std::move(payload));
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles ray entities.
 */
void RS_FilterDXFRW::addRay(const DRW_Ray &data) {
  RS_DEBUG->print("RS_FilterDXF::addRay");

  RS_Vector v1{data.basePoint.x, data.basePoint.y};
  RS_Vector v2{data.basePoint.x + data.secPoint.x,
               data.basePoint.y + data.secPoint.y};

  RS_DEBUG->print("RS_FilterDXF::addRay: create line");

  if (!m_currentContainer) {
    RS_DEBUG->print("RS_FilterDXF::addRay: currentContainer is nullptr");
  }

  const auto entity = new RS_Line{m_currentContainer, {v1, v2}};
  RS_DEBUG->print("RS_FilterDXF::addRay: set attributes");
  setEntityAttributes(entity, &data);

  // F2 sidecar: base point + direction (preserve Z for full fidelity).
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
  appendTypeSidecar(entity, kRayMarker, std::move(payload));

  RS_DEBUG->print("RS_FilterDXF::addRay: add entity");

  if (m_currentContainer) {
    m_currentContainer->addEntity(entity);
  }

  RS_DEBUG->print("RS_FilterDXF::addRay: OK");
}

/**
 * Implementation of the method which handles line entities.
 */
void RS_FilterDXFRW::addXline(const DRW_Xline &data) {
  RS_DEBUG->print("RS_FilterDXF::addXline");

  RS_Vector v1(data.basePoint.x, data.basePoint.y);
  RS_Vector v2(data.basePoint.x + data.secPoint.x,
               data.basePoint.y + data.secPoint.y);

  RS_DEBUG->print("RS_FilterDXF::addXline: create line");

  if (!m_currentContainer) {
    RS_DEBUG->print("RS_FilterDXF::addXline: currentContainer is nullptr");
  }

  const auto entity = new RS_Line{m_currentContainer, {v1, v2}};
  RS_DEBUG->print("RS_FilterDXF::addXline: set attributes");
  setEntityAttributes(entity, &data);

  // F2 sidecar: base point + direction (preserve Z for full fidelity).
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
  appendTypeSidecar(entity, kXlineMarker, std::move(payload));

  RS_DEBUG->print("RS_FilterDXF::addXline: add entity");

  if (m_currentContainer) {
    m_currentContainer->addEntity(entity);
  }

  RS_DEBUG->print("RS_FilterDXF::addXline: OK");
}

/**
 * Implementation of the method which handles circle entities.
 */

void RS_FilterDXFRW::addCircle(const DRW_Circle &data) {
  RS_DEBUG->print("RS_FilterDXF::addCircle");
  if (!hasNormalizedAxialExtrusion(data)) {
    DRW_Coord axisX, axisY;
    if (!ocsBasis(data.extPoint, axisX, axisY) ||
        !std::isfinite(data.radious) || data.radious <= 0.0) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addCircle: invalid non-axial conic");
      return;
    }
    axisX.x *= data.radious; axisX.y *= data.radious; axisX.z *= data.radious;
    axisY.x *= data.radious; axisY.y *= data.radious; axisY.z *= data.radious;
    RS_EllipseData projection;
    if (!projectConicToEllipse(data.basePoint, axisX, axisY, 0.0,
                               2.0 * M_PI, true, false, projection)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addCircle: degenerate XY projection");
      return;
    }
    auto *entity = new RS_Ellipse(m_currentContainer, projection);
    setEntityAttributes(entity, &data);
    appendConicProjectionMarker(entity, 0, data.extPoint, data.basePoint,
                                axisX, axisY, 0.0, 2.0 * M_PI);
    m_currentContainer->addEntity(entity);
    return;
  }

  RS_Vector v{data.basePoint.x, data.basePoint.y};
  const auto entity = new RS_Circle(m_currentContainer, {v, data.radious});
  setEntityAttributes(entity, &data);
  if (needsCircleOcsSidecar(data)) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(
        std::make_shared<DRW_Variant>(1010, sourceAxialOcsCenter(data)));
    payload.push_back(std::make_shared<DRW_Variant>(1011, data.extPoint));
    payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
    appendTypeSidecar(entity, kCircleOcsMarker, std::move(payload));
  }
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles arc entities.
 *
 * @param data
 */
void RS_FilterDXFRW::addArc(const DRW_Arc &data) {
  RS_DEBUG->print("RS_FilterDXF::addArc");
  if (!hasNormalizedAxialExtrusion(data)) {
    DRW_Coord axisX, axisY;
    if (!ocsBasis(data.extPoint, axisX, axisY) ||
        !std::isfinite(data.radious) || data.radious <= 0.0 ||
        !std::isfinite(data.staangle) || !std::isfinite(data.endangle)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addArc: invalid non-axial conic");
      return;
    }
    axisX.x *= data.radious; axisX.y *= data.radious; axisX.z *= data.radious;
    axisY.x *= data.radious; axisY.y *= data.radious; axisY.z *= data.radious;
    RS_EllipseData projection;
    if (!projectConicToEllipse(data.basePoint, axisX, axisY, data.staangle,
                               data.endangle, false, false, projection)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addArc: degenerate XY projection");
      return;
    }
    auto *entity = new RS_Ellipse(m_currentContainer, projection);
    setEntityAttributes(entity, &data);
    appendConicProjectionMarker(entity, 1, data.extPoint, data.basePoint,
                                axisX, axisY, data.staangle, data.endangle);
    m_currentContainer->addEntity(entity);
    return;
  }
  const RS_Vector v(data.basePoint.x, data.basePoint.y);
  const RS_ArcData d(v, data.radious, data.staangle, data.endangle, false);
  const auto entity = new RS_Arc(m_currentContainer, d);
  setEntityAttributes(entity, &data);
  if (needsArcOcsSidecar(data)) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(
        std::make_shared<DRW_Variant>(1010, sourceAxialOcsCenter(data)));
    payload.push_back(std::make_shared<DRW_Variant>(1011, data.extPoint));
    payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
    appendTypeSidecar(entity, kArcOcsMarker, std::move(payload));
  }
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles ellipse entities.
 *
 * @param data
 */
void RS_FilterDXFRW::addEllipse(const DRW_Ellipse &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addEllipse");
  if (!hasNormalizedAxialExtrusion(data)) {
    const double normalLength = std::hypot(data.extPoint.x, data.extPoint.y,
                                           data.extPoint.z);
    if (!std::isfinite(normalLength) || normalLength == 0.0 ||
        !std::isfinite(data.ratio) || data.ratio <= 0.0) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addEllipse: invalid non-axial conic");
      return;
    }
    DRW_Coord normal{data.extPoint.x / normalLength,
                     data.extPoint.y / normalLength,
                     data.extPoint.z / normalLength};
    DRW_Coord axisU = data.secPoint;
    const double minorScale = data.ratio;
    DRW_Coord axisV{(normal.y * axisU.z - normal.z * axisU.y) * minorScale,
                    (normal.z * axisU.x - normal.x * axisU.z) * minorScale,
                    (normal.x * axisU.y - normal.y * axisU.x) * minorScale};
    const bool full = std::abs(data.endparam - data.staparam) >=
                          2.0 * M_PI - 128.0 * std::numeric_limits<double>::epsilon() ||
                      data.endparam == data.staparam;
    RS_EllipseData projection;
    if (!projectConicToEllipse(data.basePoint, axisU, axisV, data.staparam,
                               data.endparam, full, false, projection)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::addEllipse: degenerate XY projection");
      return;
    }
    auto *entity = new RS_Ellipse(m_currentContainer, projection);
    setEntityAttributes(entity, &data);
    appendConicProjectionMarker(entity, 2, data.extPoint, data.basePoint,
                                axisU, axisV, data.staparam, data.endparam);
    m_currentContainer->addEntity(entity);
    return;
  }

  const RS_Vector v1(data.basePoint.x, data.basePoint.y);
  const RS_Vector v2(data.secPoint.x, data.secPoint.y);
  double ang2 = data.endparam;
  if (fabs(ang2 - 2. * M_PI) < RS_TOLERANCE &&
      fabs(data.staparam) < RS_TOLERANCE) {
    ang2 = 0.;
  }
  const auto entity = new RS_Ellipse{
      m_currentContainer, {v1, v2, data.ratio, data.staparam, ang2, false}};
  setEntityAttributes(entity, &data);
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles trace entities.
 */
void RS_FilterDXFRW::addTrace(const DRW_Trace &data) {
  // Pre-R13 (AC1009) typed LINEAR/ALIGNED dimensions rebuild arrows in
  // RS_DimLinear/RS_DimAligned. ENTITIES-section SOLID/TRACE records are
  // duplicate *D-block graphics (ACEB10 and peers); importing them inflates
  // the model-space bbox with misplaced arrow triangles.
  if (m_version == 1009 && m_currentContainer == m_graphic) {
    return;
  }
  if (!hasNormalizedAxialExtrusion(data)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::addTrace: skipped non-axial extrusion");
    return;
  }

  RS_Solid *entity;
  const RS_Vector v1{data.basePoint.x, data.basePoint.y};
  const RS_Vector v2{data.secPoint.x, data.secPoint.y};
  const RS_Vector v3{data.thirdPoint.x, data.thirdPoint.y};
  const RS_Vector v4{data.fourPoint.x, data.fourPoint.y};
  if (v3 == v4) {
    entity = new RS_Solid(m_currentContainer, RS_SolidData(v1, v2, v3));
  } else {
    entity = new RS_Solid(m_currentContainer, RS_SolidData(v1, v2, v3, v4));
  }

  setEntityAttributes(entity, &data);

  // F2 sidecar: preserve the exact native TRACE/SOLID type and all four WCS
  // corners. RS_Solid is 2D-lossy, so the write pre-pass must rebuild the
  // source type with canonicalized axial thickness.
  const char *marker = data.eType == DRW::DXF_TRACE ? kTraceMarker
                       : data.eType == DRW::SOLID   ? kSolidMarker
                                                    : nullptr;
  if (marker != nullptr) {
    const bool reflectedOcs = data.extPoint.z < 0.0;
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1012,
        DRW_Coord(data.thirdPoint.x, data.thirdPoint.y, data.thirdPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1013, DRW_Coord(data.fourPoint.x, data.fourPoint.y, data.fourPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1040, reflectedOcs ? -data.thickness : data.thickness));
    appendTypeSidecar(entity, marker, std::move(payload));
  }

  m_currentContainer->addEntity(entity);
}

void RS_FilterDXFRW::addTolerance(const DRW_Tolerance &data) {
  const RS_Vector insertionPoint{data.insertionPoint.x, data.insertionPoint.y};
  const RS_Vector axisDirectionVector{data.xAxisDirectionVector.x,
                                      data.xAxisDirectionVector.y};

  const QString text = toNativeString(QString::fromUtf8(data.text.c_str()));

  QString sty = QString::fromUtf8(data.dimStyleName.c_str());
  if (sty.isEmpty()) {
    sty = m_dimStyle;
  }

  const auto tolData =
      LC_ToleranceData(insertionPoint, axisDirectionVector, text, sty);

  const auto entity = new LC_Tolerance{m_currentContainer, tolData};
  setEntityAttributes(entity, &data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles solid entities.
 */
void RS_FilterDXFRW::addSolid(const DRW_Solid &data) { addTrace(data); }

// Convert a decoded ACIS wireframe (drw_acis.h) into 2D RS_* entities,
// mirroring addMesh: LibreCAD is 2D, so every point is projected by dropping Z.
// The result is added to `container`; the created entities are returned so a
// caller can apply setEntityAttributes afterwards. Static + free of m_graphic
// so it can be unit-tested directly against a bare RS_EntityContainer.
std::vector<RS_Entity *>
RS_FilterDXFRW::acisWireframeToEntities(const DRW_AcisBrep &brep,
                                        RS_EntityContainer *container) {
  std::vector<RS_Entity *> created;
  if (container == nullptr)
    return created;

  auto xy = [](const DRW_Coord &c) { return RS_Vector(c.x, c.y); };
  auto pushEntity = [&](RS_Entity *e) {
    container->addEntity(e);
    created.push_back(e);
  };
  auto addLineSeg = [&](const DRW_AcisEdge &edge) {
    if (edge.hasStart && edge.hasEnd)
      pushEntity(new RS_Line(container, {xy(edge.start), xy(edge.end)}));
  };

  // Parametric (eccentric) angle of a 2D point on an ellipse defined by its
  // center, major-axis vector and minor/major ratio.
  auto ellipseParam = [](const RS_Vector &center, const RS_Vector &majorP,
                         double ratio, const RS_Vector &p) -> double {
    double majLen = majorP.magnitude();
    if (majLen < RS_TOLERANCE)
      return 0.0;
    RS_Vector d = p - center;
    RS_Vector majHat = majorP / majLen;
    RS_Vector minHat(-majHat.y, majHat.x); // major rotated +90 deg
    double cosT = d.dotP(majHat) / majLen;
    double sinT = d.dotP(minHat);
    if (ratio > RS_TOLERANCE)
      sinT /= (majLen * ratio);
    return RS_Math::correctAngle(std::atan2(sinT, cosT));
  };

  // Track edge endpoints so isolated vertices can be rendered as points.
  std::vector<RS_Vector> endpoints;
  auto noteEndpoints = [&](const DRW_AcisEdge &edge) {
    if (edge.hasStart)
      endpoints.push_back(xy(edge.start));
    if (edge.hasEnd)
      endpoints.push_back(xy(edge.end));
  };

  for (const DRW_AcisEdge &edge : brep.edges) {
    noteEndpoints(edge);
    switch (edge.curveType) {
    case DRW_AcisCurve::Straight:
      addLineSeg(edge);
      break;
    case DRW_AcisCurve::Ellipse: {
      RS_Vector center = xy(edge.p0);
      RS_Vector majorP = xy(edge.p2);
      double ratio = edge.ratio;
      if (majorP.magnitude() < RS_TOLERANCE || ratio <= 0.0) {
        addLineSeg(edge); // insufficient/degenerate ellipse params
        break;
      }
      double a1 = 0.0;
      double a2 = 2.0 * M_PI;
      if (edge.hasStart && edge.hasEnd) {
        a1 = ellipseParam(center, majorP, ratio, xy(edge.start));
        a2 = ellipseParam(center, majorP, ratio, xy(edge.end));
      }
      pushEntity(
          new RS_Ellipse(container, {center, majorP, ratio, a1, a2, false}));
      break;
    }
    case DRW_AcisCurve::Intcurve: {
      if (edge.controlPoints.size() >= 2) {
        size_t n = edge.controlPoints.size();
        int degree = (n >= 4) ? 3 : static_cast<int>(n - 1);
        RS_SplineData d(degree, /*closed=*/false);
        auto *spline = new RS_Spline(container, d);
        for (const DRW_Coord &cp : edge.controlPoints)
          spline->addControlPointRaw(RS_Vector(cp.x, cp.y), 1.0);
        pushEntity(spline);
      } else {
        addLineSeg(edge); // no control polygon -> straight fallback
      }
      break;
    }
    case DRW_AcisCurve::Unknown:
    default:
      addLineSeg(edge);
      break;
    }
  }

  // Isolated vertices (no incident edge endpoint) -> RS_Point.
  for (const DRW_AcisVertex &v : brep.vertices) {
    if (!v.valid)
      continue;
    RS_Vector p = xy(v.point);
    bool incident = false;
    for (const RS_Vector &e : endpoints) {
      if (std::fabs(e.x - p.x) < RS_TOLERANCE &&
          std::fabs(e.y - p.y) < RS_TOLERANCE) {
        incident = true;
        break;
      }
    }
    if (!incident)
      pushEntity(new RS_Point(container, RS_PointData(p)));
  }

  return created;
}

void RS_FilterDXFRW::addModelerGeometry(const DRW_ModelerGeometry &data) {
  // Preserve the raw modeler payload as advanced-metadata sidecar so a native
  // ACIS body is never silently lost on round-trip.
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addModelerGeometry(data);
  }
  // Additionally render the decoded SAB wireframe as 2D geometry (mirrors
  // addMesh). Guard: only touch the container when the decode yields edges, so
  // undecodable bodies keep the previous metadata-only behavior (no
  // regression).
  DRW_ModelerGeometry &mut = const_cast<DRW_ModelerGeometry &>(data);
  if (mut.decodeWireframe() && !mut.m_wireframe.edges.empty()) {
    std::vector<RS_Entity *> ents =
        acisWireframeToEntities(mut.m_wireframe, m_currentContainer);
    for (RS_Entity *e : ents) {
      setEntityAttributes(e, &data);
      // Wireframe entities are derived display geometry, not additional
      // instances of the opaque modeler object.
      e->setSourceHandle(0);
    }
    RS_DEBUG->print(
        "RS_FilterDXFRW::addModelerGeometry: rendered %zu wireframe entities",
        ents.size());
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addModelerGeometry: type %d handle %d history %d",
      static_cast<int>(data.eType), static_cast<int>(data.handle),
      static_cast<int>(data.m_historyHandle));
}

void RS_FilterDXFRW::addSurface(const DRW_Surface *data) {
  if (data == nullptr)
    return;
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSurface(*data);
  }
  // Decode the lazily-cached SAB wireframe (idempotent; never throws), then
  // render its edges as 2D geometry via the shared helper. Guard on edges to
  // avoid emitting anything for bodies we cannot decode (no regression over the
  // base no-op).
  DRW_Surface *surf = const_cast<DRW_Surface *>(data);
  if (surf->decodeWireframe() && !surf->m_wireframe.edges.empty()) {
    std::vector<RS_Entity *> ents =
        acisWireframeToEntities(surf->m_wireframe, m_currentContainer);
    for (RS_Entity *e : ents) {
      setEntityAttributes(e, data);
      // Keep the source handle reserved for the opaque surface body.
      e->setSourceHandle(0);
    }
    RS_DEBUG->print(
        "RS_FilterDXFRW::addSurface: rendered %zu wireframe entities",
        ents.size());
  }
}

void RS_FilterDXFRW::addLight(const DRW_Light &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addLight(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addLight: %s handle %d",
                  data.m_name.empty() ? "(unnamed)" : data.m_name.c_str(),
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addLightList(const DRW_LightList &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addLightList(data);
  RS_DEBUG->print("RS_FilterDXFRW::addLightList: handle %d lights %d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_lights.size()));
}

void RS_FilterDXFRW::addLayerFilter(const DRW_LayerFilter &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addLayerFilter(data);
  RS_DEBUG->print("RS_FilterDXFRW::addLayerFilter: handle %d names %d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_names.size()));
}

void RS_FilterDXFRW::addDataLink(const DRW_DataLink &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addDataLink(data);
  RS_DEBUG->print("RS_FilterDXFRW::addDataLink: handle %d custom data %d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_customData.size()));
}

void RS_FilterDXFRW::addGeoMapImage(const DRW_GeoMapImage &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addGeoMapImage(data);
  RS_DEBUG->print("RS_FilterDXFRW::addGeoMapImage: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addCamera(const DRW_Camera &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addCamera(data);
  RS_DEBUG->print("RS_FilterDXFRW::addCamera: handle %d view %d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_viewHandle));
}

void RS_FilterDXFRW::addGeoPositionMarker(const DRW_GeoPositionMarker &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addGeoPositionMarker(data);
  RS_DEBUG->print("RS_FilterDXFRW::addGeoPositionMarker: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addTvDeviceProperties(const DRW_TvDeviceProperties &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addTvDeviceProperties(data);
  RS_DEBUG->print("RS_FilterDXFRW::addTvDeviceProperties: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addViewportEntityHeader(
    const DRW_ViewportEntityHeader &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addViewportEntityHeader(data);
  RS_DEBUG->print("RS_FilterDXFRW::addViewportEntityHeader: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addVxControl(const DRW_VxControl &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addVxControl(data);
  RS_DEBUG->print("RS_FilterDXFRW::addVxControl: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addVxTableRecord(const DRW_VxTableRecord &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addVxTableRecord(data);
  RS_DEBUG->print("RS_FilterDXFRW::addVxTableRecord: handle %d",
                  static_cast<int>(data.handle));
}
