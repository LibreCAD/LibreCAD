/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export of text, dimensions, leaders, hatches, solids, images and entity attributes.

#include "lc_filterdxfrwdetail.h"
#include "lc_filterdxfrwinsertattribsidecar.h"

using namespace LC_FilterDxfrwDetail;

namespace {

DRW_ImageDef imageDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::ImageDefinitionRecord &record) {
  DRW_ImageDef definition;
  definition.handle = record.handle;
  definition.parentHandle = record.parentHandle;
  definition.appData = record.appData;
  restoreTableEntryExtData(definition, record.extData);
  definition.name = record.path;
  definition.imgVersion = record.classVersion;
  definition.u = record.imageSizeU;
  definition.v = record.imageSizeV;
  definition.up = record.pixelSizeU;
  definition.vp = record.pixelSizeV;
  definition.loaded = record.loaded;
  definition.resolution = record.resolution;
  definition.reactorHandles = record.commonReactorHandles;
  definition.xDictHandle = record.xDictHandle;
  definition.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return definition;
}

DRW_ImageDefinitionReactor imageDefinitionReactorFromMetadata(
    const LC_DwgAdvancedMetadata::ImageDefinitionReactorRecord &record) {
  DRW_ImageDefinitionReactor reactor;
  reactor.handle = record.handle;
  reactor.parentHandle = record.parentHandle;
  reactor.appData = record.appData;
  restoreTableEntryExtData(reactor, record.extData);
  reactor.m_classVersion = record.classVersion;
  reactor.reactorHandles = record.reactorHandles;
  reactor.xDictHandle = record.xDictHandle;
  reactor.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                  record.hasDsData);
  return reactor;
}

struct HatchExtrusionSidecar {
  double elevation = 0.0;
  DRW_Coord extrusion{0.0, 0.0, 1.0};
};

std::optional<HatchExtrusionSidecar>
extractHatchExtrusionSidecar(const RS_Entity *entity) {
  if (!entity || !entity->hasDrwExtData())
    return std::nullopt;

  HatchExtrusionSidecar sidecar;
  bool inGroup = false;
  bool gotElevation = false;
  bool gotExtrusion = false;
  for (const auto &value : entity->getDrwExtData()) {
    if (!value)
      continue;
    if (value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kHatchExtrusionMarker;
      continue;
    }
    if (!inGroup)
      continue;
    if (value->code() == 1010) {
      DRW_Coord point;
      if (readXDataCoord(value.get(), 1010, point) == XDataReadResult::Valid) {
        sidecar.elevation = point.z;
        gotElevation = true;
      }
    } else if (value->code() == 1011) {
      DRW_Coord normal;
      if (readXDataCoord(value.get(), 1011, normal) == XDataReadResult::Valid) {
        sidecar.extrusion = normal;
        gotExtrusion = true;
      }
    }
  }
  if (!gotElevation || !gotExtrusion)
    return std::nullopt;
  return sidecar;
}

void removeHatchExtrusionSidecar(DRW_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> filtered;
  bool inGroup = false;
  for (const auto &value : entity.extData) {
    if (value && value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kHatchExtrusionMarker;
      if (inGroup)
        continue;
    }
    if (!inGroup)
      filtered.push_back(value);
  }
  entity.extData = std::move(filtered);
}

struct ImageFrameSidecar {
  DRW_Coord insertion;
  DRW_Coord uVector;
  DRW_Coord vVector;
};

std::optional<ImageFrameSidecar>
extractImageFrameSidecar(const RS_Entity *entity) {
  if (!entity || !entity->hasDrwExtData())
    return std::nullopt;

  ImageFrameSidecar sidecar;
  bool gotInsertion = false;
  bool gotUVector = false;
  bool gotVVector = false;
  bool inGroup = false;
  for (const auto &value : entity->getDrwExtData()) {
    if (!value)
      continue;
    if (value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kImageFrameMarker;
      continue;
    }
    if (!inGroup || value->code() < 1010 || value->code() > 1012)
      continue;
    DRW_Coord point;
    if (readXDataCoord(value.get(), value->code(), point) !=
        XDataReadResult::Valid)
      continue;
    if (value->code() == 1010) {
      sidecar.insertion = point;
      gotInsertion = true;
    } else if (value->code() == 1011) {
      sidecar.uVector = point;
      gotUVector = true;
    } else {
      sidecar.vVector = point;
      gotVVector = true;
    }
  }
  if (!gotInsertion || !gotUVector || !gotVVector)
    return std::nullopt;
  return sidecar;
}

void removeImageFrameSidecar(DRW_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> filtered;
  bool inGroup = false;
  for (const auto &value : entity.extData) {
    if (value && value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kImageFrameMarker;
      if (inGroup)
        continue;
    }
    if (!inGroup)
      filtered.push_back(value);
  }
  entity.extData = std::move(filtered);
}

struct TextOcsSidecar {
  double baseElevation = 0.0;
  double alignmentElevation = 0.0;
  DRW_Coord extrusion{0.0, 0.0, 1.0};
  double thickness = 0.0;
};

std::optional<TextOcsSidecar> extractTextOcsSidecar(const RS_Entity *entity) {
  if (!entity || !entity->hasDrwExtData())
    return std::nullopt;
  TextOcsSidecar sidecar;
  bool gotBase = false;
  bool gotAlignment = false;
  bool gotExtrusion = false;
  bool gotThickness = false;
  bool inGroup = false;
  for (const auto &value : entity->getDrwExtData()) {
    if (!value)
      continue;
    if (value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kTextOcsMarker;
      continue;
    }
    if (!inGroup)
      continue;
    if (value->code() == 1010) {
      DRW_Coord point;
      if (readXDataCoord(value.get(), 1010, point) == XDataReadResult::Valid) {
        sidecar.baseElevation = point.z;
        gotBase = true;
      }
    } else if (value->code() == 1011) {
      DRW_Coord point;
      if (readXDataCoord(value.get(), 1011, point) == XDataReadResult::Valid) {
        sidecar.alignmentElevation = point.z;
        gotAlignment = true;
      }
    } else if (value->code() == 1012) {
      DRW_Coord normal;
      if (readXDataCoord(value.get(), 1012, normal) == XDataReadResult::Valid) {
        sidecar.extrusion = normal;
        gotExtrusion = true;
      }
    } else if (value->code() == 1040) {
      double thickness = 0.0;
      if (readXDataDouble(value.get(), 1040, thickness) ==
          XDataReadResult::Valid) {
        sidecar.thickness = thickness;
        gotThickness = true;
      }
    }
  }
  if (!gotBase || !gotAlignment || !gotExtrusion || !gotThickness)
    return std::nullopt;
  return sidecar;
}

void removeTextOcsSidecar(DRW_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> filtered;
  bool inGroup = false;
  for (const auto &value : entity.extData) {
    if (value && value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kTextOcsMarker;
      if (inGroup)
        continue;
    }
    if (!inGroup)
      filtered.push_back(value);
  }
  entity.extData = std::move(filtered);
}

struct MTextOcsSidecar {
  double elevation = 0.0;
  DRW_Coord xAxis;
  DRW_Coord extrusion{0.0, 0.0, 1.0};
};

std::optional<MTextOcsSidecar> extractMTextOcsSidecar(const RS_Entity *entity) {
  if (!entity || !entity->hasDrwExtData())
    return std::nullopt;
  MTextOcsSidecar sidecar;
  bool gotElevation = false;
  bool gotXAxis = false;
  bool gotExtrusion = false;
  bool inGroup = false;
  for (const auto &value : entity->getDrwExtData()) {
    if (!value)
      continue;
    if (value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kMTextOcsMarker;
      continue;
    }
    if (!inGroup)
      continue;
    if (value->code() == 1010) {
      DRW_Coord point;
      if (readXDataCoord(value.get(), 1010, point) == XDataReadResult::Valid) {
        sidecar.elevation = point.z;
        gotElevation = true;
      }
    } else if (value->code() == 1011) {
      DRW_Coord axis;
      if (readXDataCoord(value.get(), 1011, axis) == XDataReadResult::Valid) {
        sidecar.xAxis = axis;
        gotXAxis = true;
      }
    } else if (value->code() == 1012) {
      DRW_Coord normal;
      if (readXDataCoord(value.get(), 1012, normal) == XDataReadResult::Valid) {
        sidecar.extrusion = normal;
        gotExtrusion = true;
      }
    }
  }
  if (!gotElevation || !gotXAxis || !gotExtrusion)
    return std::nullopt;
  return sidecar;
}

void removeMTextOcsSidecar(DRW_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> filtered;
  bool inGroup = false;
  for (const auto &value : entity.extData) {
    if (value && value->code() == 1001) {
      std::string marker;
      inGroup = readXDataString(value.get(), 1001, marker) ==
                    XDataReadResult::Valid &&
                marker == kMTextOcsMarker;
      if (inGroup)
        continue;
    }
    if (!inGroup)
      filtered.push_back(value);
  }
  entity.extData = std::move(filtered);
}

// Fill the clamped uniform knot vector a control-point spline must carry.
//
// A DXF SPLINE always stores its knots (group 40), and libdxfrw's payload
// validation requires knots == controls + degree + 1
// (isValidControlSplineLayout in drw_entities.cpp). Emitting none produced a
// boundary edge that dxfRW::validateHatchPayload() rejects, and because a
// rejected entity fails the whole write, a drawing containing a
// spline-bordered hatch could not be exported to DXF at all.
//
// The vector generated here is the one the reader used to re-derive for an
// empty knot list, so consumers see the same curve as before.
void fillClampedUniformKnots(DRW_Spline &drw) {
  const std::int32_t degree = drw.degree;
  const std::int32_t controls = static_cast<std::int32_t>(drw.controllist.size());
  if (degree < 1 || controls < degree + 1)
    return;
  const std::int32_t spans = controls - degree;
  drw.knotslist.clear();
  drw.knotslist.reserve(static_cast<std::size_t>(controls + degree + 1));
  for (std::int32_t i = 0; i <= degree; ++i)
    drw.knotslist.push_back(0.0);
  for (std::int32_t i = 1; i < spans; ++i)
    drw.knotslist.push_back(static_cast<double>(i));
  for (std::int32_t i = 0; i <= degree; ++i)
    drw.knotslist.push_back(static_cast<double>(spans));
  drw.nknots = static_cast<std::int32_t>(drw.knotslist.size());
}

// Emit an LC_SplinePoints boundary edge as a degree-2 DRW_Spline. Either
// the control net or the fit points are populated depending on the
// LC_SplinePointsData mode. See plan §B.1.
std::shared_ptr<DRW_Spline>
makeDrwSplineFromSplinePoints(const LC_SplinePoints *sp) {
  auto drw = std::make_shared<DRW_Spline>();
  drw->degree = 2;
  // Closed boundary edges set BOTH bit 0 (DXF entity-level "closed")
  // AND bit 1 (DWG-boundary / DXF group code 74 "periodic"). The hatch
  // boundary read path accepts either bit; this keeps cross-format
  // round-trip consistent.
  drw->flags = sp->isClosed() ? 0x3 : 0x0;
  const auto &d = sp->getData();
  if (d.useControlPoints && !d.controlPoints.empty()) {
    const bool periodicPlanar = sp->isClosed() && d.controlPoints.size() >= 3 &&
        d.controlPoints.size() <= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max() - 5) &&
        std::all_of(d.controlPoints.begin(), d.controlPoints.end(), [](const RS_Vector& p) {
          return p.valid && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && p.z == 0.;
        });
    if (periodicPlanar) {
      // A closed quadratic spline-points segment starts at the midpoint of
      // the last and first controls. Rotate the cyclic net so a standard
      // uniform quadratic B-spline starts at exactly that same seam.
      const auto n = d.controlPoints.size();
      drw->controllist.reserve(n + 2);
      for (std::size_t i = 0; i < n + 2; ++i) {
        const auto& v = d.controlPoints[(i + n - 1) % n];
        drw->controllist.push_back(std::make_shared<DRW_Coord>(v.x, v.y, 0.0));
      }
      drw->ncontrol = static_cast<std::int32_t>(drw->controllist.size());
      drw->knotslist.reserve(drw->controllist.size() + 3);
      for (std::size_t i = 0; i < drw->controllist.size() + 3; ++i)
        drw->knotslist.push_back(static_cast<double>(i));
      drw->nknots = static_cast<std::int32_t>(drw->knotslist.size());
    } else {
      for (const auto &v : d.controlPoints)
        drw->controllist.push_back(std::make_shared<DRW_Coord>(v.x, v.y, 0.0));
      drw->ncontrol = static_cast<std::int32_t>(d.controlPoints.size());
      fillClampedUniformKnots(*drw);
    }
  } else {
    for (const auto &v : d.splinePoints)
      drw->fitlist.push_back(std::make_shared<DRW_Coord>(v.x, v.y, 0.0));
    drw->nfit = static_cast<std::int32_t>(d.splinePoints.size());
  }
  return drw;
}

// Emit an RS_Spline (general NURBS, degree 1-3, possibly rational) boundary
// edge as a DRW_Spline carrying its full data. Mirrors weight into both
// drw->weightlist[i] AND drw->controllist[i]->z so both DXF and DWG
// consumers can read it correctly.
//
// A closed RS_Spline repeats its first degree control points and weights at
// the end of its data, with a knot vector to match, so that the data draws
// the closed curve over [knots[degree], knots[count]] in any reader. Write it
// as it is: getControlPoints() and getWeights() leave the repeats out, and
// with the whole knot vector they gave an edge with degree knots too many.
std::shared_ptr<DRW_Spline> makeDrwSplineFromRSSpline(const RS_Spline *sp) {
  auto drw = std::make_shared<DRW_Spline>();
  const auto &sd = sp->getData();
  drw->degree = static_cast<std::int32_t>(sd.degree);

  const auto &cps = sd.controlPoints;
  const auto &ws = sd.weights;
  const bool weightsAlign = (ws.size() == cps.size());
  const bool isRational =
      weightsAlign && std::any_of(ws.begin(), ws.end(), [](double w) {
        return w != 1.0;
      });
  // Set both DXF entity-level closed (bit 0) and hatch-boundary
  // periodic (bit 1) for cross-format consistency. See helper above.
  drw->flags = (sp->isClosed() ? 0x3 : 0x0) | (isRational ? 0x4 : 0x0);

  for (size_t i = 0; i < cps.size(); ++i) {
    const double w = (isRational && i < ws.size()) ? ws[i] : 1.0;
    drw->controllist.push_back(
        std::make_shared<DRW_Coord>(cps[i].x, cps[i].y, w));
  }
  drw->ncontrol = static_cast<std::int32_t>(cps.size());
  if (isRational) {
    drw->weightlist = ws;
  }
  drw->knotslist = sd.knotslist;
  drw->nknots = static_cast<std::int32_t>(sd.knotslist.size());
  if (drw->knotslist.empty())
    fillClampedUniformKnots(*drw);
  return drw;
}

// Convert every atomic edge of `source` into a DRW boundary-edge object and
// append it to `loop`. Shared by every path written by the hatch exporter
// so the per-edge layout stays in one place. The container that encloses
// an RS_Spline is handled by caller lookup: it reaches here as the
// (chord-flattened or clone-preserving) container `exportLoops()` built.
void appendHatchLoopEdges(DRW_HatchLoop& loop,
                          const RS_EntityContainer& source) {
  std::vector<const RS_Entity*> edges;
  for (const RS_Entity* ed :
       lc::LC_ContainerTraverser{source, RS2::ResolveNone}.entities()) {
    if (ed == nullptr) continue;
    if (ed->isContainer() && ed->rtti() != RS2::EntitySpline &&
        ed->rtti() != RS2::EntityOffsetCurve) {
      const auto parts = lc::LC_ContainerTraverser{
          *static_cast<const RS_EntityContainer*>(ed),
          RS2::ResolveAll}.entities();
      edges.insert(edges.end(), parts.begin(), parts.end());
    } else {
      edges.push_back(ed);
    }
  }
  for (const RS_Entity* ed : edges) {
    if (ed->rtti() == RS2::EntityLine) {
      const auto* ln = static_cast<const RS_Line*>(ed);
      auto line = std::make_shared<DRW_Line>();
      line->basePoint.x = ln->getStartpoint().x;
      line->basePoint.y = ln->getStartpoint().y;
      line->secPoint.x = ln->getEndpoint().x;
      line->secPoint.y = ln->getEndpoint().y;
      loop.objlist.push_back(line);
    } else if (ed->rtti() == RS2::EntityArc) {
      const auto* ar = static_cast<const RS_Arc*>(ed);
      auto arc = std::make_shared<DRW_Arc>();
      arc->basePoint.x = ar->getCenter().x;
      arc->basePoint.y = ar->getCenter().y;
      arc->radious = ar->getRadius();
      if (!ar->isReversed()) {
        arc->staangle = ar->getAngle1();
        arc->endangle = ar->getAngle2();
        arc->isccw = true;
      } else {
        arc->staangle = 2 * M_PI - ar->getAngle1();
        arc->endangle = 2 * M_PI - ar->getAngle2();
        arc->isccw = false;
      }
      loop.objlist.push_back(arc);
    } else if (ed->rtti() == RS2::EntityCircle) {
      const auto* ci = static_cast<const RS_Circle*>(ed);
      auto arc = std::make_shared<DRW_Arc>();
      arc->basePoint.x = ci->getCenter().x;
      arc->basePoint.y = ci->getCenter().y;
      arc->radious = ci->getRadius();
      arc->staangle = 0.0;
      arc->endangle = 2 * M_PI;
      arc->isccw = true;
      loop.objlist.push_back(arc);
    } else if (ed->rtti() == RS2::EntityEllipse) {
      const auto* el = static_cast<const RS_Ellipse*>(ed);
      auto ell = std::make_shared<DRW_Ellipse>();
      ell->basePoint.x = el->getCenter().x;
      ell->basePoint.y = el->getCenter().y;
      ell->secPoint.x = el->getMajorP().x;
      ell->secPoint.y = el->getMajorP().y;
      ell->ratio = el->getRatio();
      double rot = el->getMajorP().angle();
      double startAng =
          el->getCenter().angleTo(el->getStartpoint()) - rot;
      double endAng = el->getCenter().angleTo(el->getEndpoint()) - rot;
      if (startAng < 0) startAng = M_PI * 2 + startAng;
      if (endAng < 0) endAng = M_PI * 2 + endAng;
      ell->staparam = startAng;
      ell->endparam = endAng;
      ell->isccw = !el->isReversed();
      loop.objlist.push_back(ell);
    } else if (ed->rtti() == RS2::EntitySplinePoints) {
      loop.objlist.push_back(makeDrwSplineFromSplinePoints(
          static_cast<const LC_SplinePoints*>(ed)));
    } else if (ed->rtti() == RS2::EntitySpline ||
               ed->rtti() == RS2::EntityOffsetCurve) {
      loop.objlist.push_back(makeDrwSplineFromRSSpline(
          static_cast<const RS_Spline*>(ed)));
    }
  }
}

} // namespace

/**
 * Writes the given mText entity to the file.
 */
void RS_FilterDXFRW::writeMText(const RS_MText *t) {
  DRW_Text *text;
  DRW_Text txt1;
  DRW_MText txt2;

  if (m_version == 1009) {
    text = &txt1;
  } else {
    text = &txt2;
  }

  getEntityAttributes(text, t);
  if (m_version != 1009) {
    // The x axis the record was read with; zero: it had none.
    DRW_Coord storedXAxis;
    if (const auto ocs = extractMTextOcsSidecar(t)) {
      text->basePoint.z = ocs->elevation;
      text->extPoint = ocs->extrusion;
      storedXAxis = ocs->xAxis;
      removeMTextOcsSidecar(*text);
    } else if (t->ownerLineage() != 0) {
      // A block attribute no INSERT claims is written on its own, in the
      // plane of the MTEXT it was read with.
      if (const auto attribute = extractInsertAttribSidecar(t);
          attribute && attribute->hasMText) {
        text->basePoint.z = attribute->mtext.basePoint.z;
        text->extPoint = attribute->mtext.extPoint;
        storedXAxis = attribute->mtext.secPoint;
      }
    }
    // A text turned in the drawing since no longer has that direction, and
    // a reader takes group 11 for the direction where a record has it.
    txt2.secPoint =
        mtextXAxis(t->getAngle(), storedXAxis, false, m_dwgW != nullptr);
  }
  // The private groups of a block attribute's text never leave the program.
  removeInsertAttribSidecar(*text);
  text->basePoint.x = t->getInsertionPoint().x;
  text->basePoint.y = t->getInsertionPoint().y;
  text->height = t->getHeight();
  text->angle = t->getAngle() * 180 / M_PI;
  text->style = t->getStyle().toStdString();

  if (m_version == 1009) {
    if (t->getHAlign() == RS_MTextData::HALeft) {
      text->alignH = DRW_Text::HLeft;
    } else if (t->getHAlign() == RS_MTextData::HACenter) {
      text->alignH = DRW_Text::HCenter;
    } else if (t->getHAlign() == RS_MTextData::HARight) {
      text->alignH = DRW_Text::HRight;
    }
    if (t->getVAlign() == RS_MTextData::VATop) {
      text->alignV = DRW_Text::VTop;
    } else if (t->getVAlign() == RS_MTextData::VAMiddle) {
      text->alignV = DRW_Text::VMiddle;
    } else if (t->getVAlign() == RS_MTextData::VABottom) {
      text->alignV = DRW_Text::VBaseLine;
    }
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    QStringList txtList = t->getText().split('\n', Qt::KeepEmptyParts);
#else
    QStringList txtList = t->getText().split('\n', QString::KeepEmptyParts);
#endif
    double dist = t->getLineSpacingFactor() * 5 * t->getHeight() / 3;
    bool setSec = false;
    if (text->alignH != DRW_Text::HLeft ||
        text->alignV != DRW_Text::VBaseLine) {
      text->secPoint.x = t->getInsertionPoint().x;
      text->secPoint.y = t->getInsertionPoint().y;
      setSec = true;
    }
    if (text->alignV == DRW_Text::VTop) {
      dist = dist * -1;
    }
    for (int i = 0; i < txtList.size(); ++i) {
      // a TEXT holds no MTEXT codes
      const QString line = RS_MText::toPlainLine(txtList.at(i));
      if (!line.isEmpty()) {
        text->text = toDxfString(line, m_dwgW == nullptr).toUtf8().data();
        RS_Vector inc = RS_Vector::polar(dist * i, t->getAngle() + M_PI_2);
        if (setSec) {
          text->secPoint.x += inc.x;
          text->secPoint.y += inc.y;
        } else {
          text->basePoint.x += inc.x;
          text->basePoint.y += inc.y;
        }
        noteDxfWrite(m_dxfW->writeText(text));
      }
    }
  } else {
    const RS_MTextData data = t->getData();
    setMTextLayout(txt2, data);
    // The RTL preference is round-tripped via XDATA (app id "LibreCad", code
    // 1071); on re-import we restore the flag if the marker is present,
    // otherwise the entity reads as LTR.
    setMTextRtlMarker(*text, rtlLayoutOf(data));

    text->text = toDxfString(t->getText(), m_dwgW == nullptr).toUtf8().data();
    //        text->widthscale =t->getWidth();
    text->widthscale = t->getUsedTextWidth(); // getSize().x;
    if (t->hasParagraphCommands()) {
      // The indentations of a paragraph command are not laid out here, but a
      // program that reads this file needs the room for them. A box of width
      // 0 does not wrap and stays so; any other is not made narrower.
      const double given = t->getWidth();
      if (given == 0.0) {
        text->widthscale = 0.0;
      } else if (std::isfinite(given) && given > text->widthscale) {
        text->widthscale = given;
      }
    }
    if (!std::isfinite(text->widthscale) || text->widthscale < 0.0) {
      m_writeFailed = true;
      LC_ERR << "Cannot export MTEXT with invalid output width";
      return;
    }

    if (m_dwgW) {
      text->styleH.ref = dwgWriteHandleByName(m_dwgWriteTextStyleHandleByName,
                                              text->style);
      if (!m_dwgW->writeMText(static_cast<DRW_MText *>(text)))
        m_writeFailed = true;
      return;
    }
    noteDxfWrite(m_dxfW->writeMText(static_cast<DRW_MText *>(text)));
  }
}

/**
 * Writes the given Text entity to the file.
 */
void RS_FilterDXFRW::writeText(RS_Text *t) {
  DRW_Text text;

  getEntityAttributes(&text, t);
  if (const auto ocs = extractTextOcsSidecar(t)) {
    text.basePoint.z = ocs->baseElevation;
    text.secPoint.z = ocs->alignmentElevation;
    text.extPoint = ocs->extrusion;
    text.thickness = ocs->thickness;
    removeTextOcsSidecar(text);
  }
  if (t->ownerLineage() != 0) {
    // A block attribute no INSERT claims is written on its own, in the plane
    // of the ATTRIB it was read as.
    if (const auto attribute = extractInsertAttribSidecar(t)) {
      text.basePoint.z = attribute->basePoint.z;
      text.secPoint.z = attribute->secPoint.z;
      text.extPoint = attribute->extPoint;
      text.thickness = attribute->thickness;
    }
  }
  // The groups that carried it are private to this program, whatever put them
  // on the text.
  removeInsertAttribSidecar(text);
  text.basePoint.x = t->getInsertionPoint().x;
  text.basePoint.y = t->getInsertionPoint().y;
  text.height = t->getHeight();
  text.angle = t->getAngle() * 180 / M_PI;
  text.style = t->getStyle().toStdString();
  text.alignH = (DRW_Text::HAlign)t->getHAlign();
  text.alignV = (DRW_Text::VAlign)t->getVAlign();
  text.widthscale = t->getWidthRel();

  if (text.alignV != DRW_Text::VBaseLine || text.alignH != DRW_Text::HLeft) {
    //    if (text.alignV != DRW_Text::VBaseLine || text.alignH ==
    //    DRW_Text::HMiddle) {
    //        if (text.alignH != DRW_Text::HLeft) {
    if (text.alignH == DRW_Text::HAligned || text.alignH == DRW_Text::HFit) {
      text.secPoint.x = t->getSecondPoint().x;
      text.secPoint.y = t->getSecondPoint().y;
    } else {
      text.secPoint.x = t->getInsertionPoint().x;
      text.secPoint.y = t->getInsertionPoint().y;
    }
  }

  /*    if (text.alignH == DRW_Text::HAligned || text.alignH == DRW_Text::HFit)
     { text.secPoint.x = t->getSecondPoint().x; text.secPoint.y =
     t->getSecondPoint().y;
      }*/

  if (!t->getText().isEmpty()) {
    text.text =
        toDxfSingleLineString(t->getText(), m_dwgW == nullptr).toUtf8().data();
    if (m_dwgW) {
      text.styleH.ref = dwgWriteHandleByName(m_dwgWriteTextStyleHandleByName,
                                             text.style);
      if (!m_dwgW->writeText(&text))
        m_writeFailed = true;
      return;
    }
    noteDxfWrite(m_dxfW->writeText(&text));
  }
}

/**
 * Writes the given dimension entity to the file.
 */
void RS_FilterDXFRW::writeDimension(RS_Dimension *d) {
  QString blkName;
  if (m_noNameBlock.contains(d)) {
    blkName = m_noNameBlock.take(d);
  }

  // version 12 are inserts of *D blocks
  if (m_version == 1009) {
    if (!blkName.isEmpty()) {
      DRW_Insert in;
      getEntityAttributes(&in, d);
      in.basePoint.x = in.basePoint.y = 0.0;
      in.basePoint.z = 0.0;
      in.name = blkName.toStdString();
      in.xscale = in.yscale = 1.0;
      in.zscale = 1.0;
      in.angle = 0.0;
      in.colcount = in.rowcount = 1;
      in.colspace = in.rowspace = 0.0;
      noteDxfWrite(m_dxfW->writeInsert(&in));
    }
    return;
  }

  DRW_Dimension *dim;
  int attachmentPoint = 1;
  if (d->getHAlign() == RS_MTextData::HALeft) {
    attachmentPoint = 1;
  } else if (d->getHAlign() == RS_MTextData::HACenter) {
    attachmentPoint = 2;
  } else if (d->getHAlign() == RS_MTextData::HARight) {
    attachmentPoint = 3;
  }
  if (d->getVAlign() == RS_MTextData::VATop) {
    attachmentPoint += 0;
  } else if (d->getVAlign() == RS_MTextData::VAMiddle) {
    attachmentPoint += 3;
  } else if (d->getVAlign() == RS_MTextData::VABottom) {
    attachmentPoint += 6;
  }

  switch (d->rtti()) {
  case RS2::EntityDimAligned: {
    auto *da = static_cast<RS_DimAligned *>(d);
    auto dd = new DRW_DimAligned();
    dim = dd;
    dim->type = 1 + 32;
    dd->setDef1Point(
        DRW_Coord(da->getExtensionPoint1().x, da->getExtensionPoint1().y, 0.0));
    dd->setDef2Point(
        DRW_Coord(da->getExtensionPoint2().x, da->getExtensionPoint2().y, 0.0));
    break;
  }
  case RS2::EntityDimDiametric: {
    auto *dr = static_cast<RS_DimDiametric *>(d);
    auto dd = new DRW_DimDiametric();
    dim = dd;
    dim->type = 3 + 32;
    dd->setDiameter1Point(
        DRW_Coord(dr->getDefinitionPoint().x, dr->getDefinitionPoint().y, 0.0));
    dd->setLeaderLength(dr->getLeader());
    break;
  }
  case RS2::EntityDimRadial: {
    auto *dr = static_cast<RS_DimRadial *>(d);
    auto *dd = new DRW_DimRadial();
    dim = dd;
    dim->type = 4 + 32;
    dd->setDiameterPoint(
        DRW_Coord(dr->getDefinitionPoint().x, dr->getDefinitionPoint().y, 0.0));
    dd->setLeaderLength(dr->getLeader());
    break;
  }
  case RS2::EntityDimAngular: {
    auto *da = static_cast<RS_DimAngular *>(d);
    if (da->getDefinitionPoint3() == da->getGenericData().definitionPoint) {
      auto *dd = new DRW_DimAngular3p();
      dim = dd;
      dim->type = 5 + 32;
      dd->setFirstLine(DRW_Coord(da->getDefinitionPoint1().x,
                                 da->getDefinitionPoint1().y, 0.0)); // 13
      dd->setSecondLine(DRW_Coord(da->getDefinitionPoint2().x,
                                  da->getDefinitionPoint2().y, 0.0)); // 14
      dd->SetVertexPoint(DRW_Coord(da->getDefinitionPoint3().x,
                                   da->getDefinitionPoint3().y, 0.0)); // 15
      dd->setDimPoint(DRW_Coord(da->getDefinitionPoint().x,
                                da->getDefinitionPoint().y, 0.0)); // 10
    } else {
      auto *dd = new DRW_DimAngular();
      dim = dd;
      dim->type = 2 + 32;
      dd->setFirstLine1(DRW_Coord(da->getDefinitionPoint1().x,
                                  da->getDefinitionPoint1().y, 0.0)); // 13
      dd->setFirstLine2(DRW_Coord(da->getDefinitionPoint2().x,
                                  da->getDefinitionPoint2().y, 0.0)); // 14
      dd->setSecondLine1(DRW_Coord(da->getDefinitionPoint3().x,
                                   da->getDefinitionPoint3().y, 0.0)); // 15
      dd->setDimPoint(DRW_Coord(da->getDefinitionPoint4().x,
                                da->getDefinitionPoint4().y, 0.0)); // 16
    }
    break;
  }
  case RS2::EntityDimOrdinate: {
    auto *da = static_cast<LC_DimOrdinate *>(d);
    auto *dd = new DRW_DimOrdinate();
    dim = dd;
    dd->type = 6 + 32;
    auto dimOridinateData = da->getEData();
    if (dimOridinateData.ordinateForX) {
      dd->type = 6 + 64;
    }
    dd->setOriginPoint(
        DRW_Coord(da->getDefinitionPoint().x, da->getDefinitionPoint().y, 0.0));
    dd->setSecondLine(
        DRW_Coord(da->getLeaderEndPoint().x, da->getLeaderEndPoint().y, 0.0));
    dd->setFirstLine(
        DRW_Coord(da->getFeaturePoint().x, da->getFeaturePoint().y, 0.0));
    break;
  }
  case RS2::EntityDimArc: {
    auto *da = static_cast<LC_DimArc *>(d);
    auto *dd = new DRW_DimArc();
    dim = dd;
    RS_Vector centre = da->getCenter();
    double r = da->getRadius();
    double a0 = da->getStartAngle();
    double a1 = da->getEndAngle();
    double amid = (a0 + a1) / 2.0;
    dd->setArcCenter(DRW_Coord(centre.x, centre.y, 0.));
    dd->setArcDefPoint(DRW_Coord(centre.x + r * std::cos(amid),
                                 centre.y + r * std::sin(amid), 0.));
    dd->setExtLine1(DRW_Coord(centre.x + r * std::cos(a0),
                              centre.y + r * std::sin(a0), 0.));
    dd->setExtLine2(DRW_Coord(centre.x + r * std::cos(a1),
                              centre.y + r * std::sin(a1), 0.));
    dd->arcStartAngle = a0;
    dd->arcEndAngle = a1;
    dd->arcSymbol = da->getArcSymbol();
    dd->isPartial = da->getIsPartial();
    dd->hasLeader = da->getHasLeader();
    if (da->getLeaderPt1().valid)
      dd->setLeaderPt1(
          DRW_Coord(da->getLeaderPt1().x, da->getLeaderPt1().y, 0.));
    if (da->getLeaderPt2().valid)
      dd->leaderPt2 = DRW_Coord(da->getLeaderPt2().x, da->getLeaderPt2().y, 0.);
    break;
  }
  default: {
    // default to DimLinear
    auto dl = static_cast<RS_DimLinear *>(d);
    auto dd = new DRW_DimLinear();
    dim = dd;
    dim->type = 0 + 32;
    dd->setDef1Point(
        DRW_Coord(dl->getExtensionPoint1().x, dl->getExtensionPoint1().y, 0.0));
    dd->setDef2Point(
        DRW_Coord(dl->getExtensionPoint2().x, dl->getExtensionPoint2().y, 0.0));
    dd->setAngle(RS_Math::rad2deg(dl->getAngle()));
    dd->setOblique(dl->getOblique());
    break;
  }
  }
  getEntityAttributes(dim, d);
  dim->setDefPoint(
      DRW_Coord(d->getDefinitionPoint().x, d->getDefinitionPoint().y, 0));
  dim->setTextPoint(
      DRW_Coord(d->getMiddleOfText().x, d->getMiddleOfText().y, 0));
  dim->setStyle(d->getStyle().toUtf8().data());
  dim->setAlign(attachmentPoint);
  dim->setTextLineStyle(d->getLineSpacingStyle());
  dim->setText(toDxfString(d->getLabel(false), m_dwgW == nullptr).toUtf8().data());
  dim->setTextLineFactor(d->getLineSpacingFactor());
  dim->setHDir(d->getHDir());
  dim->setFlipArrow1(d->isFlipArrow1());
  dim->setFlipArrow2(d->isFlipArrow2());
  if (d->hasUserDefinedTextLocation()) {
    dim->type = dim->type + 128;
  }
  if (!blkName.isEmpty()) {
    dim->setName(blkName.toStdString());
  }
  if (m_dwgW) {
    bool hasPredictedClass = false;
    if (d->rtti() == RS2::EntityDimArc && d->sourceHandle() != 0) {
      const auto entityIt = m_dwgWriteEntityHandleByEntity.find(d);
      std::uint16_t classNumber = 0;
      bool committed = false;
      hasPredictedClass = entityIt != m_dwgWriteEntityHandleByEntity.end() &&
                          findDwgClassFrameAdmission(
                              DwgWriteSourceKind::Entity, d->sourceHandle(),
                              entityIt->second, classNumber, committed) &&
                          !committed;
      if (hasPredictedClass &&
          !m_dwgW->setDwgObjectFrameProvenance(classNumber, 0, 0)) {
        m_writeFailed = true;
        delete dim;
        return;
      }
    }
    if (!m_dwgW->writeDimension(dim)) {
      if (hasPredictedClass)
        m_dwgW->clearDwgObjectFrameProvenance();
      m_writeFailed = true;
    }
    delete dim;
    return;
  }
  LC_DimStyle *override = d->getDimStyleOverride();
  if (override != nullptr) {
    LC_ExtEntityData extEntityData;
    addDimStyleOverrideToExtendedData(&extEntityData, override);
    fillEntityExtData(dim->extData, &extEntityData);
  }
  noteDxfWrite(m_dxfW->writeDimension(dim));
  delete dim;
}

void RS_FilterDXFRW::writeTolerance(LC_Tolerance *t) {
  if (t == nullptr)
    return;

  DRW_Tolerance tol;
  getEntityAttributes(&tol, t);
  const LC_ToleranceData data = t->getData();
  tol.insertionPoint =
      DRW_Coord(data.insertionPoint.x, data.insertionPoint.y, 0.0);
  tol.xAxisDirectionVector =
      DRW_Coord(data.directionVector.x, data.directionVector.y, 0.0);
  tol.extPoint = DRW_Coord(0.0, 0.0, 1.0);
  tol.text = toDxfString(data.textCode, m_dwgW == nullptr).toUtf8().constData();
  const QString style =
      data.dimStyleName.isEmpty() ? m_dimStyle : data.dimStyleName;
  tol.dimStyleName = style.toUtf8().constData();

  if (m_dwgW) {
    if (!m_dwgW->writeTolerance(&tol))
      m_writeFailed = true;
    return;
  }
  if (m_dxfW) {
    noteDxfWrite(m_dxfW->writeTolerance(&tol));
  }
}

/**
 * Writes the given leader entity to the file.
 */
void RS_FilterDXFRW::writeLeader(const RS_Leader *l) {
  if (l->count() <= 0) {
    RS_DEBUG->print(RS_Debug::D_WARNING, "dropping leader with no vertices");
    return;
  }

  DRW_Leader leader;
  getEntityAttributes(&leader, l);
  const QString styleName = l->getData().styleName;
  leader.style =
      (styleName.isEmpty() ? "Standard" : styleName.toUtf8().toStdString());
  leader.arrow = l->hasArrowHead();
  leader.leadertype = 0;
  leader.flag = 3;
  leader.hookline = 0;
  leader.hookflag = 0;
  leader.textheight = 1;
  leader.textwidth = 10;

  RS_Line *li = nullptr;
  for (RS_Entity *v :
       lc::LC_ContainerTraverser{*l, RS2::ResolveNone}.entities()) {
    if (v->rtti() == RS2::EntityLine) {
      li = static_cast<RS_Line *>(v);
      leader.vertexlist.push_back(std::make_shared<DRW_Coord>(
          li->getStartpoint().x, li->getStartpoint().y, 0.0));
    }
  }
  if (li) {
    leader.vertexlist.push_back(std::make_shared<DRW_Coord>(
        li->getEndpoint().x, li->getEndpoint().y, 0.0));
  }

  if (leader.vertexlist.size() < 2) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "dropping leader with fewer than 2 vertices");
    return;
  }
  leader.vertnum = static_cast<int>(leader.vertexlist.size());

  if (m_dwgW) {
    if (!m_dwgW->writeLeader(&leader))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeLeader(&leader));
}

/**
 * Writes the given hatch entity to the file.
 */
void RS_FilterDXFRW::writeHatch(RS_Hatch *h) {
  // version 12 are inserts of *U blocks
  if (m_version == 1009) {
    if (m_noNameBlock.contains(h)) {
      DRW_Insert in;
      getEntityAttributes(&in, h);
      in.basePoint.x = in.basePoint.y = 0.0;
      in.basePoint.z = 0.0;
      in.name = m_noNameBlock.value(h).toUtf8().data();
      in.xscale = in.yscale = 1.0;
      in.zscale = 1.0;
      in.angle = 0.0;
      in.colcount = in.rowcount = 1;
      in.colspace = in.rowspace = 0.0;
      noteDxfWrite(m_dxfW->writeInsert(&in));
    }
    return;
  }

  // Build one boundary path per extracted loop, in WCS, flagged by the
  // loop's depth in the extracted tree. Dropped hatches are those whose
  // validate() never produced an ordered tree; exportLoops() returns
  // empty for them.
  auto loops = h->exportLoops();
  if (loops.empty()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXF::writeHatch: Dropping Hatch");
    return;
  }

  DRW_Hatch ha;
  getEntityAttributes(&ha, h);
  if (const auto ocs = extractHatchExtrusionSidecar(h)) {
    ha.basePoint.z = ocs->elevation;
    ha.extPoint = ocs->extrusion;
    removeHatchExtrusionSidecar(ha);
  }
  ha.solid = h->isSolid();
  ha.scale = h->getScale();
  ha.angle = h->getAngle();
  if (ha.solid) {
    ha.name = "SOLID";
  } else {
    ha.name = h->getPattern().toUtf8().data();
  }

  // Realized definition lines, pattern type 2, and the approximate XDATA tag.
  // ODA File Converter 27.1 deletes every non-solid HATCH written with 78 = 0
  // (LibreCAD before this change), so a pattern hatch always carries at least
  // one line; a solid hatch keeps 78 = 0 and the stale tag is dropped. The
  // 1001 kApplication group under which the tag lives is already registered
  // by writeAppId (emitRequired("LibreCad")).
  if (ha.solid) {
    LC_HatchDefinitionLines::setApproximateTag(ha.extData, false);
    ha.hpattern = 1;
    ha.hstyle = 0;
    ha.doubleflag = 0;
  } else {
    const LC_HatchDefinitionLines::ExportLines definition =
        LC_HatchDefinitionLines::forExport(*h);
    ha.patternLines.clear();
    ha.patternLines.reserve(definition.lines.size());
    for (const auto& line : definition.lines)
      ha.patternLines.push_back(line);
    ha.deflines = static_cast<int>(ha.patternLines.size());
    ha.hpattern = 2;
    ha.hstyle = 0;
    ha.doubleflag = 0;
    LC_HatchDefinitionLines::setApproximateTag(ha.extData,
                                               definition.approximate);
  }

  for (const auto& loop : loops) {
    if (!loop.edges) continue;
    auto lData = std::make_shared<DRW_HatchLoop>(
        LC_HatchDefinitionLines::boundaryPathFlags(loop.depth));
    appendHatchLoopEdges(*lData, *loop.edges);
    lData->update();
    ha.appendLoop(lData);
  }
  ha.loopsnum = static_cast<int>(ha.looplist.size());
  if (m_dwgW) {
    if (!m_dwgW->writeHatch(&ha))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeHatch(&ha));
}

/**
 * Writes the given Solid entity to the file.
 */
void RS_FilterDXFRW::writeSolid(RS_Solid *s) {
  RS_SolidData data;
  DRW_Solid solid;
  RS_Vector corner;
  getEntityAttributes(&solid, s);
  corner = s->getCorner(0);
  solid.basePoint.x = corner.x;
  solid.basePoint.y = corner.y;
  corner = s->getCorner(1);
  solid.secPoint.x = corner.x;
  solid.secPoint.y = corner.y;
  corner = s->getCorner(2);
  solid.thirdPoint.x = corner.x;
  solid.thirdPoint.y = corner.y;
  if (s->isTriangle()) {
    solid.fourPoint.x = solid.thirdPoint.x;
    solid.fourPoint.y = solid.thirdPoint.y;
  } else {
    corner = s->getCorner(3);
    solid.fourPoint.x = corner.x;
    solid.fourPoint.y = corner.y;
  }
  if (m_dwgW) {
    if (!m_dwgW->writeSolid(&solid))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeSolid(&solid));
}

void RS_FilterDXFRW::writeImage(const RS_Image *i) {
  if (i == nullptr)
    return;

  DRW_Image image;
  getEntityAttributes(&image, i);

  if (const auto frame = extractImageFrameSidecar(i)) {
    image.basePoint.z = frame->insertion.z;
    image.secPoint.z = frame->uVector.z;
    image.vVector.z = frame->vVector.z;
    removeImageFrameSidecar(image);
  }

  image.basePoint.x = i->getInsertionPoint().x;
  image.basePoint.y = i->getInsertionPoint().y;
  image.secPoint.x = i->getUVector().x;
  image.secPoint.y = i->getUVector().y;
  image.vVector.x = i->getVVector().x;
  image.vVector.y = i->getVVector().y;
  image.sizeu = i->getWidth();
  image.sizev = i->getHeight();
  image.brightness = i->getBrightness();
  image.contrast = i->getContrast();
  image.fade = i->getFade();

  const LC_DwgAdvancedMetadata::RasterImageRecord *rasterRecord = nullptr;
  const LC_DwgAdvancedMetadata::ImageDefinitionRecord *definitionRecord =
      nullptr;
  const LC_DwgAdvancedMetadata::ImageDefinitionReactorRecord *reactorRecord =
      nullptr;
  DRW_ImageDef definitionTemplate;
  DRW_ImageDefinitionReactor reactorTemplate;
  if (m_graphic != nullptr) {
    const auto &metadata = m_graphic->dwgAdvancedMetadata();
    rasterRecord = metadata.findRasterImageByHandle(
        static_cast<std::uint32_t>(i->sourceHandle()));
    if (rasterRecord == nullptr) {
      const std::uint32_t definitionHandle =
          static_cast<std::uint32_t>(i->getHandle());
      for (const auto &record : metadata.rasterImages()) {
        if (record.definitionHandle == definitionHandle) {
          rasterRecord = &record;
          break;
        }
      }
    }
    if (rasterRecord != nullptr) {
      image.m_classVersion = rasterRecord->classVersion;
      image.m_displayProps = rasterRecord->displayProps;
      image.clip = rasterRecord->clip;
      image.clipMode = rasterRecord->clipMode;
      image.m_clipBoundaryType = rasterRecord->clipBoundaryType;
      image.clipPath = rasterRecord->clipPath;
      definitionRecord =
          metadata.findImageDefinitionByHandle(rasterRecord->definitionHandle);
      if (definitionRecord != nullptr)
        definitionTemplate = imageDefinitionFromMetadata(*definitionRecord);
      reactorRecord = metadata.findImageDefinitionReactorByHandle(
          rasterRecord->reactorHandle);
      if (reactorRecord != nullptr)
        reactorTemplate = imageDefinitionReactorFromMetadata(*reactorRecord);
    }
  }

  std::string fileName = i->getFile().toUtf8().constData();
  if (fileName.empty()) {
    // IMAGE requires a reachable IMAGEDEF.  A valid fallback name also keeps
    // multiple unnamed images distinct in the image dictionary.
    fileName = "librecad_image_" + std::to_string(i->getId());
  }

#ifdef DWGSUPPORT
  if (m_dwgW != nullptr) {
    if ((definitionRecord != nullptr &&
         hasDxfTableAppDataUnsupportedByDwg(definitionTemplate)) ||
        (reactorRecord != nullptr &&
         hasDxfTableAppDataUnsupportedByDwg(reactorTemplate))) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_ERROR,
                      "RS_FilterDXFRW::writeImage: DWG cannot preserve IMAGE "
                      "custom application groups");
      return;
    }
    if (!m_dwgW->writeImage(
            &image, &fileName,
            definitionRecord != nullptr ? &definitionTemplate : nullptr,
            reactorRecord != nullptr ? &reactorTemplate : nullptr)) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_ERROR,
                      "RS_FilterDXFRW::writeImage: DWG writer rejected IMAGE");
    }
    return;
  }
#endif
  if (m_dxfW == nullptr)
    return;

  DRW_ImageDef *imgDef =
      m_dxfW->writeImage(&image, fileName);
  if (imgDef == nullptr) {
    // dxfRW::writeImage() also returns nullptr, with no error, to leave
    // IMAGE out at R12 and older (counted in leftOut()); only any other
    // nullptr is an actual write failure.
    if (m_dxfW->getVersion() > DRW::AC1009)
      m_writeFailed = true;
  }
  if (imgDef) {
    if (definitionRecord != nullptr) {
      imgDef->imgVersion = definitionRecord->classVersion;
      imgDef->loaded = definitionRecord->loaded;
      imgDef->u = definitionRecord->imageSizeU;
      imgDef->v = definitionRecord->imageSizeV;
      imgDef->up = definitionRecord->pixelSizeU;
      imgDef->vp = definitionRecord->pixelSizeV;
      imgDef->resolution = definitionRecord->resolution;
    } else {
      imgDef->loaded = 1;
      imgDef->u = i->getData().size.x;
      imgDef->v = i->getData().size.y;
      imgDef->up = 1;
      imgDef->vp = 1;
      imgDef->resolution = 0;
    }
  }
}

void RS_FilterDXFRW::writeWipeout(LC_Wipeout *w) {
  if (w == nullptr) {
    return;
  }
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr && !isDwgWipeoutAdmitted(w)) {
    m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_ERROR, "RS_FilterDXFRW::writeWipeout: DWG "
                                       "cannot preserve external references");
    return;
  }
#endif
  DRW_Wipeout img;
  getEntityAttributes(&img, w);
  const LC_WipeoutData &data = w->getData();
  if (data.hasNativeFrame) {
    img.basePoint = DRW_Coord(data.insertionPoint.x, data.insertionPoint.y,
                              data.insertionPoint.z);
    img.secPoint = DRW_Coord(data.uPixel.x, data.uPixel.y, data.uPixel.z);
    img.vVector = DRW_Coord(data.vPixel.x, data.vPixel.y, data.vPixel.z);
    img.sizeu = data.sizeU;
    img.sizev = data.sizeV;
    img.m_displayProps = data.displayProps;
    img.ref = data.imageDefHandle;
    img.m_imageDefReactorHandle = data.imageDefReactorHandle;
    img.clip = data.clip;
    img.brightness = data.brightness;
    img.contrast = data.contrast;
    img.fade = data.fade;
    img.m_clipBoundaryType = data.clipBoundaryType;
    img.clipMode = data.clipMode;
    img.clipPath.reserve(data.clipPath.size());
    for (const RS_Vector &clipPoint : data.clipPath)
      img.clipPath.emplace_back(clipPoint.x, clipPoint.y, clipPoint.z);
  } else {
    // User-created WIPEOUTs have no source frame.  Emit a documented canonical
    // pixel basis whose inverse maps the world polygon without approximation.
    img.basePoint = DRW_Coord(0.0, 0.0, 0.0);
    img.secPoint = DRW_Coord(1.0, 0.0, 0.0);
    img.vVector = DRW_Coord(0.0, 1.0, 0.0);
    img.sizeu = 1.0;
    img.sizev = 1.0;
    img.clip = 1;
    img.brightness = 50;
    img.contrast = 50;
    img.fade = 0;
    img.m_clipBoundaryType = 2;
    img.clipMode = false;
    img.clipPath.reserve(w->getVertices().size());
    for (const RS_Vector &vertex : w->getVertices())
      img.clipPath.emplace_back(vertex.x - 0.5, vertex.y - 0.5, vertex.z);
  }

  constexpr std::size_t kMaxDwgWipeoutClipVertices = 100000u;
  if (img.clipPath.size() > kMaxDwgWipeoutClipVertices) {
    m_writeFailed = true;
    RS_DEBUG->print(
        RS_Debug::D_ERROR,
        "RS_FilterDXFRW::writeWipeout: clip path exceeds DWG limit");
    return;
  }
  bool written = false;
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr)
    written = m_dwgW->writeWipeout(&img);
  else
#endif
      if (m_dxfW != nullptr)
    written = m_dxfW->writeWipeout(&img);
  if (!written) {
    m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_ERROR,
                    "RS_FilterDXFRW::writeWipeout: writer rejected entity");
  }
}

/**
 * Serialize an LC_MLeader. DWG AC1024+ writes a native text-content
 * MULTILEADER subset with context roots, leader lines, and text content.
 * DXF keeps the older scalar/context writer. Unsupported complex content
 * still falls back to visible LEADER/MTEXT geometry on DWG export.
 */
RS_FilterDXFRW::DwgEntityProductionResult
RS_FilterDXFRW::writeMLeader(LC_MLeader *m) {
  if (m == nullptr)
    return DwgEntityProductionResult::Failed;
  DRW_MLeader e;
  getEntityAttributes(&e, m);
  const auto &d = m->getData();
  e.overrideFlags = 0; // Phase 9 doesn't track override bits;
                       // emit defaults so a re-read picks the
                       // entity-level values as authoritative.
  e.leaderType = d.leaderType;
  e.leaderColor = d.leaderColor;
  e.landingDistance = d.landingDistance;
  e.defaultArrowHeadSize = d.arrowSize;
  e.landingEnabled = d.landingEnabled;
  e.doglegEnabled = d.doglegEnabled;
  e.styleContentType = d.contentType;
  e.scaleFactor = d.scaleFactor;
  e.classVersion = 2;
  e.context.roots.reserve(d.roots.size());
  for (const auto &sourceRoot : d.roots) {
    DRW_MLeaderRoot root;
    root.isContentValid = sourceRoot.connectionPoint.valid;
    root.unknown291 = sourceRoot.direction.valid;
    root.connectionPoint =
        DRW_Coord(sourceRoot.connectionPoint.x, sourceRoot.connectionPoint.y,
                  sourceRoot.connectionPoint.z);
    root.direction = DRW_Coord(sourceRoot.direction.x, sourceRoot.direction.y,
                               sourceRoot.direction.z);
    root.leaderIndex = static_cast<std::int32_t>(e.context.roots.size());
    root.landingDistance = sourceRoot.landingDistance;
    root.attachmentDirection =
        static_cast<std::uint16_t>(sourceRoot.attachmentDirection);
    root.leaderLines.reserve(sourceRoot.leaderLines.size());
    for (const auto &sourceLine : sourceRoot.leaderLines) {
      DRW_MLeaderLeaderLine line;
      line.leaderLineIndex = sourceLine.leaderLineIndex;
      line.leaderType = static_cast<std::uint16_t>(d.leaderType);
      line.color = d.leaderColor;
      line.lineWeight = e.lWeight;
      line.arrowSize = d.arrowSize;
      line.overrideFlags = 0;
      line.points.reserve(sourceLine.points.size());
      for (const RS_Vector &point : sourceLine.points)
        line.points.emplace_back(point.x, point.y, point.z);
      root.leaderLines.push_back(std::move(line));
    }
    e.context.roots.push_back(std::move(root));
  }
  e.context.overallScale = d.scaleFactor;
  e.context.contentBasePoint = DRW_Coord(
      d.contentBasePoint.x, d.contentBasePoint.y, d.contentBasePoint.z);
  e.context.textHeight = d.textHeight > 0.0 ? d.textHeight : 1.0;
  e.context.arrowHeadSize = d.arrowSize;
  e.context.landingGap = d.landingDistance;
  e.context.hasTextContents = d.hasTextContents;
  e.context.hasContentsBlock = d.hasBlockContents;
  e.context.textLabel = toDxfString(d.textLabel, m_dwgW == nullptr).toUtf8().data();
  e.context.textNormal = DRW_Coord(0.0, 0.0, 1.0);
  const RS_Vector textLocation =
      d.textLocation.valid ? d.textLocation : d.contentBasePoint;
  e.context.textLocation =
      DRW_Coord(textLocation.x, textLocation.y, textLocation.z);
  e.context.textDirection =
      DRW_Coord(std::cos(d.textRotation), std::sin(d.textRotation), 0.0);
  e.context.textRotation = d.textRotation;
  e.context.boundaryWidth = d.boundaryWidth;
  e.context.boundaryHeight = d.boundaryHeight;
  e.context.lineSpacingFactor = 1.0;
  e.context.lineSpacingStyle = 1;
  e.context.textColor = d.textColor;
  e.context.alignment = 1;
  e.context.flowDirection = 1;
  e.context.bgScaleFactor = 1.5;
  e.context.basePoint = DRW_Coord(d.basePoint.x, d.basePoint.y, d.basePoint.z);
  e.context.baseDirection = DRW_Coord(1.0, 0.0, 0.0);
  e.context.baseVertical = DRW_Coord(0.0, 1.0, 0.0);
  e.styleHandle.ref = d.dwgStyleHandle;
  e.leaderLineTypeHandle.ref = d.dwgLeaderLineTypeHandle;
  e.arrowHeadHandle.ref = d.dwgArrowHeadHandle;
  e.styleTextStyleHandle.ref = d.dwgTextStyleHandle;
  e.styleBlockHandle.ref = d.dwgBlockHandle;
  e.context.textStyleHandle.ref = d.dwgTextStyleHandle;
  e.context.blockTableRecordHandle.ref = d.dwgBlockHandle;
  for (DRW_MLeaderRoot &root : e.context.roots) {
    for (DRW_MLeaderLeaderLine &line : root.leaderLines) {
      line.lineTypeHandle.ref = d.dwgLeaderLineTypeHandle;
      line.arrowHandle.ref = d.dwgArrowHeadHandle;
    }
  }
  if (m_dwgW) {
    const DwgMLeaderWriteRoute route =
        selectDwgMLeaderWriteRoute(d, m_dwgW->getVersion());
    if (route == DwgMLeaderWriteRoute::Invalid) {
      m_writeFailed = true;
      return DwgEntityProductionResult::Failed;
    }
    // Generated entities do not yet have a pre-seal class-instance ordinal;
    // keep them on the visible fallback route until that descriptor family is
    // migrated. Source-backed native output is admitted in writeDwgClasses().
    const bool useNative =
        route == DwgMLeaderWriteRoute::Native && m->sourceHandle() != 0;
    if (useNative) {
      struct NativeMLeaderReference {
        const char *name = nullptr;
        std::uint32_t ordinal = 0;
        DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
        std::uint32_t targetSourceHandle = 0;
        std::uint32_t targetOutputHandle = 0;
      };
      std::vector<NativeMLeaderReference> references;
      const auto isLiveReference = [](DwgWriteReferenceStatus status) {
        return status == DwgWriteReferenceStatus::Resolved ||
               status == DwgWriteReferenceStatus::LegacySpaceAlias ||
               status == DwgWriteReferenceStatus::Reserved ||
               status == DwgWriteReferenceStatus::Selected ||
               status == DwgWriteReferenceStatus::Committed;
      };
      const auto addReference =
          [&references](const char *name, std::uint32_t ordinal,
                        DwgWriteSourceKind targetKind,
                        std::uint32_t targetSourceHandle,
                        std::uint32_t targetOutputHandle) {
            if (name == nullptr || targetOutputHandle == 0)
              return false;
            references.push_back({name, ordinal, targetKind, targetSourceHandle,
                                  targetOutputHandle});
            return true;
          };
      const auto resolveObjectReference =
          [this, &addReference, &isLiveReference](
              std::uint32_t sourceHandle, const char *name,
              std::uint32_t ordinal, std::uint32_t &outputHandle) {
            outputHandle = 0;
            if (sourceHandle == DRW::NoHandle)
              return true;
            const DwgWriteReferenceStatus status =
                resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
            return isLiveReference(status) && outputHandle != 0 &&
                   addReference(name, ordinal, DwgWriteSourceKind::Object,
                                sourceHandle, outputHandle);
          };
      const auto resolveTableReference =
          [this, &addReference](
              std::uint32_t sourceHandle, const std::string &sourceName,
              const std::map<std::string, std::uint32_t> &outputHandles,
              const char *name, std::uint32_t ordinal,
              std::uint32_t &outputHandle) {
            outputHandle = 0;
            if (sourceHandle == DRW::NoHandle)
              return true;
            if (sourceName.empty())
              return false;
            const auto outputIt =
                outputHandles.find(normalizeDwgTableName(sourceName));
            if (outputIt == outputHandles.end())
              return false;

            std::uint32_t plannedHandle = 0;
            const DwgWriteIdentityLookup state = lookupDwgWriteIdentity(
                DwgWriteSourceKind::TableRecord, sourceHandle, &plannedHandle);
            if (state != DwgWriteIdentityLookup::Reserved &&
                state != DwgWriteIdentityLookup::Selected &&
                state != DwgWriteIdentityLookup::Committed) {
              return false;
            }
            if (plannedHandle == 0 || plannedHandle != outputIt->second)
              return false;

            outputHandle = plannedHandle;
            return addReference(name, ordinal, DwgWriteSourceKind::TableRecord,
                                sourceHandle, outputHandle);
          };
      const auto resolveBlockReference =
          [this, &addReference, &isLiveReference](
              std::uint32_t sourceHandle, const char *name,
              std::uint32_t ordinal, std::uint32_t &outputHandle) {
            outputHandle = 0;
            if (sourceHandle == DRW::NoHandle)
              return true;
            const DwgWriteReferenceStatus status =
                resolveDwgWriteBlockOwner(sourceHandle, &outputHandle);
            if (!isLiveReference(status) || outputHandle == 0)
              return false;
            const bool fixed =
                status == DwgWriteReferenceStatus::LegacySpaceAlias;
            return addReference(name, ordinal,
                                fixed ? DwgWriteSourceKind::FixedStructural
                                      : DwgWriteSourceKind::Block,
                                fixed ? 0 : sourceHandle, outputHandle);
          };

      const auto &metadata = m_graphic->dwgAdvancedMetadata();
      if (!resolveObjectReference(d.dwgStyleHandle, "MLEADER.STYLE", 0,
                                  e.styleHandle.ref) ||
          !resolveTableReference(
              d.dwgLeaderLineTypeHandle,
              metadata.lineTypeNameForHandle(d.dwgLeaderLineTypeHandle),
              m_dwgWriteLTypeHandleByName, "MLEADER.LTYPE", 0,
              e.leaderLineTypeHandle.ref) ||
          !resolveBlockReference(d.dwgArrowHeadHandle, "MLEADER.ARROW", 0,
                                 e.arrowHeadHandle.ref) ||
          !resolveTableReference(
              d.dwgTextStyleHandle,
              metadata.textStyleNameForHandle(d.dwgTextStyleHandle),
              m_dwgWriteTextStyleHandleByName, "MLEADER.TEXT_STYLE", 0,
              e.styleTextStyleHandle.ref) ||
          !resolveBlockReference(d.dwgBlockHandle, "MLEADER.BLOCK", 0,
                                 e.styleBlockHandle.ref)) {
        m_writeFailed = true;
        return DwgEntityProductionResult::Failed;
      }
      if (e.context.hasTextContents) {
        if (!resolveTableReference(
                d.dwgTextStyleHandle,
                metadata.textStyleNameForHandle(d.dwgTextStyleHandle),
                m_dwgWriteTextStyleHandleByName, "MLEADER.CONTEXT.TEXT_STYLE",
                0, e.context.textStyleHandle.ref)) {
          m_writeFailed = true;
          return DwgEntityProductionResult::Failed;
        }
      } else if (e.context.hasContentsBlock) {
        if (!resolveBlockReference(d.dwgBlockHandle, "MLEADER.CONTEXT.BLOCK", 0,
                                   e.context.blockTableRecordHandle.ref)) {
          m_writeFailed = true;
          return DwgEntityProductionResult::Failed;
        }
      }

      std::uint32_t lineOrdinal = 0;
      for (DRW_MLeaderRoot &root : e.context.roots) {
        for (DRW_MLeaderLeaderLine &line : root.leaderLines) {
          if (!resolveTableReference(
                  d.dwgLeaderLineTypeHandle,
                  metadata.lineTypeNameForHandle(d.dwgLeaderLineTypeHandle),
                  m_dwgWriteLTypeHandleByName, "MLEADER.LINE.LTYPE",
                  lineOrdinal, line.lineTypeHandle.ref) ||
              !resolveBlockReference(d.dwgArrowHeadHandle, "MLEADER.LINE.ARROW",
                                     lineOrdinal, line.arrowHandle.ref)) {
            m_writeFailed = true;
            return DwgEntityProductionResult::Failed;
          }
          ++lineOrdinal;
        }
      }

      const auto identityCheckpoint = checkpointDwgWriteIdentity();
      const std::uint64_t nativeTransaction =
          m_dwgW->beginDwgWriteTransaction(true, false, false);
      const auto rollback = [&]() {
        if (nativeTransaction != 0)
          (void)m_dwgW->rollbackDwgWriteTransaction(nativeTransaction);
        restoreDwgWriteIdentity(identityCheckpoint);
        m_writeFailed = true;
      };
      if (nativeTransaction == 0 || !m_dwgW->writeMLeader(&e)) {
        rollback();
        return DwgEntityProductionResult::Failed;
      }
      const std::uint32_t outputHandle =
          m_dwgW->getLastSuccessfulEntityHandle();
      if (outputHandle == 0 || outputHandle != e.handle) {
        rollback();
        return DwgEntityProductionResult::Failed;
      }
      for (const NativeMLeaderReference &reference : references) {
        const DwgWriteReferenceReceipt receipt{DwgWriteSourceKind::Entity,
                                               m->sourceHandle(),
                                               outputHandle,
                                               reference.name,
                                               reference.ordinal,
                                               reference.targetKind,
                                               reference.targetSourceHandle,
                                               reference.targetOutputHandle,
                                               true,
                                               DRW::DwgHardPointer};
        if (!recordDwgWriteReferenceReceipt(receipt)) {
          rollback();
          return DwgEntityProductionResult::Failed;
        }
      }
      if (!m_dwgW->commitDwgWriteTransaction(nativeTransaction)) {
        rollback();
        return DwgEntityProductionResult::Failed;
      }
      return DwgEntityProductionResult::SingleFrame;
    }

    const auto identityCheckpoint = checkpointDwgWriteIdentity();
    const std::uint64_t transaction =
        m_dwgW->beginDwgWriteTransaction(false, false, false);
    if (transaction == 0) {
      m_writeFailed = true;
      return DwgEntityProductionResult::Failed;
    }
    const auto rollback = [&]() {
      (void)m_dwgW->rollbackDwgWriteTransaction(transaction);
      restoreDwgWriteIdentity(identityCheckpoint);
      m_writeFailed = true;
    };

    bool wroteGeometry = false;
    const auto emitFallbackChild = [&](const auto &write) {
      if (!write())
        return false;
      const std::uint32_t outputHandle =
          m_dwgW->getLastSuccessfulEntityHandle();
      if (outputHandle == 0 || !recordDwgEntityFrame(outputHandle))
        return false;

      if (!wroteGeometry) {
        if (m->sourceHandle() != 0) {
          const auto entityIt = m_dwgWriteEntityHandleByEntity.find(m);
          if (entityIt == m_dwgWriteEntityHandleByEntity.end() ||
              entityIt->second != outputHandle || !commitDwgEntityWrite(m))
            return false;
        } else if (!commitDwgGeneratedEntityWrite(outputHandle)) {
          return false;
        }
      } else if (!commitDwgGeneratedEntityWrite(outputHandle)) {
        return false;
      }
      wroteGeometry = true;
      return true;
    };

    for (const auto &root : d.roots) {
      for (const auto &line : root.leaderLines) {
        if (line.points.size() < 2)
          continue;
        DRW_Leader leader;
        getEntityAttributes(&leader, m);
        leader.style =
            d.styleName.isEmpty() ? "Standard" : d.styleName.toStdString();
        leader.arrow = true;
        leader.leadertype = d.leaderType == 2 ? 1 : 0;
        leader.flag = 3;
        leader.hookline = 0;
        leader.hookflag = 0;
        leader.textheight = d.textHeight > 0.0 ? d.textHeight : 1.0;
        leader.textwidth = d.boundaryWidth > 0.0 ? d.boundaryWidth : 10.0;
        leader.vertnum = static_cast<int>(line.points.size());
        leader.vertexlist.reserve(line.points.size());
        for (const RS_Vector &point : line.points) {
          leader.vertexlist.push_back(
              std::make_shared<DRW_Coord>(point.x, point.y, point.z));
        }
        if (wroteGeometry)
          leader.handle = 0;
        if (!emitFallbackChild(
                [&leader, this] { return m_dwgW->writeLeader(&leader); })) {
          rollback();
          return DwgEntityProductionResult::Failed;
        }
      }
    }
    if (d.hasBlockContents) {
      DRW_Insert insert;
      getEntityAttributes(&insert, m);
      insert.basePoint =
          DRW_Coord(d.blockLocation.x, d.blockLocation.y, d.blockLocation.z);
      insert.name = d.blockName.toStdString();
      insert.xscale = d.blockScale.x;
      insert.yscale = d.blockScale.y;
      insert.zscale = d.blockScale.z;
      insert.angle = d.blockRotation;
      insert.colcount = 1;
      insert.rowcount = 1;
      insert.colspace = 0.0;
      insert.rowspace = 0.0;
      insert.extPoint = DRW_Coord(0.0, 0.0, 1.0);
      if (wroteGeometry)
        insert.handle = 0;
      if (!emitFallbackChild(
              [&insert, this] { return m_dwgW->writeInsert(&insert); })) {
        rollback();
        return DwgEntityProductionResult::Failed;
      }
    }
    if (d.hasTextContents && !d.textLabel.isEmpty()) {
      DRW_MText text;
      getEntityAttributes(&text, m);
      const RS_Vector insertion =
          d.textLocation.valid ? d.textLocation : d.contentBasePoint;
      text.basePoint.x = insertion.x;
      text.basePoint.y = insertion.y;
      text.basePoint.z = insertion.z;
      text.height = d.textHeight > 0.0 ? d.textHeight : 1.0;
      text.angle = d.textRotation * 180.0 / M_PI;
      text.style = d.textStyleName.isEmpty() ? "Standard"
                                             : d.textStyleName.toStdString();
      text.text = toDxfString(d.textLabel, m_dwgW == nullptr).toUtf8().data();
      text.widthscale = d.boundaryWidth;
      text.interlin = 1.0;
      if (wroteGeometry)
        text.handle = 0;
      if (!emitFallbackChild(
              [&text, this] { return m_dwgW->writeMText(&text); })) {
        rollback();
        return DwgEntityProductionResult::Failed;
      }
    }
    if (!wroteGeometry) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "dropping MLEADER with no writable leader/text geometry");
      rollback();
      return DwgEntityProductionResult::Failed;
    }

    if (!m_dwgW->commitDwgWriteTransaction(transaction)) {
      rollback();
      return DwgEntityProductionResult::Failed;
    }
    return DwgEntityProductionResult::SelfCommittedCompound;
  }
  noteDxfWrite(m_dxfW->writeMultiLeader(&e));
  return DwgEntityProductionResult::SingleFrame;
}

/*void RS_FilterDXFRW::writeEntityContainer(DL_WriterA& dw, RS_EntityContainer*
con, const DRW_Entity& attrib) { QString blkName; blkName = "__CE";

    // Creating an unique ID from the element ID
    int tmp, c=1; // tmp = temporary var c = counter var
    tmp = con->getId();

    while (true) {
        tmp = tmp/c;
        blkName.append((char) tmp %10 + 48);
        c *= 10;
        if (tmp < 10) {
            break;
        }
    }

    //Block definition
    dw.sectionTables();
    dxf.writeBlockRecord(dw);
    dw.dxfString(  0, "BLOCK_RECORD");

    dw.handle();
    dw.dxfHex(330, 1);
    dw.dxfString(100, "AcDbSymbolTableRecord");
    dw.dxfString(100, "AcDbBlockTableRecord");
    dw.dxfString(  2, blkName.toLatin1().data());
    dw.dxfHex(340, 0);
    dw.dxfString(0, "ENDTAB");

    //Block creation
    RS_BlockData blkdata(blkName, RS_Vector(0,0), false);

    RS_Block* blk = new RS_Block(graphic, blkdata);

 for (RS_Entity* e1 = con->firstEntity(); e1 ;
            e1 = con->nextEntity() ) {
        blk->addEntity(e1);
    }
    writeBlock(dw, blk);
    //delete e1;
}*/

/**
 * Writes the atomic entities of the given container to the file.
 */
/*void RS_FilterDXFRW::writeAtomicEntities(DL_WriterA& dw, RS_EntityContainer*
c, const DRW_Entity& attrib, RS2::ResolveLevel level) {

    for (RS_Entity* e=c->firstEntity(level);
            e;
            e=c->nextEntity(level)) {

        writeEntity(dw, e, attrib);
    }
}*/

/**
 * Sets the entities attributes according to the attributes
 * that come from a DXF file.
 */
void RS_FilterDXFRW::setEntityAttributes(RS_Entity *entity,
                                         const DRW_Entity *attrib) {
  RS_DEBUG->print("RS_FilterDXF::setEntityAttributes");

  RS_Pen pen;
  pen.setColor(Qt::black);
  pen.setLineType(RS2::SolidLine);
  // A layer name is an identifier, NOT MTEXT content: do NOT run it through
  // toNativeString (which caret-decodes ^X and expands \P, \~ and %%c).
  // Decoding here corrupts names that legitimately contain '^' and,
  // worse, desyncs the entity from its layer record — addLayer() below
  // stores the RAW name (lay.name = attrib->layer), so a decoded layName
  // would never match it. Use the verbatim UTF-8 name on both paths.
  QString layName = QString::fromUtf8(attrib->layer.c_str());
  entity->setLayer(importLayerForEntity(layName, attrib->layer));

  // Color:
  RS_Color col;
  if (attrib->color24 >= 0) {
    col = RS_Color(attrib->color24 >> 16, attrib->color24 >> 8 & 0xFF,
                   attrib->color24 & 0xFF);
  } else {
    col = LC_ColorNumbers::numberToColor(attrib->color);
  }
  if (!attrib->colorName.empty()) {
    col.setColorName(QString::fromUtf8(attrib->colorName.c_str()));
  }
  pen.setColor(col);

  // Linetype:
  pen.setLineTypeName(QString::fromUtf8(attrib->lineType.c_str()));

  // Width:
  pen.setWidth(numberToWidth(attrib->lWeight));

  // Transparency (DXF code 440): alpha_raw packs alpha_type in high byte
  // (0/1 = ByLayer/ByBlock, inherits parent), 3 = explicit alpha (low
  // byte 0..255). RS_Pen.alpha is a float 0..1 where 1.0 is opaque.
  // libreDWG common_entity_data.spec:432-446 documents the encoding.
  // Only override the pen default when alpha_type == 3.
  if (attrib->transparency != DRW::Opaque) {
    const unsigned int rawAlpha =
        static_cast<unsigned int>(attrib->transparency);
    const unsigned int alphaType = (rawAlpha >> 24) & 0xFF;
    const unsigned int alphaByte = rawAlpha & 0xFF;
    if (alphaType == 3) {
      pen.setAlpha(static_cast<float>(alphaByte) / 255.0f);
    }
  }

  entity->setPen(pen);

  // Passive metadata sidecars — DXF/DWG fields that don't affect
  // rendering or equality but must round-trip on save. Skip the
  // default sentinels so unset entities stay unchanged.
  if (attrib->material != DRW::MaterialByLayer)
    entity->setMaterialHandle(attrib->material);
  if (attrib->plotStyle != DRW::DefaultPlotStyle)
    entity->setPlotStyleHandle(static_cast<quint32>(attrib->plotStyle));
  if (attrib->shadow != DRW::CastAndReceieveShadows)
    entity->setShadowMode(static_cast<int>(attrib->shadow));
  entity->setShadowHandle(attrib->shadowHandle);
  // Visual-style handles are represented by DXF group 348 and by the
  // corresponding DWG common-entity flags/handles.
  entity->setVisualStyleHandles(attrib->fullVisualStyleHandle,
                                attrib->faceVisualStyleHandle,
                                attrib->edgeVisualStyleHandle);
  entity->setReactorHandles(attrib->reactorHandles);
  entity->setXDictHandle(attrib->xDictHandle);
  // Visibility (DXF code 60 / DWG invisible bit) — import side of the
  // two-way fix; getEntityAttributes now exports it. (write-review P3 #11)
  entity->setVisible(attrib->visible);

  // Source DXF/DWG handle (code 5). Lets the writer build an old->new
  // handle map for refs that target model entities (F3a; GROUP code-340).
  if (attrib->handle != DRW::NoHandle)
    entity->setSourceHandle(attrib->handle);

  // Preserve any XDATA / EED that came in with the entity. Stored
  // verbatim on RS_Entity so a later getEntityAttributes() can spit
  // it back out unchanged. The dimension-style override path reads
  // the same source independently and is unaffected.
  if (!attrib->extData.empty()) {
    entity->setDrwExtData(attrib->extData);
  }

  RS_DEBUG->print("RS_FilterDXF::setEntityAttributes: OK");
}

/**
 * Gets the entities attributes as a DL_Attributes object.
 */
void RS_FilterDXFRW::getEntityAttributes(DRW_Entity *ent,
                                         const RS_Entity *entity) {
  // DRW_Entity RS_FilterDXFRW::getEntityAttributes(RS_Entity* /*entity*/) {

  // F3: DXF export seeds ent->handle with the entity's SOURCE handle as a
  // source->minted remap key (used to resolve GROUP 340 members). DWG export
  // uses the preallocated source->minted map so OBJECTS references can point
  // at the actual entity handle without colliding with fixed table/object
  // handles reserved by the writer.
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr) {
    ent->handle = 0;
    auto entityIt = m_dwgWriteEntityHandleByEntity.find(entity);
    // An entity without a source handle may have had its output handle
    // taken early to keep an R2000 owner chain contiguous.
    const auto generatedIt =
        m_dwgWriteGeneratedEntityHandleByEntity.find(entity);
    const std::uint32_t generatedHandle =
        generatedIt != m_dwgWriteGeneratedEntityHandleByEntity.end()
            ? generatedIt->second
            : 0;
    const bool hasCommonReferences =
        entity->materialHandle() != 0 || entity->plotStyleHandle() != 0 ||
        entity->shadowHandle() != 0 || entity->fullVisualStyleHandle() != 0 ||
        entity->faceVisualStyleHandle() != 0 ||
        entity->edgeVisualStyleHandle() != 0 ||
        !entity->reactorHandles().empty() || entity->xDictHandle() != 0;
    if (entityIt == m_dwgWriteEntityHandleByEntity.end() &&
        hasCommonReferences) {
      const std::uint32_t sourceHandle = entity->sourceHandle();
      const std::uint32_t emittedHandle =
          generatedHandle != 0 ? generatedHandle : m_dwgW->allocNextHandle();
      if (emittedHandle == 0 ||
          !selectDwgWriteIdentity(DwgWriteSourceKind::Entity, sourceHandle,
                                  emittedHandle)) {
        m_writeFailed = true;
      } else {
        entityIt =
            m_dwgWriteEntityHandleByEntity.emplace(entity, emittedHandle).first;
        if (sourceHandle != 0) {
          const bool sourceInserted =
              m_dwgWriteEntityHandleRemap.emplace(sourceHandle, emittedHandle)
                  .second;
          if (!sourceInserted)
            m_dwgWriteDuplicateEntityHandles.insert(sourceHandle);
        }
      }
    }
    if (entityIt != m_dwgWriteEntityHandleByEntity.end()) {
      ent->handle = entityIt->second;
    } else {
      ent->handle = generatedHandle;
    }
  } else
#endif
  {
    ent->handle = entity->sourceHandle();
  }

  // Layer:
  RS_Layer *layer = entity->getLayer();
  QString layerName;
  if (layer) {
    layerName = layer->getName();
  } else {
    layerName = "0";
  }

  RS_Pen pen = entity->getPen(false);

#ifdef DWGSUPPORT
  // Entity common references use the global DWG handle namespace.  Resolve
  // either a preallocated entity handle or a preserved/native OBJECTS
  // handle, and reject ambiguous or unavailable targets before encoding.
  auto remapDwgReference = [this, ent, entity](
                               std::uint32_t source, const char *referenceKind,
                               std::uint32_t referenceOrdinal = 0) {
    std::uint32_t outputHandle = 0;
    DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
    const DwgWriteReferenceStatus status =
        resolveDwgWriteCommonHandle(source, &outputHandle, &targetKind);
    if (status == DwgWriteReferenceStatus::Ambiguous) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: dropping ambiguous DWG %s target 0x%X",
                      referenceKind, source);
      if (!recordDwgWriteOptionalDrop(
              DwgWriteSourceKind::Entity, entity->sourceHandle(), ent->handle,
              referenceKind, referenceOrdinal, targetKind, source, status,
              m_dwgW->getVersion(), "DWG ENTITIES",
              "ambiguous common reference"))
        m_writeFailed = true;
      return std::uint32_t{0};
    }
    if (status == DwgWriteReferenceStatus::Missing ||
        status == DwgWriteReferenceStatus::Suppressed) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: dropping dangling DWG %s target 0x%X",
                      referenceKind, source);
      if (!recordDwgWriteOptionalDrop(
              DwgWriteSourceKind::Entity, entity->sourceHandle(), ent->handle,
              referenceKind, referenceOrdinal, targetKind, source, status,
              m_dwgW->getVersion(), "DWG ENTITIES",
              "unresolved common reference"))
        m_writeFailed = true;
      return std::uint32_t{0};
    }
    return outputHandle;
  };
#endif

  // Color:
  int exact_rgb;
  int color = LC_ColorNumbers::colorToNumber(pen.getColor(), &exact_rgb);
  // printf("Color is: %s -> %d\n", pen.getColor().name().toLatin1().data(),
  // color);

  // Linetype:
  QString lineType = lineTypeNameToWrite(pen);

  // Width:
  DRW_LW_Conv::lineWidth width = widthToNumber(pen.getWidth());

  // Verbatim, as the LAYER record and the import (setEntityAttributes) have it
  ent->layer = layerName.toUtf8().data();
  ent->color = color;
  ent->color24 = exact_rgb;
  if (pen.getColor().hasColorName()) {
    ent->colorName = pen.getColor().colorName().toUtf8().data();
  }
  ent->lWeight = width;
  ent->lineType = lineType.toUtf8().data();

  // Transparency export: encode pen alpha < 1.0 as DXF code 440
  // (alpha_raw). High byte 0x03 = "explicit alpha", low byte = 0..255.
  // Mirrors the import decoder above.
  if (pen.getAlpha() < 1.0f) {
    int alphaByte = static_cast<int>(pen.getAlpha() * 255.0f + 0.5f);
    ent->transparency = (0x03 << 24) | (alphaByte & 0xFF);
  }

  // Store entity visibility independently of its layer's frozen state.
  // Effective visibility is also false when the layer is frozen, but that
  // must remain a layer property rather than becoming DXF code 60 / the DWG
  // invisible bit on the entity.
  ent->visible = entity->getFlag(RS2::FlagVisible);

  // Passive metadata sidecars — emit only when overridden. DWG references
  // must be remapped after the writer reserves its final handle graph;
  // DXF keeps the source handle namespace unchanged.
  ent->material = DRW::MaterialByLayer;
  ent->plotStyle = DRW::DefaultPlotStyle;
  ent->shadow = DRW::CastAndReceieveShadows;
  ent->shadowHandle = 0;
  ent->fullVisualStyleHandle = 0;
  ent->faceVisualStyleHandle = 0;
  ent->edgeVisualStyleHandle = 0;
  ent->reactorHandles.clear();
  ent->xDictHandle = 0;
  if (entity->materialHandle() != 0) {
#ifdef DWGSUPPORT
    ent->material =
        m_dwgW != nullptr
            ? remapDwgReference(entity->materialHandle(), "material")
            : entity->materialHandle();
#else
    ent->material = entity->materialHandle();
#endif
  }
  if (entity->plotStyleHandle() != 0) {
#ifdef DWGSUPPORT
    const auto handle =
        m_dwgW != nullptr
            ? remapDwgReference(entity->plotStyleHandle(), "plot-style")
            : entity->plotStyleHandle();
#else
    const auto handle = entity->plotStyleHandle();
#endif
    ent->plotStyle = static_cast<int>(handle);
  }
  if (entity->shadowMode() != 0) {
    ent->shadow = static_cast<DRW::ShadowMode>(entity->shadowMode());
    if (entity->shadowHandle() != 0) {
#ifdef DWGSUPPORT
      ent->shadowHandle =
          m_dwgW != nullptr
              ? remapDwgReference(entity->shadowHandle(), "shadow")
              : entity->shadowHandle();
#else
      ent->shadowHandle = entity->shadowHandle();
#endif
    }
  }
  const auto mapVisualStyle = [&](quint32 source, const char *referenceKind) {
#ifdef DWGSUPPORT
    return m_dwgW != nullptr ? remapDwgReference(source, referenceKind)
                             : source;
#else
    (void)referenceKind;
    return source;
#endif
  };
  ent->fullVisualStyleHandle =
      mapVisualStyle(entity->fullVisualStyleHandle(), "full visual-style");
  ent->faceVisualStyleHandle =
      mapVisualStyle(entity->faceVisualStyleHandle(), "face visual-style");
  ent->edgeVisualStyleHandle =
      mapVisualStyle(entity->edgeVisualStyleHandle(), "edge visual-style");
  std::uint32_t reactorOrdinal = 0;
  for (quint32 source : entity->reactorHandles()) {
#ifdef DWGSUPPORT
    const auto mapped =
        m_dwgW != nullptr ? remapDwgReference(source, "reactor", reactorOrdinal)
                          : source;
#else
    const auto mapped = source;
#endif
    if (mapped != 0)
      ent->reactorHandles.push_back(mapped);
    ++reactorOrdinal;
  }
  ent->xDictHandle = entity->xDictHandle();
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr)
    ent->xDictHandle =
        remapDwgReference(ent->xDictHandle, "extension-dictionary");
#endif

  // Re-emit any XDATA / EED that was attached on import. Skipped if
  // the dimension-export path (or any other caller) already populated
  // ent->extData with its own structured override.
  if (entity->hasDrwExtData() && ent->extData.empty()) {
    ent->extData = entity->getDrwExtData();
  }
}
