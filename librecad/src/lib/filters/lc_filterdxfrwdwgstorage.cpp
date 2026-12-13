/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's replay of DWG data-storage (OBJECTS) records: identity, plans, preflight and receipts.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

#ifdef DWGSUPPORT

namespace {

std::string normalizeDwgDataStorageHandleKey(std::string value) {
  value.erase(
      std::remove_if(value.begin(), value.end(),
                     [](unsigned char c) { return std::isspace(c) != 0; }),
      value.end());
  if (value.size() >= 2 && value[0] == '0' &&
      (value[1] == 'x' || value[1] == 'X')) {
    value.erase(0, 2);
  }
  for (char &c : value)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  const std::size_t firstNonZero = value.find_first_not_of('0');
  if (firstNonZero == std::string::npos)
    return "0";
  value.erase(0, firstNonZero);
  return value;
}

std::string dwgDataStorageNumericHandleKey(std::uint64_t handle) {
  std::ostringstream stream;
  stream << std::uppercase << std::hex << handle;
  return normalizeDwgDataStorageHandleKey(stream.str());
}

bool validateDwgMLeaderStylePayload(
    const LC_DwgAdvancedMetadata::MLeaderStyleRecord &record,
    DRW::Version version, std::uint32_t &payloadBitEstimate) {
  payloadBitEstimate = 0;
  DRW_MLeaderStyle style = mleaderStyleFromMetadata(record);
  if (style.extData.size() != record.extData.size() ||
      hasDxfTableAppDataUnsupportedByDwg(style) ||
      !style.validateDwgPayload(version)) {
    return false;
  }

  dwgBufferW body;
  dwgBufferW strings;
  dwgBufferW handles;
  if (!style.encodeDwg(version, &body, &strings, &handles))
    return false;

  std::uint64_t payloadBytes = 0;
  for (const dwgBufferW *buffer : {&body, &strings, &handles}) {
    const std::uint64_t size = static_cast<std::uint64_t>(buffer->size());
    if (payloadBytes > std::numeric_limits<std::uint64_t>::max() - size)
      return false;
    payloadBytes += size;
  }
  if (payloadBytes > std::numeric_limits<std::uint32_t>::max() / 8u)
    return false;
  payloadBitEstimate = static_cast<std::uint32_t>(payloadBytes * 8u);
  return true;
}

} // namespace

RS_FilterDXFRW::DwgDataStorageSourceRowKey
RS_FilterDXFRW::makeDwgDataStorageSourceRowKey(const std::string &sectionName,
                                               DRW::Version version,
                                               std::size_t rawSectionIndex,
                                               std::size_t recordIndex) {
  DwgDataStorageSourceRowKey key;
  key.sectionName = normalizeDwgTableName(sectionName);
  key.version = version;
  key.rawSectionIndex = rawSectionIndex;
  key.recordIndex = recordIndex;
  return key;
}

RS_FilterDXFRW::DwgDataStorageIdentityResult
RS_FilterDXFRW::resolveDwgDataStorageIdentity(
    std::uint32_t ownerHandle, std::uint64_t storageHandle,
    bool hasStorageHandle, const std::string &storageHandleKey,
    bool hasStorageHandleKey, std::size_t rawSectionIndex,
    std::size_t recordIndex) {
  DwgDataStorageIdentityResult result;
  result.rawSectionIndex = rawSectionIndex;
  result.recordIndex = recordIndex;
  result.numericHandle = storageHandle;
  result.hasNumericHandle = hasStorageHandle && storageHandle != 0;
  result.handleKey = hasStorageHandleKey
                         ? normalizeDwgDataStorageHandleKey(storageHandleKey)
                         : std::string{};
  result.hasHandleKey = hasStorageHandleKey && !result.handleKey.empty();

  if (!result.hasNumericHandle && !result.hasHandleKey) {
    result.status = DwgDataStorageIdentityStatus::Missing;
    result.matchesOwnerBySourceValue = true;
    return result;
  }

  const std::string ownerKey = dwgDataStorageNumericHandleKey(ownerHandle);
  const std::string numericKey =
      result.hasNumericHandle
          ? dwgDataStorageNumericHandleKey(result.numericHandle)
          : std::string{};
  if (result.hasNumericHandle && result.hasHandleKey &&
      numericKey != result.handleKey) {
    result.status = DwgDataStorageIdentityStatus::Conflict;
    return result;
  }

  const bool numericMatches = result.hasNumericHandle && ownerHandle != 0 &&
                              result.numericHandle == ownerHandle;
  const bool keyMatches =
      result.hasHandleKey && ownerHandle != 0 && result.handleKey == ownerKey;
  if ((result.hasNumericHandle && !numericMatches) ||
      (result.hasHandleKey && !keyMatches)) {
    result.status = DwgDataStorageIdentityStatus::OwnerMismatch;
    return result;
  }

  if (result.hasNumericHandle && result.hasHandleKey)
    result.status = DwgDataStorageIdentityStatus::Consistent;
  else if (result.hasNumericHandle)
    result.status = DwgDataStorageIdentityStatus::NumericOnly;
  else
    result.status = DwgDataStorageIdentityStatus::LexicalOnly;
  result.matchesOwnerBySourceValue = true;
  return result;
}

std::vector<RS_FilterDXFRW::DwgDataStorageCarrier>
RS_FilterDXFRW::collectDwgDataStorageCarriers() const {
  std::vector<DwgDataStorageCarrier> result;
  if (m_graphic == nullptr)
    return result;

  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const std::string sectionName =
      normalizeDwgTableName(DRW_DataStorageSection{}.m_name);
  using Descriptor = DwgDataStorageWriterDescriptor;
  const auto descriptor =
      [](const char *family, const char *className, const char *recordName,
         DRW::Version minVersion, DRW::Version maxVersion = DRW::UNKNOWNV,
         std::uint16_t classNumber = 0, bool supportsDataStorage = true) {
        Descriptor result;
        result.family = family;
        result.className = className;
        result.recordName = recordName;
        result.classNumber = classNumber;
        result.minVersion = minVersion;
        result.maxVersion = maxVersion;
        result.supportsDataStorage = supportsDataStorage;
        result.binding =
            findDwgDataStorageWriterBinding(family, className, recordName);
        // The strings above identify an intentionally unbound policy entry or
        // select an executable low-level capability. Once bound, copy all
        // wire identity and version fields from the authoritative table so a
        // carrier cannot advertise metadata that its writer does not implement.
        DwgDataStorageWriterCapability capability;
        if (result.binding != DwgDataStorageWriterBinding::None &&
            getDwgDataStorageWriterCapability(result.binding, capability)) {
          result.family = capability.family;
          result.className = capability.className;
          result.recordName = capability.recordName;
          result.classNumber = capability.classNumber;
          result.minVersion = capability.minVersion;
          result.maxVersion = capability.maxVersion;
          result.supportsDataStorage =
              supportsDataStorage && capability.acceptsPresenceBit;
          result.phase = capability.phase == DwgDataStorageWriterPhase::Section
                             ? DwgDataStorageCarrier::EmissionPhase::Section
                             : DwgDataStorageCarrier::EmissionPhase::Objects;
        }
        return result;
      };
  const auto descriptorForBinding = [](DwgDataStorageWriterBinding binding) {
    Descriptor result;
    DwgDataStorageWriterCapability capability;
    if (binding == DwgDataStorageWriterBinding::None ||
        !getDwgDataStorageWriterCapability(binding, capability))
      return result;
    result.family = capability.family;
    result.className = capability.className;
    result.recordName = capability.recordName;
    result.classNumber = capability.classNumber;
    result.minVersion = capability.minVersion;
    result.maxVersion = capability.maxVersion;
    result.supportsDataStorage = capability.acceptsPresenceBit;
    result.binding = binding;
    result.phase = capability.phase == DwgDataStorageWriterPhase::Section
                       ? DwgDataStorageCarrier::EmissionPhase::Section
                       : DwgDataStorageCarrier::EmissionPhase::Objects;
    return result;
  };
  const auto appendTyped = [&result, &sectionName](const auto &records,
                                                   const Descriptor &writer) {
    for (const auto &record : records) {
      if (!record.hasDsData)
        continue;
      DwgDataStorageCarrier carrier;
      carrier.kind = DwgDataStorageCarrier::Kind::Typed;
      carrier.binding = writer.binding;
      carrier.phase = writer.phase;
      carrier.capability =
          writer.supportsDataStorage &&
                  writer.binding != DwgDataStorageWriterBinding::None
              ? DwgDataStorageCarrier::WriterCapability::Typed
              : DwgDataStorageCarrier::WriterCapability::None;
      carrier.capabilityMinVersion = writer.minVersion;
      carrier.capabilityMaxVersion = writer.maxVersion;
      carrier.sectionName = sectionName;
      carrier.writerFamily = writer.family;
      carrier.className = writer.className;
      carrier.recordName = writer.recordName;
      carrier.classNumber = writer.classNumber;
      carrier.ownerHandle = record.handle;
      carrier.storageHandle = record.handle;
      carrier.hasStorageHandle = true;
      carrier.replayAllowed =
          record.replayState ==
          LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
      result.push_back(std::move(carrier));
    }
  };
  const auto appendTypedByDescriptor = [&result, &sectionName](
                                           const auto &record,
                                           const Descriptor &writer) {
    DwgDataStorageCarrier carrier;
    carrier.kind = DwgDataStorageCarrier::Kind::Typed;
    carrier.binding = writer.binding;
    carrier.phase = writer.phase;
    carrier.capability =
        writer.supportsDataStorage &&
                writer.binding != DwgDataStorageWriterBinding::None
            ? DwgDataStorageCarrier::WriterCapability::Typed
            : DwgDataStorageCarrier::WriterCapability::None;
    carrier.capabilityMinVersion = writer.minVersion;
    carrier.capabilityMaxVersion = writer.maxVersion;
    carrier.sectionName = sectionName;
    carrier.writerFamily = writer.family == nullptr ? "" : writer.family;
    carrier.className = writer.className == nullptr ? "" : writer.className;
    carrier.recordName = writer.recordName == nullptr ? "" : writer.recordName;
    carrier.classNumber = writer.classNumber;
    carrier.ownerHandle = record.handle;
    carrier.storageHandle = record.handle;
    carrier.hasStorageHandle = true;
    carrier.replayAllowed = record.replayState ==
                            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
    result.push_back(std::move(carrier));
  };
  const auto appendTypedWith =
      [&appendTypedByDescriptor](const auto &records,
                                 const auto &descriptorFor) {
        for (const auto &record : records) {
          if (!record.hasDsData)
            continue;
          appendTypedByDescriptor(record, descriptorFor(record));
        }
      };

  const auto underlayDescriptor = [&descriptor,
                                   &descriptorForBinding](const auto &record) {
    switch (static_cast<DRW_UnderlayDefinition::Kind>(record.kind)) {
    case DRW_UnderlayDefinition::PDF:
      return descriptorForBinding(DwgDataStorageWriterBinding::UnderlayPdf);
    case DRW_UnderlayDefinition::DGN:
      return descriptorForBinding(DwgDataStorageWriterBinding::UnderlayDgn);
    case DRW_UnderlayDefinition::DWF:
      return descriptorForBinding(DwgDataStorageWriterBinding::UnderlayDwf);
    default:
      return descriptor("", "", "", DRW::UNKNOWNV);
    }
  };
  const auto pointCloudDescriptor =
      [&descriptor, &descriptorForBinding](const auto &record) {
        switch (static_cast<DRW_PointCloudDef::Kind>(record.kind)) {
        case DRW_PointCloudDef::Definition:
          return descriptorForBinding(
              DwgDataStorageWriterBinding::PointCloudDefinition);
        case DRW_PointCloudDef::DefinitionEx:
          return descriptorForBinding(
              DwgDataStorageWriterBinding::PointCloudDefinitionEx);
        case DRW_PointCloudDef::Reactor:
          return descriptorForBinding(
              DwgDataStorageWriterBinding::PointCloudDefinitionReactor);
        case DRW_PointCloudDef::ReactorEx:
          return descriptorForBinding(
              DwgDataStorageWriterBinding::PointCloudDefinitionReactorEx);
        default:
          return descriptor("", "", "", DRW::UNKNOWNV);
        }
      };
  const auto backgroundDescriptor = [&descriptor](const auto &record) {
    switch (static_cast<DRW_Background::Kind>(record.kind)) {
    case DRW_Background::Skylight:
      return descriptor("BACKGROUND", "AcDbSkyBackground", "SKYLIGHTBACKGROUND",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumSkylight, false);
    case DRW_Background::Solid:
      return descriptor("BACKGROUND", "AcDbSolidBackground", "SOLIDBACKGROUND",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumSolid, false);
    case DRW_Background::Gradient:
      return descriptor("BACKGROUND", "AcDbGradientBackground",
                        "GRADIENTBACKGROUND", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumGradient, false);
    case DRW_Background::GroundPlane:
      return descriptor("BACKGROUND", "AcDbGroundPlaneBackground",
                        "GROUNDPLANEBACKGROUND", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumGroundPlane, false);
    case DRW_Background::Image:
      return descriptor("BACKGROUND", "AcDbImageBackground", "IMAGEBACKGROUND",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumImage, false);
    case DRW_Background::Ibl:
      return descriptor("BACKGROUND", "AcDbIBLBackground", "IBLBACKGROUND",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_Background::kDwgClassNumIbl, false);
    default:
      return descriptor("", "", "", DRW::UNKNOWNV);
    }
  };
  const auto renderSettingsDescriptor = [&descriptor](const auto &record) {
    switch (static_cast<DRW_RenderSettings::Kind>(record.kind)) {
    case DRW_RenderSettings::Settings:
      return descriptor("RENDERSETTINGS", "AcDbRenderSettings",
                        "RENDERSETTINGS", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumSettings, false);
    case DRW_RenderSettings::Global:
      return descriptor("RENDERSETTINGS", "AcDbRenderGlobal", "RENDERGLOBAL",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumGlobal, false);
    case DRW_RenderSettings::Environment:
      return descriptor("RENDERSETTINGS", "AcDbRenderEnvironment",
                        "RENDERENVIRONMENT", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumEnvironment, false);
    case DRW_RenderSettings::Entry:
      return descriptor("RENDERSETTINGS", "AcDbRenderEntry", "RENDERENTRY",
                        DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumEntry, false);
    case DRW_RenderSettings::RapidRT:
      return descriptor("RENDERSETTINGS", "AcDbRapidRTRenderSettings",
                        "RAPIDRTRENDERSETTINGS", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumRapidRT, false);
    case DRW_RenderSettings::MentalRay:
      return descriptor("RENDERSETTINGS", "AcDbMentalRayRenderSettings",
                        "MENTALRAYRENDERSETTINGS", DRW::AC1015, DRW::UNKNOWNV,
                        DRW_RenderSettings::kDwgClassNumMentalRay, false);
    default:
      return descriptor("", "", "", DRW::UNKNOWNV);
    }
  };
  const auto sectionDescriptor = [&descriptor](const auto &record) {
    switch (static_cast<DRW_Section::Kind>(record.kind)) {
    case DRW_Section::Manager:
      return descriptor("SECTION", "AcDbSectionManager", "SECTION_MANAGER",
                        DRW::AC1021, DRW::UNKNOWNV,
                        DRW_Section::kDwgClassNumManager, false);
    case DRW_Section::Settings:
      return descriptor("SECTION", "AcDbSectionSettings", "SECTION_SETTINGS",
                        DRW::AC1021, DRW::UNKNOWNV,
                        DRW_Section::kDwgClassNumSettings, false);
    default:
      return descriptor("", "", "", DRW::UNKNOWNV);
    }
  };

  // Keep this list in lockstep with the typed registrations and OBJECTS
  // dispatch below. Image definitions, image reactors, and viewport entity
  // headers are emitted through other writer phases and have no independent
  // DataStorage object receipt here.
  appendTypedWith(metadata.underlayDefinitions(), underlayDescriptor);
  appendTypedWith(metadata.pointCloudDefinitions(), pointCloudDescriptor);
  appendTyped(metadata.navisworksModelDefinitions(),
              descriptorForBinding(
                  DwgDataStorageWriterBinding::NavisworksModelDefinition));
  appendTyped(
      metadata.pointCloudColorMaps(),
      descriptorForBinding(DwgDataStorageWriterBinding::PointCloudColorMap));
  appendTyped(
      metadata.rasterVariables(),
      descriptorForBinding(DwgDataStorageWriterBinding::RasterVariables));
  appendTyped(metadata.vxControls(),
              descriptorForBinding(DwgDataStorageWriterBinding::VxControl));
  appendTyped(metadata.vxTableRecords(),
              descriptorForBinding(DwgDataStorageWriterBinding::VxTableRecord));
  appendTyped(metadata.visualStyles(),
              descriptor("VISUALSTYLE", "AcDbVisualStyle", "VISUALSTYLE",
                         DRW::AC1015, DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.lightLists(),
              descriptorForBinding(DwgDataStorageWriterBinding::LightList));
  appendTyped(
      metadata.tvDeviceProperties(),
      descriptorForBinding(DwgDataStorageWriterBinding::TvDeviceProperties));
  appendTyped(metadata.suns(), descriptor("SUN", "AcDbSun", "SUN", DRW::AC1021,
                                          DRW::UNKNOWNV, 0, false));
  appendTypedWith(metadata.backgrounds(), backgroundDescriptor);
  appendTyped(metadata.materials(),
              descriptorForBinding(DwgDataStorageWriterBinding::Material));
  appendTypedWith(metadata.renderSettings(), renderSettingsDescriptor);
  appendTyped(metadata.sunStudies(),
              descriptor("SUNSTUDY", "AcDbSunStudy", "SUNSTUDY", DRW::AC1015,
                         DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.motionPaths(),
              descriptor("MOTIONPATH", "AcDbMotionPath", "MOTIONPATH",
                         DRW::AC1015, DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.curvePaths(),
              descriptor("CURVEPATH", "AcDbCurvePath", "CURVEPATH", DRW::AC1015,
                         DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.pointPaths(),
              descriptor("POINTPATH", "AcDbPointPath", "POINTPATH", DRW::AC1015,
                         DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.objectPtrs(),
              descriptor("OBJECT_PTR", "AcDbObjectPtr", "OBJECT_PTR",
                         DRW::AC1015, DRW::UNKNOWNV, 0, false));
  appendTyped(metadata.partialViewingIndexes(),
              descriptor("PARTIAL_VIEWING_INDEX", "AcDbPartialViewingIndex",
                         "PARTIAL_VIEWING_INDEX", DRW::AC1015, DRW::UNKNOWNV, 0,
                         false));
  appendTyped(metadata.dbColors(),
              descriptorForBinding(DwgDataStorageWriterBinding::DbColor));
  appendTyped(
      metadata.dimensionAssociations(),
      descriptorForBinding(DwgDataStorageWriterBinding::DimensionAssociation));
  appendTyped(
      metadata.evaluationGraphs(),
      descriptorForBinding(DwgDataStorageWriterBinding::EvaluationGraph));
  appendTyped(metadata.blockRepresentationData(),
              descriptor("BLOCKREPRESENTATIONDATA", "",
                         "BLOCKREPRESENTATIONDATA", DRW::AC1015, DRW::UNKNOWNV,
                         0, false));
  appendTypedWith(metadata.sections(), sectionDescriptor);
  appendTyped(metadata.mleaderStyles(),
              descriptorForBinding(DwgDataStorageWriterBinding::MLeaderStyle));
  appendTyped(metadata.groups(),
              descriptorForBinding(DwgDataStorageWriterBinding::Group));
  appendTyped(metadata.spatialFilters(),
              descriptorForBinding(DwgDataStorageWriterBinding::SpatialFilter));
  appendTyped(metadata.geoData(),
              descriptorForBinding(DwgDataStorageWriterBinding::GeoData));
  appendTyped(
      metadata.placeholders(),
      descriptorForBinding(DwgDataStorageWriterBinding::AcDbPlaceholder));
  appendTyped(metadata.dictionaries(),
              descriptorForBinding(DwgDataStorageWriterBinding::Dictionary));
  appendTyped(metadata.xrecords(),
              descriptorForBinding(DwgDataStorageWriterBinding::XRecord));
  appendTyped(metadata.layouts(),
              descriptorForBinding(DwgDataStorageWriterBinding::Layout));
  appendTyped(metadata.scales(),
              descriptorForBinding(DwgDataStorageWriterBinding::Scale));
  appendTyped(metadata.mlineStyles(),
              descriptorForBinding(DwgDataStorageWriterBinding::MLineStyle));
  appendTyped(
      metadata.wipeoutVariables(),
      descriptorForBinding(DwgDataStorageWriterBinding::WipeoutVariables));
  appendTyped(metadata.idBuffers(),
              descriptorForBinding(DwgDataStorageWriterBinding::IDBuffer));
  appendTyped(metadata.layerIndexes(),
              descriptorForBinding(DwgDataStorageWriterBinding::LayerIndex));
  appendTyped(metadata.spatialIndexes(),
              descriptorForBinding(DwgDataStorageWriterBinding::SpatialIndex));
  appendTyped(metadata.dictionaryVars(),
              descriptorForBinding(DwgDataStorageWriterBinding::DictionaryVar));
  appendTyped(
      metadata.dictionariesWithDefault(),
      descriptorForBinding(DwgDataStorageWriterBinding::DictionaryWithDefault));
  appendTyped(metadata.sortEntsTables(),
              descriptorForBinding(DwgDataStorageWriterBinding::SortEntsTable));
  appendTyped(metadata.fieldLists(),
              descriptorForBinding(DwgDataStorageWriterBinding::FieldList));
  appendTyped(metadata.fields(),
              descriptorForBinding(DwgDataStorageWriterBinding::Field));
  // Only TABLESTYLE has a typed writer in this metadata collection. Other
  // table records use their own native/raw paths and must not become a
  // false DataStorage carrier here.
  for (const auto &record : metadata.tables()) {
    if (!record.hasDsData || !record.nativeTableStyle)
      continue;
    DwgDataStorageCarrier carrier;
    const Descriptor writer =
        descriptorForBinding(DwgDataStorageWriterBinding::TableStyle);
    carrier.kind = DwgDataStorageCarrier::Kind::Typed;
    carrier.binding = writer.binding;
    carrier.phase = writer.phase;
    carrier.capability = writer.supportsDataStorage
                             ? DwgDataStorageCarrier::WriterCapability::Typed
                             : DwgDataStorageCarrier::WriterCapability::None;
    carrier.capabilityMinVersion = writer.minVersion;
    carrier.capabilityMaxVersion = writer.maxVersion;
    carrier.sectionName = sectionName;
    carrier.writerFamily = writer.family;
    carrier.className = writer.className;
    carrier.recordName = writer.recordName;
    carrier.classNumber = writer.classNumber;
    carrier.ownerHandle = record.handle;
    carrier.storageHandle = record.handle;
    carrier.hasStorageHandle = true;
    carrier.replayAllowed = record.replayState ==
                            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
    result.push_back(std::move(carrier));
  }

  for (std::size_t index = 0; index < metadata.rawObjects().size(); ++index) {
    const auto &record = metadata.rawObjects()[index];
    if (!record.hasDataStorage)
      continue;
    DwgDataStorageCarrier carrier;
    carrier.kind = DwgDataStorageCarrier::Kind::Raw;
    carrier.binding = DwgDataStorageWriterBinding::None;
    carrier.phase = DwgDataStorageCarrier::EmissionPhase::Objects;
    carrier.capability = DwgDataStorageCarrier::WriterCapability::Raw;
    carrier.sectionName = sectionName;
    carrier.writerFamily =
        record.recordName.empty() ? "RAW_OBJECT" : record.recordName;
    carrier.className = record.className;
    carrier.recordName = record.recordName;
    const bool validCustomClassOrdinal =
        !record.isCustomClass ||
        (record.objectType >= 500 &&
         static_cast<std::uint64_t>(record.objectType) <=
             std::numeric_limits<std::uint16_t>::max());
    carrier.classNumber = validCustomClassOrdinal && record.isCustomClass
                              ? static_cast<std::uint16_t>(record.objectType)
                              : 0;
    carrier.ownerHandle = record.handle;
    carrier.storageHandle = record.handle;
    carrier.hasStorageHandle = true;
    carrier.replayAllowed = record.replayState ==
                            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
    carrier.rawObjectIndex = index;
    result.push_back(std::move(carrier));
  }
  return result;
}

bool RS_FilterDXFRW::prepareDwgDataStorageReplayPlan(DRW::Version version) {
  m_dwgDataStorageReplayPlan = {};
  m_dwgDataStorageAdmissionSummary = {};
  m_dwgDataStorageSectionReceipts.clear();
  m_dwgDataStorageCommittedKinds.clear();
  m_dwgDataStorageCommitReceipts.clear();
  if (m_nextDwgDataStorageReplayGeneration == 0 ||
      m_nextDwgDataStorageReplayGeneration ==
          std::numeric_limits<std::uint64_t>::max()) {
    return false;
  }
  m_dwgDataStorageReplayPlan.generation =
      m_nextDwgDataStorageReplayGeneration++;
  m_dwgDataStorageReplayPlan.version = version;
  if (m_graphic == nullptr)
    return false;

  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const std::string canonicalName =
      normalizeDwgTableName(DRW_DataStorageSection{}.m_name);
  const auto writerCapabilityMatches =
      [](const DwgDataStorageCarrier &carrier) {
        if (carrier.kind != DwgDataStorageCarrier::Kind::Typed)
          return true;
        DwgDataStorageWriterCapability capability;
        if (!getDwgDataStorageWriterCapability(carrier.binding, capability) ||
            !capability.acceptsPresenceBit ||
            capability.requiresClass != !carrier.className.empty() ||
            carrier.writerFamily != capability.family ||
            carrier.className != capability.className ||
            carrier.recordName != capability.recordName ||
            (carrier.classNumber != 0 && capability.classNumber != 0 &&
             carrier.classNumber != capability.classNumber)) {
          return false;
        }
        const bool phaseMatches =
            (carrier.phase == DwgDataStorageCarrier::EmissionPhase::Objects &&
             capability.phase == DwgDataStorageWriterPhase::Objects) ||
            (carrier.phase == DwgDataStorageCarrier::EmissionPhase::Section &&
             capability.phase == DwgDataStorageWriterPhase::Section);
        return phaseMatches &&
               carrier.capabilityMinVersion == capability.minVersion &&
               carrier.capabilityMaxVersion == capability.maxVersion;
      };
  const auto carrierCapabilityAvailable =
      [version,
       &writerCapabilityMatches](const DwgDataStorageCarrier &carrier) {
        if (carrier.capability ==
                DwgDataStorageCarrier::WriterCapability::None ||
            carrier.phase != DwgDataStorageCarrier::EmissionPhase::Objects)
          return false;
        if (!writerCapabilityMatches(carrier))
          return false;
        // dwgRW receives its target version only when write() begins. At this
        // stage, use the explicit target version and immutable capability
        // table; validate the live writer capability during write preflight.
        if (carrier.capabilityMinVersion != DRW::UNKNOWNV &&
            version < carrier.capabilityMinVersion)
          return false;
        if (carrier.capabilityMaxVersion != DRW::UNKNOWNV &&
            version > carrier.capabilityMaxVersion)
          return false;
        return true;
      };
  const auto resolveCarrierIdentity =
      [&](const DwgDataStorageCarrier &carrier, std::size_t rawSectionIndex,
          std::size_t recordIndex, std::uint64_t numericHandle,
          const std::string &handleKey) {
        const std::uint64_t identityHandle =
            carrier.hasStorageHandle ? carrier.storageHandle : numericHandle;
        const std::string &identityKey =
            carrier.hasStorageHandleKey ? carrier.storageHandleKey : handleKey;
        return resolveDwgDataStorageIdentity(
            carrier.ownerHandle, identityHandle,
            carrier.hasStorageHandle || numericHandle != 0, identityKey,
            carrier.hasStorageHandleKey || !handleKey.empty(), rawSectionIndex,
            recordIndex);
      };

  m_dwgDataStorageReplayPlan.carriers = collectDwgDataStorageCarriers();
  const std::size_t invalidIndex = std::numeric_limits<std::size_t>::max();
  for (const auto &carrier : m_dwgDataStorageReplayPlan.carriers) {
    if (carrier.kind == DwgDataStorageCarrier::Kind::Raw) {
      if (carrier.rawObjectIndex >= metadata.rawObjects().size()) {
        m_dwgDataStorageReplayPlan.valid = false;
        continue;
      }
      const auto &raw = metadata.rawObjects()[carrier.rawObjectIndex];
      if (raw.isCustomClass &&
          (raw.objectType < 500 ||
           static_cast<std::uint64_t>(raw.objectType) >
               std::numeric_limits<std::uint16_t>::max())) {
        m_dwgDataStorageReplayPlan.valid = false;
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: DataStorage raw class ordinal %d for "
                        "handle 0x%X is outside the DWG 16-bit domain",
                        raw.objectType, raw.handle);
      }
    }
    const bool unavailableTyped =
        carrier.kind == DwgDataStorageCarrier::Kind::Typed &&
        carrier.capability == DwgDataStorageCarrier::WriterCapability::None;
    const bool kindMatchesCapability =
        unavailableTyped ||
        (carrier.capability == DwgDataStorageCarrier::WriterCapability::Typed &&
         carrier.kind == DwgDataStorageCarrier::Kind::Typed) ||
        (carrier.capability == DwgDataStorageCarrier::WriterCapability::Raw &&
         carrier.kind == DwgDataStorageCarrier::Kind::Raw);
    if (!kindMatchesCapability) {
      m_dwgDataStorageReplayPlan.valid = false;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DataStorage carrier kind/capability "
                      "disagree for owner 0x%X",
                      carrier.ownerHandle);
    }
  }
  if (!m_dwgDataStorageReplayPlan.valid)
    return false;

  const auto findMatchingRawSection =
      [&](const std::string &name, DRW::Version rawVersion) {
        std::size_t match = invalidIndex;
        for (std::size_t index = 0; index < metadata.rawDwgSections().size();
             ++index) {
          const auto &raw = metadata.rawDwgSections()[index];
          if (normalizeDwgTableName(raw.name) != normalizeDwgTableName(name) ||
              raw.version != rawVersion ||
              raw.replayState !=
                  LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
            continue;
          }
          if (match != invalidIndex)
            return invalidIndex;
          match = index;
        }
        return match;
      };

  m_dwgDataStorageReplayPlan.decisionByCarrier.assign(
      m_dwgDataStorageReplayPlan.carriers.size(), invalidIndex);
  const auto storageIdentityKey = [](const std::string &sectionName,
                                     const std::string &recordKey) {
    std::string key;
    key.reserve(sectionName.size() + recordKey.size() + 1u);
    key.append(sectionName);
    key.push_back('\n');
    key.append(recordKey);
    return key;
  };
  if (version <= DRW::AC1024) {
    // Older DWG layouts may expose the common-object marker bit without
    // having a DataStorage section. It is advisory there; only an actual
    // section or parsed storage record creates a replay obligation.
    m_dwgDataStorageReplayPlan.valid = metadata.dataStorages().empty();
    for (const auto &raw : metadata.rawDwgSections()) {
      if (normalizeDwgTableName(raw.name) == canonicalName)
        m_dwgDataStorageReplayPlan.valid = false;
    }
    if (m_dwgDataStorageReplayPlan.valid) {
      for (std::size_t index = 0;
           index < m_dwgDataStorageReplayPlan.carriers.size(); ++index) {
        const auto &carrier = m_dwgDataStorageReplayPlan.carriers[index];
        if (!carrier.replayAllowed || carrier.ownerHandle == 0)
          continue;
        DwgDataStorageDecisionRecord decision;
        decision.decision = DwgDataStorageDecision::LegacyAdvisory;
        decision.sectionName = carrier.sectionName;
        decision.writerFamily = carrier.writerFamily;
        decision.className = carrier.className;
        decision.recordName = carrier.recordName;
        decision.classNumber = carrier.classNumber;
        decision.binding = carrier.binding;
        decision.ownerHandle = carrier.ownerHandle;
        decision.storageHandle = carrier.storageHandle;
        decision.storageHandleKey = carrier.storageHandleKey;
        decision.identityStatus =
            resolveDwgDataStorageIdentity(
                carrier.ownerHandle, carrier.storageHandle,
                carrier.hasStorageHandle, carrier.storageHandleKey,
                carrier.hasStorageHandleKey)
                .status;
        decision.typedCarrierIndex =
            carrier.capability == DwgDataStorageCarrier::WriterCapability::Typed
                ? index
                : invalidIndex;
        decision.rawCarrierIndex =
            carrier.capability == DwgDataStorageCarrier::WriterCapability::Raw
                ? index
                : invalidIndex;
        decision.selectedPhase = carrier.phase;
        decision.selectedCapability = carrier.capability;
        const std::size_t decisionIndex =
            m_dwgDataStorageReplayPlan.decisions.size();
        m_dwgDataStorageReplayPlan.decisions.push_back(decision);
        m_dwgDataStorageReplayPlan.decisionByCarrier[index] = decisionIndex;
        m_dwgDataStorageReplayPlan.decisionByOwner.emplace(carrier.ownerHandle,
                                                           decisionIndex);
      }
    }
    return m_dwgDataStorageReplayPlan.valid;
  }

  // The current DWG writer emits the common-object presence bit and raw
  // modeler/surface bodies, but has no independent wire field to patch an
  // explicit DataStorage identity. Such a link is safe only when it names
  // the entity's own handle; reject a non-owner identity before CLASSES and
  // OBJECTS can observe different decisions. This validation is independent
  // of carrier collection because these families are currently raw-only.
  const auto validateGeometryStorageIdentities = [&]() {
    for (const auto &geometry : metadata.modelerGeometry()) {
      const DwgDataStorageIdentityResult identity =
          resolveDwgDataStorageIdentity(
              geometry.handle, geometry.dataStorageHandle,
              geometry.dataStorageHandle != 0, geometry.dataStorageHandleKey,
              !geometry.dataStorageHandleKey.empty());
      if (!geometry.hasDsData || identity.matchesOwnerBySourceValue) {
        continue;
      }
      m_dwgDataStorageReplayPlan.valid = false;
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: explicit DataStorage identity for modeler "
          "owner 0x%X is not independently patchable",
          geometry.handle);
    }
    for (const auto &surface : metadata.surfaceGeometry()) {
      const DwgDataStorageIdentityResult identity =
          resolveDwgDataStorageIdentity(
              surface.handle, surface.dataStorageHandle,
              surface.dataStorageHandle != 0, surface.dataStorageHandleKey,
              !surface.dataStorageHandleKey.empty());
      if (!surface.hasDsData || identity.matchesOwnerBySourceValue) {
        continue;
      }
      m_dwgDataStorageReplayPlan.valid = false;
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: explicit DataStorage identity for surface "
          "owner 0x%X is not independently patchable",
          surface.handle);
    }
  };
  validateGeometryStorageIdentities();
  for (const auto &carrier : m_dwgDataStorageReplayPlan.carriers) {
    if (carrier.capability != DwgDataStorageCarrier::WriterCapability::Typed ||
        carrier.ownerHandle == 0 || !carrierCapabilityAvailable(carrier))
      continue;
    const DwgDataStorageIdentityResult identity = resolveCarrierIdentity(
        carrier, invalidIndex, invalidIndex, carrier.storageHandle,
        carrier.hasStorageHandleKey
            ? normalizeDwgDataStorageHandleKey(carrier.storageHandleKey)
            : dwgDataStorageNumericHandleKey(carrier.storageHandle));
    if (!identity.matchesOwnerBySourceValue) {
      m_dwgDataStorageReplayPlan.valid = false;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: explicit DataStorage identity for owner "
                      "0x%X is not independently patchable",
                      carrier.ownerHandle);
    }
  }
  if (!m_dwgDataStorageReplayPlan.valid)
    return false;

  const auto carrierMatches = [&](const DwgDataStorageCarrier &carrier,
                                  std::uint64_t handle,
                                  const std::string &recordKey) {
    if (!carrier.hasStorageHandle && !carrier.hasStorageHandleKey)
      return false;
    const DwgDataStorageIdentityResult identity = resolveDwgDataStorageIdentity(
        carrier.ownerHandle, carrier.storageHandle, carrier.hasStorageHandle,
        carrier.storageHandleKey, carrier.hasStorageHandleKey);
    if (!identity.matchesOwnerBySourceValue)
      return false;
    const bool numericMatch =
        carrier.hasStorageHandle && carrier.storageHandle == handle;
    const bool keyMatch =
        carrier.hasStorageHandleKey &&
        normalizeDwgDataStorageHandleKey(carrier.storageHandleKey) == recordKey;
    return carrier.hasStorageHandle && carrier.hasStorageHandleKey
               ? numericMatch && keyMatch
               : numericMatch || keyMatch;
  };

  for (std::size_t storageIndex = 0;
       storageIndex < metadata.dataStorages().size(); ++storageIndex) {
    const auto &storage = metadata.dataStorages()[storageIndex];
    const std::size_t rawSectionIndex =
        findMatchingRawSection(storage.name, storage.version);
    if (storage.version != version || storage.parseFailed ||
        !storage.structurallyValid || !storage.replayAllowed ||
        rawSectionIndex == invalidIndex ||
        !m_dwgDataStorageReplayPlan.sectionNames
             .insert(normalizeDwgTableName(storage.name))
             .second) {
      m_dwgDataStorageReplayPlan.valid = false;
      continue;
    }
    m_dwgDataStorageReplayPlan.rawSectionIndexes.insert(rawSectionIndex);

    for (const auto &record : storage.full.records) {
      const std::string key =
          record.handleKey.empty()
              ? dwgDataStorageNumericHandleKey(record.handle)
              : normalizeDwgDataStorageHandleKey(record.handleKey);
      if (record.handle == 0 ||
          (!record.handleKey.empty() &&
           key != dwgDataStorageNumericHandleKey(record.handle))) {
        m_dwgDataStorageReplayPlan.valid = false;
        continue;
      }
    }

    // Duplicate records are revision history, not a structural error.
    // Bind a carrier to the parser's preferred occurrence, while the raw
    // section replay below retains every source-order occurrence.
    std::map<std::string, std::size_t> preferredRecordIndexes;
    for (std::size_t recordIndex = 0; recordIndex < storage.full.records.size();
         ++recordIndex) {
      const auto &record = storage.full.records[recordIndex];
      const std::string key =
          record.handleKey.empty()
              ? dwgDataStorageNumericHandleKey(record.handle)
              : normalizeDwgDataStorageHandleKey(record.handleKey);
      if (record.handle == 0 ||
          (!record.handleKey.empty() &&
           key != dwgDataStorageNumericHandleKey(record.handle)))
        continue;
      preferredRecordIndexes.emplace(key, recordIndex);
    }
    for (auto &entry : preferredRecordIndexes) {
      const auto byKey = storage.full.recordIndexByHandleKey.find(entry.first);
      if (byKey != storage.full.recordIndexByHandleKey.end() &&
          byKey->second < storage.full.records.size()) {
        entry.second = byKey->second;
        continue;
      }
      std::uint64_t numeric = 0;
      for (const auto &record : storage.full.records) {
        const std::string recordKey =
            record.handleKey.empty()
                ? dwgDataStorageNumericHandleKey(record.handle)
                : normalizeDwgDataStorageHandleKey(record.handleKey);
        if (recordKey == entry.first) {
          numeric = record.handle;
          break;
        }
      }
      const auto byNumber = storage.full.recordIndexByHandle.find(numeric);
      if (byNumber != storage.full.recordIndexByHandle.end() &&
          byNumber->second < storage.full.records.size())
        entry.second = byNumber->second;
    }

    for (const auto &preferred : preferredRecordIndexes) {
      const std::string &key = preferred.first;
      const std::size_t recordIndex = preferred.second;
      if (recordIndex >= storage.full.records.size()) {
        m_dwgDataStorageReplayPlan.valid = false;
        continue;
      }
      const auto &record = storage.full.records[recordIndex];
      if (record.handle > std::numeric_limits<std::uint32_t>::max()) {
        // The low-level parser retains the complete UInt64 identity,
        // but LibreCAD object ownership and handle remapping are
        // UInt32. Preserve this record only through an unchanged,
        // same-version section replay; never narrow it for linking.
        RS_DEBUG->Log(RS_Debug::D_WARNING)
            << "RS_FilterDXFRW: DataStorage record 0x"
            << QString::number(record.handle, 16).toUpper()
            << " is retained as an opaque wide-identity record";
        m_dwgDataStorageReplayPlan.opaqueRecordIndexes[rawSectionIndex].insert(
            recordIndex);
        continue;
      }
      std::vector<std::size_t> matchingCarriers;
      for (std::size_t index = 0;
           index < m_dwgDataStorageReplayPlan.carriers.size(); ++index) {
        const auto &carrier = m_dwgDataStorageReplayPlan.carriers[index];
        if (carrier.replayAllowed &&
            carrierMatches(carrier, record.handle, key)) {
          matchingCarriers.push_back(index);
        }
      }
      // A replayed section must not retain a record whose owner will
      // not be emitted. Otherwise the section contains a dangling
      // identity and the output is structurally inconsistent.
      if (matchingCarriers.empty()) {
        m_dwgDataStorageReplayPlan.valid = false;
        RS_DEBUG->Log(RS_Debug::D_WARNING)
            << "RS_FilterDXFRW: DataStorage record 0x"
            << QString::number(record.handle, 16).toUpper()
            << " has no emitted owner";
        continue;
      }
      std::size_t typedCarrier = std::numeric_limits<std::size_t>::max();
      std::size_t rawCarrier = std::numeric_limits<std::size_t>::max();
      for (const std::size_t index : matchingCarriers) {
        const auto &carrier = m_dwgDataStorageReplayPlan.carriers[index];
        if (carrier.capability ==
                DwgDataStorageCarrier::WriterCapability::Typed &&
            carrierCapabilityAvailable(carrier)) {
          if (typedCarrier != std::numeric_limits<std::size_t>::max())
            m_dwgDataStorageReplayPlan.valid = false;
          typedCarrier = index;
        } else if (carrier.capability ==
                       DwgDataStorageCarrier::WriterCapability::Raw &&
                   carrierCapabilityAvailable(carrier)) {
          if (rawCarrier != std::numeric_limits<std::size_t>::max())
            m_dwgDataStorageReplayPlan.valid = false;
          rawCarrier = index;
        } else if (carrier.capability ==
                   DwgDataStorageCarrier::WriterCapability::None) {
          // An unsupported typed writer is only a claim. It must
          // not block a matching raw carrier, but it still makes
          // the plan fail when no usable carrier exists.
        }
      }
      DwgDataStorageDecisionRecord decision;
      decision.storageIndex = storageIndex;
      decision.rawSectionIndex = rawSectionIndex;
      decision.recordIndex = recordIndex;
      decision.sourceRow = makeDwgDataStorageSourceRowKey(
          storage.name, storage.version, rawSectionIndex, recordIndex);
      decision.sectionName = normalizeDwgTableName(storage.name);
      decision.ownerHandle =
          typedCarrier != std::numeric_limits<std::size_t>::max()
              ? m_dwgDataStorageReplayPlan.carriers[typedCarrier].ownerHandle
          : rawCarrier != std::numeric_limits<std::size_t>::max()
              ? m_dwgDataStorageReplayPlan.carriers[rawCarrier].ownerHandle
              : 0;
      decision.storageHandle = record.handle;
      decision.storageHandleKey = key;
      const std::size_t selectedCarrier =
          typedCarrier != std::numeric_limits<std::size_t>::max() ? typedCarrier
                                                                  : rawCarrier;
      const DwgDataStorageIdentityResult identity =
          selectedCarrier == invalidIndex
              ? DwgDataStorageIdentityResult{}
              : resolveCarrierIdentity(
                    m_dwgDataStorageReplayPlan.carriers[selectedCarrier],
                    rawSectionIndex, recordIndex, record.handle, key);
      decision.identityMatchesOwnerBySourceValue =
          identity.matchesOwnerBySourceValue;
      decision.identityStatus = identity.status;
      decision.typedCarrierIndex = typedCarrier;
      decision.rawCarrierIndex = rawCarrier;
      decision.selectedCarrierIndex = selectedCarrier;
      if (selectedCarrier != std::numeric_limits<std::size_t>::max()) {
        const auto &carrier =
            m_dwgDataStorageReplayPlan.carriers[selectedCarrier];
        decision.writerFamily = carrier.writerFamily;
        decision.className = carrier.className;
        decision.recordName = carrier.recordName;
        decision.classNumber = carrier.classNumber;
        decision.binding = carrier.binding;
        decision.selectedPhase = carrier.phase;
        decision.selectedCapability = carrier.capability;
      }
      if (typedCarrier != std::numeric_limits<std::size_t>::max()) {
        decision.decision = DwgDataStorageDecision::EmitTyped;
      } else if (rawCarrier != std::numeric_limits<std::size_t>::max() &&
                 metadata.rawObjects().size() >
                     m_dwgDataStorageReplayPlan.carriers[rawCarrier]
                         .rawObjectIndex) {
        const auto &raw =
            metadata
                .rawObjects()[m_dwgDataStorageReplayPlan.carriers[rawCarrier]
                                  .rawObjectIndex];
        if (!raw.rawBytes.empty() &&
            sameRawObjectEncodingFamily(raw.version, version) &&
            !isFixedStructuralDwgHandle(raw.handle) &&
            LC_DwgAdvancedMetadata::rawReplayBlocker(raw) ==
                LC_DwgAdvancedMetadata::ReplayBlocker::None) {
          decision.decision = DwgDataStorageDecision::EmitRaw;
        }
      }
      if (decision.decision == DwgDataStorageDecision::Fail ||
          decision.ownerHandle == 0 ||
          !m_dwgDataStorageReplayPlan.decisionByOwner
               .emplace(decision.ownerHandle,
                        m_dwgDataStorageReplayPlan.decisions.size())
               .second) {
        m_dwgDataStorageReplayPlan.valid = false;
        if (decision.decision == DwgDataStorageDecision::Fail) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: DataStorage record 0x%llX has no "
                          "compatible writer",
                          static_cast<unsigned long long>(record.handle));
        }
      }
      const std::size_t decisionIndex =
          m_dwgDataStorageReplayPlan.decisions.size();
      if (!decision.sourceRow.isValid() ||
          !m_dwgDataStorageReplayPlan.decisionBySourceRow
               .emplace(decision.sourceRow, decisionIndex)
               .second) {
        m_dwgDataStorageReplayPlan.valid = false;
      }
      if (!m_dwgDataStorageReplayPlan.decisionByStorageIdentity
               .emplace(storageIdentityKey(decision.sectionName, key),
                        decisionIndex)
               .second) {
        m_dwgDataStorageReplayPlan.valid = false;
      }
      m_dwgDataStorageReplayPlan.decisions.push_back(std::move(decision));
      for (const std::size_t index : matchingCarriers)
        m_dwgDataStorageReplayPlan.decisionByCarrier[index] = decisionIndex;
    }
  }

  for (std::size_t index = 0;
       index < m_dwgDataStorageReplayPlan.carriers.size(); ++index) {
    const auto &carrier = m_dwgDataStorageReplayPlan.carriers[index];
    if (m_dwgDataStorageReplayPlan.decisionByCarrier[index] == invalidIndex &&
        carrier.capability != DwgDataStorageCarrier::WriterCapability::None) {
      m_dwgDataStorageReplayPlan.valid = false;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DataStorage carrier for owner 0x%X has "
                      "no selected record",
                      carrier.ownerHandle);
    }
  }

  for (const auto &raw : metadata.rawDwgSections()) {
    if (normalizeDwgTableName(raw.name) != canonicalName)
      continue;
    const bool matched = std::any_of(
        metadata.dataStorages().cbegin(), metadata.dataStorages().cend(),
        [&](const LC_DwgAdvancedMetadata::DataStorageRecord &storage) {
          return storage.version == raw.version &&
                 normalizeDwgTableName(storage.name) ==
                     normalizeDwgTableName(raw.name);
        });
    if (!matched)
      m_dwgDataStorageReplayPlan.valid = false;
  }
  return m_dwgDataStorageReplayPlan.valid;
}

bool RS_FilterDXFRW::validateDwgDataStoragePreflight(
    DRW::Version targetVersion) const {
  if (m_dwgW == nullptr || m_graphic == nullptr ||
      targetVersion <= DRW::AC1024) {
    return true;
  }

  const auto &plan = m_dwgDataStorageReplayPlan;
  if (!plan.valid || plan.frozen || plan.version != targetVersion ||
      plan.generation == 0) {
    return false;
  }

  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const std::size_t invalidIndex = std::numeric_limits<std::size_t>::max();
  std::set<DwgDataStorageSourceRowKey> seenSourceRows;
  for (const auto &decision : plan.decisions) {
    if (decision.storageIndex >= metadata.dataStorages().size() ||
        decision.rawSectionIndex >= metadata.rawDwgSections().size() ||
        decision.recordIndex == invalidIndex ||
        decision.selectedCarrierIndex == invalidIndex ||
        decision.selectedCarrierIndex >= plan.carriers.size()) {
      return false;
    }
    const auto &section = metadata.rawDwgSections()[decision.rawSectionIndex];
    const DwgDataStorageSourceRowKey expectedSourceRow =
        makeDwgDataStorageSourceRowKey(section.name, section.version,
                                       decision.rawSectionIndex,
                                       decision.recordIndex);
    if (!decision.sourceRow.isValid() ||
        decision.sourceRow != expectedSourceRow ||
        !seenSourceRows.insert(decision.sourceRow).second) {
      return false;
    }

    const auto &storage = metadata.dataStorages()[decision.storageIndex];
    if (storage.version != targetVersion || storage.parseFailed ||
        !storage.structurallyValid || !storage.replayAllowed ||
        normalizeDwgTableName(storage.name) !=
            normalizeDwgTableName(section.name) ||
        section.version != targetVersion ||
        section.replayState !=
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
        section.data.empty() ||
        decision.recordIndex >= storage.full.records.size()) {
      return false;
    }

    const auto &record = storage.full.records[decision.recordIndex];
    const std::string recordKey =
        record.handleKey.empty()
            ? dwgDataStorageNumericHandleKey(record.handle)
            : normalizeDwgDataStorageHandleKey(record.handleKey);
    if (record.handle == 0 ||
        record.handle > std::numeric_limits<std::uint32_t>::max() ||
        decision.ownerHandle != record.handle ||
        decision.storageHandle != record.handle ||
        decision.storageHandleKey.empty() ||
        normalizeDwgDataStorageHandleKey(decision.storageHandleKey) !=
            recordKey) {
      return false;
    }
    if (decision.identityStatus == DwgDataStorageIdentityStatus::Conflict ||
        decision.identityStatus ==
            DwgDataStorageIdentityStatus::OwnerMismatch) {
      return false;
    }
    if (hasDwgWriteHandleRemap(decision.ownerHandle) ||
        m_dwgWriteEntityHandleRemap.count(decision.ownerHandle) != 0 ||
        m_dwgWriteDuplicateEntityHandles.count(decision.ownerHandle) != 0) {
      return false;
    }

    const auto &carrier = plan.carriers[decision.selectedCarrierIndex];
    const bool emitRaw = decision.decision == DwgDataStorageDecision::EmitRaw;
    const DwgDataStorageCarrier::Kind expectedKind =
        emitRaw ? DwgDataStorageCarrier::Kind::Raw
                : DwgDataStorageCarrier::Kind::Typed;
    const DwgDataStorageCarrier::WriterCapability expectedCapability =
        emitRaw ? DwgDataStorageCarrier::WriterCapability::Raw
                : DwgDataStorageCarrier::WriterCapability::Typed;
    if (decision.decision != DwgDataStorageDecision::EmitRaw &&
        decision.decision != DwgDataStorageDecision::EmitTyped) {
      return false;
    }
    if (carrier.kind != expectedKind ||
        carrier.capability != expectedCapability ||
        carrier.phase != DwgDataStorageCarrier::EmissionPhase::Objects ||
        carrier.ownerHandle != decision.ownerHandle ||
        carrier.binding != decision.binding || !carrier.replayAllowed) {
      return false;
    }

    if (!emitRaw) {
      DwgDataStorageWriterCapability capability;
      if (!getDwgDataStorageWriterCapability(carrier.binding, capability) ||
          !m_dwgW->canWriteDwgDataStorageBinding(carrier.binding) ||
          carrier.writerFamily != capability.family ||
          carrier.className != capability.className ||
          carrier.recordName != capability.recordName ||
          (carrier.classNumber != 0 && capability.classNumber != 0 &&
           carrier.classNumber != capability.classNumber) ||
          carrier.capabilityMinVersion != capability.minVersion ||
          carrier.capabilityMaxVersion != capability.maxVersion) {
        return false;
      }
      if (carrier.binding == DwgDataStorageWriterBinding::MLeaderStyle) {
        const auto styleIt = std::find_if(
            metadata.mleaderStyles().cbegin(), metadata.mleaderStyles().cend(),
            [&decision](const auto &style) {
              return style.handle == decision.ownerHandle;
            });
        std::uint32_t payloadBitEstimate = 0;
        if (styleIt == metadata.mleaderStyles().cend() ||
            !validateDwgMLeaderStylePayload(*styleIt, targetVersion,
                                            payloadBitEstimate)) {
          return false;
        }
      }
    } else {
      if (decision.rawCarrierIndex != decision.selectedCarrierIndex ||
          carrier.rawObjectIndex >= metadata.rawObjects().size()) {
        return false;
      }
      const auto &raw = metadata.rawObjects()[carrier.rawObjectIndex];
      if (!raw.hasDataStorage || raw.handle != decision.ownerHandle ||
          raw.version != targetVersion || raw.rawBytes.empty() ||
          isFixedStructuralDwgHandle(raw.handle) ||
          LC_DwgAdvancedMetadata::rawReplayBlocker(raw) !=
              LC_DwgAdvancedMetadata::ReplayBlocker::None ||
          !sameRawObjectEncodingFamily(raw.version, targetVersion)) {
        return false;
      }
    }
  }

  return seenSourceRows.size() == plan.decisions.size() &&
         plan.decisionBySourceRow.size() == plan.decisions.size() &&
         plan.decisionByStorageIdentity.size() == plan.decisions.size();
}

bool RS_FilterDXFRW::freezeDwgDataStorageReplayPlan() {
  if (m_dwgW == nullptr || m_graphic == nullptr ||
      !m_dwgDataStorageReplayPlan.valid) {
    return false;
  }

  for (auto &decision : m_dwgDataStorageReplayPlan.decisions) {
    if (decision.ownerHandle == 0 ||
        hasDwgWriteHandleRemap(decision.ownerHandle) ||
        m_dwgWriteEntityHandleRemap.count(decision.ownerHandle) != 0 ||
        m_dwgWriteDuplicateEntityHandles.count(decision.ownerHandle) != 0) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: DataStorage owner 0x%X cannot be frozen "
          "(handleRemap=%d entityRemap=%d duplicate=%d)",
          decision.ownerHandle,
          hasDwgWriteHandleRemap(decision.ownerHandle) ? 1 : 0,
          m_dwgWriteEntityHandleRemap.count(decision.ownerHandle) != 0 ? 1 : 0,
          m_dwgWriteDuplicateEntityHandles.count(decision.ownerHandle) != 0
              ? 1
              : 0);
      decision.decision = DwgDataStorageDecision::Fail;
      m_dwgDataStorageReplayPlan.valid = false;
    }
  }
  if (!m_dwgDataStorageReplayPlan.valid)
    return false;

  if (m_dwgW->getVersion() > DRW::AC1024) {
    for (auto &decision : m_dwgDataStorageReplayPlan.decisions) {
      if (m_nextDwgDataStorageAdmissionToken == 0 ||
          m_nextDwgDataStorageAdmissionToken ==
              std::numeric_limits<std::uint64_t>::max()) {
        m_dwgDataStorageReplayPlan.valid = false;
        break;
      }
      decision.admissionToken = m_nextDwgDataStorageAdmissionToken++;
    }
    if (!m_dwgDataStorageReplayPlan.valid)
      return false;

    const auto invalidIndex = std::numeric_limits<std::size_t>::max();
    const auto &metadata = m_graphic->dwgAdvancedMetadata();
    std::map<std::uint32_t, DwgDataStorageCommitReceipt> plannedReceipts;
    for (const auto &decision : m_dwgDataStorageReplayPlan.decisions) {
      if (decision.ownerHandle == 0 ||
          decision.selectedCarrierIndex == invalidIndex ||
          decision.selectedCarrierIndex >=
              m_dwgDataStorageReplayPlan.carriers.size()) {
        m_dwgDataStorageReplayPlan.valid = false;
        break;
      }
      const auto &carrier =
          m_dwgDataStorageReplayPlan.carriers[decision.selectedCarrierIndex];
      DwgDataStorageCommitReceipt receipt;
      receipt.generation = m_dwgDataStorageReplayPlan.generation;
      receipt.carrierIndex = decision.selectedCarrierIndex;
      receipt.kind = decision.decision == DwgDataStorageDecision::EmitRaw
                         ? DwgDataStorageCarrier::Kind::Raw
                         : DwgDataStorageCarrier::Kind::Typed;
      receipt.binding = carrier.binding;
      receipt.phase = carrier.phase;
      receipt.capability = carrier.capability;
      receipt.state = DwgDataStorageLedgerState::Planned;
      receipt.sourceKind = DwgWriteSourceKind::Object;
      receipt.classNumber = carrier.classNumber;
      receipt.admissionToken = decision.admissionToken;
      receipt.sourceRow = decision.sourceRow;
      receipt.writerFamily = carrier.writerFamily;
      receipt.className = carrier.className;
      receipt.recordName = carrier.recordName;
      receipt.sourceHandle = decision.ownerHandle;
      receipt.outputHandle = resolveDwgWriteHandle(decision.ownerHandle);
      if (carrier.kind == DwgDataStorageCarrier::Kind::Raw &&
          carrier.rawObjectIndex < metadata.rawObjects().size()) {
        const auto &raw = metadata.rawObjects()[carrier.rawObjectIndex];
        receipt.sourceKind = raw.isEntity ? DwgWriteSourceKind::Entity
                                          : DwgWriteSourceKind::Object;
        receipt.expectedBlockOwner = raw.blockOwnerHandle != DRW::NoHandle
                                         ? raw.blockOwnerHandle
                                         : raw.parentHandle;
      }
      if (!plannedReceipts.emplace(receipt.sourceHandle, std::move(receipt))
               .second) {
        m_dwgDataStorageReplayPlan.valid = false;
        break;
      }
    }
    if (!m_dwgDataStorageReplayPlan.valid)
      return false;
    m_dwgDataStorageCommitReceipts = std::move(plannedReceipts);
  }
  if (!m_dwgDataStorageReplayPlan.valid)
    return false;
  if (m_dwgW->getVersion() > DRW::AC1024) {
    DwgDataStorageAdmissionSummary summary;
    summary.version = m_dwgDataStorageReplayPlan.version;
    summary.generation = m_dwgDataStorageReplayPlan.generation;
    summary.valid = true;
    summary.entries.reserve(m_dwgDataStorageReplayPlan.decisions.size());
    const auto invalidIndex = std::numeric_limits<std::size_t>::max();
    const auto &metadata = m_graphic->dwgAdvancedMetadata();
    for (std::size_t decisionIndex = 0;
         decisionIndex < m_dwgDataStorageReplayPlan.decisions.size();
         ++decisionIndex) {
      const auto &decision =
          m_dwgDataStorageReplayPlan.decisions[decisionIndex];
      if ((decision.decision != DwgDataStorageDecision::EmitTyped &&
           decision.decision != DwgDataStorageDecision::EmitRaw) ||
          decision.selectedCarrierIndex == invalidIndex ||
          decision.selectedCarrierIndex >=
              m_dwgDataStorageReplayPlan.carriers.size()) {
        summary.valid = false;
        break;
      }
      const auto &carrier =
          m_dwgDataStorageReplayPlan.carriers[decision.selectedCarrierIndex];
      DwgDataStorageAdmissionEntry entry;
      entry.decisionIndex = decisionIndex;
      entry.carrierIndex = decision.selectedCarrierIndex;
      entry.sourceHandle = decision.ownerHandle;
      entry.outputHandle = resolveDwgWriteHandle(decision.ownerHandle);
      entry.classNumber = carrier.classNumber;
      entry.admissionToken = decision.admissionToken;
      entry.sourceRow = decision.sourceRow;
      entry.kind = carrier.kind;
      entry.phase = carrier.phase;
      entry.capability = carrier.capability;
      entry.binding = carrier.binding;
      entry.sourceKind = DwgWriteSourceKind::Object;
      if (carrier.kind == DwgDataStorageCarrier::Kind::Raw) {
        if (carrier.rawObjectIndex >= metadata.rawObjects().size()) {
          summary.valid = false;
          break;
        }
        const auto &raw = metadata.rawObjects()[carrier.rawObjectIndex];
        entry.sourceKind = raw.isEntity ? DwgWriteSourceKind::Entity
                                        : DwgWriteSourceKind::Object;
        entry.expectedBlockOwner = raw.blockOwnerHandle != DRW::NoHandle
                                       ? raw.blockOwnerHandle
                                       : raw.parentHandle;
        entry.classRequired = raw.isCustomClass;
      } else {
        DwgDataStorageWriterCapability capability;
        if (!getDwgDataStorageWriterCapability(carrier.binding, capability)) {
          summary.valid = false;
          break;
        }
        entry.classRequired = capability.requiresClass;
        if (carrier.binding == DwgDataStorageWriterBinding::MLeaderStyle) {
          const auto styleIt = std::find_if(
              metadata.mleaderStyles().cbegin(),
              metadata.mleaderStyles().cend(), [&decision](const auto &style) {
                return style.handle == decision.ownerHandle;
              });
          if (styleIt == metadata.mleaderStyles().cend() ||
              !validateDwgMLeaderStylePayload(*styleIt, m_dwgW->getVersion(),
                                              entry.payloadBitEstimate)) {
            summary.valid = false;
            break;
          }
          entry.payloadValidated = true;
        }
      }
      const auto receiptIt =
          m_dwgDataStorageCommitReceipts.find(decision.ownerHandle);
      if (entry.sourceHandle == 0 || entry.outputHandle == 0 ||
          receiptIt == m_dwgDataStorageCommitReceipts.end() ||
          receiptIt->second.generation !=
              m_dwgDataStorageReplayPlan.generation ||
          receiptIt->second.carrierIndex != decision.selectedCarrierIndex ||
          receiptIt->second.kind != carrier.kind ||
          receiptIt->second.admissionToken != entry.admissionToken ||
          receiptIt->second.outputHandle != entry.outputHandle) {
        summary.valid = false;
        break;
      }
      summary.entries.push_back(std::move(entry));
    }
    if (summary.entries.size() != m_dwgDataStorageReplayPlan.decisions.size()) {
      summary.valid = false;
    }
    if (!summary.valid) {
      m_dwgDataStorageReplayPlan.valid = false;
      return false;
    }
    m_dwgDataStorageAdmissionSummary = std::move(summary);
  }
  m_dwgDataStorageReplayPlan.frozen = true;

  for (const std::uint32_t handle : m_dwgWriteDataStorageKnownHandles)
    m_dwgWriteKnownHandles.erase(handle);
  m_dwgWriteDataStorageKnownHandles.clear();
  for (const auto &decision : m_dwgDataStorageReplayPlan.decisions) {
    if (decision.decision != DwgDataStorageDecision::EmitRaw)
      continue;
    const auto &carrier =
        m_dwgDataStorageReplayPlan.carriers[decision.rawCarrierIndex];
    m_dwgWriteKnownHandles.insert(carrier.ownerHandle);
    m_dwgWriteDataStorageKnownHandles.insert(carrier.ownerHandle);
  }
  return true;
}

bool RS_FilterDXFRW::validateDwgDataStorageAdmissionSummary(
    bool requireClassAdmission) const {
  if (m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024)
    return true;

  const auto &plan = m_dwgDataStorageReplayPlan;
  const auto &summary = m_dwgDataStorageAdmissionSummary;
  if (!plan.frozen || !plan.valid || plan.version != m_dwgW->getVersion() ||
      plan.generation == 0 || !summary.valid ||
      summary.version != plan.version ||
      summary.generation != plan.generation ||
      summary.entries.size() != plan.decisions.size() ||
      m_dwgDataStorageCommitReceipts.size() != summary.entries.size()) {
    return false;
  }

  std::set<std::uint32_t> seenHandles;
  for (const auto &entry : summary.entries) {
    if (entry.decisionIndex >= plan.decisions.size() ||
        entry.carrierIndex >= plan.carriers.size() || entry.sourceHandle == 0 ||
        entry.outputHandle == 0 ||
        !seenHandles.insert(entry.sourceHandle).second) {
      return false;
    }
    const auto &decision = plan.decisions[entry.decisionIndex];
    const auto &carrier = plan.carriers[entry.carrierIndex];
    if (m_graphic == nullptr ||
        entry.sourceRow.rawSectionIndex >=
            m_graphic->dwgAdvancedMetadata().rawDwgSections().size() ||
        entry.sourceRow.recordIndex ==
            std::numeric_limits<std::size_t>::max()) {
      return false;
    }
    const auto &sourceSection =
        m_graphic->dwgAdvancedMetadata()
            .rawDwgSections()[entry.sourceRow.rawSectionIndex];
    const auto expectedSourceRow = makeDwgDataStorageSourceRowKey(
        sourceSection.name, sourceSection.version,
        entry.sourceRow.rawSectionIndex, entry.sourceRow.recordIndex);
    if (decision.storageIndex >=
        m_graphic->dwgAdvancedMetadata().dataStorages().size()) {
      return false;
    }
    const auto &sourceStorage =
        m_graphic->dwgAdvancedMetadata().dataStorages()[decision.storageIndex];
    if (decision.recordIndex >= sourceStorage.full.records.size() ||
        sourceStorage.version != sourceSection.version ||
        normalizeDwgTableName(sourceStorage.name) !=
            normalizeDwgTableName(sourceSection.name)) {
      return false;
    }
    const auto &sourceRecord = sourceStorage.full.records[decision.recordIndex];
    const std::string sourceRecordKey =
        sourceRecord.handleKey.empty()
            ? dwgDataStorageNumericHandleKey(sourceRecord.handle)
            : normalizeDwgDataStorageHandleKey(sourceRecord.handleKey);
    if (sourceRecord.handle == 0 ||
        sourceRecord.handle != decision.ownerHandle ||
        decision.storageHandle != sourceRecord.handle ||
        decision.storageHandleKey.empty() ||
        normalizeDwgDataStorageHandleKey(decision.storageHandleKey) !=
            sourceRecordKey) {
      return false;
    }
    const auto ownerIt = plan.decisionByOwner.find(entry.sourceHandle);
    if (ownerIt == plan.decisionByOwner.end() ||
        ownerIt->second != entry.decisionIndex ||
        decision.ownerHandle != entry.sourceHandle ||
        decision.selectedCarrierIndex != entry.carrierIndex ||
        decision.selectedPhase != entry.phase ||
        decision.selectedCapability != entry.capability ||
        decision.admissionToken == 0 ||
        decision.admissionToken != entry.admissionToken ||
        !decision.sourceRow.isValid() ||
        decision.rawSectionIndex != entry.sourceRow.rawSectionIndex ||
        decision.recordIndex != entry.sourceRow.recordIndex ||
        decision.sourceRow != expectedSourceRow ||
        entry.sourceRow != expectedSourceRow ||
        decision.binding != entry.binding ||
        carrier.ownerHandle != entry.sourceHandle ||
        carrier.kind != entry.kind || carrier.phase != entry.phase ||
        carrier.capability != entry.capability ||
        carrier.binding != entry.binding ||
        carrier.classNumber != entry.classNumber ||
        resolveDwgWriteHandle(entry.sourceHandle) != entry.outputHandle) {
      return false;
    }

    DwgWriteSourceKind currentSourceKind = DwgWriteSourceKind::Object;
    std::uint32_t currentBlockOwner = DRW::NoHandle;
    bool currentClassRequired = false;
    if (carrier.kind == DwgDataStorageCarrier::Kind::Raw) {
      if (m_graphic == nullptr ||
          carrier.rawObjectIndex >=
              m_graphic->dwgAdvancedMetadata().rawObjects().size()) {
        return false;
      }
      const auto &raw =
          m_graphic->dwgAdvancedMetadata().rawObjects()[carrier.rawObjectIndex];
      currentSourceKind = raw.isEntity ? DwgWriteSourceKind::Entity
                                       : DwgWriteSourceKind::Object;
      currentBlockOwner = raw.blockOwnerHandle != DRW::NoHandle
                              ? raw.blockOwnerHandle
                              : raw.parentHandle;
      currentClassRequired = raw.isCustomClass;
    } else {
      DwgDataStorageWriterCapability capability;
      if (!getDwgDataStorageWriterCapability(carrier.binding, capability)) {
        return false;
      }
      currentClassRequired = capability.requiresClass;
    }
    if (entry.sourceKind != currentSourceKind ||
        entry.expectedBlockOwner != currentBlockOwner ||
        entry.classRequired != currentClassRequired) {
      return false;
    }

    if (carrier.binding == DwgDataStorageWriterBinding::MLeaderStyle) {
      if (m_graphic == nullptr)
        return false;
      const auto styleIt = std::find_if(
          m_graphic->dwgAdvancedMetadata().mleaderStyles().cbegin(),
          m_graphic->dwgAdvancedMetadata().mleaderStyles().cend(),
          [&entry](const auto &style) {
            return style.handle == entry.sourceHandle;
          });
      std::uint32_t payloadBitEstimate = 0;
      if (styleIt == m_graphic->dwgAdvancedMetadata().mleaderStyles().cend() ||
          !entry.payloadValidated ||
          !validateDwgMLeaderStylePayload(*styleIt, m_dwgW->getVersion(),
                                          payloadBitEstimate) ||
          entry.payloadBitEstimate != payloadBitEstimate) {
        return false;
      }
    } else if (entry.payloadValidated || entry.payloadBitEstimate != 0) {
      return false;
    }

    const auto receiptIt =
        m_dwgDataStorageCommitReceipts.find(entry.sourceHandle);
    if (receiptIt == m_dwgDataStorageCommitReceipts.end())
      return false;
    const auto &receipt = receiptIt->second;
    if (receipt.generation != summary.generation ||
        receipt.carrierIndex != entry.carrierIndex ||
        receipt.kind != entry.kind || receipt.binding != entry.binding ||
        receipt.phase != entry.phase ||
        receipt.capability != entry.capability ||
        receipt.sourceHandle != entry.sourceHandle ||
        receipt.outputHandle != entry.outputHandle ||
        receipt.sourceKind != entry.sourceKind ||
        receipt.expectedBlockOwner != entry.expectedBlockOwner ||
        receipt.classNumber != entry.classNumber ||
        receipt.admissionToken != entry.admissionToken ||
        receipt.sourceRow != entry.sourceRow ||
        receipt.state == DwgDataStorageLedgerState::Failed ||
        receipt.state == DwgDataStorageLedgerState::Suppressed ||
        (entry.classRequired && requireClassAdmission &&
         !receipt.classAdmitted)) {
      return false;
    }
    if (receipt.objectCommitted &&
        (!receipt.frameValid || !receipt.frame.valid ||
         receipt.writerClassNumber != receipt.frame.classNumber ||
         receipt.frame.admissionToken != receipt.admissionToken)) {
      return false;
    }
  }
  return seenHandles.size() == plan.decisions.size();
}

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

const RS_FilterDXFRW::DwgDataStorageDecisionRecord *
RS_FilterDXFRW::dataStorageDecisionForCarrier(std::size_t carrierIndex) const {
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (!plan.frozen || !plan.valid ||
      carrierIndex >= plan.decisionByCarrier.size())
    return nullptr;
  const std::size_t decisionIndex = plan.decisionByCarrier[carrierIndex];
  if (decisionIndex >= plan.decisions.size())
    return nullptr;
  return &plan.decisions[decisionIndex];
}

const RS_FilterDXFRW::DwgDataStorageDecisionRecord *
RS_FilterDXFRW::dataStorageDecisionForOwner(std::uint32_t ownerHandle) const {
  const auto &plan = m_dwgDataStorageReplayPlan;
  if (!plan.frozen || !plan.valid || ownerHandle == 0)
    return nullptr;
  const auto it = plan.decisionByOwner.find(ownerHandle);
  if (it == plan.decisionByOwner.end() || it->second >= plan.decisions.size())
    return nullptr;
  return &plan.decisions[it->second];
}

bool RS_FilterDXFRW::isDwgDataStorageTypedSelected(
    std::uint32_t ownerHandle) const {
  const auto *decision = dataStorageDecisionForOwner(ownerHandle);
  return decision == nullptr ||
         decision->decision == DwgDataStorageDecision::EmitTyped;
}

bool RS_FilterDXFRW::isDwgDataStorageRawSelected(
    std::uint32_t ownerHandle) const {
  const auto *decision = dataStorageDecisionForOwner(ownerHandle);
  return decision != nullptr &&
         decision->decision == DwgDataStorageDecision::EmitRaw;
}

bool RS_FilterDXFRW::allowsDwgDataStoragePresenceBit(
    std::uint32_t sourceHandle) const {
  if (m_dwgW == nullptr || sourceHandle == 0)
    return false;
  // AC1027 introduced the common-object DataStorage presence bit. Earlier
  // versions may carry an advisory source marker, but cannot encode it.
  return m_dwgW->getVersion() <= DRW::AC1024 ||
         canReplayDwgDataStorage(sourceHandle);
}

bool RS_FilterDXFRW::encodedDwgDataStoragePresenceBit(
    std::uint32_t sourceHandle, bool requested) const {
  if (!requested || m_dwgW == nullptr || m_dwgW->getVersion() <= DRW::AC1024) {
    return false;
  }
  return canReplayDwgDataStorage(sourceHandle);
}

bool RS_FilterDXFRW::canReplayDwgDataStorage(std::uint32_t sourceHandle) const {
  if (m_dwgW == nullptr || m_graphic == nullptr || sourceHandle == 0)
    return false;
  if (!m_dwgDataStorageReplayPlan.frozen || !m_dwgDataStorageReplayPlan.valid ||
      m_dwgDataStorageReplayPlan.version != m_dwgW->getVersion()) {
    return false;
  }
  const auto it = m_dwgDataStorageReplayPlan.decisionByOwner.find(sourceHandle);
  if (it == m_dwgDataStorageReplayPlan.decisionByOwner.end() ||
      it->second >= m_dwgDataStorageReplayPlan.decisions.size()) {
    return false;
  }
  const DwgDataStorageDecision decision =
      m_dwgDataStorageReplayPlan.decisions[it->second].decision;
  return decision == DwgDataStorageDecision::EmitTyped ||
         decision == DwgDataStorageDecision::EmitRaw;
}

bool RS_FilterDXFRW::stageDwgTableRecordIdentity(DwgWriteSourceKind kind,
                                                 std::uint32_t sourceHandle,
                                                 std::uint32_t outputHandle) {
  if (m_dwgW == nullptr || sourceHandle == 0 || outputHandle == 0)
    return sourceHandle == 0;
  noteDwgWriteSourceKind(sourceHandle, kind);
  const bool ambiguous = isDwgWriteSourceAmbiguous(sourceHandle, kind);
  const bool selected =
      !ambiguous && selectDwgWriteIdentity(kind, sourceHandle, outputHandle);
  if (!selected) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: cannot stage DWG table identity kind=%d "
                    "source=0x%X output=0x%X ambiguous=%d",
                    static_cast<int>(kind), sourceHandle, outputHandle,
                    ambiguous ? 1 : 0);
    m_writeFailed = true;
    return false;
  }
  return true;
}


#endif // DWGSUPPORT
