/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export of single entities: points, lines, arcs, polylines, splines, ellipses and inserts.

#include "lc_filterdxfrwdetail.h"
#include "lc_filterdxfrwinsertattribsidecar.h"

using namespace LC_FilterDxfrwDetail;

namespace {

bool replaceSplineRawNetMarker(
    std::vector<std::shared_ptr<DRW_Variant>> &extData, bool includeMarker) {
  try {
    std::vector<std::shared_ptr<DRW_Variant>> filtered;
    filtered.reserve(extData.size() + (includeMarker ? 2 : 0));
    for (std::size_t start = 0; start < extData.size();) {
      const DRW_Variant *appId = extData[start].get();
      if (isSplineRawNetAppId(appId)) {
        ++start;
        while (start < extData.size() &&
               (!extData[start] || extData[start]->code() != 1001))
          ++start;
        continue;
      }
      filtered.push_back(extData[start++]);
    }
    if (includeMarker) {
      filtered.push_back(std::make_shared<DRW_Variant>(
          1001, std::string{kSplineRawNetAppId}));
      filtered.push_back(std::make_shared<DRW_Variant>(
          1070, kSplineRawNetVersion));
    }
    extData.swap(filtered);
    return true;
  } catch (...) {
    return false;
  }
}

// RS_MText::setText() takes a leading \A0; \A1; \A2; out of the text and
// makes it the vertical alignment.
bool hasMTextAlignmentPrefix(const QString &text) {
  return text.startsWith(QLatin1StringView("\\A0;")) ||
         text.startsWith(QLatin1StringView("\\A1;")) ||
         text.startsWith(QLatin1StringView("\\A2;"));
}

// R12 has no SPLINE entity: an RS_Spline goes out as a POLYLINE within this
// fraction of the diagonal of its control points' box, with at most
// kMaxR12SplineVertices vertices. Unrelated to the drawn segments, to
// $SPLINESEGS and to the offset engine's modeling tolerance. Over 637 splines
// of the DXF/DWG test corpora the median needs 63 vertices, the largest 542.
constexpr double kR12SplineRelativeTolerance = 1e-4;

constexpr size_t kMaxR12SplineVertices = 32767;

/**
 * The vertices of the POLYLINE an R12 file stores for @p s, which is written
 * closed when @p closed; false if none fits.
 */
bool r12SplineVertices(const RS_Spline &s, bool closed,
                       std::vector<RS_Vector> &vertices) {
  vertices.clear();
  RS_Vector low{false};
  RS_Vector high{false};
  double coordinate = 0.0;
  for (const RS_Vector &v : s.getUnwrappedControlPoints()) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y)) {
      return false;
    }
    low = RS_Vector::minimum(low, v);
    high = RS_Vector::maximum(high, v);
    coordinate = std::max({coordinate, std::abs(v.x), std::abs(v.y)});
  }
  const double size = low.valid ? low.distanceTo(high) : 0.0;
  const double floor = 64.0 * std::numeric_limits<double>::epsilon() *
                       std::max(coordinate, std::numeric_limits<double>::min());
  const double tolerance = std::max(kR12SplineRelativeTolerance * size, floor);
  std::vector<std::vector<RS_Vector>> components;
  if (!std::isfinite(tolerance) ||
      !s.tryStroke(tolerance, kMaxR12SplineVertices, components) ||
      components.size() != 1) {
    return false;
  }
  vertices = std::move(components.front());
  // A closed POLYLINE implies a final chord. Allow that only when the spline
  // seam closes to evaluation precision; the approximation tolerance is not
  // permission to close a geometrically open curve.
  if (closed) {
    if (vertices.size() <= 2) {
      vertices.clear();
      return false;
    }
    const double seamGap = vertices.back().distanceTo(vertices.front());
    const auto ulp = [](const double value) {
      const double above = std::nextafter(value, std::numeric_limits<double>::infinity());
      const double below = std::nextafter(value, -std::numeric_limits<double>::infinity());
      double step = 0.0;
      if (std::isfinite(above)) step = std::max(step, std::abs(above - value));
      if (std::isfinite(below)) step = std::max(step, std::abs(value - below));
      return step;
    };
    const double coordinateUlp = std::max(
        {ulp(vertices.front().x), ulp(vertices.front().y),
         ulp(vertices.back().x), ulp(vertices.back().y)});
    const double seamTolerance =
        2.0 * std::max(std::numeric_limits<double>::epsilon() * size, coordinateUlp);
    if (!std::isfinite(seamGap) || seamGap > seamTolerance) {
      vertices.clear();
      return false;
    }
    // A closed POLYLINE repeats no vertex.
    vertices.pop_back();
  }
  return true;
}

// A line of an ASCII DXF file cannot hold these; a string read from a DWG can.
bool fitsDxfLine(const std::string &value) {
  return value.find('\r') == std::string::npos &&
         value.find('\n') == std::string::npos &&
         value.find('\0') == std::string::npos;
}

// From the alignment point of a single-line text to its baseline left point,
// before rotation, when nothing of the text is drawn: the vertical offsets
// RS_Text::update() uses for a capital letter, and no width.
RS_Vector emptyTextFirstPointOffset(RS_TextData::VAlign valign,
                                    RS_TextData::HAlign halign, double height) {
  if (halign == RS_TextData::HAAligned || halign == RS_TextData::HAFit)
    return RS_Vector(0.0, 0.0);
  if (halign == RS_TextData::HAMiddle)
    return RS_Vector(0.0, -height / 2.0);
  switch (valign) {
  case RS_TextData::VATop:
    return RS_Vector(0.0, -height);
  case RS_TextData::VAMiddle:
    return RS_Vector(0.0, -height / 2.0);
  case RS_TextData::VABottom:
    return RS_Vector(0.0, height / 3.0);
  case RS_TextData::VABaseline:
  default:
    return RS_Vector(0.0, 0.0);
  }
}

// Points and justification of a single-line ATTRIB: group 10 the baseline
// left point, group 11 the point the text is aligned to. RS_Text keeps the
// aligned point as its insertion point and, once laid out, the baseline left
// point as its second point; an aligned or fitted text has its two ends there.
// A text without a glyph has no borders, and its second point is not usable.
void setSingleLineAttribPlacement(DRW_Attrib &attrib, const RS_Text &text) {
  const RS_TextData::HAlign halign = text.getHAlign();
  const RS_TextData::VAlign valign = text.getVAlign();
  attrib.alignH = static_cast<DRW_Text::HAlign>(static_cast<int>(halign));
  attrib.alignV = static_cast<DRW_Text::VAlign>(static_cast<int>(valign));
  const RS_Vector insertion = text.getInsertionPoint();
  RS_Vector first = insertion;
  RS_Vector alignment = insertion;
  if (halign == RS_TextData::HAAligned || halign == RS_TextData::HAFit) {
    alignment = text.getSecondPoint();
  } else if (halign != RS_TextData::HALeft ||
             valign != RS_TextData::VABaseline) {
    const RS_Vector second = text.getSecondPoint();
    if (text.count() > 0 && second.valid && std::isfinite(second.x) &&
        std::isfinite(second.y)) {
      first = second;
    } else {
      RS_Vector offset =
          emptyTextFirstPointOffset(valign, halign, text.getHeight());
      offset.rotate(text.getAngle());
      first = insertion + offset;
    }
  }
  attrib.basePoint.x = first.x;
  attrib.basePoint.y = first.y;
  attrib.secPoint.x = alignment.x;
  attrib.secPoint.y = alignment.y;
}

// Axes of the object coordinate system of an extrusion direction: the
// arbitrary axis algorithm, with the limits of DRW_Entity::calculateAxis().
struct OcsAxes {
  DRW_Coord x{1.0, 0.0, 0.0};
  DRW_Coord y{0.0, 1.0, 0.0};
  DRW_Coord z{0.0, 0.0, 1.0};
  bool world = true;
};

OcsAxes ocsAxes(DRW_Coord normal) {
  OcsAxes axes;
  if (!std::isfinite(normal.x) || !std::isfinite(normal.y) ||
      !std::isfinite(normal.z))
    return axes;
  normal.unitize();
  if (normal.x == 0.0 && normal.y == 0.0 && normal.z >= 0.0)
    return axes; // +Z, or no direction at all
  axes.world = false;
  axes.z = normal;
  if (std::fabs(normal.x) < 0.015625 && std::fabs(normal.y) < 0.015625)
    axes.x = DRW_Coord(normal.z, 0.0, -normal.x);
  else
    axes.x = DRW_Coord(-normal.y, normal.x, 0.0);
  axes.x.unitize();
  axes.y = DRW_Coord(normal.y * axes.x.z - normal.z * axes.x.y,
                     normal.z * axes.x.x - normal.x * axes.x.z,
                     normal.x * axes.x.y - normal.y * axes.x.x);
  axes.y.unitize();
  return axes;
}

// A WCS point in that system; the inverse of DRW_Entity::extrudePoint().
DRW_Coord wcsToOcs(const OcsAxes &axes, const DRW_Coord &point) {
  if (axes.world)
    return point;
  return DRW_Coord(
      point.x * axes.x.x + point.y * axes.x.y + point.z * axes.x.z,
      point.x * axes.y.x + point.y * axes.y.y + point.z * axes.y.z,
      point.x * axes.z.x + point.y * axes.z.y + point.z * axes.z.z);
}

bool sameXY(const DRW_Coord &a, const DRW_Coord &b) {
  const double tolerance =
      1.0e-9 * std::max({1.0, std::fabs(a.x), std::fabs(a.y)});
  return std::fabs(a.x - b.x) <= tolerance && std::fabs(a.y - b.y) <= tolerance;
}

// From the alignment point of a single-line text to its baseline left point,
// before rotation, as RS_Text::update() lays the text out, the one place
// that knows it. An empty value, one of spaces only or a missing font leaves
// RS_Text without a glyph and without usable borders.
RS_Vector singleLineFirstPointOffset(const QString &text, const QString &style,
                                     double height, double widthFactor,
                                     RS_TextData::VAlign valign,
                                     RS_TextData::HAlign halign) {
  const RS_Vector origin(0.0, 0.0);
  const RS_TextData d(origin, origin, height, widthFactor, valign, halign,
                      RS_TextData::None, text, style, 0.0, RS2::Update);
  const RS_Text probe(nullptr, d);
  const RS_Vector first = probe.getSecondPoint();
  if (probe.count() == 0 || !first.valid || !std::isfinite(first.x) ||
      !std::isfinite(first.y))
    return emptyTextFirstPointOffset(valign, halign, height);
  return first;
}

// The TEXT part of a multi-line ATTRIB, kept in step with the MTEXT shown in
// its place as AutoCAD does: justification from the attachment point, group
// 11 the MTEXT insertion point, group 10 the baseline left point. The MTEXT
// is in WCS, the ATTRIB in its OCS. attrib.text, extPoint and widthscale
// must be final. shownValue is attrib.text as a reader shows it: a text of
// one line, in which "\P", "\~" and a font in braces are characters with a
// width.
void setMultilineAttribPlacement(DRW_Attrib &attrib, const DRW_MText &mtext,
                                 const RS_MTextData &data,
                                 const InsertAttribSidecar &sidecar,
                                 bool firstPointEdited,
                                 const QString &shownValue) {
  const auto halign =
      static_cast<RS_TextData::HAlign>(static_cast<int>(data.halign));
  const auto valign =
      static_cast<RS_TextData::VAlign>(3 - static_cast<int>(data.valign));
  attrib.alignH = static_cast<DRW_Text::HAlign>(static_cast<int>(halign));
  attrib.alignV = static_cast<DRW_Text::VAlign>(static_cast<int>(valign));
  attrib.angle = mtext.angle;
  const OcsAxes axes = ocsAxes(attrib.extPoint);
  attrib.secPoint = wcsToOcs(axes, mtext.basePoint);
  // The first point that was read belongs to the justification, the
  // alignment point and the value it was read with.
  if (!firstPointEdited &&
      sidecar.alignH == static_cast<int>(attrib.alignH) &&
      sidecar.alignV == static_cast<int>(attrib.alignV) &&
      sameXY(sidecar.secPoint, attrib.secPoint) &&
      attrib.text == sidecar.value) {
    attrib.basePoint = sidecar.basePoint;
    return;
  }
  attrib.basePoint = attrib.secPoint;
  // Group 11 and the justification place the text. In another plane than
  // the world's the rotation is not converted, so no offset is derived
  // from it either.
  if (!axes.world)
    return;
  RS_Vector offset =
      singleLineFirstPointOffset(shownValue, data.style, data.height,
                                 attrib.widthscale, valign, halign);
  offset.rotate(data.angle);
  attrib.basePoint.x += offset.x;
  attrib.basePoint.y += offset.y;
}

// Group 71 of a single-line text: 2 backward, 4 upside down. RS_Text holds
// one of them at most and is read as neither from a record that has both;
// such a record keeps both while the text is still neither.
int textGenerationFlags(RS_TextData::TextGeneration generation, int stored) {
  if (generation == RS_TextData::Backward)
    return 2;
  if (generation == RS_TextData::UpsideDown)
    return 4;
  return (stored & 6) == 6 ? 6 : 0;
}

// The MTEXT embedded in an attribute names no linetype record of its own in
// a file LibreCAD writes: only the three keywords survive.
std::string embeddedMTextLineType(const std::string &sourceName) {
  const std::string name = normalizeDwgTableName(sourceName);
  if (name == "BYBLOCK" || name == "CONTINUOUS")
    return name;
  return "BYLAYER";
}

// A DWG R2018 MTEXT that is not annotative repeats its placement in a second
// block (ODA 20.4.46, "redundant fields"); AutoCAD writes version 4 and the
// default flag there. The model holds one placement, so the block is written
// from the fields it repeats. keepsScaleData: the attribute was read from a
// DWG whose embedded MTEXT was annotative, and its scale payload is written
// again; only then is a clear "not annotative" bit kept. A clear bit with no
// payload after it is no form that AutoCAD writes.
void completeEmbeddedMTextForDwg(DRW_MText &mtext, bool keepsScaleData) {
  if (!keepsScaleData)
    mtext.m_r2018IsNotAnnotative = true;
  if (!mtext.m_r2018IsNotAnnotative)
    return;
  if (mtext.m_r2018Version == 0) {
    mtext.m_r2018Version = 4;
    mtext.m_r2018DefaultFlag = true;
  }
  mtext.m_r2018Attachment = mtext.textgen;
  mtext.m_r2018XAxisDir = mtext.secPoint;
  mtext.m_r2018InsertionPoint = mtext.basePoint;
  mtext.m_r2018RectWidth = mtext.widthscale;
}

struct LWPolylineMeta {
  double width = 0.0;
  double elevation = 0.0;
  double thickness = 0.0;
  DRW_Coord extrusion{0.0, 0.0, 1.0};
  int vertexCount = 0;
  std::vector<double> startWidths;
  std::vector<double> endWidths;
  std::vector<int> identifiers;
};

std::optional<LWPolylineMeta> extractLWPolylineMeta(RS_Entity *e) {
  if (!e || !e->hasDrwExtData())
    return std::nullopt;
  const auto &ext = e->getDrwExtData();
  bool inGroup = false;
  LWPolylineMeta meta;
  int seen1040 = 0; // 0=width, 1=elevation, 2=thickness, then vertex widths
  bool gotMarker = false;

  for (const auto &sp : ext) {
    if (!sp) {
      if (inGroup)
        return std::nullopt;
      continue;
    }
    const int code = sp->code();
    if (code == 1001) {
      std::string marker;
      if (readXDataMarker(sp.get(), marker) != XDataReadResult::Valid) {
        if (inGroup)
          return std::nullopt;
        inGroup = false;
        continue;
      }
      inGroup = marker == "LibreCAD_LWPOLYLINE";
      if (inGroup) {
        if (gotMarker)
          return std::nullopt;
        gotMarker = true;
      }
      continue;
    }
    if (!inGroup)
      continue;

    switch (code) {
    case 1040: {
      if (sp->type() != DRW_Variant::DOUBLE || !std::isfinite(sp->d_val()))
        return std::nullopt;
      const double d = sp->d_val();
      if (seen1040 == 0)
        meta.width = d;
      else if (seen1040 == 1)
        meta.elevation = d;
      else if (seen1040 == 2)
        meta.thickness = d;
      else if ((seen1040 - 3) % 2 == 0)
        meta.startWidths.push_back(d);
      else
        meta.endWidths.push_back(d);
      ++seen1040;
      break;
    }
    case 1010: {
      DRW_Coord coordinate;
      if (readXDataCoord(sp.get(), 1010, coordinate) != XDataReadResult::Valid)
        return std::nullopt;
      meta.extrusion = coordinate;
      break;
    }
    case 1070: {
      std::int64_t value;
      if (readXDataInteger(sp.get(), 1070, value, false) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(value))
        return std::nullopt;
      if (meta.vertexCount == 0)
        meta.vertexCount = static_cast<int>(value);
      break;
    }
    case 1071: {
      std::int64_t value;
      if (readXDataInteger(sp.get(), 1071, value) != XDataReadResult::Valid ||
          !fitsXDataInt32(value))
        return std::nullopt;
      meta.identifiers.push_back(static_cast<int>(value));
      break;
    }
    default:
      break;
    }
  }

  if (!gotMarker)
    return std::nullopt;
  return meta;
}

} // namespace

void RS_FilterDXFRW::writeEntity(RS_Entity *e) {
  // A block attribute's text is written by its INSERT (writeInsert()), or not
  // at all (buildInsertAttribPlan()).
  if (e == nullptr || hasNoOwnRecord(e))
    return;
  DwgEntityProductionResult production = DwgEntityProductionResult::SingleFrame;
#ifdef DWGSUPPORT
  const bool isDwgWrite = m_dwgW != nullptr;
  const bool failedBefore = isDwgWrite && m_writeFailed;
  const std::size_t successfulWritesBefore =
      isDwgWrite ? m_dwgW->getSuccessfulEntityWriteCount() : 0;
  const auto identityCheckpoint =
      isDwgWrite ? checkpointDwgWriteIdentity()
                 : RS_FilterDXFRW_DwgWriteIdentityRegistry::
                       DwgWriteIdentityCheckpoint{};
#endif
  switch (e->rtti()) {
  case RS2::EntityPoint:
    writePoint(static_cast<RS_Point *>(e));
    break;
  case RS2::EntityLine:
    writeLine(static_cast<RS_Line *>(e));
    break;
  case RS2::EntityCircle:
    writeCircle(static_cast<RS_Circle *>(e));
    break;
  case RS2::EntityArc:
    writeArc(static_cast<RS_Arc *>(e));
    break;
  case RS2::EntitySolid:
    writeSolid(static_cast<RS_Solid *>(e));
    break;
  case RS2::EntityEllipse:
    writeEllipse(static_cast<RS_Ellipse *>(e));
    break;
  case RS2::EntityHyperbola:
    writeHyperbola(static_cast<LC_Hyperbola *>(e));
    break;
  case RS2::EntityPolyline:
    writeLWPolyline(static_cast<RS_Polyline *>(e));
    break;
  case RS2::EntitySpline:
  case RS2::EntityOffsetCurve:
    writeSpline(static_cast<RS_Spline *>(e));
    break;
  case RS2::EntitySplinePoints:
    writeSplinePoints(static_cast<LC_SplinePoints *>(e));
    break;
  case RS2::EntityParabola:
    writeParabola(static_cast<LC_Parabola *>(e));
    break;
  case RS2::EntityDimArrowBlock: {
    // An arrowhead is not itself a persistent, saved entity kind (comment on
    // LC_DimArrowPoly::doGetNearestPointOnEntity) -- write whatever real
    // primitives exportPrimitives() gives for it (only the blockless default
    // arrow has any; every other kind resolves to a real RS_Insert well
    // before writeEntity ever sees an EntityDimArrowBlock, so long as its
    // block exists) with its own pen, on the dimension's own layer, in place
    // of it. The primitives have no parent to inherit a layer through
    // (getLayer() would return nullptr), so resolve the arrow's own layer
    // here instead -- the same layer its sibling LINE/MTEXT/INSERT children
    // already write, and the one AutoCAD's own SOLID would be on.
    auto *arrow = static_cast<LC_DimArrow *>(e);
    const RS_Pen pen = arrow->getPen(false);
    RS_Layer *layer = arrow->getLayer();
    for (auto &primitive : arrow->exportPrimitives()) {
      primitive->setPen(pen);
      primitive->setLayer(layer);
      writeEntity(primitive.get());
    }
    break;
  }
    //    case RS2::EntityVertex:
    //        break;
  case RS2::EntityInsert:
    writeInsert(static_cast<RS_Insert *>(e));
    break;
  case RS2::EntityMText:
    writeMText(static_cast<RS_MText *>(e));
    break;
  case RS2::EntityText:
    writeText(static_cast<RS_Text *>(e));
    break;
  case RS2::EntityDimLinear:
  case RS2::EntityDimOrdinate:
  case RS2::EntityDimAligned:
  case RS2::EntityDimAngular:
  case RS2::EntityDimRadial:
  case RS2::EntityDimDiametric:
  case RS2::EntityDimArc:
    writeDimension(static_cast<RS_Dimension *>(e));
    break;
  case RS2::EntityDimLeader:
    writeLeader(static_cast<RS_Leader *>(e));
    break;
  case RS2::EntityTolerance:
    writeTolerance(static_cast<LC_Tolerance *>(e));
    break;
  case RS2::EntityHatch:
    writeHatch(static_cast<RS_Hatch *>(e));
    break;
  case RS2::EntityImage:
    writeImage(static_cast<RS_Image *>(e));
    break;
  case RS2::EntityWipeout:
    writeWipeout(static_cast<LC_Wipeout *>(e));
    break;
  case RS2::EntityMLeader:
    production = writeMLeader(static_cast<LC_MLeader *>(e));
    break;
  default:
    break;
  }
#ifdef DWGSUPPORT
  if (isDwgWrite) {
    if (production == DwgEntityProductionResult::SelfCommittedCompound) {
      if (failedBefore || m_writeFailed ||
          m_dwgW->getSuccessfulEntityWriteCount() <= successfulWritesBefore) {
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
      }
      return;
    }
    if (production == DwgEntityProductionResult::Failed) {
      restoreDwgWriteIdentity(identityCheckpoint);
      rollbackDwgEntityWrite(e);
      m_writeFailed = true;
      return;
    }
    const bool wroteEntity =
        m_dwgW->getSuccessfulEntityWriteCount() > successfulWritesBefore;
    if (wroteEntity && !failedBefore && !m_writeFailed) {
      const std::uint32_t outputHandle =
          m_dwgW->getLastSuccessfulEntityHandle();
      if (!recordDwgEntityFrame(outputHandle)) {
        (void)m_dwgW->rollbackLastDwgObjectWrite(false);
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
        return;
      }
      if (!commitDwgEntityWrite(e)) {
        (void)m_dwgW->rollbackLastDwgObjectWrite(false);
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
        return;
      }
      if (e->sourceHandle() == 0 &&
          !commitDwgGeneratedEntityWrite(outputHandle)) {
        (void)m_dwgW->rollbackLastDwgObjectWrite(false);
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
        return;
      }
    } else if (wroteEntity) {
      // A direct writer call can finish its frame before a later
      // reference check latches m_writeFailed. Remove that frame before
      // the next callback can observe it.
      (void)m_dwgW->rollbackLastDwgObjectWrite(false);
      restoreDwgWriteIdentity(identityCheckpoint);
      rollbackDwgEntityWrite(e);
      m_writeFailed = true;
    } else {
      rollbackDwgEntityWrite(e);
    }
  }
#endif
}

/**
 * Writes the given Point entity to the file.
 */
void RS_FilterDXFRW::writePoint(const RS_Point *p) {
  DRW_Point point;
  getEntityAttributes(&point, p);
  point.basePoint.x = p->getStartpoint().x;
  point.basePoint.y = p->getStartpoint().y;
  if (m_dwgW) {
    if (!m_dwgW->writePoint(&point))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writePoint(&point));
}

/**
 * Writes the given Line( entity to the file.
 */
void RS_FilterDXFRW::writeLine(const RS_Line *l) {
  DRW_Line line;
  getEntityAttributes(&line, l);
  line.basePoint.x = l->getStartpoint().x;
  line.basePoint.y = l->getStartpoint().y;
  line.secPoint.x = l->getEndpoint().x;
  line.secPoint.y = l->getEndpoint().y;
  if (m_dwgW) {
    if (!m_dwgW->writeLine(&line))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeLine(&line));
}

/**
 * Writes the given circle entity to the file.
 */
void RS_FilterDXFRW::writeCircle(const RS_Circle *c) {
  DRW_Circle circle;
  getEntityAttributes(&circle, c);
  circle.basePoint.x = c->getCenter().x;
  circle.basePoint.y = c->getCenter().y;
  circle.radious = c->getRadius();
  if (m_dwgW) {
    if (!m_dwgW->writeCircle(&circle))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeCircle(&circle));
}

// An arc-length dimension's "∩" symbol (LC_DimArc::updateEntity(),
// lc_dimarc.cpp) is drawn as a one-character MText -- a Unicode glyph a
// reader may have no font for, and never a linetype-carrying entity at all.
// AutoCAD writes it as a real ARC; no two real sample files agreed on its
// exact size (0.817 vs 0.933 times text height, the only two available), so
// this does not attempt to match that construction. It builds the arc from
// the same height, position and angle LC_DimArc already chose for the
// glyph, as a semicircle the width of the glyph's own height, open toward
// the text -- LibreCAD's own placement, expressed as geometry instead of a
// character. Returns false, having written nothing, for any other entity.
bool RS_FilterDXFRW::writeDimArcSymbolAsArc(RS_Entity *e) {
  if (e == nullptr || e->rtti() != RS2::EntityMText)
    return false;
  const auto *symbol = static_cast<const RS_MText *>(e);
  if (symbol->getText() != QStringLiteral("∩"))
    return false;
  const double radius = symbol->getHeight() / 2.0;
  const double angle = symbol->getAngle();
  RS_Arc arc(nullptr, RS_ArcData(symbol->getInsertionPoint(), radius, angle,
                                 angle + M_PI, false));
  arc.setPen(symbol->getPen(false));
  arc.setLayer(nullptr);
  writeArc(&arc);
  return true;
}

/**
 * Writes the given arc entity to the file.
 */
void RS_FilterDXFRW::writeArc(const RS_Arc *a) {
  DRW_Arc arc;
  getEntityAttributes(&arc, a);
  arc.basePoint.x = a->getCenter().x;
  arc.basePoint.y = a->getCenter().y;
  arc.radious = a->getRadius();
  if (a->isReversed()) {
    arc.staangle = a->getAngle2();
    arc.endangle = a->getAngle1();
  } else {
    arc.staangle = a->getAngle1();
    arc.endangle = a->getAngle2();
  }
  if (m_dwgW) {
    if (!m_dwgW->writeArc(&arc))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeArc(&arc));
}

/**
 * Writes the given polyline entity to the file as lwpolyline.
 */
void RS_FilterDXFRW::writeLWPolyline(RS_Polyline *l) {
  // skip if are empty polyline
  if (l->isEmpty()) {
    return;
  }
  // version 12 are old style polyline
  if (m_version == 1009) {
    writePolyline(l);
    return;
  }
  bool has_ellipse = false;
  for (RS_Entity *e = l->firstEntity(RS2::ResolveNone); e;
       e = l->nextEntity(RS2::ResolveNone)) {
    if (e->rtti() == RS2::EntityEllipse) {
      has_ellipse = true;
      break;
    }
  }
  if (has_ellipse) {
    writePolyline(l);
    return;
  }
  DRW_LWPolyline pol;
  RS_Entity *currEntity = nullptr;

  RS_AtomicEntity *ae = nullptr;
  double bulge = 0.0;

  lc::LC_ContainerTraverser traverser{*l, RS2::ResolveNone};
  for (RS_Entity *e = traverser.first(); e != nullptr; e = traverser.next()) {
    currEntity = e;
    // nextEntity = traverser.next();

    if (!e->isAtomic()) {
      continue;
    }
    ae = static_cast<RS_AtomicEntity *>(e);

    // Write vertex:
    if (e->rtti() == RS2::EntityArc) {
      bulge = static_cast<RS_Arc *>(e)->getBulge();
    } else {
      bulge = 0.0;
    }
    pol.addVertex(
        DRW_Vertex2D(ae->getStartpoint().x, ae->getStartpoint().y, bulge));
  }
  if (l->isClosed()) {
    pol.flags = 1;
  } else {
    ae = static_cast<RS_AtomicEntity *>(currEntity);
    if (ae->rtti() == RS2::EntityArc) {
      bulge = static_cast<RS_Arc *>(ae)->getBulge();
    }
    pol.addVertex(
        DRW_Vertex2D(ae->getEndpoint().x, ae->getEndpoint().y, bulge));
  }
  pol.vertexnum = pol.vertlist.size();
  getEntityAttributes(&pol, l);
  auto lwMeta = extractLWPolylineMeta(l);
  if (lwMeta) {
    pol.width = lwMeta->width;
    pol.elevation = lwMeta->elevation;
    pol.thickness = lwMeta->thickness;
    pol.extPoint = lwMeta->extrusion;
    if (lwMeta->vertexCount == static_cast<int>(pol.vertlist.size())) {
      for (size_t i = 0; i < pol.vertlist.size(); ++i) {
        if (i < lwMeta->startWidths.size())
          pol.vertlist[i]->stawidth = lwMeta->startWidths[i];
        if (i < lwMeta->endWidths.size())
          pol.vertlist[i]->endwidth = lwMeta->endWidths[i];
        if (i < lwMeta->identifiers.size())
          pol.vertlist[i]->identifier = lwMeta->identifiers[i];
      }
    }
  }
  if (m_dwgW) {
    if (!m_dwgW->writeLWPolyline(&pol))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeLWPolyline(&pol));
}

/**
 * Writes the given polyline entity to the file (old style).
 */
void RS_FilterDXFRW::writePolyline(const RS_Polyline *p) {
  if (p == nullptr)
    return;

  DRW_Polyline pol;
  if (p->isClosed()) {
    pol.flags = 1;
  }

  RS_Entity *nextEntity = nullptr;
  RS_AtomicEntity *lastSegment = nullptr;
  for (RS_Entity *e = p->firstEntity(RS2::ResolveNone); e != nullptr;
       e = nextEntity) {
    nextEntity = p->nextEntity(RS2::ResolveNone);

    if (!e->isAtomic()) {
      continue;
    }
    RS_AtomicEntity *ae = static_cast<RS_AtomicEntity *>(e);
    lastSegment = ae;

    // Write vertex:
    double bulge = 0.0;
    bool isElliptic = false;
    double yRadius = 0.0;
    switch (e->rtti()) {
    case RS2::EntityLine:
      break;
    case RS2::EntityArc:
      bulge = ((RS_Arc *)e)->getBulge();
      break;
    case RS2::EntityEllipse: {
      // Issue #1946: prepare to write elliptic arcs as RS_Arc
      RS_Ellipse *ellipse = static_cast<RS_Ellipse *>(e);
      auto pair = RS_Polyline::convertToArcPair(ellipse);
      std::unique_ptr<RS_Arc> arc{pair.first};
      bulge = arc->getBulge();
      yRadius = arc->getRadius() * pair.second;
      isElliptic = true;
    } break;
    default:
      // should not happen: unknown entity type
      continue;
    }
    pol.addVertex(
        DRW_Vertex(ae->getStartpoint().x, ae->getStartpoint().y, 0.0, bulge));
    if (isElliptic) {
      // Add flag to indicate the vertex should be elliptic
      pol.vertlist.back()->extData.push_back(
          std::make_shared<DRW_Variant>(1001, "LibreCad"));
      // Keep to ellipse minor radius to allow elliptic creation at loading
      pol.vertlist.back()->extData.push_back(
          std::make_shared<DRW_Variant>(1040, yRadius));
    }
  }
  // Each vertex above is a segment's FROM point (its bulge, when set,
  // describes that segment). A closed polyline's last segment returns to the
  // first vertex, so nothing further is needed; an open one's last segment
  // ends at a point that starts no segment of its own and, left out of this
  // loop entirely, was silently dropped -- degenerating a single-segment
  // open polyline (e.g. one DXF LINE read back as a 2-point polyline) to one
  // point.
  if (!p->isClosed() && lastSegment != nullptr) {
    pol.addVertex(DRW_Vertex(lastSegment->getEndpoint().x,
                             lastSegment->getEndpoint().y, 0.0, 0.0));
  }
  getEntityAttributes(&pol, p);
  if (auto lwMeta = extractLWPolylineMeta(const_cast<RS_Polyline *>(p))) {
    pol.basePoint.z = lwMeta->elevation;
    pol.thickness = lwMeta->thickness;
    pol.extPoint = lwMeta->extrusion;
    if (lwMeta->vertexCount == static_cast<int>(pol.vertlist.size())) {
      for (size_t i = 0; i < pol.vertlist.size(); ++i) {
        if (i < lwMeta->startWidths.size())
          pol.vertlist[i]->stawidth = lwMeta->startWidths[i];
        if (i < lwMeta->endWidths.size())
          pol.vertlist[i]->endwidth = lwMeta->endWidths[i];
        if (i < lwMeta->identifiers.size())
          pol.vertlist[i]->identifier = lwMeta->identifiers[i];
      }
    }
  }
  if (m_dwgW) {
    if (!m_dwgW->writePolyline(&pol))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writePolyline(&pol));
}

/**
 * Writes the given spline entity to the file.
 */
void RS_FilterDXFRW::writeSpline(RS_Spline *s) {
  if (s == nullptr) {
    return;
  }

  const auto degree = s->getDegree();
  const auto &sourceData = s->getData();
  bool writeTangentFitPoints = false;
  if (m_dwgW && sourceData.fitTangentsConstrained &&
      s->hasCurrentFitDefinition() && degree == 3 &&
      sourceData.type == RS_SplineData::SplineType::ClampedOpen &&
      sourceData.savedOpenType == RS_SplineData::SplineType::ClampedOpen &&
      !sourceData.m_closedFlag && !sourceData.m_periodicFlag &&
      sourceData.fitPoints.size() >= 3 &&
      sourceData.weights.size() == sourceData.controlPoints.size() &&
      std::all_of(sourceData.weights.begin(), sourceData.weights.end(),
                  [](double weight) { return weight == 1.0; }) &&
      sourceData.fitStartTangent.magnitude() > 0.0 &&
      sourceData.fitEndTangent.magnitude() > 0.0 &&
      s->fitTangentsMatchCurve()) {
    RS_SplineData reconstructedData{3, false};
    RS_Spline reconstructed{nullptr, reconstructedData};
    if (reconstructed.setFitPointsWithTangents(
            sourceData.fitPoints, sourceData.fitStartTangent,
            sourceData.fitEndTangent)) {
      const auto samePoints = [](const std::vector<RS_Vector> &left,
                                 const std::vector<RS_Vector> &right) {
        if (left.size() != right.size()) return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
          if (!left[i].valid || !right[i].valid ||
              left[i].distanceTo(right[i]) > 1.0e-10)
            return false;
        }
        return true;
      };
      const auto sameNumbers = [](const std::vector<double> &left,
                                  const std::vector<double> &right) {
        if (left.size() != right.size()) return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
          if (!std::isfinite(left[i]) || !std::isfinite(right[i]) ||
              std::abs(left[i] - right[i]) > 1.0e-12)
            return false;
        }
        return true;
      };
      const auto &regenerated = reconstructed.getData();
      writeTangentFitPoints = reconstructed.validate() &&
          regenerated.degree == sourceData.degree &&
          regenerated.type == sourceData.type &&
          samePoints(regenerated.controlPoints, sourceData.controlPoints) &&
          sameNumbers(regenerated.knotslist, sourceData.knotslist) &&
          sameNumbers(regenerated.weights, sourceData.weights);
    }
  }
  if (m_dwgW && sourceData.fitTangentsConstrained &&
      s->hasCurrentFitDefinition() && !writeTangentFitPoints) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW::writeSpline: refusing DWG export of a "
                    "tangent-constrained spline without a verified "
                    "fit-point encoding");
    m_writeFailed = true;
    return;
  }
  const auto invalidNativeControls = [s, &sourceData] {
    return s->rtti() == RS2::EntityOffsetCurve &&
        std::any_of(sourceData.controlPoints.begin(), sourceData.controlPoints.end(),
          [](const RS_Vector &point) {
            return !point.valid || !std::isfinite(point.x) || !std::isfinite(point.y) ||
                !std::isfinite(point.z) || point.z != 0;
          });
  };
  constexpr auto maximum = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
  if (degree < 1 || degree > RS_Spline::MaxSupportedDegree ||
      sourceData.controlPoints.size() < static_cast<std::size_t>(degree) + 1 ||
      sourceData.controlPoints.size() > maximum - 6 ||
      sourceData.knotslist.size() > maximum - 6 || sourceData.weights.size() > maximum - 6 ||
      invalidNativeControls() || !s->validate()) {
    RS_DEBUG->print(RS_Debug::D_ERROR,
                    "RS_FilterDXF::writeSpline: "
                    "Refusing invalid spline geometry or counts.");
    m_writeFailed = true;
    return;
  }
  auto merged = mergedOffsetSplineXData(*s, m_offsetOutputVersion != DRW::AC1009);
  if (!merged) return;
  const bool emitRawNetMarker = m_version != 1009 &&
                                splineNeedsRawNetMarker(*s);
  if (!replaceSplineRawNetMarker(*merged, emitRawNetMarker)) {
    m_writeFailed = true;
    return;
  }

  // R12 has no SPLINE. Failure to bound its approximation is not permission
  // to publish unrelated display segments or drop this entity.
  if (m_version == 1009) {
    // a spline read closed but kept with open ends is closed too, while its
    // ends meet: the polyline is closed and repeats no vertex
    const RS_SplineData &splineData = s->getData();
    const bool closed = s->isClosed() ||
                        ((splineData.m_closedFlag || splineData.m_periodicFlag) &&
                         splineCurveCloses(splineData));
    std::vector<RS_Vector> vertices;
    if (!r12SplineVertices(*s, closed, vertices)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW::writeSpline: no R12 polyline within "
                      "tolerance and vertex limit; refusing export");
      m_writeFailed = true;
      return;
    }
    DRW_Polyline pol;
    for (const RS_Vector &v : vertices) {
      pol.addVertex(DRW_Vertex(v.x, v.y, 0.0, 0.0));
    }
    if (closed) {
      pol.flags = 1;
    }
    getEntityAttributes(&pol, s);
    pol.extData = std::move(*merged);
    noteDxfWrite(m_dxfW->writePolyline(&pol));
    return;
  }

  DRW_Spline sp{};

  // dxf spline group code=70
  // bit coded: 1: closed; 2: periodic; 4: rational; 8: planar; 16:linear
  // A spline read closed or periodic but kept with open ends, as AutoCAD
  // writes those with a clamped knot vector, gets its flags back while its
  // ends still meet.
  sp.flags = (s->isClosed()) ? 0b1011 : 0b1000;
  const RS_SplineData &splineData = s->getData();
  // A degree-2 file can carry both a control net and fit samples. The control
  // net defines the curve we preserve exactly, while the fit points remain
  // source metadata. Geometry-edit APIs clear that metadata; bound direct
  // mutation and provenance handling remain covered by the fit-edit plan.
  const auto canWriteMixedFitSamples = [&] {
    constexpr std::size_t maxFitSamples = 4096;
    if (m_dwgW || degree != 2 || !s->hasCurrentFitDefinition() ||
        splineData.fitTangentsConstrained ||
        splineData.fitPoints.empty() ||
        splineData.fitPoints.size() > maxFitSamples ||
        !std::isfinite(splineData.fitTolerance) ||
        splineData.fitTolerance <= 0.0)
      return false;
    return std::all_of(
        splineData.fitPoints.begin(), splineData.fitPoints.end(),
        [](const RS_Vector &point) {
          return point.valid && std::isfinite(point.x) &&
                 std::isfinite(point.y) && std::isfinite(point.z) &&
                 point.z == 0.0;
        });
  }();
  if (splineData.fitTangentsConstrained) {
    sp.tgStart = DRW_Coord{splineData.fitStartTangent.x,
                           splineData.fitStartTangent.y,
                           splineData.fitStartTangent.z};
    sp.tgEnd = DRW_Coord{splineData.fitEndTangent.x,
                         splineData.fitEndTangent.y,
                         splineData.fitEndTangent.z};
  }
  if (!s->isClosed() &&
      (splineData.m_closedFlag || splineData.m_periodicFlag) &&
      splineCurveCloses(splineData)) {
    sp.flags |= (splineData.m_closedFlag ? 0x1 : 0) |
                (splineData.m_periodicFlag ? 0x2 : 0);
  }

  sp.degree = static_cast<std::int32_t>(degree);

  // RS_Spline keeps source fit intent alongside its active control net. Public
  // getData() mutation can bypass edit invalidation; only a definition bound to
  // the current complete state is eligible for output. A stale list must not
  // be paired with the edited net.
  bool writeFitPoints = false;
  if (s->hasCurrentFitDefinition() && degree == 3 && !s->isClosed() &&
      !splineData.m_closedFlag &&
      !splineData.m_periodicFlag && !splineData.fitTangentsConstrained &&
      splineData.fitPoints.size() >= 4 &&
      splineData.fitPoints.size() <= maximum &&
      RS_SplineFitBudget::allows(splineData.fitPoints.size(),
                                 splineData.fitPoints.size() - 2) &&
      std::all_of(splineData.fitPoints.begin(), splineData.fitPoints.end(),
                  [](const RS_Vector &point) {
                    return point.valid && std::isfinite(point.x) &&
                           std::isfinite(point.y) && std::isfinite(point.z) &&
                           point.z == 0.0;
                  })) {
    RS_SplineData reconstructedData(3, false);
    RS_Spline reconstructed(nullptr, reconstructedData);
    if (reconstructed.trySetFitPoints(splineData.fitPoints)) {
      const RS_SplineData &fitData = reconstructed.getData();
      const auto samePoints = [](const std::vector<RS_Vector> &left,
                                 const std::vector<RS_Vector> &right) {
        if (left.size() != right.size())
          return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
          if (!left[i].valid || !right[i].valid ||
              left[i].distanceTo(right[i]) > 1.0e-9)
            return false;
        }
        return true;
      };
      const auto sameNumbers = [](const std::vector<double> &left,
                                  const std::vector<double> &right) {
        if (left.size() != right.size())
          return false;
        for (std::size_t i = 0; i < left.size(); ++i) {
          if (!std::isfinite(left[i]) || !std::isfinite(right[i]) ||
              std::abs(left[i] - right[i]) > 1.0e-12)
            return false;
        }
        return true;
      };
      writeFitPoints =
          reconstructed.validate() && static_cast<int>(fitData.degree) == degree &&
          splineData.degree == fitData.degree &&
          splineData.type == fitData.type &&
          samePoints(splineData.controlPoints, fitData.controlPoints) &&
          sameNumbers(splineData.knotslist, fitData.knotslist) &&
          sameNumbers(splineData.weights, fitData.weights);
    }
  }

  if (writeTangentFitPoints) {
    sp.m_scenario = 2;
    sp.flags = 0x08;
    sp.tolfit = splineData.fitTolerance;
    const RS_Vector start = splineData.fitStartTangent /
                            splineData.fitStartTangent.magnitude();
    const RS_Vector end = splineData.fitEndTangent /
                          splineData.fitEndTangent.magnitude();
    sp.tgStart = DRW_Coord{start.x, start.y, start.z};
    sp.tgEnd = DRW_Coord{end.x, end.y, end.z};
    sp.nfit = static_cast<std::int32_t>(splineData.fitPoints.size());
    sp.fitlist.reserve(splineData.fitPoints.size());
    for (const RS_Vector &point : splineData.fitPoints)
      sp.fitlist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0.0));
  } else if (writeFitPoints) {
    sp.m_scenario = 2;
    sp.flags = 0x08; // planar, non-rational fit-point spline
    sp.tolfit = splineData.fitTolerance;
    sp.nfit = static_cast<std::int32_t>(splineData.fitPoints.size());
    sp.fitlist.reserve(splineData.fitPoints.size());
    for (const RS_Vector &point : splineData.fitPoints)
      sp.fitlist.push_back(std::make_shared<DRW_Coord>(point.x, point.y, 0.0));
  } else {
    // A WrappedClosed spline is periodic: its stored control/weight tail and
    // knot extension define the wrap. Keep that complete representation in
    // the file instead of pairing the shortened arrays with periodic flags.
    const std::vector<RS_Vector> controls =
        s->isClosed() ? sourceData.controlPoints
                      : s->getUnwrappedControlPoints();
    for (const RS_Vector &v : controls) {
      sp.controllist.push_back(std::make_shared<DRW_Coord>(v.x, v.y));
    }
    sp.weightlist =
        s->isClosed() ? sourceData.weights : s->getUnwrappedWeights();
    // A near-unit weight still defines a rational curve. Mark it as such so
    // readers retain the serialized weight rather than replacing it with 1.
    if (std::any_of(sp.weightlist.begin(), sp.weightlist.end(),
                    [](double weight) { return weight != 1.0; })) {
      sp.flags |= 0x04;
    }

    sp.ncontrol = static_cast<std::int32_t>(sp.controllist.size());

    // knot vector from RS_Spline
    sp.knotslist =
        s->isClosed() ? sourceData.knotslist : s->getUnwrappedKnotVector();
    sp.nknots = static_cast<std::int32_t>(sp.knotslist.size());
    if (splineData.fitTangentsConstrained && !m_dwgW &&
        s->hasCurrentFitDefinition()) {
      sp.nfit = static_cast<std::int32_t>(splineData.fitPoints.size());
      for (const RS_Vector &point : splineData.fitPoints)
        sp.fitlist.push_back(std::make_shared<DRW_Coord>(point.x, point.y));
    } else if (canWriteMixedFitSamples) {
      sp.nfit = static_cast<std::int32_t>(splineData.fitPoints.size());
      sp.tolfit = splineData.fitTolerance;
      for (const RS_Vector &point : splineData.fitPoints)
        sp.fitlist.push_back(std::make_shared<DRW_Coord>(point.x, point.y));
    }
  }

  getEntityAttributes(&sp, s);
  sp.extData = std::move(*merged);
  if (m_dwgW) {
    if (!m_dwgW->writeSpline(&sp))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeSpline(&sp));
}

/**
 * Writes the given spline entity to the file.
 */
void RS_FilterDXFRW::writeSplinePoints(LC_SplinePoints *s) {
  LC_SplinePointsData &data = s->getData();

  int nCtrls = s->getNumberOfControlPoints();
  auto const &cp = s->getControlPoints();

  if (nCtrls < 3) {
    if (nCtrls > 1) {
      DRW_Line line;
      line.basePoint.x = cp.at(0).x;
      line.basePoint.y = cp.at(0).y;
      line.secPoint.x = cp.at(1).x;
      line.secPoint.y = cp.at(1).y;
      getEntityAttributes(&line, s);
      if (m_dwgW) {
        if (!m_dwgW->writeLine(&line))
          m_writeFailed = true;
        return;
      }
      noteDxfWrite(m_dxfW->writeLine(&line));
    }
    return;
  }

  // version 12 do not support Spline write as polyline
  if (m_version == 1009) {
    DRW_Polyline pol;
    auto const &sp = s->getStrokePoints();

    for (size_t i = 0; i < sp.size(); i++) {
      pol.addVertex(DRW_Vertex(sp.at(i).x, sp.at(i).y, 0.0, 0.0));
    }

    if (s->isClosed()) {
      pol.flags = 1;
    }

    getEntityAttributes(&pol, s);
    noteDxfWrite(m_dxfW->writePolyline(&pol));
    return;
  }

  DRW_Spline sp;
  if (s->isClosed()) {
    sp.flags = 11;
  } else {
    sp.flags = 8;
  }

  auto const &fitPoints = data.splinePoints;
  if (data.fitTangentsConstrained) {
    sp.tgStart = DRW_Coord{data.fitStartTangent.x, data.fitStartTangent.y,
                           data.fitStartTangent.z};
    sp.tgEnd = DRW_Coord{data.fitEndTangent.x, data.fitEndTangent.y,
                         data.fitEndTangent.z};
  }
  // DXF preserves constrained fit data in scenario 2; DWG uses the exact
  // control net because its constrained fit scenario diverges in ODA.
  const bool writeFitScenario = !data.useControlPoints && !data.cut &&
                                fitPoints.size() >= 2 &&
                                (!data.fitTangentsConstrained || !m_dwgW) &&
                                !s->isClosed();
  sp.degree = 2;
  sp.nfit = writeFitScenario ? static_cast<std::int32_t>(fitPoints.size()) : 0;

  if (writeFitScenario) {
    sp.m_scenario = 2;
    sp.m_knotParam = 0;
    sp.ncontrol = 0;
    sp.nknots = 0;
    sp.tolfit = std::isfinite(data.fitTolerance) && data.fitTolerance > 0.0
                    ? data.fitTolerance
                    : 0.0000001;
    const RS_Vector startTangent = data.fitTangentsConstrained
        ? data.fitStartTangent : fitPoints[1] - fitPoints[0];
    const RS_Vector endTangent = data.fitTangentsConstrained
        ? data.fitEndTangent : fitPoints.back() - fitPoints[fitPoints.size() - 2];
    sp.tgStart = DRW_Coord{startTangent.x, startTangent.y, 0.0};
    sp.tgEnd = DRW_Coord{endTangent.x, endTangent.y, 0.0};
  } else {
    sp.ncontrol = nCtrls + (s->isClosed() ? 2 : 0);
    sp.nknots = sp.ncontrol + 3;
    if (data.fitTangentsConstrained && !m_dwgW) {
      sp.nfit = static_cast<std::int32_t>(fitPoints.size());
      for (const RS_Vector &point : fitPoints)
        sp.fitlist.push_back(std::make_shared<DRW_Coord>(point.x, point.y));
    }
  }

  // write spline knots:
  if (!writeFitScenario) {
    if (s->isClosed()) {
      for (int i = 0; i < sp.nknots; ++i)
        sp.knotslist.push_back(static_cast<double>(i));
    } else {
      for (int i = 1; i <= sp.nknots; i++) {
        if (i <= 3) {
          sp.knotslist.push_back(0.0);
        } else if (i <= nCtrls) {
          sp.knotslist.push_back((i - 3.0) / (nCtrls - 2.0));
        } else {
          sp.knotslist.push_back(1.0);
        }
      }
    }
  }

  // write spline control points:
  if (!writeFitScenario) {
    for (auto const &v : cp) {
      sp.controllist.push_back(std::make_shared<DRW_Coord>(v.x, v.y));
    }
    if (s->isClosed()) {
      for (size_t i = 0; i < 2; ++i) {
        const RS_Vector& point = cp.at(i);
        sp.controllist.push_back(
            std::make_shared<DRW_Coord>(point.x, point.y));
      }
    }
  }

  // Fit-point fields and tangents are one scenario; do not pair stale or
  // unsupported fit metadata with a control-net fallback.
  if (writeFitScenario) {
    for (auto const &v : fitPoints) {
      sp.fitlist.push_back(std::make_shared<DRW_Coord>(v.x, v.y));
    }
  }

  getEntityAttributes(&sp, s);
  if (m_dwgW) {
    if (!writeFitScenario) {
      sp.fitlist.clear();
      sp.nfit = 0;
    }
    if (!m_dwgW->writeSpline(&sp))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeSpline(&sp));
}

/**
 * Writes the given Ellipse entity to the file.
 */
void RS_FilterDXFRW::writeEllipse(const RS_Ellipse *s) {
  // version 12 do not support Ellipse but are
  // converted in polyline by library
  DRW_Ellipse el;
  getEntityAttributes(&el, s);
  el.basePoint.x = s->getCenter().x;
  el.basePoint.y = s->getCenter().y;
  el.secPoint.x = s->getMajorP().x;
  el.secPoint.y = s->getMajorP().y;
  el.ratio = s->getRatio();
  if (s->isReversed()) {
    el.staparam = s->getAngle2();
    el.endparam = s->getAngle1();
  } else {
    el.staparam = s->getAngle1();
    el.endparam = s->getAngle2();
  }
  if (m_dwgW) {
    if (!m_dwgW->writeEllipse(&el))
      m_writeFailed = true;
    return;
  }
  noteDxfWrite(m_dxfW->writeEllipse(&el));
}

/**
 * Write a hyperbola entity as an exact rational quadratic SPLINE.
 *
 * Uses LC_HyperbolaSpline to create the standard SPLINE representation.
 */
void RS_FilterDXFRW::writeHyperbola(LC_Hyperbola *h) {
  if (h == nullptr || !h->isValid())
    return;
  DRW_Spline spl;
  getEntityAttributes(&spl, h);
  if (LC_HyperbolaSpline::hyperbolaToSpline(h->getData(), spl)) {
    if (m_dwgW) {
      if (!m_dwgW->writeSpline(&spl))
        m_writeFailed = true;
      return;
    }
    if (m_dxfW)
      noteDxfWrite(m_dxfW->writeSpline(&spl));
  }
}

/**
 * Write a parabola entity as its canonical non-rational quadratic SPLINE.
 */
void RS_FilterDXFRW::writeParabola(LC_Parabola *p) {
  if (p == nullptr || !p->getData().isValid())
    return;

  DRW_Spline spl;
  getEntityAttributes(&spl, p);
  if (LC_ParabolaSpline::parabolaToSpline(p->getData(), spl)) {
    if (m_dwgW) {
      if (!m_dwgW->writeSpline(&spl))
        m_writeFailed = true;
      return;
    }
    if (m_dxfW)
      noteDxfWrite(m_dxfW->writeSpline(&spl));
  }
}

/**
 * Writes the given block insert entity to the file.
 */
void RS_FilterDXFRW::writeInsert(const RS_Insert *i) {
  DRW_Insert in;
  getEntityAttributes(&in, i);
  in.basePoint.x = i->getInsertionPoint().x;
  in.basePoint.y = i->getInsertionPoint().y;
  in.basePoint.z = i->getInsertionPoint().z;
  in.name = i->getName().toUtf8().data();
  // Inserts that bypass the RS_InsertData constructor - default constructed
  // data, direct field assignment, or a file that already carried a bad
  // value - are corrected at the boundary rather than written out.
  const RS_Vector scale = RS_InsertData::usableScale(i->getScale());
  in.xscale = scale.x;
  in.yscale = scale.y;
  in.zscale = scale.z;
  in.angle = i->getAngle();
  in.colcount = i->getCols();
  in.rowcount = i->getRows();
  in.colspace = i->getSpacing().x;
  in.rowspace = i->getSpacing().y;
  const RS_Vector extrusion = i->getData().extrusion;
  in.extPoint = DRW_Coord(extrusion.x, extrusion.y, extrusion.z);

#ifdef DWGSUPPORT
  DwgWriteReferenceStatus blockStatus = DwgWriteReferenceStatus::Missing;
  std::uint32_t blockRecordHandle = 0;
  DwgWriteSourceKind blockTargetKind = DwgWriteSourceKind::Block;
  std::uint32_t blockSourceHandle = 0;
  if (m_dwgW != nullptr) {
    if (!isDwgInsertAdmitted(i)) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG INSERT was not admitted by the "
                      "frozen block graph %s",
                      in.name.c_str());
      return;
    }
    blockStatus = resolveDwgWriteBlockName(normalizeDwgTableName(in.name),
                                           &blockRecordHandle);
    if (blockStatus != DwgWriteReferenceStatus::LegacySpaceAlias &&
        blockStatus != DwgWriteReferenceStatus::Resolved &&
        blockStatus != DwgWriteReferenceStatus::Selected &&
        blockStatus != DwgWriteReferenceStatus::Committed) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: rejecting DWG INSERT with unresolved "
                      "block name %s (status=%d)",
                      in.name.c_str(), static_cast<int>(blockStatus));
      return;
    }
    in.blockRecH.ref = blockRecordHandle;
    if (blockStatus == DwgWriteReferenceStatus::LegacySpaceAlias) {
      blockTargetKind = DwgWriteSourceKind::FixedStructural;
    } else {
      blockSourceHandle = sourceDwgWriteIdentityHandle(
          DwgWriteSourceKind::Block, blockRecordHandle);
    }
  }
#endif

  // RS_Insert cannot retain ATTRIB children internally: update() rebuilds
  // its expanded block cache. Reconstruct the native sequence from the
  // sibling texts buildInsertAttribPlan() gave this INSERT, then let the
  // libdxfrw writer allocate and link the child handles.
  std::vector<const RS_Entity *> attributeTexts;
  {
    std::vector<std::pair<InsertAttribSidecar, RS_Entity *>> attributes;
    const auto planned = m_insertAttribPlan.children.find(i);
    if (planned != m_insertAttribPlan.children.end()) {
      attributes.reserve(planned->second.size());
      for (RS_Entity *candidate : planned->second) {
        // buildInsertAttribPlan() admitted only texts whose sidecar parses.
        if (auto sidecar = extractInsertAttribSidecar(candidate))
          attributes.emplace_back(std::move(*sidecar), candidate);
      }
    }
#ifdef DWGSUPPORT
    // An ATTRIB with a reference of its own (a reactor, an extension
    // dictionary) needs its handle before it is written: getEntityAttributes()
    // selects an identity for it. In an R2000 owner chain that has to be the
    // handle of its place after the INSERT. prepareDwgEntityHandleMap() took
    // those handles for a container with source-backed entities; for any
    // other they are taken here, in the order the writer would take them.
    if (m_dwgW != nullptr && !attributes.empty()) {
      auto reserved = m_dwgWriteInsertChildHandlesByEntity.find(i);
      if (reserved == m_dwgWriteInsertChildHandlesByEntity.end() &&
          m_dwgW->getVersion() <= DRW::AC1015) {
        if (in.handle == 0)
          in.handle = m_dwgW->allocNextHandle();
        // One handle per ATTRIB, then the SEQEND.
        std::vector<std::uint32_t> childHandles;
        childHandles.reserve(attributes.size() + 1);
        for (std::size_t index = 0; index <= attributes.size(); ++index)
          childHandles.push_back(m_dwgW->allocNextHandle());
        if (in.handle == 0 ||
            std::find(childHandles.cbegin(), childHandles.cend(), 0u) !=
                childHandles.cend()) {
          m_writeFailed = true;
          return;
        }
        reserved = m_dwgWriteInsertChildHandlesByEntity
                       .emplace(i, std::move(childHandles))
                       .first;
      }
      if (reserved != m_dwgWriteInsertChildHandlesByEntity.end() &&
          reserved->second.size() == attributes.size() + 1) {
        for (std::size_t index = 0; index < attributes.size(); ++index) {
          m_dwgWriteGeneratedEntityHandleByEntity.emplace(
              attributes[index].second, reserved->second[index]);
        }
      }
    }
#endif

    // Only an AC1032 file holds the MTEXT of a multi-line attribute, and
    // only its DWG form has fields for an annotation-scale payload or a
    // column layout.
    const bool embedsMText =
        (m_dwgW != nullptr ? m_dwgW->getVersion() : m_dxfExportVersion) >=
        DRW::AC1032;
    const bool writesAttribScaleState = embedsMText && m_dwgW != nullptr;

    attributeTexts.reserve(attributes.size());
    for (const auto &[sidecar, candidate] : attributes) {
      attributeTexts.push_back(candidate);
      DRW_Attrib attrib;
      getEntityAttributes(&attrib, candidate);
      attrib.tag = sidecar.tag;
      attrib.attribFlags = static_cast<std::uint8_t>(sidecar.flags);
      // A text is hidden when the record of its ATTRIB is invisible, when
      // the attribute has the invisible flag, or when its MTEXT is invisible
      // (addInsert()). While the text is as the import left it, the record
      // gets its own visibility back: the flag alone must not make an
      // invisible entity of it. Only a DWG of AC1032 has the visibility of
      // the MTEXT; elsewhere the record keeps the text hidden in its stead.
      // A visibility changed in the drawing since is written as it is.
      const bool mtextHidden = sidecar.hasMText && !sidecar.mtext.visible;
      const bool mtextKeepsItsOwn = embedsMText && m_dwgW != nullptr;
      const bool shownAsRead = sidecar.recordVisible &&
                               (sidecar.flags & 0x1) == 0 && !mtextHidden;
      if (attrib.visible == shownAsRead) {
        attrib.visible =
            sidecar.recordVisible && (!mtextHidden || mtextKeepsItsOwn);
      }
      attrib.m_fieldLength = sidecar.fieldLength;
      attrib.attVersion = static_cast<std::uint8_t>(sidecar.attVersion);
      attrib.m_attributeType = static_cast<std::uint8_t>(sidecar.attributeType);
      attrib.lockPosition = sidecar.lockPosition;
      attrib.basePoint = sidecar.basePoint;
      attrib.secPoint = sidecar.secPoint;
      attrib.extPoint = sidecar.extPoint;
      attrib.thickness = sidecar.thickness;

      if (candidate->rtti() == RS2::EntityMText) {
        const auto *source = static_cast<const RS_MText *>(candidate);
        const RS_MTextData data = source->getData();
        auto mtext = std::make_unique<DRW_MText>();
        mtext->basePoint =
            DRW_Coord(data.insertionPoint.x, data.insertionPoint.y,
                      sidecar.basePoint.z);
        mtext->extPoint = sidecar.extPoint;
        mtext->height = data.height;
        mtext->widthscale = data.width;
        mtext->text = toDxfString(data.text, m_dwgW == nullptr).toUtf8().toStdString();
        mtext->style = data.style.toUtf8().toStdString();
        mtext->angle = data.angle * 180.0 / M_PI;
        setMTextLayout(*mtext, data);
        DRW_Coord storedXAxis;
        bool textEdited = false;
        bool angleEdited = false;
        // Whether anything changed that the first point of the ATTRIB
        // itself depends on; without stored MTEXT fields nothing says no.
        bool firstPointEdited = true;
        // Whether the annotation-scale payload of the source is written.
        bool scaleDataWritten = false;
        if (sidecar.hasMText) {
          const auto &saved = sidecar.mtext;
          DRW_MText original;
          original.text = saved.text;
          original.textgen = saved.textgen;
          original.alignH = static_cast<DRW_Text::HAlign>(saved.alignH);
          original.linespacingStyle = static_cast<std::uint16_t>(saved.linespacingStyle);
          original.extData = saved.xdata;
          original.height = saved.originalHeight;
          original.widthscale = saved.originalWidth;
          const std::unique_ptr<RS_MText> imported(mtextEntityFromDRW(original));
          auto before = imported->getData();
          // Position, line spacing, angle and style as imported depend on the
          // filter that read the file (a file of an old LibreCAD, the text
          // style of its header, the code page) and on a round trip through
          // degrees: what the text remembers of them stands in.
          before.insertionPoint = RS_Vector(saved.originalPosition.x, saved.originalPosition.y);
          before.lineSpacingFactor = saved.originalSpacing;
          before.angle = saved.originalAngle;
          before.style = QString::fromUtf8(saved.originalStyle.c_str());
          textEdited = data.text != before.text;
          const bool valignEdited = data.valign != before.valign;
          const bool attachmentEdited =
              data.halign != before.halign || valignEdited;
          const bool directionEdited = data.drawingDirection != before.drawingDirection ||
                                       data.legacyRtlLayout != before.legacyRtlLayout;
          const bool spacingEdited = data.lineSpacingStyle != before.lineSpacingStyle ||
                                     data.lineSpacingFactor != before.lineSpacingFactor;
          const bool positionEdited = data.insertionPoint != before.insertionPoint;
          angleEdited = data.angle != before.angle;
          const bool widthEdited = data.width != before.width;
          const bool styleEdited = data.style != before.style;
          const bool heightEdited = data.height != before.height;
          const bool layoutEdited = textEdited || attachmentEdited ||
                                    directionEdited || spacingEdited || positionEdited ||
                                    angleEdited || widthEdited || styleEdited ||
                                    heightEdited;
          firstPointEdited = textEdited || attachmentEdited || positionEdited ||
                             angleEdited || heightEdited || styleEdited;
          // The annotation-scale payload and the column layout are opaque
          // here. They go out only next to the untouched text they were
          // read with, and the payload only if the APPID it names is
          // written too; exportReport() says when either stays behind.
          // A copy has no source handle, and may come from another drawing,
          // where the handle of the APPID names something else.
          std::uint32_t annotativeAppHandle = 0;
          bool keepScaleState = writesAttribScaleState && !layoutEdited &&
                                candidate->sourceHandle() != 0;
          if (keepScaleState && !saved.annotativeData.empty() &&
              !resolveDwgWriteAppIdHandle(saved.annotativeAppHandle,
                                          &annotativeAppHandle)) {
            RS_DEBUG->print(RS_Debug::D_WARNING,
                            "RS_FilterDXFRW: ATTRIB annotation scale data "
                            "names APPID 0x%X, which is not written",
                            saved.annotativeAppHandle);
            keepScaleState = false;
          }
          if (!keepScaleState && (!saved.annotativeData.empty() ||
                                  saved.r2018ColumnType != 0))
            ++m_exportAttribScaleDataLeftOut;
          scaleDataWritten = keepScaleState && !saved.annotativeData.empty();
          // RS_MText::setText() takes a leading \A0; \A1; \A2; out of the
          // text and makes it the vertical alignment. A stored text with such
          // a prefix goes out only next to the vertical alignment it was read
          // with; any other stored text keeps its inline codes when only the
          // attachment changes. A text read from a DWG may hold what a line
          // of a DXF cannot: there the text of the drawing goes in its place.
          const bool replayText =
              !textEdited &&
              (m_dwgW != nullptr || fitsDxfLine(saved.text)) &&
              !(valignEdited &&
                hasMTextAlignmentPrefix(
                    toNativeString(QString::fromUtf8(saved.text.c_str()))));
          if (replayText)
            mtext->text = saved.text;
          if (replayText && !attachmentEdited)
            mtext->textgen = saved.textgen;
          if (!directionEdited)
            mtext->alignH = static_cast<DRW_Text::HAlign>(saved.alignH);
          if (!spacingEdited)
            mtext->interlin = saved.interlin;
          // What the source record held besides its layout is replayed as
          // far as it is a value. A handle is not, nor a flag that says one
          // follows: it named an object of the source file, and in the file
          // being written that number is another object or none. The R2018
          // repeats of the placement are written last, from what they
          // repeat (completeEmbeddedMTextForDwg()).
          mtext->m_backgroundFlags = saved.backgroundFlags;
          mtext->m_backgroundScale = saved.backgroundScale;
          mtext->m_backgroundColor = saved.backgroundColor;
          mtext->m_backgroundTrueColor = saved.backgroundTrueColor;
          mtext->m_backgroundTransparency = saved.backgroundTransparency;
          mtext->m_r2018IsNotAnnotative = saved.r2018IsNotAnnotative;
          mtext->m_r2018Version =
              static_cast<std::uint16_t>(saved.r2018Version);
          mtext->m_r2018DefaultFlag = saved.r2018DefaultFlag;
          mtext->m_r2018RectHeight = saved.r2018RectHeight;
          mtext->m_r2018ExtentsHeight = saved.r2018ExtentsHeight;
          mtext->m_r2018ExtentsWidth = saved.r2018ExtentsWidth;
          if (keepScaleState) {
            mtext->m_r2018ColumnType =
                static_cast<std::uint16_t>(saved.r2018ColumnType);
            mtext->m_r2018ColumnCount = saved.r2018ColumnCount;
            mtext->m_r2018ColumnWidth = saved.r2018ColumnWidth;
            mtext->m_r2018ColumnGutter = saved.r2018ColumnGutter;
            mtext->m_r2018ColumnAutoHeight = saved.r2018ColumnAutoHeight;
            mtext->m_r2018ColumnFlowReversed = saved.r2018ColumnFlowReversed;
            mtext->m_r2018ColumnHeights = saved.r2018ColumnHeights;
            mtext->m_r2018AnnotativeData = saved.annotativeData;
            mtext->m_r2018AnnotativeUnknown =
                static_cast<std::uint16_t>(saved.annotativeUnknown);
            mtext->m_r2018AnnotativeAppHandle = annotativeAppHandle;
          }
          mtext->m_r2018ReallyLocked = saved.reallyLocked;
          // A colour-book reference names an AcDbColor object of the source
          // file, and its index field holds no colour: without the reference
          // the MTEXT is ByLayer.
          if (!saved.hasAcDbColorHandle) {
            mtext->color = saved.color;
            mtext->color24 = saved.color24;
          }
          mtext->transparency = saved.transparency;
          mtext->ltypeScale = saved.ltypeScale;
          mtext->lineType = embeddedMTextLineType(saved.lineType);
          mtext->visible = saved.visible;
          mtext->lWeight =
              static_cast<DRW_LW_Conv::lineWidth>(saved.lineWeight);
          mtext->basePoint = saved.basePoint;
          if (positionEdited) {
            mtext->basePoint.x = data.insertionPoint.x;
            mtext->basePoint.y = data.insertionPoint.y;
          }
          mtext->extPoint = saved.extPoint;
          storedXAxis = saved.secPoint;
          if (layoutEdited) {
            mtext->m_r2018ExtentsWidth = source->getUsedTextWidth();
            mtext->m_r2018ExtentsHeight = source->getUsedTextHeight();
          }
        }
        mtext->secPoint =
            mtextXAxis(data.angle, storedXAxis, angleEdited, m_dwgW != nullptr);
        // One marker in one record: the XDATA of an ATTRIB record is the
        // ATTRIB's in DXF, and the embedded MTEXT of a DWG has none.
        setMTextRtlMarker(attrib, rtlLayoutOf(data));
        // The value of the ATTRIB itself. Next to its MTEXT it is the value
        // the file came with, which AutoCAD leaves empty; once the text has
        // changed, a value that was there follows it. Without the MTEXT it is
        // all a reader gets: the text on one line, without codes.
        const QString plain = RS_MText::toPlainLine(data.text);
        const bool keepStored =
            embedsMText ? !textEdited || sidecar.value.empty()
                        : !textEdited && plain.isEmpty();
        // A value read from a DWG may hold what a line of a DXF cannot. The
        // stored value is in the spelling of its file and goes out as it is;
        // the line is a single-line value like that of any ATTRIB, in which
        // a backslash of the text is a backslash and no code. Either is laid
        // out below as the text of one line it stands for.
        QString shownValue = plain;
        if (keepStored && (m_dwgW != nullptr || fitsDxfLine(sidecar.value))) {
          attrib.text = sidecar.value;
          shownValue = toNativeSingleLineString(
              QString::fromUtf8(sidecar.value.c_str()));
        } else {
          attrib.text = toDxfSingleLineString(plain, m_dwgW == nullptr)
                            .toUtf8()
                            .toStdString();
        }
        attrib.height = data.height;
        attrib.style = mtext->style;
        // The MTEXT has neither: they are the ATTRIB's own, as read. Of group
        // 71 only the two flags there are, backward and upside down.
        attrib.widthscale = sidecar.widthFactor;
        attrib.textgen = sidecar.textgen & 6;
        // attrib.text is final here: the first point is laid out from the
        // text it stands for.
        setMultilineAttribPlacement(attrib, *mtext, data, sidecar,
                                    firstPointEdited, shownValue);
        if (m_dwgW != nullptr) {
          // The MTEXT refers to the text style and the layer of its
          // attribute by the handles they have in the file being written.
          mtext->styleH.ref = dwgWriteHandleByName(
              m_dwgWriteTextStyleHandleByName, mtext->style);
          if (const std::uint32_t layer = dwgWriteHandleByName(
                  m_dwgWriteLayerHandleByName, attrib.layer))
            mtext->setDwgLayerHandle(layer);
        }
        if (!embedsMText) {
          attrib.attVersion = 0;
          attrib.m_attributeType = 1;
        } else {
          // DRW_Attrib::encodeDwg() embeds the MTEXT in a multi-line ATTRIB
          // only; type 0 or 1 would be written as a single line without it.
          if (attrib.m_attributeType <= 1)
            attrib.m_attributeType = 2;
          if (m_dwgW != nullptr) {
            // AutoCAD writes class version 0 for a multi-line attribute too.
            attrib.attVersion = 0;
            completeEmbeddedMTextForDwg(
                *mtext,
                scaleDataWritten && !sidecar.mtext.r2018IsNotAnnotative);
          }
          attrib.mtext = std::move(mtext);
        }
      } else {
        const auto *source = static_cast<const RS_Text *>(candidate);
        setSingleLineAttribPlacement(attrib, *source);
        attrib.height = source->getHeight();
        attrib.widthscale = source->getWidthRel();
        attrib.text =
            toDxfSingleLineString(source->getText(), m_dwgW == nullptr)
                .toUtf8()
                .toStdString();
        attrib.style = source->getStyle().toUtf8().toStdString();
        attrib.angle = source->getAngle() * 180.0 / M_PI;
        attrib.textgen =
            textGenerationFlags(source->getTextGeneration(), sidecar.textgen);
      }
      // Of one line or of several: in a DWG the ATTRIB names its text style
      // by the handle of the style's record.
      if (m_dwgW != nullptr) {
        attrib.styleH.ref = dwgWriteHandleByName(
            m_dwgWriteTextStyleHandleByName, attrib.style);
      }
      removeInsertAttribSidecar(attrib);
      in.attlist.push_back(std::make_shared<DRW_Attrib>(std::move(attrib)));
    }
  }
  if (m_dwgW) {
#ifdef DWGSUPPORT
    // Keep the ATTRIB..SEQEND handles taken in prepareDwgEntityHandleMap()
    // next to this INSERT's own handle in an R2000 owner chain. The ATTRIBs
    // have them already (see above).
    const auto childIt = m_dwgWriteInsertChildHandlesByEntity.find(i);
    if (childIt != m_dwgWriteInsertChildHandlesByEntity.end() &&
        childIt->second.size() == in.attlist.size() + 1) {
      for (std::size_t index = 0; index < in.attlist.size(); ++index)
        in.attlist[index]->handle = childIt->second[index];
      in.seqendH.ref = childIt->second.back();
    }
#endif
    if (!m_dwgW->writeInsert(&in)) {
      m_writeFailed = true;
      return;
    }
#ifdef DWGSUPPORT
    // The ATTRIBs are written inside the frame of the INSERT, and no
    // writeEntity() commits them: the identities selected for those with
    // references of their own are final here. They are no entities of a
    // block record, so their source handles are not noted as emitted.
    for (const RS_Entity *text : attributeTexts) {
      const auto selected = m_dwgWriteEntityHandleByEntity.find(text);
      if (selected != m_dwgWriteEntityHandleByEntity.end() &&
          !commitDwgWriteIdentity(DwgWriteSourceKind::Entity,
                                  selected->second)) {
        m_writeFailed = true;
      }
    }
    const DwgWriteReferenceReceipt receipt{DwgWriteSourceKind::Entity,
                                           i->sourceHandle(),
                                           in.handle,
                                           "INSERT.BLOCK_RECORD",
                                           0,
                                           blockTargetKind,
                                           blockSourceHandle,
                                           blockRecordHandle,
                                           true,
                                           2};
    if (!recordDwgWriteReferenceReceipt(receipt))
      m_writeFailed = true;
#endif
    return;
  }
  noteDxfWrite(m_dxfW->writeInsert(&in));
}
