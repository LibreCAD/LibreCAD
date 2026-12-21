/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_FILTERDXFRWDWGOBJECTWRITER_H
#define LC_FILTERDXFRWDWGOBJECTWRITER_H

#include "lc_filterdxfrwdetail.h"

// One writer per OBJECTS section. The same reference context and object
// selection must be used for raw replay and all subsequent native writes.
struct RS_FilterDXFRW::DwgObjectWriter {
  explicit DwgObjectWriter(RS_FilterDXFRW &owner)
      : filter(owner), metadata(owner.m_graphic->dwgAdvancedMetadata()) {}
  void write();

private:
  RS_FilterDXFRW &filter;
  const LC_DwgAdvancedMetadata &metadata;
  struct DwgWriteReferenceContext {
    DwgWriteSourceKind producerKind = DwgWriteSourceKind::Object;
    std::uint32_t producerSourceHandle = 0;
    std::uint32_t producerOutputHandle = 0;
  } referenceContext;
  const bool canWriteModernObjects = filter.m_dwgW->getVersion() >= DRW::AC1021;
  // PR 13a/b/c/d — DICTIONARY (ODA fixed type 42), XRECORD (type 79),
  // GROUP (type 72), LAYOUT (type 82), and ACDBPLACEHOLDER (type 80)
  // are universally available since R2000.  Their encoders gate
  // AC1018+-only fields (e.g., LAYOUT shadePlot* + viewportCount
  // RawLong32 + plotViewHandle) on `version >= DRW::AC1018`, and
  // the AC1015-only plotViewName branch on `version < DRW::AC1018`.
  // ACDBPLACEHOLDER's encoder has no version-gated body fields —
  // only the standard string/handle split-buffer routing on
  // `version > AC1018`.  Encoder smoke tests cover
  // AC1015/AC1018/AC1024/AC1027/AC1032 round-trip (see
  // `[dictionary]` / `[xrecord]` / `[group]` / `[layout]` /
  // `[placeholder]` cases).  Broaden the dispatch gate for these
  // families from AC1021+ to AC1015+ ahead of the long-tail
  // families which still need their own validation.
  const bool canWriteFixedTypeObjects =
      filter.m_dwgW->getVersion() >= DRW::AC1015;
  const bool canWriteDbColor = filter.m_dwgW->getVersion() >= DRW::AC1018;
  const bool canWriteAssociativeObjects =
      filter.m_dwgW->getVersion() >= DRW::AC1021;
  // PR 13f — custom-class families with version-clean encoders +
  // round-trip-grade Records dispatch on the broadened gate
  // (≥AC1015).  Matches the same gate used in writeDwgClasses for
  // the CLASSES section entry registration; the entry and the
  // OBJECTS instance must land together or the reader's class
  // lookup fails and the object is silently dropped (see plan's
  // "Discovered during PR 13f" notes).
  const bool canRegisterCustomClassObjects =
      filter.m_dwgW->getVersion() >= DRW::AC1015;

  bool hasBlockedReplay = false;
  int blockedWriterRejected = 0;
  void rejectObject() {
    hasBlockedReplay = true;
    ++blockedWriterRejected;
  }

  bool prepareNativeObjects();
  void writeFixedObjects();
  template <typename Object>
  void writeTypedObject(std::uint32_t sourceHandle, Object &object,
                        bool (dwgRW::*writeObject)(Object *), int &count);
  void writeClassObjects();
  void writeClassIndexes();
  void writeDictionariesAndFields();
  void writeDefinitions();
  void reportNativeCounts() const;

  std::set<std::uint32_t> nativeSunHandles;
  std::set<std::uint32_t> nativeSunStudyHandles;
  std::set<std::uint32_t> nativeMotionPathHandles;
  std::set<std::uint32_t> nativeCurvePathHandles;
  std::set<std::uint32_t> nativePointPathHandles;
  std::set<std::uint32_t> nativeObjectPtrHandles;
  std::set<std::uint32_t> nativePartialViewingIndexHandles;
  std::set<std::uint32_t> nativeRenderSettingsHandles;
  std::set<std::uint32_t> nativeVisualStyleHandles;
  std::set<std::uint32_t> nativeTvDevicePropertiesHandles;
  std::set<std::uint32_t> nativeViewportEntityHeaderHandles;
  std::set<std::uint32_t> nativeVxControlHandles;
  std::set<std::uint32_t> nativeVxTableRecordHandles;
  std::set<std::uint32_t> nativePlaceholderHandles;
  std::set<std::uint32_t> nativeVbaProjectHandles;
  std::set<std::uint32_t> nativeMLeaderStyleHandles;
  std::set<std::uint32_t> nativeMaterialHandles;
  std::set<std::uint32_t> nativeLightListHandles;
  std::set<std::uint32_t> nativeBackgroundHandles;
  std::set<std::uint32_t> nativeDictionaryHandles;
  std::set<std::size_t> ownerGraphDictionaryIndexes;
  std::set<std::uint32_t> nativeXRecordHandles;
  std::set<std::uint32_t> nativeLayoutHandles;
  std::set<std::uint32_t> nativeGroupHandles;
  std::set<std::uint32_t> nativeMLineStyleHandles;
  std::set<std::uint32_t> nativeTableStyleHandles;
  std::set<std::uint32_t> nativeDbColorHandles;
  std::set<std::uint32_t> nativeDimensionAssociationHandles;
  std::set<std::uint32_t> nativeEvaluationGraphHandles;
  std::set<std::uint32_t> nativeBlockRepresentationHandles;
  std::set<std::uint32_t> nativeRasterVariablesHandles;
  std::set<std::uint32_t> nativeWipeoutVariablesHandles;
  std::set<std::uint32_t> nativeGeoDataHandles;
  std::set<std::uint32_t> nativeSpatialFilterHandles;
  // PR 8d.2a — five small no-storage OBJECTS families.
  std::set<std::uint32_t> nativeScaleHandles;
  std::set<std::uint32_t> nativeIDBufferHandles;
  std::set<std::uint32_t> nativeLayerIndexHandles;
  std::set<std::uint32_t> nativeSpatialIndexHandles;
  std::set<std::uint32_t> nativeDictionaryVarHandles;
  // PR 8d.2b — four larger no-storage OBJECTS families.
  std::set<std::uint32_t> nativeDictionaryWithDefaultHandles;
  std::set<std::uint32_t> nativeSortEntsTableHandles;
  std::set<std::uint32_t> nativeFieldListHandles;
  std::set<std::uint32_t> nativeFieldHandles;
  std::set<std::uint32_t> nativeUnderlayDefinitionHandles;
  std::set<std::uint32_t> nativePointCloudDefinitionHandles;
  std::set<std::uint32_t> nativeNavisworksModelDefinitionHandles;
  std::set<std::uint32_t> nativePointCloudColorMapHandles;
  std::set<std::uint32_t> nativeSectionHandles;
  std::set<std::uint32_t> nativeObjectHandles;
  int nativeSunObjects = 0;
  int nativeSunStudyObjects = 0;
  int nativeMotionPathObjects = 0;
  int nativeCurvePathObjects = 0;
  int nativePointPathObjects = 0;
  int nativeObjectPtrObjects = 0;
  int nativePartialViewingIndexObjects = 0;
  int nativeRenderSettingsObjects = 0;
  int nativeVisualStyleObjects = 0;
  int nativeTvDevicePropertiesObjects = 0;
  int nativeVxControlObjects = 0;
  int nativeVxTableRecordObjects = 0;
  int nativePlaceholderObjects = 0;
  int nativeVbaProjectObjects = 0;
  int nativeMLeaderStyleObjects = 0;
  int nativeMaterialObjects = 0;
  int nativeLightListObjects = 0;
  int nativeBackgroundObjects = 0;
  int nativeDictionaryObjects = 0;
  int nativeXRecordObjects = 0;
  int nativeLayoutObjects = 0;
  int nativeGroupObjects = 0;
  int nativeMLineStyleObjects = 0;
  int nativeTableStyleObjects = 0;
  int nativeDbColorObjects = 0;
  int nativeDimensionAssociationObjects = 0;
  int nativeEvaluationGraphObjects = 0;
  int nativeRasterVariablesObjects = 0;
  int nativeWipeoutVariablesObjects = 0;
  int nativeGeoDataObjects = 0;
  int nativeSpatialFilterObjects = 0;
  int nativeScaleObjects = 0;
  int nativeIDBufferObjects = 0;
  int nativeLayerIndexObjects = 0;
  int nativeSpatialIndexObjects = 0;
  int nativeDictionaryVarObjects = 0;
  // PR 8d.2b — four larger no-storage OBJECTS families.
  int nativeDictionaryWithDefaultObjects = 0;
  int nativeSortEntsTableObjects = 0;
  int nativeFieldListObjects = 0;
  int nativeFieldObjects = 0;
  int nativeUnderlayDefinitionObjects = 0;
  int nativePointCloudDefinitionObjects = 0;
  int nativeNavisworksModelDefinitionObjects = 0;
  int nativePointCloudColorMapObjects = 0;
  int nativeSectionObjects = 0;

  std::uint32_t remapHandle(std::uint32_t h);
  bool recordOptionalDrop(
      std::uint32_t targetSourceHandle, DwgWriteReferenceStatus targetStatus,
      const char *referenceName, std::uint32_t referenceOrdinal,
      const char *reason,
      DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object);
  bool recordRetainedReference(std::uint32_t targetSourceHandle,
                               std::uint32_t targetOutputHandle,
                               DwgWriteSourceKind targetKind,
                               const char *referenceName,
                               std::uint32_t referenceOrdinal,
                               std::uint8_t wireHandleCode, bool required);
  bool isLiveDwgWriteReference(DwgWriteReferenceStatus status);
  void sanitizeOptionalCommonHandle(
      std::uint32_t &handle, const char *kind,
      std::uint32_t referenceOrdinal = 0,
      std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  void sanitizeOptionalEntityHandle(
      std::uint32_t &handle, const char *kind,
      std::uint32_t referenceOrdinal = 0,
      std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  std::uint32_t resolveRequiredEntityHandle(std::uint32_t sourceHandle,
                                            const char *referenceKind);
  std::optional<std::pair<std::uint32_t, DwgWriteSourceKind>>
  resolveRequiredEntityReference(std::uint32_t sourceHandle,
                                 const char *referenceKind);
  std::uint32_t
  remapRequiredEntityHandle(std::uint32_t sourceHandle,
                            const char *referenceKind,
                            std::uint32_t referenceOrdinal = 0,
                            std::uint8_t wireHandleCode = DRW::DwgHardPointer);
  std::uint32_t
  remapRequiredObjectHandle(std::uint32_t sourceHandle,
                            const char *referenceKind,
                            std::uint32_t referenceOrdinal = 0,
                            std::uint8_t wireHandleCode = DRW::DwgHardPointer);
  bool remapRequiredEntityList(std::vector<std::uint32_t> &handles,
                               const char *referenceKind);
  std::uint32_t remapEntityHandle(std::uint32_t sourceHandle,
                                  const char *referenceKind);
  std::uint32_t remapSectionObjectHandle(std::uint32_t sourceHandle,
                                         const char *referenceKind);
  std::uint32_t
  remapBlockOwnerHandle(std::uint32_t sourceHandle,
                        const char *referenceKind = "DWG block owner",
                        std::uint32_t referenceOrdinal = 0,
                        std::uint8_t wireHandleCode = DRW::DwgSoftPointer,
                        bool recordReceipt = true);
  std::uint32_t remapRequiredSortBlockOwnerHandle(std::uint32_t sourceHandle);
  std::uint32_t
  remapObjectOwnerHandle(std::uint32_t sourceHandle,
                         const char *referenceKind = "DWG object owner",
                         std::uint32_t referenceOrdinal = 0,
                         std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  std::uint32_t
  remapNamedTableHandle(std::uint32_t sourceHandle,
                        const std::map<std::uint32_t, std::uint32_t> &remap,
                        const char *referenceKind,
                        std::uint32_t referenceOrdinal = 0,
                        std::uint8_t wireHandleCode = DRW::DwgHardPointer);
  std::uint32_t remapViewHandle(std::uint32_t sourceHandle,
                                const char *referenceKind,
                                std::uint32_t referenceOrdinal = 0);
  std::uint32_t remapUcsHandle(std::uint32_t sourceHandle,
                               const char *referenceKind,
                               std::uint32_t referenceOrdinal = 0);
  std::uint32_t remapVportHandle(std::uint32_t sourceHandle,
                                 const char *referenceKind,
                                 std::uint32_t referenceOrdinal = 0);
  std::uint32_t
  remapTableHandle(std::uint32_t sourceHandle, const std::string &sourceName,
                   const std::map<std::string, std::uint32_t> &outputHandles,
                   const char *referenceKind,
                   std::uint32_t referenceOrdinal = 0,
                   std::uint8_t wireHandleCode = DRW::DwgHardPointer);
  void remapEntryHandle(DRW_TableEntry &e);
  void remapEntry(DRW_TableEntry &e);
  void sanitizeDictionaryOwner(std::uint32_t &parentHandle, const char *kind);
  bool sanitizeDictionaryEntries(DRW_Dictionary &dictionary);
  void sanitizeObjectHandle(std::uint32_t &handle, const char *kind,
                            std::uint32_t referenceOrdinal = 0,
                            std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  bool sanitizeCommonObjectReferences(DRW_TableEntry &entry, const char *kind);
  void sanitizeIndexedObjectHandle(
      std::uint32_t &handle, const char *kind,
      std::uint32_t referenceOrdinal = 0,
      std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  void
  sanitizeIndexedObjectList(std::vector<std::uint32_t> &handles,
                            const char *kind,
                            std::uint8_t wireHandleCode = DRW::DwgSoftPointer);
  bool remapRequiredFieldChildren(std::vector<std::uint32_t> &handles);
  bool remapRequiredFieldObjects(std::vector<std::uint32_t> &handles);
  bool remapRequiredFieldCadValue(DRW_CadValue &value, const char *kind,
                                  std::uint32_t ordinal);

  // Select an OBJECT carrier only for the duration of its actual writer
  // call. Dependent receipts must be admitted before this transaction
  // commits, otherwise a late validation failure leaves no retry point.
  template <typename Write, typename Complete>
  bool writeDwgObjectWithCompletion(
      RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind kind,
      std::uint32_t sourceHandle, const Write &write, const Complete &complete,
      std::uint32_t sourceOrdinal = 0) {
    const bool isGenerated = sourceHandle == 0;
    if (filter.m_writeFailed ||
        (isGenerated ? sourceOrdinal == 0 : sourceOrdinal != 0))
      return false;
    if (!isGenerated && filter.isDwgWriteSourceAmbiguous(sourceHandle, kind)) {
      filter.m_writeFailed = true;
      return false;
    }
    const auto identityCheckpoint = filter.checkpointDwgWriteIdentity();
    const std::uint32_t outputHandle =
        isGenerated ? 0 : remapHandle(sourceHandle);
    if (!isGenerated &&
        !filter.selectDwgWriteIdentity(kind, sourceHandle, outputHandle)) {
      filter.m_writeFailed = true;
      return false;
    }
    std::uint16_t admittedClassNumber = 0;
    bool classAdmissionCommitted = false;
    const bool hasClassAdmission = filter.findDwgClassFrameAdmission(
        kind, sourceHandle, outputHandle, admittedClassNumber,
        classAdmissionCommitted, sourceOrdinal);
    std::uint16_t writerClassNumber = 0;
    const bool hasWriterClass =
        !isGenerated && filter.m_dwgW->getDwgClassInstanceClass(
                            outputHandle, writerClassNumber);
    const bool classAdmissionMismatch =
        hasClassAdmission &&
        (classAdmissionCommitted ||
         (!isGenerated && admittedClassNumber != writerClassNumber));
    if ((!isGenerated && hasClassAdmission != hasWriterClass) ||
        (isGenerated && !hasClassAdmission) || classAdmissionMismatch) {
      filter.restoreDwgWriteIdentity(identityCheckpoint);
      filter.m_writeFailed = true;
      return false;
    }
    const std::uint64_t transaction =
        filter.m_dwgW->beginDwgWriteTransaction(false, false, false);
    if (transaction == 0) {
      filter.restoreDwgWriteIdentity(identityCheckpoint);
      filter.m_writeFailed = true;
      return false;
    }
    std::uint32_t dataStorageCommitHandle = 0;
    std::uint32_t recordedOutputHandle = 0;
    bool objectOccurrencesRecorded = false;
    const auto rollback = [&]() {
      filter.m_dwgW->clearDwgObjectFrameProvenance();
      (void)filter.m_dwgW->rollbackDwgWriteTransaction(transaction);
      if (objectOccurrencesRecorded)
        (void)filter.rollbackDwgWriteObjectOccurrences(recordedOutputHandle);
      if (dataStorageCommitHandle != 0) {
        filter.m_dwgDataStorageCommittedKinds.erase(dataStorageCommitHandle);
        filter.failDwgDataStorageCommit(dataStorageCommitHandle);
      }
      filter.restoreDwgWriteIdentity(identityCheckpoint);
      filter.m_writeFailed = true;
    };
    const DwgDataStorageCarrier::Kind actualKind =
        kind == DwgWriteSourceKind::RawCarrier
            ? DwgDataStorageCarrier::Kind::Raw
            : DwgDataStorageCarrier::Kind::Typed;
    if (!filter.bindDwgDataStorageFrame(sourceHandle, actualKind)) {
      rollback();
      return false;
    }
    // Class-backed ordinary OBJECTS registrations are admitted by the
    // low-level writer before CLASSES is serialized. Bind that class
    // to this frame too; DataStorage bindings above already include
    // their token and must not be replaced.
    if (hasClassAdmission &&
        filter.dataStorageDecisionForOwner(sourceHandle) == nullptr) {
      if (!filter.m_dwgW->setDwgObjectFrameProvenance(admittedClassNumber, 0,
                                                      0)) {
        rollback();
        return false;
      }
    }
    if (!write()) {
      rollback();
      return false;
    }
    DRW::DwgObjectFrameReceipt frame;
    if (!filter.m_dwgW->getLastDwgObjectFrame(frame) || !frame.valid ||
        frame.objectHandle == 0) {
      rollback();
      return false;
    }
    recordedOutputHandle = isGenerated ? frame.objectHandle : outputHandle;
    if (isGenerated &&
        !filter.bindDwgClassFrameOutput(kind, sourceHandle, sourceOrdinal,
                                        recordedOutputHandle)) {
      rollback();
      return false;
    }
    if (!filter.recordDwgWriteObjectOccurrences(recordedOutputHandle, frame)) {
      rollback();
      return false;
    }
    if (hasClassAdmission && frame.classNumber != admittedClassNumber) {
      rollback();
      return false;
    }
    objectOccurrencesRecorded = true;
    if (!complete() || filter.m_writeFailed) {
      rollback();
      return false;
    }
    if (filter.m_dwgW->getVersion() > DRW::AC1024) {
      const auto decisionIt =
          filter.m_dwgDataStorageReplayPlan.decisionByOwner.find(sourceHandle);
      if (decisionIt !=
              filter.m_dwgDataStorageReplayPlan.decisionByOwner.end() &&
          decisionIt->second <
              filter.m_dwgDataStorageReplayPlan.decisions.size()) {
        const auto &decision =
            filter.m_dwgDataStorageReplayPlan.decisions[decisionIt->second];
        const DwgDataStorageCarrier::WriterCapability actualCapability =
            kind == DwgWriteSourceKind::RawCarrier
                ? DwgDataStorageCarrier::WriterCapability::Raw
                : DwgDataStorageCarrier::WriterCapability::Typed;
        const std::size_t actualCarrierIndex =
            kind == DwgWriteSourceKind::RawCarrier ? decision.rawCarrierIndex
                                                   : decision.typedCarrierIndex;
        const DwgDataStorageCarrier::Kind expectedKind =
            decision.decision == DwgDataStorageDecision::EmitRaw
                ? DwgDataStorageCarrier::Kind::Raw
                : DwgDataStorageCarrier::Kind::Typed;
        dataStorageCommitHandle = sourceHandle;
        DwgWriteSourceKind ledgerSourceKind = DwgWriteSourceKind::Object;
        if (kind == DwgWriteSourceKind::RawCarrier &&
            decision.rawCarrierIndex <
                filter.m_dwgDataStorageReplayPlan.carriers.size()) {
          const auto &rawCarrier = filter.m_dwgDataStorageReplayPlan
                                       .carriers[decision.rawCarrierIndex];
          const auto &metadata = filter.m_graphic->dwgAdvancedMetadata();
          if (rawCarrier.rawObjectIndex < metadata.rawObjects().size()) {
            ledgerSourceKind =
                metadata.rawObjects()[rawCarrier.rawObjectIndex].isEntity
                    ? DwgWriteSourceKind::Entity
                    : DwgWriteSourceKind::Object;
          }
        }
        if (actualKind != expectedKind ||
            actualCarrierIndex != decision.selectedCarrierIndex ||
            decision.selectedPhase !=
                DwgDataStorageCarrier::EmissionPhase::Objects ||
            decision.selectedCapability != actualCapability ||
            !filter.recordDwgDataStorageObjectCommit(
                sourceHandle, actualKind, ledgerSourceKind,
                recordedOutputHandle, frame)) {
          rollback();
          return false;
        }
      }
    }
    if (hasClassAdmission &&
        !filter.commitDwgClassFrame(kind, sourceHandle, recordedOutputHandle,
                                    admittedClassNumber, sourceOrdinal)) {
      rollback();
      return false;
    }
    if (!isGenerated &&
        !filter.commitDwgWriteIdentity(kind, recordedOutputHandle)) {
      rollback();
      return false;
    }
    if (!filter.m_dwgW->commitDwgWriteTransaction(transaction)) {
      rollback();
      return false;
    }
    return true;
  }

  template <typename Write>
  bool writeDwgObject(DwgWriteSourceKind kind, std::uint32_t sourceHandle,
                      const Write &write) {
    return writeDwgObjectWithCompletion(kind, sourceHandle, write,
                                        [] { return true; });
  }

  template <typename Candidate>
  bool captureDwgFieldFrame(Candidate &candidate) {
    std::uint32_t outputHandle = 0;
    if (filter.lookupDwgWriteIdentity(DwgWriteSourceKind::Object,
                                      candidate.sourceHandle, &outputHandle) !=
            DwgWriteIdentityLookup::Committed ||
        outputHandle == 0) {
      return false;
    }
    const DRW::DwgObjectFrameReceipt *frame =
        filter.findDwgWriteObjectOccurrences(outputHandle);
    if (frame == nullptr || !frame->valid || frame->generation == 0 ||
        frame->objectHandle != outputHandle ||
        frame->version != filter.m_dwgW->getVersion()) {
      return false;
    }
    candidate.outputHandle = outputHandle;
    candidate.frame = *frame;
    candidate.objectEmitted = true;
    return true;
  }
};
#endif
