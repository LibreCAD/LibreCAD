/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// DWG data-storage class admission, object and section commits, and receipt validation.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

#ifdef DWGSUPPORT

bool RS_FilterDXFRW::recordDwgDataStorageClassAdmission(
    std::uint32_t sourceHandle, DwgDataStorageCarrier::Kind kind) {
  if (m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024)
    return true;
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (m_graphic == nullptr || !plan.frozen || !plan.valid ||
      plan.version != m_dwgW->getVersion() || plan.generation == 0)
    return false;
  const auto decisionIt = plan.decisionByOwner.find(sourceHandle);
  if (decisionIt == plan.decisionByOwner.end() ||
      decisionIt->second >= plan.decisions.size())
    return false;
  const auto &decision = plan.decisions[decisionIt->second];
  const DwgDataStorageCarrier::Kind expectedKind =
      decision.decision == DwgDataStorageDecision::EmitRaw
          ? DwgDataStorageCarrier::Kind::Raw
          : DwgDataStorageCarrier::Kind::Typed;
  if (kind != expectedKind || decision.selectedCarrierIndex >=
                                  m_dwgDataStorageReplayPlan.carriers.size()) {
    return false;
  }

  const auto &carrier = plan.carriers[decision.selectedCarrierIndex];
  auto [it, inserted] = m_dwgDataStorageCommitReceipts.emplace(
      sourceHandle, DwgDataStorageCommitReceipt{});
  auto &receipt = it->second;
  if (inserted) {
    receipt.generation = plan.generation;
    receipt.carrierIndex = decision.selectedCarrierIndex;
    receipt.kind = expectedKind;
    receipt.binding = carrier.binding;
    receipt.phase = carrier.phase;
    receipt.capability = carrier.capability;
    receipt.sourceHandle = sourceHandle;
    receipt.writerFamily = carrier.writerFamily;
    receipt.className = carrier.className;
    receipt.recordName = carrier.recordName;
    receipt.classNumber = carrier.classNumber;
    receipt.admissionToken = decision.admissionToken;
    receipt.sourceRow = decision.sourceRow;
    receipt.sourceKind = DwgWriteSourceKind::Object;
    if (carrier.kind == DwgDataStorageCarrier::Kind::Raw &&
        carrier.rawObjectIndex <
            m_graphic->dwgAdvancedMetadata().rawObjects().size()) {
      const auto &raw =
          m_graphic->dwgAdvancedMetadata().rawObjects()[carrier.rawObjectIndex];
      receipt.sourceKind = raw.isEntity ? DwgWriteSourceKind::Entity
                                        : DwgWriteSourceKind::Object;
      receipt.expectedBlockOwner = raw.blockOwnerHandle != DRW::NoHandle
                                       ? raw.blockOwnerHandle
                                       : raw.parentHandle;
    }
  }
  if (receipt.generation != plan.generation ||
      receipt.carrierIndex != decision.selectedCarrierIndex ||
      receipt.kind != expectedKind || receipt.binding != carrier.binding ||
      receipt.writerFamily != carrier.writerFamily ||
      receipt.className != carrier.className ||
      receipt.recordName != carrier.recordName ||
      receipt.classNumber != carrier.classNumber ||
      receipt.admissionToken != decision.admissionToken ||
      receipt.sourceRow != decision.sourceRow ||
      receipt.state != DwgDataStorageLedgerState::Planned ||
      receipt.classAdmitted || receipt.objectCommitted ||
      receipt.sectionCommitted) {
    return false;
  }
  receipt.classAdmitted = true;
  receipt.state = DwgDataStorageLedgerState::ClassAdmitted;
  return true;
}

bool RS_FilterDXFRW::bindDwgDataStorageFrame(std::uint32_t sourceHandle,
                                             DwgDataStorageCarrier::Kind kind) {
  if (m_dwgW == nullptr)
    return false;
  m_dwgW->clearDwgObjectFrameProvenance();
  if (m_dwgW->getVersion() <= DRW::AC1024)
    return true;

  const auto *decision = dataStorageDecisionForOwner(sourceHandle);
  if (decision == nullptr)
    return true;
  const DwgDataStorageCarrier::Kind expectedKind =
      decision->decision == DwgDataStorageDecision::EmitRaw
          ? DwgDataStorageCarrier::Kind::Raw
          : DwgDataStorageCarrier::Kind::Typed;
  if (kind != expectedKind ||
      decision->selectedPhase !=
          DwgDataStorageCarrier::EmissionPhase::Objects ||
      decision->selectedCarrierIndex >=
          m_dwgDataStorageReplayPlan.carriers.size()) {
    return false;
  }

  const auto &carrier =
      m_dwgDataStorageReplayPlan.carriers[decision->selectedCarrierIndex];
  std::uint16_t writerClassNumber = 0;
  std::uint16_t writerOperation = 0;
  if (kind == DwgDataStorageCarrier::Kind::Typed) {
    DwgDataStorageWriterCapability capability;
    if (!getDwgDataStorageWriterCapability(carrier.binding, capability))
      return false;
    writerOperation = static_cast<std::uint16_t>(capability.operation);
    if (!carrier.className.empty()) {
      writerClassNumber = m_dwgW->getDwgTypedClassNumber(
          carrier.className.c_str(), carrier.recordName.c_str(),
          carrier.classNumber);
      if (writerClassNumber == 0)
        return false;
    }
  }
  // Both typed and raw classes can be remapped during admission. Query the
  // writer's owner ledger so the frame receipt carries the actual ordinal.
  const std::uint32_t outputHandle = resolveDwgWriteHandle(sourceHandle);
  std::uint16_t admittedClassNumber = 0;
  if (m_dwgW->getDwgClassInstanceClass(outputHandle, admittedClassNumber)) {
    if (writerClassNumber != 0 && writerClassNumber != admittedClassNumber)
      return false;
    writerClassNumber = admittedClassNumber;
  }
  return m_dwgW->setDwgObjectFrameProvenance(writerClassNumber, writerOperation,
                                             decision->admissionToken);
}

bool RS_FilterDXFRW::recordDwgDataStorageObjectCommit(
    std::uint32_t sourceHandle, DwgDataStorageCarrier::Kind kind,
    DwgWriteSourceKind sourceKind, std::uint32_t outputHandle,
    const DRW::DwgObjectFrameReceipt &frame) {
  if (m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024)
    return true;
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (m_graphic == nullptr || !plan.frozen || !plan.valid ||
      plan.version != m_dwgW->getVersion() || plan.generation == 0)
    return false;
  const auto decisionIt = plan.decisionByOwner.find(sourceHandle);
  if (decisionIt == plan.decisionByOwner.end() ||
      decisionIt->second >= plan.decisions.size())
    return false;
  const auto &decision = plan.decisions[decisionIt->second];
  const DwgDataStorageCarrier::Kind expectedKind =
      decision.decision == DwgDataStorageDecision::EmitRaw
          ? DwgDataStorageCarrier::Kind::Raw
          : DwgDataStorageCarrier::Kind::Typed;
  if (kind != expectedKind ||
      decision.selectedCarrierIndex >=
          m_dwgDataStorageReplayPlan.carriers.size() ||
      !frame.valid || outputHandle == 0 || frame.objectHandle != outputHandle ||
      frame.version != m_dwgW->getVersion()) {
    return false;
  }
  const auto &carrier = plan.carriers[decision.selectedCarrierIndex];
  DwgDataStorageWriterCapability writerCapability;
  if (expectedKind == DwgDataStorageCarrier::Kind::Typed &&
      !getDwgDataStorageWriterCapability(carrier.binding, writerCapability)) {
    return false;
  }
  const std::uint16_t expectedWriterOperation =
      expectedKind == DwgDataStorageCarrier::Kind::Typed
          ? static_cast<std::uint16_t>(writerCapability.operation)
          : 0;
  const std::uint16_t expectedWriterClass =
      expectedKind == DwgDataStorageCarrier::Kind::Typed &&
              !carrier.className.empty()
          ? m_dwgW->getDwgTypedClassNumber(carrier.className.c_str(),
                                           carrier.recordName.c_str(),
                                           carrier.classNumber)
          : 0;
  const bool classRequired =
      expectedKind == DwgDataStorageCarrier::Kind::Raw
          ? (carrier.rawObjectIndex <
                 m_graphic->dwgAdvancedMetadata().rawObjects().size() &&
             m_graphic->dwgAdvancedMetadata()
                 .rawObjects()[carrier.rawObjectIndex]
                 .isCustomClass)
          : !carrier.className.empty();
  if (decision.admissionToken == 0 ||
      frame.admissionToken != decision.admissionToken ||
      frame.writerOperation != expectedWriterOperation ||
      (classRequired && frame.classNumber == 0) ||
      (expectedWriterClass != 0 && frame.classNumber != expectedWriterClass)) {
    return false;
  }
  auto [it, inserted] = m_dwgDataStorageCommitReceipts.emplace(
      sourceHandle, DwgDataStorageCommitReceipt{});
  auto &receipt = it->second;
  if (inserted) {
    receipt.generation = plan.generation;
    receipt.carrierIndex = decision.selectedCarrierIndex;
    receipt.kind = expectedKind;
    receipt.binding = carrier.binding;
    receipt.phase = carrier.phase;
    receipt.capability = carrier.capability;
    receipt.sourceHandle = sourceHandle;
    receipt.writerFamily = carrier.writerFamily;
    receipt.className = carrier.className;
    receipt.recordName = carrier.recordName;
    receipt.classNumber = carrier.classNumber;
    receipt.admissionToken = decision.admissionToken;
  }
  if (receipt.generation != plan.generation ||
      receipt.carrierIndex != decision.selectedCarrierIndex ||
      receipt.kind != expectedKind || receipt.binding != carrier.binding ||
      receipt.phase != carrier.phase ||
      receipt.capability != carrier.capability ||
      receipt.writerFamily != carrier.writerFamily ||
      receipt.className != carrier.className ||
      receipt.recordName != carrier.recordName ||
      receipt.classNumber != carrier.classNumber ||
      receipt.admissionToken != decision.admissionToken ||
      receipt.sourceRow != decision.sourceRow ||
      receipt.sourceKind != sourceKind ||
      (classRequired && !receipt.classAdmitted) ||
      (receipt.outputHandle != 0 && receipt.outputHandle != outputHandle) ||
      (receipt.state != DwgDataStorageLedgerState::Planned &&
       receipt.state != DwgDataStorageLedgerState::ClassAdmitted) ||
      receipt.objectCommitted) {
    return false;
  }
  receipt.sourceKind = sourceKind;
  if (carrier.kind == DwgDataStorageCarrier::Kind::Raw &&
      carrier.rawObjectIndex <
          m_graphic->dwgAdvancedMetadata().rawObjects().size()) {
    const auto &raw =
        m_graphic->dwgAdvancedMetadata().rawObjects()[carrier.rawObjectIndex];
    const std::uint32_t expectedOwner = raw.blockOwnerHandle != DRW::NoHandle
                                            ? raw.blockOwnerHandle
                                            : raw.parentHandle;
    if (receipt.expectedBlockOwner != DRW::NoHandle &&
        receipt.expectedBlockOwner != expectedOwner) {
      return false;
    }
    receipt.expectedBlockOwner = expectedOwner;
  }
  receipt.outputHandle = outputHandle;
  receipt.objectCommitted = true;
  receipt.frameValid = true;
  receipt.frame = frame;
  receipt.writerClassNumber = frame.classNumber;
  const auto sectionIt =
      m_dwgDataStorageSectionReceipts.find(decision.rawSectionIndex);
  receipt.sectionCommitted =
      sectionIt != m_dwgDataStorageSectionReceipts.end() &&
      sectionIt->second.recordIndexes.count(decision.recordIndex) != 0;
  receipt.state = receipt.sectionCommitted
                      ? DwgDataStorageLedgerState::SectionCommitted
                      : DwgDataStorageLedgerState::ObjectCommitted;
  m_dwgDataStorageCommittedKinds[sourceHandle] = kind;
  return true;
}

bool RS_FilterDXFRW::recordDwgDataStorageSectionCommit(
    std::size_t rawSectionIndex, const std::set<std::size_t> &recordIndexes) {
  if (m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024)
    return true;
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (m_graphic == nullptr || !plan.frozen || !plan.valid ||
      plan.version != m_dwgW->getVersion() || plan.generation == 0)
    return false;
  const auto planSection = plan.rawSectionIndexes.find(rawSectionIndex);
  if (planSection == plan.rawSectionIndexes.end())
    return false;
  if (rawSectionIndex >=
      m_graphic->dwgAdvancedMetadata().rawDwgSections().size())
    return false;
  const auto &rawSection =
      m_graphic->dwgAdvancedMetadata().rawDwgSections()[rawSectionIndex];
  const LC_DwgAdvancedMetadata::DataStorageRecord *storage = nullptr;
  for (const auto &candidate :
       m_graphic->dwgAdvancedMetadata().dataStorages()) {
    if (candidate.version == rawSection.version &&
        normalizeDwgTableName(candidate.name) ==
            normalizeDwgTableName(rawSection.name)) {
      if (storage != nullptr)
        return false;
      storage = &candidate;
    }
  }
  if (storage == nullptr)
    return false;
  std::set<std::size_t> expected;
  for (std::size_t index = 0; index < storage->full.records.size(); ++index)
    expected.insert(index);
  if (recordIndexes != expected)
    return false;
  if (m_dwgDataStorageSectionReceipts.find(rawSectionIndex) !=
      m_dwgDataStorageSectionReceipts.end())
    return false;
  for (const auto &decision : plan.decisions) {
    if (decision.rawSectionIndex != rawSectionIndex)
      continue;
    const auto ledger =
        m_dwgDataStorageCommitReceipts.find(decision.ownerHandle);
    if (ledger == m_dwgDataStorageCommitReceipts.end() ||
        ledger->second.generation != plan.generation ||
        ledger->second.state == DwgDataStorageLedgerState::Failed ||
        ledger->second.state == DwgDataStorageLedgerState::Suppressed)
      return false;
  }
  DwgDataStorageSectionReceipt receipt;
  receipt.generation = plan.generation;
  receipt.rawSectionIndex = rawSectionIndex;
  receipt.recordIndexes = recordIndexes;
  for (const std::size_t recordIndex : recordIndexes) {
    receipt.sourceRows.insert(makeDwgDataStorageSourceRowKey(
        rawSection.name, rawSection.version, rawSectionIndex, recordIndex));
    const bool linked =
        std::any_of(plan.decisions.cbegin(), plan.decisions.cend(),
                    [rawSectionIndex, recordIndex](const auto &decision) {
                      return decision.rawSectionIndex == rawSectionIndex &&
                             decision.recordIndex == recordIndex;
                    });
    if (!linked)
      receipt.opaqueRecordIndexes.insert(recordIndex);
  }
  m_dwgDataStorageSectionReceipts[rawSectionIndex] = receipt;
  for (const auto &decision : plan.decisions) {
    if (decision.rawSectionIndex != rawSectionIndex)
      continue;
    const auto ledger =
        m_dwgDataStorageCommitReceipts.find(decision.ownerHandle);
    if (ledger == m_dwgDataStorageCommitReceipts.end())
      continue;
    auto &entry = ledger->second;
    entry.sectionCommitted = true;
    if (entry.objectCommitted)
      entry.state = DwgDataStorageLedgerState::SectionCommitted;
  }
  return true;
}

void RS_FilterDXFRW::failDwgDataStorageCommit(std::uint32_t sourceHandle) {
  const auto receiptIt = m_dwgDataStorageCommitReceipts.find(sourceHandle);
  if (receiptIt == m_dwgDataStorageCommitReceipts.end())
    return;
  auto &receipt = receiptIt->second;
  if (receipt.generation != m_dwgDataStorageReplayPlan.generation)
    return;
  receipt.state = DwgDataStorageLedgerState::Failed;
  receipt.objectCommitted = false;
  receipt.sectionCommitted = false;
  receipt.frameValid = false;
  receipt.frame = {};
}

bool RS_FilterDXFRW::hasDwgDataStorageClassAdmission(
    std::uint32_t sourceHandle, DwgDataStorageCarrier::Kind kind) const {
  if (m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024 ||
      sourceHandle == 0)
    return false;
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (!plan.frozen || !plan.valid || plan.version != m_dwgW->getVersion() ||
      plan.generation == 0)
    return false;
  const auto decisionIt = plan.decisionByOwner.find(sourceHandle);
  if (decisionIt == plan.decisionByOwner.end() ||
      decisionIt->second >= plan.decisions.size())
    return false;
  const auto receiptIt = m_dwgDataStorageCommitReceipts.find(sourceHandle);
  if (receiptIt == m_dwgDataStorageCommitReceipts.end())
    return false;
  const auto &decision = plan.decisions[decisionIt->second];
  const auto &receipt = receiptIt->second;
  return receipt.generation == plan.generation &&
         receipt.carrierIndex == decision.selectedCarrierIndex &&
         receipt.kind == kind && receipt.binding == decision.binding &&
         receipt.classAdmitted;
}

bool RS_FilterDXFRW::validateDwgDataStorageReplayReceipts(
    DRW::Version targetVersion) const {
  if (targetVersion <= DRW::AC1024)
    return true;

  const auto &plan = m_dwgDataStorageReplayPlan;
  if (!plan.frozen || !plan.valid || plan.version != targetVersion ||
      plan.generation == 0)
    return false;

  std::map<std::size_t, std::set<std::size_t>> expected;
  if (m_graphic == nullptr)
    return false;
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  for (const std::size_t rawSectionIndex : plan.rawSectionIndexes) {
    if (rawSectionIndex >= metadata.rawDwgSections().size())
      return false;
    const auto &rawSection = metadata.rawDwgSections()[rawSectionIndex];
    const LC_DwgAdvancedMetadata::DataStorageRecord *storage = nullptr;
    for (const auto &candidate : metadata.dataStorages()) {
      if (candidate.version == rawSection.version &&
          normalizeDwgTableName(candidate.name) ==
              normalizeDwgTableName(rawSection.name)) {
        if (storage != nullptr)
          return false;
        storage = &candidate;
      }
    }
    if (storage == nullptr)
      return false;
    auto &indexes = expected[rawSectionIndex];
    for (std::size_t index = 0; index < storage->full.records.size(); ++index)
      indexes.insert(index);
  }
  for (const auto &decision : plan.decisions) {
    if (decision.rawSectionIndex == std::numeric_limits<std::size_t>::max() ||
        decision.recordIndex == std::numeric_limits<std::size_t>::max())
      return false;
    const auto it = expected.find(decision.rawSectionIndex);
    if (it == expected.end() || it->second.count(decision.recordIndex) == 0)
      return false;
  }

  if (m_dwgDataStorageSectionReceipts.size() != expected.size())
    return false;
  for (const auto &entry : expected) {
    const auto receiptIt = m_dwgDataStorageSectionReceipts.find(entry.first);
    if (receiptIt == m_dwgDataStorageSectionReceipts.end())
      return false;
    const auto &rawSection = metadata.rawDwgSections()[entry.first];
    const auto &receipt = receiptIt->second;
    if (receipt.generation != plan.generation ||
        receipt.rawSectionIndex != entry.first ||
        receipt.recordIndexes != entry.second)
      return false;
    std::set<DwgDataStorageSourceRowKey> expectedSourceRows;
    for (const std::size_t recordIndex : entry.second) {
      expectedSourceRows.insert(makeDwgDataStorageSourceRowKey(
          rawSection.name, rawSection.version, entry.first, recordIndex));
    }
    if (receipt.sourceRows != expectedSourceRows)
      return false;
    std::set<std::size_t> linked;
    for (const auto &decision : plan.decisions) {
      if (decision.rawSectionIndex == entry.first)
        linked.insert(decision.recordIndex);
    }
    std::set<std::size_t> opaque = entry.second;
    for (const std::size_t recordIndex : linked)
      opaque.erase(recordIndex);
    if (receipt.opaqueRecordIndexes != opaque)
      return false;
  }

  // A section receipt proves only that the opaque section was copied. The
  // OBJECTS phase must also commit exactly the carrier selected by the
  // frozen decision, otherwise CLASSES and OBJECTS can describe different
  // instances under the same source handle. The receipt is authoritative;
  // the legacy committed-kind map is only a compatibility index.
  if (m_dwgDataStorageCommitReceipts.size() != plan.decisions.size())
    return false;
  for (const auto &decision : plan.decisions) {
    if (decision.selectedCarrierIndex >= plan.carriers.size())
      return false;
    if (decision.admissionToken == 0)
      return false;
    if (!decision.sourceRow.isValid() ||
        plan.decisionBySourceRow.find(decision.sourceRow) ==
            plan.decisionBySourceRow.end() ||
        plan.decisionBySourceRow.at(decision.sourceRow) >=
            plan.decisions.size() ||
        &plan.decisions[plan.decisionBySourceRow.at(decision.sourceRow)] !=
            &decision)
      return false;
    const std::size_t expectedCarrierIndex =
        decision.decision == DwgDataStorageDecision::EmitRaw
            ? decision.rawCarrierIndex
            : decision.typedCarrierIndex;
    if (decision.selectedCarrierIndex != expectedCarrierIndex)
      return false;
    const auto &selectedCarrier = plan.carriers[decision.selectedCarrierIndex];
    const DwgDataStorageCarrier::Kind expectedKind =
        decision.decision == DwgDataStorageDecision::EmitRaw
            ? DwgDataStorageCarrier::Kind::Raw
            : DwgDataStorageCarrier::Kind::Typed;
    const DwgDataStorageCarrier::WriterCapability expectedCapability =
        decision.decision == DwgDataStorageDecision::EmitRaw
            ? DwgDataStorageCarrier::WriterCapability::Raw
            : DwgDataStorageCarrier::WriterCapability::Typed;
    if (selectedCarrier.ownerHandle != decision.ownerHandle ||
        selectedCarrier.phase !=
            DwgDataStorageCarrier::EmissionPhase::Objects ||
        selectedCarrier.kind != expectedKind ||
        selectedCarrier.capability != expectedCapability ||
        decision.binding != selectedCarrier.binding ||
        decision.identityStatus == DwgDataStorageIdentityStatus::Conflict ||
        decision.identityStatus == DwgDataStorageIdentityStatus::OwnerMismatch)
      return false;
    if (decision.selectedPhase !=
            DwgDataStorageCarrier::EmissionPhase::Objects ||
        decision.selectedCapability != expectedCapability)
      return false;
    const auto receiptIt =
        m_dwgDataStorageCommitReceipts.find(decision.ownerHandle);
    if (receiptIt == m_dwgDataStorageCommitReceipts.end())
      return false;
    const auto &receipt = receiptIt->second;
    DwgWriteSourceKind expectedSourceKind = DwgWriteSourceKind::Object;
    std::uint32_t expectedBlockOwner = DRW::NoHandle;
    if (selectedCarrier.kind == DwgDataStorageCarrier::Kind::Raw &&
        m_graphic != nullptr &&
        selectedCarrier.rawObjectIndex <
            m_graphic->dwgAdvancedMetadata().rawObjects().size()) {
      const auto &raw = m_graphic->dwgAdvancedMetadata()
                            .rawObjects()[selectedCarrier.rawObjectIndex];
      expectedSourceKind = raw.isEntity ? DwgWriteSourceKind::Entity
                                        : DwgWriteSourceKind::Object;
      expectedBlockOwner = raw.blockOwnerHandle != DRW::NoHandle
                               ? raw.blockOwnerHandle
                               : raw.parentHandle;
    }
    const bool classRequired =
        expectedKind == DwgDataStorageCarrier::Kind::Raw
            ? (selectedCarrier.rawObjectIndex <
                   (m_graphic == nullptr ? 0u
                                         : m_graphic->dwgAdvancedMetadata()
                                               .rawObjects()
                                               .size()) &&
               m_graphic->dwgAdvancedMetadata()
                   .rawObjects()[selectedCarrier.rawObjectIndex]
                   .isCustomClass)
            : !selectedCarrier.className.empty();
    std::uint16_t expectedWriterOperation = 0;
    std::uint16_t expectedWriterClass = 0;
    if (expectedKind == DwgDataStorageCarrier::Kind::Typed) {
      DwgDataStorageWriterCapability capability;
      if (!getDwgDataStorageWriterCapability(selectedCarrier.binding,
                                             capability)) {
        return false;
      }
      expectedWriterOperation =
          static_cast<std::uint16_t>(capability.operation);
      if (!selectedCarrier.className.empty()) {
        expectedWriterClass = m_dwgW->getDwgTypedClassNumber(
            selectedCarrier.className.c_str(),
            selectedCarrier.recordName.c_str(), selectedCarrier.classNumber);
      }
    }
    if (receipt.generation != plan.generation ||
        receipt.carrierIndex != decision.selectedCarrierIndex ||
        receipt.kind != expectedKind || receipt.binding != decision.binding ||
        receipt.phase != decision.selectedPhase ||
        receipt.capability != expectedCapability ||
        receipt.sourceHandle != decision.ownerHandle ||
        receipt.outputHandle == 0 ||
        receipt.outputHandle != resolveDwgWriteHandle(decision.ownerHandle) ||
        receipt.sourceKind != expectedSourceKind ||
        receipt.expectedBlockOwner != expectedBlockOwner ||
        receipt.writerFamily != selectedCarrier.writerFamily ||
        receipt.className != selectedCarrier.className ||
        receipt.recordName != selectedCarrier.recordName ||
        receipt.classNumber != selectedCarrier.classNumber ||
        receipt.admissionToken != decision.admissionToken ||
        receipt.sourceRow != decision.sourceRow ||
        (classRequired && !receipt.classAdmitted) || !receipt.objectCommitted ||
        !receipt.sectionCommitted ||
        receipt.state != DwgDataStorageLedgerState::SectionCommitted ||
        !receipt.frameValid || !receipt.frame.valid ||
        receipt.frame.objectHandle != receipt.outputHandle ||
        receipt.frame.version != targetVersion ||
        (classRequired && receipt.frame.classNumber == 0) ||
        receipt.writerClassNumber != receipt.frame.classNumber ||
        receipt.frame.writerOperation != expectedWriterOperation ||
        receipt.frame.admissionToken != decision.admissionToken ||
        (expectedWriterClass != 0 &&
         receipt.frame.classNumber != expectedWriterClass))
      return false;
  }
  return true;
}

#endif // DWGSUPPORT
