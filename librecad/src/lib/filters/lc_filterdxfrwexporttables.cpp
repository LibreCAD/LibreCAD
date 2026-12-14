/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export of line types, layers, UCSs, views, text styles, viewports and dimension styles.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

// DIMTALN is the only generated XDATA on a DIMSTYLE with a saved source
// record (the linetype producer below deliberately excludes such records).
// Replace its owned top-level 392/value pair, not the application's foreign
// payload. Keep one application delimiter even when repairing an older save
// that appended several copies. Other applications retain their exact order.
bool restoreDimStyleExtData(DRW_Dimstyle &destination,
                            const std::vector<DRW_Variant *> &source) {
  const auto isDimtaln = [](const DRW_Variant *value) {
    constexpr char app[] = "ACAD_DSTYLE_DIMTALN";
    return value != nullptr && value->code() == 1001 &&
           value->type() == DRW_Variant::STRING && value->content.s != nullptr &&
           value->content.s->size() == sizeof(app) - 1 &&
           std::equal(value->content.s->begin(), value->content.s->end(), app,
                      [](unsigned char a, unsigned char b) {
                        return std::toupper(a) == std::toupper(b);
                      });
  };
  const auto isOwnedPair = [](const DRW_Variant *key,
                              const DRW_Variant *value) {
    return key != nullptr && key->code() == 1070 &&
           key->type() == DRW_Variant::INTEGER && key->i_val() == 392 &&
           value != nullptr && value->code() == 1070 &&
           value->type() == DRW_Variant::INTEGER;
  };
  try {
    constexpr auto cap = DRW_TableEntry::kMaxExtendedDataItems;
    if (destination.extData.size() > cap ||
        source.size() > cap - destination.extData.size())
      return false;
    if (destination.extData.empty())
      return restoreTableEntryExtData(destination, source);
    // Refuse an unexpected producer layout rather than silently dropping it.
    if (destination.extData.size() != 3 || !isDimtaln(destination.extData[0]) ||
        !isOwnedPair(destination.extData[1], destination.extData[2]))
      return false;

    // Each source APPID is an independent brace scope. Validate owned scopes
    // before combining them, and reject null/orphan items before any copies.
    bool owned = false;
    std::size_t depth = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
      const DRW_Variant *value = source[i];
      if (value == nullptr || (i == 0 && value->code() != 1001))
        return false;
      if (value->code() == 1001) {
        if (depth != 0 || value->type() != DRW_Variant::STRING ||
            value->content.s == nullptr || value->content.s->empty())
          return false;
        owned = isDimtaln(value);
      } else if (owned && value->code() == 1002) {
        if (value->type() != DRW_Variant::STRING || value->content.s == nullptr)
          return false;
        if (*value->content.s == "{") {
          ++depth;
        } else if (*value->content.s == "}" && depth != 0) {
          --depth;
        } else {
          return false;
        }
      }
    }
    if (depth != 0)
      return false;

    DRW_Dimstyle merged;
    if (!restoreTableEntryExtData(merged, destination.extData))
      return false;
    // First collect foreign tails of DIMTALN under the generated delimiter;
    // then replay every other application without changing any of its items.
    for (const bool ownedPass : {true, false}) {
      owned = false;
      depth = 0;
      for (std::size_t i = 0; i < source.size(); ++i) {
        const DRW_Variant *value = source[i];
        if (value->code() == 1001) {
          owned = isDimtaln(value);
          depth = 0;
          if (owned)
            continue;
        }
        if (owned != ownedPass)
          continue;
        if (owned && depth == 0 && i + 1 < source.size() &&
            (value->code() == 1070 || value->code() == 1071) &&
            (value->type() == DRW_Variant::INTEGER ||
             value->type() == DRW_Variant::INTEGER64) &&
            source[i + 1]->code() != 1001 && source[i + 1]->code() != 1002) {
          // Keep unknown pairs atomic: a foreign pair's value can itself be
          // 392, and is not the key of the following pair.
          if (!isOwnedPair(value, source[i + 1]) &&
              (!merged.addExtData(std::make_unique<DRW_Variant>(*value)) ||
               !merged.addExtData(std::make_unique<DRW_Variant>(*source[i + 1]))))
            return false;
          ++i;
          continue;
        }
        if (owned && value->code() == 1002) {
          if (*value->content.s == "{")
            ++depth;
          else
            --depth;
        }
        if (!merged.addExtData(std::make_unique<DRW_Variant>(*value)))
          return false;
      }
    }
    // Both are fresh write-only entries, with no parser cursor. The temporary
    // takes ownership of the old generated items; saved metadata is untouched.
    destination.extData.swap(merged.extData);
    return true;
  } catch (...) {
    return false;
  }
}

// The record a list entry is written as: groups 73 and 40 follow the dashes.
DRW_LType lineTypeToDrw(const std::string &name, const std::string &description,
                        const std::vector<double> &pattern) {
  double length = 0.0;
  for (const double dash : pattern)
    length += std::fabs(dash);
  DRW_LType record;
  record.updateValues(name, description, static_cast<int>(pattern.size()),
                      length, pattern);
  return record;
}

// The archived record is reused while it agrees with the drawing's table.
// An explicit replacement also discards segments the drawing cannot model.
// Twin spellings keep their own records.
const LC_LineType *changedLineTypeDefinition(const RS_Graphic *graphic,
                                             const DRW_LType &archived) {
  if (graphic == nullptr)
    return nullptr;
  const LC_LineType *entry =
      graphic->findLineType(QString::fromUtf8(archived.name.c_str()));
  if (entry == nullptr ||
      normalizeDwgTableName(entry->name.toStdString()) !=
          normalizeDwgTableName(archived.name))
    return nullptr;
  if (entry->definitionReplaced ||
      entry->description != QString::fromUtf8(archived.desc.c_str()))
    return entry;
  if (entry->pattern.size() != archived.path.size())
    return entry;
  for (std::size_t i = 0; i < entry->pattern.size(); ++i) {
    if (entry->pattern[i] != archived.path[i])
      return entry;
  }
  return nullptr;
}

} // namespace

void RS_FilterDXFRW::writeLType(const UTF8STRING &lTypeName,
                                const UTF8STRING &ltDescription, int ltSize,
                                double ltLength,
                                const std::vector<double> &ltPath) {
  m_builtinLTypePaths[normalizeDwgTableName(lTypeName)] = ltPath;
  DRW_LType ltype;
  ltype.updateValues(lTypeName, ltDescription, ltSize, ltLength, ltPath);
  if (const auto *source =
          m_graphic->dwgAdvancedMetadata().findLineTypeTableEntryByName(
              lTypeName)) {
    if (source->path.empty() && source->segments.empty()) {
      if (!ltPath.empty()) {
        // A record that only names a built-in keeps its identity, not an
        // empty pattern: copy the table entry part and leave the dashes to
        // the literal.
        static_cast<DRW_TableEntry &>(ltype) = *source;
        if (!source->desc.empty())
          ltype.desc = source->desc;
      } else {
        ltype = *source;
      }
    } else if (const LC_LineType *changed =
                   changedLineTypeDefinition(m_graphic, *source)) {
      // The table's definition replaced the record's; the record's table
      // entry part still names the object the file references.
      ltype = lineTypeToDrw(changed->name.toStdString(),
                            changed->description.toStdString(),
                            changed->pattern);
      static_cast<DRW_TableEntry &>(ltype) = *source;
    } else {
      ltype = *source;
    }
  } else if (const auto *entry =
                 m_graphic->findLineType(QString::fromStdString(lTypeName));
             entry && (entry->pattern != ltPath ||
                       entry->description != QString::fromStdString(ltDescription))) {
    // A layer or block export has the drawing's definition but no archived
    // record. Emit it here since the built-in name is written only once.
    ltype = lineTypeToDrw(entry->name.toStdString(),
                          entry->description.toStdString(), entry->pattern);
  }
  m_builtinLTypeNames.insert(normalizeDwgTableName(lTypeName));
  (void)writeLTypeRecord(ltype);
}

bool RS_FilterDXFRW::writeLTypeRecord(DRW_LType &ltype) {
  if (m_dwgW) {
    if (hasDxfTableAppDataUnsupportedByDwg(ltype)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot convert DXF LTYPE "
                      "application data to DWG");
      m_writeFailed = true;
      return false;
    }
    const std::uint32_t sourceHandle = ltype.handle;
    if (m_dwgW->addLType(&ltype) && ltype.handle != 0 &&
        stageDwgTableRecordIdentity(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                        DwgWriteSourceKind::TableRecord,
                                    sourceHandle, ltype.handle)) {
      m_dwgWriteLTypeHandleByName[normalizeDwgTableName(ltype.name)] =
          ltype.handle;
      return true;
    }
    m_writeFailed = true;
    return false;
  }
  return noteDxfWrite(m_dxfW->writeLineType(&ltype));
}

void RS_FilterDXFRW::writeLTypes() {
  m_builtinLTypeNames.clear();
  m_builtinLTypePaths.clear();
  for (const auto &row : LC_LineTypeNames::builtinMetrics()) {
    writeLType(LC_LineTypeNames::lineTypeToName(row.type).toStdString(),
               row.description, static_cast<int>(row.pattern.size()),
               row.length, row.pattern);
  }
  // Imported LTYPE records that are not part of the built-in table above are
  // re-emitted as they came in; writeLType() records the built-in names so a
  // new built-in type cannot end up written twice.
  std::set<std::string> emittedNames = m_builtinLTypeNames;
  const auto &records =
      m_graphic->dwgAdvancedMetadata().lineTypeTableEntries();
  // What the list calls each record, as addLType() read it: bytes that are
  // not UTF-8 make it another spelling than the record's.
  std::set<std::string> listedNames;
  std::set<std::string> dashedNames;
  for (const auto &entry : records) {
    const std::string listed =
        QString::fromUtf8(entry.first.c_str()).toStdString();
    listedNames.insert(normalizeDwgTableName(listed));
    if (!entry.second.path.empty())
      dashedNames.insert(listed);
  }
  for (const auto &entry : records) {
    // The archive keeps every record the file had, and the table is what the
    // drawing holds now: a removed name takes its records, twins included.
    if (m_graphic->isLineTypeRemoved(
            QString::fromUtf8(entry.first.c_str())))
      continue;
    if (!emittedNames.insert(normalizeDwgTableName(entry.first)).second)
      continue;
    DRW_LType ltype = entry.second;
    if (const auto *changed = changedLineTypeDefinition(m_graphic, ltype);
        changed != nullptr && !changed->definitionReplaced &&
        changed->pattern == ltype.path) {
      ltype.desc = changed->description.toStdString();
    } else if (ltype.path.empty() && ltype.segments.empty()) {
      // A record that only names a line type takes the dashes an insert or
      // a paste or a reload gave its entry: the entry is spelt as the
      // record and no record gave it those dashes. It is rebuilt around
      // its own table entry part, because a parsed group 73 pins the size.
      if (changed != nullptr && !changed->pattern.empty() &&
          dashedNames.count(changed->name.toStdString()) == 0) {
        const auto description =
            changed->description == QString::fromUtf8(ltype.desc.c_str())
                ? ltype.desc
                : changed->description.toStdString();
        DRW_LType dashed =
            lineTypeToDrw(ltype.name, description, changed->pattern);
        static_cast<DRW_TableEntry &>(dashed) = ltype;
        dashed.alignment = ltype.alignment;
        dashed.xrefBlockHandle = ltype.xrefBlockHandle;
        ltype = dashed;
      }
    } else if (changed != nullptr) {
      // The table's definition replaced the record's; the record's table
      // entry part still names the object the file references.
      DRW_LType rewritten =
          lineTypeToDrw(changed->name.toStdString(),
                        changed->description.toStdString(), changed->pattern);
      static_cast<DRW_TableEntry &>(rewritten) = ltype;
      rewritten.alignment = ltype.alignment;
      rewritten.xrefBlockHandle = ltype.xrefBlockHandle;
      ltype = rewritten;
    }
    (void)writeLTypeRecord(ltype);
  }
  // An entry no record backs, brought in by an insert or a paste, gets a
  // record of its own, spelt and described as the entry is.
  for (unsigned i = 0; i < m_graphic->countLineTypes(); ++i) {
    const LC_LineType *lineType = m_graphic->lineTypeAt(i);
    if (!isWritableLineTypeName(lineType->name))
      continue;
    const std::string key =
        normalizeDwgTableName(lineType->name.toStdString());
    if (listedNames.count(key) != 0 || !emittedNames.insert(key).second)
      continue;
    DRW_LType record = lineTypeToDrw(lineType->name.toStdString(),
                                     lineType->description.toStdString(),
                                     lineType->pattern);
    (void)writeLTypeRecord(record);
  }
  // A name that only a pen, a layer or a style gives still needs a record.
  // It gets the dashes of the list entry its name folds to, else those of
  // the built-in it is drawn as, which are none for a name LibreCAD does not
  // know. These records only add to the ones above.
  // Blanks around a string do not make another name: pens have none, so
  // names without them go first, and a padded one adds a record only for a
  // name that has none yet.
  std::vector<QString> names = m_graphic->referencedLineTypeNames();
  std::stable_partition(names.begin(), names.end(), [](const QString &name) {
    return name.trimmed() == name;
  });
  for (const QString &name : names) {
    if (!isWritableLineTypeName(name))
      continue;
    const std::string utf8 = name.toStdString();
    const std::string trimmed =
        normalizeDwgTableName(name.trimmed().toStdString());
    if (emittedNames.count(trimmed) != 0 ||
        !emittedNames.insert(normalizeDwgTableName(utf8)).second)
      continue;
    emittedNames.insert(trimmed);
    const LC_LineType *entry = m_graphic->findLineType(name);
    std::vector<double> path;
    if (entry != nullptr && !entry->pattern.empty()) {
      path = entry->pattern;
    } else {
      const std::string family = normalizeDwgTableName(
          LC_LineTypeNames::lineTypeToName(
              LC_LineTypeNames::nameToLineType(name))
              .toStdString());
      const auto literal = m_builtinLTypePaths.find(family);
      if (literal != m_builtinLTypePaths.end())
        path = literal->second;
    }
    DRW_LType marker = lineTypeToDrw(utf8, "", path);
    (void)writeLTypeRecord(marker);
  }
}

void RS_FilterDXFRW::writeLayers() {
  DRW_Layer lay;
  RS_LayerList *ll = m_graphic->getLayerList();
  int exact_rgb;
  for (unsigned int i = 0; i < ll->count(); i++) {
    lay.reset();
    RS_Layer *l = ll->at(i);
    RS_Pen pen = l->getPen();
    lay.name = l->getName().toUtf8().data();
    lay.color = LC_ColorNumbers::colorToNumber(pen.getColor(), &exact_rgb);
    lay.color24 = exact_rgb;
    lay.lWeight = widthToNumber(pen.getWidth());
    lay.lineType = lineTypeNameToWrite(pen).toStdString();
    lay.flags = 0x00;
    if (l->isFrozen()) {
      // hidden: frozen, turned off (a negative colour) or both, as the layer
      // was read; AutoCAD does not freeze the current layer, so that one is
      // turned off
      const RS_Layer::HiddenAs hiddenAs = l == m_graphic->getActiveLayer()
                                              ? RS_Layer::HiddenAs::Off
                                              : l->getHiddenAs();
      if (hiddenAs != RS_Layer::HiddenAs::Off) {
        lay.flags |= 0x01;
      }
      if (hiddenAs != RS_Layer::HiddenAs::Frozen) {
        lay.color = (lay.color > 0 && lay.color < 256) ? -lay.color : -7;
      }
    }
    if (l->isLocked()) {
      lay.flags |= 0x04;
    }
    lay.plotF = l->isPrint();
    if (const auto *sourceLayer =
            m_graphic->dwgAdvancedMetadata().findLayerTableEntryByName(
                lay.name)) {
      if (m_dwgW != nullptr &&
          hasDxfTableAppDataUnsupportedByDwg(*sourceLayer)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot convert DXF LAYER "
                        "application data to DWG");
        m_writeFailed = true;
        continue;
      }
      if (!restoreTableEntryExtData(lay, sourceLayer->extData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore DXF LAYER "
                        "XDATA");
        m_writeFailed = true;
        continue;
      }
      lay.appData = sourceLayer->appData;
      lay.reactorHandles = sourceLayer->reactorHandles;
      lay.xDictHandle = sourceLayer->xDictHandle;
      lay.handle = sourceLayer->handle;
    }
    if (l->isConstruction() && classifyLayerConstructionMarker(lay.extData) ==
                                   LayerConstructionMarkerStatus::Absent) {
      try {
        if (!lay.addExtData(std::make_unique<DRW_Variant>(1001, "LibreCad")) ||
            !lay.addExtData(std::make_unique<DRW_Variant>(1070, 1))) {
          m_writeFailed = true;
        }
      } catch (...) {
        m_writeFailed = true;
      }
      // RS_DEBUG->print(RS_Debug::D_WARNING, "RS_FilterDXF::writeLayers: layer
      // %s saved as construction layer", lay.name.c_str());
    }
    if (m_dwgW) {
      const std::uint32_t sourceHandle = lay.handle;
      if (!m_dwgW->addLayer(&lay) ||
          !stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                       sourceHandle, lay.handle))
        m_writeFailed = true;
      else
        m_dwgWriteLayerHandleByName[normalizeDwgTableName(lay.name)] =
            lay.handle;
    } else {
      // The plot style (390) is named only if its placeholder is written.
      lay.handlePlotS.clear();
      if (const auto *sourceLayer =
              m_graphic->dwgAdvancedMetadata().findLayerTableEntryByName(
                  lay.name)) {
        std::uint32_t plotStyle = sourceLayer->plotStyleHandle.ref;
        if (plotStyle == 0 && !sourceLayer->handlePlotS.empty())
          plotStyle = static_cast<std::uint32_t>(
              std::strtoul(sourceLayer->handlePlotS.c_str(), nullptr, 16));
        if (plotStyle != 0 && m_dxfEmittedObjectHandles.count(plotStyle) != 0)
          lay.handlePlotS =
              m_dxfW->toHexStrHandle(m_dxfW->remapHandle(plotStyle));
      }
      noteDxfWrite(m_dxfW->writeLayer(&lay));
    }
  }
}

void RS_FilterDXFRW::writeUCSs() {
  LC_UCSList *vl = m_graphic->getUCSList();
  DRW_UCS ucs;
  for (unsigned int i = 1; i < vl->count(); i++) {
    ucs.reset();

    const LC_UCS *u = vl->at(i);
    if (u->isTemporary()) {
      // temporary ucs without name are not persistent
      continue;
    }
    ucs.name = u->getName().toUtf8().data();
    ucs.origin.x = u->getOrigin().x;
    ucs.origin.y = u->getOrigin().y;
    ucs.origin.z = u->getOrigin().z;

    ucs.xAxisDirection.x = u->getXAxis().x;
    ucs.xAxisDirection.y = u->getXAxis().y;
    ucs.xAxisDirection.z = u->getXAxis().z;

    ucs.yAxisDirection.x = u->getYAxis().x;
    ucs.yAxisDirection.y = u->getYAxis().y;
    ucs.yAxisDirection.z = u->getYAxis().z;

    ucs.orthoOrigin.x = u->getOrthoOrigin().x;
    ucs.orthoOrigin.y = u->getOrthoOrigin().y;
    ucs.orthoOrigin.z = u->getOrthoOrigin().z;

    ucs.orthoType = u->getOrthoType();
    ucs.elevation = u->getElevation();

    const auto *ucsMetadata =
        m_graphic->dwgAdvancedMetadata().findUcsByName(ucs.name);
    if (ucsMetadata != nullptr) {
      if (m_dwgW != nullptr &&
          (hasCustomDxfApplicationGroups(ucsMetadata->appData) ||
           !ucsMetadata->extData.empty())) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot convert DXF UCS "
                        "application data or XDATA to DWG");
        m_writeFailed = true;
        continue;
      }
      if (!restoreTableEntryExtData(ucs, ucsMetadata->extData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore DXF UCS "
                        "XDATA");
        m_writeFailed = true;
        continue;
      }
      ucs.appData = ucsMetadata->appData;
      ucs.reactorHandles = ucsMetadata->reactorHandles;
      ucs.xDictHandle = ucsMetadata->xDictHandle;
    }

    if (m_dwgW) {
      if (ucsMetadata != nullptr)
        ucs.handle = ucsMetadata->handle;
      const std::uint32_t sourceHandle = ucs.handle;
      if (!m_dwgW->addUCS(&ucs)) {
        m_writeFailed = true;
        continue;
      }
      if (sourceHandle != 0 && ucs.handle != 0) {
        const auto [it, inserted] =
            m_dwgWriteUcsHandleRemap.emplace(sourceHandle, ucs.handle);
        if (!inserted && it->second != ucs.handle) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: duplicate DWG UCS handle 0x%X",
                          sourceHandle);
          m_writeFailed = true;
        }
      }
      if (!stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                       sourceHandle, ucs.handle))
        m_writeFailed = true;
    } else {
      noteDxfWrite(m_dxfW->writeUCS(&ucs));
    }
  }
}

void RS_FilterDXFRW::writeViews() {
  LC_ViewList *vl = m_graphic->getViewList();
  DRW_View vie;
#ifdef DWGSUPPORT
  struct PendingOptionalDrop {
    std::uint32_t targetSourceHandle = 0;
    DwgWriteReferenceStatus targetStatus = DwgWriteReferenceStatus::Missing;
    DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
    const char *referenceName = nullptr;
    std::uint32_t referenceOrdinal = 0;
    const char *reason = nullptr;
  };
  const auto isDropped = [](DwgWriteReferenceStatus status) {
    return status == DwgWriteReferenceStatus::Missing ||
           status == DwgWriteReferenceStatus::Ambiguous ||
           status == DwgWriteReferenceStatus::Suppressed;
  };
  auto remapDwgObjectReference = [this, &isDropped](
                                     std::uint32_t sourceHandle,
                                     const char *referenceKind,
                                     std::vector<PendingOptionalDrop> &drops) {
    std::uint32_t outputHandle = 0;
    const DwgWriteReferenceStatus status =
        resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
    if (isDropped(status)) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          status == DwgWriteReferenceStatus::Ambiguous
              ? "RS_FilterDXFRW: dropping ambiguous DWG %s target 0x%X"
              : "RS_FilterDXFRW: dropping dangling DWG %s target 0x%X",
          referenceKind, sourceHandle);
      drops.push_back(
          {sourceHandle, status, DwgWriteSourceKind::Object, referenceKind, 0,
           status == DwgWriteReferenceStatus::Ambiguous ? "ambiguous target"
                                                        : "missing target"});
      return std::uint32_t{0};
    }
    return outputHandle;
  };
  auto remapDwgUcsReference =
      [this, &isDropped](std::uint32_t sourceHandle, const char *referenceKind,
                         std::vector<PendingOptionalDrop> &drops) {
        std::uint32_t outputHandle = 0;
        const DwgWriteReferenceStatus status = resolveDwgWriteTableRecordHandle(
            sourceHandle, m_dwgWriteUcsHandleRemap, &outputHandle);
        if (status == DwgWriteReferenceStatus::Reserved) {
          return outputHandle;
        }
        if (isDropped(status)) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              status == DwgWriteReferenceStatus::Ambiguous
                  ? "RS_FilterDXFRW: dropping ambiguous DWG %s target 0x%X"
                  : "RS_FilterDXFRW: dropping dangling DWG %s target 0x%X",
              referenceKind, sourceHandle);
          drops.push_back({sourceHandle, status,
                           DwgWriteSourceKind::TableRecord, referenceKind, 0,
                           status == DwgWriteReferenceStatus::Ambiguous
                               ? "ambiguous target"
                               : "missing target"});
          return std::uint32_t{0};
        }
        return outputHandle;
      };
#endif
  for (unsigned int i = 0; i < vl->count(); i++) {
    vie.reset();
#ifdef DWGSUPPORT
    std::vector<PendingOptionalDrop> optionalDrops;
#endif
    LC_View *view = vl->at(i);
    vie.name = view->getName().toUtf8().data();
    vie.center.x = view->getCenter().x;
    vie.center.y = view->getCenter().y;
    vie.center.z = view->getCenter().z;

    vie.targetPoint.x = view->getTargetPoint().x;
    vie.targetPoint.y = view->getTargetPoint().y;
    vie.targetPoint.z = view->getTargetPoint().z;

    vie.size.x = view->getSize().x;
    vie.size.y = view->getSize().y;
    vie.size.z = view->getSize().z;

    vie.frontClippingPlaneOffset = view->getFrontClippingPlaneOffset();
    vie.backClippingPlaneOffset = view->getBackClippingPlaneOffset();
    vie.lensLen = view->getLensLen();
    vie.flags = view->getFlags();
    vie.viewMode = view->getViewMode();

    vie.viewDirectionFromTarget.x = view->getViewDirection().x;
    vie.viewDirectionFromTarget.y = view->getViewDirection().y;
    vie.viewDirectionFromTarget.z = view->getViewDirection().z;

    vie.cameraPlottable = view->isCameraPlottable();
    vie.renderMode = view->getRenderMode();

    vie.twistAngle = view->getTwistAngle();

    if (view->isHasUCS()) {
      vie.hasUCS = true;
      LC_UCS *ucs = view->getUCS();
      vie.ucsOrigin.x = ucs->getOrigin().x;
      vie.ucsOrigin.y = ucs->getOrigin().y;
      vie.ucsOrigin.z = ucs->getOrigin().z;

      vie.ucsOrthoType = ucs->getOrthoType();
      vie.ucsElevation = ucs->getElevation();

      vie.ucsXAxis.x = ucs->getXAxis().x;
      vie.ucsXAxis.y = ucs->getXAxis().y;
      vie.ucsXAxis.z = ucs->getXAxis().z;

      vie.ucsYAxis.x = ucs->getYAxis().x;
      vie.ucsYAxis.y = ucs->getYAxis().y;
      vie.ucsYAxis.z = ucs->getYAxis().z;

      // fixme - complete - base UCS_ID and Named UCS_ID support. That's might
      // be necessary to support views/UCS created outside of LibreCAD. Return
      // to this after normal support of UCS.
      //            vie.namedUCS_ID = ucs.
      //            vie.baseUCS_ID = ucs.
    }
    const auto *viewMetadata =
        m_graphic->dwgAdvancedMetadata().findViewByName(vie.name);
    if (viewMetadata) {
      if (m_dwgW != nullptr &&
          (hasCustomDxfApplicationGroups(viewMetadata->appData) ||
           !viewMetadata->extData.empty())) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot convert DXF VIEW "
                        "application data or XDATA to DWG");
        m_writeFailed = true;
        continue;
      }
      if (!restoreTableEntryExtData(vie, viewMetadata->extData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore DXF VIEW "
                        "XDATA");
        m_writeFailed = true;
        continue;
      }
      vie.handle = viewMetadata->handle;
      vie.appData = viewMetadata->appData;
      vie.reactorHandles = viewMetadata->reactorHandles;
      vie.xDictHandle = viewMetadata->xDictHandle;
      vie.namedUCS_ID = viewMetadata->namedUcsHandle;
      vie.baseUCS_ID = viewMetadata->baseUcsHandle;
      vie.m_useDefaultLights = viewMetadata->useDefaultLights;
      vie.m_defaultLightingType = viewMetadata->defaultLightingType;
      vie.m_brightness = viewMetadata->brightness;
      vie.m_contrast = viewMetadata->contrast;
      vie.m_ambientColor = viewMetadata->ambientColor;
      vie.m_backgroundHandle = viewMetadata->backgroundHandle;
      vie.m_visualStyleHandle = viewMetadata->visualStyleHandle;
      vie.m_sunHandle = viewMetadata->sunHandle;
      vie.m_liveSectionHandle = viewMetadata->liveSectionHandle;
#ifdef DWGSUPPORT
      if (m_dwgW != nullptr) {
        vie.namedUCS_ID = remapDwgUcsReference(vie.namedUCS_ID,
                                               "VIEW named UCS", optionalDrops);
        vie.baseUCS_ID = remapDwgUcsReference(vie.baseUCS_ID, "VIEW base UCS",
                                              optionalDrops);
        vie.m_backgroundHandle = remapDwgObjectReference(
            vie.m_backgroundHandle, "VIEW background", optionalDrops);
        vie.m_visualStyleHandle = remapDwgObjectReference(
            vie.m_visualStyleHandle, "VIEW visual style", optionalDrops);
        vie.m_sunHandle =
            remapDwgObjectReference(vie.m_sunHandle, "VIEW sun", optionalDrops);
        vie.m_liveSectionHandle = remapDwgObjectReference(
            vie.m_liveSectionHandle, "VIEW live section", optionalDrops);
      }
#endif
    }
    if (m_dwgW != nullptr) {
      const std::uint32_t sourceHandle = vie.handle;
      if (!m_dwgW->addView(&vie)) {
        m_writeFailed = true;
        continue;
      }
      if (sourceHandle != 0 && vie.handle != 0) {
        const auto [it, inserted] =
            m_dwgWriteViewHandleRemap.emplace(sourceHandle, vie.handle);
        if (!inserted && it->second != vie.handle) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: duplicate DWG VIEW handle 0x%X",
                          sourceHandle);
          m_writeFailed = true;
        }
      }
      if (!stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                       sourceHandle, vie.handle)) {
        m_writeFailed = true;
      } else {
        for (const PendingOptionalDrop &drop : optionalDrops) {
          if (!recordDwgWriteOptionalDrop(
                  DwgWriteSourceKind::TableRecord, sourceHandle, vie.handle,
                  drop.referenceName, drop.referenceOrdinal, drop.targetKind,
                  drop.targetSourceHandle, drop.targetStatus,
                  m_dwgW->getVersion(), "DWG VIEWS", drop.reason)) {
            m_writeFailed = true;
            break;
          }
        }
      }
    } else {
      noteDxfWrite(m_dxfW->writeView(&vie));
    }
  }
}

void RS_FilterDXFRW::writeTextstyles() {
  QHash<QString, QString> styles;
  QString sty;
  // Find fonts used by text entities in drawing
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*m_graphic, RS2::ResolveNone}.entities()) {
    if (!e->isDeleted()) {
      auto rtti = e->rtti();
      switch (rtti) {
      case RS2::EntityMText:
        sty = static_cast<RS_MText *>(e)->getStyle();
        break;
      case RS2::EntityText:
        sty = static_cast<RS_Text *>(e)->getStyle();
        break;
      default:
        if (RS2::isDimensionalEntity(rtti)) {
          auto dim = dynamic_cast<RS_Dimension *>(e);
          if (dim != nullptr) {
            auto styleOverride = dim->getDimStyleOverride();
            if (styleOverride != nullptr) {
              auto dimTextStyle = styleOverride->text()->style();
              sty = dimTextStyle;
            }
          }
        } else {
          sty.clear();
        }
        break;
      }
      if (!sty.isEmpty() && !styles.contains(sty)) {
        styles.insert(sty, sty);
      }
    }
  }
  // Find fonts used by text entities in blocks
  RS_Block *blk;
  for (unsigned i = 0; i < m_graphic->countBlocks(); i++) {
    blk = m_graphic->blockAt(i);
    for (RS_Entity *e :
         lc::LC_ContainerTraverser{*blk, RS2::ResolveNone}.entities()) {
      if (!e->isDeleted()) {
        RS2::EntityType rtti = e->rtti();
        switch (rtti) {
        case RS2::EntityMText:
          sty = static_cast<RS_MText *>(e)->getStyle();
          break;
        case RS2::EntityText:
          sty = static_cast<RS_Text *>(e)->getStyle();
          break;
        default:
          if (RS2::isDimensionalEntity(rtti)) {
            auto dim = dynamic_cast<RS_Dimension *>(e);
            if (dim != nullptr) {
              auto styleOverride = dim->getDimStyleOverride();
              if (styleOverride != nullptr) {
                auto dimTextStyle = styleOverride->text()->style();
                sty = dimTextStyle;
              }
            }
          } else {
            sty.clear();
          }

          break;
        }
        if (!sty.isEmpty() && !styles.contains(sty)) {
          styles.insert(sty, sty);
        }
      }
    }
  }

  auto dimStyleList = m_graphic->getDimStyleList();

  for (const auto ds : *dimStyleList->getStylesList()) {
    sty = ds->text()->style();
    if (!sty.isEmpty() && !styles.contains(sty)) {
      styles.insert(sty, sty);
    }
  }

  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  std::set<std::string> emittedNames;
  DRW_Textstyle ts;
  if (const auto *source = metadata.findTextStyleTableEntryByName("STANDARD")) {
    ts = *source;
  } else {
    ts.name = "STANDARD";
    ts.font = "txt";
  }
  emittedNames.insert(normalizeDwgTableName(ts.name));
  (void)writeTextStyleRecord(ts);

  for (const auto &entry : metadata.textStyleTableEntries()) {
    if (!emittedNames.insert(normalizeDwgTableName(entry.first)).second)
      continue;
    ts = entry.second;
    (void)writeTextStyleRecord(ts);
  }
  for (const auto &[handle, source] : metadata.textStyles()) {
    if (source.name.empty() && (source.flags & 1) != 0) {
      ts = source;
      (void)writeTextStyleRecord(ts);
    }
  }
  QHash<QString, QString>::const_iterator it = styles.constBegin();
  while (it != styles.constEnd()) {
    if (!emittedNames.insert(normalizeDwgTableName(it.key().toStdString()))
             .second) {
      ++it;
      continue;
    }
    ts.reset();
    ts.name = (it.key()).toStdString();
    ts.font = it.value().toStdString();
    (void)writeTextStyleRecord(ts);
    ++it;
  }
}

bool RS_FilterDXFRW::writeTextStyleRecord(DRW_Textstyle &textStyle) {
  if (const auto path = m_shapeFileResolvedPaths.find(textStyle.handle);
      path != m_shapeFileResolvedPaths.end()) {
    textStyle.font = path->second.toStdString();
  }
  if (m_dwgW != nullptr) {
    if (hasDxfTableAppDataUnsupportedByDwg(textStyle)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot convert DXF STYLE "
                      "application data to DWG");
      m_writeFailed = true;
      return false;
    }
    const std::uint32_t sourceHandle = textStyle.handle;
    if (m_dwgW->addTextstyle(&textStyle) && textStyle.handle != 0 &&
        stageDwgTableRecordIdentity(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                        DwgWriteSourceKind::TableRecord,
                                    sourceHandle, textStyle.handle)) {
      if (!textStyle.name.empty())
        m_dwgWriteTextStyleHandleByName[normalizeDwgTableName(textStyle.name)] =
            textStyle.handle;
      return true;
    }
    m_writeFailed = true;
    return false;
  }
  return noteDxfWrite(m_dxfW->writeTextstyle(&textStyle));
}

void RS_FilterDXFRW::writeVports() {
  DRW_Vport vp;
  vp.name = "*Active";
  m_graphic->isGridOn() ? vp.grid = 1 : vp.grid = 0;
  RS_Vector spacing =
      m_graphic->getVariableVector("$GRIDUNIT", RS_Vector(0.0, 0.0));
  vp.gridBehavior = 3;
  vp.gridSpacing.x = spacing.x;
  vp.gridSpacing.y = spacing.y;
  vp.snapStyle = m_graphic->isIsometricGrid();
  vp.snapIsopair = m_graphic->getIsoView();
  if (vp.snapIsopair > 2) {
    vp.snapIsopair = 0;
  }
  if (fabs(spacing.x) < 1.0e-6) {
    vp.gridBehavior = 7; // auto
    vp.gridSpacing.x = 10;
  }
  if (fabs(spacing.y) < 1.0e-6) {
    vp.gridBehavior = 7; // auto
    vp.gridSpacing.y = 10;
  }
  RS_GraphicView *gv = m_graphic->getGraphicView();
  if (gv) {
    LC_GraphicViewport *viewport = gv->getViewPort();
    RS_Vector fac = viewport->getFactor();
    vp.height = gv->getHeight() / fac.y;
    vp.ratio = (double)gv->getWidth() / (double)gv->getHeight();
    vp.center.x = (gv->getWidth() - viewport->getOffsetX()) / (fac.x * 2.0);
    vp.center.y = (gv->getHeight() - viewport->getOffsetY()) / (fac.y * 2.0);
  }
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  if (const auto *activeVport = metadata.findVportTableEntryByName(vp.name)) {
    const bool hasUnsupportedAppData =
        hasCustomDxfApplicationGroups(activeVport->appData);
    if (m_dwgW != nullptr && hasUnsupportedAppData) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: dropping unsupported DXF VPORT "
                      "application data while writing DWG");
    }
    if (!restoreTableEntryExtData(vp, activeVport->extData)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot restore DXF VPORT "
                      "XDATA");
      m_writeFailed = true;
      return;
    }
    if (!hasUnsupportedAppData)
      vp.appData = activeVport->appData;
    vp.reactorHandles = activeVport->reactorHandles;
    vp.xDictHandle = activeVport->xDictHandle;
    vp.handle = activeVport->handle;
  }
  if (m_dwgW) {
    struct PendingOptionalDrop {
      std::uint32_t targetSourceHandle = 0;
      DwgWriteReferenceStatus targetStatus = DwgWriteReferenceStatus::Missing;
      DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
      const char *referenceName = nullptr;
      std::uint32_t referenceOrdinal = 0;
      const char *reason = nullptr;
    };
    const auto isDropped = [](DwgWriteReferenceStatus status) {
      return status == DwgWriteReferenceStatus::Missing ||
             status == DwgWriteReferenceStatus::Ambiguous ||
             status == DwgWriteReferenceStatus::Suppressed;
    };
    const auto dropReason = [](DwgWriteReferenceStatus status) {
      return status == DwgWriteReferenceStatus::Ambiguous ? "ambiguous target"
             : status == DwgWriteReferenceStatus::Suppressed
                 ? "suppressed target"
                 : "missing target";
    };
    const bool hasViewportEntityReferences = std::any_of(
        metadata.viewportEntityHeaders().cbegin(),
        metadata.viewportEntityHeaders().cend(), [](const auto &record) {
          return record.replayState ==
                     LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
                 record.viewportEntityHandle != 0;
        });
    // Entity handles are allocated while blocks are written, but VPH
    // records are queued from this earlier table callback. Precompute the
    // entity remap only when a VPH actually refers to an entity, so the
    // reference is stable without changing ordinary save allocation.
    if (m_dwgW->getVersion() >= DRW::AC1015 && hasViewportEntityReferences) {
      prepareDwgEntityHandleMap();
    }
    const std::uint32_t sourceHandle = vp.handle;
    if (!m_dwgW->addVport(&vp)) {
      m_writeFailed = true;
      return;
    }
    m_dwgWriteVportHandleRemap[DRW_Vport::kDwgActiveHandle] = vp.handle;
    if (sourceHandle != 0) {
      const auto [it, inserted] =
          m_dwgWriteVportHandleRemap.emplace(sourceHandle, vp.handle);
      if (!inserted && it->second != vp.handle) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW: duplicate DWG active VPORT handle 0x%X",
            sourceHandle);
        m_writeFailed = true;
      }
    }
    if (!stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                     sourceHandle, vp.handle))
      m_writeFailed = true;
    auto remapHandle = [this](std::uint32_t handle) {
      const auto objectIt = m_dwgWriteHandleRemap.find(handle);
      if (objectIt != m_dwgWriteHandleRemap.end())
        return objectIt->second;
      const auto entityIt = m_dwgWriteEntityHandleRemap.find(handle);
      if (entityIt != m_dwgWriteEntityHandleRemap.end())
        return entityIt->second;
      return handle;
    };
    auto remapObjectReference = [this, &isDropped, &dropReason](
                                    std::uint32_t sourceHandle,
                                    const char *referenceKind,
                                    std::vector<PendingOptionalDrop> &drops,
                                    std::uint32_t referenceOrdinal = 0) {
      std::uint32_t outputHandle = 0;
      const DwgWriteReferenceStatus status =
          resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
      if (isDropped(status)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            status == DwgWriteReferenceStatus::Ambiguous
                ? "RS_FilterDXFRW: dropping ambiguous DWG %s target "
                  "0x%X"
                : "RS_FilterDXFRW: dropping dangling DWG %s target "
                  "0x%X",
            referenceKind, sourceHandle);
        drops.push_back({sourceHandle, status, DwgWriteSourceKind::Object,
                         referenceKind, referenceOrdinal, dropReason(status)});
        return std::uint32_t{0};
      }
      return outputHandle;
    };
    auto remapUcsReference = [this, &isDropped, &dropReason](
                                 std::uint32_t sourceHandle,
                                 const char *referenceKind,
                                 std::vector<PendingOptionalDrop> &drops) {
      std::uint32_t outputHandle = 0;
      const DwgWriteReferenceStatus status = resolveDwgWriteTableRecordHandle(
          sourceHandle, m_dwgWriteUcsHandleRemap, &outputHandle);
      if (status == DwgWriteReferenceStatus::Reserved)
        return outputHandle;
      if (isDropped(status)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            status == DwgWriteReferenceStatus::Ambiguous
                ? "RS_FilterDXFRW: dropping ambiguous DWG %s target "
                  "0x%X"
                : "RS_FilterDXFRW: dropping dangling DWG %s target "
                  "0x%X",
            referenceKind, sourceHandle);
        drops.push_back({sourceHandle, status, DwgWriteSourceKind::TableRecord,
                         referenceKind, 0, dropReason(status)});
        return std::uint32_t{0};
      }
      return outputHandle;
    };
    std::set<std::string> emittedVportNames;
    emittedVportNames.insert("*ACTIVE");
    for (const auto &record : metadata.vports()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      std::string normalizedName = record.name;
      std::transform(
          normalizedName.begin(), normalizedName.end(), normalizedName.begin(),
          [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
      if (normalizedName == "*ACTIVE") {
        // The writer always emits the canonical active record. It stands
        // for every active record a reader delivered: a drawing with tiled
        // viewports has one for each of them. An active-name record from
        // anywhere else is an ambiguous second table identity.
        if (record.handle == DRW_Vport::kDwgActiveHandle || record.imported)
          continue;
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: duplicate generated DWG VPORT "
                        "'*ACTIVE' record");
        m_writeFailed = true;
        continue;
      }
      if (record.handle == DRW_Vport::kDwgActiveHandle) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: DWG VPORT handle 0x%X is reserved "
                        "for '*ACTIVE'",
                        record.handle);
        m_writeFailed = true;
        continue;
      }
      if (!emittedVportNames.insert(normalizedName).second) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: duplicate DWG VPORT name '%s'",
                        record.name.c_str());
        m_writeFailed = true;
        continue;
      }
      if (hasCustomDxfApplicationGroups(record.appData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: dropping unsupported DXF "
                        "VPORT application data while writing DWG");
      }
      DRW_Vport named;
      named.handle = remapHandle(record.handle);
      // VPORT entries are owned by the fixed VPORT control object;
      // the source parent is not a remappable object reference.
      named.parentHandle = DRW_Vport::kDwgControlHandle;
      named.name = record.name;
      named.center = record.center;
      named.viewTarget = record.viewTarget;
      named.viewDir = record.viewDirection;
      named.height = record.height;
      named.ratio = record.ratio;
      named.viewMode = record.viewMode;
      named.grid = record.grid;
      named.snap = record.snap;
      named.gridBehavior = record.gridBehavior;
      if (!restoreTableEntryExtData(named, record.extData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore DXF VPORT XDATA");
        m_writeFailed = true;
        continue;
      }
      named.reactorHandles = record.reactorHandles;
      named.xDictHandle = record.xDictHandle;
      std::vector<PendingOptionalDrop> optionalDrops;
      named.backgroundHandle = remapObjectReference(
          record.backgroundHandle, "VPORT background", optionalDrops);
      named.visualStyleHandle = remapObjectReference(
          record.visualStyleHandle, "VPORT visual style", optionalDrops);
      named.m_sunHandle =
          remapObjectReference(record.sunHandle, "VPORT sun", optionalDrops);
      named.namedUcsHandle = remapUcsReference(
          record.namedUcsHandle, "VPORT named UCS", optionalDrops);
      named.baseUcsHandle = remapUcsReference(record.baseUcsHandle,
                                              "VPORT base UCS", optionalDrops);
      const std::uint32_t sourceHandle = record.handle;
      if (!m_dwgW->addVport(&named)) {
        m_writeFailed = true;
        continue;
      }
      if (sourceHandle != 0 && named.handle != 0) {
        const auto [it, inserted] =
            m_dwgWriteVportHandleRemap.emplace(sourceHandle, named.handle);
        if (!inserted && it->second != named.handle) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: duplicate DWG VPORT handle 0x%X",
                          sourceHandle);
          m_writeFailed = true;
        }
      }
      const bool identityCommitted = stageDwgTableRecordIdentity(
          DwgWriteSourceKind::TableRecord, sourceHandle, named.handle);
      if (!identityCommitted) {
        m_writeFailed = true;
      } else {
        for (const PendingOptionalDrop &drop : optionalDrops) {
          if (!recordDwgWriteOptionalDrop(
                  DwgWriteSourceKind::TableRecord, sourceHandle, named.handle,
                  drop.referenceName, drop.referenceOrdinal, drop.targetKind,
                  drop.targetSourceHandle, drop.targetStatus,
                  m_dwgW->getVersion(), "DWG VPORTS", drop.reason)) {
            m_writeFailed = true;
            break;
          }
        }
      }
    }
    std::set<std::uint32_t> viewportHeaderHandles;
    for (const auto &record : metadata.viewportEntityHeaders()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        if (!viewportHeaderHandles.insert(record.handle).second) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: duplicate DWG viewport-header "
                          "handle 0x%X",
                          record.handle);
          m_writeFailed = true;
        }
      }
    }
    auto remapBlockReference = [this, &isDropped, &dropReason](
                                   std::uint32_t sourceHandle,
                                   const char *referenceKind,
                                   std::vector<PendingOptionalDrop> &drops) {
      if (sourceHandle == DRW::NoHandle)
        return std::uint32_t{0};
      std::uint32_t outputHandle = 0;
      const DwgWriteReferenceStatus status =
          resolveDwgWriteBlockOwner(sourceHandle, &outputHandle);
      if (isDropped(status)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            status == DwgWriteReferenceStatus::Ambiguous
                ? "RS_FilterDXFRW: dropping ambiguous DWG %s target "
                  "0x%X"
                : "RS_FilterDXFRW: dropping dangling DWG %s target "
                  "0x%X",
            referenceKind, sourceHandle);
        drops.push_back({sourceHandle, status, DwgWriteSourceKind::Block,
                         referenceKind, 0, dropReason(status)});
        return std::uint32_t{0};
      }
      return outputHandle;
    };
    auto remapEntityReference = [this, &isDropped, &dropReason](
                                    std::uint32_t sourceHandle,
                                    const char *referenceKind,
                                    std::vector<PendingOptionalDrop> &drops) {
      std::uint32_t outputHandle = 0;
      const DwgWriteReferenceStatus status =
          resolveDwgWriteEntityHandle(sourceHandle, &outputHandle);
      if (isDropped(status)) {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            status == DwgWriteReferenceStatus::Ambiguous
                ? "RS_FilterDXFRW: dropping ambiguous DWG %s target "
                  "0x%X"
                : "RS_FilterDXFRW: dropping dangling DWG %s target "
                  "0x%X",
            referenceKind, sourceHandle);
        drops.push_back({sourceHandle, status, DwgWriteSourceKind::Entity,
                         referenceKind, 0, dropReason(status)});
        return std::uint32_t{0};
      }
      return outputHandle;
    };
    auto remapViewportHeaderReference =
        [&remapHandle, &viewportHeaderHandles,
         &dropReason](std::uint32_t sourceHandle, const char *referenceKind,
                      std::vector<PendingOptionalDrop> &drops) {
          if (sourceHandle == DRW::NoHandle)
            return std::uint32_t{0};
          if (viewportHeaderHandles.count(sourceHandle) == 0) {
            RS_DEBUG->print(RS_Debug::D_WARNING,
                            "RS_FilterDXFRW: dropping dangling DWG %s target "
                            "0x%X",
                            referenceKind, sourceHandle);
            drops.push_back({sourceHandle, DwgWriteReferenceStatus::Missing,
                             DwgWriteSourceKind::TableRecord, referenceKind, 0,
                             dropReason(DwgWriteReferenceStatus::Missing)});
            return std::uint32_t{0};
          }
          return remapHandle(sourceHandle);
        };
    for (const auto &record : metadata.viewportEntityHeaders()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_ViewportEntityHeader header;
      header.handle = remapHandle(record.handle);
      header.parentHandle = static_cast<int>(remapHandle(record.parentHandle));
      header.name = record.name;
      header.flags = record.flags;
      header.isOn = record.isOn;
      std::vector<PendingOptionalDrop> optionalDrops;
      header.xrefBlockHandle = remapBlockReference(
          record.xrefBlockHandle, "VPEHEADER block", optionalDrops);
      header.viewportEntityHandle = remapEntityReference(
          record.viewportEntityHandle, "VPEHEADER entity", optionalDrops);
      header.previousViewportEntityHeaderHandle = remapViewportHeaderReference(
          record.previousViewportEntityHeaderHandle, "VPEHEADER previous",
          optionalDrops);
      for (std::size_t ordinal = 0; ordinal < record.reactorHandles.size();
           ++ordinal) {
        const std::uint32_t handle = record.reactorHandles[ordinal];
        const std::uint32_t remapped =
            remapObjectReference(handle, "VPEHEADER reactor", optionalDrops,
                                 static_cast<std::uint32_t>(ordinal));
        if (remapped != 0)
          header.reactorHandles.push_back(remapped);
      }
      header.xDictHandle = remapObjectReference(
          record.xDictHandle, "VPEHEADER extension dictionary", optionalDrops);
      header.setDwgCommonObjectState(
          static_cast<std::int32_t>(header.reactorHandles.size()),
          header.xDictHandle != 0 ? record.xDictFlag : 0,
          encodedDwgDataStoragePresenceBit(record.handle, record.hasDsData));
      if (!m_dwgW->addViewportEntityHeader(&header)) {
        m_writeFailed = true;
        continue;
      }
      const bool identityCommitted = stageDwgTableRecordIdentity(
          DwgWriteSourceKind::TableRecord, record.handle, header.handle);
      if (!identityCommitted) {
        m_writeFailed = true;
        continue;
      }
      for (const PendingOptionalDrop &drop : optionalDrops) {
        if (!recordDwgWriteOptionalDrop(
                DwgWriteSourceKind::TableRecord, record.handle, header.handle,
                drop.referenceName, drop.referenceOrdinal, drop.targetKind,
                drop.targetSourceHandle, drop.targetStatus,
                m_dwgW->getVersion(), "DWG VPORT_ENTITY_HEADERS",
                drop.reason)) {
          m_writeFailed = true;
          break;
        }
      }
    }
    return;
  }
  noteDxfWrite(m_dxfW->writeVport(&vp));
  if (m_writeFailed)
    return;
  for (const auto &entry : metadata.vportTableEntries()) {
    if (normalizeDwgTableName(entry.first) == "*ACTIVE")
      continue;
    DRW_Vport named = entry.second;
    noteDxfWrite(m_dxfW->writeVport(&named));
    if (m_writeFailed)
      return;
  }
}

void RS_FilterDXFRW::writeDimstyles() {
  LC_DimStylesList *dimStylesList = m_graphic->getDimStyleList();
  auto stylesList = dimStylesList->getStylesList();
  for (auto ds : *stylesList) {
    DRW_Dimstyle dst;
    prepareDRWDimStyle(dst, ds);
    if (const auto *sourceStyle =
            m_graphic->dwgAdvancedMetadata().findDimStyleTableEntryByName(
                dst.name)) {
      if (m_dwgW != nullptr &&
          hasDxfTableAppDataUnsupportedByDwg(*sourceStyle)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot convert DXF DIMSTYLE "
                        "application data to DWG");
        m_writeFailed = true;
        continue;
      }
      if (!restoreDimStyleExtData(dst, sourceStyle->extData)) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore DXF "
                        "DIMSTYLE XDATA");
        m_writeFailed = true;
        continue;
      }
      dst.appData = sourceStyle->appData;
      dst.reactorHandles = sourceStyle->reactorHandles;
      dst.xDictHandle = sourceStyle->xDictHandle;
      dst.handle = sourceStyle->handle;
    }
    if (m_dwgW) {
      const std::uint32_t sourceHandle = dst.handle;
      if (!m_dwgW->addDimstyle(&dst) ||
          !stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                       sourceHandle, dst.handle))
        m_writeFailed = true;
    } else {
      noteDxfWrite(m_dxfW->writeDimstyle(&dst));
    }
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleZerosSuppression(DRW_Dimstyle &d,
                                                        const LC_DimStyle *ds) {
  auto zeros = ds->zerosSuppression();
  if (zeros->checkModifyState(LC_DimStyle::ZerosSuppression::$DIMZIN)) {
    d.add("$DIMZIN", 78, zeros->linearRaw());
  }
  if (zeros->checkModifyState(LC_DimStyle::ZerosSuppression::$DIMAZIN)) {
    d.add("$DIMAZIN", 79, zeros->angularRaw());
  }

  if (zeros->checkModifyState(LC_DimStyle::ZerosSuppression::$DIMTZIN)) {
    d.add("$DIMTZIN", 284, zeros->toleranceRaw());
  }
  if (zeros->checkModifyState(LC_DimStyle::ZerosSuppression::$DIMALTZ)) {
    d.add("$DIMALTZ", 285, zeros->altLinearRaw());
  }
  if (zeros->checkModifyState(LC_DimStyle::ZerosSuppression::$DIMALTTZ)) {
    d.add("$DIMALTTZ", 286, zeros->altToleranceRaw());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleArrows(DRW_Dimstyle &d,
                                              const LC_DimStyle *ds) {
  auto arrow = ds->arrowhead();
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK)) {
    QString blockName = arrow->sameBlockName();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        d.add("_$DIMBLK", 342, toHexStr(blkHandle).toStdString());
      }
      d.add("$DIMBLK", 5, blkName);
    }
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK1)) {
    QString blockName = arrow->arrowHeadBlockNameFirst();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        d.add("_$DIMBLK1", 343, toHexStr(blkHandle).toStdString());
      }
      d.add("$DIMBLK1", 6, blkName);
    }
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK2)) {
    QString blockName = arrow->arrowHeadBlockNameSecond();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        d.add("_$DIMBLK2", 344, toHexStr(blkHandle).toStdString());
      }
      d.add("$DIMBLK2", 7, blkName);
    }
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMASZ)) {
    d.add("$DIMASZ", 41, arrow->size());
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMTSZ)) {
    d.add("$DIMTSZ", 142, arrow->tickSize());
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMSAH)) {
    d.add("$DIMSAH", 173, arrow->isUseSeparateArrowHeads() ? 1 : 0);
  }
  if (arrow->checkModifyState(LC_DimStyle::Arrowhead::$DIMSOXD)) {
    d.add("$DIMSOXD", 175, arrow->suppression());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleScaling(DRW_Dimstyle &d,
                                               const LC_DimStyle *ds) {
  auto scale = ds->scaling();
  if (scale->checkModifyState(LC_DimStyle::Scaling::$DIMSCALE)) {
    d.add("$DIMSCALE", 40, scale->scale());
  }
  if (scale->checkModifyState(LC_DimStyle::Scaling::$DIMLFAC)) {
    d.add("$DIMLFAC", 144, scale->linearFactor());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleExtLine(DRW_Dimstyle &d,
                                               const LC_DimStyle *ds) {
  auto extLine = ds->extensionLine();
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMEXO)) {
    d.add("$DIMEXO", 42, extLine->distanceFromOriginPoint());
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMEXE)) {
    d.add("$DIMEXE", 44, extLine->distanceBeyondDimLine());
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMFXL)) {
    d.add("$DIMFXL", 49, extLine->fixedLength());
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMFXLON)) {
    d.add("$DIMFXLON", 290, extLine->hasFixedLength() ? 1 : 0);
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLWE)) {
    auto lineWidth = extLine->lineWidth();
    int lw = RS2::lineWidth2dxfInt(lineWidth);
    d.add("$DIMLWE", 372, lw);
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMCLRE)) {
    auto lineColor = extLine->color();
    int colRGB;
    int colNum = LC_ColorNumbers::colorToNumber(lineColor, &colRGB);
    d.add("$DIMCLRE", 177, colNum);
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMSE1)) {
    d.add("$DIMSE1", 75, extLine->suppressFirstLine());
  }
  if (extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMSE2)) {
    d.add("$DIMSE2", 76, extLine->suppressSecondLine());
  }
  if (m_dxfW != nullptr && m_dxfW->getVersion() > DRW::AC1018 &&
      extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX1)) {
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(extLine->lineTypeFirstRaw());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      d.add("$DIMLTEX1", 346, handleStr.toStdString());
    }
  }
  if (m_dxfW != nullptr && m_dxfW->getVersion() > DRW::AC1018 &&
      extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX2)) {
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(extLine->lineTypeSecondRaw());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      d.add("$DIMLTEX2", 347, handleStr.toStdString());
    }
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleDimLine(DRW_Dimstyle &d,
                                               const LC_DimStyle *ds) {
  auto dimLine = ds->dimensionLine();
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMLWD)) {
    auto lineWidth = dimLine->lineWidth();
    int lw = RS2::lineWidth2dxfInt(lineWidth);
    d.add("$DIMLWD", 371, lw);
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMDLE)) {
    d.add("$DIMDLE", 46, dimLine->distanceBeyondExtLinesForObliqueStroke());
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMDLI)) {
    d.add("$DIMDLI", 43, dimLine->baseLineDimLinesSpacing());
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMGAP)) {
    d.add("$DIMGAP", 147, dimLine->lineGap());
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMCLRD)) {
    auto lineColor = dimLine->color();
    int colRGB;
    int colNum = LC_ColorNumbers::colorToNumber(lineColor, &colRGB);
    d.add("$DIMCLRD", 176, colNum);
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMSD1)) {
    d.add("$DIMSD1", 281, dimLine->suppressFirstLine());
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMSD2)) {
    d.add("$DIMSD2", 281, dimLine->suppressSecondLine());
  }
  if (dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMTOFL)) {
    d.add("$DIMTOFL", 172, dimLine->drawPolicyForOutsideText());
  }
  if (m_dxfW != nullptr && m_dxfW->getVersion() > DRW::AC1018 &&
      dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMLTYPE)) {
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(dimLine->lineTypeName());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      d.add("$DIMLTYPE", 345, handleStr.toStdString());
    }
  }
}

std::uint32_t
RS_FilterDXFRW::findLineTypeHandleToWrite(const QString &name) const {
  if (m_dxfW == nullptr) {
    return DRW::NoHandle;
  }
  // lineTypesMap is keyed by a byte-wise fold of the UTF-8 name, which a Qt
  // case mapping does not reproduce for a name holding lower-case non-ASCII.
  std::string lineName = normalizeDwgTableName(name.toStdString());
  // ByLayer and Continuous are written at fixed handles, outside the map.
  // ByBlock gets no reference: a missing one already means ByBlock.
  if (m_dxfW->getVersion() > DRW::AC1009) {
    if (lineName == "BYLAYER")
      return 0x15;
    if (lineName == "CONTINUOUS")
      return 0x16;
  }
  for (auto p : m_dxfW->getWritingContext()->lineTypesMap) {
    if (p.first.compare(lineName) == 0) {
      return p.second;
    }
  }
  return DRW::NoHandle;
}

DRW::Version RS_FilterDXFRW::dimStyleTargetVersion() const {
  if (m_dxfW != nullptr)
    return m_dxfW->getVersion();
  if (m_dwgW != nullptr)
    return m_dwgW->getVersion();
  return DRW::UNKNOWNV;
}

void RS_FilterDXFRW::prepareDRWDimStyleText(DRW_Dimstyle &d,
                                            const LC_DimStyle *ds) {
  auto text = ds->text();
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTXT)) {
    d.add("$DIMTXT", 140, text->height());
  }

  if (text->checkModifyState(LC_DimStyle::Text::$DIMTXSTY)) {
    auto styleName = text->style().toStdString();
    std::uint32_t styleHandle = m_dxfW != nullptr
                                    ? m_dxfW->getTextStyleHandle(styleName)
                                    : DRW::NoHandle;
    if (styleHandle != DRW::NoHandle) {
      d.add("$DIMTXSTY", 340, toHexStr(styleHandle).toStdString());
    }
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTOH)) {
    d.add("$DIMTOH", 74, text->orientationOutside());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTIH)) {
    d.add("$DIMTIH", 73, text->orientationInside());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMJUST)) {
    d.add("$DIMJUST", 280, text->horizontalPositioning());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMCLRT)) {
    auto lineColor = text->color();
    int colRGB;
    int colNum = LC_ColorNumbers::colorToNumber(lineColor, &colRGB);
    d.add("$DIMCLRT", 178, colNum);
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTAD)) {
    d.add("$DIMTAD", 77, text->verticalPositioning());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTIX)) {
    d.add("$DIMTIX", 174, text->extLinesRelativePlacement());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTFILL)) {
    d.add("$DIMTFILL", 69, text->backgroundFillMode());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTFILLCLR)) {
    auto lineColor = text->explicitBackgroundFillColor();
    int colRGB;
    int colNum = LC_ColorNumbers::colorToNumber(lineColor, &colRGB);
    d.add("$DIMTFILLCLR", 70, colNum);
  }
  if (dimStyleTargetVersion() >= DRW::AC1024 &&
      text->checkModifyState(LC_DimStyle::Text::$DIMTXTDIRECTION)) {
    d.dimtxtdirection = text->readingDirection();
    d.add("$DIMTXTDIRECTION", 295, d.dimtxtdirection);
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTVP)) {
    d.add("$DIMTVP", 145, text->verticalDistanceToDimLine());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMUPT)) {
    d.add("$DIMUPT", 288, text->cursorControlPolicy());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTMOVE)) {
    d.add("$DIMTMOVE", 279, text->positionMovementPolicy());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMATFIT)) {
    d.add("$DIMATFIT", 289, text->unsufficientSpacePolicy());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleLinearFormat(DRW_Dimstyle &d,
                                                    const LC_DimStyle *ds) {
  auto linear = ds->linearFormat();
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMLUNIT)) {
    d.add("$DIMLUNIT", 277, linear->formatRaw());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMSEP)) {
    d.add("$DIMDSEP", 278, linear->decimalFormatSeparatorChar());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMDEC)) {
    d.add("$DIMDEC", 271, linear->decimalPlaces());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMPOST)) {
    d.add("$DIMPOST", 3, linear->prefixOrSuffix().toStdString());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMALT)) {
    d.add("$DIMALT", 170, linear->alternateUnits());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTU)) {
    d.add("$DIMALTU", 273, linear->altFormatRaw());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTD)) {
    d.add("$DIMALTD", 171, linear->altDecimalPlaces());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTF)) {
    d.add("$DIMALTF", 143, linear->altUnitsMultiplier());
  }
  if (linear->checkModifyState(LC_DimStyle::LinearFormat::$DIMAPOST)) {
    d.add("$DIMAPOST", 4, linear->altPrefixOrSuffix().toStdString());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleFractions(DRW_Dimstyle &d,
                                                 const LC_DimStyle *ds) {
  auto fraction = ds->fractions();
  if (fraction->checkModifyState(LC_DimStyle::Fractions::$DIMFRAC)) {
    d.add("$DIMFRAC", 276, fraction->style());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleAngularFormat(DRW_Dimstyle &d,
                                                     const LC_DimStyle *ds) {
  auto angular = ds->angularFormat();
  if (angular->checkModifyState(LC_DimStyle::AngularFormat::$DIMAUNIT)) {
    d.add("$DIMAUNIT", 275, angular->format());
  }
  if (angular->checkModifyState(LC_DimStyle::AngularFormat::$DIMADEC)) {
    d.add("$DIMADEC", 179, angular->decimalPlaces());
  }

  auto round = ds->roundOff();
  if (round->checkModifyState(LC_DimStyle::LinearRoundOff::$DIMRND)) {
    d.add("$DIMRND", 45, round->roundTo());
  }
  if (round->checkModifyState(LC_DimStyle::LinearRoundOff::$DIMALTRND)) {
    d.add("$DIMALTRND", 148, round->altRoundTo());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleRadial(DRW_Dimstyle &d,
                                              const LC_DimStyle *ds) {
  auto radial = ds->radial();
  if (radial->checkModifyState(LC_DimStyle::Radial::$DIMCEN)) {
    d.add("$DIMCEN", 141, radial->centerCenterMarkOrLineSize());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleTolerance(DRW_Dimstyle &d,
                                                 const LC_DimStyle *ds) {
  auto tolerance = ds->latteralTolerance();
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTDEC)) {
    d.add("$DIMTDEC", 272, tolerance->decimalPlaces());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMALTTD)) {
    d.add("$DIMALTTD", 274, tolerance->decimalPlacesAltDim());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTOL)) {
    d.add("$DIMTOL", 71, tolerance->isAppendTolerancesToDimText() ? 1 : 0);
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTOLJ)) {
    d.add("$DIMTOLJ", 283, tolerance->verticalJustification());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTM)) {
    d.add("$DIMTM", 48, tolerance->lowerToleranceLimit());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTM)) {
    d.add("$DIMTP", 47, tolerance->upperToleranceLimit());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTFAC)) {
    d.add("$DIMTFAC", 146, tolerance->heightScaleFactorToDimText());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMLIM)) {
    d.add("$DIMLIM", 72, tolerance->isLimitsGeneratedAsDefaultText() ? 1 : 0);
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleArc(DRW_Dimstyle &d,
                                           const LC_DimStyle *ds) {
  auto arc = ds->arc();
  if (arc->checkModifyState(LC_DimStyle::Arc::$DIMARCSYM)) {
    d.add("$DIMARCSYM", 90, arc->arcSymbolPosition());
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleLeader(DRW_Dimstyle &d,
                                              const LC_DimStyle *ds) {
  auto leader = ds->leader();
  if (leader->checkModifyState(LC_DimStyle::Leader::$DIMLDRBLK)) {
    QString blockName = leader->arrowBlockName();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        d.add("_$DIMLDRBLK", 341, toHexStr(blkHandle).toStdString());
      }
    }
  }
}

void RS_FilterDXFRW::prepareDRWDimStyleExtData(DRW_Dimstyle &d,
                                               const LC_DimStyle *ds) {
  auto tolerance = ds->latteralTolerance();
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTALN)) {
    try {
      if (!d.addExtData(
              std::make_unique<DRW_Variant>(1001, "ACAD_DSTYLE_DIMTALN")) ||
          !d.addExtData(std::make_unique<DRW_Variant>(1070, 392)) ||
          !d.addExtData(
              std::make_unique<DRW_Variant>(1070, tolerance->adjustment()))) {
        m_writeFailed = true;
      }
    } catch (...) {
      m_writeFailed = true;
    }
  }
  // R2000/R2004 keep a style's own DIMLTYPE/DIMLTEX1/DIMLTEX2 in this XDATA
  // instead of the native groups 345-347 that prepareDRWDimStyleDimLine/
  // ExtLine write for > AC1018. writeDimstyles() preserves these imported
  // linetype application sections verbatim (only DIMTALN is regenerated).
  // Add the three sections ourselves only when there is no saved source.
  if (m_dxfW != nullptr && m_dxfW->getVersion() > DRW::AC1014 &&
      m_dxfW->getVersion() <= DRW::AC1018 &&
      m_graphic->dwgAdvancedMetadata().findDimStyleTableEntryByName(
          d.name) == nullptr) {
    auto dimLine = ds->dimensionLine();
    auto extLine = ds->extensionLine();
    const auto addLineTypeXData = [&](const char *appName, int typeCode,
                                      const QString &name, bool modified) {
      if (!modified)
        return;
      const std::uint32_t handle = findLineTypeHandleToWrite(name);
      if (handle == DRW::NoHandle)
        return;
      try {
        if (!d.addExtData(std::make_unique<DRW_Variant>(1001, appName)) ||
            !d.addExtData(std::make_unique<DRW_Variant>(1070, typeCode)) ||
            !d.addExtData(std::make_unique<DRW_Variant>(
                1005, toHexStr(handle).toStdString()))) {
          m_writeFailed = true;
        }
      } catch (...) {
        m_writeFailed = true;
      }
    };
    addLineTypeXData(
        "ACAD_DSTYLE_DIM_LINETYPE", 380, dimLine->lineTypeName(),
        dimLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMLTYPE));
    addLineTypeXData(
        "ACAD_DSTYLE_DIM_EXT1_LINETYPE", 381, extLine->lineTypeFirstRaw(),
        extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX1));
    addLineTypeXData(
        "ACAD_DSTYLE_DIM_EXT2_LINETYPE", 382, extLine->lineTypeSecondRaw(),
        extLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX2));
  }
  // todo - add support of ACAD_DIMSTYLE_DIMBREAK
  // todo - add support of ACAD_DIMSTYLE_DIMJAG
}

void RS_FilterDXFRW::prepareDRWDimStyle(DRW_Dimstyle &d,
                                        const LC_DimStyle *ds) {
  d.name = ds->getName().toStdString();

  auto savedMode = ds->getModifyCheckMode();
  if (ds->isBaseStyle()) {
    // base styles are written completely, regardless of fields modification
    // state!
    ds->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
  }

  // in AutoCAD, dimstyle that is specific for the type of dimension will
  // contain only values that are really overriden for the type. Other
  // properties will be extracted from the base style. therefore, have need to
  // check for properties that are modified and write only one that has modified
  // flag set...

  prepareDRWDimStyleArrows(d, ds);
  prepareDRWDimStyleScaling(d, ds);
  prepareDRWDimStyleExtLine(d, ds);
  prepareDRWDimStyleDimLine(d, ds);
  prepareDRWDimStyleText(d, ds);
  prepareDRWDimStyleZerosSuppression(d, ds);
  prepareDRWDimStyleLinearFormat(d, ds);
  prepareDRWDimStyleAngularFormat(d, ds);
  prepareDRWDimStyleFractions(d, ds);
  prepareDRWDimStyleRadial(d, ds);
  prepareDRWDimStyleTolerance(d, ds);
  prepareDRWDimStyleArc(d, ds);
  prepareDRWDimStyleLeader(d, ds);
  prepareDRWDimStyleExtData(d, ds);
  // result->setDimunit(s.dimunit); // $DIMLUNIT

  ds->setModifyCheckMode(savedMode); // restore modification flags

  // fixme - return to this later, move to MLeaderStyle
  // auto mleader = ds->mleader();
  // var = s.get("$MLEADERSCALE");
  // if (var != nullptr) {
  //     mleaderStyle->setScale(var->d_val());
  // }
}
