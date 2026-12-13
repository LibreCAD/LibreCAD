/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_FILTERDXFRWDETAIL_H
#define LC_FILTERDXFRWDETAIL_H

// Helpers shared by RS_FilterDXFRW's translation units only; not an interface for other code.

#include "rs_filterdxfrw.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <streambuf>
#include <stack>
#include <type_traits>
#include <utility>
#include <vector>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryFile>
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
#include <QByteArrayView>
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif
#include <QStringList>
#include "drw_acis.h"
#include "dwg_fixed_handles.h"
#include "dxf_format.h"
#include "intern/dwgbufferw.h"
#include "intern/dwgsafety.h"
#include "intern/drw_textcodec.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurvecarrier.h"
#include "lc_offsetimportsession.h"
#include "../offset_worker/lc_offsetworkertolerance.h"
#include "lc_colornumbers.h"
#include "lc_containertraverser.h"
#include "lc_defaults.h"
#include "lc_dimarc.h"
#include "lc_dimarrowblock.h"
#include "lc_dimarrowregistry.h"
#include "lc_dimordinate.h"
#include "lc_dimstyle.h"
#include "lc_dwgadvancedmetadata.h"
#include "lc_extentitydata.h"
#include "lc_hyperbola.h"
#include "lc_hyperbolaspline.h"
#include "lc_linetype.h"
#include "lc_linetypenames.h"
#include "lc_mleader.h"
#include "lc_parabola.h"
#include "lc_parabolaspline.h"
#include "lc_splinehelper.h"
#include "lc_splinepoints.h"
#include "lc_shxshapenames.h"
#include "lc_tolerance.h"
#include "lc_wipeout.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_circle.h"
#include "lc_hatchdefinitionlines.h"
#include "lc_hatchdensity.h"
#include "lc_hatchdensitytext.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_dimaligned.h"
#include "rs_dimangular.h"
#include "rs_dimdiametric.h"
#include "rs_dimlinear.h"
#include "rs_dimradial.h"
#include "rs_ellipse.h"
#include "rs_filterdxfrw.h"
#include "rs_graphicview.h"
#include "rs_hatch.h"
#include "rs_image.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_leader.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_mtext.h"
#include "rs_point.h"
#include "rs_polyline.h"
#include "rs_solid.h"
#include "rs_spline.h"
#include "rs_system.h"
#include "rs_text.h"
#ifdef DWGSUPPORT
#include "lc_graphicviewport.h"
#include "lc_ucs.h"
#include "lc_view.h"
#include "libdwgr.h"
#include "intern/dwgreader.h"
#include "rs_debug.h"
#endif // DWGSUPPORT

namespace LC_FilterDxfrwDetail {

inline std::string normalizeDwgTableName(const std::string &name) {
  std::string normalized = name;
  std::transform(
      normalized.begin(), normalized.end(), normalized.begin(),
      [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return normalized;
}

enum class XDataReadResult {
  Absent,
  Malformed,
  Valid,
};

inline XDataReadResult readXDataString(const DRW_Variant *value, int code,
                                std::string &result) {
  if (value == nullptr || value->code() != code)
    return XDataReadResult::Absent;
  if (value->type() != DRW_Variant::STRING || value->content.s == nullptr)
    return XDataReadResult::Malformed;
  result = *value->content.s;
  return XDataReadResult::Valid;
}

inline XDataReadResult readXDataInteger(const DRW_Variant *value, int code,
                                 std::int64_t &result,
                                 bool allowInteger64 = true) {
  if (value == nullptr || value->code() != code)
    return XDataReadResult::Absent;
  if (value->type() == DRW_Variant::INTEGER) {
    result = value->i_val();
    return XDataReadResult::Valid;
  }
  if (allowInteger64 && value->type() == DRW_Variant::INTEGER64) {
    result = value->i64_val();
    return XDataReadResult::Valid;
  }
  return XDataReadResult::Malformed;
}

inline XDataReadResult readXDataDouble(const DRW_Variant *value, int code,
                                double &result) {
  if (value == nullptr || value->code() != code)
    return XDataReadResult::Absent;
  if (value->type() != DRW_Variant::DOUBLE || !std::isfinite(value->d_val())) {
    return XDataReadResult::Malformed;
  }
  result = value->d_val();
  return XDataReadResult::Valid;
}

inline XDataReadResult readXDataCoord(const DRW_Variant *value, int code,
                               DRW_Coord &result) {
  if (value == nullptr || value->code() != code)
    return XDataReadResult::Absent;
  if (value->type() != DRW_Variant::COORD || value->coord() == nullptr ||
      !std::isfinite(value->coord()->x) || !std::isfinite(value->coord()->y) ||
      !std::isfinite(value->coord()->z)) {
    return XDataReadResult::Malformed;
  }
  result = *value->coord();
  return XDataReadResult::Valid;
}

inline XDataReadResult readXDataMarker(const DRW_Variant *value, std::string &result) {
  return readXDataString(value, 1001, result);
}

inline bool fitsXDataInt32(std::int64_t value) {
  return value >= std::numeric_limits<std::int32_t>::min() &&
         value <= std::numeric_limits<std::int32_t>::max();
}

inline bool hasCustomDxfApplicationGroups(
    const std::list<std::list<DRW_Variant>> &appData) {
  for (const auto &group : appData) {
    if (group.empty())
      return true;
    const DRW_Variant &opener = group.front();
    if (opener.code() != 102 || opener.type() != DRW_Variant::STRING ||
        opener.content.s == nullptr) {
      return true;
    }
    std::string name = *opener.content.s;
    if (!name.empty() && name.front() == '{')
      name.erase(name.begin());
    if (name != "ACAD_REACTORS" && name != "ACAD_XDICTIONARY")
      return true;
  }
  return false;
}

inline bool hasDxfTableAppDataUnsupportedByDwg(const DRW_TableEntry &entry) {
  return hasCustomDxfApplicationGroups(entry.appData);
}

enum class DwgMLeaderWriteRoute : std::uint8_t { Invalid, Native, Fallback };

enum class DwgUnderlaySidecarCoordinateMode : std::uint8_t {
  Position,
  Extrusion,
  Clip,
  InverseClip
};

struct DwgUnderlaySidecar {
  DRW_Underlay value;
  bool gotPosition = false;
  bool hasOriginalClip = false;
  bool noClip = false;
};

inline bool parseDwgUnderlaySidecar(const RS_Entity *entity,
                             DwgUnderlaySidecar &result) {
  if (entity == nullptr || entity->rtti() != RS2::EntityPolyline ||
      !entity->hasDrwExtData())
    return false;

  DwgUnderlaySidecar parsed;
  bool inGroup = false;
  bool sawApplication = false;
  int stringOrdinal = 0;
  bool scale3 = false;
  std::size_t scalarCount = 0;
  std::size_t displayValueCount = 0;
  DwgUnderlaySidecarCoordinateMode coordinateMode =
      DwgUnderlaySidecarCoordinateMode::Position;

  for (const auto &variant : entity->getDrwExtData()) {
    if (variant == nullptr) {
      if (inGroup)
        return false;
      continue;
    }
    const int code = variant->code();
    if (code == 1001) {
      std::string marker;
      const XDataReadResult markerStatus =
          readXDataMarker(variant.get(), marker);
      if (markerStatus != XDataReadResult::Valid) {
        if (inGroup)
          return false;
        continue;
      }
      inGroup = marker == "LibreCAD_UNDERLAY";
      sawApplication = sawApplication || inGroup;
      continue;
    }
    if (!inGroup)
      continue;

    switch (code) {
    case 1000: {
      std::string value;
      if (readXDataString(variant.get(), 1000, value) != XDataReadResult::Valid)
        return false;
      if (stringOrdinal < 2) {
        if (stringOrdinal == 1) {
          if (value == "PDF")
            parsed.value.kind = DRW_Underlay::PDF;
          else if (value == "DGN")
            parsed.value.kind = DRW_Underlay::DGN;
          else if (value == "DWF")
            parsed.value.kind = DRW_Underlay::DWF;
          else
            return false;
        }
        ++stringOrdinal;
      } else if (value == "SCALE3") {
        scale3 = true;
      } else if (value == "EXTRUSION") {
        coordinateMode = DwgUnderlaySidecarCoordinateMode::Extrusion;
      } else if (value == "CLIP_ORIGINAL") {
        parsed.hasOriginalClip = true;
        coordinateMode = DwgUnderlaySidecarCoordinateMode::Clip;
      } else if (value == "NO_CLIP") {
        parsed.noClip = true;
      } else if (value == "INVERSE_CLIP") {
        coordinateMode = DwgUnderlaySidecarCoordinateMode::InverseClip;
      }
      break;
    }
    case 1071: {
      std::int64_t value = 0;
      if (readXDataInteger(variant.get(), 1071, value) !=
          XDataReadResult::Valid)
        return false;
      if (value < 0 || static_cast<std::uint64_t>(value) >
                           std::numeric_limits<std::uint32_t>::max())
        return false;
      parsed.value.definitionHandle = static_cast<std::uint32_t>(value);
      break;
    }
    case 1010: {
      DRW_Coord point;
      if (readXDataCoord(variant.get(), 1010, point) != XDataReadResult::Valid)
        return false;
      switch (coordinateMode) {
      case DwgUnderlaySidecarCoordinateMode::Position:
        if (parsed.gotPosition)
          return false;
        parsed.value.position = point;
        parsed.gotPosition = true;
        break;
      case DwgUnderlaySidecarCoordinateMode::Extrusion:
        parsed.value.extPoint = point;
        break;
      case DwgUnderlaySidecarCoordinateMode::Clip:
        parsed.value.clipBoundary.push_back(point);
        break;
      case DwgUnderlaySidecarCoordinateMode::InverseClip:
        parsed.value.inverseClipBoundary.push_back(point);
        break;
      }
      break;
    }
    case 1040: {
      double value = 0.0;
      if (readXDataDouble(variant.get(), 1040, value) != XDataReadResult::Valid)
        return false;
      if (scale3) {
        switch (scalarCount) {
        case 0:
          parsed.value.scale.x = value;
          break;
        case 1:
          parsed.value.scale.y = value;
          break;
        case 2:
          parsed.value.scale.z = value;
          break;
        case 3:
          parsed.value.rotation = value;
          break;
        default:
          return false;
        }
      } else {
        switch (scalarCount) {
        case 0:
          parsed.value.scale.x = value;
          break;
        case 1:
          parsed.value.scale.y = value;
          break;
        case 2:
          parsed.value.rotation = value;
          break;
        default:
          return false;
        }
      }
      ++scalarCount;
      break;
    }
    case 1070: {
      std::int64_t value = 0;
      if (readXDataInteger(variant.get(), 1070, value, false) !=
              XDataReadResult::Valid ||
          value < 0 || value > std::numeric_limits<std::uint8_t>::max())
        return false;
      if (displayValueCount == 0)
        parsed.value.flags = static_cast<std::uint8_t>(value);
      else if (displayValueCount == 1)
        parsed.value.contrast = static_cast<std::uint8_t>(value);
      else if (displayValueCount == 2)
        parsed.value.fade = static_cast<std::uint8_t>(value);
      else
        return false;
      ++displayValueCount;
      break;
    }
    default:
      break;
    }
  }

  const std::size_t expectedScalars = scale3 ? 4u : 3u;
  if (!sawApplication || stringOrdinal != 2 || !parsed.gotPosition ||
      scalarCount != expectedScalars || displayValueCount != 3 ||
      parsed.value.definitionHandle == 0 ||
      (parsed.noClip && parsed.hasOriginalClip) ||
      !std::isfinite(parsed.value.rotation) ||
      std::abs(parsed.value.scale.x) <= RS_TOLERANCE ||
      std::abs(parsed.value.scale.y) <= RS_TOLERANCE)
    return false;

  result = std::move(parsed);
  return true;
}

inline bool hasDwgUnderlaySidecar(const RS_Entity *entity) {
  if (entity == nullptr || !entity->hasDrwExtData())
    return false;
  for (const auto &variant : entity->getDrwExtData()) {
    std::string marker;
    if (readXDataMarker(variant.get(), marker) == XDataReadResult::Valid &&
        marker == "LibreCAD_UNDERLAY")
      return true;
  }
  return false;
}

inline bool isFiniteDwgVector(const RS_Vector &value) {
  return std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

inline DwgMLeaderWriteRoute selectDwgMLeaderWriteRoute(const LC_MLeaderData &data,
                                                DRW::Version version) {
  const bool hasText = data.hasTextContents && !data.textLabel.isEmpty();
  const bool hasBlock = data.hasBlockContents;

  if ((data.hasTextContents && data.textLabel.isEmpty()) ||
      (hasBlock && (data.blockName.isEmpty() || !data.blockLocation.isValid())))
    return DwgMLeaderWriteRoute::Invalid;
  if (data.roots.size() > DRW_MLeader::kMaxRoots || data.leaderType < 0 ||
      data.leaderType > 2 || data.contentType < 0 || data.contentType > 3)
    return DwgMLeaderWriteRoute::Invalid;

  const auto finite = [](double value) { return std::isfinite(value); };
  if (!finite(data.landingDistance) || !finite(data.arrowSize) ||
      !finite(data.scaleFactor) || !finite(data.textHeight) ||
      !finite(data.textRotation) || !finite(data.boundaryWidth) ||
      !finite(data.boundaryHeight) || !finite(data.blockRotation) ||
      !isFiniteDwgVector(data.contentBasePoint) ||
      !isFiniteDwgVector(data.basePoint) ||
      !isFiniteDwgVector(data.textLocation) ||
      !isFiniteDwgVector(data.blockLocation) ||
      !isFiniteDwgVector(data.blockScale))
    return DwgMLeaderWriteRoute::Invalid;

  for (const LC_MLeaderRoot &root : data.roots) {
    if (!isFiniteDwgVector(root.connectionPoint) ||
        !isFiniteDwgVector(root.direction) || !finite(root.landingDistance) ||
        root.leaderLines.size() > DRW_MLeader::kMaxLeaderLines)
      return DwgMLeaderWriteRoute::Invalid;
    for (const LC_MLeaderLine &line : root.leaderLines) {
      if (line.points.size() > DRW_MLeader::kMaxLeaderPoints ||
          std::any_of(
              line.points.cbegin(), line.points.cend(),
              [](const RS_Vector &point) { return !isFiniteDwgVector(point); }))
        return DwgMLeaderWriteRoute::Invalid;
    }
  }

  if (version >= DRW::AC1024 && hasText && !hasBlock)
    return DwgMLeaderWriteRoute::Native;
  return DwgMLeaderWriteRoute::Fallback;
}

inline bool restoreTableEntryExtData(
    DRW_TableEntry &destination,
    const std::vector<std::shared_ptr<DRW_Variant>> &source) {
  for (const auto &value : source) {
    if (!value ||
        !destination.addExtData(std::make_unique<DRW_Variant>(*value))) {
      return false;
    }
  }
  return true;
}

inline bool restoreTableEntryExtData(DRW_TableEntry &destination,
                              const std::vector<DRW_Variant *> &source) {
  for (const DRW_Variant *value : source) {
    if (value == nullptr ||
        !destination.addExtData(std::make_unique<DRW_Variant>(*value))) {
      return false;
    }
  }
  return true;
}

inline bool isMLeaderStyleRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "MLEADERSTYLE" ||
         record.className == "AcDbMLeaderStyle";
}

inline bool isTableStyleRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  // Unlike a fixed system object type (e.g. ACDBPLACEHOLDER's 80), a custom
  // class number such as DRW_TableStyle::kDwgClassNum (509) is assigned
  // per-file by that file's own CLASSES section (dwgreader.cpp) -- it is not
  // a stable cross-file identifier, and this codebase's own writer reuses it
  // as a bare default for unrelated raw objects (dwg_write_smoke_tests.cpp's
  // makeRawReplayObject()). Match on name/class only, matching every other
  // dynamic-class classifier in this file (isMLeaderStyleRawObject, etc.).
  return record.recordName == "TABLESTYLE" || record.className == "AcDbTableStyle";
}

inline bool isOpaqueTableRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return isTableStyleRawObject(record) || record.recordName == "CELLSTYLEMAP" ||
         record.className == "AcDbCellStyleMap" ||
         record.recordName == "ACAD_TABLE" ||
         record.recordName == "TABLECONTENT" ||
         record.className == "AcDbTable" ||
         record.className == "AcDbTableContent";
}

// R2010 introduced the TABLESTYLE layout that the typed writer deliberately
// does not encode. Legacy table carriers retain their established raw fallback
// even when the partial parser cannot produce a semantic summary.
inline bool requiresDwgOpaqueTableAdmission(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return !record.isEntity && record.version >= DRW::AC1024 &&
         isOpaqueTableRawObject(record);
}

using DwgOpaqueTableDigest = std::array<std::uint8_t, 32>;

class DwgOpaqueTableHasher final {
public:
  explicit DwgOpaqueTableHasher(const char *domain)
      : m_hash(QCryptographicHash::Sha256) {
    appendString(domain);
  }

  void appendUnsigned(std::uint64_t value) {
    std::array<char, sizeof(value)> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index)
      bytes[index] = static_cast<char>((value >> (index * 8u)) & 0xffu);
    appendBytes(reinterpret_cast<const std::uint8_t *>(bytes.data()),
                bytes.size());
  }

  void appendSigned(std::int64_t value) {
    appendUnsigned(static_cast<std::uint64_t>(value));
  }

  void appendBoolean(bool value) {
    const std::uint8_t byte = value ? 1u : 0u;
    appendBytes(&byte, 1);
  }

  void appendDouble(double value) {
    static_assert(sizeof(value) == sizeof(std::uint64_t));
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    appendUnsigned(bits);
  }

  void appendString(const std::string &value) {
    appendUnsigned(value.size());
    appendBytes(reinterpret_cast<const std::uint8_t *>(value.data()),
                value.size());
  }

  void appendBytes(const std::vector<std::uint8_t> &value) {
    appendUnsigned(value.size());
    appendBytes(value.data(), value.size());
  }

  DwgOpaqueTableDigest finish() {
    const QByteArray result = m_hash.result();
    DwgOpaqueTableDigest digest{};
    if (result.size() != static_cast<int>(digest.size()))
      return digest;
    std::copy_n(reinterpret_cast<const std::uint8_t *>(result.constData()),
                digest.size(), digest.begin());
    return digest;
  }

private:
  void appendBytes(const std::uint8_t *data, std::size_t size) {
    while (size != 0) {
      const std::size_t chunk = std::min(
          size, static_cast<std::size_t>(std::numeric_limits<int>::max()));
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
      m_hash.addData(QByteArrayView(reinterpret_cast<const char *>(data),
                                    static_cast<qsizetype>(chunk)));
#else
      m_hash.addData(reinterpret_cast<const char *>(data),
                     static_cast<int>(chunk));
#endif
      data += chunk;
      size -= chunk;
    }
  }

  QCryptographicHash m_hash;
};

inline void appendDwgOpaqueTableUnsignedList(
    DwgOpaqueTableHasher &hash, const std::vector<std::uint32_t> &values) {
  hash.appendUnsigned(values.size());
  for (const std::uint32_t value : values)
    hash.appendUnsigned(value);
}

inline DwgOpaqueTableDigest dwgOpaqueTableDictionaryDigest(
    const LC_DwgAdvancedMetadata::DictionaryRecord &dictionary) {
  DwgOpaqueTableHasher hash("LibreCAD.DwgOpaqueTable.Dictionary.v1");
  hash.appendUnsigned(dictionary.handle);
  hash.appendUnsigned(dictionary.parentHandle);
  hash.appendSigned(dictionary.cloning);
  hash.appendSigned(dictionary.hardOwner);
  hash.appendString(dictionary.name);
  hash.appendUnsigned(dictionary.entries.size());
  for (const auto &entry : dictionary.entries) {
    hash.appendString(entry.name);
    hash.appendUnsigned(entry.handle);
  }
  hash.appendBoolean(dictionary.countCap.has_value());
  hash.appendUnsigned(dictionary.appData.size());
  hash.appendUnsigned(dictionary.extData.size());
  appendDwgOpaqueTableUnsignedList(hash, dictionary.reactorHandles);
  hash.appendUnsigned(dictionary.xDictHandle);
  hash.appendSigned(dictionary.numReactors);
  hash.appendUnsigned(dictionary.xDictFlag);
  hash.appendBoolean(dictionary.hasDsData);
  hash.appendUnsigned(static_cast<std::uint64_t>(dictionary.replayState));
  return hash.finish();
}

inline bool isPlotSettingsRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "PLOTSETTINGS" ||
         record.className == "AcDbPlotSettings";
}

inline bool isFixedStructuralDwgHandle(std::uint32_t handle);

// Handles the DWG writer emits at FIXED values (HandleAllocator::seedReserved):
// control objects 0x01-0x0B, the canonical root dictionaries 0x0C-0x0D,
// canonical table records 0x0F-0x18 and the model/paper space BLOCK/ENDBLK
// entities 0x1B-0x1E. Real source files
// (notably AC1021+) reuse these very numbers for ordinary preserved OBJECTS
// (placeholders, dictionaries, ...); emitting both sides duplicates the
// object-map entry and writeDwgHandles() aborts the whole save (BAD_OPEN,
// zero-byte file). Typed preserved objects are therefore remapped to fresh
// handles above the preserved high-water mark (fileExport builds
// m_dwgWriteHandleRemap, writeObjects applies it); raw verbatim objects
// cannot be rewritten and their replay is blocked instead. Mirrors the DXF
// path's kFixedStructural remap in fileExport.
inline bool isFixedStructuralDwgHandle(std::uint32_t h) {
  static const std::set<std::uint32_t> kFixed = {
      DRW::DwgBlockControlHandle,
      DRW::DwgLayerControlHandle,
      DRW::DwgStyleControlHandle,
      DRW::DwgLtypeControlHandle,
      DRW::DwgViewControlHandle,
      DRW::DwgUcsControlHandle,
      DRW::DwgVportControlHandle,
      DRW::DwgAppIdControlHandle,
      DRW::DwgDimstyleControlHandle,
      DRW::DwgViewportEntityHeaderControlHandle,
      DRW::DwgNamedObjectsDictionaryHandle,
      DRW::DwgAcadGroupDictionaryHandle,
      DRW::DwgLtypeByBlockHandle,
      DRW::DwgLtypeByLayerHandle,
      DRW::DwgLtypeContinuousHandle,
      DRW::DwgLayer0Handle,
      DRW::DwgStandardTextStyleHandle,
      DRW::DwgAcadAppIdHandle,
      DRW::DwgStandardDimstyleHandle,
      DRW::DwgActiveVportHandle,
      DRW::DwgModelSpaceBlockRecordHandle,
      DRW::DwgPaperSpaceBlockRecordHandle,
      DRW::DwgModelSpaceBlockEntityHandle,
      DRW::DwgModelSpaceEndBlockEntityHandle,
      DRW::DwgPaperSpaceBlockEntityHandle,
      DRW::DwgPaperSpaceEndBlockEntityHandle};
  return kFixed.count(h) != 0;
}

inline DRW_FieldList
fieldListFromMetadata(const LC_DwgAdvancedMetadata::FieldListRecord &record) {
  DRW_FieldList fl;
  fl.handle = record.handle;
  fl.parentHandle = record.parentHandle;
  fl.m_unknown = record.unknown;
  fl.m_fieldHandles = record.fieldHandles;
  fl.appData = record.appData;
  restoreTableEntryExtData(fl, record.extData);
  fl.reactorHandles = record.reactorHandles;
  fl.xDictHandle = record.xDictHandle;
  fl.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return fl;
}

inline DRW_CadValue
cadValueFromRecord(const LC_DwgAdvancedMetadata::CadValueRecord &cr) {
  DRW_CadValue cv;
  cv.m_formatFlags = cr.formatFlags;
  cv.m_dataType = cr.dataType;
  cv.m_dataSize = cr.dataSize;
  cv.m_unitType = cr.unitType;
  cv.m_value = cr.value;
  cv.m_formatString = cr.formatString;
  cv.m_valueString = cr.valueString;
  cv.m_handle = cr.handle;
  cv.m_rawData = cr.rawData;
  return cv;
}

inline DRW_Field fieldFromMetadata(const LC_DwgAdvancedMetadata::FieldRecord &record) {
  DRW_Field f;
  f.handle = record.handle;
  f.parentHandle = record.parentHandle;
  f.m_evaluatorId = record.evaluatorId;
  f.m_fieldCode = record.fieldCode;
  f.m_formatString = record.formatString;
  f.m_evaluationOptionFlags = record.evaluationOptionFlags;
  f.m_filingOptionFlags = record.filingOptionFlags;
  f.m_fieldStateFlags = record.fieldStateFlags;
  f.m_evaluationStatusFlags = record.evaluationStatusFlags;
  f.m_evaluationErrorCode = record.evaluationErrorCode;
  f.m_evaluationErrorMessage = record.evaluationErrorMessage;
  f.m_value = cadValueFromRecord(record.value);
  f.m_valueString = record.valueString;
  f.m_valueStringLength = record.valueStringLength;
  f.m_childHandles = record.childHandles;
  f.m_objectHandles = record.objectHandles;
  f.appData = record.appData;
  restoreTableEntryExtData(f, record.extData);
  f.reactorHandles = record.reactorHandles;
  f.xDictHandle = record.xDictHandle;
  f.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                            record.hasDsData);
  f.m_childValues.reserve(record.childValues.size());
  for (const auto &cv : record.childValues) {
    DRW_Field::ChildValue dcv;
    dcv.m_key = cv.key;
    dcv.m_value = cadValueFromRecord(cv.value);
    f.m_childValues.push_back(std::move(dcv));
  }
  return f;
}

inline DRW_MLeaderStyle mleaderStyleFromMetadata(
    const LC_DwgAdvancedMetadata::MLeaderStyleRecord &record) {
  DRW_MLeaderStyle style;
  style.handle = record.handle;
  style.parentHandle = record.parentHandle;
  style.name = record.name;
  style.appData = record.appData;
  restoreTableEntryExtData(style, record.extData);
  style.reactorHandles = record.reactorHandles;
  style.xDictHandle = record.xDictHandle;
  style.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  style.styleVersion = record.styleVersion != 0 ? record.styleVersion : 2;
  style.contentType = record.contentType;
  style.drawMLeaderOrder = record.drawMLeaderOrder;
  style.drawLeaderOrder = record.drawLeaderOrder;
  style.maxLeaderPoints = record.maxLeaderPoints;
  style.firstSegmentAngle = record.firstSegmentAngle;
  style.secondSegmentAngle = record.secondSegmentAngle;
  style.leaderType = record.leaderType;
  style.leaderColor = record.leaderColor;
  style.leaderLineTypeHandle.ref = record.leaderLineTypeHandle;
  style.leaderLineWeight = record.leaderLineWeight;
  style.landingEnabled = record.landingEnabled;
  style.landingGap = record.landingGap;
  style.autoIncludeLanding = record.autoIncludeLanding;
  style.landingDistance = record.landingDistance;
  style.description = record.description;
  style.arrowHeadBlockHandle.ref = record.arrowHeadBlockHandle;
  style.arrowHeadSize = record.arrowHeadSize;
  style.textDefault = record.textDefault;
  style.textStyleHandle.ref = record.textStyleHandle;
  style.leftAttachment = record.leftAttachment;
  style.rightAttachment = record.rightAttachment;
  style.textAngleType = record.textAngleType;
  style.textAlignmentType = record.textAlignmentType;
  style.textColor = record.textColor;
  style.textHeight = record.textHeight;
  style.textFrameEnabled = record.textFrameEnabled;
  style.alwaysAlignTextLeft = record.alwaysAlignTextLeft;
  style.alignSpace = record.alignSpace;
  style.blockHandle.ref = record.blockHandle;
  style.blockColor = record.blockColor;
  style.blockScale = record.blockScale;
  style.blockScaleEnabled = record.blockScaleEnabled;
  style.blockRotation = record.blockRotation;
  style.blockRotationEnabled = record.blockRotationEnabled;
  style.blockConnectionType = record.blockConnectionType;
  style.scaleFactor = record.scaleFactor;
  style.propertyChanged = record.propertyChanged;
  style.isAnnotative = record.isAnnotative;
  style.breakSize = record.breakSize;
  style.attachmentDirection = record.attachmentDirection;
  style.topAttachment = record.topAttachment;
  style.bottomAttachment = record.bottomAttachment;
  style.textExtended = record.textExtended;
  return style;
}

// F2 type-fidelity sidecar markers. POINT and LINE coordinates are WCS, but
// LibreCAD's 2D entities cannot retain their Z values, thickness, or arbitrary
// extrusion direction. Keep those fields separately for native re-emission.
constexpr const char *kPointExtrusionMarker = "LibreCAD_POINT_EXTRUSION";

constexpr const char *kLineExtrusionMarker = "LibreCAD_LINE_EXTRUSION";

// CIRCLE centers are OCS data. Preserve plane metadata so editable planar
// circles can be transformed back to their source OCS on export.
constexpr const char *kCircleOcsMarker = "LibreCAD_CIRCLE_OCS";

// ARC center and angles are OCS data. Keep its plane metadata separately so
// the editable 2D arc can be transformed back to the source OCS on export.
constexpr const char *kArcOcsMarker = "LibreCAD_ARC_OCS";

// 3DLINE is distinct from LINE even when its normal and thickness are default.
constexpr const char *k3DLineMarker = "LibreCAD_3DLINE";

constexpr const char *kRayMarker = "LibreCAD_RAY";

constexpr const char *kXlineMarker = "LibreCAD_XLINE";

constexpr const char *kTraceMarker = "LibreCAD_TRACE";

constexpr const char *kSolidMarker = "LibreCAD_SOLID";

constexpr const char *k3dFaceMarker = "LibreCAD_3DFACE";

enum class TypedConversionSidecarKind : std::uint8_t {
  PointExtrusion,
  LineExtrusion,
  Circle,
  Arc,
  ThreeDLine,
  Ray,
  Xline,
  Trace,
  Solid,
  Face3d
};

struct TypedConversionSidecar {
  TypedConversionSidecarKind kind;
  QString marker;
  std::array<DRW_Coord, 4> coords{};
  double thickness{0.0};
  double pointXAxisAngle{0.0};
  int flag{0};
};

inline std::optional<TypedConversionSidecarKind>
typedConversionSidecarKind(const std::string &marker) {
  if (marker == kPointExtrusionMarker)
    return TypedConversionSidecarKind::PointExtrusion;
  if (marker == kLineExtrusionMarker)
    return TypedConversionSidecarKind::LineExtrusion;
  if (marker == kCircleOcsMarker)
    return TypedConversionSidecarKind::Circle;
  if (marker == kArcOcsMarker)
    return TypedConversionSidecarKind::Arc;
  if (marker == k3DLineMarker)
    return TypedConversionSidecarKind::ThreeDLine;
  if (marker == kRayMarker)
    return TypedConversionSidecarKind::Ray;
  if (marker == kXlineMarker)
    return TypedConversionSidecarKind::Xline;
  if (marker == kTraceMarker)
    return TypedConversionSidecarKind::Trace;
  if (marker == kSolidMarker)
    return TypedConversionSidecarKind::Solid;
  if (marker == k3dFaceMarker)
    return TypedConversionSidecarKind::Face3d;
  return std::nullopt;
}

inline std::size_t typedConversionCoordinateCount(TypedConversionSidecarKind kind) {
  switch (kind) {
  case TypedConversionSidecarKind::PointExtrusion:
  case TypedConversionSidecarKind::Circle:
  case TypedConversionSidecarKind::Arc:
  case TypedConversionSidecarKind::Ray:
  case TypedConversionSidecarKind::Xline:
    return 2;
  case TypedConversionSidecarKind::LineExtrusion:
  case TypedConversionSidecarKind::ThreeDLine:
    return 3;
  case TypedConversionSidecarKind::Trace:
  case TypedConversionSidecarKind::Solid:
  case TypedConversionSidecarKind::Face3d:
    return 4;
  }
  return 0;
}

inline bool typedConversionRequiresThickness(TypedConversionSidecarKind kind) {
  return kind == TypedConversionSidecarKind::PointExtrusion ||
         kind == TypedConversionSidecarKind::LineExtrusion ||
         kind == TypedConversionSidecarKind::ThreeDLine ||
         kind == TypedConversionSidecarKind::Circle ||
         kind == TypedConversionSidecarKind::Arc ||
         kind == TypedConversionSidecarKind::Trace ||
         kind == TypedConversionSidecarKind::Solid;
}

inline bool typedConversionMatchesEntity(TypedConversionSidecarKind kind,
                                  const RS_Entity *entity) {
  if (entity == nullptr)
    return false;
  switch (kind) {
  case TypedConversionSidecarKind::PointExtrusion:
    return entity->rtti() == RS2::EntityPoint;
  case TypedConversionSidecarKind::LineExtrusion:
  case TypedConversionSidecarKind::ThreeDLine:
  case TypedConversionSidecarKind::Ray:
  case TypedConversionSidecarKind::Xline:
    return entity->rtti() == RS2::EntityLine;
  case TypedConversionSidecarKind::Circle:
    return entity->rtti() == RS2::EntityCircle;
  case TypedConversionSidecarKind::Arc:
    return entity->rtti() == RS2::EntityArc;
  case TypedConversionSidecarKind::Trace:
  case TypedConversionSidecarKind::Solid:
    return entity->rtti() == RS2::EntitySolid;
  case TypedConversionSidecarKind::Face3d:
    return entity->rtti() == RS2::EntityPolyline;
  }
  return false;
}

// The sidecar is internal, versioned type-fidelity data. Treat it as a
// compact record rather than permissive application XDATA: every recognized
// marker has one exact schema and a matching editable entity type.
inline std::optional<TypedConversionSidecar>
parseTypedConversionSidecar(const RS_Entity *entity) {
  if (entity == nullptr || !entity->hasDrwExtData())
    return std::nullopt;

  TypedConversionSidecar parsed{};
  bool found = false;
  bool inGroup = false;
  std::array<bool, 4> gotCoords{};
  bool gotThickness = false;
  bool gotPointXAxisAngle = false;
  bool gotFlag = false;

  for (const auto &value : entity->getDrwExtData()) {
    if (value == nullptr) {
      if (inGroup)
        return std::nullopt;
      continue;
    }
    const int code = value->code();
    if (code == 1001) {
      std::string marker;
      const XDataReadResult markerStatus = readXDataMarker(value.get(), marker);
      if (markerStatus != XDataReadResult::Valid) {
        if (inGroup)
          return std::nullopt;
        continue;
      }
      const auto kind = typedConversionSidecarKind(marker);
      if (!kind) {
        inGroup = false;
        continue;
      }
      if (found)
        return std::nullopt;
      found = true;
      inGroup = true;
      parsed.kind = *kind;
      parsed.marker = QString::fromStdString(marker);
      continue;
    }
    if (!inGroup)
      continue;

    if (code >= 1010 && code <= 1013) {
      const std::size_t index = static_cast<std::size_t>(code - 1010);
      DRW_Coord coordinate;
      const XDataReadResult coordinateStatus =
          readXDataCoord(value.get(), code, coordinate);
      if (index >= typedConversionCoordinateCount(parsed.kind) ||
          gotCoords[index] || coordinateStatus != XDataReadResult::Valid) {
        return std::nullopt;
      }
      parsed.coords[index] = coordinate;
      gotCoords[index] = true;
      continue;
    }

    if (code == 1040 && typedConversionRequiresThickness(parsed.kind) &&
        !gotThickness) {
      double thickness = 0.0;
      if (readXDataDouble(value.get(), 1040, thickness) !=
          XDataReadResult::Valid)
        return std::nullopt;
      parsed.thickness = thickness;
      gotThickness = true;
      continue;
    }
    if (code == 1041 &&
        parsed.kind == TypedConversionSidecarKind::PointExtrusion &&
        !gotPointXAxisAngle) {
      double xAxisAngle = 0.0;
      if (readXDataDouble(value.get(), 1041, xAxisAngle) !=
          XDataReadResult::Valid)
        return std::nullopt;
      parsed.pointXAxisAngle = xAxisAngle;
      gotPointXAxisAngle = true;
      continue;
    }
    if (code == 1070 && parsed.kind == TypedConversionSidecarKind::Face3d &&
        !gotFlag) {
      std::int64_t flag = 0;
      if (readXDataInteger(value.get(), 1070, flag, false) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(flag))
        return std::nullopt;
      parsed.flag = static_cast<int>(flag);
      gotFlag = true;
      continue;
    }
    return std::nullopt;
  }

  if (!found || !typedConversionMatchesEntity(parsed.kind, entity))
    return std::nullopt;
  const std::size_t coordinateCount =
      typedConversionCoordinateCount(parsed.kind);
  for (std::size_t index = 0; index < coordinateCount; ++index) {
    if (!gotCoords[index])
      return std::nullopt;
  }
  if ((typedConversionRequiresThickness(parsed.kind) && !gotThickness) ||
      (parsed.kind == TypedConversionSidecarKind::PointExtrusion &&
       !gotPointXAxisAngle) ||
      (parsed.kind == TypedConversionSidecarKind::Face3d && !gotFlag)) {
    return std::nullopt;
  }
  if ((parsed.kind == TypedConversionSidecarKind::Circle ||
       parsed.kind == TypedConversionSidecarKind::Arc) &&
      (parsed.coords[1].x != 0.0 || parsed.coords[1].y != 0.0 ||
       (parsed.coords[1].z != 1.0 && parsed.coords[1].z != -1.0))) {
    return std::nullopt;
  }
  return parsed;
}

inline bool hasDwgTypedConversionSidecar(const RS_Entity *entity) {
  if (entity == nullptr || !entity->hasDrwExtData())
    return false;
  for (const auto &value : entity->getDrwExtData()) {
    std::string marker;
    if (readXDataMarker(value.get(), marker) == XDataReadResult::Valid &&
        typedConversionSidecarKind(marker)) {
      return true;
    }
  }
  return false;
}

// Human-readable display for a DRW::Version. Year suffixes anchor users
// in time so they can decide whether to convert (pre-R13) or update their
// install (post-R2018 future versions).
inline QString dwgVersionDisplay(DRW::Version v) {
  switch (v) {
  case DRW::MC00:
    return QStringLiteral("R1.1 (1982)");
  case DRW::AC12:
    return QStringLiteral("R1.2 (1983)");
  case DRW::AC14:
    return QStringLiteral("R1.4 (1983)");
  case DRW::AC150:
    return QStringLiteral("R2.0 (1984)");
  case DRW::AC210:
    return QStringLiteral("R2.10 (1986)");
  case DRW::AC1002:
    return QStringLiteral("R2.5 (1986)");
  case DRW::AC1003:
    return QStringLiteral("R2.6 (1987)");
  case DRW::AC1004:
    return QStringLiteral("R9 (1987)");
  case DRW::AC1006:
    return QStringLiteral("R10 (1988)");
  case DRW::AC1009:
    return QStringLiteral("R11/R12 (1990)");
  case DRW::AC1012:
    return QStringLiteral("R13 (1994)");
  case DRW::AC1014:
    return QStringLiteral("R14 (1997)");
  case DRW::AC1015:
    return QStringLiteral("AutoCAD 2000");
  case DRW::AC1018:
    return QStringLiteral("AutoCAD 2004");
  case DRW::AC1021:
    return QStringLiteral("AutoCAD 2007");
  case DRW::AC1024:
    return QStringLiteral("AutoCAD 2010");
  case DRW::AC1027:
    return QStringLiteral("AutoCAD 2013");
  case DRW::AC1032:
    return QStringLiteral("AutoCAD 2018");
  case DRW::UNKNOWNV:
  default:
    return QStringLiteral("unknown");
  }
}

} // namespace LC_FilterDxfrwDetail

#endif
