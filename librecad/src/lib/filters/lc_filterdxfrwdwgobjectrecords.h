/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_FILTERDXFRWDWGOBJECTRECORDS_H
#define LC_FILTERDXFRWDWGOBJECTRECORDS_H

// DWG object records rebuilt from preserved drawing metadata, and whether their raw form can be replayed.
// Shared by RS_FilterDXFRW's translation units only; not an interface for other code.

#include "lc_filterdxfrwdetail.h"

namespace LC_FilterDxfrwDetail {

bool isVbaProjectRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool canWriteDwgDictionaryRecord(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::DictionaryRecord &record,
    DRW::Version version);
bool isDwgSpaceBlockOwner(std::uint32_t handle);
DRW_UnsupportedObject
rawObjectFromMetadata(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool rawCustomEntityOwnerFieldsAreReplayable(
    const DRW_UnsupportedObject &object, DRW::Version targetVersion);
bool isSunRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isLightRawEntity(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isNavisworksModelRawEntity(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isCameraRawEntity(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isNativeMetadataEntityRawObject(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::RawObjectRecord &raw);
bool isSunStudyRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isMotionPathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isCurvePathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isPointPathRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isObjectPtrRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isPartialViewingIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isRenderSettingsRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isVisualStyleRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isTvDevicePropertiesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isVxControlRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isVxTableRecordRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool hasReplayableRawVxControl(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion);
bool hasReplayableRawVxTableRecord(const LC_DwgAdvancedMetadata &metadata,
                                   std::uint32_t handle,
                                   DRW::Version targetVersion);
bool isMaterialRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isLightListRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isBackgroundRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isDimensionAssociationRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isEvaluationGraphRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isBlockRepresentationDataRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isRasterVariablesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isWipeoutVariablesRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isGeoDataRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isSpatialFilterRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isScaleRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isIDBufferRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isLayerIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isSpatialIndexRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isDictionaryVarRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isDictionaryWithDefaultRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isSortEntsTableRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool hasReplayableRawSortEntsTable(
    const LC_DwgAdvancedMetadata &metadata, std::uint32_t handle,
    DRW::Version targetVersion);
bool isFieldListRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isFieldRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isUnderlayDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isPointCloudDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isNavisworksModelDefinitionRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isPointCloudColorMapRawObject(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isSectionRawObject(const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool isSectionObjectRawEntity(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
bool hasReplayableSectionObject(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle);
bool hasReplayableRawMLeaderStyle(const LC_DwgAdvancedMetadata &metadata,
                                  std::uint32_t handle,
                                  DRW::Version targetVersion);
bool hasReplayableRawSunStudy(const LC_DwgAdvancedMetadata &metadata,
                              std::uint32_t handle,
                              DRW::Version targetVersion);
bool hasReplayableRawMotionPath(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle,
                                DRW::Version targetVersion);
bool hasReplayableRawCurvePath(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion);
bool hasReplayableRawPointPath(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion);
bool hasReplayableRawObjectPtr(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle,
                               DRW::Version targetVersion);
bool hasReplayableRawPartialViewingIndex(const LC_DwgAdvancedMetadata &metadata,
                                         std::uint32_t handle,
                                         DRW::Version targetVersion);
bool hasReplayableRawRenderSettings(const LC_DwgAdvancedMetadata &metadata,
                                    std::uint32_t handle,
                                    DRW_RenderSettings::Kind kind,
                                    DRW::Version targetVersion);
bool hasReplayableRawVisualStyle(const LC_DwgAdvancedMetadata &metadata,
                                 std::uint32_t handle,
                                 DRW::Version targetVersion);
bool hasReplayableRawMaterial(const LC_DwgAdvancedMetadata &metadata,
                              std::uint32_t handle,
                              DRW::Version targetVersion);
bool hasReplayableRawSpatialIndex(const LC_DwgAdvancedMetadata &metadata,
                                  std::uint32_t handle,
                                  DRW::Version targetVersion);
bool hasReplayableRawBackground(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle,
                                DRW::Version targetVersion);
bool isRawViewportEntityHeaderControl(
    const LC_DwgAdvancedMetadata::RawObjectRecord &record);
DRW_UnderlayDefinition underlayDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::UnderlayDefinitionRecord &record);
DRW_PointCloudDef pointCloudDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::PointCloudDefinitionRecord &record);
DRW_NavisworksModelDef navisworksModelDefinitionFromMetadata(
    const LC_DwgAdvancedMetadata::NavisworksModelDefinitionRecord &record);
DRW_PointCloudColorMap pointCloudColorMapFromMetadata(
    const LC_DwgAdvancedMetadata::PointCloudColorMapRecord &record);
DRW_RasterVariables rasterVariablesFromMetadata(
    const LC_DwgAdvancedMetadata::RasterVariablesRecord &record);
DRW_GeoData
geoDataFromMetadata(const LC_DwgAdvancedMetadata::GeoDataRecord &record);
DRW_SpatialFilter spatialFilterFromMetadata(
    const LC_DwgAdvancedMetadata::SpatialFilterRecord &record);
DRW_Scale scaleFromMetadata(const LC_DwgAdvancedMetadata::ScaleRecord &record);
DRW_WipeoutVariables wipeoutVariablesFromMetadata(
    const LC_DwgAdvancedMetadata::WipeoutVariablesRecord &record);
DRW_IDBuffer
idBufferFromMetadata(const LC_DwgAdvancedMetadata::IDBufferRecord &record);
DRW_LayerIndex
layerIndexFromMetadata(const LC_DwgAdvancedMetadata::LayerIndexRecord &record);
DRW_SpatialIndex spatialIndexFromMetadata(
    const LC_DwgAdvancedMetadata::SpatialIndexRecord &record);
DRW_DictionaryVar dictionaryVarFromMetadata(
    const LC_DwgAdvancedMetadata::DictionaryVarRecord &record);
DRW_DictionaryWithDefault dictionaryWithDefaultFromMetadata(
    const LC_DwgAdvancedMetadata::DictionaryWithDefaultRecord &record);
bool canWriteDwgDictionaryWithDefaultRecord(
    const LC_DwgAdvancedMetadata &metadata,
    const LC_DwgAdvancedMetadata::DictionaryWithDefaultRecord &record,
    DRW::Version version);
DRW_SortEntsTable sortEntsTableFromMetadata(
    const LC_DwgAdvancedMetadata::SortEntsTableRecord &record);
DRW_Sun sunFromMetadata(const LC_DwgAdvancedMetadata::SunRecord &record);
DRW_TvDeviceProperties tvDevicePropertiesFromMetadata(
    const LC_DwgAdvancedMetadata::TvDevicePropertiesRecord &record);
DRW_VxControl
vxControlFromMetadata(const LC_DwgAdvancedMetadata::VxControlRecord &record);
DRW_VxTableRecord vxTableRecordFromMetadata(
    const LC_DwgAdvancedMetadata::VxTableRecordRecord &record);
DRW_Background
backgroundFromMetadata(const LC_DwgAdvancedMetadata::BackgroundRecord &record);
DRW_Material
materialFromMetadata(const LC_DwgAdvancedMetadata::MaterialRecord &record);
DRW_LightList
lightListFromMetadata(const LC_DwgAdvancedMetadata::LightListRecord &record);
DRW_VisualStyle visualStyleFromMetadata(
    const LC_DwgAdvancedMetadata::VisualStyleRecord &record);
DRW_RenderSettings renderSettingsFromMetadata(
    const LC_DwgAdvancedMetadata::RenderSettingsRecord &record);
DRW_SunStudy
sunStudyFromMetadata(const LC_DwgAdvancedMetadata::SunStudyRecord &record);
DRW_MotionPath
motionPathFromMetadata(const LC_DwgAdvancedMetadata::MotionPathRecord &record);
DRW_CurvePath
curvePathFromMetadata(const LC_DwgAdvancedMetadata::CurvePathRecord &record);
DRW_PointPath
pointPathFromMetadata(const LC_DwgAdvancedMetadata::PointPathRecord &record);
DRW_ObjectPtr
objectPtrFromMetadata(const LC_DwgAdvancedMetadata::ObjectPtrRecord &record);
DRW_PartialViewingIndex partialViewingIndexFromMetadata(
    const LC_DwgAdvancedMetadata::PartialViewingIndexRecord &record);
DRW_DbColor
dbColorFromMetadata(const LC_DwgAdvancedMetadata::DbColorRecord &record);
DRW_DimensionAssociation dimensionAssociationFromMetadata(
    const LC_DwgAdvancedMetadata::DimensionAssociationRecord &record);
bool canWriteNativeDimensionAssociation(
    const DRW_DimensionAssociation &association);
DRW_BlockRepresentationData blockRepresentationFromMetadata(
    const LC_DwgAdvancedMetadata::BlockRepresentationRecord &record);
DRW_Section
sectionFromMetadata(const LC_DwgAdvancedMetadata::SectionRecord &record);

template <typename StableReference>
bool hasReplayableRawLightList(const LC_DwgAdvancedMetadata &metadata,
                               std::uint32_t handle, DRW::Version targetVersion,
                               StableReference stableReference) {
  if (handle == 0)
    return false;
  const auto lightListCount = std::count_if(
      metadata.lightLists().cbegin(), metadata.lightLists().cend(),
      [handle](const auto &record) { return record.handle == handle; });
  if (lightListCount != 1)
    return false;
  const auto lightList = std::find_if(
      metadata.lightLists().cbegin(), metadata.lightLists().cend(),
      [handle](const auto &record) { return record.handle == handle; });
  if (lightList == metadata.lightLists().cend())
    return false;
  const auto rawCarrierCount = std::count_if(
      metadata.rawObjects().cbegin(), metadata.rawObjects().cend(),
      [handle, targetVersion](const auto &record) {
        return !record.isEntity && record.handle == handle &&
               record.version == targetVersion &&
               isLightListRawObject(record) &&
               LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
                   LC_DwgAdvancedMetadata::ReplayBlocker::None;
      });
  if (rawCarrierCount != 1 || !stableReference(lightList->parentHandle) ||
      !stableReference(lightList->xDictHandle) ||
      !std::all_of(lightList->reactorHandles.cbegin(),
                   lightList->reactorHandles.cend(), stableReference)) {
    return false;
  }

  for (const auto &light : lightList->lights) {
    if (light.handle == 0 || !stableReference(light.handle))
      return false;
    const auto lightRecord =
        std::find_if(metadata.lights().cbegin(), metadata.lights().cend(),
                     [&light](const auto &candidate) {
                       return candidate.handle == light.handle;
                     });
    if (lightRecord == metadata.lights().cend() ||
        lightRecord->replayState !=
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
      return false;
  }
  return true;
}

} // namespace LC_FilterDxfrwDetail

#endif
