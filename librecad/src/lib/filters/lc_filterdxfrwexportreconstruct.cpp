/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export of imported polyline, mesh, multiline, conversion and underlay sidecars.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

// Parsed view of one polyline's LibreCAD_MLINE XDATA.
struct MLineEntry {
  RS_Entity *entity = nullptr;
  QString mlineId;
  QString styleName;
  std::uint32_t styleHandle = 0;
  double scale = 1.0;
  int justification = 0;
  int elementCount = 0;
  int elementIndex = 0;
  double offset = 0.0;
  int openClosed = 1;
  int markerCount = 0;
  bool isAnchor = false; // i==0 polyline carries baseline + miter
  std::vector<DRW_Coord> baselineVerts;
  std::vector<DRW_Coord> miterDirs;
};

struct MeshSidecarEntry {
  RS_Entity *entity = nullptr;
  QString meshId;
  QString role;
  int elementIndex = -1;
  int elementCount = 0;
  int roleIndex = -1;
  int flags = 0;
  int mCount = 0;
  int nCount = 0;
  int smoothM = 0;
  int smoothN = 0;
  int curveType = 0;
  int stringFieldCount = 0;
  int integerFieldCount = 0;
  int markerCount = 0;
  bool malformedSchema = false;
  std::vector<DRW_Coord> sourceVertices;
};

struct PolyfaceSidecarEntry {
  RS_Entity *entity = nullptr;
  QString polyfaceId;
  int faceIndex = -1;
  int faceCount = 0;
  int flags = 0;
  int vertexCount = 0;
  int originalFaceCount = 0;
  std::array<int, 4> indices{{0, 0, 0, 0}};
  int stringFieldCount = 0;
  int integerFieldCount = 0;
  int markerCount = 0;
  bool malformedSchema = false;
  std::vector<DRW_Coord> sourceVertices;
};

std::vector<RS_Vector> collectPolylineVertices(RS_Polyline *polyline) {
  std::vector<RS_Vector> vertices;
  if (polyline == nullptr)
    return vertices;

  const RS_AtomicEntity *lastAtomic = nullptr;
  for (RS_Entity *sub :
       lc::LC_ContainerTraverser{*polyline, RS2::ResolveNone}.entities()) {
    if (sub == nullptr || !sub->isAtomic())
      continue;
    const auto *atomic = static_cast<const RS_AtomicEntity *>(sub);
    vertices.push_back(atomic->getStartpoint());
    lastAtomic = atomic;
  }
  if (lastAtomic != nullptr && !polyline->isClosed())
    vertices.push_back(lastAtomic->getEndpoint());

  return vertices;
}

bool pointsMatch2D(const RS_Vector &point, const DRW_Coord &coord) {
  return std::abs(point.x - coord.x) <= RS_TOLERANCE &&
         std::abs(point.y - coord.y) <= RS_TOLERANCE;
}

bool hasFiniteDwgCoordinate(const DRW_Coord &coordinate) {
  return std::isfinite(coordinate.x) && std::isfinite(coordinate.y) &&
         std::isfinite(coordinate.z);
}

bool hasFiniteVisibleCoordinate(const RS_Vector &coordinate) {
  return std::isfinite(coordinate.x) && std::isfinite(coordinate.y);
}

bool matchesSidecarPresentation(const RS_Entity *entry,
                                const RS_Entity *anchor) {
  if (entry == nullptr || anchor == nullptr ||
      entry->getLayer(false) != anchor->getLayer(false) ||
      entry->getFlag(RS2::FlagVisible) != anchor->getFlag(RS2::FlagVisible)) {
    return false;
  }

  const RS_Pen entryPen = entry->getPen(false);
  const RS_Pen anchorPen = anchor->getPen(false);
  return entryPen == anchorPen && entryPen.getFlags() == anchorPen.getFlags() &&
         std::abs(entryPen.getAlpha() - anchorPen.getAlpha()) <= RS_TOLERANCE &&
         std::abs(entryPen.dashOffset() - anchorPen.dashOffset()) <=
             RS_TOLERANCE;
}

std::optional<std::vector<RS_Vector>>
collectLinearPolylineVertices(const RS_Entity *entity, bool expectedClosed) {
  if (entity == nullptr || entity->rtti() != RS2::EntityPolyline)
    return std::nullopt;

  const auto *polyline = static_cast<const RS_Polyline *>(entity);
  if (polyline->isClosed() != expectedClosed)
    return std::nullopt;

  std::vector<RS_Vector> vertices;
  const RS_Line *lastLine = nullptr;
  for (RS_Entity *sub :
       lc::LC_ContainerTraverser{*polyline, RS2::ResolveNone}.entities()) {
    if (sub == nullptr || sub->rtti() != RS2::EntityLine)
      return std::nullopt;
    const auto *line = static_cast<const RS_Line *>(sub);
    const RS_Vector start = line->getStartpoint();
    const RS_Vector end = line->getEndpoint();
    if (!hasFiniteVisibleCoordinate(start) || !hasFiniteVisibleCoordinate(end))
      return std::nullopt;
    vertices.push_back(start);
    lastLine = line;
  }
  if (lastLine == nullptr)
    return std::nullopt;

  const RS_Vector lastEndpoint = lastLine->getEndpoint();
  if (expectedClosed) {
    if (vertices.empty() ||
        !pointsMatch2D(lastEndpoint, DRW_Coord{vertices.front().x,
                                               vertices.front().y, 0.0})) {
      return std::nullopt;
    }
  } else {
    vertices.push_back(lastEndpoint);
  }
  return vertices;
}

// duplicateMarker, when non-null, is set only when this entity's extData
// carries a SECOND "LibreCAD_POLYLINE_MESH" marker group -- two groups both
// claiming to be the one mesh sidecar for this entity, with no way to tell
// which is authoritative. That is different from an otherwise-valid group
// followed by an unrelated/unrecognized field (extractMeshSidecar still
// returns nullopt for both): the latter is a legitimate edit that should
// just fall back to writing an ordinary polyline, while the former must not
// be silently resolved by picking one of the two candidates.
std::optional<MeshSidecarEntry>
extractMeshSidecar(RS_Entity *e, bool *duplicateMarker = nullptr) {
  if (!e || !e->hasDrwExtData())
    return std::nullopt;

  MeshSidecarEntry meta;
  meta.entity = e;
  bool inGroup = false;
  int seen1000 = 0;
  int seen1070 = 0;

  for (const auto &sp : e->getDrwExtData()) {
    if (!sp) {
      if (inGroup)
        return std::nullopt;
      continue;
    }
    const int code = sp->code();
    if (code == 1001) {
      const bool wasInGroup = inGroup;
      inGroup = false;
      std::string marker;
      if (readXDataMarker(sp.get(), marker) != XDataReadResult::Valid) {
        if (wasInGroup)
          return std::nullopt;
        continue;
      }
      inGroup = marker == "LibreCAD_POLYLINE_MESH";
      if (inGroup) {
        if (meta.markerCount != 0) {
          if (duplicateMarker != nullptr)
            *duplicateMarker = true;
          return std::nullopt;
        }
        ++meta.markerCount;
      }
      continue;
    }
    if (!inGroup)
      continue;

    switch (code) {
    case 1000: {
      std::string text;
      if (readXDataString(sp.get(), 1000, text) != XDataReadResult::Valid)
        return std::nullopt;
      const QString value = QString::fromStdString(text);
      if (seen1000 == 0)
        meta.meshId = value;
      else if (seen1000 == 1)
        meta.role = value;
      ++seen1000;
      ++meta.stringFieldCount;
      break;
    }
    case 1070: {
      std::int64_t integerValue;
      if (readXDataInteger(sp.get(), 1070, integerValue, false) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(integerValue))
        return std::nullopt;
      const int value = static_cast<int>(integerValue);
      if (seen1070 == 0)
        meta.elementIndex = value;
      else if (seen1070 == 1)
        meta.elementCount = value;
      else if (seen1070 == 2)
        meta.roleIndex = value;
      else if (seen1070 == 3)
        meta.flags = value;
      else if (seen1070 == 4)
        meta.mCount = value;
      else if (seen1070 == 5)
        meta.nCount = value;
      else if (seen1070 == 6)
        meta.smoothM = value;
      else if (seen1070 == 7)
        meta.smoothN = value;
      else if (seen1070 == 8)
        meta.curveType = value;
      ++seen1070;
      ++meta.integerFieldCount;
      break;
    }
    case 1010: {
      DRW_Coord coordinate;
      if (readXDataCoord(sp.get(), 1010, coordinate) != XDataReadResult::Valid)
        return std::nullopt;
      meta.sourceVertices.push_back(coordinate);
      break;
    }
    default:
      return std::nullopt;
    }
  }

  if (meta.markerCount == 0 || meta.meshId.isEmpty())
    return std::nullopt;
  return meta;
}

// See extractMeshSidecar's duplicateMarker comment -- same "two groups, no
// way to pick one" distinction, for the LibreCAD_POLYLINE_PFACE marker.
std::optional<PolyfaceSidecarEntry>
extractPolyfaceSidecar(RS_Entity *e, bool *duplicateMarker = nullptr) {
  if (!e || !e->hasDrwExtData())
    return std::nullopt;

  PolyfaceSidecarEntry meta;
  meta.entity = e;
  bool inGroup = false;
  int seen1070 = 0;

  for (const auto &sp : e->getDrwExtData()) {
    if (!sp) {
      if (inGroup)
        return std::nullopt;
      continue;
    }
    const int code = sp->code();
    if (code == 1001) {
      const bool wasInGroup = inGroup;
      inGroup = false;
      std::string marker;
      if (readXDataMarker(sp.get(), marker) != XDataReadResult::Valid) {
        if (wasInGroup)
          return std::nullopt;
        continue;
      }
      inGroup = marker == "LibreCAD_POLYLINE_PFACE";
      if (inGroup) {
        if (meta.markerCount != 0) {
          if (duplicateMarker != nullptr)
            *duplicateMarker = true;
          return std::nullopt;
        }
        ++meta.markerCount;
      }
      continue;
    }
    if (!inGroup)
      continue;

    switch (code) {
    case 1000: {
      std::string text;
      if (readXDataString(sp.get(), 1000, text) != XDataReadResult::Valid)
        return std::nullopt;
      if (meta.polyfaceId.isEmpty())
        meta.polyfaceId = QString::fromStdString(text);
      ++meta.stringFieldCount;
      break;
    }
    case 1070: {
      std::int64_t integerValue;
      if (readXDataInteger(sp.get(), 1070, integerValue, false) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(integerValue))
        return std::nullopt;
      const int value = static_cast<int>(integerValue);
      if (seen1070 == 0)
        meta.faceIndex = value;
      else if (seen1070 == 1)
        meta.faceCount = value;
      else if (seen1070 == 2)
        meta.flags = value;
      else if (seen1070 == 3)
        meta.vertexCount = value;
      else if (seen1070 == 4)
        meta.originalFaceCount = value;
      else if (seen1070 >= 5 && seen1070 < 9)
        meta.indices[seen1070 - 5] = value;
      ++seen1070;
      ++meta.integerFieldCount;
      break;
    }
    case 1010: {
      DRW_Coord coordinate;
      if (readXDataCoord(sp.get(), 1010, coordinate) != XDataReadResult::Valid)
        return std::nullopt;
      meta.sourceVertices.push_back(coordinate);
      break;
    }
    default:
      return std::nullopt;
    }
  }

  if (meta.markerCount == 0 || meta.polyfaceId.isEmpty())
    return std::nullopt;
  return meta;
}

struct MeshSidecarDescriptor {
  const MeshSidecarEntry *anchor = nullptr;
  std::vector<const MeshSidecarEntry *> members;
  std::size_t sourceVertexCount = 0;
};

struct PolyfaceSidecarDescriptor {
  const PolyfaceSidecarEntry *anchor = nullptr;
  std::vector<const PolyfaceSidecarEntry *> members;
  std::size_t sourceVertexCount = 0;
  std::size_t compoundVertexCount = 0;
};

bool checkedMeshSidecarCounts(int mCount, int nCount, std::size_t &elementCount,
                              std::size_t &vertexCount) {
  if (mCount <= 0 || nCount <= 0)
    return false;

  std::uint64_t elements = 0;
  std::uint64_t vertices = 0;
  if (!dwgSafety::add(static_cast<std::uint64_t>(mCount),
                      static_cast<std::uint64_t>(nCount), elements) ||
      !dwgSafety::multiply(static_cast<std::uint64_t>(mCount),
                           static_cast<std::uint64_t>(nCount), vertices) ||
      elements > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
      vertices > dwgSafety::MaxOwnedObjectCount ||
      elements > std::numeric_limits<std::size_t>::max() ||
      vertices > std::numeric_limits<std::size_t>::max()) {
    return false;
  }
  elementCount = static_cast<std::size_t>(elements);
  vertexCount = static_cast<std::size_t>(vertices);
  return true;
}

bool matchesSidecarSourceCoordinates(
    const std::vector<DRW_Coord> &coordinates) {
  return std::all_of(coordinates.cbegin(), coordinates.cend(),
                     [](const DRW_Coord &coordinate) {
                       return hasFiniteDwgCoordinate(coordinate);
                     });
}

std::optional<MeshSidecarDescriptor>
makeMeshSidecarDescriptor(const std::vector<MeshSidecarEntry> &entries) {
  if (entries.empty())
    return std::nullopt;

  const MeshSidecarEntry *anchor = nullptr;
  for (const MeshSidecarEntry &entry : entries) {
    if (!entry.sourceVertices.empty()) {
      if (anchor != nullptr)
        return std::nullopt;
      anchor = &entry;
    }
  }
  if (anchor == nullptr || anchor->entity == nullptr ||
      anchor->markerCount != 1 || anchor->malformedSchema ||
      anchor->stringFieldCount != 2 || anchor->integerFieldCount != 9 ||
      anchor->role != QStringLiteral("row") || anchor->elementIndex != 0 ||
      anchor->roleIndex != 0 || (anchor->flags & 0x10) == 0 ||
      anchor->curveType != 0) {
    return std::nullopt;
  }

  std::size_t expectedElementCount = 0;
  std::size_t expectedVertexCount = 0;
  if (!checkedMeshSidecarCounts(anchor->mCount, anchor->nCount,
                                expectedElementCount, expectedVertexCount) ||
      anchor->elementCount != static_cast<int>(expectedElementCount) ||
      entries.size() != expectedElementCount ||
      anchor->sourceVertices.size() != expectedVertexCount ||
      !matchesSidecarSourceCoordinates(anchor->sourceVertices)) {
    return std::nullopt;
  }

  MeshSidecarDescriptor descriptor;
  descriptor.anchor = anchor;
  descriptor.sourceVertexCount = expectedVertexCount;
  descriptor.members.resize(expectedElementCount, nullptr);
  std::vector<bool> seenRows(static_cast<std::size_t>(anchor->mCount), false);
  std::vector<bool> seenColumns(static_cast<std::size_t>(anchor->nCount),
                                false);
  const bool rowsClosed = (anchor->flags & 0x20) != 0;
  const bool columnsClosed = (anchor->flags & 0x1) != 0;

  for (const MeshSidecarEntry &entry : entries) {
    if (entry.entity == nullptr || entry.markerCount != 1 ||
        entry.malformedSchema || entry.stringFieldCount != 2 ||
        entry.integerFieldCount != 9 || entry.meshId != anchor->meshId ||
        entry.flags != anchor->flags || entry.mCount != anchor->mCount ||
        entry.nCount != anchor->nCount || entry.smoothM != anchor->smoothM ||
        entry.smoothN != anchor->smoothN ||
        entry.curveType != anchor->curveType ||
        entry.elementCount != anchor->elementCount || entry.elementIndex < 0 ||
        static_cast<std::size_t>(entry.elementIndex) >= expectedElementCount ||
        (!entry.sourceVertices.empty() && &entry != anchor) ||
        !matchesSidecarPresentation(entry.entity, anchor->entity)) {
      return std::nullopt;
    }

    const bool isRow = entry.role == QStringLiteral("row");
    const bool isColumn = entry.role == QStringLiteral("column");
    if (isRow) {
      if (entry.roleIndex < 0 || entry.roleIndex >= anchor->mCount ||
          entry.elementIndex != entry.roleIndex ||
          seenRows[static_cast<std::size_t>(entry.roleIndex)]) {
        return std::nullopt;
      }
      const auto visible =
          collectLinearPolylineVertices(entry.entity, rowsClosed);
      if (!visible ||
          visible->size() != static_cast<std::size_t>(anchor->nCount))
        return std::nullopt;
      for (int column = 0; column < anchor->nCount; ++column) {
        const std::size_t sourceIndex =
            static_cast<std::size_t>(entry.roleIndex) * anchor->nCount + column;
        if (!pointsMatch2D(visible->at(static_cast<std::size_t>(column)),
                           anchor->sourceVertices[sourceIndex])) {
          return std::nullopt;
        }
      }
      seenRows[static_cast<std::size_t>(entry.roleIndex)] = true;
    } else if (isColumn) {
      if (entry.roleIndex < 0 || entry.roleIndex >= anchor->nCount ||
          entry.elementIndex != anchor->mCount + entry.roleIndex ||
          seenColumns[static_cast<std::size_t>(entry.roleIndex)]) {
        return std::nullopt;
      }
      const auto visible =
          collectLinearPolylineVertices(entry.entity, columnsClosed);
      if (!visible ||
          visible->size() != static_cast<std::size_t>(anchor->mCount))
        return std::nullopt;
      for (int row = 0; row < anchor->mCount; ++row) {
        const std::size_t sourceIndex =
            static_cast<std::size_t>(row) * anchor->nCount + entry.roleIndex;
        if (!pointsMatch2D(visible->at(static_cast<std::size_t>(row)),
                           anchor->sourceVertices[sourceIndex])) {
          return std::nullopt;
        }
      }
      seenColumns[static_cast<std::size_t>(entry.roleIndex)] = true;
    } else {
      return std::nullopt;
    }

    const std::size_t elementIndex =
        static_cast<std::size_t>(entry.elementIndex);
    if (descriptor.members[elementIndex] != nullptr)
      return std::nullopt;
    descriptor.members[elementIndex] = &entry;
  }

  if (std::any_of(
          descriptor.members.cbegin(), descriptor.members.cend(),
          [](const MeshSidecarEntry *entry) { return entry == nullptr; }) ||
      std::any_of(seenRows.cbegin(), seenRows.cend(),
                  [](bool seen) { return !seen; }) ||
      std::any_of(seenColumns.cbegin(), seenColumns.cend(),
                  [](bool seen) { return !seen; })) {
    return std::nullopt;
  }
  return descriptor;
}

std::optional<PolyfaceSidecarDescriptor> makePolyfaceSidecarDescriptor(
    const std::vector<PolyfaceSidecarEntry> &entries) {
  if (entries.empty())
    return std::nullopt;

  const PolyfaceSidecarEntry *anchor = nullptr;
  for (const PolyfaceSidecarEntry &entry : entries) {
    if (!entry.sourceVertices.empty()) {
      if (anchor != nullptr)
        return std::nullopt;
      anchor = &entry;
    }
  }
  if (anchor == nullptr || anchor->entity == nullptr ||
      anchor->markerCount != 1 || anchor->malformedSchema ||
      anchor->stringFieldCount != 1 || anchor->integerFieldCount != 9 ||
      anchor->faceIndex != 0 || anchor->vertexCount <= 0 ||
      anchor->faceCount <= 0 || (anchor->flags & 0x40) == 0 ||
      anchor->faceCount != anchor->originalFaceCount) {
    return std::nullopt;
  }

  const std::size_t sourceVertexCount =
      static_cast<std::size_t>(anchor->vertexCount);
  const std::size_t faceCount = static_cast<std::size_t>(anchor->faceCount);
  if (sourceVertexCount > dwgSafety::MaxOwnedObjectCount ||
      faceCount > dwgSafety::MaxOwnedObjectCount - sourceVertexCount ||
      entries.size() != faceCount ||
      anchor->sourceVertices.size() != sourceVertexCount ||
      !matchesSidecarSourceCoordinates(anchor->sourceVertices)) {
    return std::nullopt;
  }

  PolyfaceSidecarDescriptor descriptor;
  descriptor.anchor = anchor;
  descriptor.sourceVertexCount = sourceVertexCount;
  descriptor.compoundVertexCount = sourceVertexCount + faceCount;
  descriptor.members.resize(faceCount, nullptr);

  for (const PolyfaceSidecarEntry &entry : entries) {
    if (entry.entity == nullptr || entry.markerCount != 1 ||
        entry.malformedSchema || entry.stringFieldCount != 1 ||
        entry.integerFieldCount != 9 ||
        entry.polyfaceId != anchor->polyfaceId ||
        entry.flags != anchor->flags ||
        entry.vertexCount != anchor->vertexCount ||
        entry.faceCount != anchor->faceCount ||
        entry.originalFaceCount != anchor->originalFaceCount ||
        entry.faceIndex < 0 ||
        static_cast<std::size_t>(entry.faceIndex) >= faceCount ||
        (!entry.sourceVertices.empty() && &entry != anchor) ||
        !matchesSidecarPresentation(entry.entity, anchor->entity)) {
      return std::nullopt;
    }

    const int expectedPoints = entry.indices[3] == 0 ? 3 : 4;
    const auto visible = collectLinearPolylineVertices(entry.entity, true);
    if (!visible || visible->size() != static_cast<std::size_t>(expectedPoints))
      return std::nullopt;
    for (int index = 0; index < expectedPoints; ++index) {
      const std::int64_t signedIndex = entry.indices[index];
      const std::int64_t vertexIndex =
          signedIndex < 0 ? -signedIndex : signedIndex;
      if (signedIndex == 0 || vertexIndex > anchor->vertexCount ||
          !pointsMatch2D(visible->at(static_cast<std::size_t>(index)),
                         anchor->sourceVertices[static_cast<std::size_t>(
                             vertexIndex - 1)])) {
        return std::nullopt;
      }
    }

    const std::size_t faceIndex = static_cast<std::size_t>(entry.faceIndex);
    if (descriptor.members[faceIndex] != nullptr)
      return std::nullopt;
    descriptor.members[faceIndex] = &entry;
  }

  if (std::any_of(
          descriptor.members.cbegin(), descriptor.members.cend(),
          [](const PolyfaceSidecarEntry *entry) { return entry == nullptr; })) {
    return std::nullopt;
  }
  return descriptor;
}

// Walk the entity's drwExtData (XDATA stream) and extract LibreCAD_MLINE
// metadata. Returns nullopt if the marker isn't present. The XDATA layout
// matches RS_FilterDXFRW::addMLine's emission schema.
std::optional<MLineEntry> extractMLineMeta(RS_Entity *e) {
  if (!e || !e->hasDrwExtData())
    return std::nullopt;
  const auto &ext = e->getDrwExtData();
  bool inGroup = false;
  MLineEntry m;
  int seen1000 = 0; // 0 = mlineId, 1 = styleName
  int seen1040 = 0; // 0 = scale, 1 = offset
  int seen1070 = 0; // 0 = just, 1 = N, 2 = i, 3 = flags
  for (const auto &sp : ext) {
    if (!sp) {
      if (inGroup)
        return std::nullopt;
      continue;
    }
    const int code = sp->code();
    if (code == 1001) {
      const bool wasInGroup = inGroup;
      std::string marker;
      if (readXDataMarker(sp.get(), marker) != XDataReadResult::Valid) {
        if (wasInGroup)
          return std::nullopt;
        inGroup = false;
        continue;
      }
      inGroup = marker == "LibreCAD_MLINE";
      if (inGroup && ++m.markerCount > 1)
        return std::nullopt;
      continue;
    }
    if (!inGroup)
      continue;
    switch (code) {
    case 1000: {
      std::string text;
      if (readXDataString(sp.get(), 1000, text) != XDataReadResult::Valid)
        return std::nullopt;
      QString s = QString::fromStdString(text);
      if (seen1000 == 0)
        m.mlineId = s;
      else if (seen1000 == 1)
        m.styleName = s;
      ++seen1000;
      break;
    }
    case 1040: {
      if (sp->type() != DRW_Variant::DOUBLE || !std::isfinite(sp->d_val()))
        return std::nullopt;
      const double d = sp->d_val();
      if (seen1040 == 0)
        m.scale = d;
      else if (seen1040 == 1)
        m.offset = d;
      ++seen1040;
      break;
    }
    case 1070: {
      if (sp->type() != DRW_Variant::INTEGER)
        return std::nullopt;
      const int v = static_cast<int>(sp->i_val());
      if (seen1070 == 0)
        m.justification = v;
      else if (seen1070 == 1)
        m.elementCount = v;
      else if (seen1070 == 2)
        m.elementIndex = v;
      else if (seen1070 == 3)
        m.openClosed = v;
      ++seen1070;
      break;
    }
    case 1071: {
      std::int64_t value;
      if (readXDataInteger(sp.get(), 1071, value) != XDataReadResult::Valid ||
          value < 0 ||
          static_cast<std::uint64_t>(value) >
              std::numeric_limits<std::uint32_t>::max())
        return std::nullopt;
      m.styleHandle = static_cast<std::uint32_t>(value);
      break;
    }
    case 1011: {
      // Anchor-only baseline vertex
      DRW_Coord coordinate;
      if (readXDataCoord(sp.get(), 1011, coordinate) != XDataReadResult::Valid)
        return std::nullopt;
      m.baselineVerts.push_back(coordinate);
      m.isAnchor = true;
      break;
    }
    case 1013: {
      DRW_Coord coordinate;
      if (readXDataCoord(sp.get(), 1013, coordinate) != XDataReadResult::Valid)
        return std::nullopt;
      m.miterDirs.push_back(coordinate);
      break;
    }
    default:
      break;
    }
  }
  if (m.mlineId.isEmpty() || m.elementCount == 0)
    return std::nullopt;
  m.entity = e;
  return m;
}

struct MLineSidecarDescriptor {
  const MLineEntry *anchor = nullptr;
  std::vector<const MLineEntry *> members;
};

bool matchesMLineSidecarGeometry(const MLineEntry &entry,
                                 const MLineEntry &anchor) {
  if (entry.entity == nullptr || anchor.baselineVerts.empty() ||
      anchor.baselineVerts.size() != anchor.miterDirs.size()) {
    return false;
  }

  auto *polyline = static_cast<RS_Polyline *>(entry.entity);
  const bool closed = (anchor.openClosed & 0x1) != 0;
  if (polyline->isClosed() != closed)
    return false;
  const std::vector<RS_Vector> visible = collectPolylineVertices(polyline);
  if (visible.size() != anchor.baselineVerts.size())
    return false;

  for (std::size_t i = 0; i < visible.size(); ++i) {
    const DRW_Coord &base = anchor.baselineVerts[i];
    const DRW_Coord &miter = anchor.miterDirs[i];
    if (!hasFiniteDwgCoordinate(base) || !hasFiniteDwgCoordinate(miter))
      return false;
    const double length = std::hypot(miter.x, miter.y);
    if (!std::isfinite(length))
      return false;
    RS_Vector expected{base.x, base.y};
    if (length > RS_TOLERANCE) {
      expected.x += miter.x / length * entry.offset;
      expected.y += miter.y / length * entry.offset;
    }
    if (!pointsMatch2D(visible[i], DRW_Coord{expected.x, expected.y, 0.0}))
      return false;
  }
  return true;
}

std::optional<MLineSidecarDescriptor>
makeMLineSidecarDescriptor(std::vector<MLineEntry> &entries) {
  if (entries.empty())
    return std::nullopt;

  const int elementCount = entries.front().elementCount;
  if (elementCount <= 0 ||
      elementCount > std::numeric_limits<std::uint8_t>::max() ||
      static_cast<int>(entries.size()) != elementCount) {
    return std::nullopt;
  }

  std::sort(entries.begin(), entries.end(),
            [](const MLineEntry &lhs, const MLineEntry &rhs) {
              return lhs.elementIndex < rhs.elementIndex;
            });
  const MLineEntry &anchor = entries.front();
  if (anchor.markerCount != 1 || anchor.elementIndex != 0 || !anchor.isAnchor ||
      anchor.baselineVerts.empty() ||
      anchor.baselineVerts.size() != anchor.miterDirs.size() ||
      anchor.baselineVerts.size() > std::numeric_limits<std::uint16_t>::max()) {
    return std::nullopt;
  }

  MLineSidecarDescriptor descriptor;
  descriptor.anchor = &anchor;
  descriptor.members.reserve(entries.size());
  for (int index = 0; index < elementCount; ++index) {
    const MLineEntry &entry = entries[static_cast<std::size_t>(index)];
    if (entry.entity == nullptr || entry.markerCount != 1 ||
        entry.elementIndex != index || entry.elementCount != elementCount ||
        entry.styleName != anchor.styleName ||
        entry.styleHandle != anchor.styleHandle ||
        entry.justification != anchor.justification ||
        entry.openClosed != anchor.openClosed || entry.justification < 0 ||
        entry.justification > 2 || entry.openClosed < 0 ||
        entry.openClosed > std::numeric_limits<std::uint8_t>::max() ||
        !std::isfinite(entry.scale) || !std::isfinite(entry.offset) ||
        std::abs(entry.scale - anchor.scale) > RS_TOLERANCE ||
        (index != 0 &&
         (!entry.baselineVerts.empty() || !entry.miterDirs.empty())) ||
        !matchesMLineSidecarGeometry(entry, anchor)) {
      return std::nullopt;
    }
    descriptor.members.push_back(&entry);
  }
  return descriptor;
}

// Find a single F2 type-fidelity sidecar on an RS entity's XDATA, if present.
// The marker codes match those written by appendTypeSidecar() at read time.
std::optional<TypedConversionSidecar>
extractTypedConversionSidecar(RS_Entity *e) {
  return parseTypedConversionSidecar(e);
}

} // namespace

void RS_FilterDXFRW::reconstructPolylineSidecars(
    RS_EntityContainer *container, std::set<RS_Entity *> &consumed) {
  if (container == nullptr)
    return;

  std::map<QString, std::vector<MeshSidecarEntry>> meshGroups;
  std::map<QString, std::vector<PolyfaceSidecarEntry>> polyfaceGroups;

  for (RS_Entity *entity :
       lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
    if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
        consumed.find(entity) != consumed.end() ||
        entity->rtti() != RS2::EntityPolyline) {
      continue;
    }
    bool duplicateMeshMarker = false;
    if (auto meshMeta = extractMeshSidecar(entity, &duplicateMeshMarker)) {
      meshGroups[meshMeta->meshId].push_back(std::move(*meshMeta));
      continue;
    }
    if (duplicateMeshMarker) {
      // Two groups both claim to be this entity's one mesh sidecar, with no
      // way to tell which is authoritative -- refuse rather than silently
      // re-emitting the entity as an ordinary polyline and picking one.
      m_writeFailed = true;
      return;
    }
    bool duplicatePolyfaceMarker = false;
    if (auto polyfaceMeta =
            extractPolyfaceSidecar(entity, &duplicatePolyfaceMarker)) {
      polyfaceGroups[polyfaceMeta->polyfaceId].push_back(
          std::move(*polyfaceMeta));
      continue;
    }
    if (duplicatePolyfaceMarker) {
      m_writeFailed = true;
      return;
    }
  }

  const auto writeDwgPolylineSidecar =
      [this](const RS_Entity *anchor, const auto &entries,
             DRW_Polyline &polyline, std::size_t expectedVertexListSize,
             int expectedVertexCount, int expectedFaceCount) {
        // The descriptor is the source of truth for both the physical child
        // sequence and the POLYLINE semantic counts. Refuse before opening a
        // writer transaction if the emitter ever drifts from that contract.
        if (polyline.vertlist.size() != expectedVertexListSize ||
            polyline.vertexcount != expectedVertexCount ||
            polyline.facecount != expectedFaceCount) {
          return false;
        }
        const auto identityCheckpoint = checkpointDwgWriteIdentity();
        const auto rollback = [&]() {
          (void)m_dwgW->rollbackLastDwgObjectWrite(false);
          restoreDwgWriteIdentity(identityCheckpoint);
          for (const auto *entry : entries)
            rollbackDwgEntityWrite(entry->entity);
          m_writeFailed = true;
        };
        const bool failedBefore = m_writeFailed;
        if (!m_dwgW->writePolyline(&polyline) || failedBefore ||
            m_writeFailed) {
          rollback();
          return false;
        }
        if (!commitDwgPolylineCompound(anchor)) {
          rollback();
          return false;
        }
        for (const auto *entry : entries) {
          if (entry->entity != anchor)
            rollbackDwgEntityWrite(entry->entity);
        }
        return true;
      };

  for (auto &[meshId, entries] : meshGroups) {
    (void)meshId;
    const auto descriptor = makeMeshSidecarDescriptor(entries);
    if (!descriptor)
      continue;
    const MeshSidecarEntry *anchor = descriptor->anchor;

    DRW_Polyline polyline;
    polyline.flags = anchor->flags | 0x10;
    polyline.vertexcount = anchor->mCount;
    polyline.facecount = anchor->nCount;
    polyline.smoothM = anchor->smoothM;
    polyline.smoothN = anchor->smoothN;
    polyline.curvetype = anchor->curveType;
    getEntityAttributes(&polyline, anchor->entity);
    for (const DRW_Coord &coord : anchor->sourceVertices) {
      DRW_Vertex vertex(coord.x, coord.y, coord.z, 0.0);
      vertex.setDwgSubtype(DRW_Vertex::DwgSubtype::Mesh);
      polyline.addVertex(vertex);
    }

    const bool emitted =
        m_dwgW != nullptr
            ? writeDwgPolylineSidecar(anchor->entity, descriptor->members,
                                      polyline, descriptor->sourceVertexCount,
                                      anchor->mCount, anchor->nCount)
            : m_dxfW != nullptr &&
                  noteDxfWrite(m_dxfW->writePolyline(&polyline));
    if (!emitted) {
      if (m_dwgW != nullptr)
        return;
      continue;
    }
    for (const auto *entry : descriptor->members)
      consumed.insert(entry->entity);
  }

  for (auto &[polyfaceId, entries] : polyfaceGroups) {
    (void)polyfaceId;
    const auto descriptor = makePolyfaceSidecarDescriptor(entries);
    if (!descriptor)
      continue;
    const PolyfaceSidecarEntry *anchor = descriptor->anchor;

    DRW_Polyline polyline;
    polyline.flags = anchor->flags | 0x40;
    polyline.vertexcount = anchor->vertexCount;
    polyline.facecount = anchor->faceCount;
    getEntityAttributes(&polyline, anchor->entity);

    for (const DRW_Coord &coord : anchor->sourceVertices) {
      DRW_Vertex vertex(coord.x, coord.y, coord.z, 0.0);
      vertex.flags = 0x40 | 0x80;
      vertex.setDwgSubtype(DRW_Vertex::DwgSubtype::Polyface);
      polyline.addVertex(vertex);
    }
    for (const auto *entry : descriptor->members) {
      DRW_Vertex face;
      face.flags = 0x80;
      face.vindex1 = entry->indices[0];
      face.vindex2 = entry->indices[1];
      face.vindex3 = entry->indices[2];
      face.vindex4 = entry->indices[3];
      face.setDwgSubtype(DRW_Vertex::DwgSubtype::PolyfaceFace);
      polyline.addVertex(face);
    }

    const bool emitted =
        m_dwgW != nullptr
            ? writeDwgPolylineSidecar(anchor->entity, descriptor->members,
                                      polyline, descriptor->compoundVertexCount,
                                      anchor->vertexCount, anchor->faceCount)
            : m_dxfW != nullptr &&
                  noteDxfWrite(m_dxfW->writePolyline(&polyline));
    if (!emitted) {
      if (m_dwgW != nullptr)
        return;
      continue;
    }
    for (const auto *entry : descriptor->members)
      consumed.insert(entry->entity);
  }
}

void RS_FilterDXFRW::reconstructMLines(RS_EntityContainer *container,
                                       std::set<RS_Entity *> &consumed) {
  if (!container)
    return;

  // First pass: collect all polylines carrying the MLINE marker.
  std::map<QString, std::vector<MLineEntry>> groups;
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
    if (e->getFlag(RS2::FlagDeleted))
      continue;
    if (e->rtti() != RS2::EntityPolyline)
      continue;
    auto m = extractMLineMeta(e);
    if (!m)
      continue;
    groups[m->mlineId].push_back(std::move(*m));
  }

  // Second pass: reconstruct + emit each complete group.
  for (auto &[mlineId, entries] : groups) {
    (void)mlineId;
    if (entries.empty())
      continue;
    const auto descriptor = makeMLineSidecarDescriptor(entries);
    if (!descriptor) {
      // Incomplete or edited groups retain their visible fallback geometry.
      continue;
    }
    const MLineEntry *anchor = descriptor->anchor;
    const int N = static_cast<int>(descriptor->members.size());

    // Build DRW_MLine from anchor metadata + baseline vertices.
    DRW_MLine ml;
    getEntityAttributes(&ml, anchor->entity);
    ml.styleName = anchor->styleName.toStdString();
    std::uint32_t styleSourceHandle = anchor->styleHandle;
    if (anchor->styleHandle != 0) {
      ml.styleHandle = styleSourceHandle;
    } else if (m_dwgW && m_graphic != nullptr) {
      const auto &metadata = m_graphic->dwgAdvancedMetadata();
      for (const auto &record : metadata.mlineStyles()) {
        if (record.handle == 0 ||
            record.replayState !=
                LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
          continue;
        if (QString::compare(QString::fromUtf8(record.name.c_str()),
                             anchor->styleName, Qt::CaseInsensitive) == 0) {
          styleSourceHandle = record.handle;
          ml.styleHandle = styleSourceHandle;
          break;
        }
      }
    }
    std::uint32_t styleOutputHandle = styleSourceHandle;
    if (m_dwgW != nullptr && styleSourceHandle != 0) {
      const DwgWriteReferenceStatus status =
          resolveDwgWriteObjectHandle(styleSourceHandle, &styleOutputHandle);
      const bool resolved = status == DwgWriteReferenceStatus::Resolved ||
                            status == DwgWriteReferenceStatus::Reserved ||
                            status == DwgWriteReferenceStatus::Selected ||
                            status == DwgWriteReferenceStatus::Committed;
      if (!resolved || styleOutputHandle == 0)
        continue;
      ml.styleHandle = styleOutputHandle;
    }
    ml.scale = anchor->scale;
    ml.justification = static_cast<std::uint8_t>(anchor->justification);
    ml.openClosed = anchor->openClosed;
    ml.numLines = static_cast<std::uint8_t>(N);
    ml.numVerts = static_cast<std::uint16_t>(anchor->baselineVerts.size());
    if (!anchor->baselineVerts.empty()) {
      ml.basePoint = anchor->baselineVerts.front();
    }
    ml.layer = anchor->entity->getLayer()
                   ? anchor->entity->getLayer()->getName().toStdString()
                   : std::string{"0"};
    const size_t V = anchor->baselineVerts.size();
    const size_t M = anchor->miterDirs.size();
    ml.vertlist.reserve(V);
    for (size_t i = 0; i < V; ++i) {
      DRW_MLineVertex v;
      v.position = anchor->baselineVerts[i];
      if (i < M)
        v.miterDir = anchor->miterDirs[i];
      // Default segment params: a single zero parameter per element
      // (sufficient for a continuous unbroken multiline).
      v.segParms.assign(N, std::vector<double>{0.0});
      v.areaFillParms.assign(N, std::vector<double>{});
      ml.vertlist.push_back(std::move(v));
    }

    bool emitted = false;
    if (m_dwgW) {
      const auto identityCheckpoint = checkpointDwgWriteIdentity();
      const std::uint64_t transaction =
          m_dwgW->beginDwgWriteTransaction(false, false, false);
      const auto rollback = [&]() {
        if (transaction != 0)
          (void)m_dwgW->rollbackDwgWriteTransaction(transaction);
        restoreDwgWriteIdentity(identityCheckpoint);
        for (const MLineEntry *member : descriptor->members)
          rollbackDwgEntityWrite(member->entity);
        m_writeFailed = true;
      };
      if (transaction == 0 || !m_dwgW->writeMLine(&ml) || m_writeFailed) {
        rollback();
      } else {
        const std::uint32_t outputHandle =
            m_dwgW->getLastSuccessfulEntityHandle();
        const DwgWriteReferenceReceipt styleReceipt{
            DwgWriteSourceKind::Entity,
            anchor->entity->sourceHandle(),
            outputHandle,
            "MLINE.STYLE",
            0,
            DwgWriteSourceKind::Object,
            styleSourceHandle,
            styleOutputHandle,
            true,
            DRW::DwgHardPointer};
        const bool committed =
            outputHandle != 0 && recordDwgEntityFrame(outputHandle) &&
            (anchor->entity->sourceHandle() == 0
                 ? commitDwgGeneratedEntityWrite(outputHandle)
                 : commitDwgEntityWrite(anchor->entity)) &&
            (styleSourceHandle == 0 ||
             recordDwgWriteReferenceReceipt(styleReceipt)) &&
            m_dwgW->commitDwgWriteTransaction(transaction);
        if (!committed) {
          rollback();
        } else {
          for (const MLineEntry *member : descriptor->members) {
            if (member != anchor)
              rollbackDwgEntityWrite(member->entity);
          }
          emitted = true;
        }
      }
    } else if (m_dxfW) {
      // dxfRW::writeMLine() returns true for "left out" (MLINE has no R12
      // record) the same as for "written": that would mark the member
      // polylines consumed below and drop them, instead of falling back to
      // writing them as plain entities. Take that fallback here instead.
      emitted =
          m_dxfW->getVersion() > DRW::AC1009 && noteDxfWrite(m_dxfW->writeMLine(&ml));
    }

    if (!emitted) {
      if (m_dwgW != nullptr)
        return;
      continue;
    }
    for (const MLineEntry *member : descriptor->members)
      consumed.insert(member->entity);
  }
}

void RS_FilterDXFRW::reconstructTypedConversions(
    RS_EntityContainer *container, std::set<RS_Entity *> &consumed) {
  if (!container)
    return;

  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
    if (e->getFlag(RS2::FlagDeleted))
      continue;
    if (consumed.find(e) != consumed.end())
      continue;
    auto meta = extractTypedConversionSidecar(e);
    if (!meta) {
      if (hasDwgTypedConversionSidecar(e))
        m_writeFailed = true;
      continue;
    }

    // Build the native DRW entity with full geometry. Attributes (layer,
    // color, linetype, ...) come from getEntityAttributes(); afterwards the
    // F2 sidecar markers are stripped so the rebuilt native type does not
    // carry them back out as XDATA.
    auto emitNative = [&](DRW_Entity *drw) {
      getEntityAttributes(drw, e);
      // Drop the F2 sidecar groups from the re-emitted XDATA so the rebuilt
      // native type does not carry the marker back out.
      std::vector<std::shared_ptr<DRW_Variant>> filtered;
      bool inGroup = false;
      for (const auto &v : drw->extData) {
        if (v && v->code() == 1001) {
          std::string app;
          inGroup =
              readXDataString(v.get(), 1001, app) == XDataReadResult::Valid &&
              (app == kPointExtrusionMarker || app == kLineExtrusionMarker ||
               app == kCircleOcsMarker || app == kArcOcsMarker ||
               app == k3DLineMarker || app == kRayMarker ||
               app == kXlineMarker || app == kTraceMarker ||
               app == kSolidMarker || app == k3dFaceMarker);
          if (inGroup)
            continue;
        }
        if (inGroup)
          continue;
        filtered.push_back(v);
      }
      drw->extData = std::move(filtered);
    };
    const auto writeDwgTyped = [this, e](const auto &write) {
      if (m_dwgW == nullptr)
        return false;

      const auto identityCheckpoint = checkpointDwgWriteIdentity();
      const std::uint64_t transaction =
          m_dwgW->beginDwgWriteTransaction(false, false, false);
      if (transaction == 0) {
        m_writeFailed = true;
        return false;
      }
      const auto rollback = [&]() {
        (void)m_dwgW->rollbackDwgWriteTransaction(transaction);
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
      };

      const bool failedBefore = m_writeFailed;
      if (!write() || failedBefore || m_writeFailed) {
        rollback();
        return false;
      }

      const std::uint32_t outputHandle =
          m_dwgW->getLastSuccessfulEntityHandle();
      if (!recordDwgEntityFrame(outputHandle)) {
        rollback();
        return false;
      }
      const bool committed = e->sourceHandle() == 0
                                 ? commitDwgGeneratedEntityWrite(outputHandle)
                                 : commitDwgEntityWrite(e);
      if (!committed || !m_dwgW->commitDwgWriteTransaction(transaction)) {
        rollback();
        return false;
      }
      return true;
    };

    if (meta->marker == kPointExtrusionMarker) {
      auto *source = static_cast<RS_Point *>(e);
      DRW_Point point;
      point.basePoint = meta->coords[0];
      point.basePoint.x = source->getStartpoint().x;
      point.basePoint.y = source->getStartpoint().y;
      point.extPoint = meta->coords[1];
      point.thickness = meta->thickness;
      point.xAxisAngle = meta->pointXAxisAngle;
      emitNative(&point);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&point, this] { return m_dwgW->writePoint(&point); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writePoint(&point));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == k3DLineMarker) {
      auto *source = static_cast<RS_Line *>(e);
      DRW_3DLine line;
      line.basePoint = meta->coords[0];
      line.secPoint = meta->coords[1];
      line.basePoint.x = source->getStartpoint().x;
      line.basePoint.y = source->getStartpoint().y;
      line.secPoint.x = source->getEndpoint().x;
      line.secPoint.y = source->getEndpoint().y;
      line.extPoint = meta->coords[2];
      line.thickness = meta->thickness;
      emitNative(&line);
      // dxfRW::write3DLine() returns true for "left out" (no 3DLINE record
      // below R2000) the same as for "written": that would consume the
      // source RS_Line below and drop it, instead of falling back to
      // writing it as a plain LINE. Take that fallback here instead.
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&line, this] { return m_dwgW->write3DLine(&line); })
              : m_dxfW != nullptr && m_dxfW->getVersion() >= DRW::AC1015 &&
                    noteDxfWrite(m_dxfW->write3DLine(&line));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kLineExtrusionMarker) {
      auto *source = static_cast<RS_Line *>(e);
      DRW_Line line;
      line.basePoint = meta->coords[0];
      line.secPoint = meta->coords[1];
      line.basePoint.x = source->getStartpoint().x;
      line.basePoint.y = source->getStartpoint().y;
      line.secPoint.x = source->getEndpoint().x;
      line.secPoint.y = source->getEndpoint().y;
      line.extPoint = meta->coords[2];
      line.thickness = meta->thickness;
      emitNative(&line);
      const bool emitted =
          m_dwgW ? writeDwgTyped(
                       [&line, this] { return m_dwgW->writeLine(&line); })
                 : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeLine(&line));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kCircleOcsMarker) {
      auto *source = static_cast<RS_Circle *>(e);
      DRW_Circle circle;
      circle.basePoint = meta->coords[0];
      circle.basePoint.x = source->getCenter().x;
      circle.basePoint.y = source->getCenter().y;
      circle.radious = source->getRadius();
      circle.extPoint = meta->coords[1];
      if (circle.extPoint.x != 0.0 || circle.extPoint.y != 0.0 ||
          (circle.extPoint.z != 1.0 && circle.extPoint.z != -1.0)) {
        continue;
      }
      circle.thickness = meta->thickness;
      if (circle.extPoint.z < 0.0) {
        circle.basePoint.x = -circle.basePoint.x;
      }
      emitNative(&circle);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&circle, this] { return m_dwgW->writeCircle(&circle); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeCircle(&circle));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kArcOcsMarker) {
      auto *source = static_cast<RS_Arc *>(e);
      DRW_Arc arc;
      arc.basePoint = meta->coords[0];
      arc.basePoint.x = source->getCenter().x;
      arc.basePoint.y = source->getCenter().y;
      arc.radious = source->getRadius();
      arc.extPoint = meta->coords[1];
      if (arc.extPoint.x != 0.0 || arc.extPoint.y != 0.0 ||
          (arc.extPoint.z != 1.0 && arc.extPoint.z != -1.0)) {
        continue;
      }
      arc.thickness = meta->thickness;
      const double startAngle =
          source->isReversed() ? source->getAngle2() : source->getAngle1();
      const double endAngle =
          source->isReversed() ? source->getAngle1() : source->getAngle2();
      if (arc.extPoint.z < 0.0) {
        arc.basePoint.x = -arc.basePoint.x;
        arc.staangle = M_PI - endAngle;
        arc.endangle = M_PI - startAngle;
      } else {
        arc.staangle = startAngle;
        arc.endangle = endAngle;
      }
      emitNative(&arc);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped([&arc, this] { return m_dwgW->writeArc(&arc); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeArc(&arc));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kRayMarker) {
      DRW_Ray ray;
      ray.basePoint = meta->coords[0];
      ray.secPoint = meta->coords[1];
      emitNative(&ray);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped([&ray, this] { return m_dwgW->writeRay(&ray); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeRay(&ray));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kXlineMarker) {
      DRW_Xline xline;
      xline.basePoint = meta->coords[0];
      xline.secPoint = meta->coords[1];
      emitNative(&xline);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&xline, this] { return m_dwgW->writeXline(&xline); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeXline(&xline));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kTraceMarker) {
      DRW_Trace trace;
      trace.basePoint = meta->coords[0];
      trace.secPoint = meta->coords[1];
      trace.thirdPoint = meta->coords[2];
      trace.fourPoint = meta->coords[3];
      trace.thickness = meta->thickness;
      emitNative(&trace);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&trace, this] { return m_dwgW->writeTrace(&trace); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeTrace(&trace));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == kSolidMarker) {
      DRW_Solid solid;
      solid.basePoint = meta->coords[0];
      solid.secPoint = meta->coords[1];
      solid.thirdPoint = meta->coords[2];
      solid.fourPoint = meta->coords[3];
      solid.thickness = meta->thickness;
      emitNative(&solid);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&solid, this] { return m_dwgW->writeSolid(&solid); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->writeSolid(&solid));
      if (emitted)
        consumed.insert(e);
    } else if (meta->marker == k3dFaceMarker) {
      DRW_3Dface face;
      face.basePoint = meta->coords[0];
      face.secPoint = meta->coords[1];
      face.thirdPoint = meta->coords[2];
      face.fourPoint = meta->coords[3];
      face.invisibleflag = meta->flag;
      emitNative(&face);
      const bool emitted =
          m_dwgW
              ? writeDwgTyped(
                    [&face, this] { return m_dwgW->write3dface(&face); })
              : m_dxfW != nullptr && noteDxfWrite(m_dxfW->write3dface(&face));
      if (emitted)
        consumed.insert(e);
    }
  }
}

bool RS_FilterDXFRW::reconstructSingleFrameSidecars(
    RS_EntityContainer *container, std::set<RS_Entity *> &consumed) {
  reconstructTypedConversions(container, consumed);
  if (m_writeFailed)
    return false;
  reconstructUnderlays(container, consumed);
  return !m_writeFailed;
}

void RS_FilterDXFRW::reconstructUnderlays(RS_EntityContainer *container,
                                          std::set<RS_Entity *> &consumed) {
  if (!container)
    return;
  // Single-pass: each polyline carrying LibreCAD_UNDERLAY XDATA
  // reconstructs ONE DRW_Underlay (no group/sibling matching like MLINE).
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
    if (e->getFlag(RS2::FlagDeleted))
      continue;
    if (e->rtti() != RS2::EntityPolyline)
      continue;
    if (!hasDwgUnderlaySidecar(e))
      continue;

    DwgUnderlaySidecar sidecar;
    if (!parseDwgUnderlaySidecar(e, sidecar)) {
      m_writeFailed = true;
      continue;
    }
    DRW_Underlay u = std::move(sidecar.value);
    if (u.definitionHandle == 0) {
      m_writeFailed = true;
      continue;
    }
    if (m_dwgW != nullptr && m_dwgW->getVersion() <= DRW::AC1021 &&
        (!u.inverseClipBoundary.empty() || (u.flags & 0x10) != 0)) {
      m_writeFailed = true;
      continue;
    }
    getEntityAttributes(&u, e);

    if (!sidecar.hasOriginalClip && !sidecar.noClip) {
      // Legacy sidecars did not carry the source clip array. Reconstruct it
      // from the preview polyline, but reject a singular transform instead of
      // silently replacing a zero scale with one.
      if (std::abs(u.scale.x) <= RS_TOLERANCE ||
          std::abs(u.scale.y) <= RS_TOLERANCE) {
        m_writeFailed = true;
        continue;
      }
      const auto *pl = static_cast<const RS_Polyline *>(e);
      const double cs = std::cos(u.rotation);
      const double sn = std::sin(u.rotation);
      u.clipBoundary.clear();
      for (RS_Entity *sub : *pl) {
        if (sub == nullptr || sub->rtti() != RS2::EntityLine) {
          m_writeFailed = true;
          u.clipBoundary.clear();
          break;
        }
        // Polyline sub-entities are line segments; first endpoint of each
        // gives the polygon vertex.
        const RS_Vector p = sub->getStartpoint();
        const double dx = p.x - u.position.x;
        const double dy = p.y - u.position.y;
        const double rx = (dx * cs + dy * sn) / u.scale.x;
        const double ry = (-dx * sn + dy * cs) / u.scale.y;
        if (!std::isfinite(rx) || !std::isfinite(ry)) {
          m_writeFailed = true;
          u.clipBoundary.clear();
          break;
        }
        u.clipBoundary.emplace_back(rx, ry, 0.0);
      }
      if (m_writeFailed)
        continue;
    } else if (sidecar.noClip) {
      u.clipBoundary.clear();
    }

    if (m_dwgW) {
      if (e->sourceHandle() == 0) {
        // A generated sidecar has no preallocated entity handle and therefore
        // cannot enter the class-501-style admission ledger yet.
        m_writeFailed = true;
        continue;
      }
      std::uint32_t definitionOutputHandle = 0;
      const DwgWriteReferenceStatus definitionStatus =
          resolveDwgWriteObjectHandle(u.definitionHandle,
                                      &definitionOutputHandle);
      if ((definitionStatus != DwgWriteReferenceStatus::Resolved &&
           definitionStatus != DwgWriteReferenceStatus::Reserved &&
           definitionStatus != DwgWriteReferenceStatus::Selected &&
           definitionStatus != DwgWriteReferenceStatus::Committed) ||
          definitionOutputHandle == 0) {
        m_writeFailed = true;
        continue;
      }
      const std::uint32_t definitionSourceHandle = u.definitionHandle;
      u.definitionHandle = definitionOutputHandle;
      const auto identityCheckpoint = checkpointDwgWriteIdentity();
      const std::uint64_t transaction =
          m_dwgW->beginDwgWriteTransaction(false, false, false);
      if (transaction == 0) {
        m_writeFailed = true;
        continue;
      }
      const auto rollback = [&]() {
        (void)m_dwgW->rollbackDwgWriteTransaction(transaction);
        restoreDwgWriteIdentity(identityCheckpoint);
        rollbackDwgEntityWrite(e);
        m_writeFailed = true;
      };
      const bool failedBefore = m_writeFailed;
      const bool wrote = m_dwgW->writeUnderlay(&u);
      if (!wrote || failedBefore || m_writeFailed) {
        rollback();
      } else {
        const std::uint32_t outputHandle =
            m_dwgW->getLastSuccessfulEntityHandle();
        if (!recordDwgEntityFrame(outputHandle)) {
          rollback();
        } else {
          const bool committed =
              e->sourceHandle() == 0
                  ? commitDwgGeneratedEntityWrite(outputHandle)
                  : commitDwgEntityWrite(e);
          const DwgWriteReferenceReceipt referenceReceipt{
              DwgWriteSourceKind::Entity,
              e->sourceHandle(),
              outputHandle,
              "UNDERLAY.DEFINITION",
              0,
              DwgWriteSourceKind::Object,
              definitionSourceHandle,
              definitionOutputHandle,
              true,
              2};
          if (!committed || !recordDwgWriteReferenceReceipt(referenceReceipt) ||
              !m_dwgW->commitDwgWriteTransaction(transaction)) {
            (void)rollbackDwgWriteReferenceReceipt(referenceReceipt);
            rollback();
          } else {
            consumed.insert(e);
          }
        }
      }
    } else if (m_dxfW) {
      noteDxfWrite(m_dxfW->writeUnderlay(&u));
      consumed.insert(e);
    }
  }
}
