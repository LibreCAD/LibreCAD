/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's DWG export admission: table identities, field plans, opaque tables and entity write plans.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

#ifdef DWGSUPPORT

namespace {

bool canWriteDwgFieldListRecord(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::FieldListRecord &record,
    const DRW_FieldList &fieldList,
    DRW::Version version) {
  // The export-tolerant proof: a member that names no object frame of the
  // source file does not refuse the list (the plan drops it).
  const auto sourceAuthorization =
      metadata.authorizeDwgFieldListSourceForExport(record);
  return !hasDxfTableAppDataUnsupportedByDwg(fieldList) &&
         fieldList.isDwgPayloadValid(version) &&
         (sourceAuthorization.status ==
              LC_DwgAdvancedMetadata::DwgFieldListSourceAuthorizationStatus::
                  NotDwgSource ||
          sourceAuthorization.authorized());
}

bool canWriteDwgFieldRecord(const LC_DwgAdvancedMetadata &metadata,
                            const LC_DwgAdvancedMetadata::FieldRecord &record,
                            const DRW_Field &field,
                            DRW::Version version) {
  const auto sourceAuthorization = metadata.authorizeDwgFieldSource(record);
  return record.typedPayloadComplete &&
         !hasDxfTableAppDataUnsupportedByDwg(field) &&
         field.isDwgPayloadValid(version) &&
         (sourceAuthorization.status ==
              LC_DwgAdvancedMetadata::DwgFieldSourceAuthorizationStatus::
                  NotDwgSource ||
          sourceAuthorization.authorized());
}

} // namespace

bool RS_FilterDXFRW::resolveDwgWriteAppIdHandle(
    std::uint32_t sourceHandle, std::uint32_t *outputHandle) const {
  if (outputHandle != nullptr)
    *outputHandle = 0;
  if (sourceHandle == DRW::NoHandle)
    return true;
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return false;
  // Only an APPID record qualifies: the ledger keeps layers, styles and the
  // other table records under the same kind.
  for (const auto &entry :
       m_graphic->dwgAdvancedMetadata().appIdTableEntries()) {
    if (entry.second.handle != sourceHandle)
      continue;
    std::uint32_t resolved = 0;
    if (normalizeDwgTableName(entry.first) == "ACAD") {
      // writeAppId() leaves this record, and its handle, to the codec.
      resolved = DRW::DwgAcadAppIdHandle;
    } else {
      const DwgWriteIdentityLookup state = lookupDwgWriteIdentity(
          DwgWriteSourceKind::TableRecord, sourceHandle, &resolved);
      if (state != DwgWriteIdentityLookup::Selected &&
          state != DwgWriteIdentityLookup::Committed)
        return false;
    }
    if (outputHandle != nullptr)
      *outputHandle = resolved;
    return resolved != 0;
  }
  return false;
}

bool RS_FilterDXFRW::commitDwgTableRecordIdentities() {
  if (m_dwgW == nullptr)
    return true;

  const auto checkpoint = checkpointDwgWriteIdentity();
  const auto fail = [this, &checkpoint]() {
    restoreDwgWriteIdentity(checkpoint);
    m_writeFailed = true;
    return false;
  };

  std::vector<std::uint32_t> emittedHandles;
  if (!m_dwgW->getEmittedDwgTableRecordHandles(emittedHandles))
    return fail();
  const std::set<std::uint32_t> emittedSet(emittedHandles.cbegin(),
                                           emittedHandles.cend());

  // Validate the completion result before changing any identity state.
  // A set alone would hide duplicate handles and could turn a malformed
  // low-level result into a falsely complete table transaction.
  if (emittedSet.size() != emittedHandles.size() ||
      std::any_of(emittedHandles.cbegin(), emittedHandles.cend(),
                  [](std::uint32_t handle) { return handle == 0; })) {
    return fail();
  }
  for (const auto &entry : m_dwgWriteIdentityByOutput) {
    const auto &identity = entry.second;
    if (identity.kind == DwgWriteSourceKind::TableRecord &&
        identity.state == DwgWriteIdentityState::Selected &&
        emittedSet.count(identity.outputHandle) == 0) {
      return fail();
    }
  }
  for (const std::uint32_t outputHandle : emittedHandles) {
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt == m_dwgWriteIdentityOwnerByOutput.end())
      continue;
    const auto identityIt = m_dwgWriteIdentityByOutput.find(ownerIt->second);
    if (ownerIt->second.kind != DwgWriteSourceKind::TableRecord ||
        identityIt == m_dwgWriteIdentityByOutput.end() ||
        (identityIt->second.state != DwgWriteIdentityState::Selected &&
         identityIt->second.state != DwgWriteIdentityState::Committed)) {
      return fail();
    }
  }

  // A table record is only committed after the writer has completed every
  // deferred table/control record. This prevents a failed or skipped
  // encoder from publishing a handle that later references would trust.
  for (auto &entry : m_dwgWriteIdentityByOutput) {
    auto &identity = entry.second;
    if (identity.kind != DwgWriteSourceKind::TableRecord ||
        identity.state != DwgWriteIdentityState::Selected)
      continue;
    if (emittedSet.count(identity.outputHandle) == 0 ||
        !commitDwgWriteIdentity(identity.kind, identity.outputHandle)) {
      return fail();
    }
  }

  // Register writer-created records (standard fixed records and APPIDs
  // discovered from EED) so the ledger accounts for every table output. A
  // source-backed record above owns its output identity already.
  for (const std::uint32_t outputHandle : emittedSet) {
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt != m_dwgWriteIdentityOwnerByOutput.end()) {
      if (ownerIt->second.kind != DwgWriteSourceKind::TableRecord ||
          !isDwgWriteIdentityCommitted(ownerIt->second.kind, outputHandle)) {
        return fail();
      }
      continue;
    }
    if (!reserveDwgWriteIdentity(DwgWriteSourceKind::TableRecord, 0,
                                 outputHandle) ||
        !selectDwgWriteIdentity(DwgWriteSourceKind::TableRecord, 0,
                                outputHandle) ||
        !commitDwgWriteIdentity(DwgWriteSourceKind::TableRecord,
                                outputHandle)) {
      return fail();
    }
  }
  return true;
}

bool RS_FilterDXFRW::commitDwgTableControlIdentities() {
  if (m_dwgW == nullptr)
    return true;

  const auto checkpoint = checkpointDwgWriteIdentity();
  const auto fail = [this, &checkpoint]() {
    restoreDwgWriteIdentity(checkpoint);
    m_writeFailed = true;
    return false;
  };

  std::vector<std::uint32_t> emittedHandles;
  if (!m_dwgW->getEmittedDwgTableControlHandles(emittedHandles))
    return fail();

  const std::set<std::uint32_t> emittedSet(emittedHandles.cbegin(),
                                           emittedHandles.cend());
  if (emittedSet.size() != emittedHandles.size() ||
      std::any_of(emittedHandles.cbegin(), emittedHandles.cend(),
                  [](std::uint32_t handle) { return handle == 0; })) {
    return fail();
  }
  for (const std::uint32_t outputHandle : emittedHandles) {
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt == m_dwgWriteIdentityOwnerByOutput.end())
      continue;
    const auto identityIt = m_dwgWriteIdentityByOutput.find(ownerIt->second);
    if (ownerIt->second.kind != DwgWriteSourceKind::TableControl ||
        identityIt == m_dwgWriteIdentityByOutput.end() ||
        (identityIt->second.state != DwgWriteIdentityState::Selected &&
         identityIt->second.state != DwgWriteIdentityState::Committed)) {
      return fail();
    }
  }

  // Controls have no source-side table record. Register them only after
  // the writer confirms that every control frame was emitted successfully.
  for (const std::uint32_t outputHandle : emittedHandles) {
    if (outputHandle == 0) {
      return fail();
    }
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt != m_dwgWriteIdentityOwnerByOutput.end()) {
      if (ownerIt->second.kind != DwgWriteSourceKind::TableControl ||
          !isDwgWriteIdentityCommitted(ownerIt->second.kind, outputHandle)) {
        return fail();
      }
      continue;
    }
    if (!reserveDwgWriteIdentity(DwgWriteSourceKind::TableControl, 0,
                                 outputHandle) ||
        !selectDwgWriteIdentity(DwgWriteSourceKind::TableControl, 0,
                                outputHandle) ||
        !commitDwgWriteIdentity(DwgWriteSourceKind::TableControl,
                                outputHandle)) {
      return fail();
    }
  }
  return true;
}

bool RS_FilterDXFRW::commitDwgGeneratedEntityWrite(std::uint32_t outputHandle) {
  if (m_dwgW == nullptr || outputHandle == 0)
    return false;

  const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
  if (ownerIt != m_dwgWriteIdentityOwnerByOutput.end()) {
    if (ownerIt->second.kind != DwgWriteSourceKind::Entity ||
        !selectDwgWriteIdentity(DwgWriteSourceKind::Entity, 0, outputHandle) ||
        !commitDwgWriteIdentity(DwgWriteSourceKind::Entity, outputHandle)) {
      m_writeFailed = true;
      return false;
    }
    return true;
  }

  if (!reserveDwgWriteIdentity(DwgWriteSourceKind::Entity, 0, outputHandle) ||
      !selectDwgWriteIdentity(DwgWriteSourceKind::Entity, 0, outputHandle) ||
      !commitDwgWriteIdentity(DwgWriteSourceKind::Entity, outputHandle)) {
    m_writeFailed = true;
    return false;
  }
  return true;
}

void RS_FilterDXFRW::prepareDwgEntityHandleMap() {
  if (m_dwgW == nullptr || m_graphic == nullptr ||
      m_dwgWriteEntityHandleMapPrepared)
    return;
  m_dwgWriteEntityHandleMapPrepared = true;
  m_dwgWriteGeneratedEntityHandleByEntity.clear();
  m_dwgWriteInsertChildHandlesByEntity.clear();

  // R2000 entities are written with nolinks=1: an owner's entity chain is
  // implied by consecutive handles, so the writer refuses an owner whose
  // entity handles leave a gap (dwgWriter15::emitDeferredBlockControl).
  // Source-backed entities get their handles here, before the table and
  // control objects are written; everything else would get its handle only
  // when it is encoded, after those objects. In an R2000 owner that holds a
  // source-backed entity or an eligible metadata SHAPE, take every frame's
  // handle here, including generated entities and ATTRIB..SEQEND children.
  // SHAPEs follow the RS_Entity frames in each owner's allocation range;
  // their identities are selected only by the native metadata writer.
  const bool contiguousOwnerChains = m_dwgW->getVersion() <= DRW::AC1015;
  std::map<std::uint32_t, std::vector<const DRW_Shape *>> shapesByOwner;
  std::map<std::string, std::vector<const DRW_Shape *>> shapesByBlockName;
  std::set<std::uint32_t> shapeHandles;
  if (contiguousOwnerChains) {
    for (const auto &prepared : m_shapesToExport) {
      const DRW_Shape &shape = prepared.shape;
      if (shape.handle == 0 || !shapeHandles.insert(shape.handle).second) {
        m_writeFailed = true;
        return;
      }
      if (!prepared.ownerBlockName.empty()) {
        shapesByBlockName[normalizeDwgTableName(prepared.ownerBlockName)]
            .push_back(&shape);
      } else {
        shapesByOwner[shape.parentHandle].push_back(&shape);
      }
    }
  }

  auto reserveContainerEntities = [&](RS_EntityContainer *container,
                                       std::uint32_t ownerHandle,
                                       const std::string &blockName) {
    std::vector<const DRW_Shape *> ownerShapes;
    if (const auto found = shapesByOwner.find(ownerHandle);
        ownerHandle != 0 && found != shapesByOwner.end()) {
      ownerShapes = std::move(found->second);
      shapesByOwner.erase(found);
    }
    if (const auto found = shapesByBlockName.find(blockName);
        !blockName.empty() && found != shapesByBlockName.end()) {
      ownerShapes.insert(ownerShapes.end(), found->second.begin(),
                         found->second.end());
      shapesByBlockName.erase(found);
    }
    // An INSERT's attribute texts are encoded inside its frame, and a text
    // the plan leaves out is not written: neither owns an output handle.
    const auto hasOwnFrame = [this](const RS_Entity *entity) {
      return entity != nullptr && !entity->getFlag(RS2::FlagDeleted) &&
             !hasNoOwnRecord(entity);
    };
    const std::vector<RS_Entity *> entities =
        container == nullptr
            ? std::vector<RS_Entity *>{}
            : lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities();
    const bool reserveAll =
        contiguousOwnerChains &&
        (!ownerShapes.empty() ||
         std::any_of(entities.cbegin(), entities.cend(),
                     [&hasOwnFrame](const RS_Entity *entity) {
                       return hasOwnFrame(entity) && entity->sourceHandle() != 0;
                     }));

    const auto reserve = [&](RS_Entity *entity) {
      const std::uint32_t sourceHandle = entity->sourceHandle();
      if (shapeHandles.count(sourceHandle) != 0) {
        m_writeFailed = true;
        return;
      }
      if (sourceHandle != 0)
        noteDwgWriteSourceKind(sourceHandle,
                               RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                   DwgWriteSourceKind::Entity);

      const std::uint32_t emittedHandle = m_dwgW->allocNextHandle();
      if (emittedHandle == 0) {
        m_writeFailed = true;
        return;
      }
      if (sourceHandle == 0) {
        // No identity is selected here: the entity is still committed as a
        // generated entity when it is written. Only its handle is taken.
        m_dwgWriteGeneratedEntityHandleByEntity.emplace(entity, emittedHandle);
      } else {
        if (!selectDwgWriteIdentity(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                        DwgWriteSourceKind::Entity,
                                    sourceHandle, emittedHandle)) {
          m_writeFailed = true;
          return;
        }
        m_dwgWriteEntityHandleByEntity.emplace(entity, emittedHandle);
        const bool inserted =
            m_dwgWriteEntityHandleRemap.emplace(sourceHandle, emittedHandle)
                .second;
        if (!inserted) {
          m_dwgWriteDuplicateEntityHandles.insert(sourceHandle);
        }
      }

      if (!reserveAll || entity->rtti() != RS2::EntityInsert)
        return;
      const auto planned = m_insertAttribPlan.children.find(entity);
      if (planned == m_insertAttribPlan.children.end() || planned->second.empty())
        return;
      // One handle per ATTRIB, then the SEQEND.
      std::vector<std::uint32_t> childHandles;
      childHandles.reserve(planned->second.size() + 1);
      for (std::size_t index = 0; index <= planned->second.size(); ++index) {
        const std::uint32_t childHandle = m_dwgW->allocNextHandle();
        if (childHandle == 0) {
          m_writeFailed = true;
          break;
        }
        childHandles.push_back(childHandle);
      }
      m_dwgWriteInsertChildHandlesByEntity.emplace(entity,
                                                   std::move(childHandles));
    };

    for (RS_Entity *entity : entities) {
      if (hasOwnFrame(entity) && entity->sourceHandle() != 0)
        reserve(entity);
      if (m_writeFailed)
        return;
    }
    if (!reserveAll)
      return;
    for (RS_Entity *entity : entities) {
      if (hasOwnFrame(entity) && entity->sourceHandle() == 0)
        reserve(entity);
      if (m_writeFailed)
        return;
    }
    for (const DRW_Shape *shape : ownerShapes) {
      const std::uint32_t emittedHandle = m_dwgW->allocNextHandle();
      if (emittedHandle == 0) {
        m_writeFailed = true;
        return;
      }
      noteDwgWriteSourceKind(shape->handle, DwgWriteSourceKind::Entity);
      m_dwgWriteHandleRemap[shape->handle] = emittedHandle;
    }
  };

  reserveContainerEntities(m_graphic, DRW::DwgModelSpaceBlockRecordHandle, {});
  if (m_writeFailed)
    return;
  reserveContainerEntities(nullptr, DRW::DwgPaperSpaceBlockRecordHandle, {});
  if (m_writeFailed)
    return;
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted())
      reserveContainerEntities(
          block, block->sourceHandle(),
          normalizeDwgTableName(block->getName().toUtf8().toStdString()));
    if (m_writeFailed)
      return;
  }
  if (!shapesByOwner.empty() || !shapesByBlockName.empty())
    m_writeFailed = true;
}

bool RS_FilterDXFRW::prepareDwgExportAdmissionPlan() {
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return false;

  DwgExportAdmissionPlan plan;
  plan.version = m_dwgW->getVersion();
  plan.blockListCount = m_graphic->countBlocks();
  const auto addRecord = [&plan](DwgExportAdmissionRecord record) {
    plan.records.push_back(std::move(record));
    return plan.records.size() - 1u;
  };
  const auto refuse = [&plan, &addRecord](DwgExportAdmissionFamily family,
                                          DwgExportAdmissionReason reason,
                                          std::uint32_t sourceHandle,
                                          std::size_t sourceOrdinal,
                                          std::string normalizedName,
                                          std::uint32_t relatedHandle = 0) {
    plan.valid = false;
    return addRecord({family, DwgExportAdmissionPolicy::Refuse, reason,
                      sourceHandle, relatedHandle, sourceOrdinal,
                      std::move(normalizedName)});
  };

  std::set<std::string> blockNames;
  for (unsigned index = 0; index < m_graphic->countBlocks(); ++index) {
    RS_Block *block = m_graphic->blockAt(index);
    if (block == nullptr) {
      refuse(DwgExportAdmissionFamily::BlockDefinition,
             DwgExportAdmissionReason::InvalidBlockDefinition, 0, index, {});
      continue;
    }
    if (block->isDeleted())
      continue;
    const std::string name =
        normalizeDwgTableName(block->getName().toUtf8().toStdString());
    if (name.empty()) {
      refuse(DwgExportAdmissionFamily::BlockDefinition,
             DwgExportAdmissionReason::InvalidBlockDefinition,
             block->sourceHandle(), index, {});
      continue;
    }
    if (!blockNames.insert(name).second) {
      refuse(DwgExportAdmissionFamily::BlockDefinition,
             DwgExportAdmissionReason::DuplicateBlockDefinition,
             block->sourceHandle(), index, name);
      continue;
    }
    plan.blockDefinitions.push_back({block, block->sourceHandle(), name});
  }

  const auto hasBlockTarget = [this, &blockNames](const std::string &name) {
    std::uint32_t ignoredHandle = 0;
    return resolveDwgWriteBlockName(name, &ignoredHandle) ==
               DwgWriteReferenceStatus::LegacySpaceAlias ||
           blockNames.count(name) != 0;
  };
  std::size_t insertOrdinal = 0;
  // Build through a local plan, then attach the INSERT lookup below once the
  // plan is stable. This avoids publishing a partially populated plan.
  std::map<const RS_Insert *, std::size_t> insertRecordIndexes;
  const auto collectInserts = [&insertRecordIndexes, &addRecord, &refuse,
                               &hasBlockTarget, &insertOrdinal](
                                  const RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
          entity->rtti() != RS2::EntityInsert) {
        continue;
      }
      const auto *insert = static_cast<const RS_Insert *>(entity);
      const std::string name =
          normalizeDwgTableName(insert->getName().toUtf8().toStdString());
      const std::size_t ordinal = insertOrdinal++;
      const std::size_t recordIndex =
          !name.empty() && hasBlockTarget(name)
              ? addRecord({DwgExportAdmissionFamily::Insert,
                           DwgExportAdmissionPolicy::Native,
                           DwgExportAdmissionReason::None,
                           insert->sourceHandle(), 0, ordinal, name})
              : refuse(DwgExportAdmissionFamily::Insert,
                       DwgExportAdmissionReason::MissingBlockDefinition,
                       insert->sourceHandle(), ordinal, name);
      insertRecordIndexes.emplace(insert, recordIndex);
    }
  };
  collectInserts(m_graphic);
  for (unsigned index = 0; index < m_graphic->countBlocks(); ++index) {
    const RS_Block *block = m_graphic->blockAt(index);
    if (block != nullptr && !block->isDeleted())
      collectInserts(block);
  }
  plan.insertRecordIndexes = std::move(insertRecordIndexes);

  std::size_t wipeoutOrdinal = 0;
  std::map<const LC_Wipeout *, std::size_t> wipeoutRecordIndexes;
  const auto collectWipeouts = [&wipeoutRecordIndexes, &addRecord, &refuse,
                                &wipeoutOrdinal](
                                   const RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
          entity->rtti() != RS2::EntityWipeout) {
        continue;
      }
      const auto *wipeout = static_cast<const LC_Wipeout *>(entity);
      const LC_WipeoutData &data = wipeout->getData();
      const std::size_t ordinal = wipeoutOrdinal++;
      const bool hasExternalReference =
          data.hasNativeFrame &&
          (data.imageDefHandle != 0 || data.imageDefReactorHandle != 0);
      const std::size_t recordIndex =
          hasExternalReference
              ? refuse(DwgExportAdmissionFamily::Wipeout,
                       DwgExportAdmissionReason::UnsupportedWipeoutReference,
                       wipeout->sourceHandle(), ordinal, {},
                       data.imageDefHandle)
              : addRecord({DwgExportAdmissionFamily::Wipeout,
                           DwgExportAdmissionPolicy::Native,
                           DwgExportAdmissionReason::None,
                           wipeout->sourceHandle(),
                           0,
                           ordinal,
                           {}});
      wipeoutRecordIndexes.emplace(wipeout, recordIndex);
    }
  };
  collectWipeouts(m_graphic);
  for (unsigned index = 0; index < m_graphic->countBlocks(); ++index) {
    const RS_Block *block = m_graphic->blockAt(index);
    if (block != nullptr && !block->isDeleted())
      collectWipeouts(block);
  }
  plan.wipeoutRecordIndexes = std::move(wipeoutRecordIndexes);

  struct RawPlotSettingsCandidate {
    std::size_t index = std::numeric_limits<std::size_t>::max();
    bool hasDataStorage = false;
  };
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  plan.rawObjectCount = metadata.rawObjects().size();
  plan.dictionaryCount = metadata.dictionaries().size();
  plan.tableCount = metadata.tables().size();
  plan.cellStyleMapCount = metadata.cellStyleMaps().size();
  std::set<std::uint32_t> opaqueTableHandles;
  for (std::size_t index = 0; index < metadata.rawObjects().size(); ++index) {
    const auto &raw = metadata.rawObjects()[index];
    if (!requiresDwgOpaqueTableAdmission(raw))
      continue;
    const DwgOpaqueTableInspection inspection =
        inspectDwgOpaqueTableRawObject(index);
    DwgExportAdmissionReason reason =
        DwgExportAdmissionReason::OpaqueTableReference;
    if (inspection.referenceKind == DwgOpaqueTableReferenceKind::RawFrame) {
      reason = DwgExportAdmissionReason::InvalidOpaqueTableRaw;
    } else if (inspection.referenceKind ==
               DwgOpaqueTableReferenceKind::MissingSummary) {
      reason = DwgExportAdmissionReason::MissingOpaqueTableSummary;
    } else if (inspection.referenceKind ==
               DwgOpaqueTableReferenceKind::AmbiguousSummary) {
      reason = DwgExportAdmissionReason::AmbiguousOpaqueTableSummary;
    } else if (inspection.referenceKind ==
               DwgOpaqueTableReferenceKind::InvalidSummary) {
      reason = DwgExportAdmissionReason::InvalidOpaqueTableSummary;
    }
    const bool duplicate =
        inspection.sourceHandle != 0 &&
        !opaqueTableHandles.insert(inspection.sourceHandle).second;
    const std::size_t recordIndex =
        inspection.eligible && !duplicate
            ? addRecord({DwgExportAdmissionFamily::OpaqueTable,
                         DwgExportAdmissionPolicy::SameVersionRaw,
                         DwgExportAdmissionReason::None,
                         inspection.sourceHandle, 0, index,
                         normalizeDwgTableName(raw.recordName)})
            : refuse(DwgExportAdmissionFamily::OpaqueTable,
                     duplicate ? DwgExportAdmissionReason::InvalidOpaqueTableRaw
                               : reason,
                     inspection.sourceHandle, index,
                     normalizeDwgTableName(raw.recordName),
                     duplicate ? inspection.sourceHandle
                               : inspection.referenceHandle);
    plan.opaqueTableRecordIndexes.emplace(
        index, DwgOpaqueTablePlanRecord{
                   index, recordIndex, inspection.rawFingerprint,
                   inspection.summaryFingerprint, inspection.referenceKind,
                   inspection.referenceHandle, inspection.referenceOrdinal,
                   inspection.referencePlan, inspection.ownerGraph,
                   inspection.preflightFailure});
  }
  std::map<std::uint32_t, RawPlotSettingsCandidate> rawPlotCandidates;
  std::set<std::uint32_t> invalidRawPlotHandles;
  std::set<std::uint32_t> duplicateRawPlotHandles;
  for (std::size_t index = 0; index < metadata.rawObjects().size(); ++index) {
    const auto &record = metadata.rawObjects()[index];
    if (!isPlotSettingsRawObject(record))
      continue;
    const bool replayable =
        !record.isEntity && record.version == plan.version &&
        record.handle != 0 && !isFixedStructuralDwgHandle(record.handle) &&
        record.replayState ==
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None &&
        (!record.hasDataStorage || canReplayDwgDataStorage(record.handle));
    if (!replayable) {
      invalidRawPlotHandles.insert(record.handle);
      continue;
    }
    const auto [it, inserted] = rawPlotCandidates.emplace(
        record.handle, RawPlotSettingsCandidate{index, record.hasDataStorage});
    if (!inserted)
      duplicateRawPlotHandles.insert(record.handle);
  }

  plan.plotSettingsCount = metadata.plotSettings().size();
  std::set<std::uint32_t> typedPlotSettingsHandles;
  for (std::size_t index = 0; index < metadata.plotSettings().size(); ++index) {
    const DRW_PlotSettings &settings = metadata.plotSettings()[index];
    if (settings.handle != 0)
      typedPlotSettingsHandles.insert(settings.handle);
    DwgExportAdmissionRecord record;
    record.family = DwgExportAdmissionFamily::PlotSettings;
    record.sourceHandle = settings.handle;
    record.sourceOrdinal = index;
    const auto rawIt = rawPlotCandidates.find(settings.handle);
    if (settings.handle != 0 && rawIt != rawPlotCandidates.end() &&
        duplicateRawPlotHandles.count(settings.handle) == 0 &&
        (!settings.hasDataStorageBinaryData() ||
         rawIt->second.hasDataStorage)) {
      record.policy = DwgExportAdmissionPolicy::SameVersionRaw;
      record.relatedSourceHandle = settings.handle;
      plan.rawPlotSettingsRecordIndexes.emplace(settings.handle,
                                                rawIt->second.index);
      plan.rawPlotSettingsHandles.insert(settings.handle);
    } else if (settings.hasDataStorageBinaryData()) {
      record.policy = DwgExportAdmissionPolicy::Refuse;
      record.reason =
          DwgExportAdmissionReason::UnsupportedPlotSettingsDataStorage;
      plan.valid = false;
    } else if (hasDxfTableAppDataUnsupportedByDwg(settings)) {
      record.policy = DwgExportAdmissionPolicy::Refuse;
      record.reason =
          DwgExportAdmissionReason::UnsupportedPlotSettingsApplicationData;
      plan.valid = false;
    } else if (settings.handle != 0 &&
               duplicateRawPlotHandles.count(settings.handle) != 0) {
      record.policy = DwgExportAdmissionPolicy::Refuse;
      record.reason = DwgExportAdmissionReason::DuplicateRawPlotSettings;
      plan.valid = false;
    } else {
      record.policy = DwgExportAdmissionPolicy::Typed;
      record.reason = DwgExportAdmissionReason::None;
    }
    const std::size_t recordIndex = addRecord(std::move(record));
    plan.plotSettingsRecordIndexes.emplace(index, recordIndex);
  }
  if (metadata.plotSettings().empty()) {
    addRecord({DwgExportAdmissionFamily::PlotSettings,
               DwgExportAdmissionPolicy::Native,
               DwgExportAdmissionReason::None,
               0,
               0,
               0,
               {}});
  }
  for (const auto &entry : rawPlotCandidates) {
    const std::uint32_t handle = entry.first;
    if (typedPlotSettingsHandles.count(handle) != 0 ||
        duplicateRawPlotHandles.count(handle) != 0) {
      continue;
    }
    plan.rawPlotSettingsHandles.insert(handle);
    plan.rawPlotSettingsRecordIndexes.emplace(handle, entry.second.index);
    addRecord({DwgExportAdmissionFamily::PlotSettings,
               DwgExportAdmissionPolicy::SameVersionRaw,
               DwgExportAdmissionReason::None,
               handle,
               handle,
               entry.second.index,
               {}});
  }
  for (std::uint32_t handle : invalidRawPlotHandles) {
    if (handle != 0 && typedPlotSettingsHandles.count(handle) != 0)
      continue;
    refuse(DwgExportAdmissionFamily::PlotSettings,
           DwgExportAdmissionReason::RawPlotSettingsUnavailable, handle,
           std::numeric_limits<std::size_t>::max(), {});
  }
  for (std::uint32_t handle : duplicateRawPlotHandles) {
    if (typedPlotSettingsHandles.count(handle) != 0)
      continue;
    refuse(DwgExportAdmissionFamily::PlotSettings,
           DwgExportAdmissionReason::DuplicateRawPlotSettings, handle,
           std::numeric_limits<std::size_t>::max(), {});
  }

  plan.frozen = true;
  m_dwgOpaqueTableRuntimeFailures.clear();
  m_dwgExportAdmissionPlan = std::move(plan);
  if (!m_dwgExportAdmissionPlan.valid) {
    const auto firstFailure =
        std::find_if(m_dwgExportAdmissionPlan.records.cbegin(),
                     m_dwgExportAdmissionPlan.records.cend(),
                     [](const DwgExportAdmissionRecord &record) {
                       return record.policy == DwgExportAdmissionPolicy::Refuse;
                     });
    if (firstFailure != m_dwgExportAdmissionPlan.records.cend()) {
      const std::size_t firstFailureIndex =
          static_cast<std::size_t>(std::distance(
              m_dwgExportAdmissionPlan.records.cbegin(), firstFailure));
      const auto opaque = std::find_if(
          m_dwgExportAdmissionPlan.opaqueTableRecordIndexes.cbegin(),
          m_dwgExportAdmissionPlan.opaqueTableRecordIndexes.cend(),
          [firstFailureIndex](const auto &entry) {
            return entry.second.admissionRecordIndex == firstFailureIndex;
          });
      if (opaque != m_dwgExportAdmissionPlan.opaqueTableRecordIndexes.cend() &&
          opaque->second.preflightFailure.has_value()) {
        const DwgOpaqueTableFailure &failure = *opaque->second.preflightFailure;
        const long long ordinal =
            failure.ordinal == std::numeric_limits<std::size_t>::max()
                ? -1LL
                : static_cast<long long>(failure.ordinal);
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW: DWG export admission refused family=%d "
            "reason=%d handle=0x%X name=%s opaque-kind=%s "
            "related=0x%X ordinal=%lld",
            static_cast<int>(firstFailure->family),
            static_cast<int>(firstFailure->reason), firstFailure->sourceHandle,
            firstFailure->normalizedName.c_str(),
            dwgOpaqueTableFailureKindName(failure.kind), failure.relatedHandle,
            ordinal);
      } else {
        RS_DEBUG->print(
            RS_Debug::D_WARNING,
            "RS_FilterDXFRW: DWG export admission refused family=%d "
            "reason=%d handle=0x%X name=%s",
            static_cast<int>(firstFailure->family),
            static_cast<int>(firstFailure->reason), firstFailure->sourceHandle,
            firstFailure->normalizedName.c_str());
      }
    }
  }
  return m_dwgExportAdmissionPlan.valid;
}

bool RS_FilterDXFRW::prepareDwgFieldWritePlan() {
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return false;

  DwgFieldWritePlan plan;
  plan.version = m_dwgW->getVersion();
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  plan.fieldRecordCount = metadata.fields().size();
  plan.fieldListRecordCount = metadata.fieldLists().size();

  for (std::size_t index = 0; index < metadata.fields().size(); ++index) {
    const auto &record = metadata.fields()[index];
    if (record.replayState !=
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
        record.handle == 0 || !isDwgDataStorageTypedSelected(record.handle)) {
      continue;
    }
    DwgFieldWritePlan::FieldCandidate candidate;
    candidate.metadataIndex = index;
    candidate.sourceHandle = record.handle;
    candidate.replayState = record.replayState;
    candidate.sourceAuthorization =
        metadata.authorizeDwgFieldSource(record).status;
    candidate.payload = fieldFromMetadata(record);
    if (!canWriteDwgFieldRecord(metadata, record, candidate.payload,
                                plan.version) ||
        !plan.fieldCandidateIndexes
             .emplace(record.handle, plan.fieldCandidates.size())
             .second) {
      plan.valid = false;
      break;
    }
    plan.fieldCandidates.push_back(std::move(candidate));
  }
  if (plan.valid) {
    for (auto &candidate : plan.fieldCandidates) {
      candidate.childFieldCandidateIndexes.reserve(
          candidate.payload.m_childHandles.size());
      for (const std::uint32_t childHandle : candidate.payload.m_childHandles) {
        if (childHandle == DRW::NoHandle) {
          plan.valid = false;
          break;
        }
        const auto child = plan.fieldCandidateIndexes.find(childHandle);
        if (child == plan.fieldCandidateIndexes.cend()) {
          plan.valid = false;
          break;
        }
        candidate.childFieldCandidateIndexes.push_back(child->second);
      }
      if (!plan.valid)
        break;
    }
  }
  if (plan.valid) {
    std::vector<std::size_t> incoming(plan.fieldCandidates.size(), 0u);
    for (const auto &candidate : plan.fieldCandidates) {
      for (const std::size_t childIndex : candidate.childFieldCandidateIndexes) {
        if (childIndex >= incoming.size()) {
          plan.valid = false;
          break;
        }
        ++incoming[childIndex];
      }
      if (!plan.valid)
        break;
    }
    std::vector<std::size_t> ready;
    ready.reserve(incoming.size());
    for (std::size_t index = 0; index < incoming.size(); ++index) {
      if (incoming[index] == 0u)
        ready.push_back(index);
    }
    for (std::size_t index = 0; plan.valid && index < ready.size(); ++index) {
      for (const std::size_t childIndex :
           plan.fieldCandidates[ready[index]].childFieldCandidateIndexes) {
        if (incoming[childIndex] == 0u) {
          plan.valid = false;
          break;
        }
        if (--incoming[childIndex] == 0u)
          ready.push_back(childIndex);
      }
    }
    if (plan.valid && ready.size() != plan.fieldCandidates.size())
      plan.valid = false;
  }
  if (plan.valid) {
    for (std::size_t index = 0; index < metadata.fieldLists().size();
         ++index) {
      const auto &record = metadata.fieldLists()[index];
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 || !isDwgDataStorageTypedSelected(record.handle)) {
        continue;
      }
      DwgFieldWritePlan::FieldListCandidate candidate;
      candidate.metadataIndex = index;
      candidate.sourceHandle = record.handle;
      candidate.replayState = record.replayState;
      {
        const auto authorization =
            metadata.authorizeDwgFieldListSourceForExport(record);
        candidate.sourceAuthorization = authorization.status;
        candidate.framelessMembers = authorization.framelessMembers;
      }
      candidate.payload = fieldListFromMetadata(record);
      if (!canWriteDwgFieldListRecord(metadata, record, candidate.payload,
                                      plan.version)) {
        plan.valid = false;
        break;
      }
      // Each member is a soft pointer to a FIELD. A member that resolves to
      // an emitted FIELD candidate is written as such. A member that names
      // nothing at all is dropped with a warning, exactly as every other
      // dangling soft pointer of this writer is (dictionary entries, XRECORD
      // handle values, evaluation-graph expressions, view references): the
      // emitted list never carries a pointer that cannot be resolved, and a
      // pointer to an object that is not there cannot be honoured anyway. A
      // member that names something that does exist -- a FIELD record this
      // export cannot write, another kind of object, an ambiguous or
      // suppressed identity -- is different: leaving it out would silently
      // lose part of the document, and pointing it at a non-FIELD would
      // write a misleading list, so the export is refused as before.
      //
      // A list read from a DWG adds a second condition. The receipts record
      // what the source file held, so a member of such a list is dropped only
      // if the receipt proves that it names no object frame of that file (no
      // FIELD frame published for it, no frame of any kind in the coverage
      // report; see authorizeDwgFieldListSourceForExport). The registry alone
      // does not decide it there: a member whose frame the file does have,
      // but that the export cannot resolve, is a real problem to refuse, not
      // a dangling pointer to forget.
      const bool sourceBacked =
          candidate.sourceAuthorization !=
          LC_DwgAdvancedMetadata::DwgFieldListSourceAuthorizationStatus::
              NotDwgSource;
      const auto isDanglingMember = [this, &candidate,
                                     sourceBacked](std::uint32_t handle,
                                                   std::size_t ordinal) {
        if (resolveDwgWriteObjectHandle(handle) !=
                DwgWriteReferenceStatus::Missing ||
            hasDwgWriteSourceKind(handle)) {
          return false;
        }
        return !sourceBacked ||
               std::find(candidate.framelessMembers.cbegin(),
                         candidate.framelessMembers.cend(),
                         static_cast<std::uint32_t>(ordinal)) !=
                   candidate.framelessMembers.cend();
      };
      candidate.memberDropped.assign(candidate.payload.m_fieldHandles.size(),
                                     false);
      candidate.fieldCandidateIndexes.reserve(candidate.payload.m_fieldHandles.size());
      for (std::size_t ordinal = 0;
           ordinal < candidate.payload.m_fieldHandles.size(); ++ordinal) {
        const std::uint32_t fieldHandle =
            candidate.payload.m_fieldHandles[ordinal];
        if (fieldHandle == DRW::NoHandle)
          continue;
        const auto field = plan.fieldCandidateIndexes.find(fieldHandle);
        if (field == plan.fieldCandidateIndexes.cend()) {
          if (!isDanglingMember(fieldHandle, ordinal)) {
            plan.valid = false;
            break;
          }
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: dropping dangling DWG FIELDLIST field target "
              "0x%X",
              fieldHandle);
          candidate.memberDropped[ordinal] = true;
          continue;
        }
        candidate.fieldCandidateIndexes.push_back(field->second);
      }
      if (!plan.valid ||
          !plan.fieldListCandidateIndexes
               .emplace(record.handle, plan.fieldListCandidates.size())
               .second) {
        plan.valid = false;
        break;
      }
      plan.fieldListCandidates.push_back(std::move(candidate));
    }
  }

  plan.frozen = true;
  m_dwgFieldWritePlan = std::move(plan);
  return m_dwgFieldWritePlan.valid;
}

bool RS_FilterDXFRW::validateDwgFieldWritePlan(
    bool requireClassAdmission) const {
  const DwgFieldWritePlan &plan = m_dwgFieldWritePlan;
  if (m_dwgW == nullptr || m_graphic == nullptr || !plan.frozen ||
      !plan.valid || plan.version != m_dwgW->getVersion() ||
      plan.fieldRecordCount !=
          m_graphic->dwgAdvancedMetadata().fields().size() ||
      plan.fieldListRecordCount !=
          m_graphic->dwgAdvancedMetadata().fieldLists().size() ||
      plan.fieldCandidateIndexes.size() != plan.fieldCandidates.size() ||
      plan.fieldListCandidateIndexes.size() != plan.fieldListCandidates.size()) {
    return false;
  }
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  for (std::size_t candidateIndex = 0;
       candidateIndex < plan.fieldCandidates.size(); ++candidateIndex) {
    const DwgFieldWritePlan::FieldCandidate &candidate =
        plan.fieldCandidates[candidateIndex];
    if (candidate.metadataIndex >= metadata.fields().size() ||
        metadata.fields()[candidate.metadataIndex].handle !=
            candidate.sourceHandle ||
        metadata.fields()[candidate.metadataIndex].replayState !=
            candidate.replayState ||
        metadata.authorizeDwgFieldSource(
                    metadata.fields()[candidate.metadataIndex])
                .status != candidate.sourceAuthorization ||
        !LC_DwgAdvancedMetadata::matchesDwgFieldRecord(
            metadata.fields()[candidate.metadataIndex], candidate.payload)) {
      return false;
    }
    const auto indexIt = plan.fieldCandidateIndexes.find(candidate.sourceHandle);
    if (indexIt == plan.fieldCandidateIndexes.cend() ||
        indexIt->second != candidateIndex ||
        candidate.childFieldCandidateIndexes.size() !=
            candidate.payload.m_childHandles.size()) {
      return false;
    }
    for (std::size_t childIndex = 0;
         childIndex < candidate.payload.m_childHandles.size(); ++childIndex) {
      const std::size_t targetIndex =
          candidate.childFieldCandidateIndexes[childIndex];
      if (candidate.payload.m_childHandles[childIndex] == DRW::NoHandle ||
          targetIndex >= plan.fieldCandidates.size() ||
          plan.fieldCandidates[targetIndex].sourceHandle !=
              candidate.payload.m_childHandles[childIndex]) {
        return false;
      }
    }
  }
  for (std::size_t candidateIndex = 0;
       candidateIndex < plan.fieldListCandidates.size(); ++candidateIndex) {
    const DwgFieldWritePlan::FieldListCandidate &candidate =
        plan.fieldListCandidates[candidateIndex];
    if (candidate.metadataIndex >= metadata.fieldLists().size() ||
        metadata.fieldLists()[candidate.metadataIndex].handle !=
            candidate.sourceHandle ||
        metadata.fieldLists()[candidate.metadataIndex].replayState !=
            candidate.replayState ||
        metadata
                .authorizeDwgFieldListSourceForExport(
                    metadata.fieldLists()[candidate.metadataIndex])
                .status != candidate.sourceAuthorization ||
        metadata
                .authorizeDwgFieldListSourceForExport(
                    metadata.fieldLists()[candidate.metadataIndex])
                .framelessMembers != candidate.framelessMembers ||
        !LC_DwgAdvancedMetadata::matchesDwgFieldListRecord(
            metadata.fieldLists()[candidate.metadataIndex], candidate.payload)) {
      return false;
    }
    const auto indexIt =
        plan.fieldListCandidateIndexes.find(candidate.sourceHandle);
    if (indexIt == plan.fieldListCandidateIndexes.cend() ||
        indexIt->second != candidateIndex) {
      return false;
    }
    if (candidate.memberDropped.size() !=
        candidate.payload.m_fieldHandles.size()) {
      return false;
    }
    std::size_t referenceIndex = 0;
    for (std::size_t ordinal = 0;
         ordinal < candidate.payload.m_fieldHandles.size(); ++ordinal) {
      const std::uint32_t fieldHandle = candidate.payload.m_fieldHandles[ordinal];
      if (fieldHandle == DRW::NoHandle || candidate.isMemberDropped(ordinal))
        continue;
      if (referenceIndex >= candidate.fieldCandidateIndexes.size() ||
          candidate.fieldCandidateIndexes[referenceIndex] >=
              plan.fieldCandidates.size() ||
          plan.fieldCandidates[candidate.fieldCandidateIndexes[referenceIndex]]
                  .sourceHandle != fieldHandle) {
        return false;
      }
      ++referenceIndex;
    }
    if (referenceIndex != candidate.fieldCandidateIndexes.size())
      return false;
  }
  return !requireClassAdmission || plan.classesAdmitted;
}

bool RS_FilterDXFRW::validateDwgFieldWriteReceipts() const {
  if (!validateDwgFieldWritePlan(/*requireClassAdmission=*/true))
    return false;

  const DwgFieldWritePlan &plan = m_dwgFieldWritePlan;
  const auto framesMatch = [](const DRW::DwgObjectFrameReceipt &left,
                              const DRW::DwgObjectFrameReceipt &right) {
    if (left.valid != right.valid || left.generation != right.generation ||
        left.objectHandle != right.objectHandle ||
        left.version != right.version || left.dataBitSize != right.dataBitSize ||
        left.handleBitSize != right.handleBitSize ||
        left.classNumber != right.classNumber ||
        left.writerOperation != right.writerOperation ||
        left.admissionToken != right.admissionToken ||
        left.occurrences.size() != right.occurrences.size()) {
      return false;
    }
    for (std::size_t index = 0; index < left.occurrences.size(); ++index) {
      const auto &leftOccurrence = left.occurrences[index];
      const auto &rightOccurrence = right.occurrences[index];
      if (leftOccurrence.objectHandle != rightOccurrence.objectHandle ||
          leftOccurrence.stream != rightOccurrence.stream ||
          leftOccurrence.serializedSegment != rightOccurrence.serializedSegment ||
          leftOccurrence.segmentOrdinal != rightOccurrence.segmentOrdinal ||
          leftOccurrence.token.code != rightOccurrence.token.code ||
          leftOccurrence.token.reference != rightOccurrence.token.reference ||
          leftOccurrence.token.startBit != rightOccurrence.token.startBit ||
          leftOccurrence.token.endBit != rightOccurrence.token.endBit) {
        return false;
      }
    }
    return true;
  };
  const auto hasCommittedFrame = [this, &framesMatch, &plan](
                                     std::uint32_t sourceHandle,
                                     std::uint32_t outputHandle,
                                     const DRW::DwgObjectFrameReceipt &frame) {
    std::uint32_t resolvedOutputHandle = 0;
    std::uint16_t classNumber = 0;
    bool classCommitted = false;
    const DRW::DwgObjectFrameReceipt *currentFrame =
        findDwgWriteObjectOccurrences(outputHandle);
    return outputHandle != 0 && frame.valid && frame.generation != 0 &&
           frame.objectHandle == outputHandle && frame.version == plan.version &&
           currentFrame != nullptr && framesMatch(frame, *currentFrame) &&
           lookupDwgWriteIdentity(DwgWriteSourceKind::Object, sourceHandle,
                                  &resolvedOutputHandle) ==
               DwgWriteIdentityLookup::Committed &&
           resolvedOutputHandle == outputHandle &&
           isDwgWriteIdentityCommitted(DwgWriteSourceKind::Object,
                                       outputHandle) &&
           findDwgClassFrameAdmission(DwgWriteSourceKind::Object,
                                      sourceHandle, outputHandle, classNumber,
                                      classCommitted) &&
           classCommitted && classNumber == frame.classNumber;
  };
  const auto hasReference = [this](std::uint32_t producerSourceHandle,
                                   std::uint32_t producerOutputHandle,
                                   const char *name, std::uint32_t ordinal,
                                   std::uint8_t wireHandleCode,
                                   std::uint32_t targetSourceHandle,
                                   std::uint32_t targetOutputHandle,
                                   bool allowFixedStructuralTarget) {
    const auto matchingReceipts = std::count_if(
        m_dwgWriteReferenceReceipts.cbegin(),
        m_dwgWriteReferenceReceipts.cend(),
        [=](const DwgWriteReferenceReceipt &receipt) {
          if (receipt.producerKind != DwgWriteSourceKind::Object ||
              receipt.producerSourceHandle != producerSourceHandle ||
              receipt.producerOutputHandle != producerOutputHandle ||
              receipt.referenceName != name || receipt.referenceOrdinal != ordinal ||
              !receipt.required || receipt.wireHandleCode != wireHandleCode ||
              receipt.targetOutputHandle == 0) {
            return false;
          }
          if (allowFixedStructuralTarget && receipt.targetSourceHandle == 0) {
            return receipt.targetKind == DwgWriteSourceKind::FixedStructural;
          }
          return receipt.targetSourceHandle == targetSourceHandle &&
                 (targetOutputHandle == 0 ||
                  receipt.targetOutputHandle == targetOutputHandle);
        });
    return matchingReceipts == 1;
  };

  const DRW_Field::DwgReferencePolicy childFieldPolicy =
      DRW_Field::dwgReferencePolicy(plan.version,
                                    DRW_Field::DwgReferenceKind::ChildField);
  const DRW_Field::DwgReferencePolicy objectPolicy =
      DRW_Field::dwgReferencePolicy(plan.version,
                                    DRW_Field::DwgReferenceKind::Object);
  const DRW_Field::DwgReferencePolicy fieldListPolicy =
      DRW_Field::dwgReferencePolicy(plan.version,
                                    DRW_Field::DwgReferenceKind::FieldListMember);
  if (!childFieldPolicy.hasHandleStreamSlot || childFieldPolicy.allowsNull ||
      !objectPolicy.hasHandleStreamSlot || objectPolicy.allowsNull ||
      !fieldListPolicy.hasHandleStreamSlot || !fieldListPolicy.allowsNull) {
    return false;
  }

  for (const DwgFieldWritePlan::FieldCandidate &candidate :
       plan.fieldCandidates) {
    if (!candidate.classAdmitted || !candidate.objectEmitted ||
        !hasCommittedFrame(candidate.sourceHandle, candidate.outputHandle,
                           candidate.frame)) {
      return false;
    }
    if (candidate.childFieldCandidateIndexes.size() !=
        candidate.payload.m_childHandles.size()) {
      return false;
    }
    for (std::size_t ordinal = 0;
         ordinal < candidate.payload.m_childHandles.size(); ++ordinal) {
      const std::size_t targetIndex = candidate.childFieldCandidateIndexes[ordinal];
      if (targetIndex >= plan.fieldCandidates.size())
        return false;
      const DwgFieldWritePlan::FieldCandidate &target =
          plan.fieldCandidates[targetIndex];
      if (!target.objectEmitted ||
          !hasReference(candidate.sourceHandle, candidate.outputHandle,
                        "FIELD child", static_cast<std::uint32_t>(ordinal),
                        childFieldPolicy.wireHandleCode, target.sourceHandle,
                        target.outputHandle,
                        /*allowFixedStructuralTarget=*/false)) {
        return false;
      }
    }
    for (std::size_t ordinal = 0;
         ordinal < candidate.payload.m_objectHandles.size(); ++ordinal) {
      const std::uint32_t sourceHandle = candidate.payload.m_objectHandles[ordinal];
      if (sourceHandle == DRW::NoHandle ||
          !hasReference(candidate.sourceHandle, candidate.outputHandle,
                        "FIELD object", static_cast<std::uint32_t>(ordinal),
                        objectPolicy.wireHandleCode, sourceHandle,
                        /*targetOutputHandle=*/0,
                        /*allowFixedStructuralTarget=*/true)) {
        return false;
      }
    }
    const auto hasCadValueReference =
        [&hasReference, &candidate, &plan](const DRW_CadValue &value,
                                            const char *name,
                                            std::uint32_t ordinal) {
          const DRW_Field::DwgReferencePolicy policy =
              DRW_Field::dwgReferencePolicy(
                  plan.version, DRW_Field::DwgReferenceKind::CadValueObjectId,
                  &value);
          return !policy.hasHandleStreamSlot ||
                 (value.m_handle != DRW::NoHandle &&
                  hasReference(candidate.sourceHandle, candidate.outputHandle,
                               name, ordinal, policy.wireHandleCode,
                               value.m_handle, /*targetOutputHandle=*/0,
                               /*allowFixedStructuralTarget=*/true));
        };
    if (!hasCadValueReference(candidate.payload.m_value, "FIELD value", 0))
      return false;
    for (std::size_t ordinal = 0;
         ordinal < candidate.payload.m_childValues.size(); ++ordinal) {
      if (!hasCadValueReference(candidate.payload.m_childValues[ordinal].m_value,
                                "FIELD child value",
                                static_cast<std::uint32_t>(ordinal))) {
        return false;
      }
    }
  }

  for (const DwgFieldWritePlan::FieldListCandidate &candidate :
       plan.fieldListCandidates) {
    if (!candidate.classAdmitted || !candidate.objectEmitted ||
        !hasCommittedFrame(candidate.sourceHandle, candidate.outputHandle,
                           candidate.frame)) {
      return false;
    }
    std::size_t referenceIndex = 0;
    for (std::size_t ordinal = 0;
         ordinal < candidate.payload.m_fieldHandles.size(); ++ordinal) {
      const std::uint32_t sourceHandle = candidate.payload.m_fieldHandles[ordinal];
      if (sourceHandle == DRW::NoHandle || candidate.isMemberDropped(ordinal))
        continue;
      if (referenceIndex >= candidate.fieldCandidateIndexes.size())
        return false;
      const std::size_t targetIndex =
          candidate.fieldCandidateIndexes[referenceIndex++];
      if (targetIndex >= plan.fieldCandidates.size())
        return false;
      const DwgFieldWritePlan::FieldCandidate &target =
          plan.fieldCandidates[targetIndex];
      if (target.sourceHandle != sourceHandle || !target.objectEmitted ||
          !hasReference(candidate.sourceHandle, candidate.outputHandle,
                        "FIELDLIST field", static_cast<std::uint32_t>(ordinal),
                        fieldListPolicy.wireHandleCode, target.sourceHandle,
                        target.outputHandle,
                        /*allowFixedStructuralTarget=*/false)) {
        return false;
      }
    }
    if (referenceIndex != candidate.fieldCandidateIndexes.size())
      return false;
  }
  return true;
}

bool RS_FilterDXFRW::validateDwgExportAdmissionPlan(
    DwgOpaqueTableFailurePhase phase) const {
  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  if (m_dwgW == nullptr || m_graphic == nullptr || !plan.frozen ||
      !plan.valid || plan.version != m_dwgW->getVersion()) {
    return false;
  }
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const bool metadataCountChanged =
      plan.blockListCount != m_graphic->countBlocks() ||
      plan.plotSettingsCount != metadata.plotSettings().size() ||
      plan.rawObjectCount != metadata.rawObjects().size() ||
      plan.dictionaryCount != metadata.dictionaries().size() ||
      plan.tableCount != metadata.tables().size() ||
      plan.cellStyleMapCount != metadata.cellStyleMaps().size();
  if (metadataCountChanged) {
    for (const auto &entry : plan.opaqueTableRecordIndexes) {
      const DwgOpaqueTablePlanRecord &planned = entry.second;
      DwgOpaqueTableFailure failure{phase,
                                    DwgOpaqueTableFailureKind::SourceChanged,
                                    planned.rawFingerprint.handle, 0,
                                    std::numeric_limits<std::size_t>::max()};
      if (entry.first < metadata.rawObjects().size() &&
          requiresDwgOpaqueTableAdmission(metadata.rawObjects()[entry.first])) {
        const DwgOpaqueTableInspection inspection =
            inspectDwgOpaqueTableRawObject(entry.first);
        if (inspection.preflightFailure.has_value()) {
          failure = *inspection.preflightFailure;
          failure.phase = phase;
        }
      }
      recordDwgOpaqueTableRuntimeFailure(entry.first, failure);
    }
    return false;
  }
  for (const DwgBlockDefinitionPlanRecord &definition : plan.blockDefinitions) {
    if (definition.block == nullptr || definition.block->isDeleted() ||
        definition.sourceHandle != definition.block->sourceHandle() ||
        definition.normalizedName !=
            normalizeDwgTableName(
                definition.block->getName().toUtf8().toStdString())) {
      return false;
    }
  }
  for (const auto &entry : plan.insertRecordIndexes) {
    const RS_Insert *insert = entry.first;
    if (insert == nullptr || insert->getFlag(RS2::FlagDeleted) ||
        entry.second >= plan.records.size()) {
      return false;
    }
    const DwgExportAdmissionRecord &record = plan.records[entry.second];
    if (record.family != DwgExportAdmissionFamily::Insert ||
        record.policy == DwgExportAdmissionPolicy::Refuse ||
        record.sourceHandle != insert->sourceHandle() ||
        record.normalizedName !=
            normalizeDwgTableName(insert->getName().toUtf8().toStdString())) {
      return false;
    }
  }
  for (const auto &entry : plan.wipeoutRecordIndexes) {
    const LC_Wipeout *wipeout = entry.first;
    if (wipeout == nullptr || wipeout->getFlag(RS2::FlagDeleted) ||
        entry.second >= plan.records.size()) {
      return false;
    }
    const DwgExportAdmissionRecord &record = plan.records[entry.second];
    const LC_WipeoutData &data = wipeout->getData();
    if (record.family != DwgExportAdmissionFamily::Wipeout ||
        record.policy != DwgExportAdmissionPolicy::Native ||
        record.sourceHandle != wipeout->sourceHandle() ||
        (data.hasNativeFrame &&
         (data.imageDefHandle != 0 || data.imageDefReactorHandle != 0))) {
      return false;
    }
  }
  for (const auto &entry : plan.opaqueTableRecordIndexes) {
    const DwgOpaqueTablePlanRecord &planned = entry.second;
    if (planned.rawObjectIndex != entry.first ||
        planned.admissionRecordIndex >= plan.records.size()) {
      recordDwgOpaqueTableRuntimeFailure(
          entry.first, {phase, DwgOpaqueTableFailureKind::SourceChanged,
                        planned.rawFingerprint.handle, 0,
                        std::numeric_limits<std::size_t>::max()});
      return false;
    }
    const DwgOpaqueTableInspection inspection =
        inspectDwgOpaqueTableRawObject(entry.first);
    const DwgExportAdmissionRecord &record =
        plan.records[planned.admissionRecordIndex];
    const auto &rawObjects = m_graphic->dwgAdvancedMetadata().rawObjects();
    if (entry.first >= rawObjects.size() ||
        !requiresDwgOpaqueTableAdmission(rawObjects[entry.first]) ||
        !inspection.isOpaqueTable || !inspection.eligible ||
        !(inspection.rawFingerprint == planned.rawFingerprint) ||
        !(inspection.summaryFingerprint == planned.summaryFingerprint) ||
        inspection.referenceKind != planned.referenceKind ||
        inspection.referenceHandle != planned.referenceHandle ||
        inspection.referenceOrdinal != planned.referenceOrdinal ||
        inspection.referencePlan != planned.referencePlan ||
        inspection.ownerGraph != planned.ownerGraph ||
        inspection.preflightFailure != planned.preflightFailure ||
        record.family != DwgExportAdmissionFamily::OpaqueTable ||
        record.policy != DwgExportAdmissionPolicy::SameVersionRaw ||
        record.sourceHandle != inspection.sourceHandle ||
        record.sourceOrdinal != entry.first ||
        record.normalizedName !=
            normalizeDwgTableName(rawObjects[entry.first].recordName)) {
      DwgOpaqueTableFailure failure{phase,
                                    DwgOpaqueTableFailureKind::SourceChanged,
                                    planned.rawFingerprint.handle, 0,
                                    std::numeric_limits<std::size_t>::max()};
      if (inspection.preflightFailure.has_value()) {
        failure = *inspection.preflightFailure;
        failure.phase = phase;
      }
      recordDwgOpaqueTableRuntimeFailure(entry.first, failure);
      return false;
    }
  }
  if (!validateDwgOpaqueTableReferenceReceipts(
          DwgOpaqueTableReceiptStage::TableRecordsEmitted, phase)) {
    return false;
  }
  const auto &plotSettings = m_graphic->dwgAdvancedMetadata().plotSettings();
  for (const auto &entry : plan.plotSettingsRecordIndexes) {
    if (entry.first >= plotSettings.size() ||
        entry.second >= plan.records.size())
      return false;
    const DwgExportAdmissionRecord &record = plan.records[entry.second];
    if (record.family != DwgExportAdmissionFamily::PlotSettings ||
        record.policy == DwgExportAdmissionPolicy::Refuse ||
        record.sourceHandle != plotSettings[entry.first].handle) {
      return false;
    }
  }
  const auto &rawObjects = m_graphic->dwgAdvancedMetadata().rawObjects();
  for (const auto &entry : plan.rawPlotSettingsRecordIndexes) {
    if (entry.second >= rawObjects.size())
      return false;
    const auto &record = rawObjects[entry.second];
    if (!isPlotSettingsRawObject(record) || record.handle != entry.first ||
        record.isEntity || record.version != plan.version ||
        isFixedStructuralDwgHandle(record.handle) ||
        record.replayState !=
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) !=
            LC_DwgAdvancedMetadata::ReplayBlocker::None ||
        (record.hasDataStorage && !canReplayDwgDataStorage(record.handle))) {
      return false;
    }
  }
  return true;
}

const char *RS_FilterDXFRW::dwgOpaqueTableFailurePhaseName(
    DwgOpaqueTableFailurePhase phase) {
  switch (phase) {
  case DwgOpaqueTableFailurePhase::Preflight:
    return "preflight";
  case DwgOpaqueTableFailurePhase::PostClasses:
    return "post-classes";
  case DwgOpaqueTableFailurePhase::Objects:
    return "objects";
  case DwgOpaqueTableFailurePhase::Finalized:
    return "finalized";
  }
  return "unknown";
}

const char *
RS_FilterDXFRW::dwgOpaqueTableFailureKindName(DwgOpaqueTableFailureKind kind) {
  switch (kind) {
  case DwgOpaqueTableFailureKind::RawFrame:
    return "raw-frame";
  case DwgOpaqueTableFailureKind::MissingSummary:
    return "missing-summary";
  case DwgOpaqueTableFailureKind::AmbiguousSummary:
    return "ambiguous-summary";
  case DwgOpaqueTableFailureKind::InvalidSummary:
    return "invalid-summary";
  case DwgOpaqueTableFailureKind::OwnerGraph:
    return "owner-graph";
  case DwgOpaqueTableFailureKind::SourceGroup:
    return "source-group";
  case DwgOpaqueTableFailureKind::RootEntry:
    return "root-entry";
  case DwgOpaqueTableFailureKind::ChildEntry:
    return "child-entry";
  case DwgOpaqueTableFailureKind::Reference:
    return "reference";
  case DwgOpaqueTableFailureKind::SourceChanged:
    return "source-changed";
  case DwgOpaqueTableFailureKind::TargetNodReceipt:
    return "target-nod-receipt";
  case DwgOpaqueTableFailureKind::ChildFrameReceipt:
    return "child-frame-receipt";
  case DwgOpaqueTableFailureKind::RawFrameReceipt:
    return "raw-frame-receipt";
  case DwgOpaqueTableFailureKind::TableRecordReceipt:
    return "table-record-receipt";
  }
  return "unknown";
}

RS2::FormatType RS_FilterDXFRW::formatForDwgVersion(const DRW::Version version) {
  switch (version) {
  case DRW::AC1015:
    return RS2::FormatDWG;
  case DRW::AC1018:
    return RS2::FormatDWG2004;
  case DRW::AC1021:
    return RS2::FormatDWG2007;
  case DRW::AC1024:
    return RS2::FormatDWG2010;
  case DRW::AC1027:
    return RS2::FormatDWG2013;
  case DRW::AC1032:
    return RS2::FormatDWG2018;
  default: // R14 and older
    return RS2::FormatUnknown;
  }
}

QString RS_FilterDXFRW::exportReport() const {
  if (!m_layerNameError.isEmpty())
    return m_layerNameError;
  QStringList lines;
  if (m_dxfLeftOutRawRecords > 0) {
    lines << QObject::tr("%1 object(s) read from another DXF version, which "
                         "this version cannot hold", "RS_FilterDXFRW")
                 .arg(m_dxfLeftOutRawRecords);
  }
  for (const auto &[what, count] : m_writeLeftOut)
    lines << QStringLiteral("%1 × %2").arg(count).arg(QString::fromStdString(what));
  for (const auto &[what, count] : m_shapeLeftOut)
    lines << QStringLiteral("%1 × %2").arg(count).arg(QString::fromStdString(what));
  if (m_exportAttribScaleDataLeftOut > 0) {
    lines << QObject::tr(
                 "annotation scale or column data of %1 multi-line attribute(s)",
                 "RS_FilterDXFRW")
                 .arg(m_exportAttribScaleDataLeftOut);
  }
#ifdef DWGSUPPORT
  if (m_lastDwgWriteSkipCounters.total() > 0) {
    lines << QObject::tr("%1 object(s) DWG cannot hold", "RS_FilterDXFRW")
                 .arg(m_lastDwgWriteSkipCounters.total());
  }
#endif
  return lines.join(QLatin1Char('\n'));
}

RS2::FormatType RS_FilterDXFRW::formatForDxfVersion(const DRW::Version version) {
  switch (version) {
  case DRW::AC1012:
  case DRW::AC1014:
    return RS2::FormatDXFRW14;
  case DRW::AC1015:
    return RS2::FormatDXFRW2000;
  case DRW::AC1018:
    return RS2::FormatDXFRW2004;
  case DRW::AC1021:
  case DRW::UNKNOWNV:
    return RS2::FormatDXFRW;
  case DRW::AC1024:
    return RS2::FormatDXFRW2010;
  case DRW::AC1027:
    return RS2::FormatDXFRW2013;
  case DRW::AC1032:
    return RS2::FormatDXFRW2018;
  default: // R12 and older
    return RS2::FormatDXFRW12;
  }
}

QString RS_FilterDXFRW::dwgExportAdmissionReport() const {
  const auto familyName = [](DwgExportAdmissionFamily family) {
    switch (family) {
    case DwgExportAdmissionFamily::BlockDefinition:
      return "block";
    case DwgExportAdmissionFamily::Insert:
      return "insert";
    case DwgExportAdmissionFamily::Wipeout:
      return "wipeout";
    case DwgExportAdmissionFamily::OpaqueTable:
      return "opaque-table";
    case DwgExportAdmissionFamily::PlotSettings:
      return "plot-settings";
    }
    return "unknown";
  };
  const auto policyName = [](DwgExportAdmissionPolicy policy) {
    switch (policy) {
    case DwgExportAdmissionPolicy::Native:
      return "native";
    case DwgExportAdmissionPolicy::Typed:
      return "typed";
    case DwgExportAdmissionPolicy::SameVersionRaw:
      return "same-version-raw";
    case DwgExportAdmissionPolicy::Refuse:
      return "refuse";
    }
    return "unknown";
  };
  const auto reasonName = [](DwgExportAdmissionReason reason) {
    switch (reason) {
    case DwgExportAdmissionReason::None:
      return "none";
    case DwgExportAdmissionReason::InvalidBlockDefinition:
      return "invalid-block";
    case DwgExportAdmissionReason::DuplicateBlockDefinition:
      return "duplicate-block";
    case DwgExportAdmissionReason::MissingBlockDefinition:
      return "missing-block";
    case DwgExportAdmissionReason::UnsupportedWipeoutReference:
      return "wipeout-reference";
    case DwgExportAdmissionReason::InvalidOpaqueTableRaw:
      return "invalid-opaque-table-raw";
    case DwgExportAdmissionReason::MissingOpaqueTableSummary:
      return "missing-opaque-table-summary";
    case DwgExportAdmissionReason::AmbiguousOpaqueTableSummary:
      return "ambiguous-opaque-table-summary";
    case DwgExportAdmissionReason::InvalidOpaqueTableSummary:
      return "invalid-opaque-table-summary";
    case DwgExportAdmissionReason::OpaqueTableReference:
      return "opaque-table-reference";
    case DwgExportAdmissionReason::UnsupportedPlotSettingsDataStorage:
      return "plot-settings-data-storage";
    case DwgExportAdmissionReason::UnsupportedPlotSettingsApplicationData:
      return "plot-settings-application-data";
    case DwgExportAdmissionReason::RawPlotSettingsUnavailable:
      return "raw-plot-settings-unavailable";
    case DwgExportAdmissionReason::DuplicateRawPlotSettings:
      return "duplicate-raw-plot-settings";
    case DwgExportAdmissionReason::SourceChanged:
      return "source-changed";
    }
    return "unknown";
  };
  const auto handle = [](std::uint32_t value) {
    return QStringLiteral("0x%1").arg(QString::number(value, 16).toUpper());
  };
  const auto ordinal = [](std::size_t value) {
    return value == std::numeric_limits<std::size_t>::max()
               ? QStringLiteral("-")
               : QString::number(static_cast<qulonglong>(value));
  };
  const auto field = [](const std::string &value) {
    QString result = QString::fromStdString(value);
    result.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    result.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    result.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    result.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
    return result;
  };
  const auto failureText = [&handle,
                            &ordinal](const DwgOpaqueTableFailure &failure) {
    return QStringLiteral("phase=%1 kind=%2 source=%3 related=%4 ordinal=%5")
        .arg(QString::fromLatin1(
                 RS_FilterDXFRW::dwgOpaqueTableFailurePhaseName(failure.phase)),
             QString::fromLatin1(
                 RS_FilterDXFRW::dwgOpaqueTableFailureKindName(failure.kind)),
             handle(failure.sourceHandle), handle(failure.relatedHandle),
             ordinal(failure.ordinal));
  };

  const DwgExportAdmissionPlan &plan = m_dwgExportAdmissionPlan;
  QStringList lines;
  lines << QStringLiteral("dwg-admission-report")
        << QStringLiteral("frozen=%1 valid=%2 version=%3")
               .arg(plan.frozen ? QStringLiteral("true")
                                : QStringLiteral("false"),
                    plan.valid ? QStringLiteral("true")
                               : QStringLiteral("false"),
                    dwgVersionDisplay(plan.version));
  for (std::size_t index = 0; index < plan.records.size(); ++index) {
    const DwgExportAdmissionRecord &record = plan.records[index];
    lines << QStringLiteral("row=%1 family=%2 policy=%3 reason=%4 source=%5 "
                            "related=%6 raw-index=%7 name=%8")
                 .arg(QString::number(static_cast<qulonglong>(index)),
                      QString::fromLatin1(familyName(record.family)),
                      QString::fromLatin1(policyName(record.policy)),
                      QString::fromLatin1(reasonName(record.reason)),
                      handle(record.sourceHandle),
                      handle(record.relatedSourceHandle),
                      record.family == DwgExportAdmissionFamily::OpaqueTable
                          ? ordinal(record.sourceOrdinal)
                          : QStringLiteral("-"),
                      field(record.normalizedName));
  }
  for (const auto &entry : plan.opaqueTableRecordIndexes) {
    const DwgOpaqueTablePlanRecord &record = entry.second;
    const auto runtime = m_dwgOpaqueTableRuntimeFailures.find(entry.first);
    lines << QStringLiteral("opaque-raw-index=%1 preflight=%2 runtime=%3")
                 .arg(QString::number(static_cast<qulonglong>(entry.first)),
                      record.preflightFailure.has_value()
                          ? failureText(*record.preflightFailure)
                          : QStringLiteral("none"),
                      runtime != m_dwgOpaqueTableRuntimeFailures.cend()
                          ? failureText(runtime->second)
                          : QStringLiteral("none"));
  }
  return lines.join(QLatin1Char('\n'));
}

#endif // DWGSUPPORT
