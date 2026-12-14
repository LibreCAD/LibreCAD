/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// DWG object records rebuilt from preserved drawing metadata, and whether their raw form can be replayed.

#include "lc_filterdxfrwdwgobjectrecords.h"

namespace LC_FilterDxfrwDetail {

bool isVbaProjectRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "VBA_PROJECT" ||
         record.className == "AcDbVbaProject";
}

bool canWriteDwgDictionaryRecord(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::DictionaryRecord &record,
    DRW::Version version) {
  const DRW_Dictionary dictionary = dictionaryFromMetadata(record);
  const auto sourceAuthorization =
      metadata.authorizeDwgDictionarySource(record);
  return record.typedPayloadComplete &&
         !hasDxfTableAppDataUnsupportedByDwg(dictionary) &&
         dictionary.isDwgPayloadValid(version) &&
         (sourceAuthorization.status ==
              LC_DwgAdvancedMetadata::DwgDictionarySourceAuthorizationStatus::
                  NotDwgSource ||
          sourceAuthorization.authorized());
}

bool isDwgSpaceBlockOwner(std::uint32_t handle) {
  return handle == DRW::DwgModelSpaceBlockRecordHandle ||
         handle == DRW::DwgPaperSpaceBlockRecordHandle ||
         handle == DRW::DxfModelSpaceBlockRecordHandle ||
         handle == DRW::DxfPaperSpaceBlockRecordHandle;
}

DRW_UnsupportedObject
rawObjectFromMetadata(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  DRW_UnsupportedObject object;
  object.m_version = record.version;
  object.m_objectType = record.objectType;
  object.m_handle = record.handle;
  object.m_parentHandle = record.parentHandle;
  object.setCommonLinkEvidence(record.commonLinkEvidence);
  object.m_reactorHandles = record.reactorHandles;
  object.m_xDictHandle = record.xDictHandle;
  object.m_numReactors = record.numReactors;
  object.m_xDictFlag = record.xDictFlag;
  object.m_blockOwnerHandle = record.blockOwnerHandle;
  object.m_bodyBitSize = record.bodyBitSize;
  object.m_objectOffset = record.objectOffset;
  object.m_objectSize = record.objectSize;
  object.m_isEntity = record.isEntity;
  object.m_isCustomClass = record.isCustomClass;
  object.m_hasDataStorage = record.hasDataStorage;
  object.m_hasClassDefinition = record.hasClassDefinition;
  object.m_classProxyFlag = record.classProxyFlag;
  object.m_classAppName = record.classAppName;
  object.m_classWasProxy = record.classWasProxy;
  object.m_classEntityFlagRaw = record.classEntityFlagRaw;
  object.m_classDwgVersion = record.classDwgVersion;
  object.m_classMaintenanceVersion = record.classMaintenanceVersion;
  object.m_classUnknown1 = record.classUnknown1;
  object.m_classUnknown2 = record.classUnknown2;
  object.m_recordName = record.recordName;
  object.m_className = record.className;
  object.m_rawBytes = record.rawBytes;
  object.m_typedPayloadValidated = record.typedPayloadValidated;
  return object;
}

bool rawCustomEntityOwnerFieldsAreReplayable(
    const DRW_UnsupportedObject &object, DRW::Version targetVersion) {
  if (!object.m_isEntity || !object.m_isCustomClass)
    return true;
  if (object.m_blockOwnerHandle != DRW::NoHandle &&
      object.m_parentHandle == DRW::NoHandle &&
      !isDwgSpaceBlockOwner(object.m_blockOwnerHandle)) {
    // The reverse BLOCK_RECORD edge has no corresponding owner field in
    // a user block's opaque body, so it cannot be repaired without a
    // typed encoder. Model/paper-space entries are the documented
    // ownerless entmode forms and are safe aliases.
    return false;
  }
  if (object.m_blockOwnerHandle != DRW::NoHandle &&
      object.m_parentHandle != DRW::NoHandle &&
      object.m_blockOwnerHandle != object.m_parentHandle &&
      targetVersion < DRW::AC1021) {
    // The legacy layouts do not expose a validated owner bit range.
    return false;
  }
  return true;
}

bool isSunRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "SUN" || record.className == "AcDbSun";
}

bool isLightRawEntity(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.isEntity &&
         (record.recordName == "LIGHT" || record.className == "AcDbLight");
}

bool isNavisworksModelRawEntity(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.isEntity && (record.recordName == "NAVISWORKSMODEL" ||
                             record.className == "AcDbNavisworksModel");
}

bool isCameraRawEntity(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.isEntity &&
         (record.recordName == "CAMERA" || record.className == "AcDbCamera");
}

bool isNativeMetadataEntityRawObject(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::RawObjectRecord &raw) {
  if (raw.hasDataStorage || raw.handle == 0)
    return false;

  const auto isRetained = [handle = raw.handle](const auto &record) {
    return record.handle == handle &&
           record.replayState ==
               LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
  };
  if (isLightRawEntity(raw)) {
    return std::any_of(metadata.lights().cbegin(), metadata.lights().cend(),
                       isRetained);
  }
  if (isNavisworksModelRawEntity(raw)) {
    return std::any_of(metadata.navisworksModels().cbegin(),
                       metadata.navisworksModels().cend(), isRetained);
  }
  if (isCameraRawEntity(raw)) {
    return std::any_of(metadata.cameras().cbegin(), metadata.cameras().cend(),
                       isRetained);
  }
  const bool isSectionObject =
      raw.isEntity &&
      (raw.recordName == "SECTIONOBJECT" ||
       raw.recordName == "SECTION_OBJECT" || raw.className == "AcDbSection");
  return isSectionObject &&
         std::any_of(metadata.sectionObjects().cbegin(),
                     metadata.sectionObjects().cend(), isRetained);
}

bool isSunStudyRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_SunStudy::kDwgType ||
         record.recordName == "SUNSTUDY" ||
         record.recordName == "ACDBSUNSTUDY" ||
         record.className == "AcDbSunStudy";
}

bool isMotionPathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_MotionPath::kDwgClassNum ||
         record.objectType == DRW_MotionPath::kDwgType ||
         record.recordName == "MOTIONPATH" ||
         record.recordName == "ACDBMOTIONPATH" ||
         record.className == "AcDbMotionPath";
}

bool isCurvePathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_CurvePath::kDwgClassNum ||
         record.objectType == DRW_CurvePath::kDwgType ||
         record.recordName == "CURVEPATH" ||
         record.recordName == "ACDBCURVEPATH" ||
         record.className == "AcDbCurvePath";
}

bool isPointPathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_PointPath::kDwgClassNum ||
         record.objectType == DRW_PointPath::kDwgType ||
         record.recordName == "POINTPATH" ||
         record.recordName == "ACDBPOINTPATH" ||
         record.className == "AcDbPointPath";
}

bool isObjectPtrRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_ObjectPtr::kDwgClassNum ||
         record.objectType == DRW_ObjectPtr::kDwgType ||
         record.recordName == "OBJECT_PTR" ||
         record.recordName == "OBJECTPTR" ||
         record.recordName == "ACDBOBJECTPTR" ||
         record.className == "AcDbObjectPtr";
}

bool isPartialViewingIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_PartialViewingIndex::kDwgClassNum ||
         record.objectType == DRW_PartialViewingIndex::kDwgType ||
         record.recordName == "PARTIAL_VIEWING_INDEX" ||
         record.recordName == "PARTIALVIEWINGINDEX" ||
         record.recordName == "ACDBPARTIALVIEWINGINDEX" ||
         record.className == "AcDbPartialViewingIndex";
}

bool isRenderSettingsRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "RENDERENTRY" ||
         record.recordName == "RENDERENVIRONMENT" ||
         record.recordName == "RENDERGLOBAL" ||
         record.recordName == "ACDBRENDERENTRY" ||
         record.recordName == "ACDBRENDERENVIRONMENT" ||
         record.recordName == "ACDBRENDERGLOBAL" ||
         record.recordName == "RAPIDRTRENDERSETTINGS" ||
         record.recordName == "ACDBRAPIDRTRENDERSETTINGS" ||
         record.recordName == "MENTALRAYRENDERSETTINGS" ||
         record.recordName == "ACDBMENTALRAYRENDERSETTINGS" ||
         record.className == "AcDbRenderEntry" ||
         record.className == "AcDbRenderEnvironment" ||
         record.className == "AcDbRenderGlobal" ||
         record.className == "AcDbRapidRTRenderSettings" ||
         record.className == "AcDbMentalRayRenderSettings";
}

bool isVisualStyleRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_VisualStyle::kDwgClassNum ||
         record.recordName == "VISUALSTYLE" ||
         record.recordName == "ACDB_VISUALSTYLE_CLASS" ||
         record.className == "AcDbVisualStyle";
}

bool isTvDevicePropertiesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_TvDeviceProperties::kDwgClassNum ||
         record.recordName == "TVDEVICEPROPERTIES" ||
         record.className == "AcDbTvDeviceProperties";
}

bool isVxControlRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_VxControl::kDwgClassNum ||
         record.recordName == "VXCONTROL" ||
         record.recordName == "VX_CONTROL" ||
         record.className == "AcDbVxControl";
}

bool isVxTableRecordRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_VxTableRecord::kDwgClassNum ||
         record.recordName == "VXTABLERECORD" ||
         record.recordName == "VX_TABLE_RECORD" ||
         record.className == "AcDbVxTableRecord";
}

bool hasReplayableRawVxControl(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion) {
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        record.replayState ==
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
        isVxControlRawObject(record))
      return true;
  }
  return false;
}

bool hasReplayableRawVxTableRecord(const LC_DwgAdvancedMetadata &metadata,
                                   std::uint32_t handle,
                                   DRW::Version targetVersion) {
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        record.replayState ==
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
        isVxTableRecordRawObject(record))
      return true;
  }
  return false;
}

bool isMaterialRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "MATERIAL" || record.className == "AcDbMaterial";
}

bool isLightListRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "LIGHTLIST" ||
         record.recordName == "ACDBLIGHTLIST" ||
         record.className == "AcDbLightList";
}

bool isBackgroundRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_Background::kDwgClassNumSolid ||
         record.objectType == DRW_Background::kDwgClassNumGradient ||
         record.objectType == DRW_Background::kDwgClassNumGroundPlane ||
         record.objectType == DRW_Background::kDwgClassNumIbl ||
         record.objectType == DRW_Background::kDwgClassNumImage ||
         record.objectType == DRW_Background::kDwgClassNumSkylight ||
         record.recordName == "SOLIDBACKGROUND" ||
         record.recordName == "SOLID_BACKGROUND" ||
         record.recordName == "GRADIENTBACKGROUND" ||
         record.recordName == "GRADIENT_BACKGROUND" ||
         record.recordName == "GROUNDPLANEBACKGROUND" ||
         record.recordName == "GROUNDPLANE_BACKGROUND" ||
         record.recordName == "IMAGEBACKGROUND" ||
         record.recordName == "IMAGE_BACKGROUND" ||
         record.recordName == "IBLBACKGROUND" ||
         record.recordName == "IBL_BACKGROUND" ||
         record.recordName == "RAPIDRTRENDERENVIRONMENT" ||
         record.recordName == "SKYLIGHTBACKGROUND" ||
         record.recordName == "SKYLIGHT_BACKGROUND" ||
         record.className == "AcDbSolidBackground" ||
         record.className == "AcDbGradientBackground" ||
         record.className == "AcDbGroundPlaneBackground" ||
         record.className == "AcDbImageBackground" ||
         record.className == "AcDbIBLBackground" ||
         record.className == "AcDbSkyBackground";
}

bool isDimensionAssociationRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_DimensionAssociation::kDwgClassNum ||
         record.recordName == "DIMASSOC" || record.className == "AcDbDimAssoc";
}

bool isEvaluationGraphRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_EvaluationGraph::kDwgClassNum ||
         record.recordName == "EVALUATION_GRAPH" ||
         record.recordName == "ACAD_EVALUATION_GRAPH" ||
         record.className == "AcDbEvalGraph";
}

bool isBlockRepresentationDataRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_BlockRepresentationData::kDwgClassNum ||
         record.recordName == "BLOCKREPRESENTATIONDATA" ||
         record.recordName == "ACDB_BLOCKREPRESENTATION_DATA" ||
         record.className == "AcDbBlockRepresentationData";
}

// RASTERVARIABLES raw-object predicate.  Custom-class object (no fixed
// ODA type) — keyed on recordName/className per dwgreader's dispatch.
bool isRasterVariablesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "RASTERVARIABLES" ||
         record.className == "AcDbRasterVariables";
}

bool isWipeoutVariablesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "WIPEOUTVARIABLES" ||
         record.className == "AcDbWipeoutVariables";
}

// GEODATA raw-object predicate.  Custom-class (no fixed ODA type).
bool isGeoDataRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "GEODATA" || record.className == "AcDbGeoData";
}

// SPATIAL_FILTER raw-object predicate.  Custom-class (no fixed ODA type).
bool isSpatialFilterRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "SPATIAL_FILTER" ||
         record.className == "AcDbSpatialFilter";
}

// PR 8d.2a — five small no-storage OBJECTS families.  All custom-class
// (no fixed ODA type); recordName / className strings must match the
// dwgreader.cpp dispatch (case-sensitive).
bool isScaleRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "SCALE" || record.className == "AcDbScale";
}

bool isIDBufferRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "IDBUFFER" || record.className == "AcDbIdBuffer";
}

bool isLayerIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "LAYER_INDEX" ||
         record.className == "AcDbLayerIndex";
}

bool isSpatialIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "SPATIAL_INDEX" ||
         record.className == "AcDbSpatialIndex";
}

bool isDictionaryVarRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "DICTIONARYVAR" ||
         record.className == "AcDbDictionaryVar";
}

// PR 8d.2b — four larger no-storage OBJECTS families.  recordName /
// className strings must match dwgreader.cpp dispatch (case-sensitive).
bool isDictionaryWithDefaultRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "ACDBDICTIONARYWDFLT" ||
         record.recordName == "DICTIONARYWDFLT" ||
         record.className == "AcDbDictionaryWithDefault";
}

bool isSortEntsTableRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "SORTENTSTABLE" ||
         record.className == "AcDbSortentsTable";
}

bool hasReplayableRawSortEntsTable(
    const LC_DwgAdvancedMetadata &metadata, std::uint32_t handle,
    DRW::Version targetVersion) {
  return std::any_of(
      metadata.rawObjects().cbegin(), metadata.rawObjects().cend(),
      [handle, targetVersion](const auto &record) {
        return record.handle == handle && !record.isEntity &&
               record.isCustomClass && isSortEntsTableRawObject(record) &&
               record.version == targetVersion &&
               record.replayState ==
                   LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
               !record.rawBytes.empty() &&
               !isFixedStructuralDwgHandle(record.handle) &&
               LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
                   LC_DwgAdvancedMetadata::ReplayBlocker::None;
      });
}

bool isFieldListRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "FIELDLIST" &&
         record.className == "AcDbFieldList";
}

bool isFieldRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "FIELD" && record.className == "AcDbField";
}

bool isUnderlayDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "PDFDEFINITION" ||
         record.recordName == "DGNDEFINITION" ||
         record.recordName == "DWFDEFINITION" ||
         record.className == "AcDbPdfDefinition" ||
         record.className == "AcDbDgnDefinition" ||
         record.className == "AcDbDwfDefinition";
}

bool isPointCloudDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "POINTCLOUDDEFINITION" ||
         record.recordName == "POINTCLOUDDEFINITIONEX" ||
         record.recordName == "POINTCLOUDDEFREACTOR" ||
         record.recordName == "POINTCLOUDDEFREACTOREX" ||
         record.className == "AcDbPointCloudDef" ||
         record.className == "AcDbPointCloudDefEx" ||
         record.className == "AcDbPointCloudDefReactor" ||
         record.className == "AcDbPointCloudDefReactorEx";
}

bool isNavisworksModelDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "NAVISWORKSMODELDEF" ||
         record.className == "AcDbNavisworksModelDef";
}

bool isPointCloudColorMapRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.recordName == "POINTCLOUDCOLORMAP" ||
         record.className == "AcDbPointCloudColorMap";
}

bool isSectionRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.objectType == DRW_Section::kDwgClassNumManager ||
         record.objectType == DRW_Section::kDwgClassNumSettings ||
         record.recordName == "SECTION_MANAGER" ||
         record.recordName == "SECTIONMANAGER" ||
         record.recordName == "SECTION_SETTINGS" ||
         record.recordName == "SECTIONSETTINGS" ||
         record.className == "AcDbSectionManager" ||
         record.className == "AcDbSectionSettings";
}

bool isSectionObjectRawEntity(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return record.isEntity && (record.recordName == "SECTIONOBJECT" ||
                             record.recordName == "SECTION_OBJECT" ||
                             record.className == "AcDbSection");
}

bool hasReplayableSectionObject(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle) {
  if (handle == 0)
    return false;
  return std::any_of(
      metadata.sectionObjects().cbegin(), metadata.sectionObjects().cend(),
      [handle](const auto &record) {
        return record.handle == handle &&
               record.replayState ==
                   LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
      });
}

bool hasReplayableRawMLeaderStyle(const LC_DwgAdvancedMetadata &metadata,
                                  std::uint32_t handle,
                                  DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isMLeaderStyleRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

bool hasReplayableRawSunStudy(const LC_DwgAdvancedMetadata &metadata,
                              std::uint32_t handle,
                              DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isSunStudyRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

bool hasReplayableRawMotionPath(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle,
                                DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isMotionPathRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawCurvePath(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isCurvePathRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawPointPath(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isPointPathRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawObjectPtr(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isObjectPtrRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawPartialViewingIndex(const LC_DwgAdvancedMetadata &metadata,
                                         std::uint32_t handle,
                                         DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isPartialViewingIndexRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawRenderSettings(const LC_DwgAdvancedMetadata &metadata,
                                    std::uint32_t handle,
                                    DRW_RenderSettings::Kind kind,
                                    DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  const auto matchesKind =
      [kind](const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
        switch (kind) {
        case DRW_RenderSettings::Settings:
          return record.recordName == "RENDERSETTINGS" ||
                 record.recordName == "ACDBRENDERSETTINGS" ||
                 record.className == "AcDbRenderSettings";
        case DRW_RenderSettings::Entry:
          return record.recordName == "RENDERENTRY" ||
                 record.recordName == "ACDBRENDERENTRY" ||
                 record.className == "AcDbRenderEntry";
        case DRW_RenderSettings::Environment:
          return record.recordName == "RENDERENVIRONMENT" ||
                 record.recordName == "ACDBRENDERENVIRONMENT" ||
                 record.className == "AcDbRenderEnvironment";
        case DRW_RenderSettings::Global:
          return record.recordName == "RENDERGLOBAL" ||
                 record.recordName == "ACDBRENDERGLOBAL" ||
                 record.className == "AcDbRenderGlobal";
        case DRW_RenderSettings::RapidRT:
          return record.recordName == "RAPIDRTRENDERSETTINGS" ||
                 record.recordName == "ACDBRAPIDRTRENDERSETTINGS" ||
                 record.className == "AcDbRapidRTRenderSettings";
        case DRW_RenderSettings::MentalRay:
          return record.recordName == "MENTALRAYRENDERSETTINGS" ||
                 record.recordName == "ACDBMENTALRAYRENDERSETTINGS" ||
                 record.className == "AcDbMentalRayRenderSettings";
        default:
          return false;
        }
      };
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        matchesKind(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawVisualStyle(const LC_DwgAdvancedMetadata &metadata,
                                 std::uint32_t handle,
                                 DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isVisualStyleRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None)
      return true;
  }
  return false;
}

bool hasReplayableRawMaterial(const LC_DwgAdvancedMetadata &metadata,
                              std::uint32_t handle,
                              DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isMaterialRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

bool hasReplayableRawSpatialIndex(const LC_DwgAdvancedMetadata &metadata,
                                  std::uint32_t handle,
                                  DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isSpatialIndexRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

bool hasReplayableRawBackground(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle,
                                DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isBackgroundRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

bool isRawViewportEntityHeaderControl(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record) {
  return !record.isEntity &&
         record.objectType == DRW_ViewportEntityHeader::kDwgControlType &&
         record.handle == DRW_ViewportEntityHeader::kDwgControlHandle;
}

DRW_UnderlayDefinition underlayDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::UnderlayDefinitionRecord &record) {
  DRW_UnderlayDefinition definition;
  definition.handle = record.handle;
  definition.parentHandle = record.parentHandle;
  definition.appData = record.appData;
  restoreTableEntryExtData(definition, record.extData);
  definition.kind = static_cast<DRW_UnderlayDefinition::Kind>(record.kind);
  definition.filename = record.path;
  definition.sheetName = record.sheetName;
  definition.reactorHandles = record.reactorHandles;
  definition.xDictHandle = record.xDictHandle;
  definition.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return definition;
}

DRW_PointCloudDef pointCloudDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::PointCloudDefinitionRecord &record) {
  DRW_PointCloudDef definition;
  definition.handle = record.handle;
  definition.parentHandle = record.parentHandle;
  definition.appData = record.appData;
  restoreTableEntryExtData(definition, record.extData);
  definition.m_kind = static_cast<DRW_PointCloudDef::Kind>(record.kind);
  definition.m_classVersion = record.classVersion;
  definition.m_sourceFilename = record.sourceFilename;
  definition.m_isLoaded = record.isLoaded;
  definition.m_pointCount = record.pointCount;
  definition.m_extentsMin = record.extentsMin;
  definition.m_extentsMax = record.extentsMax;
  definition.reactorHandles = record.reactorHandles;
  definition.xDictHandle = record.xDictHandle;
  definition.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return definition;
}

DRW_NavisworksModelDef navisworksModelDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::NavisworksModelDefinitionRecord &record) {
  DRW_NavisworksModelDef definition;
  definition.handle = record.handle;
  definition.parentHandle = record.parentHandle;
  definition.appData = record.appData;
  restoreTableEntryExtData(definition, record.extData);
  definition.m_flags = record.flags;
  definition.m_path = record.path;
  definition.m_status = record.status;
  definition.m_minExtent = record.minExtent;
  definition.m_maxExtent = record.maxExtent;
  definition.m_hostDrawingVisibility = record.hostDrawingVisibility;
  definition.reactorHandles = record.reactorHandles;
  definition.xDictHandle = record.xDictHandle;
  definition.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return definition;
}

DRW_PointCloudColorMap pointCloudColorMapFromMetadata(
    const LC_DwgAdvancedMetadata::PointCloudColorMapRecord &record) {
  DRW_PointCloudColorMap colorMap;
  colorMap.handle = record.handle;
  colorMap.parentHandle = record.parentHandle;
  colorMap.appData = record.appData;
  restoreTableEntryExtData(colorMap, record.extData);
  colorMap.m_classVersion = record.classVersion;
  colorMap.m_defaultIntensityColorScheme = record.defaultIntensityColorScheme;
  colorMap.m_defaultElevationColorScheme = record.defaultElevationColorScheme;
  colorMap.m_defaultClassificationColorScheme =
      record.defaultClassificationColorScheme;
  colorMap.m_colorRampCount = record.declaredColorRampCount;
  colorMap.m_classificationColorRampCount =
      record.declaredClassificationColorRampCount;
  const auto copyRamps = [](const auto &source, auto &destination) {
    destination.reserve(source.size());
    for (const auto &ramp : source) {
      DRW_PointCloudColorMapRamp copied;
      copied.m_classVersion = ramp.classVersion;
      copied.m_rampCount = ramp.declaredColorCount;
      copied.m_colorSchemes = ramp.colorSchemes;
      destination.push_back(std::move(copied));
    }
  };
  copyRamps(record.colorRamps, colorMap.m_colorRamps);
  copyRamps(record.classificationColorRamps,
            colorMap.m_classificationColorRamps);
  colorMap.reactorHandles = record.reactorHandles;
  colorMap.xDictHandle = record.xDictHandle;
  colorMap.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                   record.hasDsData);
  return colorMap;
}

DRW_RasterVariables rasterVariablesFromMetadata(
    const LC_DwgAdvancedMetadata::RasterVariablesRecord &record) {
  DRW_RasterVariables rv;
  rv.handle = record.handle;
  rv.parentHandle = record.parentHandle;
  rv.appData = record.appData;
  restoreTableEntryExtData(rv, record.extData);
  rv.m_classVersion = record.classVersion;
  rv.m_imageFrame = record.imageFrame;
  rv.m_imageQuality = record.imageQuality;
  rv.m_units = record.units;
  rv.reactorHandles = record.reactorHandles;
  rv.xDictHandle = record.xDictHandle;
  rv.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return rv;
}

DRW_GeoData
geoDataFromMetadata(const LC_DwgAdvancedMetadata::GeoDataRecord &record) {
  DRW_GeoData gd;
  gd.handle = record.handle;
  gd.parentHandle = record.parentHandle;
  gd.appData = record.appData;
  restoreTableEntryExtData(gd, record.extData);
  gd.reactorHandles = record.reactorHandles;
  gd.xDictHandle = record.xDictHandle;
  gd.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  gd.m_hostBlockHandle = record.hostBlockHandle;
  gd.m_version = record.version;
  gd.m_coordinatesType = record.coordinatesType;
  gd.m_horizontalUnits = record.horizontalUnits;
  gd.m_verticalUnits = record.verticalUnits;
  gd.m_horizontalUnitScale = record.horizontalUnitScale;
  gd.m_verticalUnitScale = record.verticalUnitScale;
  gd.m_coordinateSystemDefinition = record.coordinateSystemDefinition;
  gd.m_geoRssTag = record.geoRssTag;
  gd.m_designPoint = record.designPoint;
  gd.m_referencePoint = record.referencePoint;
  gd.m_upDirection = record.upDirection;
  gd.m_northDirection = record.northDirection;
  gd.m_scaleEstimationMethod = record.scaleEstimationMethod;
  gd.m_userSpecifiedScaleFactor = record.userSpecifiedScaleFactor;
  gd.m_enableSeaLevelCorrection = record.enableSeaLevelCorrection;
  gd.m_seaLevelElevation = record.seaLevelElevation;
  gd.m_coordinateProjectionRadius = record.coordinateProjectionRadius;
  gd.m_observationFromTag = record.observationFromTag;
  gd.m_observationToTag = record.observationToTag;
  gd.m_observationCoverageTag = record.observationCoverageTag;
  gd.m_points.reserve(record.meshPoints.size());
  for (const auto &mp : record.meshPoints) {
    DRW_GeoMeshPoint point;
    point.m_source = mp.source;
    point.m_destination = mp.destination;
    gd.m_points.push_back(point);
  }
  gd.m_faces.reserve(record.meshFaces.size());
  for (const auto &mf : record.meshFaces) {
    DRW_GeoMeshFace face;
    face.m_index1 = mf.index1;
    face.m_index2 = mf.index2;
    face.m_index3 = mf.index3;
    gd.m_faces.push_back(face);
  }
  return gd;
}

DRW_SpatialFilter spatialFilterFromMetadata(
    const LC_DwgAdvancedMetadata::SpatialFilterRecord &record) {
  DRW_SpatialFilter sf;
  sf.handle = record.handle;
  sf.parentHandle = record.parentHandle;
  sf.appData = record.appData;
  restoreTableEntryExtData(sf, record.extData);
  sf.reactorHandles = record.reactorHandles;
  sf.xDictHandle = record.xDictHandle;
  sf.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  sf.m_boundaryPoints = record.boundaryPoints;
  sf.m_normal = record.normal;
  sf.m_origin = record.origin;
  sf.m_displayBoundary = record.displayBoundary;
  sf.m_clipFrontPlane = record.clipFrontPlane;
  sf.m_clipBackPlane = record.clipBackPlane;
  sf.m_frontDistance = record.frontDistance;
  sf.m_backDistance = record.backDistance;
  sf.m_inverseInsertTransform = record.inverseInsertTransform;
  sf.m_insertTransform = record.insertTransform;
  return sf;
}

// PR 8d.2a — five small no-storage OBJECTS families.  Flat field-copy
// builders matching the addX captures above.
DRW_Scale scaleFromMetadata(const LC_DwgAdvancedMetadata::ScaleRecord &record) {
  DRW_Scale s;
  s.handle = record.handle;
  s.parentHandle = record.parentHandle;
  s.appData = record.appData;
  restoreTableEntryExtData(s, record.extData);
  s.reactorHandles = record.reactorHandles;
  s.xDictHandle = record.xDictHandle;
  s.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                            record.hasDsData);
  s.name = record.name;
  s.flag = record.flag;
  s.paperUnits = record.paperUnits;
  s.drawingUnits = record.drawingUnits;
  s.isUnitScale = record.isUnitScale;
  return s;
}

DRW_WipeoutVariables wipeoutVariablesFromMetadata(
    const LC_DwgAdvancedMetadata::WipeoutVariablesRecord &record) {
  DRW_WipeoutVariables w;
  w.handle = record.handle;
  w.parentHandle = record.parentHandle;
  w.appData = record.appData;
  restoreTableEntryExtData(w, record.extData);
  w.m_displayFrame = static_cast<std::uint16_t>(record.displayFrame);
  w.reactorHandles = record.reactorHandles;
  w.xDictHandle = record.xDictHandle;
  w.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                            record.hasDsData);
  return w;
}

DRW_IDBuffer
idBufferFromMetadata(const LC_DwgAdvancedMetadata::IDBufferRecord &record) {
  DRW_IDBuffer b;
  b.handle = record.handle;
  b.parentHandle = record.parentHandle;
  b.appData = record.appData;
  restoreTableEntryExtData(b, record.extData);
  b.reactorHandles = record.reactorHandles;
  b.xDictHandle = record.xDictHandle;
  b.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                            record.hasDsData);
  b.classVersion = record.classVersion;
  b.objIds = record.objIds;
  return b;
}

DRW_LayerIndex
layerIndexFromMetadata(const LC_DwgAdvancedMetadata::LayerIndexRecord &record) {
  DRW_LayerIndex li;
  li.handle = record.handle;
  li.parentHandle = record.parentHandle;
  li.appData = record.appData;
  restoreTableEntryExtData(li, record.extData);
  li.timestamp1 = record.timestamp1;
  li.timestamp2 = record.timestamp2;
  li.entries.reserve(record.entries.size());
  for (const auto &er : record.entries) {
    DRW_LayerIndexEntry e;
    e.indexLong = er.indexLong;
    e.name = er.name;
    e.entryHandle = er.entryHandle;
    li.entries.push_back(std::move(e));
  }
  li.reactorHandles = record.reactorHandles;
  li.xDictHandle = record.xDictHandle;
  li.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return li;
}

DRW_SpatialIndex spatialIndexFromMetadata(
    const LC_DwgAdvancedMetadata::SpatialIndexRecord &record) {
  DRW_SpatialIndex si;
  si.handle = record.handle;
  si.parentHandle = record.parentHandle;
  si.appData = record.appData;
  restoreTableEntryExtData(si, record.extData);
  si.timestamp1 = record.timestamp1;
  si.timestamp2 = record.timestamp2;
  si.reactorHandles = record.reactorHandles;
  si.xDictHandle = record.xDictHandle;
  si.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return si;
}

DRW_DictionaryVar dictionaryVarFromMetadata(
    const LC_DwgAdvancedMetadata::DictionaryVarRecord &record) {
  DRW_DictionaryVar dv;
  dv.handle = record.handle;
  dv.parentHandle = record.parentHandle;
  dv.appData = record.appData;
  restoreTableEntryExtData(dv, record.extData);
  dv.m_schema = record.schema;
  dv.m_value = record.value;
  dv.reactorHandles = record.reactorHandles;
  dv.xDictHandle = record.xDictHandle;
  dv.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return dv;
}

// PR 8d.2b — four larger no-storage OBJECTS families.  Flat field-copy
// builders matching the addX captures above.
DRW_DictionaryWithDefault dictionaryWithDefaultFromMetadata(
    const LC_DwgAdvancedMetadata::DictionaryWithDefaultRecord &record) {
  DRW_DictionaryWithDefault dwd;
  dwd.handle = record.handle;
  dwd.parentHandle = record.parentHandle;
  dwd.appData = record.appData;
  restoreTableEntryExtData(dwd, record.extData);
  dwd.cloning = record.cloning;
  dwd.hardOwner = record.hardOwner;
  dwd.name = record.name;
  dwd.m_entries.reserve(record.entries.size());
  for (const auto &er : record.entries) {
    DRW_Dictionary::Entry entry;
    entry.m_name = er.name;
    entry.m_handle = er.handle;
    dwd.m_entries.push_back(std::move(entry));
  }
  dwd.m_defaultEntryHandle = record.defaultEntryHandle;
  dwd.reactorHandles = record.reactorHandles;
  dwd.xDictHandle = record.xDictHandle;
  dwd.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                              record.hasDsData);
  return dwd;
}

bool canWriteDwgDictionaryWithDefaultRecord(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::DictionaryWithDefaultRecord &record,
    DRW::Version version) {
  const DRW_DictionaryWithDefault dictionary =
      dictionaryWithDefaultFromMetadata(record);
  const auto sourceAuthorization =
      metadata.authorizeDwgDictionaryWithDefaultSource(record);
  return record.typedPayloadComplete &&
         !hasDxfTableAppDataUnsupportedByDwg(dictionary) &&
         dictionary.isDwgPayloadValid(version) &&
         (sourceAuthorization.status ==
              LC_DwgAdvancedMetadata::
                  DwgDictionaryWithDefaultSourceAuthorizationStatus::
                      NotDwgSource ||
          sourceAuthorization.authorized());
}

DRW_SortEntsTable sortEntsTableFromMetadata(
    const LC_DwgAdvancedMetadata::SortEntsTableRecord &record) {
  DRW_SortEntsTable se;
  se.handle = record.handle;
  se.parentHandle = record.parentHandle;
  se.appData = record.appData;
  restoreTableEntryExtData(se, record.extData);
  se.m_sortHandles = record.sortHandles;
  se.m_blockOwnerHandle = record.blockOwnerHandle;
  se.m_entityHandles = record.entityHandles;
  se.reactorHandles = record.reactorHandles;
  se.xDictHandle = record.xDictHandle;
  se.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                             record.hasDsData);
  return se;
}

DRW_Sun sunFromMetadata(const LC_DwgAdvancedMetadata::SunRecord &record) {
  DRW_Sun sun;
  sun.handle = record.handle;
  sun.parentHandle = record.parentHandle;
  sun.appData = record.appData;
  restoreTableEntryExtData(sun, record.extData);
  sun.m_classVersion = record.classVersion;
  sun.m_isOn = record.isOn;
  sun.m_color = record.color;
  sun.m_intensity = record.intensity;
  sun.m_hasShadow = record.hasShadow;
  sun.m_julianDay = record.julianDay;
  sun.m_milliseconds = record.milliseconds;
  sun.m_isDaylightSavings = record.isDaylightSavings;
  sun.m_shadowType = record.shadowType;
  sun.m_shadowMapSize = record.shadowMapSize;
  sun.m_shadowSoftness = record.shadowSoftness;
  sun.reactorHandles = record.reactorHandles;
  sun.xDictHandle = record.xDictHandle;
  sun.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                              record.hasDsData);
  return sun;
}

DRW_TvDeviceProperties tvDevicePropertiesFromMetadata(
    const LC_DwgAdvancedMetadata::TvDevicePropertiesRecord &record) {
  DRW_TvDeviceProperties properties;
  properties.handle = record.handle;
  properties.parentHandle = record.parentHandle;
  properties.flags = record.flags;
  properties.maxRegenThreads = record.maxRegenThreads;
  properties.useLutPalette = record.useLutPalette;
  properties.alternateHighlight = record.alternateHighlight;
  properties.alternateHighlightColor = record.alternateHighlightColor;
  properties.geometryShaderUsage = record.geometryShaderUsage;
  properties.blendingMode = record.blendingMode;
  properties.antialiasingLevel = record.antialiasingLevel;
  properties.valueBd2 = record.valueBd2;
  properties.appData = record.appData;
  restoreTableEntryExtData(properties, record.extData);
  properties.reactorHandles = record.reactorHandles;
  properties.xDictHandle = record.xDictHandle;
  properties.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return properties;
}

DRW_VxControl
vxControlFromMetadata(const LC_DwgAdvancedMetadata::VxControlRecord &record) {
  DRW_VxControl control;
  control.handle = record.handle;
  control.parentHandle = record.parentHandle;
  control.appData = record.appData;
  restoreTableEntryExtData(control, record.extData);
  control.classVersion = record.classVersion;
  control.flags = record.flags;
  control.recordHandles = record.recordHandles;
  if (record.rawDataValid)
    (void)control.setDwgRawData(record.rawData, record.rawDataBitSize,
                                record.rawDataVersion);
  control.reactorHandles = record.reactorHandles;
  control.xDictHandle = record.xDictHandle;
  control.setDwgCommonObjectState(
      static_cast<std::int32_t>(record.reactorHandles.size()), record.xDictFlag,
      record.hasDsData);
  return control;
}

DRW_VxTableRecord vxTableRecordFromMetadata(
    const LC_DwgAdvancedMetadata::VxTableRecordRecord &record) {
  DRW_VxTableRecord tableRecord;
  tableRecord.handle = record.handle;
  tableRecord.parentHandle = record.parentHandle;
  tableRecord.appData = record.appData;
  restoreTableEntryExtData(tableRecord, record.extData);
  tableRecord.name = record.name;
  tableRecord.classVersion = record.classVersion;
  tableRecord.flags = record.flags;
  if (record.rawDataValid)
    (void)tableRecord.setDwgRawData(record.rawData, record.rawDataBitSize,
                                    record.rawDataVersion);
  tableRecord.reactorHandles = record.reactorHandles;
  tableRecord.xDictHandle = record.xDictHandle;
  tableRecord.setDwgCommonObjectState(
      static_cast<std::int32_t>(record.reactorHandles.size()), record.xDictFlag,
      record.hasDsData);
  return tableRecord;
}

DRW_Background
backgroundFromMetadata(const LC_DwgAdvancedMetadata::BackgroundRecord &record) {
  DRW_Background background;
  background.handle = record.handle;
  background.parentHandle = record.parentHandle;
  background.appData = record.appData;
  restoreTableEntryExtData(background, record.extData);
  background.m_kind = record.kind;
  background.m_classVersion = record.classVersion;
  background.m_solidColor = record.solidColor;
  background.m_colorTop = record.colorTop;
  background.m_colorMiddle = record.colorMiddle;
  background.m_colorBottom = record.colorBottom;
  background.m_horizon = record.horizon;
  background.m_height = record.height;
  background.m_rotation = record.rotation;
  background.m_colorSkyZenith = record.colorSkyZenith;
  background.m_colorSkyHorizon = record.colorSkyHorizon;
  background.m_colorUndergroundHorizon = record.colorUndergroundHorizon;
  background.m_colorUndergroundAzimuth = record.colorUndergroundAzimuth;
  background.m_colorNear = record.colorNear;
  background.m_colorFar = record.colorFar;
  background.m_fileName = record.fileName;
  background.m_fitToScreen = record.fitToScreen;
  background.m_maintainAspect = record.maintainAspect;
  background.m_useTiling = record.useTiling;
  background.m_offset = record.offset;
  background.m_scale = record.scale;
  background.m_iblName = record.iblName;
  background.m_enabled = record.enabled;
  background.m_displayImage = record.displayImage;
  background.m_secondaryBackgroundHandle = record.secondaryBackgroundHandle;
  background.m_sunHandle = record.sunHandle;
  background.reactorHandles = record.reactorHandles;
  background.xDictHandle = record.xDictHandle;
  background.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                     record.hasDsData);
  return background;
}

DRW_Material
materialFromMetadata(const LC_DwgAdvancedMetadata::MaterialRecord &record) {
  DRW_Material material;
  material.handle = record.handle;
  material.parentHandle = record.parentHandle;
  material.m_name = record.name;
  material.m_description = record.description;
  material.appData = record.appData;
  restoreTableEntryExtData(material, record.extData);
  material.reactorHandles = record.reactorHandles;
  material.xDictHandle = record.xDictHandle;
  material.setDwgCommonObjectState(
      static_cast<std::int32_t>(record.reactorHandles.size()), record.xDictFlag,
      record.hasDsData);
  if (record.rawDataValid)
    (void)material.setDwgRawData(record.rawData, record.rawDataBitSize,
                                 record.rawDataVersion);
  return material;
}

DRW_LightList
lightListFromMetadata(const LC_DwgAdvancedMetadata::LightListRecord &record) {
  DRW_LightList lightList;
  lightList.handle = record.handle;
  lightList.parentHandle = record.parentHandle;
  lightList.m_classVersion = record.classVersion;
  lightList.m_lightCount = record.lightCount;
  lightList.appData = record.appData;
  restoreTableEntryExtData(lightList, record.extData);
  lightList.reactorHandles = record.reactorHandles;
  lightList.xDictHandle = record.xDictHandle;
  lightList.setDwgCommonObjectState(
      static_cast<std::int32_t>(record.reactorHandles.size()), record.xDictFlag,
      record.hasDsData);
  lightList.m_lights.reserve(record.lights.size());
  for (const auto &source : record.lights) {
    DRW_LightListEntry light;
    light.m_handle = source.handle;
    light.m_name = source.name;
    lightList.m_lights.push_back(std::move(light));
  }
  return lightList;
}

DRW_VisualStyle visualStyleFromMetadata(
    const LC_DwgAdvancedMetadata::VisualStyleRecord &record) {
  DRW_VisualStyle style;
  style.handle = record.handle;
  style.parentHandle = record.parentHandle;
  style.appData = record.appData;
  restoreTableEntryExtData(style, record.extData);
  style.name = record.name;
  style.desc = record.description;
  style.type = record.type;
  style.m_body = record.body;
  style.m_bodyDecoded = record.bodyDecoded;
  style.reactorHandles = record.reactorHandles;
  style.xDictHandle = record.xDictHandle;
  style.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  return style;
}

DRW_RenderSettings renderSettingsFromMetadata(
    const LC_DwgAdvancedMetadata::RenderSettingsRecord &record) {
  DRW_RenderSettings settings;
  settings.handle = record.handle;
  settings.parentHandle = record.parentHandle;
  settings.appData = record.appData;
  restoreTableEntryExtData(settings, record.extData);
  settings.m_kind = record.kind;
  settings.m_classVersion = record.classVersion;
  settings.m_name = record.name;
  settings.m_longs = record.longs;
  settings.m_strings = record.strings;
  settings.m_bools = record.bools;
  settings.m_shorts = record.shorts;
  settings.m_bytes = record.bytes;
  settings.m_doubles = record.doubles;
  settings.m_fogEnabled = record.fogEnabled;
  settings.m_fogBackgroundEnabled = record.fogBackgroundEnabled;
  settings.m_backfacesEnabled = record.backfacesEnabled;
  settings.m_environmentImageEnabled = record.environmentImageEnabled;
  settings.m_environmentImageFilename = record.environmentImageFilename;
  settings.m_description = record.description;
  settings.m_displayIndex = record.displayIndex;
  settings.m_hasPredefined = record.hasPredefined;
  settings.m_hasPredefinedPresent = record.hasPredefinedPresent;
  settings.m_fogColorR = record.fogColorR;
  settings.m_fogColorG = record.fogColorG;
  settings.m_fogColorB = record.fogColorB;
  settings.m_fogDensityNear = record.fogDensityNear;
  settings.m_fogDensityFar = record.fogDensityFar;
  settings.m_fogDistanceNear = record.fogDistanceNear;
  settings.m_fogDistanceFar = record.fogDistanceFar;
  settings.m_procedure = record.procedure;
  settings.m_destination = record.destination;
  settings.reactorHandles = record.reactorHandles;
  settings.xDictHandle = record.xDictHandle;
  settings.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                   record.hasDsData);
  if (record.rawDataValid)
    (void)settings.setDwgRawData(record.rawData, record.rawDataBitSize,
                                 record.rawDataVersion);
  return settings;
}

DRW_SunStudy
sunStudyFromMetadata(const LC_DwgAdvancedMetadata::SunStudyRecord &record) {
  DRW_SunStudy study;
  study.handle = record.handle;
  study.parentHandle = record.parentHandle;
  study.appData = record.appData;
  restoreTableEntryExtData(study, record.extData);
  study.m_classVersion = record.classVersion;
  study.m_setupName = record.setupName;
  study.m_description = record.description;
  study.m_sheetSetName = record.sheetSetName;
  study.m_sheetSubsetName = record.sheetSubsetName;
  study.m_outputType = record.outputType;
  study.m_useSubset = record.useSubset;
  study.m_selectDatesFromCalendar = record.selectDatesFromCalendar;
  study.m_selectRangeOfDates = record.selectRangeOfDates;
  study.m_lockViewports = record.lockViewports;
  study.m_labelViewports = record.labelViewports;
  study.m_startTime = record.startTime;
  study.m_endTime = record.endTime;
  study.m_interval = record.interval;
  study.m_shadePlotType = record.shadePlotType;
  study.m_viewportCount = record.viewportCount;
  study.m_rowCount = record.rowCount;
  study.m_columnCount = record.columnCount;
  study.m_spacing = record.spacing;
  study.m_dates = record.dates;
  study.m_hours = record.hours;
  study.m_pageSetupWizardHandle = record.pageSetupWizardHandle;
  study.m_viewHandle = record.viewHandle;
  study.m_visualStyleHandle = record.visualStyleHandle;
  study.m_textStyleHandle = record.textStyleHandle;
  study.reactorHandles = record.reactorHandles;
  study.xDictHandle = record.xDictHandle;
  study.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  return study;
}

DRW_MotionPath
motionPathFromMetadata(const LC_DwgAdvancedMetadata::MotionPathRecord &record) {
  DRW_MotionPath path;
  path.handle = record.handle;
  path.parentHandle = record.parentHandle;
  path.appData = record.appData;
  restoreTableEntryExtData(path, record.extData);
  path.m_classVersion = record.classVersion;
  path.m_cameraPathHandle = record.cameraPathHandle;
  path.m_targetPathHandle = record.targetPathHandle;
  path.m_viewTableHandle = record.viewTableHandle;
  path.m_frames = record.frames;
  path.m_frameRate = record.frameRate;
  path.m_cornerDeceleration = record.cornerDeceleration;
  path.reactorHandles = record.reactorHandles;
  path.xDictHandle = record.xDictHandle;
  path.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                               record.hasDsData);
  return path;
}

DRW_CurvePath
curvePathFromMetadata(const LC_DwgAdvancedMetadata::CurvePathRecord &record) {
  DRW_CurvePath path;
  path.handle = record.handle;
  path.parentHandle = record.parentHandle;
  path.appData = record.appData;
  restoreTableEntryExtData(path, record.extData);
  path.m_classVersion = record.classVersion;
  path.m_entityHandle = record.entityHandle;
  path.reactorHandles = record.reactorHandles;
  path.xDictHandle = record.xDictHandle;
  path.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                               record.hasDsData);
  return path;
}

DRW_PointPath
pointPathFromMetadata(const LC_DwgAdvancedMetadata::PointPathRecord &record) {
  DRW_PointPath path;
  path.handle = record.handle;
  path.parentHandle = record.parentHandle;
  path.appData = record.appData;
  restoreTableEntryExtData(path, record.extData);
  path.m_classVersion = record.classVersion;
  path.m_point = record.point;
  path.reactorHandles = record.reactorHandles;
  path.xDictHandle = record.xDictHandle;
  path.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                               record.hasDsData);
  return path;
}

DRW_ObjectPtr
objectPtrFromMetadata(const LC_DwgAdvancedMetadata::ObjectPtrRecord &record) {
  DRW_ObjectPtr object;
  object.handle = record.handle;
  object.parentHandle = record.parentHandle;
  object.appData = record.appData;
  restoreTableEntryExtData(object, record.extData);
  object.reactorHandles = record.reactorHandles;
  object.xDictHandle = record.xDictHandle;
  object.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                 record.hasDsData);
  return object;
}

DRW_PartialViewingIndex partialViewingIndexFromMetadata(
    const LC_DwgAdvancedMetadata::PartialViewingIndexRecord &record) {
  DRW_PartialViewingIndex index;
  index.handle = record.handle;
  index.parentHandle = record.parentHandle;
  index.appData = record.appData;
  restoreTableEntryExtData(index, record.extData);
  index.m_entryCount = static_cast<std::uint32_t>(record.entries.size());
  index.m_hasEntries = record.hasEntries && !record.entries.empty();
  index.m_entries = record.entries;
  index.reactorHandles = record.reactorHandles;
  index.xDictHandle = record.xDictHandle;
  index.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  return index;
}

DRW_DbColor
dbColorFromMetadata(const LC_DwgAdvancedMetadata::DbColorRecord &record) {
  DRW_DbColor color;
  color.handle = record.handle;
  color.parentHandle = record.parentHandle;
  color.appData = record.appData;
  restoreTableEntryExtData(color, record.extData);
  color.reactorHandles = record.reactorHandles;
  color.xDictHandle = record.xDictHandle;
  color.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                record.hasDsData);
  color.name = record.name;
  color.rgb = record.rgb;
  color.colorIndex = record.colorIndex;
  color.colorMethod = record.colorMethod;
  color.bookName = record.bookName;
  return color;
}

DRW_DimensionAssociation dimensionAssociationFromMetadata(
    const LC_DwgAdvancedMetadata::DimensionAssociationRecord &record) {
  DRW_DimensionAssociation association;
  association.handle = record.handle;
  association.parentHandle = record.parentHandle;
  association.appData = record.appData;
  restoreTableEntryExtData(association, record.extData);
  association.reactorHandles = record.reactorHandles;
  association.xDictHandle = record.xDictHandle;
  association.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                      record.hasDsData);
  association.m_dimensionHandle = record.dimensionHandle;
  association.m_associativityFlags = record.associativityFlags;
  association.m_isTransSpace = record.isTransSpace;
  association.m_rotatedDimensionType = record.rotatedDimensionType;
  association.m_osnapRefs = record.osnapRefs;
  association.m_hasUnrepresentableDetail = record.hasUnrepresentableDetail;
  return association;
}

bool canWriteNativeDimensionAssociation(
    const DRW_DimensionAssociation &association) {
  if ((association.m_associativityFlags & ~0x0Fu) != 0 ||
      association.m_osnapRefs.size() > 4 ||
      association.m_hasUnrepresentableDetail)
    return false;

  std::size_t activeSlots = 0;
  for (std::uint32_t flag = 1; flag <= 8; flag <<= 1) {
    if ((association.m_associativityFlags & flag) != 0)
      ++activeSlots;
  }
  return activeSlots == association.m_osnapRefs.size() &&
         std::all_of(association.m_osnapRefs.begin(),
                     association.m_osnapRefs.end(),
                     [](const DRW_DimensionAssociationOsnapRef &ref) {
                       return ref.m_objectOsnapType == 0;
                     });
}

DRW_BlockRepresentationData blockRepresentationFromMetadata(
    const LC_DwgAdvancedMetadata::BlockRepresentationRecord &record) {
  DRW_BlockRepresentationData data;
  data.handle = record.handle;
  data.parentHandle = record.parentHandle;
  data.appData = record.appData;
  restoreTableEntryExtData(data, record.extData);
  data.reactorHandles = record.reactorHandles;
  data.xDictHandle = record.xDictHandle;
  data.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                               record.hasDsData);
  data.m_flag = record.flag;
  data.m_blockHandle = record.blockHandle;
  return data;
}

DRW_Section
sectionFromMetadata(const LC_DwgAdvancedMetadata::SectionRecord &record) {
  DRW_Section section;
  section.handle = record.handle;
  section.parentHandle = record.parentHandle;
  section.appData = record.appData;
  restoreTableEntryExtData(section, record.extData);
  section.reactorHandles = record.reactorHandles;
  section.xDictHandle = record.xDictHandle;
  section.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                  record.hasDsData);
  if (record.rawDataValid)
    (void)section.setDwgRawData(record.rawData, record.rawDataBitSize,
                                record.rawDataVersion);
  section.m_kind = record.kind;
  section.m_isLive = record.isLive;
  section.m_sectionCount = record.sectionCount;
  section.m_sectionHandles = record.sectionHandles;
  section.m_classVersion = record.classVersion;
  section.m_sectionType = record.sectionType;
  section.m_generationOptions = record.generationOptions;
  section.m_currentType = record.currentType;
  section.m_typeCount = record.typeCount;
  section.m_types = record.types;
  section.m_sourceHandle = record.sourceHandle;
  section.m_destinationBlockHandle = record.destinationBlockHandle;
  section.m_destinationFileHandle = record.destinationFileHandle;
  section.m_destinationFile = record.destinationFile;
  return section;
}

} // namespace LC_FilterDxfrwDetail
