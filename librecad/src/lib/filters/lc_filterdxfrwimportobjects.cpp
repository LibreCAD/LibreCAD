/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's import of non-graphical objects, dictionaries, layouts and image links.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

/**
 * MLEADERSTYLE dictionary entry capture. Styles are kept in the DWG advanced
 * metadata store for future style resolution and raw/native round-trip work;
 * the current LC_MLeader entity still copies effective scalar values from the
 * entity itself.
 */
void RS_FilterDXFRW::addMLeaderStyle(const DRW_MLeaderStyle *data) {
  if (data == nullptr)
    return;
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addMLeaderStyle(*data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addMLeaderStyle: %s",
                  data->name.empty() ? "(unnamed)" : data->name.c_str());
}

void RS_FilterDXFRW::addDetailViewStyle(const DRW_DetailViewStyle &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDetailViewStyle(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addDetailViewStyle: %s",
                  data.m_modelDoc.m_displayName.empty()
                      ? data.m_modelDoc.m_description.c_str()
                      : data.m_modelDoc.m_displayName.c_str());
}

void RS_FilterDXFRW::addSectionViewStyle(const DRW_SectionViewStyle &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSectionViewStyle(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addSectionViewStyle: %s",
                  data.m_modelDoc.m_displayName.empty()
                      ? data.m_modelDoc.m_description.c_str()
                      : data.m_modelDoc.m_displayName.c_str());
}

void RS_FilterDXFRW::addBreakData(const DRW_BreakData &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addBreakData(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addBreakData: %d refs",
                  static_cast<int>(data.m_pointRefHandles.size()));
}

void RS_FilterDXFRW::addBreakPointRef(const DRW_BreakPointRef &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addBreakPointRef(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addBreakPointRef: %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addGroup(const DRW_Group &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addGroup(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addGroup: %s (%d handles)",
                  data.m_description.empty() ? "(unnamed)"
                                             : data.m_description.c_str(),
                  static_cast<int>(data.m_entityHandles.size()));
}

void RS_FilterDXFRW::addImageDefinitionReactor(
    const DRW_ImageDefinitionReactor &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addImageDefinitionReactor(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addImageDefinitionReactor: class version %d",
                  static_cast<int>(data.m_classVersion));
}

void RS_FilterDXFRW::addRasterVariables(const DRW_RasterVariables &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRasterVariables(data);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addRasterVariables: frame %d quality %d units %d",
      data.m_imageFrame, data.m_imageQuality, data.m_units);
}

void RS_FilterDXFRW::addSpatialFilter(const DRW_SpatialFilter &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSpatialFilter(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addSpatialFilter: %d boundary points",
                  static_cast<int>(data.m_boundaryPoints.size()));
}

void RS_FilterDXFRW::addGeoData(const DRW_GeoData &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addGeoData(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addGeoData: version %d",
                  static_cast<int>(data.m_version));
}

void RS_FilterDXFRW::addTableGeometry(const DRW_TableGeometry &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addTableGeometry(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addTableGeometry: %d x %d",
                  static_cast<int>(data.m_rowCount),
                  static_cast<int>(data.m_columnCount));
}

void RS_FilterDXFRW::addTableStyle(const DRW_TableStyle &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addTableStyle(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addTableStyle: %s",
                  data.m_name.empty() ? "(unnamed)" : data.m_name.c_str());
}

void RS_FilterDXFRW::addTableContent(const DRW_TableContentObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addTableContent(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addTableContent: %d x %d",
                  static_cast<int>(data.m_content.m_rows.size()),
                  static_cast<int>(data.m_content.m_columns.size()));
}

void RS_FilterDXFRW::addObjectContextData(const DRW_ObjectContextData &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addObjectContextData(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addObjectContextData: %s handle %d scale %d",
                  data.m_recordName.empty() ? "(object-context)"
                                            : data.m_recordName.c_str(),
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_scaleHandle));
}

void RS_FilterDXFRW::addCellStyleMap(const DRW_CellStyleMap &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addCellStyleMap(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addCellStyleMap: %d styles",
                  static_cast<int>(data.m_cellStyles.size()));
}

void RS_FilterDXFRW::addRawDxfObject(const DRW_RawDxfObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRawDxfObject(data);
  }
}

void RS_FilterDXFRW::addRawDxfEntity(const DRW_RawDxfObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRawDxfEntity(data);
  }
}

void RS_FilterDXFRW::addRawDxfSection(const DRW_RawDxfSection &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRawDxfSection(data);
  }
}

void RS_FilterDXFRW::addDxfClass(const DRW_Class &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDxfClass(data);
  }
}

void RS_FilterDXFRW::addUnsupportedObject(const DRW_UnsupportedObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addUnsupportedObject(data);
    // Cross-read P1: Navisworks (and related) stay metadata-only until typed
    // DRW models land; classify by CLASSES record name so they are not silent.
    const std::string &rn = data.m_recordName;
    if (rn.find("NAVISWORKS") != std::string::npos) {
      m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
          rn.empty() ? "NAVISWORKSMODEL" : rn, data.m_handle, 0,
          "metadata-only unsupported shell");
    }
  }
  m_unsupportedDwgObjects.push_back(data);
  RS_DEBUG->print(
      "RS_FilterDXFRW::addUnsupportedObject: %s handle %d (%d bytes)",
      data.m_recordName.empty() ? "(fixed)" : data.m_recordName.c_str(),
      static_cast<int>(data.m_handle),
      static_cast<int>(data.m_rawBytes.size()));
}

void RS_FilterDXFRW::addDwgFramePublication(
    const DRW_DwgFramePublication &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgFramePublication(data);
  }
}

void RS_FilterDXFRW::addDwgDictionaryMembership(
    const DRW_DwgDictionaryMembership &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgDictionaryMembership(data);
  }
}

void RS_FilterDXFRW::addDwgDictionaryWithDefaultMembership(
    const DRW_DwgDictionaryWithDefaultMembership &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgDictionaryWithDefaultMembership(
        data);
  }
}

void RS_FilterDXFRW::addDwgGroupMembership(const DRW_DwgGroupMembership &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgGroupMembership(data);
  }
}

void RS_FilterDXFRW::addDwgSortEntsMembership(
    const DRW_DwgSortEntsMembership &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgSortEntsMembership(data);
  }
}

void RS_FilterDXFRW::addDwgFieldListMembership(
    const DRW_DwgFieldListMembership &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgFieldListMembership(data);
  }
}

void RS_FilterDXFRW::addDwgFieldPayloadReceipt(
    const DRW_DwgFieldPayloadReceipt &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgFieldPayloadReceipt(data);
  }
}

void RS_FilterDXFRW::addDwgTypedReference(const DRW_DwgTypedReference &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgTypedReference(data);
  }
}

void RS_FilterDXFRW::addDwgBlockReachability(
    const DRW_DwgBlockReachability &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgBlockReachability(data);
  }
}

void RS_FilterDXFRW::addDwgFrameCoverageReport(
    const DRW_DwgFrameCoverageReport &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgFrameCoverageReport(data);
  }
}

void RS_FilterDXFRW::addDwgClassCoverageReport(
    const DRW_DwgClassCoverageReport &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDwgClassCoverageReport(data);
  }
}

void RS_FilterDXFRW::addRawDwgSection(const DRW_RawDwgSection &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRawDwgSection(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addRawDwgSection: %s (%d bytes)",
                  data.m_name.c_str(), static_cast<int>(data.m_data.size()));
}

void RS_FilterDXFRW::addDataStorage(const DRW_DataStorageSection &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDataStorage(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addDataStorage: %s records=%d",
                  data.m_name.c_str(), static_cast<int>(data.records.size()));
}

void RS_FilterDXFRW::addAcDbPlaceholder(const DRW_AcDbPlaceholder &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addAcDbPlaceholder(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addAcDbPlaceholder: %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addCsacDocumentOptions(
    const DRW_CsacDocumentOptions &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addCsacDocumentOptions(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addCsacDocumentOptions: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addContextDataManager(const DRW_ContextDataManager &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addContextDataManager(data);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addContextDataManager: handle %d sub-managers %d",
      static_cast<int>(data.handle), static_cast<int>(data.subManagers.size()));
}

void RS_FilterDXFRW::addProxyEntity(const DRW_ProxyEntity &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addProxyEntity(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addProxyEntity: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addVbaProject(const DRW_VbaProject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addVbaProject(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addVbaProject: handle %d bytes %d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_data.size()));
}

void RS_FilterDXFRW::addProxyObject(const DRW_ProxyObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addProxyObject(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addProxyObject: handle %d",
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addSun(const DRW_Sun &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSun(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addSun: handle %d on=%d",
                  static_cast<int>(data.handle), data.m_isOn ? 1 : 0);
}

// ── Cross-read parity: metadata-only family exposure (no RS document geometry)
// ──
void RS_FilterDXFRW::addPointCloud(const DRW_PointCloud *data) {
  if (m_graphic != nullptr && data != nullptr) {
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "POINTCLOUD", data->handle, data->parentHandle, data->savedFilename);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addPointCloud: metadata-only handle %d",
                  data ? static_cast<int>(data->handle) : 0);
}

void RS_FilterDXFRW::addPointCloudEx(const DRW_PointCloudEx *data) {
  if (m_graphic != nullptr && data != nullptr) {
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "POINTCLOUDEX", data->handle, data->parentHandle, data->name);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addPointCloudEx: metadata-only handle %d",
                  data ? static_cast<int>(data->handle) : 0);
}

void RS_FilterDXFRW::addNavisworksModel(const DRW_NavisworksModel *data) {
  if (m_graphic != nullptr && data != nullptr) {
    m_graphic->dwgAdvancedMetadata().addNavisworksModel(*data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "NAVISWORKSMODEL", data->handle, data->parentHandle);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addNavisworksModel: metadata-only handle %d",
                  data ? static_cast<int>(data->handle) : 0);
}

void RS_FilterDXFRW::addPointCloudDef(const DRW_PointCloudDef &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addPointCloudDef(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "POINTCLOUDDEF", data.handle, data.parentHandle, data.m_sourceFilename);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addPointCloudDef: kind %d handle %d",
                  static_cast<int>(data.m_kind), static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addNavisworksModelDef(const DRW_NavisworksModelDef &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addNavisworksModelDef(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "NAVISWORKSMODELDEF", data.handle, data.parentHandle, data.m_path);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addNavisworksModelDef: handle %d path %s",
                  static_cast<int>(data.handle), data.m_path.c_str());
}

void RS_FilterDXFRW::addPointCloudColorMap(const DRW_PointCloudColorMap &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addPointCloudColorMap(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "POINTCLOUDCOLORMAP", data.handle, data.parentHandle);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addPointCloudColorMap: handle %d ramps %d/%d",
      static_cast<int>(data.handle), static_cast<int>(data.m_colorRampCount),
      static_cast<int>(data.m_classificationColorRampCount));
}

void RS_FilterDXFRW::addBackground(const DRW_Background &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addBackground(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "BACKGROUND", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addMaterial(const DRW_Material &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addMaterial(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "MATERIAL", data.handle, data.parentHandle, data.m_name);
  }
}

void RS_FilterDXFRW::addRenderSettings(const DRW_RenderSettings &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addRenderSettings(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "RENDERSETTINGS", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addSunStudy(const DRW_SunStudy &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSunStudy(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure("SUNSTUDY", data.handle,
                                                        data.parentHandle);
  }
}

void RS_FilterDXFRW::addMotionPath(const DRW_MotionPath &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addMotionPath(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "MOTIONPATH", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addCurvePath(const DRW_CurvePath &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addCurvePath(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "CURVEPATH", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addPointPath(const DRW_PointPath &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addPointPath(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "POINTPATH", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addObjectPtr(const DRW_ObjectPtr &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addObjectPtr(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "OBJECT_PTR", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addPartialViewingIndex(
    const DRW_PartialViewingIndex &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addPartialViewingIndex(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "PARTIAL_VIEWING_INDEX", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addDbColor(const DRW_DbColor &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDbColor(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure("DBCOLOR", data.handle,
                                                        data.parentHandle);
  }
}

void RS_FilterDXFRW::addDimensionAssociation(
    const DRW_DimensionAssociation &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDimensionAssociation(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure("DIMASSOC", data.handle,
                                                        data.parentHandle);
  }
}

void RS_FilterDXFRW::addEvaluationGraph(const DRW_EvaluationGraph &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addEvaluationGraph(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "EVALUATION_GRAPH", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addBlockRepresentationData(
    const DRW_BlockRepresentationData &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addBlockRepresentationData(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "BLOCKREPRESENTATIONDATA", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addSection(const DRW_Section &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSection(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure("SECTION", data.handle,
                                                        data.parentHandle);
  }
}

void RS_FilterDXFRW::addSectionObject(const DRW_SectionObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSectionObject(data);
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "SECTIONOBJECT", data.handle, data.parentHandle);
  }
}

void RS_FilterDXFRW::addMPolygon(const DRW_MPolygon *data) {
  // Prefer hatch rendering path for geometry, but also record metadata
  // exposure.
  if (m_graphic != nullptr && data != nullptr) {
    m_graphic->dwgAdvancedMetadata().noteFamilyExposure(
        "MPOLYGON", data->handle, data->parentHandle);
  }
  addHatch(data);
}

void RS_FilterDXFRW::addDictionary(const DRW_Dictionary &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDictionary(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addDictionary: handle %d entries=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_entries.size()));
}

void RS_FilterDXFRW::addXRecord(const DRW_XRecord &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addXRecord(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addXRecord: handle %d values=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_values.size()));
}

void RS_FilterDXFRW::addLayout(const DRW_Layout &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addLayout(data);
    // PR 11 — populate activeLayoutHandle on first import.  AutoCAD uses
    // tabOrder=0 for the default-visible paper-space layout; if no layout
    // carries tabOrder=0 (rare — most DWGs have one), fall back to the
    // first layout added so the UI still has a non-zero handle to display.
    // setActiveLayoutHandle bumps the modified flag only on actual change,
    // so re-loading the same DWG idempotently leaves the dirty state alone.
    if (m_graphic->activeLayoutHandle() == 0u && data.handle != 0u) {
      const bool isDefaultTab = data.tabOrder == 0;
      const bool isFirstLayout = m_graphic->layouts().size() == 1;
      if (isDefaultTab || isFirstLayout) {
        m_graphic->setActiveLayoutHandle(data.handle);
      }
    }
  }
  RS_DEBUG->print("RS_FilterDXFRW::addLayout: handle %d name=%s viewports=%d",
                  static_cast<int>(data.handle), data.name.c_str(),
                  static_cast<int>(data.viewportHandles.size()));
}

// PR 8d.2a — five small no-storage OBJECTS families.  All custom-class
// (≥ 500); the filter routes each call into round-trip-grade metadata
// storage so RS_FilterDXFRW::writeObjects can dispatch the native writer.
void RS_FilterDXFRW::addScale(const DRW_Scale &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addScale(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addScale: handle %d name=%s factor=%f",
                  static_cast<int>(data.handle), data.name.c_str(),
                  data.scaleFactor());
}

void RS_FilterDXFRW::addIDBuffer(const DRW_IDBuffer &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addIDBuffer(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addIDBuffer: handle %d ids=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.objIds.size()));
}

void RS_FilterDXFRW::addIndex(const DRW_Index &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addIndex(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addIndex: handle %d ts=%u/%u",
                  static_cast<int>(data.handle),
                  static_cast<unsigned>(data.timestamp1),
                  static_cast<unsigned>(data.timestamp2));
}

void RS_FilterDXFRW::addLayerIndex(const DRW_LayerIndex &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addLayerIndex(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addLayerIndex: handle %d entries=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.entries.size()));
}

void RS_FilterDXFRW::addSpatialIndex(const DRW_SpatialIndex &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSpatialIndex(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addSpatialIndex: handle %d ts=%u/%u",
                  static_cast<int>(data.handle),
                  static_cast<unsigned>(data.timestamp1),
                  static_cast<unsigned>(data.timestamp2));
}

void RS_FilterDXFRW::addDictionaryVar(const DRW_DictionaryVar &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDictionaryVar(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addDictionaryVar: handle %d schema=%d",
                  static_cast<int>(data.handle), data.m_schema);
}

// PR 8d.2b — four larger no-storage OBJECTS families.  All custom-class
// (513-516); filter routes each call into round-trip-grade metadata storage
// so RS_FilterDXFRW::writeObjects can dispatch the native writer.
void RS_FilterDXFRW::addDictionaryWithDefault(
    const DRW_DictionaryWithDefault &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDictionaryWithDefault(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addDictionaryWithDefault: handle %d "
                  "entries=%d default=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_entries.size()),
                  static_cast<int>(data.m_defaultEntryHandle));
}

void RS_FilterDXFRW::addSortEntsTable(const DRW_SortEntsTable &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addSortEntsTable(data);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addSortEntsTable: handle %d entries=%d block=%d",
      static_cast<int>(data.handle),
      static_cast<int>(data.m_entityHandles.size()),
      static_cast<int>(data.m_blockOwnerHandle));
}

void RS_FilterDXFRW::addFieldList(const DRW_FieldList &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addFieldList(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addFieldList: handle %d fields=%d",
                  static_cast<int>(data.handle),
                  static_cast<int>(data.m_fieldHandles.size()));
}

void RS_FilterDXFRW::addDataTable(const DRW_DataTable &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDataTable(data);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addDataTable: handle %d name=%s cols=%d rows=%d",
      static_cast<int>(data.handle), data.tableName.c_str(),
      static_cast<int>(data.columnCount), static_cast<int>(data.rowCount));
}

void RS_FilterDXFRW::addDynamicBlockObject(const DRW_DynamicBlockObject &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addDynamicBlockObject(data);
  }
  RS_DEBUG->print(
      "RS_FilterDXFRW::addDynamicBlockObject: handle %d rec=%s kind=%d",
      static_cast<int>(data.handle), data.m_recordName.c_str(),
      static_cast<int>(data.m_kind));
}

void RS_FilterDXFRW::addField(const DRW_Field &data) {
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addField(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addField: handle %d evaluator=%s code=%s",
                  static_cast<int>(data.handle), data.m_evaluatorId.c_str(),
                  data.m_fieldCode.c_str());
}

void RS_FilterDXFRW::addAssociativeObject(const DRW_AssociativeObject &data) {
  // TODO: Reconstruct associative dimension/dynamic-block relationship graphs
  // from these shell objects after native consumers exist.
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addAssociativeObject(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addAssociativeObject: %s handle %d",
                  data.m_recordName.empty() ? "(assoc)"
                                            : data.m_recordName.c_str(),
                  static_cast<int>(data.handle));
}

void RS_FilterDXFRW::addAcShHistoryObject(const DRW_AcShHistoryObject &data) {
  // TODO: Connect ACSH history nodes to 3DSOLID modeler geometry history.
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addAcShObject(data);
  }
  RS_DEBUG->print("RS_FilterDXFRW::addAcShHistoryObject: %s handle %d",
                  data.m_recordName.empty() ? "(acsh)"
                                            : data.m_recordName.c_str(),
                  static_cast<int>(data.handle));
}

/**
 * Implementation of the method which links image entities to image files.
 */
void RS_FilterDXFRW::linkImage(const DRW_ImageDef *data) {
  RS_DEBUG->print("RS_FilterDXFRW::linkImage");
  if (m_graphic != nullptr && data != nullptr)
    m_graphic->dwgAdvancedMetadata().addImageDefinition(*data);

  if (data == nullptr)
    return;

  const int handle = data->handle;
  QString sfile(QString::fromUtf8(data->name.c_str()));
  const QFileInfo fiDxf(m_file);
  const QFileInfo fiBitmap(sfile);

  // try to find the image file:

  // first: absolute path:
  if (!fiBitmap.exists()) {
    RS_DEBUG->print("File %s doesn't exist.",
                    (const char *)QFile::encodeName(sfile));
    // try relative path:
    const QString f1 = fiDxf.absolutePath() + "/" + sfile;
    if (QFileInfo::exists(f1)) {
      sfile = f1;
    } else {
      RS_DEBUG->print("File %s doesn't exist.",
                      (const char *)QFile::encodeName(f1));
      // try drawing path:
      const QString f2 = fiDxf.absolutePath() + "/" + fiBitmap.fileName();
      if (QFileInfo::exists(f2)) {
        sfile = f2;
      } else {
        RS_DEBUG->print("File %s doesn't exist.",
                        (const char *)QFile::encodeName(f2));
      }
    }
  }

  // Also link images in subcontainers (e.g. inserts):
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*m_graphic, RS2::ResolveNone}.entities()) {
    if (e->rtti() == RS2::EntityImage) {
      const auto img = static_cast<RS_Image *>(e);
      if (img->getHandle() == handle) {
        img->setFile(sfile);
        RS_DEBUG->print("image found: %s",
                        (const char *)QFile::encodeName(img->getFile()));
        img->update();
      }
    }
  }

  // update images in blocks:
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    const RS_Block *b = m_graphic->blockAt(i);
    for (RS_Entity *e :
         lc::LC_ContainerTraverser{*b, RS2::ResolveNone}.entities()) {
      if (e->rtti() == RS2::EntityImage) {
        const auto img = static_cast<RS_Image *>(e);
        if (img->getHandle() == handle) {
          img->setFile(sfile);
          RS_DEBUG->print("image in block found: %s",
                          (const char *)QFile::encodeName(img->getFile()));
          img->update();
        }
      }
    }
  }
  RS_DEBUG->print("linking image: OK");
}
