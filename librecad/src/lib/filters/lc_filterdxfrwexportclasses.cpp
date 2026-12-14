/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export of the DWG CLASSES section and of registered applications.

#include "lc_filterdxfrwdetail.h"
#include "lc_filterdxfrwdwgobjectrecords.h"
#include "lc_filterdxfrwinsertattribsidecar.h"

using namespace LC_FilterDxfrwDetail;

namespace {

// Calls visit() with the XDATA of each record of the lists that an export
// replays.
template <typename Visit, typename... Lists>
void forEachReplayedRecordExtData(Visit &&visit, const Lists &...lists) {
  const auto visitList = [&visit](const auto &list) {
    for (const auto &record : list) {
      if (record.replayState ==
          LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
        visit(record.extData);
    }
  };
  (visitList(lists), ...);
}

} // namespace

void RS_FilterDXFRW::writeDwgClasses() {
#ifdef DWGSUPPORT
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return;
  prepareDwgEntityHandleMap();
  // The concrete DWG writer and its allocator are created immediately
  // before this callback. Freeze DataStorage decisions here, before
  // CLASSES is emitted, so entity remaps are part of the same decision.
  if (!m_dwgDataStorageReplayPlan.frozen) {
    prepareDwgEntityHandleMap();
    if (m_writeFailed ||
        !validateDwgDataStoragePreflight(m_dwgW->getVersion()) ||
        !freezeDwgDataStorageReplayPlan()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG DataStorage replay plan changed "
                      "during handle planning");
      m_writeFailed = true;
      m_dwgW->markDwgWriteFailure();
      return;
    }
  }
  if (!prepareDwgExportAdmissionPlan()) {
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
  if (!prepareDwgFieldWritePlan()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: DWG FIELD admission plan is invalid");
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
  for (const auto &entry : m_dwgExportAdmissionPlan.opaqueTableRecordIndexes) {
    const auto &graph = entry.second.ownerGraph;
    if (!graph.has_value())
      continue;
    if (graph->rootSourceHandle == 0 ||
        graph->rootOutputHandle != DRW::DwgNamedObjectsDictionaryHandle ||
        graph->childSourceHandle == 0 ||
        graph->childSourceHandle != graph->childOutputHandle ||
        graph->childSourceHandle != graph->rawOwnerHandle ||
        graph->rootSourceHandle == graph->childSourceHandle ||
        graph->rootSourceHandle == graph->rawSourceHandle ||
        graph->childSourceHandle == graph->rawSourceHandle ||
        graph->rootEntryName.empty() ||
        !m_dwgW->registerDwgNamedObjectDictionaryEntry(
            graph->rootEntryName, graph->childOutputHandle)) {
      m_writeFailed = true;
      m_dwgW->markDwgWriteFailure();
      return;
    }
  }
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const bool canWriteModernObjects = m_dwgW->getVersion() >= DRW::AC1021;
  const bool canWriteAssociativeObjects = canWriteModernObjects;
  // PR 13f — custom-class registration gate for the RasterVariables /
  // GeoData / SpatialFilter families.  Broadened from AC1021+ to AC1015+
  // because their encoders + parsers are version-clean (only the
  // standard `version > AC1018` split-buffer routing).  The dispatch
  // loop in writeObjects uses a matching `canRegisterCustomClassObjects`
  // gate so the CLASSES section entry and the OBJECTS instance land
  // together (otherwise the reader's class lookup fails and the object
  // is silently dropped).
  const bool canRegisterCustomClassObjects =
      m_dwgW->getVersion() >= DRW::AC1015;

  // DIMARC is the first entity route with a deterministic custom class and
  // exactly one frame.  Admit only source-backed records here; generated
  // and compound routes still use their later, route-specific contracts.
  const auto admitSourceBackedDimArc = [this]() {
    const std::uint16_t classNumber = m_dwgW->getDwgTypedClassNumber(
        "AcDbArcDimension", "ARC_DIMENSION", DRW_DimArc::kDwgClassNum);
    if (classNumber < 500)
      return false;

    const auto inspect = [this, classNumber](RS_EntityContainer *container) {
      if (container == nullptr)
        return true;
      for (RS_Entity *entity :
           lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
        if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
            entity->rtti() != RS2::EntityDimArc || entity->sourceHandle() == 0)
          continue;

        const std::uint32_t sourceHandle = entity->sourceHandle();
        if (m_dwgWriteDuplicateEntityHandles.count(sourceHandle) != 0)
          return false;
        const auto entityIt = m_dwgWriteEntityHandleByEntity.find(entity);
        if (entityIt == m_dwgWriteEntityHandleByEntity.end() ||
            entityIt->second == 0 ||
            !admitDwgClassFrameDescriptor(
                DwgWriteSourceKind::Entity, sourceHandle, entityIt->second,
                classNumber, 0, m_dwgW->getVersion()) ||
            !m_dwgW->registerDwgEntityClassInstance(classNumber,
                                                    entityIt->second))
          return false;
      }
      return true;
    };

    if (!inspect(m_graphic))
      return false;
    for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
      RS_Block *block = m_graphic->blockAt(i);
      if (block != nullptr && !block->isDeleted() && !inspect(block))
        return false;
    }
    return true;
  };
  if (canRegisterCustomClassObjects && !admitSourceBackedDimArc()) {
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
  if (!prepareDwgEntityWritePlans() || !admitDwgEntityWritePlans()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: DWG entity-frame plan admission failed");
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
  const auto admitSourceBackedMetadataEntity =
      [this](const auto &records, std::uint16_t classNumber,
             DRW::Version minimumVersion) {
        if (m_dwgW->getVersion() < minimumVersion)
          return true;
        for (const auto &record : records) {
          if (record.replayState !=
                  LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
              record.handle == 0)
            continue;
          if (isDwgWriteSourceAmbiguous(
                  record.handle, RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                     DwgWriteSourceKind::Entity))
            return false;
          const std::uint32_t outputHandle =
              resolveDwgWriteHandle(record.handle);
          if (outputHandle == 0 ||
              !admitDwgClassFrameDescriptor(
                  RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::
                      Entity,
                  record.handle, outputHandle, classNumber, 0,
                  m_dwgW->getVersion()) ||
              !m_dwgW->registerDwgEntityClassInstance(classNumber,
                                                      outputHandle))
            return false;
        }
        return true;
      };
  if (!admitSourceBackedMetadataEntity(metadata.lights(),
                                       DRW_Light::kDwgClassNum, DRW::AC1021) ||
      !admitSourceBackedMetadataEntity(metadata.navisworksModels(),
                                       DRW_NavisworksModel::kDwgClassNum,
                                       DRW::AC1015) ||
      !admitSourceBackedMetadataEntity(metadata.cameras(),
                                       DRW_Camera::kDwgClassNum, DRW::AC1015) ||
      !admitSourceBackedMetadataEntity(metadata.sectionObjects(),
                                       DRW_SectionObject::kDwgClassNum,
                                       DRW::AC1021)) {
    m_writeFailed = true;
    m_dwgW->markDwgWriteFailure();
    return;
  }
  const auto remapClassInstanceHandle = [this](auto &object) {
    object.handle = resolveDwgWriteHandle(object.handle);
  };
  const auto noteObjectClassRegistration =
      [this](bool registered, std::set<std::uint32_t> &handles,
             std::uint32_t sourceHandle) {
        const auto *decision = dataStorageDecisionForOwner(sourceHandle);
        if (!registered) {
          if (decision != nullptr &&
              decision->decision == DwgDataStorageDecision::EmitRaw)
            return;
          m_writeFailed = true;
          return;
        }
        handles.insert(sourceHandle);
        if (decision != nullptr &&
            !recordDwgDataStorageClassAdmission(
                sourceHandle, DwgDataStorageCarrier::Kind::Typed)) {
          m_writeFailed = true;
          return;
        }
        const std::uint32_t outputHandle = resolveDwgWriteHandle(sourceHandle);
        std::uint16_t classNumber = 0;
        if (!m_dwgW->getDwgClassInstanceClass(outputHandle, classNumber) ||
            !admitDwgClassFrameDescriptor(
                DwgWriteSourceKind::Object, sourceHandle, outputHandle,
                classNumber, 0, m_dwgW->getVersion())) {
          m_writeFailed = true;
        }
      };
  const auto hasUnresolvedSortEntsReference = [this](
      const DRW_SortEntsTable &table) {
    const auto isLive = [](DwgWriteReferenceStatus status) {
      return status == DwgWriteReferenceStatus::Resolved ||
             status == DwgWriteReferenceStatus::LegacySpaceAlias ||
             status == DwgWriteReferenceStatus::Reserved ||
             status == DwgWriteReferenceStatus::Selected ||
             status == DwgWriteReferenceStatus::Committed;
    };
    return std::any_of(
        table.m_sortHandles.cbegin(), table.m_sortHandles.cend(),
        [this, &isLive](std::uint32_t handle) {
          if (handle == DRW::NoHandle)
            return false;
          std::uint32_t outputHandle = 0;
          DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
          const DwgWriteReferenceStatus status =
              resolveDwgWriteCommonHandle(handle, &outputHandle, &targetKind);
          return !isLive(status) || outputHandle == 0;
        });
  };
  // The frozen admission plan is the sole carrier decision for this custom
  // object. Raw records stay authoritative only when the plan selected their
  // exact same-version frame; all other sidecars use the typed path.
  std::size_t nativePlotSettingsCount =
      metadata.plotSettings().empty() ? 1u : 0u;
  for (std::size_t index = 0; index < metadata.plotSettings().size(); ++index) {
    if (isDwgTypedPlotSettingsSelected(index))
      ++nativePlotSettingsCount;
  }
  const bool emitNativePlotSettings =
      canRegisterCustomClassObjects && nativePlotSettingsCount != 0;
  if (emitNativePlotSettings) {
    if (metadata.plotSettings().empty()) {
      if (!m_dwgW->registerPlotSettingsObjectClass())
        m_writeFailed = true;
    } else {
      for (std::size_t index = 0; index < metadata.plotSettings().size();
           ++index) {
        const auto &settings = metadata.plotSettings()[index];
        if (!isDwgTypedPlotSettingsSelected(index))
          continue;
        if (settings.handle == 0) {
          if (!m_dwgW->registerPlotSettingsObjectClass()) {
            m_writeFailed = true;
            break;
          }
          continue;
        }
        const std::uint32_t outputHandle =
            resolveDwgWriteHandle(settings.handle);
        if (!m_dwgW->registerPlotSettingsObjectClass(outputHandle)) {
          m_writeFailed = true;
          break;
        }
        std::uint16_t classNumber = 0;
        if (!m_dwgW->getDwgClassInstanceClass(outputHandle, classNumber) ||
            !admitDwgClassFrameDescriptor(
                DwgWriteSourceKind::Object, settings.handle, outputHandle,
                classNumber, 0, m_dwgW->getVersion())) {
          m_writeFailed = true;
          break;
        }
      }
    }
  }
  if (emitNativePlotSettings && !m_writeFailed) {
    const std::uint16_t classNumber =
        m_dwgW->getDwgTypedClassNumber("AcDbPlotSettings", "PLOTSETTINGS", 0);
    const auto admitGeneratedPlotSettings = [this,
                                             classNumber](std::size_t index) {
      if (index >= std::numeric_limits<std::uint32_t>::max())
        return false;
      return admitDwgClassFrameDescriptor(
          DwgWriteSourceKind::GeneratedChild, 0, 0, classNumber,
          static_cast<std::uint32_t>(index + 1), m_dwgW->getVersion());
    };
    if (classNumber < 500) {
      m_writeFailed = true;
    } else if (metadata.plotSettings().empty()) {
      if (!admitGeneratedPlotSettings(0))
        m_writeFailed = true;
    } else {
      for (std::size_t index = 0; index < metadata.plotSettings().size();
           ++index) {
        const auto &settings = metadata.plotSettings()[index];
        if (settings.handle == 0 && isDwgTypedPlotSettingsSelected(index) &&
            !admitGeneratedPlotSettings(index)) {
          m_writeFailed = true;
          break;
        }
      }
    }
  }
  const auto registerRawClass =
      [this](const DRW_UnsupportedObject &object,
             const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
        const bool registered = m_dwgW->registerRawDwgObjectClass(&object);
        if (!registered) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: cannot register raw DWG class %s "
                          "for handle 0x%X",
                          record.recordName.empty() ? "(unnamed)"
                                                    : record.recordName.c_str(),
                          record.handle);
          return false;
        }
        const std::uint32_t outputHandle = resolveDwgWriteHandle(record.handle);
        std::uint16_t classNumber = 0;
        const bool hasClassInstance =
            m_dwgW->getDwgClassInstanceClass(outputHandle, classNumber);
        if (object.m_isCustomClass &&
            (!hasClassInstance ||
             !admitDwgClassFrameDescriptor(
                 DwgWriteSourceKind::RawCarrier, record.handle, outputHandle,
                 classNumber, 0, m_dwgW->getVersion())))
          return false;
        return !record.hasDataStorage ||
               recordDwgDataStorageClassAdmission(
                   record.handle, DwgDataStorageCarrier::Kind::Raw);
      };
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
  std::set<std::uint32_t> nativeVxControlHandles;
  std::set<std::uint32_t> nativeVxTableRecordHandles;
  std::set<std::uint32_t> nativeMLeaderStyleHandles;
  std::set<std::uint32_t> nativeTableStyleHandles;
  std::set<std::uint32_t> nativeMaterialHandles;
  std::set<std::uint32_t> nativeLightListHandles;
  std::set<std::uint32_t> nativeBackgroundHandles;
  std::set<std::uint32_t> nativeDbColorHandles;
  std::set<std::uint32_t> nativeRasterVariablesHandles;
  std::set<std::uint32_t> nativeWipeoutVariablesHandles;
  std::set<std::uint32_t> nativeGeoDataHandles;
  std::set<std::uint32_t> nativeSpatialFilterHandles;
  std::set<std::uint32_t> nativeScaleHandles;
  std::set<std::uint32_t> nativeIDBufferHandles;
  std::set<std::uint32_t> nativeLayerIndexHandles;
  std::set<std::uint32_t> nativeSpatialIndexHandles;
  std::set<std::uint32_t> nativeDictionaryVarHandles;
  std::set<std::uint32_t> nativeDictionaryWithDefaultHandles;
  std::set<std::uint32_t> nativeSortEntsTableHandles;
  std::set<std::uint32_t> nativeFieldListHandles;
  std::set<std::uint32_t> nativeFieldHandles;
  std::set<std::uint32_t> nativeUnderlayDefinitionHandles;
  std::set<std::uint32_t> nativePointCloudDefinitionHandles;
  std::set<std::uint32_t> nativeNavisworksModelDefinitionHandles;
  std::set<std::uint32_t> nativePointCloudColorMapHandles;
  std::set<std::uint32_t> nativeDimensionAssociationHandles;
  std::set<std::uint32_t> nativeEvaluationGraphHandles;
  std::set<std::uint32_t> nativeBlockRepresentationHandles;
  std::set<std::uint32_t> nativeSectionHandles;

  // BLOCKREPRESENTATIONDATA is a fixed DWG object type, so it needs no
  // CLASSES entry. Still publish its handle before other metadata objects
  // resolve references to it.
  if (canRegisterCustomClassObjects) {
    for (const auto &record : metadata.blockRepresentationData()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          (m_dwgW->getVersion() <= DRW::AC1024 || !record.hasDsData)) {
        DRW_BlockRepresentationData data =
            blockRepresentationFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(data)) {
          m_writeFailed = true;
          continue;
        }
        nativeBlockRepresentationHandles.insert(record.handle);
      }
    }
  }

  if (canWriteModernObjects) {
    for (const auto &record : metadata.suns()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_Sun sun = sunFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(sun)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(sun);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSunObjectClass(&sun),
          nativeSunHandles, record.handle);
    }
    for (const auto &record : metadata.dimensionAssociations()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 || !canWriteAssociativeObjects) {
        continue;
      }
      DRW_DimensionAssociation association =
          dimensionAssociationFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(association)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(association);
      if (canWriteNativeDimensionAssociation(association)) {
        noteObjectClassRegistration(
            isDwgDataStorageTypedSelected(record.handle) &&
                m_dwgW->registerDimensionAssociationObjectClass(&association),
            nativeDimensionAssociationHandles, record.handle);
      }
    }
    for (const auto &record : metadata.evaluationGraphs()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 || !canWriteAssociativeObjects) {
        continue;
      }
      DRW_EvaluationGraph graph = evaluationGraphFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(graph)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(graph);
      if (canWriteNativeEvaluationGraph(graph)) {
        noteObjectClassRegistration(
            isDwgDataStorageTypedSelected(record.handle) &&
                m_dwgW->registerEvaluationGraphObjectClass(&graph),
            nativeEvaluationGraphHandles, record.handle);
      }
    }
    for (const auto &record : metadata.sections()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_Section section = sectionFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(section)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(section);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSectionObjectClass(&section),
          nativeSectionHandles, record.handle);
    }
    // RASTERVARIABLES / GEODATA / SPATIAL_FILTER registration moved
    // below to the `canRegisterCustomClassObjects` block (PR 13f).
    // PR 13g — SCALE / IDBUFFER / LAYER_INDEX / SPATIAL_INDEX /
    // DICTIONARYVAR registration moved below to the same block.
    // PR 13h — DICTIONARYWDFLT / SORTENTSTABLE / FIELDLIST / FIELD
    // registration moved below to the `canRegisterCustomClassObjects`
    // block.
  }

  // PR 13f — custom-class families with version-clean encoders +
  // round-trip-grade Records register here on the broadened
  // `canRegisterCustomClassObjects` gate (≥AC1015) instead of the
  // AC1021+ `canWriteModernObjects` gate.  The matching dispatch loop
  // in writeObjects uses the same gate so the CLASSES section entry and
  // the OBJECTS instance always land together.
  if (canRegisterCustomClassObjects) {
    for (const auto &record : metadata.mleaderStyles()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawMLeaderStyle(metadata, record.handle,
                                       m_dwgW->getVersion())) {
        continue;
      }
      DRW_MLeaderStyle style = mleaderStyleFromMetadata(record);
      remapClassInstanceHandle(style);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerMLeaderStyleObjectClass(&style),
          nativeMLeaderStyleHandles, record.handle);
    }
    // MATERIAL has only the modelled name/description fields. Keep a
    // replayable source carrier authoritative so its modern opaque tail
    // is not discarded by the typed writer.
    for (const auto &record : metadata.materials()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawMaterial(metadata, record.handle,
                                   m_dwgW->getVersion())) {
        continue;
      }
      DRW_Material material = materialFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(material)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(material);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerMaterialObjectClass(&material),
          nativeMaterialHandles, record.handle);
    }
    if (m_dwgW->getVersion() >= DRW::AC1018) {
      for (const auto &record : metadata.dbColors()) {
        if (record.replayState !=
                LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
            record.handle == 0) {
          continue;
        }
        DRW_DbColor color = dbColorFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(color)) {
          m_writeFailed = true;
          continue;
        }
        remapClassInstanceHandle(color);
        noteObjectClassRegistration(
            isDwgDataStorageTypedSelected(record.handle) &&
                m_dwgW->registerDbColorObjectClass(&color),
            nativeDbColorHandles, record.handle);
      }
    }
    for (const auto &record : metadata.lightLists()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawLightList(
              metadata, record.handle, m_dwgW->getVersion(),
              [this](std::uint32_t sourceHandle) {
                return isDwgWriteOpaqueReferenceStable(sourceHandle);
              })) {
        continue;
      }
      DRW_LightList lightList = lightListFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(lightList)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(lightList);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerLightListObjectClass(&lightList),
          nativeLightListHandles, record.handle);
    }
    for (const auto &record : metadata.backgrounds()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawBackground(metadata, record.handle,
                                     m_dwgW->getVersion())) {
        continue;
      }
      DRW_Background background = backgroundFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(background)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(background);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerBackgroundObjectClass(&background),
          nativeBackgroundHandles, record.handle);
    }
    for (const auto &record : metadata.sunStudies()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawSunStudy(metadata, record.handle,
                                   m_dwgW->getVersion())) {
        continue;
      }
      DRW_SunStudy study = sunStudyFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(study)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(study);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSunStudyObjectClass(&study),
          nativeSunStudyHandles, record.handle);
    }
    for (const auto &record : metadata.motionPaths()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawMotionPath(metadata, record.handle,
                                     m_dwgW->getVersion())) {
        continue;
      }
      DRW_MotionPath path = motionPathFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(path)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(path);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerMotionPathObjectClass(&path),
          nativeMotionPathHandles, record.handle);
    }
    for (const auto &record : metadata.curvePaths()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawCurvePath(metadata, record.handle,
                                    m_dwgW->getVersion())) {
        continue;
      }
      DRW_CurvePath path = curvePathFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(path)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(path);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerCurvePathObjectClass(&path),
          nativeCurvePathHandles, record.handle);
    }
    for (const auto &record : metadata.pointPaths()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawPointPath(metadata, record.handle,
                                    m_dwgW->getVersion())) {
        continue;
      }
      DRW_PointPath path = pointPathFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(path)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(path);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerPointPathObjectClass(&path),
          nativePointPathHandles, record.handle);
    }
    for (const auto &record : metadata.objectPtrs()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawObjectPtr(metadata, record.handle,
                                    m_dwgW->getVersion())) {
        continue;
      }
      DRW_ObjectPtr object = objectPtrFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(object)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(object);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerObjectPtrObjectClass(&object),
          nativeObjectPtrHandles, record.handle);
    }
    for (const auto &record : metadata.partialViewingIndexes()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawPartialViewingIndex(metadata, record.handle,
                                              m_dwgW->getVersion())) {
        continue;
      }
      DRW_PartialViewingIndex index = partialViewingIndexFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(index)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(index);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerPartialViewingIndexObjectClass(&index),
          nativePartialViewingIndexHandles, record.handle);
    }
    for (const auto &record : metadata.renderSettings()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawRenderSettings(metadata, record.handle, record.kind,
                                         m_dwgW->getVersion())) {
        continue;
      }
      DRW_RenderSettings settings = renderSettingsFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(settings)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(settings);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerRenderSettingsObjectClass(&settings),
          nativeRenderSettingsHandles, record.handle);
    }
    for (const auto &record : metadata.visualStyles()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawVisualStyle(metadata, record.handle,
                                      m_dwgW->getVersion())) {
        continue;
      }
      DRW_VisualStyle style = visualStyleFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(style)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(style);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerVisualStyleObjectClass(&style),
          nativeVisualStyleHandles, record.handle);
    }
    for (const auto &record : metadata.tvDeviceProperties()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_TvDeviceProperties properties =
          tvDevicePropertiesFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(properties)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(properties);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerTvDevicePropertiesObjectClass(&properties),
          nativeTvDevicePropertiesHandles, record.handle);
    }
    for (const auto &record : metadata.vxControls()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawVxControl(metadata, record.handle,
                                    m_dwgW->getVersion()))
        continue;
      DRW_VxControl control = vxControlFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(control)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(control);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerVxControlObjectClass(&control),
          nativeVxControlHandles, record.handle);
    }
    for (const auto &record : metadata.vxTableRecords()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawVxTableRecord(metadata, record.handle,
                                        m_dwgW->getVersion()))
        continue;
      DRW_VxTableRecord tableRecord = vxTableRecordFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(tableRecord)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(tableRecord);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerVxTableRecordObjectClass(&tableRecord),
          nativeVxTableRecordHandles, record.handle);
    }
    // RASTERVARIABLES (AcDbRasterVariables, custom class 505) — must be
    // registered here, BEFORE writeDwgClasses() emits the CLASSES section.
    // PR 8d.1b + PR 13f.
    for (const auto &record : metadata.rasterVariables()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_RasterVariables rv = rasterVariablesFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(rv)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(rv);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerRasterVariablesObjectClass(&rv),
          nativeRasterVariablesHandles, record.handle);
    }
    // WIPEOUTVARIABLES (AcDbWipeoutVariables, custom class 529).
    for (const auto &record : metadata.wipeoutVariables()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_WipeoutVariables wv = wipeoutVariablesFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(wv)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(wv);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerWipeoutVariablesObjectClass(&wv),
          nativeWipeoutVariablesHandles, record.handle);
    }
    // GEODATA (AcDbGeoData, custom class 506) — PR 8d.1c + PR 13f.
    for (const auto &record : metadata.geoData()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_GeoData gd = geoDataFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(gd)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(gd);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerGeoDataObjectClass(&gd),
          nativeGeoDataHandles, record.handle);
    }
    // SPATIAL_FILTER (AcDbSpatialFilter, custom class 507) — PR 8d.1d +
    // PR 13f.
    for (const auto &record : metadata.spatialFilters()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_SpatialFilter sf = spatialFilterFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(sf)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(sf);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSpatialFilterObjectClass(&sf),
          nativeSpatialFilterHandles, record.handle);
    }
    // PR 13g — SCALE / IDBUFFER / LAYER_INDEX / SPATIAL_INDEX /
    // DICTIONARYVAR (custom classes 508-512).  Encoders are version-
    // clean; SPATIAL_INDEX additionally gates its common-handle prefix
    // on `version > AC1018` (mirrors its parser).  All 5 default to
    // enabled in `isDwgClassEnabled` (no per-class gate needed in
    // dwgwriter.h).
    for (const auto &record : metadata.scales()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_Scale s = scaleFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(s)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(s);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerScaleObjectClass(&s),
          nativeScaleHandles, record.handle);
    }
    for (const auto &record : metadata.idBuffers()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_IDBuffer b = idBufferFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(b)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(b);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerIDBufferObjectClass(&b),
          nativeIDBufferHandles, record.handle);
    }
    for (const auto &record : metadata.layerIndexes()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_LayerIndex li = layerIndexFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(li)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(li);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerLayerIndexObjectClass(&li),
          nativeLayerIndexHandles, record.handle);
    }
    for (const auto &record : metadata.spatialIndexes()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 ||
          hasReplayableRawSpatialIndex(metadata, record.handle,
                                       m_dwgW->getVersion())) {
        continue;
      }
      DRW_SpatialIndex si = spatialIndexFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(si)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(si);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSpatialIndexObjectClass(&si),
          nativeSpatialIndexHandles, record.handle);
    }
    for (const auto &record : metadata.dictionaryVars()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_DictionaryVar dv = dictionaryVarFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(dv)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(dv);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerDictionaryVarObjectClass(&dv),
          nativeDictionaryVarHandles, record.handle);
    }
    // PR 13h — DICTIONARYWDFLT / SORTENTSTABLE / FIELDLIST / FIELD
    // (custom classes 513-516).  Encoders are version-clean (FIELD
    // has a parser-mirrored `version < AC1021` branch for the
    // legacy m_formatString TV).  All 4 default to enabled in
    // `isDwgClassEnabled`.
    for (const auto &record : metadata.dictionariesWithDefault()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      if (!canWriteDwgDictionaryWithDefaultRecord(metadata, record,
                                                  m_dwgW->getVersion())) {
        if (!metadata.hasRawObjectForHandle(record.handle))
          m_writeFailed = true;
        continue;
      }
      DRW_DictionaryWithDefault dwd = dictionaryWithDefaultFromMetadata(record);
      remapClassInstanceHandle(dwd);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerDictionaryWithDefaultObjectClass(&dwd),
          nativeDictionaryWithDefaultHandles, record.handle);
    }
    for (const auto &record : metadata.sortEntsTables()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_SortEntsTable se = sortEntsTableFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(se)) {
        m_writeFailed = true;
        continue;
      }
      if (hasReplayableRawSortEntsTable(metadata, record.handle,
                                        m_dwgW->getVersion()) &&
          hasUnresolvedSortEntsReference(se)) {
        // Preserve a valid source frame when the typed view contains a
        // dangling sort key that cannot be remapped safely.
        continue;
      }
      remapClassInstanceHandle(se);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerSortEntsTableObjectClass(&se),
          nativeSortEntsTableHandles, record.handle);
    }
    for (auto &candidate : m_dwgFieldWritePlan.fieldCandidates) {
      DRW_Field f = candidate.payload;
      remapClassInstanceHandle(f);
      const bool registered = m_dwgW->registerFieldObjectClass(&f);
      noteObjectClassRegistration(registered, nativeFieldHandles,
                                  candidate.sourceHandle);
      candidate.classAdmitted =
          registered && nativeFieldHandles.count(candidate.sourceHandle) != 0;
    }
    for (auto &candidate : m_dwgFieldWritePlan.fieldListCandidates) {
      const bool fieldsAdmitted = std::all_of(
          candidate.fieldCandidateIndexes.cbegin(),
          candidate.fieldCandidateIndexes.cend(),
          [this](std::size_t fieldIndex) {
            return fieldIndex < m_dwgFieldWritePlan.fieldCandidates.size() &&
                   m_dwgFieldWritePlan.fieldCandidates[fieldIndex]
                       .classAdmitted;
          });
      if (!fieldsAdmitted) {
        m_writeFailed = true;
        continue;
      }
      DRW_FieldList fl = candidate.payload;
      remapClassInstanceHandle(fl);
      const bool registered = m_dwgW->registerFieldListObjectClass(&fl);
      noteObjectClassRegistration(registered, nativeFieldListHandles,
                                  candidate.sourceHandle);
      candidate.classAdmitted =
          registered && nativeFieldListHandles.count(candidate.sourceHandle) !=
                            0;
    }
    for (const auto &record : metadata.underlayDefinitions()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_UnderlayDefinition definition =
          underlayDefinitionFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(definition);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerUnderlayDefinitionObjectClass(&definition),
          nativeUnderlayDefinitionHandles, record.handle);
    }
    for (const auto &record : metadata.pointCloudDefinitions()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_PointCloudDef definition = pointCloudDefinitionFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(definition);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerPointCloudDefObjectClass(&definition),
          nativePointCloudDefinitionHandles, record.handle);
    }
    for (const auto &record : metadata.navisworksModelDefinitions()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_NavisworksModelDef definition =
          navisworksModelDefinitionFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(definition);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerNavisworksModelDefObjectClass(&definition),
          nativeNavisworksModelDefinitionHandles, record.handle);
    }
    for (const auto &record : metadata.pointCloudColorMaps()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0)
        continue;
      DRW_PointCloudColorMap colorMap = pointCloudColorMapFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(colorMap)) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(colorMap);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerPointCloudColorMapObjectClass(&colorMap),
          nativePointCloudColorMapHandles, record.handle);
    }
  }

  // TABLESTYLE has a complete positional writer through AC1021. Newer
  // versions retain the opaque carrier until their extended layout is
  // implemented.
  if (canRegisterCustomClassObjects && m_dwgW->getVersion() <= DRW::AC1021) {
    for (const auto &record : metadata.tables()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 || !record.nativeTableStyle ||
          !isDwgDataStorageTypedSelected(record.handle))
        continue;
      DRW_TableStyle style = *record.nativeTableStyle;
      if (hasDxfTableAppDataUnsupportedByDwg(style) ||
          !style.validateDwgPayload(m_dwgW->getVersion())) {
        m_writeFailed = true;
        continue;
      }
      remapClassInstanceHandle(style);
      noteObjectClassRegistration(
          isDwgDataStorageTypedSelected(record.handle) &&
              m_dwgW->registerTableStyleObjectClass(&style),
          nativeTableStyleHandles, record.handle);
    }
  }

  // Publish the same native-object set used by the later OBJECTS
  // dispatch before views and entities emit references to it. The
  // writeObjects() copy remains a defensive refresh for records selected
  // by that callback's version gates.
  auto markNativeHandles = [this](const auto &handles) {
    m_dwgWriteKnownHandles.insert(handles.begin(), handles.end());
  };
  markNativeHandles(nativeSunHandles);
  markNativeHandles(nativeSunStudyHandles);
  markNativeHandles(nativeMotionPathHandles);
  markNativeHandles(nativeCurvePathHandles);
  markNativeHandles(nativePointPathHandles);
  markNativeHandles(nativeObjectPtrHandles);
  markNativeHandles(nativePartialViewingIndexHandles);
  markNativeHandles(nativeRenderSettingsHandles);
  markNativeHandles(nativeVisualStyleHandles);
  markNativeHandles(nativeTvDevicePropertiesHandles);
  markNativeHandles(nativeVxControlHandles);
  markNativeHandles(nativeVxTableRecordHandles);
  markNativeHandles(nativeMLeaderStyleHandles);
  markNativeHandles(nativeTableStyleHandles);
  markNativeHandles(nativeMaterialHandles);
  markNativeHandles(nativeLightListHandles);
  markNativeHandles(nativeBackgroundHandles);
  markNativeHandles(nativeRasterVariablesHandles);
  markNativeHandles(nativeWipeoutVariablesHandles);
  markNativeHandles(nativeGeoDataHandles);
  markNativeHandles(nativeSpatialFilterHandles);
  markNativeHandles(nativeScaleHandles);
  markNativeHandles(nativeIDBufferHandles);
  markNativeHandles(nativeLayerIndexHandles);
  markNativeHandles(nativeSpatialIndexHandles);
  markNativeHandles(nativeDictionaryVarHandles);
  markNativeHandles(nativeDictionaryWithDefaultHandles);
  markNativeHandles(nativeSortEntsTableHandles);
  markNativeHandles(nativeFieldListHandles);
  markNativeHandles(nativeFieldHandles);
  markNativeHandles(nativeUnderlayDefinitionHandles);
  markNativeHandles(nativePointCloudDefinitionHandles);
  markNativeHandles(nativeNavisworksModelDefinitionHandles);
  markNativeHandles(nativePointCloudColorMapHandles);
  markNativeHandles(nativeDbColorHandles);
  markNativeHandles(nativeDimensionAssociationHandles);
  markNativeHandles(nativeEvaluationGraphHandles);
  markNativeHandles(nativeBlockRepresentationHandles);
  markNativeHandles(nativeSectionHandles);

  // CLASSES is serialized immediately after this callback. If a raw
  // DataStorage decision has nevertheless admitted a typed class, there is
  // no safe way to retract that class later; fail the staged export rather
  // than letting CLASSES and OBJECTS choose different carriers.
  for (const auto &decision : m_dwgDataStorageReplayPlan.decisions) {
    if (decision.decision == DwgDataStorageDecision::EmitRaw &&
        hasDwgDataStorageClassAdmission(decision.ownerHandle,
                                        DwgDataStorageCarrier::Kind::Typed)) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: raw DataStorage decision 0x%X has a "
                      "typed CLASSES admission",
                      decision.ownerHandle);
    }
  }

  for (std::size_t rawIndex = 0; rawIndex < metadata.rawObjects().size();
       ++rawIndex) {
    const auto &record = metadata.rawObjects()[rawIndex];
    // Never register a CLASSES entry for raw bytes that cannot be replayed
    // into this exact target version. This mirrors the emit-loop guard so
    // a rejected carrier cannot leave an orphan CLASSES entry behind.
    if (!sameRawObjectEncodingFamily(record.version, m_dwgW->getVersion())) {
      continue;
    }
    if (isPlotSettingsRawObject(record) &&
        !isDwgRawPlotSettingsSelected(record.handle)) {
      continue;
    }
    if (requiresDwgOpaqueTableAdmission(record) &&
        !isDwgOpaqueTableRawSelected(rawIndex)) {
      continue;
    }
    if (record.replayState !=
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      continue;
    }
    if (record.hasDataStorage && m_dwgW->getVersion() > DRW::AC1024 &&
        !isDwgDataStorageRawSelected(record.handle)) {
      // A typed DataStorage decision owns this source handle. Do not
      // admit a second raw class before CLASSES is serialized.
      continue;
    }
    if (isSectionObjectRawEntity(record) &&
        m_dwgW->getVersion() >= DRW::AC1021 &&
        hasReplayableSectionObject(metadata, record.handle)) {
      continue;
    }
    // LIGHT, CAMERA, NAVISWORKSMODEL, and SECTIONOBJECT retain a raw
    // source frame for fallback, but their typed entity routes already
    // own the class instance and final frame. Registering both would
    // compete for one handle under different source class ordinals.
    if (isNativeMetadataEntityRawObject(metadata, record))
      continue;
    if (isRawViewportEntityHeaderControl(record)) {
      if (record.rawBytes.empty() ||
          LC_DwgAdvancedMetadata::rawReplayBlocker(record) !=
              LC_DwgAdvancedMetadata::ReplayBlocker::None) {
        continue;
      }
      DRW_UnsupportedObject object = rawObjectFromMetadata(record);
      if (!registerRawClass(object, record))
        m_writeFailed = true;
      continue;
    }
    if (!record.isCustomClass) {
      continue;
    }
    if (isFixedStructuralDwgHandle(record.handle) ||
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) !=
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      continue;
    }
    const DRW_UnsupportedObject ownerProbe = rawObjectFromMetadata(record);
    if (!rawCustomEntityOwnerFieldsAreReplayable(ownerProbe,
                                                 m_dwgW->getVersion())) {
      continue;
    }
    const std::uint32_t sourceBlockOwner =
        record.blockOwnerHandle != DRW::NoHandle ? record.blockOwnerHandle
                                                 : record.parentHandle;
    if (record.isEntity && sourceBlockOwner != DRW::NoHandle) {
      const auto blockIt = m_dwgWriteBlockHandleRemap.find(sourceBlockOwner);
      if (blockIt != m_dwgWriteBlockHandleRemap.end() &&
          blockIt->second != sourceBlockOwner &&
          (record.version <= DRW::AC1018 ||
           record.parentHandle == DRW::NoHandle)) {
        // R2000/R2004 opaque bodies have no validated owner boundary.
        // A block-owner-only carrier has no body owner to probe in any
        // version. AC1021+ entities with a common parent are patched
        // by dwgWriter15 after that owner is validated.
        continue;
      }
    }
    if (record.hasDataStorage &&
        !allowsDwgDataStoragePresenceBit(record.handle)) {
      continue;
    }
    if (nativeSunHandles.count(record.handle) != 0 && isSunRawObject(record))
      continue;
    if (nativeMLeaderStyleHandles.count(record.handle) != 0 &&
        isMLeaderStyleRawObject(record))
      continue;
    if (nativeTableStyleHandles.count(record.handle) != 0 &&
        isTableStyleRawObject(record))
      continue;
    if (nativeMaterialHandles.count(record.handle) != 0 &&
        isMaterialRawObject(record))
      continue;
    if (nativeLightListHandles.count(record.handle) != 0 &&
        isLightListRawObject(record))
      continue;
    if (nativeBackgroundHandles.count(record.handle) != 0 &&
        isBackgroundRawObject(record))
      continue;
    if (nativeSunStudyHandles.count(record.handle) != 0 &&
        isSunStudyRawObject(record))
      continue;
    if (nativeMotionPathHandles.count(record.handle) != 0 &&
        isMotionPathRawObject(record))
      continue;
    if (nativeCurvePathHandles.count(record.handle) != 0 &&
        isCurvePathRawObject(record))
      continue;
    if (nativePointPathHandles.count(record.handle) != 0 &&
        isPointPathRawObject(record))
      continue;
    if (nativeObjectPtrHandles.count(record.handle) != 0 &&
        isObjectPtrRawObject(record))
      continue;
    if (nativePartialViewingIndexHandles.count(record.handle) != 0 &&
        isPartialViewingIndexRawObject(record))
      continue;
    if (nativeRenderSettingsHandles.count(record.handle) != 0 &&
        isRenderSettingsRawObject(record))
      continue;
    if (nativeVisualStyleHandles.count(record.handle) != 0 &&
        isVisualStyleRawObject(record))
      continue;
    if (nativeTvDevicePropertiesHandles.count(record.handle) != 0 &&
        isTvDevicePropertiesRawObject(record))
      continue;
    if (nativeVxControlHandles.count(record.handle) != 0 &&
        isVxControlRawObject(record))
      continue;
    if (nativeVxTableRecordHandles.count(record.handle) != 0 &&
        isVxTableRecordRawObject(record))
      continue;
    if (nativeRasterVariablesHandles.count(record.handle) != 0 &&
        isRasterVariablesRawObject(record))
      continue;
    if (nativeWipeoutVariablesHandles.count(record.handle) != 0 &&
        isWipeoutVariablesRawObject(record))
      continue;
    if (nativeGeoDataHandles.count(record.handle) != 0 &&
        isGeoDataRawObject(record))
      continue;
    if (nativeSpatialFilterHandles.count(record.handle) != 0 &&
        isSpatialFilterRawObject(record))
      continue;
    // PR 8d.2a — five small no-storage OBJECTS families.
    if (nativeScaleHandles.count(record.handle) != 0 &&
        isScaleRawObject(record))
      continue;
    if (nativeIDBufferHandles.count(record.handle) != 0 &&
        isIDBufferRawObject(record))
      continue;
    if (nativeLayerIndexHandles.count(record.handle) != 0 &&
        isLayerIndexRawObject(record))
      continue;
    if (nativeSpatialIndexHandles.count(record.handle) != 0 &&
        isSpatialIndexRawObject(record))
      continue;
    if (nativeDictionaryVarHandles.count(record.handle) != 0 &&
        isDictionaryVarRawObject(record))
      continue;
    // PR 8d.2b — four larger no-storage OBJECTS families.
    if (nativeDictionaryWithDefaultHandles.count(record.handle) != 0 &&
        isDictionaryWithDefaultRawObject(record))
      continue;
    if (nativeSortEntsTableHandles.count(record.handle) != 0 &&
        isSortEntsTableRawObject(record))
      continue;
    if (nativeFieldListHandles.count(record.handle) != 0 &&
        isFieldListRawObject(record))
      continue;
    if (nativeFieldHandles.count(record.handle) != 0 &&
        isFieldRawObject(record))
      continue;
    if (nativeUnderlayDefinitionHandles.count(record.handle) != 0 &&
        isUnderlayDefinitionRawObject(record))
      continue;
    if (nativePointCloudDefinitionHandles.count(record.handle) != 0 &&
        isPointCloudDefinitionRawObject(record))
      continue;
    if (nativeNavisworksModelDefinitionHandles.count(record.handle) != 0 &&
        isNavisworksModelDefinitionRawObject(record))
      continue;
    if (nativePointCloudColorMapHandles.count(record.handle) != 0 &&
        isPointCloudColorMapRawObject(record))
      continue;
    if (nativeDimensionAssociationHandles.count(record.handle) != 0 &&
        isDimensionAssociationRawObject(record))
      continue;
    if (nativeEvaluationGraphHandles.count(record.handle) != 0 &&
        isEvaluationGraphRawObject(record))
      continue;
    if (nativeBlockRepresentationHandles.count(record.handle) != 0 &&
        isBlockRepresentationDataRawObject(record))
      continue;
    if (nativeSectionHandles.count(record.handle) != 0 &&
        isSectionRawObject(record))
      continue;
    DRW_UnsupportedObject object = rawObjectFromMetadata(record);
    if (!registerRawClass(object, record))
      m_writeFailed = true;
  }
  m_dwgFieldWritePlan.classesAdmitted = !m_writeFailed;
  if (!validateDwgDataStorageAdmissionSummary(
          /*requireClassAdmission=*/true)) {
    m_writeFailed = true;
    RS_DEBUG->print(
        RS_Debug::D_WARNING,
        "RS_FilterDXFRW: DataStorage admission diverged before CLASSES");
  }
  if (m_dwgPostClassesTestHook)
    m_dwgPostClassesTestHook();
  // CLASSES is the next low-level section. A preflight/class admission
  // failure must stop the writer before it serializes any file section.
  if (m_writeFailed)
    m_dwgW->markDwgWriteFailure();
#endif
}

void RS_FilterDXFRW::collectDwgAppIds() {
#ifdef DWGSUPPORT
  if (m_dwgW == nullptr || m_graphic == nullptr)
    return;

  std::set<std::string> emittedNames;
  const auto collectExtData = [this, &emittedNames](const auto &extData,
                                                    bool ofText = false) {
    for (const auto &value : extData) {
      if (value == nullptr || value->code() != 1001 ||
          value->type() != DRW_Variant::STRING || value->content.s == nullptr ||
          value->content.s->empty()) {
        continue;
      }
      const std::string name = *value->content.s;
      // What a text keeps of its block attribute is never written with it
      // (removeInsertAttribSidecar()): no data of the file is under these
      // names, and a drawing opened from the file would hand them on.
      if (ofText && isInsertAttribSidecarMarker(name))
        continue;
      if (!emittedNames.insert(normalizeDwgTableName(name)).second)
        continue;
      DRW_AppId appId;
      appId.name = name;
      if (!m_dwgW->addAppId(&appId))
        m_writeFailed = true;
    }
  };
  const auto collectFromEntity = [&collectExtData](const RS_Entity *entity) {
    if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
        !entity->hasDrwExtData()) {
      return;
    }
    collectExtData(entity->getDrwExtData(),
                   entity->rtti() == RS2::EntityText ||
                       entity->rtti() == RS2::EntityMText);
  };
  const auto collectFromContainer = [&collectFromEntity](
                                        const RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    for (const RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      collectFromEntity(entity);
    }
  };

  collectFromContainer(m_graphic);
  for (unsigned index = 0; index < m_graphic->countBlocks(); ++index)
    collectFromContainer(m_graphic->blockAt(index));

  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  for (const auto &record : metadata.visualStyles()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.suns()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.backgrounds()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.renderSettings()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.sunStudies()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.motionPaths()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.curvePaths()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.pointPaths()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.objectPtrs()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.partialViewingIndexes()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.cameras()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.geoPositionMarkers()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.sectionObjects()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.sections()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.modelerGeometry()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.fields()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.fieldLists()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.dictionaries()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.xrecords()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.groups()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.mlineStyles()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.layouts()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.mleaderStyles()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.materials()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.lightLists()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.tvDeviceProperties()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.blockRepresentationData()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.placeholders()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &project : metadata.vbaProjects())
    collectExtData(project.extData);
  for (const auto &settings : metadata.plotSettings())
    collectExtData(settings.extData);
  for (const auto &record : metadata.vxControls()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.vxTableRecords()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.rasterVariables()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.wipeoutVariables()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.dbColors()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.dimensionAssociations()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.evaluationGraphs()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.scales()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.idBuffers()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.spatialIndexes()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.layerIndexes()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.dictionaryVars()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.dictionariesWithDefault()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.sortEntsTables()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.underlayDefinitions()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.imageDefinitions()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.imageDefinitionReactors()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.pointCloudDefinitions()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.navisworksModelDefinitions()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.pointCloudColorMaps()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.geoData()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  for (const auto &record : metadata.spatialFilters()) {
    if (record.replayState ==
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
      collectExtData(record.extData);
    }
  }
  if (m_dwgW->getVersion() <= DRW::AC1021) {
    for (const auto &record : metadata.tables()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.nativeTableStyle) {
        collectExtData(record.nativeTableStyle->extData);
      }
    }
  }
#endif
}

std::vector<std::string> RS_FilterDXFRW::dxfXDataApplications() {
  std::vector<std::string> names;
  std::set<std::string> seen;
  const auto addName = [&names, &seen](const std::string &name) {
    if (!name.empty() && seen.insert(normalizeDwgTableName(name)).second)
      names.push_back(name);
  };
  const auto addFrom = [&addName](const auto &extData, bool ofText = false,
                                  bool ofSpline = false) {
    for (const auto &value : extData) {
      const DRW_Variant *tag = nullptr;
      if constexpr (std::is_pointer_v<std::decay_t<decltype(value)>>)
        tag = value;
      else if constexpr (std::is_same_v<std::decay_t<decltype(value)>,
                                        DRW_Variant>)
        tag = &value;
      else
        tag = value.get();
      std::string name;
      if (readXDataMarker(tag, name) != XDataReadResult::Valid)
        continue;
      // What a text keeps of its block attribute is never written with it
      // (removeInsertAttribSidecar()).
      if (ofText && isInsertAttribSidecarMarker(name))
        continue;
      if (ofSpline && isSplineRawNetAppId(tag))
        continue;
      addName(name);
    }
  };
  const auto &metadata = m_graphic->dwgAdvancedMetadata();

  // Table records keep the XDATA of the records they were read from; a
  // dimension style also has XDATA of its own (prepareDRWDimStyleExtData()).
  for (const auto &entry : metadata.lineTypeTableEntries())
    addFrom(entry.second.extData);
  const RS_LayerList *layers = m_graphic->getLayerList();
  for (unsigned i = 0; i < layers->count(); ++i) {
    if (const auto *source = metadata.findLayerTableEntryByName(
            layers->at(i)->getName().toUtf8().toStdString()))
      addFrom(source->extData);
  }
  for (const auto &entry : metadata.textStyleTableEntries())
    addFrom(entry.second.extData);
  for (const auto &entry : metadata.textStyles()) {
    if (entry.second.name.empty() && (entry.second.flags & 1) != 0)
      addFrom(entry.second.extData);
  }
  for (const auto &entry : metadata.vportTableEntries())
    addFrom(entry.second.extData);
  forEachReplayedRecordExtData(addFrom, metadata.views(),
                               metadata.ucsRecords(), metadata.vports());
  for (const auto &entry : metadata.appIdTableEntries())
    addFrom(entry.second.extData);
  for (const LC_DimStyle *style :
       *m_graphic->getDimStyleList()->getStylesList()) {
    DRW_Dimstyle written;
    prepareDRWDimStyle(written, style);
    addFrom(written.extData);
    if (const auto *source =
            metadata.findDimStyleTableEntryByName(written.name))
      addFrom(source->extData);
  }

  // The entities of the model space and of the blocks. What a dimension
  // draws, and in R12 a hatch, is written as an anonymous block
  // (prepareBlocks()).
  const bool hatchBlocks = m_version == 1009;
  const auto addFromEntities = [&addFrom, &addName, hatchBlocks](
                                   const auto &self,
                                   const RS_EntityContainer &container,
                                   bool nested) -> void {
    for (const RS_Entity *entity :
         lc::LC_ContainerTraverser{container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted))
        continue;
      const auto *spline = dynamic_cast<const RS_Spline *>(entity);
      if (entity->hasDrwExtData())
        addFrom(entity->getDrwExtData(), RS2::isTextEntity(entity->rtti()),
                spline != nullptr);
      if (!hatchBlocks && spline != nullptr &&
          splineNeedsRawNetMarker(*spline))
        addName(kSplineRawNetAppId);
      if (RS2::isTextEntity(entity->rtti())) {
        if (const auto attribute = extractInsertAttribSidecar(entity))
          addFrom(attribute->mtext.xdata);
      }
      if (!nested && (RS2::isDimensionalEntity(entity->rtti()) ||
                      (hatchBlocks && entity->rtti() == RS2::EntityHatch)))
        self(self, *static_cast<const RS_EntityContainer *>(entity), true);
    }
  };
  addFromEntities(addFromEntities, *m_graphic, false);
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    const RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted())
      addFromEntities(addFromEntities, *block, false);
  }

  // The objects, and the entities only the metadata holds.
  forEachReplayedRecordExtData(
      addFrom, metadata.visualStyles(), metadata.shapes(), metadata.suns(),
      metadata.backgrounds(), metadata.renderSettings(),
      metadata.sunStudies(), metadata.motionPaths(), metadata.curvePaths(),
      metadata.pointPaths(), metadata.objectPtrs(),
      metadata.partialViewingIndexes(), metadata.cameras(),
      metadata.geoPositionMarkers(), metadata.sectionObjects(),
      metadata.sections(), metadata.modelerGeometry(), metadata.fields(),
      metadata.fieldLists(), metadata.xrecords(),
      metadata.groups(), metadata.mlineStyles(), metadata.layouts(),
      metadata.mleaderStyles(), metadata.materials(), metadata.lightLists(),
      metadata.tvDeviceProperties(), metadata.blockRepresentationData(),
      metadata.placeholders(), metadata.vxControls(),
      metadata.vxTableRecords(), metadata.rasterVariables(),
      metadata.wipeoutVariables(), metadata.dbColors(),
      metadata.dimensionAssociations(), metadata.evaluationGraphs(),
      metadata.scales(), metadata.idBuffers(), metadata.spatialIndexes(),
      metadata.layerIndexes(), metadata.dictionaryVars(),
      metadata.sortEntsTables(),
      metadata.underlayDefinitions(), metadata.imageDefinitions(),
      metadata.imageDefinitionReactors(), metadata.pointCloudDefinitions(),
      metadata.navisworksModelDefinitions(), metadata.pointCloudColorMaps(),
      metadata.geoData(), metadata.spatialFilters());
  const auto addFromDictionaries = [this, &addFrom](const auto &records) {
    for (const auto &record : records) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          m_dxfSuppressedObjectHandles.count(record.handle) == 0)
        addFrom(record.extData);
    }
  };
  addFromDictionaries(metadata.dictionaries());
  addFromDictionaries(metadata.dictionariesWithDefault());
  for (const auto &record : metadata.vbaProjects())
    addFrom(record.extData);
  for (const auto &settings : metadata.plotSettings())
    addFrom(settings.extData);
  for (const auto &record : metadata.tables()) {
    if (record.nativeTableStyle)
      addFrom(record.nativeTableStyle->extData);
  }
  // Records read from a DXF go out as they came in, XDATA and all.
  for (const auto &record : metadata.rawDxfObjects()) {
    if (replaysInDxfExport(record.m_version) &&
        m_dxfSuppressedObjectHandles.count(record.handle) == 0)
      addFrom(record.groups);
  }
  for (const auto &record : metadata.rawDxfEntities()) {
    if (replaysInDxfExport(record.m_version))
      addFrom(record.groups);
  }
  for (const auto &section : metadata.rawDxfSections()) {
    if (replaysInDxfExport(section.m_version))
      addFrom(section.m_groups);
  }
  return names;
}

void RS_FilterDXFRW::writeAppId() {
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  std::set<std::string> emittedNames;
  const auto emitAppId = [this, &emittedNames](DRW_AppId appId) {
    const std::string normalizedName = normalizeDwgTableName(appId.name);
    if (!emittedNames.insert(normalizedName).second)
      return;
    if (m_dwgW != nullptr && hasDxfTableAppDataUnsupportedByDwg(appId)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot convert DXF APPID "
                      "application data to DWG");
      m_writeFailed = true;
      return;
    }
    if (m_dwgW != nullptr) {
      const std::uint32_t sourceHandle = appId.handle;
      if (!m_dwgW->addAppId(&appId) ||
          !stageDwgTableRecordIdentity(DwgWriteSourceKind::TableRecord,
                                       sourceHandle, appId.handle))
        m_writeFailed = true;
    } else {
      noteDxfWrite(m_dxfW->writeAppId(&appId));
    }
  };
  const auto emitRequired = [&metadata, &emitAppId](const std::string &name) {
    if (const auto *source = metadata.findAppIdTableEntryByName(name)) {
      emitAppId(*source);
      return;
    }
    DRW_AppId appId;
    appId.name = name;
    emitAppId(std::move(appId));
  };

  if (const auto *acad = metadata.findAppIdTableEntryByName("ACAD")) {
    if (!acad->appData.empty() || !acad->reactorHandles.empty() ||
        acad->xDictHandle != 0 || !acad->extData.empty()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot preserve application "
                      "data on the codec-owned ACAD APPID");
      m_writeFailed = true;
    }
  }

  emitRequired("LibreCad");
  emitRequired("ACAD_DSTYLE_DIMTALN");
  emitRequired("ACAD_DSTYLE_DIMJAG_POSITION");
  emitRequired("ACAD_DSTYLE_DIMJAG");
  for (const auto &entry : metadata.appIdTableEntries()) {
    if (normalizeDwgTableName(entry.first) != "ACAD")
      emitAppId(entry.second);
  }

  if (m_dxfW == nullptr) {
    for (const auto &record : metadata.shapes()) {
      for (const auto &tag : record.extData) {
        std::string name;
        if (readXDataMarker(tag.get(), name) == XDataReadResult::Valid &&
            !name.empty() && normalizeDwgTableName(name) != "ACAD")
          emitRequired(name);
      }
    }
    // Reuse the same collector for new foreign application groups on entities.
    // EED lookup cannot register an APPID after the table phase has completed.
    for (const std::string &name : dxfXDataApplications())
      emitRequired(name);
    return;
  }

  // TABLES precedes BLOCKS/ENTITIES/OBJECTS. Reuse imported APPID records
  // so flags, application data and source-handle remapping are preserved.
  emitRequired("ACAD"); // The codec owns this record and maps it to handle 12.
  for (const std::string &name : dxfXDataApplications())
    emitRequired(name);
}
