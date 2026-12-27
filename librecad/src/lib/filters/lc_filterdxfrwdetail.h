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

inline int drawingVersionId(DRW::Version version) noexcept {
  switch (version) {
  case DRW::AC1009: return 1009;
  case DRW::AC1012: return 1012;
  case DRW::AC1014: return 1014;
  case DRW::AC1015: return 1015;
  case DRW::AC1018: return 1018;
  case DRW::AC1021: return 1021;
  case DRW::AC1024: return 1024;
  case DRW::AC1027: return 1027;
  case DRW::AC1032: return 1032;
  default: return 0;
  }
}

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

constexpr std::int32_t kLegacyRtlLayout = 1;

constexpr std::int32_t kLogicalRtlLayout = 2;

inline bool isLibreCadApp(const std::shared_ptr<DRW_Variant> &tag) {
  return tag && tag->code() == 1001 && tag->type() == DRW_Variant::STRING &&
         tag->content.s && *tag->content.s == "LibreCad";
}

constexpr char kSplineRawNetAppId[] = "LIBRECAD_SPLINE_RAW_NET";

constexpr std::int32_t kSplineRawNetVersion = 1;

inline bool isSplineRawNetAppId(const DRW_Variant *tag) {
  if (tag == nullptr || tag->code() != 1001 ||
      tag->type() != DRW_Variant::STRING || tag->content.s == nullptr ||
      tag->content.s->size() != sizeof(kSplineRawNetAppId) - 1)
    return false;
  return std::equal(tag->content.s->begin(), tag->content.s->end(),
                    kSplineRawNetAppId,
                    [](unsigned char lhs, unsigned char rhs) {
                      return std::toupper(lhs) == std::toupper(rhs);
                    });
}

// A supported marker preserves the raw control-net entity interpretation;
// for wrapped closed splines it also restores the noncanonical wrapped layout.
// Unknown, malformed and duplicate groups keep the legacy import path.
inline bool hasSupportedSplineRawNetMarker(
    const std::vector<std::shared_ptr<DRW_Variant>> &extData) {
  std::size_t groups = 0;
  bool valid = true;
  for (std::size_t start = 0; start < extData.size();) {
    const DRW_Variant *appId = extData[start].get();
    std::size_t end = start + 1;
    while (end < extData.size() &&
           (!extData[end] || extData[end]->code() != 1001))
      ++end;
    if (isSplineRawNetAppId(appId)) {
      ++groups;
      valid = valid && end == start + 2 && extData[start + 1] &&
              extData[start + 1]->code() == 1070 &&
              extData[start + 1]->type() == DRW_Variant::INTEGER &&
              extData[start + 1]->content.i == kSplineRawNetVersion;
    }
    start = end;
  }
  return groups == 1 && valid;
}

inline void setMTextRtlMarker(DRW_Text &text, std::int32_t layout) {
  decltype(text.extData) filtered;
  bool inLibreCad = false;
  for (const auto &tag : text.extData) {
    if (tag && tag->code() == 1001)
      inLibreCad = isLibreCadApp(tag);
    if (inLibreCad && tag && tag->code() == 1071 &&
        tag->type() == DRW_Variant::INTEGER &&
        (tag->content.i == kLegacyRtlLayout || tag->content.i == kLogicalRtlLayout))
      continue;
    filtered.push_back(tag);
  }
  for (size_t i = 0; i < filtered.size();) {
    if (isLibreCadApp(filtered[i]) &&
        (i + 1 == filtered.size() ||
         (filtered[i + 1] && filtered[i + 1]->code() == 1001))) {
      filtered.erase(filtered.begin() + i);
    } else {
      ++i;
    }
  }
  if (layout != 0) {
    auto app = std::find_if(filtered.begin(), filtered.end(), isLibreCadApp);
    if (app == filtered.end()) {
      filtered.push_back(std::make_shared<DRW_Variant>(1001, std::string("LibreCad")));
      app = std::prev(filtered.end());
    }
    auto end = std::find_if(std::next(app), filtered.end(), [](const auto &tag) {
      return tag && tag->code() == 1001;
    });
    filtered.insert(end, std::make_shared<DRW_Variant>(1071, layout));
  }
  text.extData = std::move(filtered);
}

inline std::uint16_t mtextLineSpacingCode(RS_MTextData::MTextLineSpacingStyle style) {
  return style == RS_MTextData::Exact ? 2 : 1;
}

// The private right-to-left marker a model text needs, 0 for none. Marker 1
// preserves old drawings; marker 2 stores logical Unicode RTL.
inline std::int32_t rtlLayoutOf(const RS_MTextData &data) {
  if (data.drawingDirection != RS_MTextData::RightToLeft)
    return 0;
  return data.legacyRtlLayout ? kLegacyRtlLayout : kLogicalRtlLayout;
}

// Attachment, drawing direction and line spacing of a model text as MTEXT
// stores them (groups 71, 72, 73, 44).
// DXF MTEXT group 72: 1=LeftToRight, 3=TopToBottom, 5=ByStyle. RightToLeft
// has no DXF encoding: it is written as LeftToRight so that other readers see
// a well-defined direction, and setMTextRtlMarker() carries the preference.
inline void setMTextLayout(DRW_MText &mtext, const RS_MTextData &data) {
  mtext.textgen =
      static_cast<int>(data.valign) * 3 + static_cast<int>(data.halign) + 1;
  switch (data.drawingDirection) {
  case RS_MTextData::TopToBottom:
    mtext.alignH = static_cast<DRW_Text::HAlign>(3);
    break;
  case RS_MTextData::ByStyle:
    mtext.alignH = static_cast<DRW_Text::HAlign>(5);
    break;
  case RS_MTextData::LeftToRight:
  case RS_MTextData::RightToLeft:
  default:
    mtext.alignH = static_cast<DRW_Text::HAlign>(1);
    break;
  }
  // Always the model's style: 1 and 2 read back as themselves, and no other
  // source value may reach the file.
  mtext.linespacingStyle = mtextLineSpacingCode(data.lineSpacingStyle);
  mtext.interlin = data.lineSpacingFactor;
}

// The x axis direction of an MTEXT (group 11, WCS) for a text drawn at
// `angle`. The stored direction is kept while it says that angle: it is what
// the file had and may point out of the drawing plane. A record read with a
// rotation angle alone has none, all three zero; DXF keeps the angle in
// group 50 and such a record stays as it was, DWG has no other place for it.
inline DRW_Coord mtextXAxis(double angle, const DRW_Coord &stored, bool angleEdited,
                     bool required) {
  const DRW_Coord fromAngle(std::cos(angle), std::sin(angle), 0.0);
  if (stored.x == 0.0 && stored.y == 0.0 && stored.z == 0.0)
    return required || angleEdited ? fromAngle : stored;
  // The angle a reader takes from the axis, as DRW_MText::updateAngle()
  // does. An axis along Z alone, of a text that runs up a vertical face, is
  // an axis like any other: it reads as the angle of its two zeros, and the
  // direction of that angle is no replacement for it.
  const double read = std::atan2(stored.y, stored.x);
  const bool sameAngle = std::fabs(std::cos(read) - fromAngle.x) < 1.0e-9 &&
                         std::fabs(std::sin(read) - fromAngle.y) < 1.0e-9;
  return sameAngle ? stored : fromAngle;
}

// The handle the DWG being written has for the table record of a name, 0 if
// it has none: a DWG names a layer or a text style by the handle of its
// record, and the codec writes the handle of "0" or STANDARD for none.
inline std::uint32_t dwgWriteHandleByName(
    const std::map<std::string, std::uint32_t> &handles,
    const std::string &name) {
  const auto found = handles.find(normalizeDwgTableName(name));
  return found == handles.end() ? 0 : found->second;
}

// The name of the imported LTYPE record with this handle, or empty.
inline QString lineTypeNameForHandle(const RS_Graphic *graphic,
                              std::uint32_t handle) {
  if (graphic == nullptr || handle == 0)
    return {};
  return QString::fromStdString(
      graphic->dwgAdvancedMetadata().lineTypeNameForHandle(handle));
}

// Keep the marker first in the LibreCad group, as on the 2.2.1 branch.
constexpr auto manualPrintLayoutTag = "ManualPrintLayout";

inline std::size_t plotSettingsAppIndex(const DRW_PlotSettings &settings) {
  const auto &tags = settings.extData;
  return std::find_if(tags.begin(), tags.end(), [](const DRW_Variant *tag) {
    return tag && tag->code() == 1001 && tag->type() == DRW_Variant::STRING &&
           tag->content.s && *tag->content.s == "LibreCad";
  }) - tags.begin();
}

inline bool hasManualPrintLayout(const DRW_PlotSettings &settings) {
  const auto &tags = settings.extData;
  const auto index = plotSettingsAppIndex(settings) + 1;
  const auto *tag = index < tags.size() ? tags[index] : nullptr;
  return tag && tag->code() == 1000 && tag->type() == DRW_Variant::STRING &&
         tag->content.s && *tag->content.s == manualPrintLayoutTag;
}

inline bool setManualPrintLayout(DRW_PlotSettings &settings, bool manual) {
  if (manual == hasManualPrintLayout(settings))
    return true;
  auto &tags = settings.extData;
  const auto app = plotSettingsAppIndex(settings);
  if (manual) {
    if (app == tags.size() &&
        !settings.addExtData(std::make_unique<DRW_Variant>(1001, "LibreCad")))
      return false;
    if (!settings.addExtData(std::make_unique<DRW_Variant>(1000, manualPrintLayoutTag)))
      return false;
    std::rotate(tags.begin() + app + 1, tags.end() - 1, tags.end());
  } else {
    // The export copy owns its tags. Remove the app id only if now empty.
    delete tags[app + 1];
    tags.erase(tags.begin() + app + 1);
    if (app + 1 == tags.size() || (tags[app + 1] && tags[app + 1]->code() == 1001)) {
      delete tags[app];
      tags.erase(tags.begin() + app);
    }
  }
  return true;
}

template <typename T> bool hasNormalizedAxialExtrusion(const T &entity) {
  return entity.extPoint.x == 0.0 && entity.extPoint.y == 0.0 &&
         (entity.extPoint.z == 1.0 || entity.extPoint.z == -1.0);
}

inline bool projectPolylineOcsPoint(const DRW_Coord &normal, double elevation,
                             double x, double y, DRW_Coord &projected) {
  const double length = std::hypot(normal.x, normal.y, normal.z);
  if (!std::isfinite(length) || length == 0.0 || !std::isfinite(elevation) ||
      !std::isfinite(x) || !std::isfinite(y))
    return false;

  const DRW_Coord n{normal.x / length, normal.y / length, normal.z / length};
  DRW_Coord axisX;
  if (std::abs(n.x) < 0.015625 && std::abs(n.y) < 0.015625)
    axisX = {n.z, 0.0, -n.x};
  else
    axisX = {-n.y, n.x, 0.0};

  const double axisLength = std::hypot(axisX.x, axisX.y, axisX.z);
  if (!std::isfinite(axisLength) || axisLength == 0.0) return false;
  axisX = {axisX.x / axisLength, axisX.y / axisLength,
           axisX.z / axisLength};
  const DRW_Coord axisY{n.y * axisX.z - n.z * axisX.y,
                        n.z * axisX.x - n.x * axisX.z,
                        n.x * axisX.y - n.y * axisX.x};
  projected = {axisX.x * x + axisY.x * y + n.x * elevation,
               axisX.y * x + axisY.y * y + n.y * elevation,
               axisX.z * x + axisY.z * y + n.z * elevation};
  return std::isfinite(projected.x) && std::isfinite(projected.y) &&
         std::isfinite(projected.z);
}

inline QString layerExtAppName(const DRW_Variant *v) {
  if (v == nullptr || v->code() != 1001 || v->type() != DRW_Variant::STRING ||
      v->content.s == nullptr) {
    return {};
  }
  return QString::fromUtf8(v->content.s->c_str()).trimmed();
}

enum class LayerConstructionMarkerStatus { Absent, Valid, Malformed };

// A layer's construction marker is one complete 1001 application-data
// group.  Classify the complete group before applying its meaning so a bad
// marker cannot be mistaken for an absent marker and emitted a second time.
inline LayerConstructionMarkerStatus
classifyLayerConstructionMarker(const std::vector<DRW_Variant *> &extData) {
  bool foundLibreCadGroup = false;
  bool malformedLibreCadGroup = false;
  std::size_t validLibreCadGroups = 0;

  for (std::size_t start = 0; start < extData.size();) {
    const DRW_Variant *appId = extData[start];
    std::size_t end = start + 1;
    while (end < extData.size() &&
           (extData[end] == nullptr || extData[end]->code() != 1001)) {
      ++end;
    }

    const bool isLibreCad =
        layerExtAppName(appId).compare(QLatin1String("LibreCad"),
                                       Qt::CaseInsensitive) == 0;
    if (isLibreCad) {
      foundLibreCadGroup = true;
      // The layer marker has exactly one payload value: INTEGER 1.
      // Any extra, missing, null, or differently typed value makes the
      // recognized group malformed rather than silently ignorable.
      const bool valid = end == start + 2 && extData[start + 1] != nullptr &&
                         extData[start + 1]->code() == 1070 &&
                         extData[start + 1]->type() == DRW_Variant::INTEGER &&
                         extData[start + 1]->content.i == 1;
      if (valid)
        ++validLibreCadGroups;
      else
        malformedLibreCadGroup = true;
    }

    start = end;
  }

  if (!foundLibreCadGroup)
    return LayerConstructionMarkerStatus::Absent;
  if (malformedLibreCadGroup || validLibreCadGroups != 1)
    return LayerConstructionMarkerStatus::Malformed;
  return LayerConstructionMarkerStatus::Valid;
}

// Whether the curve a B-spline's control points, weights and knots draw over
// [knots[degree], knots[count]] ends where it starts.
inline bool splineCurveCloses(const RS_SplineData &data) {
  const size_t degree = data.degree;
  const size_t count = data.controlPoints.size();
  if (degree < 1 || count < degree + 1 || data.weights.size() != count ||
      data.knotslist.size() != count + degree + 1)
    return false;
  double scale = 1.0;
  for (const RS_Vector &p : data.controlPoints)
    scale = std::max({scale, std::abs(p.x), std::abs(p.y)});
  const RS_Vector start = RS_Spline::evaluateNURBS(data, data.knotslist[degree]);
  const RS_Vector end = RS_Spline::evaluateNURBS(data, data.knotslist[count]);
  return start.valid && end.valid && start.distanceTo(end) <= 1e-9 * scale;
}

// Whether the knot spacing repeats with the period of the count - degree
// distinct control points of a spline whose first degree control points are
// repeated at the end, which makes its curve a periodic one.
inline bool hasPeriodicKnots(const RS_SplineData &data, double tolerance) {
  const std::vector<double> &knots = data.knotslist;
  if (data.controlPoints.size() <= data.degree)
    return false;
  const size_t period = data.controlPoints.size() - data.degree;
  for (size_t i = 0; i + period + 1 < knots.size(); ++i) {
    const double spacing = knots[i + 1] - knots[i];
    const double repeated = knots[i + period + 1] - knots[i + period];
    if (std::abs(spacing - repeated) > tolerance)
      return false;
  }
  return true;
}

inline bool splineNeedsRawNetMarker(const RS_Spline &spline) {
  const RS_SplineData &data = spline.getData();
  const std::size_t count = data.controlPoints.size();
  if (!spline.isClosed())
    return data.degree == 2 && spline.validate();
  if (data.degree == 0 || data.degree >= count ||
      data.degree >= count - data.degree ||
      !spline.validate())
    return false;
  // This is the same tolerance the reader uses when no explicit knot
  // tolerance is serialized by the writer. The marker only helps the reader
  // recover a valid wrapped net that the legacy closure checks would reject.
  constexpr double knotTolerance = 2.0e-7;
  return !splineCurveCloses(data) || !hasPeriodicKnots(data, knotTolerance);
}

// The RS_Spline of a SPLINE entity, or of a spline edge of a hatch boundary:
// its control points with weights (weights[i] belongs to controllist[i]) and
// knots, control points + degree + 1 of them, or none for a clamped uniform
// knot vector.
//
// Whatever its closed (DXF group 70 bit 0) and periodic (bit 1) flags say, the
// spline is the curve that data draws over [knots[degree], knots[count]], and
// AutoCAD writes closed and periodic splines with a clamped knot vector and the
// last control point on the first. So the data is kept exactly, in the spline
// type that draws it:
//  - a closed or periodic spline with its first degree control points repeated
//    at the end and a periodic knot vector: WrappedClosed, which is that data;
//  - clamped knots: ClampedOpen, with the file's flags kept for the export while
//    the ends meet;
//  - other unclamped knots: Standard;
//  - anything else, such as knots clamped at one end only: clamped by knot
//    insertion, which keeps the curve.
// The exception is a closed or periodic spline whose curve does not close:
// one LibreCAD wrote closed without the repeated control points. Up to 2.2.0
// it wrote such a spline with clamped knots (uniform ones for a spline drawn
// in LibreCAD), which it ignored when drawing a closed spline: it drew the
// uniform periodic spline of the control points, so that is what the spline
// is read as. Since 75c48f9ac (not in 2.2.1, which writes the control points
// wrapped) it writes the first knots of the periodic knot vector, which are
// kept. Either way the spline is wrapped, as before.
//
// Closing every flagged spline with setClosed() instead wrapped the clamped
// control points of AutoCAD's closed splines into a periodic spline: another
// curve, and mostly one validate() rejects, so that update() drew nothing.
inline std::unique_ptr<RS_Spline> makeSplineFromDrw(RS_EntityContainer *parent,
                                             const DRW_Spline &source,
                                             const std::vector<double> &weights) {
  using SplineType = RS_SplineData::SplineType;
  const bool closedFlag = (source.flags & 0x1) != 0;
  const bool periodicFlag = (source.flags & 0x2) != 0;

  RS_SplineData data(source.degree, false);
  const double knotTolerance = (source.tolknot > 0.0) ? source.tolknot : 1e-7;
  for (const double k : source.knotslist)
    data.knotslist.push_back(k);
  for (size_t i = 0; i < source.controllist.size(); ++i) {
    if (const auto &control = source.controllist[i]) {
      data.controlPoints.emplace_back(control->x, control->y);
      data.weights.push_back(i < weights.size() ? weights[i] : 1.0);
    }
  }
  const size_t count = data.controlPoints.size();
  if (data.knotslist.empty() && count > data.degree)
    data.knotslist = LC_SplineHelper::knot(count, data.degree + 1);
  // Determine closure from the source knots using the declared tolerance, but
  // keep the original knot values: rounding changes the curve itself.
  RS_SplineData unrounded = data;
  if (!source.knotslist.empty())
    unrounded.knotslist = source.knotslist;
  const bool closes = splineCurveCloses(unrounded);

  auto spline =
      std::make_unique<RS_Spline>(parent, RS_SplineData(source.degree, false));
  RS_SplineData &kept = spline->getData();
  kept = data;
  const bool wrapped = spline->hasWrappedControlPoints();
  const auto keepAs = [&](SplineType type) {
    kept = data;
    kept.type = type;
    return spline->validate();
  };
  const auto finish = [&]() {
    if (!spline->isClosed() && closes) {
      kept.m_closedFlag = closedFlag;
      kept.m_periodicFlag = periodicFlag;
    }
    spline->calculateBorders();
    spline->update();
    return std::move(spline);
  };

  if ((closedFlag || periodicFlag) &&
      hasSupportedSplineRawNetMarker(source.extData) && wrapped &&
      count > 2 * data.degree && keepAs(SplineType::WrappedClosed))
    return finish();
  if ((closedFlag || periodicFlag) && closes && wrapped &&
      count > 2 * data.degree && hasPeriodicKnots(data, 2 * knotTolerance) &&
      keepAs(SplineType::WrappedClosed))
    return finish();
  if ((closedFlag || periodicFlag) && !closes) {
    // a spline LibreCAD wrote closed; clamped knots give way to uniform ones
    kept = data;
    kept.type = SplineType::Standard;
    if (count > data.degree &&
        data.knotslist[data.degree] - data.knotslist.front() <= knotTolerance)
      kept.knotslist =
          LC_SplineHelper::generateOpenUniformKnotVector(count, data.degree + 1);
    spline->setClosed(true);
    if (spline->isClosed() && spline->validate())
      return finish();
  }
  if (keepAs(SplineType::ClampedOpen))
    return finish();
  if (keepAs(SplineType::Standard))
    return finish();
  kept = data;
  if (!LC_SplineHelper::clampPreservingShape(kept) || !spline->validate()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "makeSplineFromDrw: no spline type accepts the data "
                    "(degree %zu, %zu control points, %zu knots)",
                    data.degree, count, data.knotslist.size());
    kept = data;
  }
  return finish();
}

inline DRW_Dictionary
dictionaryFromMetadata(const LC_DwgAdvancedMetadata::DictionaryRecord &record) {
  DRW_Dictionary dictionary;
  dictionary.handle = record.handle;
  dictionary.parentHandle = record.parentHandle;
  dictionary.cloning = record.cloning;
  dictionary.hardOwner = record.hardOwner;
  dictionary.name = record.name;
  dictionary.appData = record.appData;
  restoreTableEntryExtData(dictionary, record.extData);
  dictionary.reactorHandles = record.reactorHandles;
  dictionary.xDictHandle = record.xDictHandle;
  dictionary.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  dictionary.m_entries.reserve(record.entries.size());
  for (const auto &er : record.entries) {
    DRW_Dictionary::Entry entry;
    entry.m_name = er.name;
    entry.m_handle = er.handle;
    dictionary.m_entries.push_back(std::move(entry));
  }
  return dictionary;
}

inline DRW_Group groupFromMetadata(const LC_DwgAdvancedMetadata::GroupRecord &record) {
  DRW_Group group;
  group.handle = record.handle;
  group.parentHandle = record.parentHandle;
  group.appData = record.appData;
  restoreTableEntryExtData(group, record.extData);
  group.reactorHandles = record.reactorHandles;
  group.xDictHandle = record.xDictHandle;
  group.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  group.m_description = record.description;
  group.m_isUnnamed = record.isUnnamed;
  group.m_selectable = record.selectable;
  group.m_entityHandles = record.entityHandles;
  return group;
}

inline const char *backgroundRecordName(DRW_Background::Kind kind) {
  switch (kind) {
  case DRW_Background::Gradient:
    return "GRADIENTBACKGROUND";
  case DRW_Background::GroundPlane:
    return "GROUNDPLANEBACKGROUND";
  case DRW_Background::Image:
    return "IMAGEBACKGROUND";
  case DRW_Background::Ibl:
    return "IBLBACKGROUND";
  case DRW_Background::Skylight:
    return "SKYLIGHTBACKGROUND";
  case DRW_Background::Solid:
  default:
    return "SOLIDBACKGROUND";
  }
}

inline const char *renderSettingsRecordName(DRW_RenderSettings::Kind kind) {
  switch (kind) {
  case DRW_RenderSettings::Global:
    return "RENDERGLOBAL";
  case DRW_RenderSettings::Environment:
    return "RENDERENVIRONMENT";
  case DRW_RenderSettings::Entry:
    return "RENDERENTRY";
  case DRW_RenderSettings::RapidRT:
    return "RAPIDRTRENDERSETTINGS";
  case DRW_RenderSettings::MentalRay:
    return "MENTALRAYRENDERSETTINGS";
  case DRW_RenderSettings::Settings:
  default:
    return "RENDERSETTINGS";
  }
}

inline DRW_EvaluationGraph evaluationGraphFromMetadata(
    const LC_DwgAdvancedMetadata::EvaluationGraphRecord &record) {
  DRW_EvaluationGraph graph;
  graph.handle = record.handle;
  graph.parentHandle = record.parentHandle;
  graph.appData = record.appData;
  restoreTableEntryExtData(graph, record.extData);
  graph.reactorHandles = record.reactorHandles;
  graph.xDictHandle = record.xDictHandle;
  graph.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  graph.m_value96 = record.value96;
  graph.m_value97 = record.value97;
  graph.m_nodes = record.nodes;
  graph.m_edges = record.edges;
  return graph;
}

inline bool canWriteNativeEvaluationGraph(const DRW_EvaluationGraph &graph) {
  return graph.m_nodes.size() <= DRW_EvaluationGraph::kMaxEntries &&
         graph.m_edges.size() <= DRW_EvaluationGraph::kMaxEntries;
}

inline const char *sectionRecordName(DRW_Section::Kind kind) {
  return kind == DRW_Section::Settings ? "SECTIONSETTINGS" : "SECTIONMANAGER";
}

// Arbitrary-plane conics are projected to XY for display; unlike the axial
// sidecars above, this marker denotes geometry that is not a native 2D source.
constexpr const char *kConicOcsProjectionMarker = "LibreCAD_CONIC_OCS";

// HATCH boundary coordinates remain raw OCS in libdxfrw. Preserve the
// accompanying elevation/normal so the writer does not relabel them as WCS.
constexpr const char *kHatchExtrusionMarker = "LibreCAD_HATCH_EXTRUSION";

/** True if the X axis of the OCS points to the left, that is, the normal is -Z. */
inline bool isMirroredHatch(const DRW_Hatch &hatch) {
  constexpr double limit = 1.0 / 64.0;
  return std::abs(hatch.extPoint.x) < limit &&
         std::abs(hatch.extPoint.y) < limit && hatch.extPoint.z < 0.0;
}

/**
 * The angle of a pattern hatch after mirroring it at the Y axis. A pattern
 * itself is not mirrored, so choose the angle which mirrors the direction of
 * its first line family.
 */
inline double mirroredHatchAngle(const DRW_Hatch &hatch, double angle,
                                 bool legacyRadians = false) {
  if (hatch.solid != 0)
    return angle;
  // The line angles of files with legacy angles are not reliable.
  if (legacyRadians || hatch.patternLines.empty())
    return RS_Math::correctAngle(M_PI - angle);
  const double lineAngle = hatch.patternLines.front().angle;
  return RS_Math::correctAngle(M_PI - 2.0 * lineAngle + angle);
}

// IMAGE has no extrusion normal. Its insertion and pixel U/V vectors are WCS,
// while RS_Image exposes a 2D-editable frame, so retain their source Z values
// separately for native output.
constexpr const char *kImageFrameMarker = "LibreCAD_IMAGE_FRAME";

constexpr const char *kTextOcsMarker = "LibreCAD_TEXT_OCS";

constexpr const char *kMTextOcsMarker = "LibreCAD_MTEXT_OCS";

// RS_Insert expands its block into derived children and therefore cannot own
// imported ATTRIB entities directly. The rendered sibling text names its
// INSERT by lineage (RS_Entity::ownerLineage()) and is tagged with what a
// text does not model, so the writer can rebuild the native child sequence.
constexpr const char *kInsertAttribMarker = "LibreCAD_INSERT_ATTRIB";

constexpr const char *kInsertAttribMTextMarker = "LibreCAD_INSERT_ATTRIB_MTEXT";

constexpr const char *kInsertAttribMTextXDataMarker =
    "LibreCAD_INSERT_ATTRIB_MTEXT_XDATA";

constexpr const char *kInsertAttribMTextCommonMarker =
    "LibreCAD_INSERT_ATTRIB_MTEXT_COMMON";

constexpr int kInsertAttribMTextSchema = 3;

constexpr int kInsertAttribMTextXDataSchema = 1;

constexpr int kInsertAttribMTextCommonSchema = 2;

constexpr int kMaxInsertAttribMTextXDataValues = 4096;

constexpr int kMaxInsertAttribMTextReactors = 4096;

inline void appendTypeSidecar(RS_Entity *entity, const char *marker,
                       std::vector<std::shared_ptr<DRW_Variant>> payload);

// Append a type-fidelity sidecar (marker + payload variants) to whatever
// XDATA the entity already carries from setEntityAttributes().
inline void appendTypeSidecar(RS_Entity *entity, const char *marker,
                       std::vector<std::shared_ptr<DRW_Variant>> payload) {
  std::vector<std::shared_ptr<DRW_Variant>> ext;
  if (entity->hasDrwExtData())
    ext = entity->getDrwExtData();
  ext.push_back(std::make_shared<DRW_Variant>(1001, std::string(marker)));
  for (auto &p : payload)
    ext.push_back(std::move(p));
  entity->setDrwExtData(std::move(ext));
}

// The names under which a text keeps what it was read with as a block
// attribute.
inline bool isInsertAttribSidecarMarker(const std::string &marker) {
  return marker == kInsertAttribMarker || marker == kInsertAttribMTextMarker ||
         marker == kInsertAttribMTextXDataMarker ||
         marker == kInsertAttribMTextCommonMarker;
}

inline void removeInsertAttribSidecar(DRW_Entity &entity) {
  std::vector<std::shared_ptr<DRW_Variant>> filtered;
  bool inGroup = false;
  for (const auto &value : entity.extData) {
    if (value && value->code() == 1001 &&
        value->type() == DRW_Variant::STRING && value->content.s != nullptr) {
      inGroup = isInsertAttribSidecarMarker(value->c_str());
      if (inGroup)
        continue;
    }
    if (!inGroup)
      filtered.push_back(value);
  }
  entity.extData = std::move(filtered);
}

inline void appendTypeSidecar(RS_Entity *entity, const char *marker,
                       std::vector<std::shared_ptr<DRW_Variant>> payload);

inline bool projectConicToEllipse(const DRW_Coord &center, const DRW_Coord &axisU,
                           const DRW_Coord &axisV, const double start,
                           const double end, const bool full,
                           const bool sourceReversed,
                           RS_EllipseData &result) {
  const double values[]{center.x, center.y, center.z, axisU.x, axisU.y,
                        axisU.z, axisV.x, axisV.y, axisV.z, start, end};
  if (!std::all_of(std::begin(values), std::end(values),
                   [](double value) { return std::isfinite(value); }))
    return false;

  const double sxx = axisU.x * axisU.x + axisV.x * axisV.x;
  const double sxy = axisU.x * axisU.y + axisV.x * axisV.y;
  const double syy = axisU.y * axisU.y + axisV.y * axisV.y;
  const double majorEigenvalue =
      (sxx + syy + std::hypot(sxx - syy, 2.0 * sxy)) / 2.0;
  if (!std::isfinite(majorEigenvalue) || majorEigenvalue <= 0.0)
    return false;

  const double majorRadius = std::sqrt(majorEigenvalue);
  const double determinant = axisU.x * axisV.y - axisV.x * axisU.y;
  const double minorRadius = std::abs(determinant) / majorRadius;
  constexpr double relativeRankTolerance =
      1024.0 * std::numeric_limits<double>::epsilon();
  if (!std::isfinite(minorRadius) ||
      minorRadius <= relativeRankTolerance * majorRadius)
    return false;

  const double rotation = 0.5 * std::atan2(2.0 * sxy, sxx - syy);
  const double cosine = std::cos(rotation);
  const double sine = std::sin(rotation);
  const auto parameterAt = [&](double parameter) {
    const double x = axisU.x * std::cos(parameter) +
                     axisV.x * std::sin(parameter);
    const double y = axisU.y * std::cos(parameter) +
                     axisV.y * std::sin(parameter);
    const double majorCoordinate = (x * cosine + y * sine) / majorRadius;
    const double minorCoordinate = (-x * sine + y * cosine) / minorRadius;
    return std::atan2(minorCoordinate, majorCoordinate);
  };

  result = {RS_Vector{center.x, center.y},
            RS_Vector{majorRadius * cosine, majorRadius * sine},
            minorRadius / majorRadius, full ? 0.0 : parameterAt(start),
            full ? 0.0 : parameterAt(end),
            (determinant < 0.0) != sourceReversed};
  return std::isfinite(result.ratio) && result.ratio > 0.0 &&
         std::isfinite(result.angle1) && std::isfinite(result.angle2);
}

inline bool ocsBasis(const DRW_Coord &normal, DRW_Coord &axisX,
              DRW_Coord &axisY) {
  DRW_Coord x, y;
  if (!projectPolylineOcsPoint(normal, 0.0, 1.0, 0.0, x) ||
      !projectPolylineOcsPoint(normal, 0.0, 0.0, 1.0, y))
    return false;
  axisX = x;
  axisY = y;
  return true;
}

inline void appendConicProjectionMarker(RS_Entity *entity, int sourceKind,
                                 const DRW_Coord &normal,
                                 const DRW_Coord &center,
                                 const DRW_Coord &axisU,
                                 const DRW_Coord &axisV,
                                 double start, double end) {
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(1070, sourceKind));
  payload.push_back(std::make_shared<DRW_Variant>(1010, normal));
  payload.push_back(std::make_shared<DRW_Variant>(1011, center));
  payload.push_back(std::make_shared<DRW_Variant>(1012, axisU));
  payload.push_back(std::make_shared<DRW_Variant>(1013, axisV));
  payload.push_back(std::make_shared<DRW_Variant>(1040, start));
  payload.push_back(std::make_shared<DRW_Variant>(1041, end));
  appendTypeSidecar(entity, kConicOcsProjectionMarker, std::move(payload));
}

// DXF cannot hold these in a name.
inline bool isWritableLineTypeName(const QString &name) {
  return !name.contains(QLatin1Char('\r')) &&
         !name.contains(QLatin1Char('\n')) && !name.contains(QChar(u'\0'));
}

// A pen whose name means its own built-in, or cannot be written, uses the
// built-in's name.
inline QString lineTypeNameToWrite(const RS_Pen &pen) {
  if (pen.getLineTypeFoldId() != 0) {
    QString name = pen.getLineTypeName();
    if (isWritableLineTypeName(name))
      return name;
  }
  return LC_LineTypeNames::lineTypeToName(pen.getLineType());
}

} // namespace LC_FilterDxfrwDetail

#endif
