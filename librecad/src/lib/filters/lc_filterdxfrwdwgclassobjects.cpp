/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// DWG custom-class OBJECTS, emitted after their CLASSES entries.

#include "lc_filterdxfrwdwgobjectrecords.h"
#include "lc_filterdxfrwdwgobjectwriter.h"

using namespace LC_FilterDxfrwDetail;

void RS_FilterDXFRW::DwgObjectWriter::writeClassObjects() {
  for (const auto &record : metadata.mleaderStyles()) {
    if (nativeMLeaderStyleHandles.count(record.handle) == 0)
      continue;
    DRW_MLeaderStyle style = mleaderStyleFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(style)) {
      rejectObject();
      continue;
    }
    remapEntry(style);
    style.leaderLineTypeHandle.ref = remapTableHandle(
        record.leaderLineTypeHandle,
        metadata.lineTypeNameForHandle(record.leaderLineTypeHandle),
        filter.m_dwgWriteLTypeHandleByName, "MLEADERSTYLE LTYPE");
    style.textStyleHandle.ref = remapTableHandle(
        record.textStyleHandle,
        metadata.textStyleNameForHandle(record.textStyleHandle),
        filter.m_dwgWriteTextStyleHandleByName, "MLEADERSTYLE STYLE");
    style.arrowHeadBlockHandle.ref = remapBlockOwnerHandle(
        record.arrowHeadBlockHandle, "MLEADERSTYLE arrow block", 0,
        DRW::DwgHardPointer);
    style.blockHandle.ref = remapBlockOwnerHandle(
        record.blockHandle, "MLEADERSTYLE block", 0, DRW::DwgHardPointer);
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&style, this] {
              return filter.m_dwgW->writeMLeaderStyle(&style);
            })) {
      ++nativeMLeaderStyleObjects;
    } else {
      rejectObject();
    }
  }
  if (filter.m_dwgW->getVersion() <= DRW::AC1021) {
    for (const auto &record : metadata.tables()) {
      if (nativeTableStyleHandles.count(record.handle) == 0 ||
          !record.nativeTableStyle)
        continue;
      DRW_TableStyle style = *record.nativeTableStyle;
      if (hasDxfTableAppDataUnsupportedByDwg(style) ||
          !style.validateDwgPayload(filter.m_dwgW->getVersion())) {
        rejectObject();
        continue;
      }
      remapEntry(style);
      if (!sanitizeCommonObjectReferences(style,
                                          "TABLESTYLE common reference")) {
        rejectObject();
        continue;
      }
      for (std::size_t rowIndex = 0; rowIndex < style.m_rowStyles.size();
           ++rowIndex) {
        DRW_TableStyleRowStyle &row = style.m_rowStyles[rowIndex];
        row.m_textStyleHandle = remapTableHandle(
            row.m_textStyleHandle,
            metadata.textStyleNameForHandle(row.m_textStyleHandle),
            filter.m_dwgWriteTextStyleHandleByName, "TABLESTYLE STYLE",
            static_cast<std::uint32_t>(rowIndex));
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&style, this] {
                           return filter.m_dwgW->writeTableStyle(&style);
                         })) {
        ++nativeTableStyleObjects;
      } else {
        rejectObject();
      }
    }
  }
  for (const auto &record : metadata.materials()) {
    if (nativeMaterialHandles.count(record.handle) == 0)
      continue;
    DRW_Material material = materialFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(material)) {
      rejectObject();
      continue;
    }
    remapEntry(material);
    if (!sanitizeCommonObjectReferences(material,
                                        "MATERIAL common reference")) {
      rejectObject();
      continue;
    }
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&material, this] {
              return filter.m_dwgW->writeMaterial(&material);
            })) {
      ++nativeMaterialObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.lightLists()) {
    if (nativeLightListHandles.count(record.handle) == 0)
      continue;
    DRW_LightList lightList = lightListFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(lightList)) {
      rejectObject();
      continue;
    }
    remapEntry(lightList);
    if (!sanitizeCommonObjectReferences(lightList,
                                        "LIGHTLIST common reference")) {
      rejectObject();
      continue;
    }
    struct PendingLightReference {
      std::uint32_t sourceHandle = 0;
      std::uint32_t outputHandle = 0;
      std::uint32_t ordinal = 0;
      DwgWriteReferenceStatus targetStatus = DwgWriteReferenceStatus::Missing;
      bool required = false;
    };
    std::vector<PendingLightReference> pendingReferences;
    std::vector<DRW_LightListEntry> retainedLights;
    pendingReferences.reserve(lightList.m_lights.size());
    retainedLights.reserve(lightList.m_lights.size());
    for (std::uint32_t ordinal = 0; ordinal < lightList.m_lights.size();
         ++ordinal) {
      DRW_LightListEntry light = lightList.m_lights[ordinal];
      const std::uint32_t sourceLightHandle = light.m_handle;
      if (sourceLightHandle == 0)
        continue;
      std::uint32_t outputLightHandle = 0;
      const DwgWriteReferenceStatus lightStatus =
          filter.resolveDwgWriteEntityHandle(sourceLightHandle,
                                             &outputLightHandle);
      if (lightStatus != DwgWriteReferenceStatus::Committed ||
          outputLightHandle == 0) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: dropping dangling DWG "
                        "LIGHTLIST light target 0x%X",
                        sourceLightHandle);
        const DwgWriteReferenceStatus dropStatus =
            lightStatus == DwgWriteReferenceStatus::Ambiguous
                ? DwgWriteReferenceStatus::Ambiguous
            : lightStatus == DwgWriteReferenceStatus::Suppressed
                ? DwgWriteReferenceStatus::Suppressed
                : DwgWriteReferenceStatus::Missing;
        pendingReferences.push_back(
            {sourceLightHandle, 0, ordinal, dropStatus, false});
        continue;
      }
      light.m_handle = outputLightHandle;
      retainedLights.push_back(light);
      pendingReferences.push_back({sourceLightHandle, light.m_handle, ordinal,
                                   DwgWriteReferenceStatus::Committed, true});
    }
    lightList.m_lights = std::move(retainedLights);
    lightList.m_lightCount =
        static_cast<std::uint32_t>(lightList.m_lights.size());
    const bool wroteLightList = writeDwgObjectWithCompletion(
        RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
        record.handle,
        [&lightList, this] {
          return filter.m_dwgW->writeLightList(&lightList);
        },
        [&pendingReferences, &lightList, this, &record]() {
          const std::uint32_t outputLightListHandle = lightList.handle;
          for (const PendingLightReference &reference : pendingReferences) {
            const DwgWriteReferenceReceipt receipt{
                DwgWriteSourceKind::Object, record.handle,
                outputLightListHandle,      "LIGHTLIST member",
                reference.ordinal,          DwgWriteSourceKind::Entity,
                reference.sourceHandle,     reference.outputHandle,
                reference.required,         5};
            const bool recorded =
                reference.required
                    ? filter.recordDwgWriteReferenceReceipt(receipt)
                    : recordOptionalDrop(
                          reference.sourceHandle, reference.targetStatus,
                          "LIGHTLIST member", reference.ordinal,
                          reference.targetStatus ==
                                  DwgWriteReferenceStatus::Ambiguous
                              ? "ambiguous target"
                          : reference.targetStatus ==
                                  DwgWriteReferenceStatus::Suppressed
                              ? "suppressed target"
                              : "missing target",
                          DwgWriteSourceKind::Entity);
            if (!recorded) {
              return false;
            }
          }
          return true;
        });
    if (!wroteLightList) {
      rejectObject();
    } else {
      ++nativeLightListObjects;
    }
  }
  for (const auto &record : metadata.backgrounds()) {
    if (nativeBackgroundHandles.count(record.handle) == 0)
      continue;
    DRW_Background background = backgroundFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(background)) {
      rejectObject();
      continue;
    }
    remapEntry(background);
    if (!sanitizeCommonObjectReferences(background,
                                        "BACKGROUND common reference")) {
      rejectObject();
      continue;
    }
    if (background.m_kind == DRW_Background::Ibl)
      sanitizeObjectHandle(background.m_secondaryBackgroundHandle,
                           "BACKGROUND secondary", 0, DRW::DwgHardPointer);
    else if (background.m_kind == DRW_Background::Skylight)
      sanitizeObjectHandle(background.m_sunHandle, "BACKGROUND sun", 0,
                           DRW::DwgHardPointer);
    background.setDwgCommonObjectState(
        static_cast<std::int32_t>(background.reactorHandles.size()),
        background.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, background.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&background, this] {
              return filter.m_dwgW->writeBackground(&background);
            })) {
      ++nativeBackgroundObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.sunStudies()) {
    if (nativeSunStudyHandles.count(record.handle) == 0)
      continue;
    DRW_SunStudy study = sunStudyFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(study)) {
      rejectObject();
      continue;
    }
    remapEntry(study);
    if (!sanitizeCommonObjectReferences(study, "SUNSTUDY common reference")) {
      rejectObject();
      continue;
    }
    sanitizeObjectHandle(study.m_pageSetupWizardHandle, "SUNSTUDY page setup",
                         0, DRW::DwgHardPointer);
    study.m_viewHandle = remapViewHandle(record.viewHandle, "SUNSTUDY view");
    sanitizeObjectHandle(study.m_visualStyleHandle, "SUNSTUDY visual style", 0,
                         DRW::DwgHardPointer);
    study.m_textStyleHandle = remapTableHandle(
        record.textStyleHandle,
        metadata.textStyleNameForHandle(record.textStyleHandle),
        filter.m_dwgWriteTextStyleHandleByName, "SUNSTUDY STYLE", 0,
        DRW::DwgHardPointer);
    study.setDwgCommonObjectState(
        static_cast<std::int32_t>(study.reactorHandles.size()),
        study.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, study.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&study, this] { return filter.m_dwgW->writeSunStudy(&study); })) {
      ++nativeSunStudyObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.motionPaths()) {
    if (nativeMotionPathHandles.count(record.handle) == 0)
      continue;
    DRW_MotionPath path = motionPathFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(path)) {
      rejectObject();
      continue;
    }
    remapEntry(path);
    if (!sanitizeCommonObjectReferences(path, "MOTIONPATH common reference")) {
      rejectObject();
      continue;
    }
    sanitizeObjectHandle(path.m_cameraPathHandle, "MOTIONPATH camera path", 0,
                         DRW::DwgHardPointer);
    sanitizeObjectHandle(path.m_targetPathHandle, "MOTIONPATH target path", 0,
                         DRW::DwgHardPointer);
    path.m_viewTableHandle =
        remapViewHandle(record.viewTableHandle, "MOTIONPATH view table");
    path.setDwgCommonObjectState(
        static_cast<std::int32_t>(path.reactorHandles.size()),
        path.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, path.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&path, this] { return filter.m_dwgW->writeMotionPath(&path); })) {
      ++nativeMotionPathObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.curvePaths()) {
    if (nativeCurvePathHandles.count(record.handle) == 0)
      continue;
    DRW_CurvePath path = curvePathFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(path)) {
      rejectObject();
      continue;
    }
    remapEntry(path);
    path.m_entityHandle =
        remapRequiredEntityHandle(record.entityHandle, "CURVEPATH entity");
    if (filter.m_writeFailed) {
      rejectObject();
      continue;
    }
    if (!sanitizeCommonObjectReferences(path, "CURVEPATH common reference")) {
      rejectObject();
      continue;
    }
    path.setDwgCommonObjectState(
        static_cast<std::int32_t>(path.reactorHandles.size()),
        path.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, path.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&path, this] { return filter.m_dwgW->writeCurvePath(&path); })) {
      ++nativeCurvePathObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.pointPaths()) {
    if (nativePointPathHandles.count(record.handle) == 0)
      continue;
    DRW_PointPath path = pointPathFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(path)) {
      rejectObject();
      continue;
    }
    remapEntry(path);
    if (!sanitizeCommonObjectReferences(path, "POINTPATH common reference")) {
      rejectObject();
      continue;
    }
    path.setDwgCommonObjectState(
        static_cast<std::int32_t>(path.reactorHandles.size()),
        path.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, path.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&path, this] { return filter.m_dwgW->writePointPath(&path); })) {
      ++nativePointPathObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.objectPtrs()) {
    if (nativeObjectPtrHandles.count(record.handle) == 0)
      continue;
    DRW_ObjectPtr object = objectPtrFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(object)) {
      rejectObject();
      continue;
    }
    remapEntry(object);
    if (!sanitizeCommonObjectReferences(object,
                                        "OBJECT_PTR common reference")) {
      rejectObject();
      continue;
    }
    object.setDwgCommonObjectState(
        static_cast<std::int32_t>(object.reactorHandles.size()),
        object.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, object.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&object, this] {
              return filter.m_dwgW->writeObjectPtr(&object);
            })) {
      ++nativeObjectPtrObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.partialViewingIndexes()) {
    if (nativePartialViewingIndexHandles.count(record.handle) == 0)
      continue;
    DRW_PartialViewingIndex index = partialViewingIndexFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(index)) {
      rejectObject();
      continue;
    }
    remapEntry(index);
    if (!sanitizeCommonObjectReferences(
            index, "PARTIAL_VIEWING_INDEX common reference")) {
      rejectObject();
      continue;
    }
    for (std::size_t ordinal = 0; ordinal < index.m_entries.size(); ++ordinal) {
      auto &entry = index.m_entries[ordinal];
      sanitizeIndexedObjectHandle(
          entry.objectHandle, "PARTIAL_VIEWING_INDEX entry",
          static_cast<std::uint32_t>(ordinal), DRW::DwgHardPointer);
    }
    index.m_entryCount = static_cast<std::uint32_t>(index.m_entries.size());
    index.setDwgCommonObjectState(
        static_cast<std::int32_t>(index.reactorHandles.size()),
        index.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, index.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&index, this] {
              return filter.m_dwgW->writePartialViewingIndex(&index);
            })) {
      ++nativePartialViewingIndexObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.renderSettings()) {
    if (nativeRenderSettingsHandles.count(record.handle) == 0)
      continue;
    DRW_RenderSettings settings = renderSettingsFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(settings)) {
      rejectObject();
      continue;
    }
    remapEntry(settings);
    if (!sanitizeCommonObjectReferences(settings,
                                        "RENDERSETTINGS common reference")) {
      rejectObject();
      continue;
    }
    settings.setDwgCommonObjectState(
        static_cast<std::int32_t>(settings.reactorHandles.size()),
        settings.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, settings.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&settings, this] {
              return filter.m_dwgW->writeRenderSettings(&settings);
            })) {
      ++nativeRenderSettingsObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.visualStyles()) {
    if (nativeVisualStyleHandles.count(record.handle) == 0)
      continue;
    DRW_VisualStyle style = visualStyleFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(style)) {
      rejectObject();
      continue;
    }
    remapEntry(style);
    if (!sanitizeCommonObjectReferences(style,
                                        "VISUALSTYLE common reference")) {
      rejectObject();
      continue;
    }
    style.setDwgCommonObjectState(
        static_cast<std::int32_t>(style.reactorHandles.size()),
        style.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, style.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&style, this] {
              return filter.m_dwgW->writeVisualStyle(&style);
            })) {
      ++nativeVisualStyleObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.tvDeviceProperties()) {
    if (nativeTvDevicePropertiesHandles.count(record.handle) == 0)
      continue;
    DRW_TvDeviceProperties properties = tvDevicePropertiesFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(properties)) {
      rejectObject();
      continue;
    }
    remapEntry(properties);
    properties.parentHandle = remapObjectOwnerHandle(record.parentHandle);
    if (!sanitizeCommonObjectReferences(
            properties, "TVDEVICEPROPERTIES common reference")) {
      rejectObject();
      continue;
    }
    properties.setDwgCommonObjectState(
        static_cast<std::int32_t>(properties.reactorHandles.size()),
        properties.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, properties.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&properties, this] {
              return filter.m_dwgW->writeTvDeviceProperties(&properties);
            })) {
      ++nativeTvDevicePropertiesObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.vxControls()) {
    if (nativeVxControlHandles.count(record.handle) == 0)
      continue;
    DRW_VxControl control = vxControlFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(control)) {
      rejectObject();
      continue;
    }
    remapEntry(control);
    control.parentHandle = remapObjectOwnerHandle(record.parentHandle);
    if (!sanitizeCommonObjectReferences(control,
                                        "VXCONTROL common reference")) {
      rejectObject();
      continue;
    }
    sanitizeIndexedObjectList(control.recordHandles, "VXCONTROL record",
                              DRW::DwgSoftOwnership);
    sanitizeObjectHandle(control.xDictHandle, "VXCONTROL extension dictionary");
    control.setDwgCommonObjectState(
        static_cast<std::int32_t>(control.reactorHandles.size()),
        control.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, control.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&control, this] {
              return filter.m_dwgW->writeVxControl(&control);
            })) {
      ++nativeVxControlObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.vxTableRecords()) {
    if (nativeVxTableRecordHandles.count(record.handle) == 0)
      continue;
    DRW_VxTableRecord tableRecord = vxTableRecordFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(tableRecord)) {
      rejectObject();
      continue;
    }
    remapEntry(tableRecord);
    tableRecord.parentHandle = remapObjectOwnerHandle(record.parentHandle);
    if (!sanitizeCommonObjectReferences(tableRecord,
                                        "VXTABLERECORD common reference")) {
      rejectObject();
      continue;
    }
    tableRecord.setDwgCommonObjectState(
        static_cast<std::int32_t>(tableRecord.reactorHandles.size()),
        tableRecord.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, tableRecord.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&tableRecord, this] {
              return filter.m_dwgW->writeVxTableRecord(&tableRecord);
            })) {
      ++nativeVxTableRecordObjects;
    } else {
      rejectObject();
    }
  }
}

void RS_FilterDXFRW::DwgObjectWriter::writeClassIndexes() {
  for (const auto &record : metadata.rasterVariables()) {
    if (nativeRasterVariablesHandles.count(record.handle) == 0)
      continue;
    DRW_RasterVariables rv = rasterVariablesFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(rv)) {
      rejectObject();
      continue;
    }
    remapEntry(rv);
    if (!sanitizeCommonObjectReferences(rv,
                                        "RASTERVARIABLES common reference")) {
      rejectObject();
      continue;
    }
    rv.setDwgCommonObjectState(
        static_cast<std::int32_t>(rv.reactorHandles.size()),
        rv.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                rv.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&rv, this] { return filter.m_dwgW->writeRasterVariables(&rv); })) {
      ++nativeRasterVariablesObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.wipeoutVariables()) {
    if (nativeWipeoutVariablesHandles.count(record.handle) == 0)
      continue;
    DRW_WipeoutVariables wv = wipeoutVariablesFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(wv)) {
      rejectObject();
      continue;
    }
    remapEntry(wv);
    if (!sanitizeCommonObjectReferences(wv,
                                        "WIPEOUTVARIABLES common reference")) {
      rejectObject();
      continue;
    }
    wv.setDwgCommonObjectState(
        static_cast<std::int32_t>(wv.reactorHandles.size()),
        wv.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                wv.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&wv, this] {
              return filter.m_dwgW->writeWipeoutVariables(&wv);
            })) {
      ++nativeWipeoutVariablesObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.geoData()) {
    if (nativeGeoDataHandles.count(record.handle) == 0)
      continue;
    DRW_GeoData gd = geoDataFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(gd)) {
      rejectObject();
      continue;
    }
    remapEntry(gd);
    gd.m_hostBlockHandle = remapBlockOwnerHandle(record.hostBlockHandle);
    if (!sanitizeCommonObjectReferences(gd, "GEODATA common reference")) {
      rejectObject();
      continue;
    }
    gd.setDwgCommonObjectState(
        static_cast<std::int32_t>(gd.reactorHandles.size()),
        gd.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                gd.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&gd, this] { return filter.m_dwgW->writeGeoData(&gd); })) {
      ++nativeGeoDataObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.spatialFilters()) {
    if (nativeSpatialFilterHandles.count(record.handle) == 0)
      continue;
    DRW_SpatialFilter sf = spatialFilterFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(sf)) {
      rejectObject();
      continue;
    }
    remapEntry(sf);
    if (!sanitizeCommonObjectReferences(sf,
                                        "SPATIAL_FILTER common reference")) {
      rejectObject();
      continue;
    }
    sf.setDwgCommonObjectState(
        static_cast<std::int32_t>(sf.reactorHandles.size()),
        sf.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                sf.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&sf, this] { return filter.m_dwgW->writeSpatialFilter(&sf); })) {
      ++nativeSpatialFilterObjects;
    } else {
      rejectObject();
    }
  }
  // PR 13g — SCALE / IDBUFFER / LAYER_INDEX / SPATIAL_INDEX /
  // DICTIONARYVAR (custom classes 508-512) dispatch.  Smoke
  // tests at AC1015/AC1018 confirm the encoders + parsers
  // round-trip cleanly; SPATIAL_INDEX's pre-R2007 opaque body
  // path is exercised at AC1015/AC1018.
  for (const auto &record : metadata.scales()) {
    if (nativeScaleHandles.count(record.handle) == 0)
      continue;
    DRW_Scale s = scaleFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(s)) {
      rejectObject();
      continue;
    }
    remapEntry(s);
    if (!sanitizeCommonObjectReferences(s, "SCALE common reference")) {
      rejectObject();
      continue;
    }
    s.setDwgCommonObjectState(
        static_cast<std::int32_t>(s.reactorHandles.size()),
        s.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                s.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&s, this] { return filter.m_dwgW->writeScale(&s); })) {
      ++nativeScaleObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.idBuffers()) {
    if (nativeIDBufferHandles.count(record.handle) == 0)
      continue;
    DRW_IDBuffer b = idBufferFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(b)) {
      rejectObject();
      continue;
    }
    remapEntry(b);
    sanitizeIndexedObjectList(b.objIds, "IDBUFFER");
    if (!sanitizeCommonObjectReferences(b, "IDBUFFER common reference")) {
      rejectObject();
      continue;
    }
    b.setDwgCommonObjectState(
        static_cast<std::int32_t>(b.reactorHandles.size()),
        b.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                b.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&b, this] { return filter.m_dwgW->writeIDBuffer(&b); })) {
      ++nativeIDBufferObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.layerIndexes()) {
    if (nativeLayerIndexHandles.count(record.handle) == 0)
      continue;
    DRW_LayerIndex li = layerIndexFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(li)) {
      rejectObject();
      continue;
    }
    remapEntry(li);
    std::vector<DRW_LayerIndexEntry> keptEntries;
    keptEntries.reserve(li.entries.size());
    for (std::size_t ordinal = 0; ordinal < li.entries.size(); ++ordinal) {
      DRW_LayerIndexEntry entry = li.entries[ordinal];
      sanitizeObjectHandle(entry.entryHandle, "LAYER_INDEX",
                           static_cast<std::uint32_t>(ordinal),
                           DRW::DwgHardPointer);
      if (entry.entryHandle != 0)
        keptEntries.push_back(std::move(entry));
    }
    li.entries = std::move(keptEntries);
    if (!sanitizeCommonObjectReferences(li, "LAYER_INDEX common reference")) {
      rejectObject();
      continue;
    }
    li.setDwgCommonObjectState(
        static_cast<std::int32_t>(li.reactorHandles.size()),
        li.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                li.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&li, this] { return filter.m_dwgW->writeLayerIndex(&li); })) {
      ++nativeLayerIndexObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.spatialIndexes()) {
    if (nativeSpatialIndexHandles.count(record.handle) == 0)
      continue;
    DRW_SpatialIndex si = spatialIndexFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(si)) {
      rejectObject();
      continue;
    }
    remapEntry(si);
    if (!sanitizeCommonObjectReferences(si, "SPATIAL_INDEX common reference")) {
      rejectObject();
      continue;
    }
    si.setDwgCommonObjectState(
        static_cast<std::int32_t>(si.reactorHandles.size()),
        si.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                si.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&si, this] { return filter.m_dwgW->writeSpatialIndex(&si); })) {
      ++nativeSpatialIndexObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.dictionaryVars()) {
    if (nativeDictionaryVarHandles.count(record.handle) == 0)
      continue;
    DRW_DictionaryVar dv = dictionaryVarFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(dv)) {
      rejectObject();
      continue;
    }
    remapEntry(dv);
    if (!sanitizeCommonObjectReferences(dv, "DICTIONARYVAR common reference")) {
      rejectObject();
      continue;
    }
    dv.setDwgCommonObjectState(
        static_cast<std::int32_t>(dv.reactorHandles.size()),
        dv.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                dv.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle,
            [&dv, this] { return filter.m_dwgW->writeDictionaryVar(&dv); })) {
      ++nativeDictionaryVarObjects;
    } else {
      rejectObject();
    }
  }
}

void RS_FilterDXFRW::DwgObjectWriter::writeDictionariesAndFields() {
  // PR 13h — DICTIONARYWDFLT / SORTENTSTABLE / FIELDLIST / FIELD
  // (custom classes 513-516) dispatch.  Smoke tests at AC1015/
  // AC1018 confirm the encoders + parsers round-trip cleanly;
  // FIELD exercises the parser-mirrored `version < AC1021`
  // m_formatString branch.
  for (const auto &record : metadata.dictionariesWithDefault()) {
    if (nativeDictionaryWithDefaultHandles.count(record.handle) == 0)
      continue;
    DRW_DictionaryWithDefault dwd = dictionaryWithDefaultFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(dwd)) {
      rejectObject();
      continue;
    }
    sanitizeDictionaryOwner(dwd.parentHandle, "dictionary-with-default");
    remapEntryHandle(dwd);
    if (!sanitizeDictionaryEntries(dwd)) {
      rejectObject();
      continue;
    }
    dwd.m_defaultEntryHandle = remapRequiredObjectHandle(
        dwd.m_defaultEntryHandle, "DICTIONARYWDFLT default", 0,
        DRW::DwgHardPointer);
    if (filter.m_writeFailed) {
      rejectObject();
      continue;
    }
    if (!sanitizeCommonObjectReferences(dwd,
                                        "DICTIONARYWDFLT common reference")) {
      rejectObject();
      continue;
    }
    dwd.setDwgCommonObjectState(
        static_cast<std::int32_t>(dwd.reactorHandles.size()),
        dwd.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, dwd.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&dwd, this] {
              return filter.m_dwgW->writeDictionaryWithDefault(&dwd);
            })) {
      ++nativeDictionaryWithDefaultObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.sortEntsTables()) {
    if (nativeSortEntsTableHandles.count(record.handle) == 0)
      continue;
    DRW_SortEntsTable se = sortEntsTableFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(se)) {
      rejectObject();
      continue;
    }
    remapEntry(se);
    se.m_blockOwnerHandle =
        remapRequiredSortBlockOwnerHandle(se.m_blockOwnerHandle);
    if (se.m_entityHandles.size() != se.m_sortHandles.size() ||
        se.m_entityHandles.size() > DRW_SortEntsTable::kMaxEntries) {
      filter.m_writeFailed = true;
      rejectObject();
      continue;
    }
    std::vector<std::uint32_t> entityHandles;
    std::vector<std::uint32_t> sortHandles;
    struct PendingSortReference {
      bool retained = false;
      std::uint32_t sourceHandle = 0;
      std::uint32_t outputHandle = 0;
      DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
      DwgWriteReferenceStatus targetStatus = DwgWriteReferenceStatus::Missing;
      const char *referenceName = nullptr;
      std::uint32_t ordinal = 0;
      std::uint8_t wireHandleCode = DRW::DwgNullReference;
      bool required = false;
    };
    std::vector<PendingSortReference> pendingReferences;
    entityHandles.reserve(se.m_entityHandles.size());
    sortHandles.reserve(se.m_entityHandles.size());
    pendingReferences.reserve(se.m_entityHandles.size() * 2u);
    for (std::size_t i = 0; i < se.m_entityHandles.size(); ++i) {
      const std::uint32_t sourceEntityHandle = se.m_entityHandles[i];
      const auto entityReference = resolveRequiredEntityReference(
          sourceEntityHandle, "SORTENTSTABLE entity");
      if (!entityReference.has_value())
        break;
      const std::uint32_t entityHandle = entityReference->first;
      const DwgWriteSourceKind entityTargetKind = entityReference->second;
      const std::uint32_t sourceSortHandle = se.m_sortHandles[i];
      if (sourceSortHandle == DRW::NoHandle) {
        entityHandles.push_back(entityHandle);
        sortHandles.push_back(DRW::NoHandle);
        pendingReferences.push_back(
            {true, sourceEntityHandle, entityHandle, entityTargetKind,
             DwgWriteReferenceStatus::Committed, "SORTENTSTABLE entity",
             static_cast<std::uint32_t>(i), DRW::DwgSoftPointer, true});
        continue;
      }
      std::uint32_t sortHandle = 0;
      DwgWriteSourceKind sortTargetKind = DwgWriteSourceKind::Object;
      const DwgWriteReferenceStatus sortStatus =
          filter.resolveDwgWriteCommonHandle(sourceSortHandle, &sortHandle,
                                             &sortTargetKind);
      DwgWriteReferenceStatus effectiveSortStatus = sortStatus;
      if (!isLiveDwgWriteReference(sortStatus) || sortHandle == 0) {
        // A SORTENTSTABLE sort handle may repeat its entity handle. If
        // that entity is retained only as an opaque carrier, the common
        // resolver cannot select it because the rendered entity map is
        // intentionally ambiguous. Use the committed raw identity in
        // that case; the receipt still verifies the exact carrier.
        const auto rawSortIt = std::find_if(
            metadata.rawObjects().cbegin(), metadata.rawObjects().cend(),
            [sourceSortHandle](const auto &raw) {
              return raw.isEntity && raw.handle == sourceSortHandle;
            });
        std::uint32_t rawSortOutputHandle = 0;
        const DwgWriteIdentityLookup rawSortIdentityStatus =
            filter.lookupDwgWriteIdentity(DwgWriteSourceKind::RawCarrier,
                                          sourceSortHandle,
                                          &rawSortOutputHandle);
        if (rawSortIt != metadata.rawObjects().cend() &&
            rawSortIdentityStatus == DwgWriteIdentityLookup::Committed &&
            rawSortOutputHandle != 0) {
          sortHandle = rawSortOutputHandle;
          sortTargetKind = DwgWriteSourceKind::RawCarrier;
          effectiveSortStatus = DwgWriteReferenceStatus::Committed;
        }
      }
      const bool freeSortHandle =
          effectiveSortStatus == DwgWriteReferenceStatus::Missing ||
          effectiveSortStatus == DwgWriteReferenceStatus::Suppressed;
      // A free sort key is an ordering value, not an object reference.
      if (freeSortHandle)
        sortHandle = sourceSortHandle;
      if ((!freeSortHandle && !isLiveDwgWriteReference(effectiveSortStatus)) ||
          sortHandle == 0) {
        const DwgWriteReferenceStatus dropStatus =
            effectiveSortStatus == DwgWriteReferenceStatus::Ambiguous
                ? DwgWriteReferenceStatus::Ambiguous
            : effectiveSortStatus == DwgWriteReferenceStatus::Suppressed
                ? DwgWriteReferenceStatus::Suppressed
                : DwgWriteReferenceStatus::Missing;
        pendingReferences.push_back({false, sourceSortHandle, 0, sortTargetKind,
                                     dropStatus, "SORTENTSTABLE sort",
                                     static_cast<std::uint32_t>(i), 0, false});
        filter.m_writeFailed = true;
        break;
      }
      entityHandles.push_back(entityHandle);
      sortHandles.push_back(sortHandle);
      pendingReferences.push_back(
          {true, sourceEntityHandle, entityHandle, entityTargetKind,
           DwgWriteReferenceStatus::Committed, "SORTENTSTABLE entity",
           static_cast<std::uint32_t>(i), DRW::DwgSoftPointer, true});
      if (!freeSortHandle)
        pendingReferences.push_back(
            {true, sourceSortHandle, sortHandle, sortTargetKind,
             DwgWriteReferenceStatus::Committed, "SORTENTSTABLE sort",
             static_cast<std::uint32_t>(i), DRW::DwgNullReference, false});
    }
    if (filter.m_writeFailed) {
      rejectObject();
      continue;
    }
    se.m_entityHandles = std::move(entityHandles);
    se.m_sortHandles = std::move(sortHandles);
    if (!sanitizeCommonObjectReferences(se, "SORTENTSTABLE common reference")) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: SORTENTSTABLE 0x%X common "
                      "reference sanitization failed",
                      record.handle);
      rejectObject();
      continue;
    }
    se.setDwgCommonObjectState(
        static_cast<std::int32_t>(se.reactorHandles.size()),
        se.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(record.handle,
                                                se.hasDataStorageBinaryData()));
    const bool wroteSortEntsTable = writeDwgObjectWithCompletion(
        RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
        record.handle,
        [&se, this] { return filter.m_dwgW->writeSortEntsTable(&se); },
        [&pendingReferences, this]() {
          for (const PendingSortReference &reference : pendingReferences) {
            if (reference.retained) {
              if (!recordRetainedReference(
                      reference.sourceHandle, reference.outputHandle,
                      reference.targetKind, reference.referenceName,
                      reference.ordinal, reference.wireHandleCode,
                      reference.required)) {
                return false;
              }
            } else if (!recordOptionalDrop(
                           reference.sourceHandle, reference.targetStatus,
                           reference.referenceName, reference.ordinal,
                           reference.targetStatus ==
                                   DwgWriteReferenceStatus::Ambiguous
                               ? "ambiguous target"
                           : reference.targetStatus ==
                                   DwgWriteReferenceStatus::Suppressed
                               ? "suppressed target"
                               : "missing target",
                           reference.targetKind)) {
              return false;
            }
          }
          return true;
        });
    if (!wroteSortEntsTable) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: SORTENTSTABLE 0x%X writer call "
                      "failed",
                      record.handle);
      rejectObject();
    } else {
      ++nativeSortEntsTableObjects;
    }
  }
  for (auto &candidate : filter.m_dwgFieldWritePlan.fieldListCandidates) {
    if (!candidate.classAdmitted ||
        nativeFieldListHandles.count(candidate.sourceHandle) == 0) {
      filter.m_writeFailed = true;
      continue;
    }
    DRW_FieldList fl = candidate.payload;
    remapEntry(fl);
    struct PendingFieldListReference {
      std::uint32_t sourceHandle = 0;
      std::uint32_t outputHandle = 0;
      std::uint32_t ordinal = 0;
    };
    std::vector<std::uint32_t> fieldHandles;
    std::vector<PendingFieldListReference> pendingReferences;
    fieldHandles.reserve(fl.m_fieldHandles.size());
    pendingReferences.reserve(fl.m_fieldHandles.size());
    const DRW_Field::DwgReferencePolicy fieldPolicy =
        DRW_Field::dwgReferencePolicy(
            filter.m_dwgW->getVersion(),
            DRW_Field::DwgReferenceKind::FieldListMember);
    bool fieldsValid = true;
    if (!fieldPolicy.hasHandleStreamSlot)
      fieldsValid = false;
    std::size_t fieldReferenceIndex = 0;
    for (std::size_t ordinal = 0;
         fieldsValid && ordinal < fl.m_fieldHandles.size(); ++ordinal) {
      const std::uint32_t sourceHandle = fl.m_fieldHandles[ordinal];
      if (sourceHandle == DRW::NoHandle) {
        if (!fieldPolicy.allowsNull) {
          fieldsValid = false;
          break;
        }
        fieldHandles.push_back(DRW::NoHandle);
        continue;
      }
      // Pruned when the plan was frozen: the member names no object.
      if (candidate.isMemberDropped(ordinal))
        continue;
      if (fieldReferenceIndex >= candidate.fieldCandidateIndexes.size()) {
        fieldsValid = false;
        break;
      }
      const std::size_t fieldIndex =
          candidate.fieldCandidateIndexes[fieldReferenceIndex++];
      if (fieldIndex >= filter.m_dwgFieldWritePlan.fieldCandidates.size() ||
          !filter.m_dwgFieldWritePlan.fieldCandidates[fieldIndex]
               .classAdmitted ||
          filter.m_dwgFieldWritePlan.fieldCandidates[fieldIndex].sourceHandle !=
              sourceHandle ||
          nativeFieldHandles.count(sourceHandle) == 0) {
        fieldsValid = false;
        break;
      }
      std::uint32_t outputHandle = 0;
      const DwgWriteReferenceStatus status =
          filter.resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
      if (!isLiveDwgWriteReference(status) || outputHandle == 0) {
        fieldsValid = false;
        break;
      }
      fieldHandles.push_back(outputHandle);
      pendingReferences.push_back(
          {sourceHandle, outputHandle, static_cast<std::uint32_t>(ordinal)});
    }
    if (!fieldsValid ||
        fieldReferenceIndex != candidate.fieldCandidateIndexes.size()) {
      filter.m_writeFailed = true;
      rejectObject();
      continue;
    }
    fl.m_fieldHandles = std::move(fieldHandles);
    if (!sanitizeCommonObjectReferences(fl, "FIELDLIST common reference")) {
      rejectObject();
      continue;
    }
    fl.setDwgCommonObjectState(
        static_cast<std::int32_t>(fl.reactorHandles.size()),
        fl.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(candidate.sourceHandle,
                                                fl.hasDataStorageBinaryData()));
    if (writeDwgObjectWithCompletion(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            candidate.sourceHandle,
            [&fl, this] { return filter.m_dwgW->writeFieldList(&fl); },
            [&pendingReferences, this, fieldPolicy]() {
              for (const PendingFieldListReference &reference :
                   pendingReferences) {
                if (!recordRetainedReference(
                        reference.sourceHandle, reference.outputHandle,
                        DwgWriteSourceKind::Object, "FIELDLIST field",
                        reference.ordinal, fieldPolicy.wireHandleCode, true)) {
                  return false;
                }
              }
              return true;
            }) &&
        captureDwgFieldFrame(candidate)) {
      ++nativeFieldListObjects;
    } else {
      rejectObject();
    }
  }
  for (auto &candidate : filter.m_dwgFieldWritePlan.fieldCandidates) {
    if (!candidate.classAdmitted ||
        nativeFieldHandles.count(candidate.sourceHandle) == 0) {
      filter.m_writeFailed = true;
      continue;
    }
    DRW_Field f = candidate.payload;
    remapEntry(f);
    if (!remapRequiredFieldCadValue(f.m_value, "FIELD value", 0)) {
      rejectObject();
      continue;
    }
    bool childValuesValid = true;
    for (std::size_t ordinal = 0; ordinal < f.m_childValues.size(); ++ordinal) {
      auto &child = f.m_childValues[ordinal];
      if (!remapRequiredFieldCadValue(child.m_value, "FIELD child value",
                                      static_cast<std::uint32_t>(ordinal))) {
        childValuesValid = false;
        break;
      }
    }
    if (!childValuesValid) {
      rejectObject();
      continue;
    }
    if (!remapRequiredFieldChildren(f.m_childHandles) ||
        !remapRequiredFieldObjects(f.m_objectHandles)) {
      rejectObject();
      continue;
    }
    if (!sanitizeCommonObjectReferences(f, "FIELD common reference")) {
      rejectObject();
      continue;
    }
    f.setDwgCommonObjectState(
        static_cast<std::int32_t>(f.reactorHandles.size()),
        f.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(candidate.sourceHandle,
                                                f.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            candidate.sourceHandle,
            [&f, this] { return filter.m_dwgW->writeField(&f); }) &&
        captureDwgFieldFrame(candidate)) {
      ++nativeFieldObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &candidate : filter.m_dwgFieldWritePlan.fieldListCandidates) {
    if (!candidate.objectEmitted)
      continue;
    const bool targetsCommitted = std::all_of(
        candidate.fieldCandidateIndexes.cbegin(),
        candidate.fieldCandidateIndexes.cend(), [this](std::size_t fieldIndex) {
          return fieldIndex <
                     filter.m_dwgFieldWritePlan.fieldCandidates.size() &&
                 filter.m_dwgFieldWritePlan.fieldCandidates[fieldIndex]
                     .objectEmitted;
        });
    if (!targetsCommitted) {
      filter.m_writeFailed = true;
      rejectObject();
    }
  }
}

void RS_FilterDXFRW::DwgObjectWriter::writeDefinitions() {
  for (const auto &record : metadata.underlayDefinitions()) {
    if (nativeUnderlayDefinitionHandles.count(record.handle) == 0)
      continue;
    DRW_UnderlayDefinition definition = underlayDefinitionFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
      rejectObject();
      continue;
    }
    remapEntry(definition);
    if (!sanitizeCommonObjectReferences(
            definition, "UNDERLAYDEFINITION common reference")) {
      rejectObject();
      continue;
    }
    definition.setDwgCommonObjectState(
        static_cast<std::int32_t>(definition.reactorHandles.size()),
        definition.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, definition.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&definition, this] {
              return filter.m_dwgW->writeUnderlayDefinition(&definition);
            })) {
      ++nativeUnderlayDefinitionObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.pointCloudDefinitions()) {
    if (nativePointCloudDefinitionHandles.count(record.handle) == 0)
      continue;
    DRW_PointCloudDef definition = pointCloudDefinitionFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
      rejectObject();
      continue;
    }
    remapEntry(definition);
    if (!sanitizeCommonObjectReferences(
            definition, "POINTCLOUDDEFINITION common reference")) {
      rejectObject();
      continue;
    }
    definition.setDwgCommonObjectState(
        static_cast<std::int32_t>(definition.reactorHandles.size()),
        definition.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, definition.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&definition, this] {
              return filter.m_dwgW->writePointCloudDef(&definition);
            })) {
      ++nativePointCloudDefinitionObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.navisworksModelDefinitions()) {
    if (nativeNavisworksModelDefinitionHandles.count(record.handle) == 0)
      continue;
    DRW_NavisworksModelDef definition =
        navisworksModelDefinitionFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
      rejectObject();
      continue;
    }
    remapEntry(definition);
    if (!sanitizeCommonObjectReferences(
            definition, "NAVISWORKSMODELDEF common reference")) {
      rejectObject();
      continue;
    }
    definition.setDwgCommonObjectState(
        static_cast<std::int32_t>(definition.reactorHandles.size()),
        definition.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, definition.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&definition, this] {
              return filter.m_dwgW->writeNavisworksModelDef(&definition);
            })) {
      ++nativeNavisworksModelDefinitionObjects;
    } else {
      rejectObject();
    }
  }
  for (const auto &record : metadata.pointCloudColorMaps()) {
    if (nativePointCloudColorMapHandles.count(record.handle) == 0)
      continue;
    DRW_PointCloudColorMap colorMap = pointCloudColorMapFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(colorMap)) {
      rejectObject();
      continue;
    }
    remapEntry(colorMap);
    if (!sanitizeCommonObjectReferences(
            colorMap, "POINTCLOUDCOLORMAP common reference")) {
      rejectObject();
      continue;
    }
    colorMap.setDwgCommonObjectState(
        static_cast<std::int32_t>(colorMap.reactorHandles.size()),
        colorMap.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, colorMap.hasDataStorageBinaryData()));
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&colorMap, this] {
              return filter.m_dwgW->writePointCloudColorMap(&colorMap);
            })) {
      ++nativePointCloudColorMapObjects;
    } else {
      rejectObject();
    }
  }
}
