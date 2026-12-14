/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's DWG export of opaque table references, raw object selection and entity write plans.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

#ifdef DWGSUPPORT

namespace {

#ifdef DWGSUPPORT
std::uint16_t underlayEntityClassNumber(const DRW_Underlay::Kind kind,
                                        const dwgRW *writer) {
  if (writer == nullptr)
    return 0;
  switch (kind) {
  case DRW_Underlay::DGN:
    return writer->getDwgTypedClassNumber("AcDbDgnReference", "DGNUNDERLAY",
                                          DRW_Underlay::kDwgClassNumDgn);
  case DRW_Underlay::DWF:
    return writer->getDwgTypedClassNumber("AcDbDwfReference", "DWFUNDERLAY",
                                          DRW_Underlay::kDwgClassNumDwf);
  case DRW_Underlay::PDF:
  default:
    return writer->getDwgTypedClassNumber("AcDbPdfReference", "PDFUNDERLAY",
                                          DRW_Underlay::kDwgClassNumPdf);
  }
}
#endif

bool isCanonicalDwgNamedDictionary(
    const LC_DwgAdvancedMetadata::DictionaryRecord &dictionary) {
  return dictionary.cloning == 1 && dictionary.hardOwner == 0 &&
         dictionary.name.empty() && !dictionary.countCap.has_value() &&
         dictionary.appData.empty() && dictionary.extData.empty() &&
         dictionary.reactorHandles.empty() && dictionary.xDictHandle == 0 &&
         dictionary.numReactors == 0 && dictionary.xDictFlag == 0 &&
         !dictionary.hasDsData &&
         dictionary.replayState ==
             LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
}

void appendDwgOpaqueTableSignedList(DwgOpaqueTableHasher &hash,
                                    const std::vector<int> &values) {
  hash.appendUnsigned(values.size());
  for (const int value : values)
    hash.appendSigned(value);
}

void appendDwgOpaqueTableDoubleList(DwgOpaqueTableHasher &hash,
                                    const std::vector<double> &values) {
  hash.appendUnsigned(values.size());
  for (const double value : values)
    hash.appendDouble(value);
}

void appendDwgOpaqueTableStringList(DwgOpaqueTableHasher &hash,
                                    const std::vector<std::string> &values) {
  hash.appendUnsigned(values.size());
  for (const std::string &value : values)
    hash.appendString(value);
}

void appendDwgOpaqueTableCell(
    DwgOpaqueTableHasher &hash,
    const LC_DwgAdvancedMetadata::TableCellRecord &cell) {
  hash.appendSigned(cell.row);
  hash.appendSigned(cell.column);
  hash.appendSigned(cell.flags);
  hash.appendSigned(cell.type);
  hash.appendSigned(cell.styleId);
  hash.appendUnsigned(cell.overrideFlags);
  hash.appendUnsigned(cell.valueHandle);
  hash.appendUnsigned(cell.textStyleHandle);
  hash.appendUnsigned(cell.textStyleOverrideHandle);
  hash.appendUnsigned(cell.blockHandle);
  hash.appendUnsigned(cell.geometryHandle);
  hash.appendBoolean(cell.isMerged);
  hash.appendBoolean(cell.autoFit);
  hash.appendUnsigned(cell.contentCount);
  hash.appendUnsigned(cell.textContentCount);
  hash.appendUnsigned(cell.fieldContentCount);
  hash.appendUnsigned(cell.blockContentCount);
  hash.appendUnsigned(cell.attributeCount);
  hash.appendUnsigned(cell.attributeHandleCount);
  hash.appendUnsigned(cell.unknownContentCount);
  appendDwgOpaqueTableStringList(hash, cell.texts);
  appendDwgOpaqueTableStringList(hash, cell.attributeTexts);
  appendDwgOpaqueTableUnsignedList(hash, cell.contentHandles);
  appendDwgOpaqueTableUnsignedList(hash, cell.attributeHandles);
}

DwgOpaqueTableDigest
dwgOpaqueTableRawDigest(const LC_DwgAdvancedMetadata::RawObjectRecord &raw) {
  DwgOpaqueTableHasher hash("LibreCAD.DwgOpaqueTable.Raw.v4");
  hash.appendUnsigned(static_cast<std::uint64_t>(raw.version));
  hash.appendSigned(raw.objectType);
  hash.appendUnsigned(raw.handle);
  hash.appendUnsigned(raw.parentHandle);
  hash.appendBoolean(drwDwgCommonLinkEvidenceValidated(raw.commonLinkEvidence));
  hash.appendUnsigned(static_cast<std::uint64_t>(raw.commonLinkEvidence));
  hash.appendUnsigned(raw.reactorHandles.size());
  for (const std::uint32_t handle : raw.reactorHandles)
    hash.appendUnsigned(handle);
  hash.appendUnsigned(raw.xDictHandle);
  hash.appendSigned(raw.numReactors);
  hash.appendUnsigned(raw.xDictFlag);
  hash.appendUnsigned(raw.blockOwnerHandle);
  hash.appendUnsigned(raw.bodyBitSize);
  hash.appendUnsigned(raw.objectOffset);
  hash.appendUnsigned(raw.objectSize);
  hash.appendBoolean(raw.isEntity);
  hash.appendBoolean(raw.isCustomClass);
  hash.appendUnsigned(static_cast<std::uint64_t>(raw.family));
  hash.appendString(raw.recordName);
  hash.appendString(raw.className);
  hash.appendBytes(raw.rawBytes);
  hash.appendBoolean(raw.typedPayloadValidated);
  hash.appendUnsigned(static_cast<std::uint64_t>(raw.replayState));
  hash.appendBoolean(raw.hasDataStorage);
  hash.appendBoolean(raw.hasClassDefinition);
  hash.appendUnsigned(raw.classProxyFlag);
  hash.appendString(raw.classAppName);
  hash.appendBoolean(raw.classWasProxy);
  hash.appendUnsigned(raw.classEntityFlagRaw);
  hash.appendSigned(raw.classDwgVersion);
  hash.appendSigned(raw.classMaintenanceVersion);
  hash.appendSigned(raw.classUnknown1);
  hash.appendSigned(raw.classUnknown2);
  return hash.finish();
}

DwgOpaqueTableDigest
dwgOpaqueTableSummaryDigest(const LC_DwgAdvancedMetadata::TableRecord &table) {
  DwgOpaqueTableHasher hash("LibreCAD.DwgOpaqueTable.TableSummary.v1");
  hash.appendUnsigned(table.handle);
  hash.appendUnsigned(table.parentHandle);
  hash.appendString(table.recordName);
  hash.appendUnsigned(table.tableStyleHandle);
  hash.appendSigned(table.rowCount);
  hash.appendSigned(table.columnCount);
  hash.appendUnsigned(table.cellCount);
  hash.appendUnsigned(table.contentCount);
  hash.appendUnsigned(table.textContentCount);
  hash.appendUnsigned(table.fieldContentCount);
  hash.appendUnsigned(table.blockContentCount);
  hash.appendUnsigned(table.attributeCount);
  hash.appendUnsigned(table.unknownContentCount);
  hash.appendUnsigned(table.valueHandleCount);
  hash.appendUnsigned(table.blockHandleCount);
  hash.appendUnsigned(table.fieldHandleCount);
  hash.appendUnsigned(table.attributeHandleCount);
  hash.appendUnsigned(table.textStyleHandleCount);
  hash.appendUnsigned(table.lineTypeHandleCount);
  hash.appendUnsigned(table.mergedRangeCount);
  hash.appendUnsigned(table.overrideCellCount);
  hash.appendUnsigned(table.geometryCellCount);
  hash.appendUnsigned(table.rowStyleCount);
  hash.appendUnsigned(table.cellStyleCount);
  hash.appendUnsigned(table.borderCount);
  hash.appendUnsigned(table.m_tableContentFormatCount);
  hash.appendUnsigned(table.m_tableNamedCellStyleCount);
  hash.appendUnsigned(table.m_tableVisibleBorderCount);
  hash.appendUnsigned(table.m_tableMarginStyleCount);
  hash.appendUnsigned(table.m_unknownRangeCount);
  hash.appendUnsigned(table.m_incompleteRangeCount);
  hash.appendUnsigned(table.m_overrideMaskCount);
  hash.appendUnsigned(table.m_breakRangeCount);
  hash.appendUnsigned(table.m_tableGeometryTailRangeCount);
  hash.appendUnsigned(table.m_fallbackGridEntityCount);
  hash.appendUnsigned(table.m_fallbackTextEntityCount);
  hash.appendUnsigned(table.m_fallbackPlaceholderEntityCount);
  hash.appendUnsigned(table.m_fallbackUnresolvedTextStyleCount);
  hash.appendUnsigned(table.m_fallbackClampedDimensionCount);
  hash.appendSigned(table.m_tableFlowDirection);
  hash.appendSigned(table.m_tableFlags);
  hash.appendDouble(table.m_tableHorizontalCellMargin);
  hash.appendDouble(table.m_tableVerticalCellMargin);
  hash.appendUnsigned(table.m_tableUnknownHandle);
  hash.appendBoolean(table.titleSuppressed);
  hash.appendBoolean(table.headerSuppressed);
  hash.appendBoolean(table.hasTextContent);
  hash.appendBoolean(table.hasBlockContent);
  hash.appendBoolean(table.rawReplayAvailable);
  hash.appendBoolean(table.semanticParsed);
  hash.appendBoolean(table.styleResolved);
  hash.appendBoolean(table.fallbackRendered);
  hash.appendBoolean(table.fallbackInvalidated);
  appendDwgOpaqueTableDoubleList(hash, table.columnWidths);
  appendDwgOpaqueTableDoubleList(hash, table.rowHeights);
  appendDwgOpaqueTableSignedList(hash, table.cellStyleIds);
  appendDwgOpaqueTableStringList(hash, table.cellTexts);
  appendDwgOpaqueTableStringList(hash, table.attributeTexts);
  appendDwgOpaqueTableUnsignedList(hash, table.valueHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.blockHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.fieldHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.attributeHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.textStyleHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.lineTypeHandles);
  appendDwgOpaqueTableUnsignedList(hash, table.geometryHandles);
  appendDwgOpaqueTableSignedList(hash, table.m_tableStyleIds);
  appendDwgOpaqueTableStringList(hash, table.m_tableStyleNames);
  appendDwgOpaqueTableDoubleList(hash, table.m_tableTextHeights);
  appendDwgOpaqueTableSignedList(hash, table.m_tableAlignments);
  appendDwgOpaqueTableSignedList(hash, table.m_tableColors);
  hash.appendBoolean(table.nativeTableStyle.has_value());
  hash.appendUnsigned(table.mergedRanges.size());
  for (const auto &range : table.mergedRanges) {
    hash.appendSigned(range.topRow);
    hash.appendSigned(range.leftColumn);
    hash.appendSigned(range.bottomRow);
    hash.appendSigned(range.rightColumn);
  }
  hash.appendUnsigned(table.cells.size());
  for (const auto &cell : table.cells)
    appendDwgOpaqueTableCell(hash, cell);
  hash.appendBoolean(table.hasDsData);
  hash.appendUnsigned(static_cast<std::uint64_t>(table.replayState));
  return hash.finish();
}

std::size_t
dwgOpaqueTableRelationCount(const LC_DwgAdvancedMetadata::TableRecord &table) {
  return 2u + table.valueHandles.size() + table.blockHandles.size() +
         table.fieldHandles.size() + table.attributeHandles.size() +
         table.geometryHandles.size() + table.textStyleHandles.size() +
         table.lineTypeHandles.size();
}

DwgOpaqueTableDigest dwgOpaqueTableSummaryDigest(
    const LC_DwgAdvancedMetadata::CellStyleMapRecord &map) {
  DwgOpaqueTableHasher hash("LibreCAD.DwgOpaqueTable.CellStyleMapSummary.v1");
  hash.appendUnsigned(map.handle);
  hash.appendUnsigned(map.parentHandle);
  hash.appendUnsigned(map.m_cellStyleCount);
  hash.appendUnsigned(map.m_borderCount);
  hash.appendUnsigned(map.m_contentFormatCount);
  hash.appendUnsigned(map.m_namedCellStyleCount);
  hash.appendUnsigned(map.m_visibleBorderCount);
  hash.appendUnsigned(map.m_marginStyleCount);
  hash.appendUnsigned(map.m_unknownRangeCount);
  hash.appendUnsigned(map.m_incompleteRangeCount);
  appendDwgOpaqueTableSignedList(hash, map.m_styleIds);
  appendDwgOpaqueTableSignedList(hash, map.m_styleClasses);
  appendDwgOpaqueTableStringList(hash, map.m_styleNames);
  appendDwgOpaqueTableUnsignedList(hash, map.m_textStyleHandles);
  appendDwgOpaqueTableUnsignedList(hash, map.m_lineTypeHandles);
  appendDwgOpaqueTableDoubleList(hash, map.m_textHeights);
  appendDwgOpaqueTableSignedList(hash, map.m_alignments);
  appendDwgOpaqueTableSignedList(hash, map.m_colors);
  hash.appendUnsigned(static_cast<std::uint64_t>(map.replayState));
  return hash.finish();
}

std::size_t dwgOpaqueTableRelationCount(
    const LC_DwgAdvancedMetadata::CellStyleMapRecord &map) {
  return map.m_textStyleHandles.size() + map.m_lineTypeHandles.size();
}

enum class DwgTypedConversionFixedRoute : std::uint8_t {
  PointExtrusion,
  LineExtrusion,
  Circle,
  Arc,
  Ray,
  Xline,
  Trace,
  Solid,
  Face3d
};

struct DwgTypedConversionFixedDescriptor {
  DwgTypedConversionFixedRoute route;
  std::uint16_t wireType;
};

// Predict only the sidecars reconstructed as one fixed-wire entity. A
// malformed or multi-group sidecar must not reserve a receipt for the
// ordinary entity fallback; 3DLINE is deliberately handled by its class
// descriptor instead.
std::optional<DwgTypedConversionFixedDescriptor>
findDwgTypedConversionFixedDescriptor(const RS_Entity *entity) {
  const auto sidecar = parseTypedConversionSidecar(entity);
  if (!sidecar)
    return std::nullopt;
  switch (sidecar->kind) {
  case TypedConversionSidecarKind::PointExtrusion:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::PointExtrusion, dwgType::POINT};
  case TypedConversionSidecarKind::LineExtrusion:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::LineExtrusion, dwgType::LINE};
  case TypedConversionSidecarKind::Circle:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::Circle, dwgType::CIRCLE};
  case TypedConversionSidecarKind::Arc:
    return DwgTypedConversionFixedDescriptor{DwgTypedConversionFixedRoute::Arc,
                                             dwgType::ARC};
  case TypedConversionSidecarKind::Ray:
    return DwgTypedConversionFixedDescriptor{DwgTypedConversionFixedRoute::Ray,
                                             dwgType::RAY};
  case TypedConversionSidecarKind::Xline:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::Xline, dwgType::XLINE};
  case TypedConversionSidecarKind::Trace:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::Trace, dwgType::TRACE};
  case TypedConversionSidecarKind::Solid:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::Solid, dwgType::SOLID};
  case TypedConversionSidecarKind::Face3d:
    return DwgTypedConversionFixedDescriptor{
        DwgTypedConversionFixedRoute::Face3d, dwgType::FACE3D};
  case TypedConversionSidecarKind::ThreeDLine:
    return std::nullopt;
  }
  return std::nullopt;
}

bool hasValidDwg3DLineSidecar(const RS_Entity *entity) {
  const auto sidecar = parseTypedConversionSidecar(entity);
  return sidecar && sidecar->kind == TypedConversionSidecarKind::ThreeDLine;
}

} // namespace

void RS_FilterDXFRW::recordDwgOpaqueTableRuntimeFailure(
    std::size_t rawObjectIndex, DwgOpaqueTableFailure failure) const {
  if (failure.phase == DwgOpaqueTableFailurePhase::Preflight)
    return;
  const auto [it, inserted] = m_dwgOpaqueTableRuntimeFailures.emplace(
      rawObjectIndex, std::move(failure));
  if (!inserted)
    return;
  const long long ordinal =
      it->second.ordinal == std::numeric_limits<std::size_t>::max()
          ? -1LL
          : static_cast<long long>(it->second.ordinal);
  RS_DEBUG->print(
      RS_Debug::D_WARNING,
      "RS_FilterDXFRW: DWG opaque table runtime refusal phase=%s kind=%s "
      "handle=0x%X related=0x%X ordinal=%lld",
      dwgOpaqueTableFailurePhaseName(it->second.phase),
      dwgOpaqueTableFailureKindName(it->second.kind), it->second.sourceHandle,
      it->second.relatedHandle, ordinal);
}

bool RS_FilterDXFRW::validateDwgOpaqueTableReferenceReceipts(
    DwgOpaqueTableReceiptStage stage, DwgOpaqueTableFailurePhase phase) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (m_dwgW == nullptr || m_graphic == nullptr || !plan.frozen ||
      !plan.valid) {
    return false;
  }
  const auto recordAll = [this, &plan, phase](DwgOpaqueTableFailureKind kind) {
    for (const auto &entry : plan.opaqueTableRecordIndexes) {
      const DwgOpaqueTablePlanRecord &planned = entry.second;
      recordDwgOpaqueTableRuntimeFailure(
          entry.first, {phase, kind, planned.rawFingerprint.handle, 0,
                        std::numeric_limits<std::size_t>::max()});
    }
  };

  std::vector<std::uint32_t> emittedHandles;
  if (!m_dwgW->getEmittedDwgTableRecordHandles(emittedHandles)) {
    recordAll(DwgOpaqueTableFailureKind::TableRecordReceipt);
    return false;
  }
  const std::set<std::uint32_t> emittedSet(emittedHandles.cbegin(),
                                           emittedHandles.cend());
  if (emittedSet.size() != emittedHandles.size() ||
      std::any_of(emittedHandles.cbegin(), emittedHandles.cend(),
                  [](std::uint32_t handle) { return handle == 0; })) {
    recordAll(DwgOpaqueTableFailureKind::TableRecordReceipt);
    return false;
  }

  std::vector<DRW::DwgNamedObjectDictionaryEntry> namedEntries;
  if (!m_dwgW->getEmittedDwgNamedObjectDictionaryEntries(namedEntries)) {
    recordAll(DwgOpaqueTableFailureKind::TargetNodReceipt);
    return false;
  }
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const auto validateOwnerGraph = [this, &metadata, &namedEntries, stage](
                                      const DwgOpaqueTableOwnerGraphPlanRecord
                                          &graph) {
    if (graph.rawObjectIndex >= metadata.rawObjects().size() ||
        graph.rootDictionaryIndex >= metadata.dictionaries().size() ||
        graph.childDictionaryIndex >= metadata.dictionaries().size() ||
        graph.rootDictionaryIndex == graph.childDictionaryIndex ||
        graph.rootSourceHandle == 0 ||
        graph.rootOutputHandle != DRW::DwgNamedObjectsDictionaryHandle ||
        graph.childSourceHandle == 0 ||
        graph.childSourceHandle != graph.childOutputHandle ||
        graph.childSourceHandle != graph.rawOwnerHandle ||
        graph.rawSourceHandle == 0 ||
        graph.rawSourceHandle != graph.rawOutputHandle ||
        graph.rootSourceHandle == graph.childSourceHandle ||
        graph.rootSourceHandle == graph.rawSourceHandle ||
        graph.childSourceHandle == graph.rawSourceHandle) {
      return false;
    }
    const auto &raw = metadata.rawObjects()[graph.rawObjectIndex];
    const auto &root = metadata.dictionaries()[graph.rootDictionaryIndex];
    const auto &child = metadata.dictionaries()[graph.childDictionaryIndex];
    if (raw.handle != graph.rawSourceHandle ||
        raw.parentHandle != graph.rawOwnerHandle ||
        root.handle != graph.rootSourceHandle ||
        root.parentHandle != DRW::NoHandle ||
        graph.rootEntryOrdinal >= root.entries.size() ||
        root.entries[graph.rootEntryOrdinal].name != graph.rootEntryName ||
        root.entries[graph.rootEntryOrdinal].handle !=
            graph.childOutputHandle ||
        child.handle != graph.childSourceHandle ||
        child.parentHandle != graph.rootSourceHandle ||
        graph.childEntryOrdinal >= child.entries.size() ||
        child.entries[graph.childEntryOrdinal].name != graph.childEntryName ||
        child.entries[graph.childEntryOrdinal].handle !=
            graph.rawOutputHandle ||
        dwgOpaqueTableDictionaryDigest(root) != graph.rootIdentityDigest ||
        dwgOpaqueTableDictionaryDigest(child) != graph.childIdentityDigest) {
      return false;
    }
    const auto entryCount = static_cast<std::size_t>(
        std::count_if(namedEntries.cbegin(), namedEntries.cend(),
                      [&graph](const auto &entry) {
                        return entry.name == graph.rootEntryName &&
                               entry.childHandle == graph.childOutputHandle;
                      }));
    if (entryCount != 1)
      return false;
    if (stage == DwgOpaqueTableReceiptStage::TableRecordsEmitted)
      return true;

    const DRW::DwgObjectFrameReceipt *childFrame =
        findDwgWriteObjectOccurrences(graph.childOutputHandle);
    const DRW::DwgObjectFrameReceipt *rawFrame =
        findDwgWriteObjectOccurrences(graph.rawOutputHandle);
    return childFrame != nullptr && childFrame->valid &&
           childFrame->objectHandle == graph.childOutputHandle &&
           childFrame->version == m_dwgW->getVersion() && rawFrame != nullptr &&
           rawFrame->valid && rawFrame->objectHandle == graph.rawOutputHandle &&
           rawFrame->version == m_dwgW->getVersion() &&
           isDwgWriteIdentityCommitted(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                           DwgWriteSourceKind::Object,
                                       graph.childOutputHandle) &&
           isDwgWriteIdentityCommitted(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                           DwgWriteSourceKind::RawCarrier,
                                       graph.rawOutputHandle);
  };

  const auto matchesNamedTableRecord =
      [this](const DwgOpaqueTableReferencePlanRecord &reference) {
        const auto hasOutput =
            [&reference](const std::map<std::string, std::uint32_t> &handles,
                         const char *name) {
              const auto it = handles.find(name);
              return it != handles.end() &&
                     it->second == reference.targetOutputHandle;
            };
        if (reference.kind == DwgOpaqueTableReferenceKind::LineType) {
          if (reference.targetSourceHandle == DRW::DwgLtypeByBlockHandle)
            return hasOutput(m_dwgWriteLTypeHandleByName, "BYBLOCK");
          if (reference.targetSourceHandle == DRW::DwgLtypeByLayerHandle)
            return hasOutput(m_dwgWriteLTypeHandleByName, "BYLAYER");
          if (reference.targetSourceHandle == DRW::DwgLtypeContinuousHandle) {
            return hasOutput(m_dwgWriteLTypeHandleByName, "CONTINUOUS");
          }
        }
        if (reference.kind == DwgOpaqueTableReferenceKind::TextStyle &&
            reference.targetSourceHandle == DRW::DwgStandardTextStyleHandle) {
          return hasOutput(m_dwgWriteTextStyleHandleByName, "STANDARD");
        }
        return false;
      };

  const auto &rawObjects = m_graphic->dwgAdvancedMetadata().rawObjects();
  for (const auto &entry : plan.opaqueTableRecordIndexes) {
    const DwgOpaqueTablePlanRecord &planned = entry.second;
    if (entry.first >= rawObjects.size() ||
        planned.rawObjectIndex != entry.first) {
      return false;
    }
    const auto &raw = rawObjects[entry.first];
    if (planned.ownerGraph.has_value() &&
        !validateOwnerGraph(*planned.ownerGraph)) {
      recordDwgOpaqueTableRuntimeFailure(
          entry.first, {phase, DwgOpaqueTableFailureKind::SourceChanged,
                        planned.rawFingerprint.handle, 0,
                        std::numeric_limits<std::size_t>::max()});
      return false;
    }
    for (const DwgOpaqueTableReferencePlanRecord &reference :
         planned.referencePlan) {
      if (reference.producerRawObjectIndex != entry.first ||
          reference.producerSourceHandle != raw.handle ||
          reference.producerOutputHandle != raw.handle ||
          reference.targetOrdinal == std::numeric_limits<std::size_t>::max() ||
          reference.targetDomain !=
              DwgOpaqueTableReferenceTargetDomain::TableRecord ||
          reference.proofPhase !=
              DwgOpaqueTableReferenceProofPhase::TableRecords ||
          reference.targetSourceHandle == 0 ||
          reference.targetOutputHandle != reference.targetSourceHandle ||
          emittedSet.count(reference.targetOutputHandle) == 0 ||
          !matchesNamedTableRecord(reference)) {
        recordDwgOpaqueTableRuntimeFailure(
            entry.first,
            {phase, DwgOpaqueTableFailureKind::TableRecordReceipt,
             planned.rawFingerprint.handle, reference.targetOutputHandle,
             reference.targetOrdinal});
        return false;
      }

      if (stage == DwgOpaqueTableReceiptStage::TableRecordsEmitted)
        continue;

      const DRW::DwgObjectFrameReceipt *frame =
          findDwgWriteObjectOccurrences(reference.producerOutputHandle);
      if (frame == nullptr || !frame->valid ||
          frame->objectHandle != reference.producerOutputHandle ||
          frame->version != plan.version ||
          !isDwgWriteIdentityCommitted(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                           DwgWriteSourceKind::RawCarrier,
                                       reference.producerOutputHandle)) {
        recordDwgOpaqueTableRuntimeFailure(
            entry.first,
            {phase, DwgOpaqueTableFailureKind::RawFrameReceipt,
             planned.rawFingerprint.handle, reference.producerOutputHandle,
             reference.targetOrdinal});
        return false;
      }
      if (stage == DwgOpaqueTableReceiptStage::Finalized &&
          !isDwgWriteIdentityCommitted(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                           DwgWriteSourceKind::TableRecord,
                                       reference.targetOutputHandle)) {
        recordDwgOpaqueTableRuntimeFailure(
            entry.first,
            {phase, DwgOpaqueTableFailureKind::TableRecordReceipt,
             planned.rawFingerprint.handle, reference.targetOutputHandle,
             reference.targetOrdinal});
        return false;
      }
    }
  }
  return true;
}

bool RS_FilterDXFRW::isDwgInsertAdmitted(const RS_Insert *insert) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (insert == nullptr || !plan.frozen || !plan.valid)
    return false;
  const auto it = plan.insertRecordIndexes.find(insert);
  if (it == plan.insertRecordIndexes.end() || it->second >= plan.records.size())
    return false;
  const DwgExportAdmissionRecord &record = plan.records[it->second];
  return record.family == DwgExportAdmissionFamily::Insert &&
         record.policy != DwgExportAdmissionPolicy::Refuse &&
         record.sourceHandle == insert->sourceHandle() &&
         record.normalizedName ==
             normalizeDwgTableName(insert->getName().toUtf8().toStdString());
}

bool RS_FilterDXFRW::isDwgWipeoutAdmitted(const LC_Wipeout *wipeout) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (wipeout == nullptr || !plan.frozen || !plan.valid)
    return false;
  const auto it = plan.wipeoutRecordIndexes.find(wipeout);
  if (it == plan.wipeoutRecordIndexes.end() ||
      it->second >= plan.records.size()) {
    return false;
  }
  const DwgExportAdmissionRecord &record = plan.records[it->second];
  const LC_WipeoutData &data = wipeout->getData();
  return record.family == DwgExportAdmissionFamily::Wipeout &&
         record.policy == DwgExportAdmissionPolicy::Native &&
         record.sourceHandle == wipeout->sourceHandle() &&
         (!data.hasNativeFrame ||
          (data.imageDefHandle == 0 && data.imageDefReactorHandle == 0));
}

RS_FilterDXFRW::DwgOpaqueTableInspection
RS_FilterDXFRW::inspectDwgOpaqueTableRawObject(
    std::size_t rawObjectIndex) const {
  DwgOpaqueTableInspection result;
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return result;
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  if (rawObjectIndex >= metadata.rawObjects().size())
    return result;

  const auto &raw = metadata.rawObjects()[rawObjectIndex];
  if (!isOpaqueTableRawObject(raw))
    return result;
  result.isOpaqueTable = true;
  result.sourceHandle = raw.handle;
  DwgOpaqueTableRawFingerprint &rawFingerprint = result.rawFingerprint;
  rawFingerprint.version = raw.version;
  rawFingerprint.objectType = raw.objectType;
  rawFingerprint.handle = raw.handle;
  rawFingerprint.parentHandle = raw.parentHandle;
  rawFingerprint.commonHandleDataValidated =
      drwDwgCommonLinkEvidenceValidated(raw.commonLinkEvidence);
  rawFingerprint.commonLinkEvidence = raw.commonLinkEvidence;
  rawFingerprint.reactorHandles = raw.reactorHandles;
  rawFingerprint.xDictHandle = raw.xDictHandle;
  rawFingerprint.numReactors = raw.numReactors;
  rawFingerprint.xDictFlag = raw.xDictFlag;
  rawFingerprint.blockOwnerHandle = raw.blockOwnerHandle;
  rawFingerprint.bodyBitSize = raw.bodyBitSize;
  rawFingerprint.objectOffset = raw.objectOffset;
  rawFingerprint.objectSize = raw.objectSize;
  rawFingerprint.isEntity = raw.isEntity;
  rawFingerprint.isCustomClass = raw.isCustomClass;
  rawFingerprint.hasDataStorage = raw.hasDataStorage;
  rawFingerprint.replayState = raw.replayState;
  rawFingerprint.hasClassDefinition = raw.hasClassDefinition;
  rawFingerprint.classProxyFlag = raw.classProxyFlag;
  rawFingerprint.recordName = raw.recordName;
  rawFingerprint.className = raw.className;
  rawFingerprint.classAppName = raw.classAppName;
  rawFingerprint.classWasProxy = raw.classWasProxy;
  rawFingerprint.classEntityFlagRaw = raw.classEntityFlagRaw;
  rawFingerprint.classDwgVersion = raw.classDwgVersion;
  rawFingerprint.classMaintenanceVersion = raw.classMaintenanceVersion;
  rawFingerprint.classUnknown1 = raw.classUnknown1;
  rawFingerprint.classUnknown2 = raw.classUnknown2;
  rawFingerprint.rawByteCount = raw.rawBytes.size();
  rawFingerprint.rawIdentityDigest = dwgOpaqueTableRawDigest(raw);
  const auto reject = [&result,
                       &raw](DwgOpaqueTableReferenceKind referenceKind,
                             DwgOpaqueTableFailureKind failureKind,
                             std::uint32_t relatedHandle = 0,
                             std::size_t ordinal =
                                 std::numeric_limits<std::size_t>::max()) {
    result.referenceKind = referenceKind;
    result.referenceHandle = relatedHandle;
    result.referenceOrdinal = ordinal;
    result.preflightFailure =
        DwgOpaqueTableFailure{DwgOpaqueTableFailurePhase::Preflight,
                              failureKind, raw.handle, relatedHandle, ordinal};
    return result;
  };
  if (raw.isEntity || !raw.isCustomClass || raw.handle == 0 ||
      raw.objectType < 500 ||
      static_cast<std::uint64_t>(raw.objectType) >
          std::numeric_limits<std::uint16_t>::max() ||
      raw.rawBytes.empty() || isFixedStructuralDwgHandle(raw.handle) ||
      !sameRawObjectEncodingFamily(raw.version, m_dwgW->getVersion()) ||
      raw.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
      LC_DwgAdvancedMetadata::rawReplayBlocker(raw) !=
          LC_DwgAdvancedMetadata::ReplayBlocker::None ||
      (raw.hasDataStorage && !canReplayDwgDataStorage(raw.handle))) {
    return reject(DwgOpaqueTableReferenceKind::RawFrame,
                  DwgOpaqueTableFailureKind::RawFrame);
  }
  const bool isTableStyle = isTableStyleRawObject(raw);
  if (raw.parentHandle != DRW::NoHandle &&
      !isFixedStructuralDwgHandle(raw.parentHandle)) {
    if (isTableStyle && !raw.typedPayloadValidated)
      return reject(DwgOpaqueTableReferenceKind::RawFrame,
                    DwgOpaqueTableFailureKind::RawFrame);
    if (!isTableStyle) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::OwnerGraph, raw.parentHandle);
    }
    const auto &dictionaries = metadata.dictionaries();
    const auto childCount = std::count_if(
        dictionaries.cbegin(), dictionaries.cend(), [&raw](const auto &record) {
          return record.handle == raw.parentHandle;
        });
    if (childCount != 1 || isFixedStructuralDwgHandle(raw.parentHandle) ||
        m_dwgWriteHandleRemap.count(raw.parentHandle) != 0) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::OwnerGraph, raw.parentHandle);
    }
    const auto child = std::find_if(dictionaries.cbegin(), dictionaries.cend(),
                                    [&raw](const auto &record) {
                                      return record.handle == raw.parentHandle;
                                    });
    const auto childIndex =
        static_cast<std::size_t>(std::distance(dictionaries.cbegin(), child));
    if (child == dictionaries.cend() || child->parentHandle == DRW::NoHandle ||
        child->handle == raw.handle || !isCanonicalDwgNamedDictionary(*child)) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::OwnerGraph, raw.parentHandle);
    }
    if (child->entries.size() != 1u || child->entries[0].name.empty() ||
        child->entries[0].handle != raw.handle) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::ChildEntry, raw.parentHandle);
    }
    const std::uint32_t rootSourceHandle = child->parentHandle;
    const auto rootCount =
        std::count_if(dictionaries.cbegin(), dictionaries.cend(),
                      [rootSourceHandle](const auto &record) {
                        return record.handle == rootSourceHandle;
                      });
    if (rootCount != 1)
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::OwnerGraph, raw.parentHandle);
    const auto root = std::find_if(dictionaries.cbegin(), dictionaries.cend(),
                                   [rootSourceHandle](const auto &record) {
                                     return record.handle == rootSourceHandle;
                                   });
    const auto rootIndex =
        static_cast<std::size_t>(std::distance(dictionaries.cbegin(), root));
    if (root == dictionaries.cend() || root->parentHandle != DRW::NoHandle ||
        root->handle == child->handle || root->handle == raw.handle ||
        !isCanonicalDwgNamedDictionary(*root) || root->entries.size() != 2u) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::OwnerGraph, raw.parentHandle);
    }
    if (root->entries[0].name != "ACAD_GROUP" ||
        root->entries[0].handle != DRW::DwgAcadGroupDictionaryHandle) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::SourceGroup,
                    root->entries[0].handle, 0);
    }
    if (root->entries[1].name.empty() ||
        root->entries[1].name == "ACAD_GROUP" ||
        root->entries[1].handle != child->handle) {
      return reject(DwgOpaqueTableReferenceKind::Owner,
                    DwgOpaqueTableFailureKind::RootEntry, raw.parentHandle);
    }

    DwgOpaqueTableOwnerGraphPlanRecord graph;
    graph.rawObjectIndex = rawObjectIndex;
    graph.rawSourceHandle = raw.handle;
    graph.rawOutputHandle = raw.handle;
    graph.rawOwnerHandle = raw.parentHandle;
    graph.rootDictionaryIndex = rootIndex;
    graph.childDictionaryIndex = childIndex;
    graph.rootSourceHandle = rootSourceHandle;
    graph.rootOutputHandle = DRW::DwgNamedObjectsDictionaryHandle;
    graph.childSourceHandle = child->handle;
    graph.childOutputHandle = child->handle;
    graph.rootEntryOrdinal = 1;
    graph.childEntryOrdinal = 0;
    graph.rootEntryName = root->entries[1].name;
    graph.childEntryName = child->entries[0].name;
    graph.rootIdentityDigest = dwgOpaqueTableDictionaryDigest(*root);
    graph.childIdentityDigest = dwgOpaqueTableDictionaryDigest(*child);
    result.ownerGraph = std::move(graph);
  }

  const auto fixedReferenceOutputHandle =
      [](DwgOpaqueTableReferenceKind kind,
         std::uint32_t handle) -> std::uint32_t {
    if (kind == DwgOpaqueTableReferenceKind::LineType &&
        (handle == DRW::DwgLtypeByBlockHandle ||
         handle == DRW::DwgLtypeByLayerHandle ||
         handle == DRW::DwgLtypeContinuousHandle)) {
      return handle;
    }
    if (kind == DwgOpaqueTableReferenceKind::TextStyle &&
        handle == DRW::DwgStandardTextStyleHandle) {
      return handle;
    }
    return 0;
  };
  const auto firstUnplannedReference =
      [&raw, rawObjectIndex, &result, &reject,
       &fixedReferenceOutputHandle](const std::vector<std::uint32_t> &handles,
                                    DwgOpaqueTableReferenceKind kind)
      -> std::optional<DwgOpaqueTableInspection> {
    for (std::size_t ordinal = 0; ordinal < handles.size(); ++ordinal) {
      const std::uint32_t handle = handles[ordinal];
      if (handle == DRW::NoHandle)
        continue;
      const std::uint32_t outputHandle =
          fixedReferenceOutputHandle(kind, handle);
      if (outputHandle == 0)
        return reject(kind, DwgOpaqueTableFailureKind::Reference, handle,
                      ordinal);
      DwgOpaqueTableReferencePlanRecord reference;
      reference.kind = kind;
      reference.producerRawObjectIndex = rawObjectIndex;
      reference.producerSourceHandle = raw.handle;
      reference.producerOutputHandle = raw.handle;
      reference.targetSourceHandle = handle;
      reference.targetOrdinal = ordinal;
      reference.targetDomain = DwgOpaqueTableReferenceTargetDomain::TableRecord;
      reference.targetOutputHandle = outputHandle;
      reference.proofPhase = DwgOpaqueTableReferenceProofPhase::TableRecords;
      result.referencePlan.push_back(reference);
    }
    return std::nullopt;
  };
  const bool isCellStyleMap =
      raw.recordName == "CELLSTYLEMAP" || raw.className == "AcDbCellStyleMap";
  const bool isTableContent =
      raw.recordName == "TABLECONTENT" || raw.className == "AcDbTableContent";
  if (isCellStyleMap) {
    std::size_t mapIndex = std::numeric_limits<std::size_t>::max();
    for (std::size_t index = 0; index < metadata.cellStyleMaps().size();
         ++index) {
      if (metadata.cellStyleMaps()[index].handle != raw.handle)
        continue;
      if (mapIndex != std::numeric_limits<std::size_t>::max()) {
        return reject(DwgOpaqueTableReferenceKind::AmbiguousSummary,
                      DwgOpaqueTableFailureKind::AmbiguousSummary, raw.handle,
                      index);
      }
      mapIndex = index;
    }
    if (mapIndex == std::numeric_limits<std::size_t>::max()) {
      return reject(DwgOpaqueTableReferenceKind::MissingSummary,
                    DwgOpaqueTableFailureKind::MissingSummary, raw.handle);
    }
    const auto &map = metadata.cellStyleMaps()[mapIndex];
    DwgOpaqueTableSummaryFingerprint &summary = result.summaryFingerprint;
    summary.kind = DwgOpaqueTableSummaryKind::CellStyleMap;
    summary.summaryIndex = mapIndex;
    summary.handle = map.handle;
    summary.parentHandle = map.parentHandle;
    summary.replayState = map.replayState;
    summary.relationCount = dwgOpaqueTableRelationCount(map);
    summary.identityDigest = dwgOpaqueTableSummaryDigest(map);
    if (map.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
        map.parentHandle != raw.parentHandle) {
      return reject(DwgOpaqueTableReferenceKind::InvalidSummary,
                    DwgOpaqueTableFailureKind::InvalidSummary,
                    map.parentHandle);
    }
    if (const auto reference = firstUnplannedReference(
            map.m_textStyleHandles, DwgOpaqueTableReferenceKind::TextStyle)) {
      return *reference;
    }
    if (const auto reference = firstUnplannedReference(
            map.m_lineTypeHandles, DwgOpaqueTableReferenceKind::LineType)) {
      return *reference;
    }
    result.eligible = true;
    return result;
  }

  if (!isTableStyle && !isTableContent)
    return reject(DwgOpaqueTableReferenceKind::RawFrame,
                  DwgOpaqueTableFailureKind::RawFrame);
  std::size_t tableIndex = std::numeric_limits<std::size_t>::max();
  for (std::size_t index = 0; index < metadata.tables().size(); ++index) {
    const auto &candidate = metadata.tables()[index];
    const bool matchingKind = isTableStyle
                                  ? candidate.nativeTableStyle.has_value()
                                  : candidate.recordName == "TABLECONTENT";
    if (candidate.handle != raw.handle || !matchingKind)
      continue;
    if (tableIndex != std::numeric_limits<std::size_t>::max()) {
      return reject(DwgOpaqueTableReferenceKind::AmbiguousSummary,
                    DwgOpaqueTableFailureKind::AmbiguousSummary, raw.handle,
                    index);
    }
    tableIndex = index;
  }
  if (tableIndex == std::numeric_limits<std::size_t>::max()) {
    return reject(DwgOpaqueTableReferenceKind::MissingSummary,
                  DwgOpaqueTableFailureKind::MissingSummary, raw.handle);
  }
  const auto &table = metadata.tables()[tableIndex];
  DwgOpaqueTableSummaryFingerprint &summary = result.summaryFingerprint;
  summary.kind = isTableStyle ? DwgOpaqueTableSummaryKind::TableStyle
                              : DwgOpaqueTableSummaryKind::TableContent;
  summary.summaryIndex = tableIndex;
  summary.handle = table.handle;
  summary.parentHandle = table.parentHandle;
  summary.replayState = table.replayState;
  summary.fallbackRendered = table.fallbackRendered;
  summary.fallbackInvalidated = table.fallbackInvalidated;
  summary.relationCount = dwgOpaqueTableRelationCount(table);
  summary.identityDigest = dwgOpaqueTableSummaryDigest(table);
  if (table.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
      table.fallbackRendered || table.fallbackInvalidated ||
      table.parentHandle != raw.parentHandle) {
    return reject(DwgOpaqueTableReferenceKind::InvalidSummary,
                  DwgOpaqueTableFailureKind::InvalidSummary,
                  table.parentHandle);
  }
  if (table.tableStyleHandle != DRW::NoHandle) {
    return reject(DwgOpaqueTableReferenceKind::TableStyle,
                  DwgOpaqueTableFailureKind::Reference, table.tableStyleHandle);
  }
  if (table.m_tableUnknownHandle != DRW::NoHandle) {
    return reject(DwgOpaqueTableReferenceKind::Unknown,
                  DwgOpaqueTableFailureKind::Reference,
                  table.m_tableUnknownHandle);
  }
  if (const auto reference = firstUnplannedReference(
          table.valueHandles, DwgOpaqueTableReferenceKind::Value)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.blockHandles, DwgOpaqueTableReferenceKind::Block)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.fieldHandles, DwgOpaqueTableReferenceKind::Field)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.attributeHandles, DwgOpaqueTableReferenceKind::Attribute)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.geometryHandles, DwgOpaqueTableReferenceKind::Geometry)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.textStyleHandles, DwgOpaqueTableReferenceKind::TextStyle)) {
    return *reference;
  }
  if (const auto reference = firstUnplannedReference(
          table.lineTypeHandles, DwgOpaqueTableReferenceKind::LineType)) {
    return *reference;
  }
  result.eligible = true;
  return result;
}

bool RS_FilterDXFRW::isDwgOpaqueTableRawSelected(
    std::size_t rawObjectIndex) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (!plan.frozen || !plan.valid)
    return false;
  const auto it = plan.opaqueTableRecordIndexes.find(rawObjectIndex);
  if (it == plan.opaqueTableRecordIndexes.end() ||
      it->second.admissionRecordIndex >= plan.records.size()) {
    return false;
  }
  const DwgExportAdmissionRecord &record =
      plan.records[it->second.admissionRecordIndex];
  return record.family == DwgExportAdmissionFamily::OpaqueTable &&
         record.policy == DwgExportAdmissionPolicy::SameVersionRaw &&
         record.sourceOrdinal == rawObjectIndex;
}

bool RS_FilterDXFRW::isDwgTypedPlotSettingsSelected(std::size_t index) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (!plan.frozen || !plan.valid)
    return false;
  const auto it = plan.plotSettingsRecordIndexes.find(index);
  if (it == plan.plotSettingsRecordIndexes.end() ||
      it->second >= plan.records.size()) {
    return false;
  }
  const DwgExportAdmissionPolicy policy = plan.records[it->second].policy;
  return policy == DwgExportAdmissionPolicy::Native ||
         policy == DwgExportAdmissionPolicy::Typed;
}

bool RS_FilterDXFRW::isDwgRawPlotSettingsSelected(
    std::uint32_t sourceHandle) const {
  return m_dwgExportAdmissionPlan.frozen && m_dwgExportAdmissionPlan.valid &&
         sourceHandle != 0 &&
         m_dwgExportAdmissionPlan.rawPlotSettingsHandles.count(sourceHandle) !=
             0;
}

bool RS_FilterDXFRW::prepareDwgEntityWritePlans() {
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return true;

  const DRW::Version version = m_dwgW->getVersion();
  const std::uint16_t mleaderClassNumber =
      version >= DRW::AC1024
          ? m_dwgW->getDwgTypedClassNumber("AcDbMLeader", "MULTILEADER",
                                           DRW_MLeader::kDwgClassNum)
          : 0;
  const auto fixedRoute = [](DwgTypedConversionFixedRoute route)
      -> std::optional<DwgFixedEntityRoute> {
    switch (route) {
    case DwgTypedConversionFixedRoute::PointExtrusion:
      return DwgFixedEntityRoute::PointExtrusion;
    case DwgTypedConversionFixedRoute::LineExtrusion:
      return DwgFixedEntityRoute::LineExtrusion;
    case DwgTypedConversionFixedRoute::Circle:
      return DwgFixedEntityRoute::Circle;
    case DwgTypedConversionFixedRoute::Arc:
      return DwgFixedEntityRoute::Arc;
    case DwgTypedConversionFixedRoute::Ray:
      return DwgFixedEntityRoute::Ray;
    case DwgTypedConversionFixedRoute::Xline:
      return DwgFixedEntityRoute::Xline;
    case DwgTypedConversionFixedRoute::Trace:
      return DwgFixedEntityRoute::Trace;
    case DwgTypedConversionFixedRoute::Solid:
      return DwgFixedEntityRoute::Solid;
    case DwgTypedConversionFixedRoute::Face3d:
      return DwgFixedEntityRoute::Face3d;
    }
    return std::nullopt;
  };
  const auto stage = [this, version](
                         const RS_Entity *entity, DwgEntityWritePlanRoute route,
                         DwgFixedEntityRoute fixed, std::uint16_t frameType) {
    if (entity == nullptr || entity->sourceHandle() == 0 || frameType == 0 ||
        m_dwgWriteDuplicateEntityHandles.count(entity->sourceHandle()) != 0) {
      return false;
    }
    const auto entityIt = m_dwgWriteEntityHandleByEntity.find(entity);
    return entityIt != m_dwgWriteEntityHandleByEntity.end() &&
           stageDwgEntityWritePlan(entity, entity->sourceHandle(),
                                   entityIt->second, route, fixed, frameType,
                                   version);
  };
  const auto inspect = [&](RS_EntityContainer *container,
                           bool reconstructsSidecars) {
    if (container == nullptr)
      return true;
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
          hasNoOwnRecord(entity) || entity->sourceHandle() == 0) {
        continue;
      }

      if (entity->rtti() == RS2::EntityMLeader) {
        const auto *mleader = static_cast<const LC_MLeader *>(entity);
        const DwgMLeaderWriteRoute route =
            selectDwgMLeaderWriteRoute(mleader->getData(), version);
        if (route == DwgMLeaderWriteRoute::Invalid)
          return false;
        if (route == DwgMLeaderWriteRoute::Native &&
            (mleaderClassNumber < 500 ||
             !stage(entity, DwgEntityWritePlanRoute::CustomSingleFrame,
                    DwgFixedEntityRoute::Line, mleaderClassNumber))) {
          return false;
        }
        continue;
      }

      if (hasValidDwg3DLineSidecar(entity)) {
        if (!reconstructsSidecars ||
            !stage(entity, DwgEntityWritePlanRoute::CustomSingleFrame,
                   DwgFixedEntityRoute::Line, DRW_3DLine::kDwgClassNum)) {
          return false;
        }
        continue;
      }

      if (hasDwgUnderlaySidecar(entity)) {
        DwgUnderlaySidecar sidecar;
        if (!reconstructsSidecars || version < DRW::AC1015 ||
            !parseDwgUnderlaySidecar(entity, sidecar)) {
          return false;
        }
        const auto &definitions =
            m_graphic->dwgAdvancedMetadata().underlayDefinitions();
        const bool hasDefinition = std::any_of(
            definitions.cbegin(), definitions.cend(),
            [&sidecar](const auto &definition) {
              return definition.replayState ==
                         LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
                     definition.handle == sidecar.value.definitionHandle &&
                     static_cast<int>(definition.kind) ==
                         static_cast<int>(sidecar.value.kind);
            });
        if (!hasDefinition)
          return false;
        const std::uint16_t classNumber =
            underlayEntityClassNumber(sidecar.value.kind, m_dwgW);
        if (classNumber < 500 ||
            !stage(entity, DwgEntityWritePlanRoute::CustomSingleFrame,
                   DwgFixedEntityRoute::Line, classNumber)) {
          return false;
        }
        continue;
      }

      if (hasDwgTypedConversionSidecar(entity)) {
        const auto descriptor = findDwgTypedConversionFixedDescriptor(entity);
        if (!descriptor)
          return false;
        const auto route = fixedRoute(descriptor->route);
        if (!reconstructsSidecars || !route ||
            !stage(entity, DwgEntityWritePlanRoute::FixedSingleFrame, *route,
                   descriptor->wireType)) {
          return false;
        }
        continue;
      }

      if (entity->rtti() == RS2::EntityPoint &&
          !hasDwgTypedConversionSidecar(entity) &&
          !stage(entity, DwgEntityWritePlanRoute::FixedSingleFrame,
                 DwgFixedEntityRoute::Point, dwgType::POINT)) {
        return false;
      }

      if (entity->rtti() == RS2::EntityCircle &&
          !stage(entity, DwgEntityWritePlanRoute::FixedSingleFrame,
                 DwgFixedEntityRoute::Circle, dwgType::CIRCLE)) {
        return false;
      }

      if (entity->rtti() == RS2::EntityArc &&
          !stage(entity, DwgEntityWritePlanRoute::FixedSingleFrame,
                 DwgFixedEntityRoute::Arc, dwgType::ARC)) {
        return false;
      }

      if (entity->rtti() == RS2::EntityLine &&
          !hasDwgTypedConversionSidecar(entity) &&
          !stage(entity, DwgEntityWritePlanRoute::FixedSingleFrame,
                 DwgFixedEntityRoute::Line, dwgType::LINE)) {
        return false;
      }
    }
    return true;
  };

  if (!inspect(m_graphic, /*reconstructsSidecars=*/true))
    return false;
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted() &&
        !inspect(block, /*reconstructsSidecars=*/true)) {
      return false;
    }
  }
  return true;
}

bool RS_FilterDXFRW::admitDwgEntityWritePlans() {
  if (m_dwgW == nullptr)
    return true;

  for (const auto &entry : m_dwgWriteEntityPlansByEntity) {
    const DwgEntityWritePlan &plan = entry.second;
    if (plan.admitted) {
      if (plan.committed)
        return false;
      continue;
    }

    bool admitted = false;
    if (plan.route == DwgEntityWritePlanRoute::FixedSingleFrame) {
      admitted = admitDwgFixedEntityFrame(plan.fixedRoute, plan.sourceHandle,
                                          plan.outputHandle,
                                          plan.expectedFrameType, plan.version);
    } else {
      admitted =
          plan.expectedFrameType >= 500 &&
          admitDwgClassFrameDescriptor(
              DwgWriteSourceKind::Entity, plan.sourceHandle, plan.outputHandle,
              plan.expectedFrameType, 0, plan.version) &&
          m_dwgW->registerDwgEntityClassInstance(plan.expectedFrameType,
                                                 plan.outputHandle);
    }
    if (!admitted || !admitDwgEntityWritePlan(plan.entity))
      return false;
  }
  return true;
}

bool RS_FilterDXFRW::commitDwgEntityWrite(const RS_Entity *entity) {
  if (m_dwgW == nullptr || entity == nullptr)
    return false;

  const auto entityIt = m_dwgWriteEntityHandleByEntity.find(entity);
  if (entityIt == m_dwgWriteEntityHandleByEntity.end())
    return entity->sourceHandle() == 0;

  const std::uint32_t outputHandle = entityIt->second;
  const auto *frame = findDwgWriteObjectOccurrences(outputHandle);
  if (frame == nullptr) {
    m_writeFailed = true;
    return false;
  }
  if (DwgEntityWritePlan *plan = findDwgEntityWritePlan(entity)) {
    if (!plan->admitted || plan->outputHandle != outputHandle ||
        plan->sourceHandle != entity->sourceHandle()) {
      m_writeFailed = true;
      return false;
    }
    if (plan->route == DwgEntityWritePlanRoute::FixedSingleFrame) {
      if (!commitDwgFixedEntityFrame(plan->fixedRoute, plan->sourceHandle,
                                     outputHandle, *frame)) {
        m_writeFailed = true;
        return false;
      }
    } else if (!commitDwgClassFrame(DwgWriteSourceKind::Entity,
                                    plan->sourceHandle, outputHandle,
                                    plan->expectedFrameType)) {
      m_writeFailed = true;
      return false;
    }
    if (!commitDwgEntityWritePlan(entity, *frame)) {
      m_writeFailed = true;
      return false;
    }
  } else {
    // Unmigrated routes retain their established receipt behavior until
    // their multi-frame/metadata contracts join the shared plan.
    const DwgWriteSourceKey fixedSourceKey{DwgWriteSourceKind::Entity,
                                           entity->sourceHandle(), 0};
    if (entity->sourceHandle() != 0) {
      const auto fixedIt =
          m_dwgWriteFixedEntityFrameReceiptsBySource.find(fixedSourceKey);
      if (fixedIt != m_dwgWriteFixedEntityFrameReceiptsBySource.end() &&
          !commitDwgFixedEntityFrame(fixedIt->second.route,
                                     entity->sourceHandle(), outputHandle,
                                     *frame)) {
        m_writeFailed = true;
        return false;
      }
    }
    if (entity->sourceHandle() != 0 &&
        m_dwgW->hasDwgClassDefinition(frame->classNumber) &&
        (!admitDwgClassFrameDescriptor(
             DwgWriteSourceKind::Entity, entity->sourceHandle(), outputHandle,
             frame->classNumber, 0, m_dwgW->getVersion()) ||
         !commitDwgClassFrame(DwgWriteSourceKind::Entity,
                              entity->sourceHandle(), outputHandle,
                              frame->classNumber))) {
      m_writeFailed = true;
      return false;
    }
  }

  if (!commitDwgWriteIdentity(
          RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Entity,
          outputHandle)) {
    m_writeFailed = true;
    return false;
  }

  const std::uint32_t sourceHandle = entity->sourceHandle();
  if (sourceHandle != 0 &&
      m_dwgWriteDuplicateEntityHandles.count(sourceHandle) == 0) {
    m_dwgWriteEntityHandlesEmitted.insert(sourceHandle);
  }
  return true;
}

bool RS_FilterDXFRW::recordDwgWriteObjectOccurrences(
    std::uint32_t outputHandle, const DRW::DwgObjectFrameReceipt &frame) {
  if (m_dwgW == nullptr)
    return false;

  // Bind the provenance token to the writer's current committed frame. A
  // copied receipt from an earlier object must not be attached to this one.
  DRW::DwgObjectFrameReceipt currentFrame;
  if (!m_dwgW->getLastDwgObjectFrame(currentFrame) || !currentFrame.valid ||
      currentFrame.generation != frame.generation ||
      currentFrame.objectHandle != frame.objectHandle ||
      currentFrame.version != frame.version)
    return false;

  return RS_FilterDXFRW_DwgWriteIdentityRegistry::
      recordDwgWriteObjectOccurrences(outputHandle, frame);
}

bool RS_FilterDXFRW::recordDwgEntityFrame(std::uint32_t outputHandle) {
  if (m_dwgW == nullptr || outputHandle == 0)
    return false;

  DRW::DwgObjectFrameReceipt frame;
  if (!m_dwgW->getLastDwgObjectFrame(frame) ||
      !recordDwgWriteObjectOccurrences(outputHandle, frame)) {
    m_writeFailed = true;
    return false;
  }
  return true;
}

bool RS_FilterDXFRW::commitDwgPolylineCompound(const RS_Entity *anchor) {
  DRW::DwgCompoundEntityWriteReceipt receipt;
  if (m_dwgW == nullptr || anchor == nullptr ||
      !m_dwgW->getLastDwgCompoundEntityWriteReceipt(receipt) ||
      !receipt.valid || receipt.parentHandle == 0 ||
      receipt.frames.size() < 3 ||
      receipt.frames.front().role != DRW::DwgCompoundEntityFrameRole::Parent ||
      receipt.frames.back().role != DRW::DwgCompoundEntityFrameRole::SeqEnd) {
    return false;
  }

  std::set<std::uint32_t> handles;
  std::set<std::uint64_t> generations;
  for (std::size_t index = 0; index < receipt.frames.size(); ++index) {
    const auto &expected = receipt.frames[index];
    const bool isParent = index == 0;
    const bool isSeqEnd = index + 1 == receipt.frames.size();
    if (!expected.frame.valid || expected.frame.generation == 0 ||
        expected.frame.objectHandle == 0 ||
        expected.frame.version != m_dwgW->getVersion() ||
        !handles.insert(expected.frame.objectHandle).second ||
        !generations.insert(expected.frame.generation).second ||
        (isParent &&
         expected.role != DRW::DwgCompoundEntityFrameRole::Parent) ||
        (!isParent && !isSeqEnd &&
         expected.role != DRW::DwgCompoundEntityFrameRole::Vertex) ||
        (isSeqEnd &&
         expected.role != DRW::DwgCompoundEntityFrameRole::SeqEnd)) {
      return false;
    }
  }
  if (receipt.frames.front().frame.objectHandle != receipt.parentHandle)
    return false;

  const auto checkpoint = checkpointDwgWriteIdentity();
  const auto fail = [this, &checkpoint]() {
    restoreDwgWriteIdentity(checkpoint);
    return false;
  };
  for (const auto &entry : receipt.frames) {
    if (!RS_FilterDXFRW_DwgWriteIdentityRegistry::
            recordDwgWriteObjectOccurrences(entry.frame.objectHandle,
                                            entry.frame)) {
      return fail();
    }
  }

  const std::uint32_t parentHandle = receipt.parentHandle;
  const bool parentCommitted = anchor->sourceHandle() == 0
                                   ? commitDwgGeneratedEntityWrite(parentHandle)
                                   : commitDwgEntityWrite(anchor);
  if (!parentCommitted)
    return fail();

  for (std::size_t index = 1; index < receipt.frames.size(); ++index) {
    const std::uint32_t childHandle = receipt.frames[index].frame.objectHandle;
    if (!reserveDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild, 0,
                                 childHandle) ||
        !selectDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild, 0,
                                childHandle) ||
        !commitDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild,
                                childHandle)) {
      return fail();
    }
  }
  return true;
}

void RS_FilterDXFRW::rollbackDwgEntityWrite(const RS_Entity *entity) {
  if (m_dwgW == nullptr || entity == nullptr)
    return;

  const auto entityIt = m_dwgWriteEntityHandleByEntity.find(entity);
  if (entityIt == m_dwgWriteEntityHandleByEntity.end())
    return;

  (void)rollbackDwgWriteIdentity(
      RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Entity,
      entityIt->second);
}

#endif // DWGSUPPORT
