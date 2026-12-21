/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export finalization, shapes and the pass over the drawing's entities.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

DRW_NavisworksModel navisworksModelFromMetadata(
    const LC_DwgAdvancedMetadata::NavisworksModelRecord &record) {
  DRW_NavisworksModel model;
  model.handle = record.handle;
  model.parentHandle = record.parentHandle;
  model.flags = record.flags;
  model.definitionHandle = record.definitionHandle;
  model.transform = record.transform;
  model.unitFactor = record.unitFactor;
  return model;
}

DRW_Light lightFromMetadata(const LC_DwgAdvancedMetadata::LightRecord &record) {
  DRW_Light light;
  light.handle = record.handle;
  light.parentHandle = record.parentHandle;
  light.m_classVersion = record.classVersion;
  light.m_name = record.name;
  light.m_type = record.type;
  light.m_status = record.status;
  light.m_color = record.color;
  light.m_plotGlyph = record.plotGlyph;
  light.m_intensity = record.intensity;
  light.m_position = record.position;
  light.m_target = record.target;
  light.m_attenuationType = record.attenuationType;
  light.m_useAttenuationLimits = record.useAttenuationLimits;
  light.m_attenuationStartLimit = record.attenuationStartLimit;
  light.m_attenuationEndLimit = record.attenuationEndLimit;
  light.m_hotspotAngle = record.hotspotAngle;
  light.m_falloffAngle = record.falloffAngle;
  light.m_castShadows = record.castShadows;
  light.m_shadowType = record.shadowType;
  light.m_shadowMapSize = record.shadowMapSize;
  light.m_shadowMapSoftness = record.shadowMapSoftness;
  light.m_hasPhotometricData = record.hasPhotometricData;
  light.m_hasWebFile = record.hasWebFile;
  light.m_webFile = record.webFile;
  light.m_physicalIntensityMethod = record.physicalIntensityMethod;
  light.m_physicalIntensity = record.physicalIntensity;
  light.m_illuminanceDistance = record.illuminanceDistance;
  light.m_lampColorType = record.lampColorType;
  light.m_lampColorTemperature = record.lampColorTemperature;
  light.m_lampColorPreset = record.lampColorPreset;
  light.m_webRotation = record.webRotation;
  light.m_extendedLightShape = record.extendedLightShape;
  light.m_extendedLightLength = record.extendedLightLength;
  light.m_extendedLightWidth = record.extendedLightWidth;
  light.m_extendedLightRadius = record.extendedLightRadius;
  return light;
}

DRW_SectionObject sectionObjectFromMetadata(
    const LC_DwgAdvancedMetadata::SectionObjectRecord &record) {
  DRW_SectionObject section;
  section.handle = record.handle;
  section.parentHandle = record.parentHandle;
  section.m_state = record.state;
  section.m_flags = record.flags;
  section.m_name = record.name;
  section.m_vertDir = record.vertDir;
  section.m_topHeight = record.topHeight;
  section.m_bottomHeight = record.bottomHeight;
  section.m_indicatorAlpha = record.indicatorAlpha;
  section.m_indicatorColor = record.indicatorColor;
  section.m_verts = record.verts;
  section.m_blVerts = record.blVerts;
  section.m_sectionSettingsHandle = record.sectionSettingsHandle;
  section.extData = record.extData;
  return section;
}

} // namespace

bool RS_FilterDXFRW::finalizeDxfWrite() {
  // A failure latched in any DXF write callback reaches dxfRW here, before
  // it replaces the destination.
  return !m_writeFailed;
}

bool RS_FilterDXFRW::verifyOutputTargetForPublication() {
  if (!m_activeOutputTargetsSource)
    return true;
  if (m_activeOutputSourceIdentity.matches(m_activeOutputPath))
    return true;
  m_writeFailed = true;
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: source file changed during export; refusing publication");
  return false;
}

bool RS_FilterDXFRW::outputPublishGuard(void *context) {
  auto *filter = static_cast<RS_FilterDXFRW *>(context);
  return filter != nullptr && filter->verifyOutputTargetForPublication();
}

bool RS_FilterDXFRW::finalizeDwgWrite() {
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr) {
    // A completed deferred table phase cannot rescue a failed content
    // phase. Keep the filter ledger unpublished for the whole failed
    // output transaction.
    if (m_writeFailed)
      return false;
    if (!validateDwgDataStorageReplayReceipts(m_dwgW->getVersion())) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG DataStorage section receipts are "
                      "missing, stale, or bound to the wrong source record");
      m_writeFailed = true;
      return false;
    }
    const auto checkpoint = checkpointDwgWriteIdentity();
    const auto fail = [this, &checkpoint]() {
      restoreDwgWriteIdentity(checkpoint);
      m_writeFailed = true;
      return false;
    };
    const bool tableRecordsOk = commitDwgTableRecordIdentities();
    const bool tableControlsOk = commitDwgTableControlIdentities();
    const bool opaqueTableReferencesOk =
        validateDwgOpaqueTableReferenceReceipts(
            DwgOpaqueTableReceiptStage::Finalized,
            DwgOpaqueTableFailurePhase::Finalized);
    const bool ledgerOk = validateDwgWriteIdentityLedger(
        /*allowSelectedBlocks=*/true);
    const bool classFrameAdmissionsOk = validateDwgClassFrameAdmissions();
    const bool fixedEntityFrameReceiptsOk =
        validateDwgFixedEntityFrameReceipts();
    const bool entityWritePlansOk = validateDwgEntityWritePlans();
    const bool classInstanceCountsOk = m_dwgW->validateDwgClassInstanceCounts();
    if (!tableRecordsOk || !tableControlsOk || !opaqueTableReferencesOk ||
        !ledgerOk || !classFrameAdmissionsOk || !fixedEntityFrameReceiptsOk ||
        !entityWritePlansOk || !classInstanceCountsOk) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: DWG final identity checks failed "
          "(tableRecords=%d tableControls=%d opaqueTables=%d ledger=%d "
          "classFrames=%d fixedFrames=%d entityPlans=%d classes=%d "
          "prior=%d)",
          tableRecordsOk ? 1 : 0, tableControlsOk ? 1 : 0,
          opaqueTableReferencesOk ? 1 : 0, ledgerOk ? 1 : 0,
          classFrameAdmissionsOk ? 1 : 0, fixedEntityFrameReceiptsOk ? 1 : 0,
          entityWritePlansOk ? 1 : 0, classInstanceCountsOk ? 1 : 0,
          m_writeFailed ? 1 : 0);
      return fail();
    }
  }
#endif
  return !m_writeFailed;
}

bool RS_FilterDXFRW::finalizeDwgWriteStructure() {
#ifdef DWGSUPPORT
  if (m_dwgW == nullptr)
    return true;
  if (m_writeFailed)
    return false;

  DRW::DwgBlockWriteResult result;
  if (!m_dwgW->getEmittedDwgBlockWriteResult(result) ||
      result.blockControlHandle == 0) {
    m_writeFailed = true;
    return false;
  }

  const auto checkpoint = checkpointDwgWriteIdentity();
  const auto fail = [this, &checkpoint]() {
    restoreDwgWriteIdentity(checkpoint);
    m_writeFailed = true;
    return false;
  };

  const auto commitOrRegister = [this](DwgWriteSourceKind kind,
                                       std::uint32_t outputHandle) {
    if (outputHandle == 0)
      return false;
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt != m_dwgWriteIdentityOwnerByOutput.end()) {
      const auto identityIt = m_dwgWriteIdentityByOutput.find(ownerIt->second);
      if (ownerIt->second.kind != kind ||
          identityIt == m_dwgWriteIdentityByOutput.end() ||
          !selectDwgWriteIdentity(kind, identityIt->second.sourceHandle,
                                  outputHandle) ||
          !commitDwgWriteIdentity(kind, outputHandle))
        return false;
      return true;
    }
    return reserveDwgWriteIdentity(kind, 0, outputHandle) &&
           selectDwgWriteIdentity(kind, 0, outputHandle) &&
           commitDwgWriteIdentity(kind, outputHandle);
  };

  if (!commitOrRegister(DwgWriteSourceKind::TableControl,
                        result.blockControlHandle)) {
    return fail();
  }

  std::set<std::uint32_t> emittedBlockRecordHandles;
  for (const DRW::DwgBlockWriteRecord &record : result.blockRecords) {
    if (record.blockRecordHandle == 0 ||
        !emittedBlockRecordHandles.insert(record.blockRecordHandle).second) {
      return fail();
    }
    const DwgWriteSourceKind kind =
        record.blockRecordHandle == DRW::DwgModelSpaceBlockRecordHandle ||
                record.blockRecordHandle == DRW::DwgPaperSpaceBlockRecordHandle
            ? DwgWriteSourceKind::FixedStructural
            : DwgWriteSourceKind::Block;
    if (!commitOrRegister(kind, record.blockRecordHandle)) {
      return fail();
    }
  }

  std::set<std::uint32_t> emittedBlockEntityHandles;
  for (const std::uint32_t handle : result.blockEntityHandles) {
    if (handle == 0 || !emittedBlockEntityHandles.insert(handle).second) {
      return fail();
    }
    const bool fixed = handle == DRW::DwgModelSpaceBlockEntityHandle ||
                       handle == DRW::DwgModelSpaceEndBlockEntityHandle ||
                       handle == DRW::DwgPaperSpaceBlockEntityHandle ||
                       handle == DRW::DwgPaperSpaceEndBlockEntityHandle;
    if (!commitOrRegister(fixed ? DwgWriteSourceKind::FixedStructural
                                : DwgWriteSourceKind::GeneratedChild,
                          handle)) {
      return fail();
    }
  }

  // BLOCK_RECORD lists contain every entity physically owned by the block,
  // including compound children such as ATTRIB and SEQEND.  Those children
  // have no source-side RS_Entity identity, so publish them as generated
  // identities only after their parent frame has completed.
  const auto commitOwnedEntityOrRegister = [this](std::uint32_t outputHandle) {
    if (outputHandle == 0)
      return false;
    const auto ownerIt = m_dwgWriteIdentityOwnerByOutput.find(outputHandle);
    if (ownerIt != m_dwgWriteIdentityOwnerByOutput.end()) {
      if ((ownerIt->second.kind != DwgWriteSourceKind::Entity &&
           ownerIt->second.kind != DwgWriteSourceKind::GeneratedChild &&
           ownerIt->second.kind != DwgWriteSourceKind::RawCarrier) ||
          !isDwgWriteIdentityCommitted(ownerIt->second.kind, outputHandle)) {
        return false;
      }
      return true;
    }
    return reserveDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild, 0,
                                   outputHandle) &&
           selectDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild, 0,
                                  outputHandle) &&
           commitDwgWriteIdentity(DwgWriteSourceKind::GeneratedChild,
                                  outputHandle);
  };
  for (const DRW::DwgBlockWriteRecord &record : result.blockRecords) {
    for (const std::uint32_t handle : record.entityHandles) {
      if (!commitOwnedEntityOrRegister(handle)) {
        return fail();
      }
    }
    for (const std::uint32_t handle : record.insertHandles) {
      if (!commitOwnedEntityOrRegister(handle)) {
        return fail();
      }
    }
  }

  const std::array<std::uint32_t, 4> fixedBlockEntities = {
      DRW::DwgModelSpaceBlockEntityHandle,
      DRW::DwgModelSpaceEndBlockEntityHandle,
      DRW::DwgPaperSpaceBlockEntityHandle,
      DRW::DwgPaperSpaceEndBlockEntityHandle};
  for (const std::uint32_t handle : fixedBlockEntities) {
    if (emittedBlockEntityHandles.count(handle) == 0) {
      return fail();
    }
  }

  std::set<std::uint32_t> ownedEntityHandles;
  std::set<std::uint32_t> referencedBlockEntities;
  const auto validateEdgeList =
      [this](const std::vector<std::uint32_t> &handles) {
        std::set<std::uint32_t> unique;
        for (const std::uint32_t handle : handles) {
          if (handle == 0 || !unique.insert(handle).second ||
              !isDwgWriteOutputCommitted(handle))
            return false;
        }
        return true;
      };
  for (const DRW::DwgBlockWriteRecord &record : result.blockRecords) {
    for (const std::uint32_t handle : record.entityHandles) {
      if (!ownedEntityHandles.insert(handle).second) {
        return fail();
      }
    }
    if (!isDwgWriteOutputCommitted(record.blockRecordHandle) ||
        record.blockHandle == 0 || record.endBlockHandle == 0 ||
        emittedBlockEntityHandles.count(record.blockHandle) == 0 ||
        emittedBlockEntityHandles.count(record.endBlockHandle) == 0 ||
        !isDwgWriteOutputCommitted(record.blockHandle) ||
        !isDwgWriteOutputCommitted(record.endBlockHandle) ||
        !validateEdgeList(record.entityHandles) ||
        !validateEdgeList(record.insertHandles)) {
      return fail();
    }
    referencedBlockEntities.insert(record.blockHandle);
    referencedBlockEntities.insert(record.endBlockHandle);
  }
  for (const std::uint32_t sourceHandle : m_dwgWriteEntityHandlesEmitted) {
    std::uint32_t outputHandle = 0;
    if (lookupDwgWriteIdentity(DwgWriteSourceKind::Entity, sourceHandle,
                               &outputHandle) !=
            DwgWriteIdentityLookup::Committed ||
        ownedEntityHandles.count(outputHandle) == 0) {
      return fail();
    }
  }
  if (referencedBlockEntities != emittedBlockEntityHandles) {
    return fail();
  }

  if (m_dwgPostObjectsTestHook)
    m_dwgPostObjectsTestHook();
  const bool fieldReceiptsValid = validateDwgFieldWriteReceipts();
  const bool ownerReceiptsValid = validateDwgWriteOwnerReceipts(&result);
  const bool referenceReceiptsValid = validateDwgWriteReferenceReceipts();
  const bool optionalDropReceiptsValid = validateDwgWriteOptionalDropReceipts();
  const bool identityLedgerValid = validateDwgWriteIdentityLedger();
  if (!fieldReceiptsValid || !ownerReceiptsValid || !referenceReceiptsValid ||
      !optionalDropReceiptsValid || !identityLedgerValid) {
    if (!referenceReceiptsValid) {
      for (const DwgWriteReferenceReceipt &receipt :
           m_dwgWriteReferenceReceipts) {
        std::uint32_t resolvedTarget = 0;
        const bool producerCommitted =
            isDwgWriteOutputCommitted(receipt.producerOutputHandle);
        const bool targetCommitted =
            receipt.targetSourceHandle == 0
                ? isDwgWriteIdentityCommitted(receipt.targetKind,
                                              receipt.targetOutputHandle)
                : lookupDwgWriteIdentity(
                      receipt.targetKind, receipt.targetSourceHandle,
                      &resolvedTarget) == DwgWriteIdentityLookup::Committed &&
                      resolvedTarget == receipt.targetOutputHandle;
        if (!producerCommitted ||
            (!receipt.required && receipt.targetOutputHandle == 0) ||
            receipt.targetOutputHandle == 0 || !targetCommitted) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: invalid DWG reference receipt "
              "producer=0x%X target=0x%X target-kind=%d "
              "resolved=0x%X producer-committed=%d "
              "target-committed=%d name=%s ordinal=%u",
              receipt.producerSourceHandle, receipt.targetSourceHandle,
              static_cast<int>(receipt.targetKind), resolvedTarget,
              producerCommitted ? 1 : 0, targetCommitted ? 1 : 0,
              receipt.referenceName.c_str(), receipt.referenceOrdinal);
        }
      }
    }
    if (!optionalDropReceiptsValid) {
      for (const DwgWriteOptionalDropReceipt &receipt :
           m_dwgWriteOptionalDropReceipts) {
        const bool valid =
            isDwgWriteOutputCommitted(receipt.producerOutputHandle) &&
            receipt.targetSourceHandle != 0 &&
            receipt.version != DRW::UNKNOWNV && !receipt.family.empty() &&
            !receipt.reason.empty() &&
            (receipt.targetStatus == DwgWriteReferenceStatus::Missing ||
             receipt.targetStatus == DwgWriteReferenceStatus::Ambiguous ||
             receipt.targetStatus == DwgWriteReferenceStatus::Suppressed ||
             receipt.targetStatus == DwgWriteReferenceStatus::Unpaired);
        if (!valid)
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: invalid DWG optional-drop receipt "
              "producer=0x%X target=0x%X status=%d committed=%d "
              "name=%s ordinal=%u",
              receipt.producerSourceHandle, receipt.targetSourceHandle,
              static_cast<int>(receipt.targetStatus),
              isDwgWriteOutputCommitted(receipt.producerOutputHandle) ? 1 : 0,
              receipt.referenceName.c_str(), receipt.referenceOrdinal);
      }
    }
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: DWG structure receipts invalid "
                    "fields=%d owners=%d references=%d optional-drops=%d "
                    "identities=%d",
                    fieldReceiptsValid ? 1 : 0,
                    ownerReceiptsValid ? 1 : 0, referenceReceiptsValid ? 1 : 0,
                    optionalDropReceiptsValid ? 1 : 0,
                    identityLedgerValid ? 1 : 0);
    return fail();
  }
#endif
  return !m_writeFailed;
}

void RS_FilterDXFRW::prepareShapesForExport() {
  m_shapesToExport.clear();
  m_shapeFileResolvedPaths.clear();
  if (m_graphic != nullptr) {
    const auto &metadata = m_graphic->dwgAdvancedMetadata();
    std::map<QString, std::optional<LC_ShxShapeNames::Names>> shapeFiles;
    const auto namesFor = [&](const DRW_Textstyle &style,
                              const std::string &sourceDirectory)
        -> const LC_ShxShapeNames::Names * {
      QString font = QString::fromStdString(style.font);
      font.replace(QLatin1Char('\\'), QLatin1Char('/'));
      if (font.isEmpty())
        return nullptr;
      if (QFileInfo(font).suffix().isEmpty())
        font += QStringLiteral(".shx");
      QStringList candidates;
      if (QFileInfo(font).isAbsolute()) {
        candidates << font;
      } else {
        if (!sourceDirectory.empty())
          candidates << QDir(QString::fromStdString(sourceDirectory)).filePath(font);
        if (!m_graphic->getFilename().isEmpty())
          candidates << QFileInfo(m_graphic->getFilename()).dir().filePath(font);
        candidates << QDir(m_shapeExportDirectory).filePath(font);
      }
      // Drawings commonly retain an absolute path from another machine.
      // Search its basename alongside the drawing and destination too.
      const QString basename = QFileInfo(font).fileName();
      if (!sourceDirectory.empty())
        candidates << QDir(QString::fromStdString(sourceDirectory)).filePath(basename);
      if (!m_graphic->getFilename().isEmpty())
        candidates << QFileInfo(m_graphic->getFilename()).dir().filePath(basename);
      candidates << QDir(m_shapeExportDirectory).filePath(basename);
      for (const QString &path : candidates) {
        if (!QFileInfo(path).isFile())
          continue;
        auto [it, inserted] = shapeFiles.emplace(path, std::nullopt);
        if (inserted)
          it->second = LC_ShxShapeNames::read(path);
        if (it->second)
          m_shapeFileResolvedPaths[style.handle] = QFileInfo(path).canonicalFilePath();
        return it->second ? &*it->second : nullptr;
      }
      return nullptr;
    };
    for (const auto &rec : metadata.shapes()) {
      if (rec.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
        ++m_shapeLeftOut["SHAPE with invalidated metadata"];
        continue;
      }
      DRW_Shape shape;
      shape.handle = rec.handle;
      shape.parentHandle = rec.parentHandle;
      shape.layer = rec.layer;
      shape.lineType = rec.lineType;
      shape.color = rec.color;
      shape.color24 = rec.color24;
      shape.lWeight = rec.lineWeight;
      shape.space = rec.space;
      shape.visible = rec.visible;
      shape.ltypeScale = rec.lineTypeScale;
      shape.extData = rec.extData;
      shape.m_shapeIndex = rec.shapeIndex;
      shape.m_insertionPoint = rec.insertionPoint;
      shape.m_extrusion = rec.extrusion;
      shape.m_scale = rec.scale;
      shape.m_rotation = rec.rotation;
      shape.m_oblique = rec.oblique;
      shape.m_widthFactor = rec.widthFactor;
      shape.m_thickness = rec.thickness;
      const auto finite = [](const DRW_Coord &p) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
      };
      if (!finite(shape.m_insertionPoint) || !finite(shape.m_extrusion) ||
          !std::isfinite(shape.m_scale) || !std::isfinite(shape.m_rotation) ||
          !std::isfinite(shape.m_widthFactor) || !std::isfinite(shape.m_oblique) ||
          !std::isfinite(shape.m_thickness)) {
        m_writeFailed = true;
        continue;
      }
      std::string ownerBlockName = rec.ownerBlockName;
      bool blockFound = ownerBlockName.empty();
      const auto space = metadata.spaceBlockRecords().find(shape.parentHandle);
      if (space != metadata.spaceBlockRecords().end()) {
        const std::string name = normalizeDwgTableName(space->second);
        if (name == "*MODEL_SPACE")
          shape.parentHandle = DRW::DwgModelSpaceBlockRecordHandle;
        else if (name == "*PAPER_SPACE")
          shape.parentHandle = DRW::DwgPaperSpaceBlockRecordHandle;
      }
      // A source space handle may normalize to an unrelated block's source
      // handle. Match ordinary blocks only while still in source identity.
      for (unsigned i = 0; space == metadata.spaceBlockRecords().end() &&
                           i < m_graphic->countBlocks(); ++i) {
        const RS_Block *block = m_graphic->blockAt(i);
        if (block == nullptr || block->isDeleted())
          continue;
        if ((!ownerBlockName.empty() && block->getName().toStdString() == ownerBlockName) ||
            (shape.parentHandle != 0 && block->sourceHandle() == shape.parentHandle)) {
          ownerBlockName = block->getName().toStdString();
          shape.parentHandle = block->sourceHandle();
          blockFound = true;
          break;
        }
      }
      if (!blockFound) {
        ++m_shapeLeftOut["SHAPE with an unresolved block owner"];
        continue;
      }
      if (ownerBlockName.empty()) {
        if (shape.parentHandle == 0)
          shape.parentHandle = shape.space == DRW::PaperSpace
                                   ? DRW::DwgPaperSpaceBlockRecordHandle
                                   : DRW::DwgModelSpaceBlockRecordHandle;
        else if (shape.parentHandle == 0x1F)
          shape.parentHandle = DRW::DwgModelSpaceBlockRecordHandle;
        else if (shape.parentHandle == 0x1E)
          shape.parentHandle = DRW::DwgPaperSpaceBlockRecordHandle;
        if (shape.parentHandle != DRW::DwgModelSpaceBlockRecordHandle &&
            shape.parentHandle != DRW::DwgPaperSpaceBlockRecordHandle) {
          ++m_shapeLeftOut["SHAPE with an unresolved block owner"];
          continue;
        }
        shape.space = shape.parentHandle == DRW::DwgPaperSpaceBlockRecordHandle
                          ? DRW::PaperSpace : DRW::ModelSpace;
      }
      const DRW_Textstyle *style = nullptr;
      if (const auto it = metadata.textStyles().find(rec.shapeFileHandle);
          it != metadata.textStyles().end() && (it->second.flags & 1) != 0)
        style = &it->second;
      // A DXF has no numeric index or STYLE reference. Resolve its glyph
      // against the available shape-file directories, rejecting ambiguity.
      // This also locates its SHX for DXF Save As into another directory.
      if (rec.shapeFileHandle == 0 && !rec.styleName.empty()) {
        bool ambiguous = false;
        for (const auto &[handle, candidate] : metadata.textStyles()) {
          if ((candidate.flags & 1) == 0)
            continue;
          const auto *names = namesFor(candidate, rec.sourceDirectory);
          if (names == nullptr)
            continue;
          for (const auto &[index, name] : *names) {
            if (index == 0 || name.empty() ||
                normalizeDwgTableName(name) != normalizeDwgTableName(rec.styleName))
              continue;
            if (style != nullptr)
              ambiguous = true;
            style = &candidate;
            shape.m_shapeIndex = index;
          }
        }
        if (ambiguous)
          style = nullptr;
      }
      const auto *names = style != nullptr
                              ? namesFor(*style, rec.sourceDirectory) : nullptr;
      if (m_dxfW != nullptr) {
        if (rec.shapeFileHandle == 0) {
          shape.m_styleName = rec.styleName; // Already a DXF glyph name.
        } else if (names != nullptr) {
          if (const auto it = names->find(rec.shapeIndex); it != names->end())
            shape.m_styleName = it->second;
        }
        if (shape.m_styleName.empty())
          ++m_shapeLeftOut["SHAPE without a name"];
        else
          m_shapesToExport.push_back({std::move(shape), ownerBlockName});
        continue;
      }
#ifdef DWGSUPPORT
      if (m_dwgW == nullptr)
        continue;
      if (style == nullptr || shape.m_shapeIndex == 0) {
        ++m_shapeLeftOut["SHAPE without a resolved shape-file STYLE or index"];
        continue;
      }
      if (rec.handle == 0) {
        ++m_shapeLeftOut["SHAPE without an entity handle"];
        continue;
      }
      if (!ownerBlockName.empty() && shape.parentHandle == 0) {
        ++m_shapeLeftOut["SHAPE without a block owner handle"];
        continue;
      }
      shape.m_shapeFileHandle = style->handle;
      m_shapesToExport.push_back({std::move(shape), ownerBlockName});
#endif
    }
  }
}

void RS_FilterDXFRW::writeDxfShapes(const std::string &blockName) {
  for (const auto &prepared : m_shapesToExport) {
    if (prepared.ownerBlockName != blockName)
      continue;
    DRW_Shape shape = prepared.shape;
    // The codec supplies the current BLOCK owner, or model/paper space in
    // ENTITIES. Never carry a source BLOCK_RECORD handle into the new DXF.
    if (blockName.empty() && shape.parentHandle == DRW::DwgPaperSpaceBlockRecordHandle)
      shape.space = DRW::PaperSpace;
    shape.parentHandle = DRW::NoHandle;
    noteDxfWrite(m_dxfW->writeShape(&shape));
  }
}

void RS_FilterDXFRW::writeEntities() {
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr && !validateDwgExportAdmissionPlan(
                               DwgOpaqueTableFailurePhase::PostClasses)) {
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
#endif
  // Pre-pass: reconstruct MLINE entities from decomposed polylines that
  // carry LibreCAD_MLINE XDATA. Consumed polylines are emitted as
  // MLINE; the rest fall through to the normal write path.
  std::set<RS_Entity *> consumed;
  reconstructPolylineSidecars(m_graphic, consumed);
  if (m_writeFailed)
    return;
  reconstructMLines(m_graphic, consumed);
  if (m_writeFailed || !reconstructSingleFrameSidecars(m_graphic, consumed))
    return;
#ifdef DWGSUPPORT
  auto resolveDwgEntityOwner = [this](std::uint32_t sourceHandle,
                                      const char *recordName,
                                      std::uint32_t *outputHandle) {
    const DwgWriteReferenceStatus status =
        resolveDwgWriteBlockOwner(sourceHandle, outputHandle);
    if (status == DwgWriteReferenceStatus::LegacySpaceAlias ||
        status == DwgWriteReferenceStatus::Selected ||
        status == DwgWriteReferenceStatus::Committed) {
      return true;
    }
    RS_DEBUG->print(
        RS_Debug::D_WARNING,
        "RS_FilterDXFRW: rejecting DWG %s with unresolved owner 0x%X "
        "(status=%d)",
        recordName, sourceHandle, static_cast<int>(status));
    m_writeFailed = true;
    return false;
  };
  const auto writeDwgMetadataEntityWithCompletion =
      [this](std::uint32_t sourceHandle, std::uint32_t sourceOwnerHandle,
             const char *recordName, DRW_Entity &entity, const auto &write,
             const auto &complete) {
        using SourceKind =
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind;
        if (m_dwgW == nullptr || sourceHandle == 0 ||
            isDwgWriteSourceAmbiguous(sourceHandle, SourceKind::Entity)) {
          m_writeFailed = true;
          return false;
        }

        std::uint32_t outputOwnerHandle = 0;
        const DwgWriteReferenceStatus ownerStatus =
            resolveDwgWriteBlockOwner(sourceOwnerHandle, &outputOwnerHandle);
        if (ownerStatus != DwgWriteReferenceStatus::LegacySpaceAlias &&
            ownerStatus != DwgWriteReferenceStatus::Selected &&
            ownerStatus != DwgWriteReferenceStatus::Committed) {
          m_writeFailed = true;
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: rejecting DWG %s with unresolved owner 0x%X",
              recordName, sourceOwnerHandle);
          return false;
        }

        std::uint32_t existingOutputHandle = 0;
        if (lookupDwgWriteIdentity(SourceKind::Entity, sourceHandle,
                                   &existingOutputHandle) !=
            DwgWriteIdentityLookup::Missing) {
          m_writeFailed = true;
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: duplicate DWG %s source handle 0x%X",
                          recordName, sourceHandle);
          return false;
        }

        const std::uint32_t outputHandle = resolveDwgWriteHandle(sourceHandle);
        entity.handle = outputHandle;
        entity.parentHandle = outputOwnerHandle;
        const auto identityCheckpoint = checkpointDwgWriteIdentity();
        if (!selectDwgWriteIdentity(SourceKind::Entity, sourceHandle,
                                    outputHandle)) {
          m_writeFailed = true;
          return false;
        }
        const std::uint64_t transaction =
            m_dwgW->beginDwgWriteTransaction(false, false, false);
        if (transaction == 0) {
          restoreDwgWriteIdentity(identityCheckpoint);
          m_writeFailed = true;
          return false;
        }
        const auto rollback = [&]() {
          m_dwgW->clearDwgObjectFrameProvenance();
          (void)m_dwgW->rollbackDwgWriteTransaction(transaction);
          restoreDwgWriteIdentity(identityCheckpoint);
          m_writeFailed = true;
        };
        if (!bindDwgDataStorageFrame(sourceHandle,
                                     DwgDataStorageCarrier::Kind::Typed)) {
          rollback();
          return false;
        }
        const bool failedBefore = m_writeFailed;
        if (!write() || failedBefore || m_writeFailed) {
          rollback();
          return false;
        }

        DRW::DwgObjectFrameReceipt frame;
        if (!m_dwgW->getLastDwgObjectFrame(frame) ||
            !recordDwgWriteObjectOccurrences(outputHandle, frame)) {
          rollback();
          return false;
        }

        const DwgWriteOwnerReceipt receipt{
            SourceKind::Entity, sourceHandle,      outputHandle,
            sourceOwnerHandle,  outputOwnerHandle, true};
        if (!recordDwgWriteOwnerReceipt(receipt)) {
          rollback();
          return false;
        }
        if (!complete() || m_writeFailed) {
          rollback();
          return false;
        }
        if (m_dwgW->getVersion() > DRW::AC1024) {
          const auto *dataStorageDecision =
              dataStorageDecisionForOwner(sourceHandle);
          if (dataStorageDecision != nullptr) {
            if (dataStorageDecision->decision !=
                    DwgDataStorageDecision::EmitTyped ||
                dataStorageDecision->selectedPhase !=
                    DwgDataStorageCarrier::EmissionPhase::Objects ||
                !recordDwgDataStorageObjectCommit(
                    sourceHandle, DwgDataStorageCarrier::Kind::Typed,
                    DwgWriteSourceKind::Entity, outputHandle, frame)) {
              rollback();
              return false;
            }
          }
        }
        if (sourceHandle != 0 &&
            m_dwgW->hasDwgClassDefinition(frame.classNumber) &&
            (!admitDwgClassFrameDescriptor(
                 DwgWriteSourceKind::Entity, sourceHandle, outputHandle,
                 frame.classNumber, 0, m_dwgW->getVersion()) ||
             !commitDwgClassFrame(DwgWriteSourceKind::Entity, sourceHandle,
                                  outputHandle, frame.classNumber))) {
          rollback();
          return false;
        }
        if (!commitDwgWriteIdentity(SourceKind::Entity, outputHandle)) {
          rollback();
          return false;
        }
        if (!m_dwgW->commitDwgWriteTransaction(transaction)) {
          rollback();
          return false;
        }
        return true;
      };
  const auto writeDwgMetadataEntity =
      [&writeDwgMetadataEntityWithCompletion](
          std::uint32_t sourceHandle, std::uint32_t sourceOwnerHandle,
          const char *recordName, DRW_Entity &entity, const auto &write) {
        return writeDwgMetadataEntityWithCompletion(
            sourceHandle, sourceOwnerHandle, recordName, entity, write,
            [] { return true; });
      };
  struct PendingOptionalDrop {
    std::uint32_t targetSourceHandle = 0;
    DwgWriteReferenceStatus targetStatus = DwgWriteReferenceStatus::Missing;
    DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
    const char *referenceName = nullptr;
    std::uint32_t referenceOrdinal = 0;
    const char *reason = nullptr;
  };
  auto remapDwgObjectReference = [this](
                                     std::uint32_t sourceHandle,
                                     const char *referenceKind,
                                     std::vector<PendingOptionalDrop> &drops) {
    std::uint32_t outputHandle = 0;
    const DwgWriteReferenceStatus status =
        resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
    if (status == DwgWriteReferenceStatus::Ambiguous ||
        status == DwgWriteReferenceStatus::Missing ||
        status == DwgWriteReferenceStatus::Suppressed) {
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
  const auto recordOptionalDrops =
      [this](DwgWriteSourceKind producerKind,
             std::uint32_t producerSourceHandle,
             std::uint32_t producerOutputHandle,
             const std::vector<PendingOptionalDrop> &drops,
             DRW::Version version, const char *family) {
        for (const PendingOptionalDrop &drop : drops) {
          if (!recordDwgWriteOptionalDrop(
                  producerKind, producerSourceHandle, producerOutputHandle,
                  drop.referenceName, drop.referenceOrdinal, drop.targetKind,
                  drop.targetSourceHandle, drop.targetStatus, version, family,
                  drop.reason)) {
            return false;
          }
        }
        return true;
      };
#endif
  std::set<std::uint32_t> rawGeoPositionMarkerHandles;
  std::set<std::uint32_t> rawSectionObjectHandles;
  if (m_dwgW == nullptr && m_graphic != nullptr) {
    for (const auto &raw : m_graphic->dwgAdvancedMetadata().rawDxfEntities()) {
      if (!replaysInDxfExport(raw.m_version))
        continue;
      if (raw.name == "GEOPOSITIONMARKER" || raw.name == "POSITIONMARKER")
        rawGeoPositionMarkerHandles.insert(raw.handle);
      if (raw.name == "SECTIONOBJECT" || raw.name == "SECTION_OBJECT")
        rawSectionObjectHandles.insert(raw.handle);
    }
  }
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*m_graphic, RS2::ResolveNone}.entities()) {
    if (e->getFlag(RS2::FlagDeleted))
      continue;
    if (consumed.find(e) != consumed.end())
      continue;
    writeEntity(e);
  }

  // LIGHT entities have no RS_Entity representation. Re-emit their typed
  // metadata before LIGHTLIST OBJECTS so imported list references remain
  // resolvable in DWG output.
  if (m_dwgW != nullptr && m_dwgW->getVersion() >= DRW::AC1021 &&
      m_graphic != nullptr) {
    for (const auto &record : m_graphic->dwgAdvancedMetadata().lights()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_Light light = lightFromMetadata(record);
      (void)writeDwgMetadataEntity(
          record.handle, record.parentHandle, "LIGHT", light,
          [&light, this] { return m_dwgW->writeLight(&light); });
    }
  }

  // NAVISWORKSMODEL has no LibreCAD geometry counterpart. Keep it on the
  // metadata shelf and re-emit the typed entity with its source references.
  if (m_graphic != nullptr) {
    for (const auto &record :
         m_graphic->dwgAdvancedMetadata().navisworksModels()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_NavisworksModel model = navisworksModelFromMetadata(record);
      if (m_dwgW != nullptr) {
        std::vector<PendingOptionalDrop> optionalDrops;
        model.definitionHandle = remapDwgObjectReference(
            record.definitionHandle, "NAVISWORKSMODEL definition",
            optionalDrops);
        (void)writeDwgMetadataEntityWithCompletion(
            record.handle, record.parentHandle, "NAVISWORKSMODEL", model,
            [&model, this] { return m_dwgW->writeNavisworksModel(&model); },
            [&optionalDrops, &record, &model, &recordOptionalDrops, this]() {
              return recordOptionalDrops(
                  DwgWriteSourceKind::Entity, record.handle, model.handle,
                  optionalDrops, m_dwgW->getVersion(), "DWG ENTITIES");
            });
      } else if (m_dxfW != nullptr && m_dxfW->getVersion() >= DRW::AC1015) {
        if (model.parentHandle == DRW::DwgModelSpaceBlockRecordHandle)
          model.parentHandle = DRW::NoHandle;
        model.definitionHandle = m_dxfW->remapHandle(model.definitionHandle);
        noteDxfWrite(m_dxfW->writeNavisworksModel(&model));
      }
    }
  }

  // Slice A2 (entities): re-emit ENTITIES captured verbatim on read (A4) so a
  // LibreCAD DXF round-trip preserves unmodeled entities rather than dropping
  // them. DXF-only: the DWG writer has its own object/entity
  // path. Records live on the graphic, shared across read/write filter
  // instances.
  if (!m_dwgW && m_graphic != nullptr) {
    for (const DRW_RawDxfObject &rawEntity :
         m_graphic->dwgAdvancedMetadata().rawDxfEntities()) {
      if (!replaysInDxfExport(rawEntity.m_version))
        continue; // left out, counted in fileExport
      DRW_RawDxfObject entity = rawEntity;
      noteDxfWrite(m_dxfW->writeRawDxfObject(&entity));
    }
    // 3DSOLID/REGION/BODY modeler shells read from DWG or typed DXF live only
    // on the metadata shelf. Re-emit their opaque ACIS/SAB payload without
    // attempting B-rep interpretation.
    for (const auto &rec : m_graphic->dwgAdvancedMetadata().modelerGeometry()) {
      if (rec.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
        continue;
      DRW_ModelerGeometry geom(rec.type);
      geom.handle = rec.handle;
      geom.parentHandle = rec.parentHandle;
      geom.m_modelerVersion = rec.modelerVersion;
      geom.m_bodyBitSize =
          static_cast<std::uint32_t>(rec.rawBodyByteCount * 8u);
      geom.m_objectSize = rec.objectSize;
      geom.m_isEmpty = rec.isEmpty;
      geom.m_hasModelerData = rec.hasModelerData;
      geom.m_modelerDataUnknownBit = rec.modelerDataUnknownBit;
      geom.m_hasWireframe = rec.hasWireframe;
      geom.hasDataStorageRecord = rec.hasDataStorageRecord;
      geom.dataStorageHandle = rec.dataStorageHandle;
      geom.dataStorageHandleKey = rec.dataStorageHandleKey;
      geom.dataStorageData = rec.dataStorageData;
      geom.dataStorageSegmentIndex = rec.dataStorageSegmentIndex;
      geom.dataStorageSchemaIndex = rec.dataStorageSchemaIndex;
      geom.m_historyHandle = rec.historyHandle;
      geom.m_rawBytes = rec.rawBytes;
      geom.extData = rec.extData;
      noteDxfWrite(m_dxfW->writeModelerGeometry(&geom));
    }
    // LIGHT entities read from a DWG live only on the metadata shelf (no
    // RS_Light model), so without this loop a DWG->DXF export silently drops
    // them. Re-emit them as typed AcDbLight (R2007+; writeLight no-ops on older
    // DXF targets).
    if (m_dxfW->getVersion() >= DRW::AC1021) {
      for (const auto &rec : m_graphic->dwgAdvancedMetadata().lights()) {
        DRW_Light light = lightFromMetadata(rec);
        noteDxfWrite(m_dxfW->writeLight(&light));
      }
    }
    // OLE2FRAME entities read from a DWG live only on the metadata shelf ->
    // re-emit as typed AcDbOle2Frame. pt1/pt2 (frame rectangle) were decoded
    // from the OLE payload header on read; the opaque payload is replayed
    // verbatim (group 310).
    for (const auto &rec : m_graphic->dwgAdvancedMetadata().ole2Frames()) {
      if (rec.payloadBytes.empty())
        continue; // nothing to preserve (truncated/absent payload)
      DRW_Ole2Frame ole;
      ole.handle = rec.handle;
      ole.parentHandle = rec.parentHandle;
      ole.m_flags = rec.flags;
      ole.m_mode = rec.mode;
      ole.m_lockAspect = rec.lockAspect;
      ole.m_oleVersion = rec.oleVersion;
      ole.m_pt1 = rec.pt1;
      ole.m_pt2 = rec.pt2;
      ole.m_payloadBytes = rec.payloadBytes;
      noteDxfWrite(m_dxfW->writeOle2Frame(&ole));
    }
    // Legacy OLEFRAME entities carry no frame rectangle; preserve their
    // bounded status and opaque payload as the original DXF entity.
    for (const auto &rec : m_graphic->dwgAdvancedMetadata().oleFrames()) {
      if (rec.payloadTruncated || rec.payloadTooLarge)
        continue;
      DRW_OleFrame ole;
      ole.handle = rec.handle;
      ole.parentHandle = rec.parentHandle;
      ole.m_flags = rec.flags;
      ole.m_mode = rec.mode;
      ole.m_payloadBytes = rec.payloadBytes;
      noteDxfWrite(m_dxfW->writeOleFrame(&ole));
    }
  }

  if (m_dxfW != nullptr)
    writeDxfShapes({});
#ifdef DWGSUPPORT
  if (m_dwgW != nullptr) {
    for (const auto &prepared : m_shapesToExport) {
      DRW_Shape shape = prepared.shape;
      const std::uint32_t sourceHandle = shape.handle;
      const std::uint32_t styleSource = shape.m_shapeFileHandle;
      std::uint32_t styleOutput = 0;
      const auto styleState = lookupDwgWriteIdentity(
          DwgWriteSourceKind::TableRecord, styleSource, &styleOutput);
      if ((styleState != DwgWriteIdentityLookup::Selected &&
           styleState != DwgWriteIdentityLookup::Committed) || styleOutput == 0) {
        m_writeFailed = true;
        continue;
      }
      shape.m_shapeFileHandle = styleOutput;
      (void)writeDwgMetadataEntityWithCompletion(
          sourceHandle, shape.parentHandle, "SHAPE", shape,
          [&shape, this] { return m_dwgW->writeShape(&shape); },
          [&shape, sourceHandle, styleSource, this] {
            return recordDwgWriteReferenceReceipt(
                {DwgWriteSourceKind::Entity, sourceHandle, shape.handle,
                 "SHAPE STYLE", 0, DwgWriteSourceKind::TableRecord,
                 styleSource, shape.m_shapeFileHandle, true, 5});
          });
    }
  }
#endif

  // CAMERA has no LibreCAD geometry counterpart. Keep the typed view-table
  // reference on the metadata shelf and emit it through the native writer.
  if (m_graphic != nullptr) {
    for (const auto &record : m_graphic->dwgAdvancedMetadata().cameras()) {
      if (record.replayState !=
          LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
        continue;
      DRW_Camera camera;
      if (m_dwgW != nullptr) {
        const DwgWriteReferenceStatus viewStatus =
            resolveDwgWriteTableRecordHandle(record.viewHandle,
                                             m_dwgWriteViewHandleRemap,
                                             &camera.m_viewHandle);
        if (viewStatus != DwgWriteReferenceStatus::Resolved &&
            viewStatus != DwgWriteReferenceStatus::Selected &&
            viewStatus != DwgWriteReferenceStatus::Committed) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: dropping dangling DWG CAMERA view target "
              "0x%X",
              record.viewHandle);
          m_writeFailed = true;
          continue;
        }
        camera.extData = record.extData;
        (void)writeDwgMetadataEntityWithCompletion(
            record.handle, record.parentHandle, "CAMERA", camera,
            [&camera, this] { return m_dwgW->writeCamera(&camera); },
            [&camera, &record, this]() {
              if (record.viewHandle == DRW::NoHandle)
                return true;
              const DwgWriteReferenceReceipt receipt{
                  DwgWriteSourceKind::Entity,
                  record.handle,
                  camera.handle,
                  "CAMERA VIEW",
                  0,
                  DwgWriteSourceKind::TableRecord,
                  record.viewHandle,
                  camera.m_viewHandle,
                  true,
                  5};
              return recordDwgWriteReferenceReceipt(receipt);
            });
      } else if (m_dxfW != nullptr) {
        // dxfRW::writeCamera() leaves CAMERA out below AC1015 and counts
        // it, the same as every other version-gated writer; it does not
        // need this filter's own gate ahead of it.
        camera.handle = record.handle;
        camera.parentHandle =
            record.parentHandle == DRW::DwgModelSpaceBlockRecordHandle
                ? DRW::NoHandle
                : record.parentHandle;
        camera.m_viewHandle = m_dxfW->remapHandle(record.viewHandle);
        camera.extData = record.extData;
        noteDxfWrite(m_dxfW->writeCamera(&camera));
      }
    }
  }

  // GEOPOSITIONMARKER has no LibreCAD geometry counterpart. DWG stores it as
  // fixed type 1164; DXF input already has a lossless raw carrier, so use that
  // carrier when present and type-emit only metadata originating from DWG.
  if (m_graphic != nullptr) {
    for (const auto &record :
         m_graphic->dwgAdvancedMetadata().geoPositionMarkers()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          (m_dxfW != nullptr &&
           rawGeoPositionMarkerHandles.count(record.handle) != 0))
        continue;

      DRW_GeoPositionMarker marker;
      marker.m_classVersion = record.classVersion;
      marker.m_position = record.position;
      marker.m_radius = record.radius;
      marker.m_notes = record.notes;
      marker.m_landingGap = record.landingGap;
      marker.m_mtextVisible = record.mtextVisible;
      marker.m_textAlignment = record.textAlignment;
      marker.m_enableFrameText = record.enableFrameText;
      if (record.embeddedMText != nullptr)
        marker.mtext = std::make_unique<DRW_MText>(*record.embeddedMText);
      marker.extData = record.extData;

      if (m_dwgW != nullptr) {
        if (m_dwgW->getVersion() < DRW::AC1027) {
          m_writeFailed = true;
          continue;
        }
        auto remap = [this](std::uint32_t handle) {
          const auto it = m_dwgWriteHandleRemap.find(handle);
          return it == m_dwgWriteHandleRemap.end() ? handle : it->second;
        };
        marker.handle = remap(record.handle);
        if (!resolveDwgEntityOwner(record.parentHandle, "GEOPOSITIONMARKER",
                                   &marker.parentHandle)) {
          continue;
        }
        (void)writeDwgMetadataEntity(
            record.handle, record.parentHandle, "GEOPOSITIONMARKER", marker,
            [&marker, this] {
              return m_dwgW->writeGeoPositionMarker(&marker);
            });
      } else if (m_dxfW != nullptr) {
        // dxfRW::writeGeoPositionMarker() leaves the record out below
        // AC1027 and counts it; no need to fail the save ahead of it.
        marker.handle = record.handle;
        const bool paperSpace =
            record.parentHandle == DRW::DwgPaperSpaceBlockRecordHandle ||
            record.parentHandle == DRW::DxfPaperSpaceBlockRecordHandle;
        const bool modelSpace =
            record.parentHandle == DRW::DwgModelSpaceBlockRecordHandle ||
            record.parentHandle == DRW::DxfModelSpaceBlockRecordHandle ||
            record.parentHandle == DRW::NoHandle;
        if (paperSpace || modelSpace) {
          marker.parentHandle = DRW::NoHandle;
          marker.space = paperSpace ? DRW::PaperSpace : DRW::ModelSpace;
        } else {
          marker.parentHandle = record.parentHandle;
        }
        noteDxfWrite(m_dxfW->writeGeoPositionMarker(&marker));
      }
    }
  }

  // SECTIONOBJECT has no LibreCAD geometry counterpart. DXF-originated
  // records remain raw-authoritative; DWG-originated metadata is typed-emitted.
  if (m_graphic != nullptr) {
    for (const auto &record :
         m_graphic->dwgAdvancedMetadata().sectionObjects()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          (m_dxfW != nullptr &&
           rawSectionObjectHandles.count(record.handle) != 0)) {
        continue;
      }

      DRW_SectionObject section = sectionObjectFromMetadata(record);
      if (m_dwgW != nullptr) {
        if (m_dwgW->getVersion() < DRW::AC1021) {
          m_writeFailed = true;
          continue;
        }
        std::vector<PendingOptionalDrop> optionalDrops;
        section.m_sectionSettingsHandle =
            remapDwgObjectReference(record.sectionSettingsHandle,
                                    "SECTIONOBJECT settings", optionalDrops);
        (void)writeDwgMetadataEntityWithCompletion(
            record.handle, record.parentHandle, "SECTIONOBJECT", section,
            [&section, this] { return m_dwgW->writeSectionObject(&section); },
            [&optionalDrops, &record, &section, &recordOptionalDrops, this]() {
              return recordOptionalDrops(
                  DwgWriteSourceKind::Entity, record.handle, section.handle,
                  optionalDrops, m_dwgW->getVersion(), "DWG ENTITIES");
            });
      } else if (m_dxfW != nullptr) {
        // dxfRW::writeSectionObject() leaves the record out below AC1021
        // and counts it; no need to fail the save ahead of it.
        section.handle = record.handle;
        section.m_sectionSettingsHandle =
            m_dxfW->remapHandle(record.sectionSettingsHandle);
        const bool paperSpace =
            record.parentHandle == DRW::DwgPaperSpaceBlockRecordHandle ||
            record.parentHandle == DRW::DxfPaperSpaceBlockRecordHandle;
        const bool modelSpace =
            record.parentHandle == DRW::DwgModelSpaceBlockRecordHandle ||
            record.parentHandle == DRW::DxfModelSpaceBlockRecordHandle ||
            record.parentHandle == DRW::NoHandle;
        if (paperSpace || modelSpace) {
          section.parentHandle = DRW::NoHandle;
          section.space = paperSpace ? DRW::PaperSpace : DRW::ModelSpace;
        } else {
          section.parentHandle = m_dxfW->remapHandle(record.parentHandle);
        }
        noteDxfWrite(m_dxfW->writeSectionObject(&section));
      }
    }
  }
}
