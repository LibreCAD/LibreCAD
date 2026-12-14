/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Write DXF objects and select the native DWG records before raw replay.

#include "lc_filterdxfrwdwgobjectrecords.h"
#include "lc_filterdxfrwdwgobjectwriter.h"

using namespace LC_FilterDxfrwDetail;

namespace {

void overlayActivePlotSettings(DRW_PlotSettings &target,
                               LC_PlotSettings &source) {
  const QString pages = QString("%1x%2")
                            .arg(source.getPagesNumHoriz())
                            .arg(source.getPagesNumVert());
  target.plotViewName = pages.toStdString();
  target.marginLeft = source.getMarginLeftMm();
  target.marginTop = source.getMarginTopMm();
  target.marginRight = source.getMarginRightMm();
  target.marginBottom = source.getMarginBottomMm();
  target.currentStyleSheet = source.getCurrentStyleName().toStdString();
  target.pageSetupName = source.getPaperSizeName().toStdString();
  target.paperWidth = source.getPaperWidthMm();
  target.paperHeight = source.getPaperHeightMm();
  target.plotOriginX = source.getOriginOffsetXMm();
  target.plotOriginY = source.getOriginOffsetYMm();
  target.windowMinX = source.getPlotWindowLowerLeftX();
  target.windowMinY = source.getPlotWindowLowerLeftY();
  target.windowMaxX = source.getPlotWindowUpperRightX();
  target.windowMaxY = source.getPlotWindowUpperRightY();
  target.realWorldUnits = source.getCustomPrintScalePaperUnitsNumerator();
  target.drawingUnits = source.getCustomPrintScaleDrawingUnitsDenominator();
  target.plotLayoutFlags = source.getPlotLayoutFlag();
  target.paperUnits = source.getPlotPaperUnits();
  target.plotRotation = source.getPlotRotation();
  target.plotType = source.getPlotType();
  target.scaleType = source.getStandardScaleType();
  target.shadePlotMode = source.getShadePlotMode();
  target.shadePlotResLevel = source.getShadePlotResolutionMode();
  target.shadePlotCustomDPI = source.getShadePlotCustomDpi();
  target.scaleFactor = source.getStandardScaleFactor();
  target.paperImageOriginX = source.getPaperImageOriginX();
  target.paperImageOriginY = source.getPaperImageOriginY();
}

bool hasReplayableRawVbaProject(const LC_DwgAdvancedMetadata &metadata,
                                std::uint32_t handle,
                                DRW::Version targetVersion) {
  if (handle == 0)
    return false;
  for (const auto &record : metadata.rawObjects()) {
    if (record.handle == handle && record.version == targetVersion &&
        isVbaProjectRawObject(record) &&
        LC_DwgAdvancedMetadata::rawReplayBlocker(record) ==
            LC_DwgAdvancedMetadata::ReplayBlocker::None) {
      return true;
    }
  }
  return false;
}

DRW_AcDbPlaceholder placeholderFromMetadata(
    const LC_DwgAdvancedMetadata::PlaceholderRecord &record) {
  DRW_AcDbPlaceholder placeholder;
  placeholder.handle = record.handle;
  placeholder.parentHandle = record.parentHandle;
  placeholder.appData = record.appData;
  restoreTableEntryExtData(placeholder, record.extData);
  placeholder.reactorHandles = record.reactorHandles;
  placeholder.xDictHandle = record.xDictHandle;
  placeholder.setDwgCommonObjectState(
      static_cast<std::int32_t>(record.reactorHandles.size()), record.xDictFlag,
      record.hasDsData);
  return placeholder;
}

DRW_XRecord
xrecordFromMetadata(const LC_DwgAdvancedMetadata::XRecordRecord &record) {
  DRW_XRecord xrecord;
  xrecord.handle = record.handle;
  xrecord.parentHandle = record.parentHandle;
  xrecord.m_cloning = record.cloning;
  xrecord.m_values = record.values;
  xrecord.m_handleValues = record.handleValues;
  xrecord.m_dataEntries = record.dataEntries;
  xrecord.m_rawData = record.rawData;
  xrecord.m_rawDataValid = record.rawDataValid;
  xrecord.appData = record.appData;
  restoreTableEntryExtData(xrecord, record.extData);
  xrecord.reactorHandles = record.reactorHandles;
  xrecord.xDictHandle = record.xDictHandle;
  xrecord.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                  record.hasDsData);
  return xrecord;
}

DRW_Layout
layoutFromMetadata(const LC_DwgAdvancedMetadata::LayoutRecord &record) {
  DRW_Layout layout;
  layout.handle = record.handle;
  layout.parentHandle = record.parentHandle;
  layout.appData = record.appData;
  restoreTableEntryExtData(layout, record.extData);
  layout.reactorHandles = record.reactorHandles;
  layout.xDictHandle = record.xDictHandle;
  layout.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                                 record.hasDsData);
  // PlotSettings prefix.
  layout.pageSetupName = record.pageSetupName;
  layout.printerConfig = record.printerConfig;
  layout.plotLayoutFlags = record.plotLayoutFlags;
  layout.marginLeft = record.marginLeft;
  layout.marginBottom = record.marginBottom;
  layout.marginRight = record.marginRight;
  layout.marginTop = record.marginTop;
  layout.paperWidth = record.paperWidth;
  layout.paperHeight = record.paperHeight;
  layout.paperSize = record.paperSize;
  layout.plotOriginX = record.plotOriginX;
  layout.plotOriginY = record.plotOriginY;
  layout.paperUnits = record.paperUnits;
  layout.plotRotation = record.plotRotation;
  layout.plotType = record.plotType;
  layout.windowMinX = record.windowMinX;
  layout.windowMinY = record.windowMinY;
  layout.windowMaxX = record.windowMaxX;
  layout.windowMaxY = record.windowMaxY;
  layout.plotViewName = record.plotViewName;
  layout.realWorldUnits = record.realWorldUnits;
  layout.drawingUnits = record.drawingUnits;
  layout.currentStyleSheet = record.currentStyleSheet;
  layout.scaleType = record.scaleType;
  layout.scaleFactor = record.scaleFactor;
  layout.paperImageOriginX = record.paperImageOriginX;
  layout.paperImageOriginY = record.paperImageOriginY;
  layout.shadePlotMode = record.shadePlotMode;
  layout.shadePlotResLevel = record.shadePlotResLevel;
  layout.shadePlotCustomDPI = record.shadePlotCustomDPI;
  // Layout-specific.
  layout.name = record.name;
  layout.layoutFlags = record.layoutFlags;
  layout.tabOrder = record.tabOrder;
  layout.ucsOrigin = record.ucsOrigin;
  layout.limMinX = record.limMinX;
  layout.limMinY = record.limMinY;
  layout.limMaxX = record.limMaxX;
  layout.limMaxY = record.limMaxY;
  layout.insPoint = record.insPoint;
  layout.ucsXAxis = record.ucsXAxis;
  layout.ucsYAxis = record.ucsYAxis;
  layout.elevation = record.elevation;
  layout.orthoViewType = record.orthoViewType;
  layout.extMin = record.extMin;
  layout.extMax = record.extMax;
  layout.viewportCount = record.viewportCount;
  layout.plotViewHandle.ref = record.plotViewHandle;
  layout.shadePlotHandle.ref = record.shadePlotHandle;
  layout.paperSpaceBlockRecordHandle.ref = record.paperSpaceBlockRecordHandle;
  layout.lastActiveViewportHandle.ref = record.lastActiveViewportHandle;
  layout.baseUcsHandle.ref = record.baseUcsHandle;
  layout.namedUcsHandle.ref = record.namedUcsHandle;
  layout.viewportHandles = record.viewportHandles;
  return layout;
}

DRW_MLineStyle
mlineStyleFromMetadata(const LC_DwgAdvancedMetadata::MLineStyleRecord &record) {
  DRW_MLineStyle s;
  s.handle = record.handle;
  s.parentHandle = record.parentHandle;
  s.appData = record.appData;
  restoreTableEntryExtData(s, record.extData);
  s.reactorHandles = record.reactorHandles;
  s.xDictHandle = record.xDictHandle;
  s.setDwgCommonObjectState(record.numReactors, record.xDictFlag,
                            record.hasDsData);
  s.name = record.name;
  s.flags = record.flags;
  s.description = record.description;
  s.fillColor = record.fillColor;
  s.startAngle = record.startAngle;
  s.endAngle = record.endAngle;
  s.elements.reserve(record.elements.size());
  for (const auto &er : record.elements) {
    DRW_MLineElement e;
    e.offset = er.offset;
    e.color = er.color;
    e.color24 = er.color24;
    e.linetypeIndex = er.linetypeIndex;
    e.linetypeHandle = er.linetypeHandle;
    e.linetype = er.linetype;
    s.elements.push_back(std::move(e));
  }
  return s;
}

} // namespace

void RS_FilterDXFRW::writeObjects() {
  if (m_dwgW) {
    if (!validateDwgDataStorageAdmissionSummary(
            /*requireClassAdmission=*/true)) {
      m_writeFailed = true;
      m_dwgW->markDwgWriteFailure();
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: DataStorage admission diverged before OBJECTS");
      return;
    }
    if (!validateDwgExportAdmissionPlan(DwgOpaqueTableFailurePhase::Objects)) {
      m_writeFailed = true;
      m_dwgW->markDwgWriteFailure();
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: DWG export admission changed before OBJECTS");
      return;
    }
    if (!validateDwgFieldWritePlan(/*requireClassAdmission=*/true)) {
      m_writeFailed = true;
      m_dwgW->markDwgWriteFailure();
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG FIELD admission changed before "
                      "OBJECTS");
      return;
    }
    DwgObjectWriter(*this).write();
    return;
  }
  /* PLOTSETTINGS */
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  LC_PlotSettings *gps = m_graphic->getPlotSettings();
  if (gps == nullptr) {
    m_writeFailed = true;
    return;
  }
  const auto writePlotSettings = [this, gps](DRW_PlotSettings ps,
                                             bool overlayActiveSettings) {
    if (overlayActiveSettings) {
      overlayActivePlotSettings(ps, *gps);
      if (!setManualPrintLayout(ps, gps->hasManualPrintLayout())) {
        m_writeFailed = true;
        return;
      }
    }
    noteDxfWrite(m_dxfW->writePlotSettings(&ps));
  };
  if (metadata.plotSettings().empty()) {
    writePlotSettings(DRW_PlotSettings{}, true);
  } else {
    for (std::size_t index = 0; index < metadata.plotSettings().size(); ++index)
      writePlotSettings(metadata.plotSettings()[index], index == 0);
  }

  // Slice A2: re-emit OBJECTS captured verbatim on read (A1) so a LibreCAD DXF
  // round-trip preserves unmodeled objects rather than dropping them. Records
  // live on the graphic, so this (separate) write-filter instance still sees
  // them. Skip handles the codec regenerates itself (source ACAD_GROUP dict,
  // C/D collisions — see m_dxfSuppressedObjectHandles set up in fileExport) so
  // routed named dictionaries don't duplicate the root/group dictionaries.
  if (m_graphic != nullptr) {
    for (const DRW_RawDxfObject &rawObject :
         m_graphic->dwgAdvancedMetadata().rawDxfObjects()) {
      if ((rawObject.handle != 0 &&
           m_dxfSuppressedObjectHandles.count(rawObject.handle) != 0) ||
          !replaysInDxfExport(rawObject.m_version))
        continue;
      DRW_RawDxfObject object = rawObject;
      noteDxfWrite(m_dxfW->writeRawDxfObject(&object));
    }

    // F4: typed DXF emit for the routed data-only OBJECTS the DWG reader stores
    // ONLY in typed metadata (NOT the raw net) — SUN/SCALE/DICTIONARYVAR/
    // RASTERVARIABLES. On DWG->DXF these are absent from the raw net, so the
    // loop above never emits them; emit them natively here so the type is
    // preserved. DEDUP vs the raw net: a DXF-READ object lives in BOTH the
    // typed metadata AND the raw net (processSun calls addSun AND
    // addRawDxfObject), so it was already re-emitted above — skip the typed
    // emit when its code-5 handle is already in the raw net to avoid a
    // double-emit. (Build the raw-handle set once.) Only ReplayAllowed,
    // nonzero-handle records are emitted; handles are reserved and a CLASS
    // record is registered in fileExport's pre-write pass.
    const auto &metadata = m_graphic->dwgAdvancedMetadata();
    std::set<std::uint32_t> rawHandles;
    for (const DRW_RawDxfObject &o : metadata.rawDxfObjects())
      if (o.handle != 0 && replaysInDxfExport(o.m_version))
        rawHandles.insert(o.handle);
    auto emitTyped = [&](std::uint32_t handle,
                         LC_DwgAdvancedMetadata::ReplayState state) {
      return handle != 0 &&
             state == LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
             rawHandles.count(handle) == 0;
    };
    // F4f-3: owner fallback. A data-only OBJECT's 330 parent must resolve to
    // an object that actually exists in the output, else ezdxf deletes the
    // object (INVALID_OWNER_HANDLE). A parent is reachable iff it is 0 (->
    // root C), a named parent dict we emit (F4f-2), or a raw-net object
    // re-emitted verbatim. Otherwise (e.g. a SUN owned by a per-viewport ACAD
    // dict LibreCAD never materializes) zero it so writeObjectOwner emits C.
    auto resolveOwner = [&](std::uint32_t parent) -> int {
      if (parent == 0 || m_dxfEmittedNamedDictHandles.count(parent) != 0 ||
          rawHandles.count(parent) != 0)
        return static_cast<int>(m_dxfW->remapHandle(parent));
      return 0; // dangling -> owner C
    };
    for (const auto &record : metadata.suns()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Sun sun = sunFromMetadata(record);
      sun.handle = m_dxfW->remapHandle(sun.handle);
      sun.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeSun(&sun));
    }
    for (const auto &record : metadata.scales()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Scale scale = scaleFromMetadata(record);
      scale.handle = m_dxfW->remapHandle(scale.handle);
      scale.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeScale(&scale));
    }
    for (const auto &record : metadata.dictionaryVars()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_DictionaryVar dv = dictionaryVarFromMetadata(record);
      dv.handle = m_dxfW->remapHandle(dv.handle);
      dv.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeDictionaryVar(&dv));
    }
    for (const auto &record : metadata.rasterVariables()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_RasterVariables rv = rasterVariablesFromMetadata(record);
      rv.handle = m_dxfW->remapHandle(rv.handle);
      rv.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeRasterVariables(&rv));
    }
    // MLEADERSTYLE is a custom object with a CLASS record. This is
    // load-bearing for later MLEADER DXF completion, since MLEADER entities
    // reference these styles by handle.
    for (const auto &record : metadata.mleaderStyles()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_MLeaderStyle style = mleaderStyleFromMetadata(record);
      style.handle = m_dxfW->remapHandle(style.handle);
      style.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeMLeaderStyle(&style));
    }
    // SLICE 1: MLINESTYLE (FIXED built-in, no CLASS). DWG read populates only
    // typed metadata; DXF read keeps it in the raw net (so emitTyped dedups by
    // handle). The STANDARD mline style is present in most drawings.
    for (const auto &record : metadata.mlineStyles()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_MLineStyle style = mlineStyleFromMetadata(record);
      style.handle = m_dxfW->remapHandle(style.handle);
      style.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeMLineStyle(&style));
    }
    // LAYOUT is a fixed built-in object. It is typed metadata only on DXF
    // read too, so emit it here and let the prepass materialize ACAD_LAYOUT
    // when the source had a reachable layout dictionary.
    for (const auto &record : metadata.layouts()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Layout layout = layoutFromMetadata(record);
      layout.handle = m_dxfW->remapHandle(layout.handle);
      layout.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeLayout(&layout));
    }
    // GEODATA is a custom object with a CLASS record. DWG read captures all
    // typed fields, including mesh points/faces, so emit it on DWG->DXF.
    for (const auto &record : metadata.geoData()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_GeoData gd = geoDataFromMetadata(record);
      gd.handle = m_dxfW->remapHandle(gd.handle);
      gd.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeGeoData(&gd));
    }
    // SPATIAL_FILTER is a custom object with a CLASS record. The parent is
    // usually an extension dictionary; resolve it through the materialized
    // dictionary set so exported DXF owners are reachable.
    for (const auto &record : metadata.spatialFilters()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_SpatialFilter sf = spatialFilterFromMetadata(record);
      sf.handle = m_dxfW->remapHandle(sf.handle);
      sf.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeSpatialFilter(&sf));
    }
    // SORTENTSTABLE is a custom object with entity draw-order references.
    // dxfRW remaps source entity handles to the minted DXF entity handles.
    for (const auto &record : metadata.sortEntsTables()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_SortEntsTable se = sortEntsTableFromMetadata(record);
      se.handle = m_dxfW->remapHandle(se.handle);
      se.parentHandle = resolveOwner(record.parentHandle);
      // The block record whose entities it orders, under its written handle.
      se.m_blockOwnerHandle = m_dxfW->remapHandle(se.m_blockOwnerHandle);
      noteDxfWrite(m_dxfW->writeSortEntsTable(&se));
    }
    // FIELD/FIELDLIST are custom objects. Emit FIELD first so FIELDLIST 330
    // references point at an object that already exists in OBJECTS.
    for (const auto &record : metadata.fields()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Field field = fieldFromMetadata(record);
      field.handle = m_dxfW->remapHandle(field.handle);
      field.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeField(&field));
    }
    for (const auto &record : metadata.fieldLists()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_FieldList fieldList = fieldListFromMetadata(record);
      fieldList.handle = m_dxfW->remapHandle(fieldList.handle);
      fieldList.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeFieldList(&fieldList));
    }
    // SLICE 2: WIPEOUTVARIABLES (custom, CLASS registered). Same dedup-vs-raw
    //-net + owner re-attach as the other data-only OBJECTS.
    for (const auto &record : metadata.wipeoutVariables()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_WipeoutVariables wv = wipeoutVariablesFromMetadata(record);
      wv.handle = m_dxfW->remapHandle(wv.handle);
      wv.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeWipeoutVariables(&wv));
    }
    for (const auto &record : metadata.pointCloudDefinitions()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_PointCloudDef definition = pointCloudDefinitionFromMetadata(record);
      definition.handle = m_dxfW->remapHandle(definition.handle);
      definition.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writePointCloudDef(&definition));
    }
    for (const auto &record : metadata.navisworksModelDefinitions()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_NavisworksModelDef definition =
          navisworksModelDefinitionFromMetadata(record);
      definition.handle = m_dxfW->remapHandle(definition.handle);
      definition.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeNavisworksModelDef(&definition));
    }
    for (const auto &record : metadata.pointCloudColorMaps()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_PointCloudColorMap colorMap = pointCloudColorMapFromMetadata(record);
      colorMap.handle = m_dxfW->remapHandle(colorMap.handle);
      colorMap.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writePointCloudColorMap(&colorMap));
    }
    for (const auto &record : metadata.backgrounds()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Background background = backgroundFromMetadata(record);
      background.handle = m_dxfW->remapHandle(background.handle);
      background.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeBackground(&background,
                                           backgroundRecordName(record.kind)));
    }
    for (const auto &record : metadata.materials()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Material material = materialFromMetadata(record);
      material.handle = m_dxfW->remapHandle(material.handle);
      material.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeMaterial(&material));
    }
    for (const auto &record : metadata.renderSettings()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_RenderSettings settings = renderSettingsFromMetadata(record);
      settings.handle = m_dxfW->remapHandle(settings.handle);
      settings.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeRenderSettings(
          &settings, renderSettingsRecordName(record.kind)));
    }
    for (const auto &record : metadata.sunStudies()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_SunStudy study = sunStudyFromMetadata(record);
      study.handle = m_dxfW->remapHandle(study.handle);
      study.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeSunStudy(&study));
    }
    for (const auto &record : metadata.motionPaths()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_MotionPath path = motionPathFromMetadata(record);
      path.handle = m_dxfW->remapHandle(path.handle);
      path.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeMotionPath(&path));
    }
    for (const auto &record : metadata.curvePaths()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_CurvePath path = curvePathFromMetadata(record);
      path.handle = m_dxfW->remapHandle(path.handle);
      path.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeCurvePath(&path));
    }
    for (const auto &record : metadata.pointPaths()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_PointPath path = pointPathFromMetadata(record);
      path.handle = m_dxfW->remapHandle(path.handle);
      path.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writePointPath(&path));
    }
    for (const auto &record : metadata.objectPtrs()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_ObjectPtr object = objectPtrFromMetadata(record);
      object.handle = m_dxfW->remapHandle(object.handle);
      object.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeObjectPtr(&object));
    }
    for (const auto &record : metadata.partialViewingIndexes()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_PartialViewingIndex index = partialViewingIndexFromMetadata(record);
      index.handle = m_dxfW->remapHandle(index.handle);
      index.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writePartialViewingIndex(&index));
    }
    for (const auto &record : metadata.dbColors()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_DbColor color = dbColorFromMetadata(record);
      color.handle = m_dxfW->remapHandle(color.handle);
      color.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeDbColor(&color));
    }
    for (const auto &record : metadata.dimensionAssociations()) {
      DRW_DimensionAssociation association =
          dimensionAssociationFromMetadata(record);
      association.handle = m_dxfW->remapHandle(association.handle);
      if (!canWriteNativeDimensionAssociation(association) ||
          !emitTyped(record.handle, record.replayState))
        continue;
      association.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeDimensionAssociation(&association));
    }
    for (const auto &record : metadata.evaluationGraphs()) {
      DRW_EvaluationGraph graph = evaluationGraphFromMetadata(record);
      graph.handle = m_dxfW->remapHandle(graph.handle);
      if (!canWriteNativeEvaluationGraph(graph) ||
          !emitTyped(record.handle, record.replayState))
        continue;
      graph.parentHandle = resolveOwner(record.parentHandle);
      noteDxfWrite(m_dxfW->writeEvaluationGraph(&graph));
    }
    for (const auto &record : metadata.sections()) {
      if (!emitTyped(record.handle, record.replayState))
        continue;
      DRW_Section section = sectionFromMetadata(record);
      section.handle = m_dxfW->remapHandle(section.handle);
      section.parentHandle = resolveOwner(record.parentHandle);
      if (section.m_kind == DRW_Section::Manager) {
        for (auto &handle : section.m_sectionHandles) {
          handle = m_dxfW->remapHandle(m_dxfW->remapEntityHandle(handle));
        }
        section.m_sectionCount =
            static_cast<std::int32_t>(section.m_sectionHandles.size());
      } else {
        for (auto &type : section.m_types) {
          for (auto &handle : type.m_sourceHandles) {
            handle = m_dxfW->remapHandle(m_dxfW->remapEntityHandle(handle));
          }
        }
      }
      noteDxfWrite(
          m_dxfW->writeSection(&section, sectionRecordName(record.kind)));
    }
  }
}

bool RS_FilterDXFRW::DwgObjectWriter::prepareNativeObjects() {
  std::size_t nativePlotSettingsCount =
      metadata.plotSettings().empty() ? 1u : 0u;
  for (std::size_t index = 0; index < metadata.plotSettings().size(); ++index) {
    if (filter.isDwgTypedPlotSettingsSelected(index))
      ++nativePlotSettingsCount;
  }
  const bool emitNativePlotSettings =
      canRegisterCustomClassObjects && nativePlotSettingsCount != 0;
  if (emitNativePlotSettings) {
    LC_PlotSettings *graphicPlotSettings = filter.m_graphic->getPlotSettings();
    const auto writePlotSettings = [&](DRW_PlotSettings plotSettings,
                                       bool overlayActiveSettings,
                                       std::uint32_t generatedOrdinal) {
      const std::uint32_t sourceHandle = plotSettings.handle;
      remapEntry(plotSettings);
      const bool plotSettingsValid = sanitizeCommonObjectReferences(
          plotSettings, "PLOTSETTINGS common reference");
      if (!plotSettingsValid)
        filter.m_writeFailed = true;
      if (filter.m_dwgW->getVersion() >= DRW::AC1018) {
        plotSettings.plotViewHandle.ref = remapViewHandle(
            plotSettings.plotViewHandle.ref, "PLOTSETTINGS plot VIEW");
      } else {
        plotSettings.plotViewHandle.ref = 0;
      }
      if (filter.m_dwgW->getVersion() > DRW::AC1018) {
        sanitizeObjectHandle(plotSettings.shadePlotHandle.ref,
                             "PLOTSETTINGS shade plot");
      } else {
        plotSettings.shadePlotHandle.ref = 0;
      }
      if (plotSettingsValid && overlayActiveSettings &&
          graphicPlotSettings != nullptr) {
        overlayActivePlotSettings(plotSettings, *graphicPlotSettings);
      }
      const bool wrote =
          plotSettingsValid &&
          (sourceHandle == 0
               ? writeDwgObjectWithCompletion(
                     RS_FilterDXFRW_DwgWriteIdentityRegistry::
                         DwgWriteSourceKind::GeneratedChild,
                     0,
                     [&plotSettings, this] {
                       return filter.m_dwgW->writePlotSettings(&plotSettings);
                     },
                     [] { return true; }, generatedOrdinal)
               : writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                    DwgWriteSourceKind::Object,
                                sourceHandle, [&plotSettings, this] {
                                  return filter.m_dwgW->writePlotSettings(
                                      &plotSettings);
                                }));
      if (plotSettingsValid && !wrote) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: failed to write DWG "
                        "PLOTSETTINGS");
        filter.m_writeFailed = true;
      }
    };
    if (metadata.plotSettings().empty()) {
      writePlotSettings(DRW_PlotSettings{}, true, 1);
    } else {
      for (std::size_t index = 0; index < metadata.plotSettings().size();
           ++index) {
        const DRW_PlotSettings &source = metadata.plotSettings()[index];
        if (!filter.isDwgTypedPlotSettingsSelected(index))
          continue;
        const std::uint32_t generatedOrdinal =
            source.handle == 0 &&
                    index < std::numeric_limits<std::uint32_t>::max()
                ? static_cast<std::uint32_t>(index + 1)
                : 0;
        writePlotSettings(source, index == 0, generatedOrdinal);
      }
    }
  }
  if (canWriteModernObjects) {
    for (const auto &record : metadata.suns()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_Sun sun = sunFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(sun)) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: cannot convert DXF SUN "
                          "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativeSunHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.sections()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_Section section = sectionFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(section)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeSectionHandles.insert(record.handle);
      }
    }
    // ACDBPLACEHOLDER handle-set construction moved below to the
    // `canWriteFixedTypeObjects` block (PR 13d) — fixed type 80
    // is available since R2000 and the encoder is version-clean.
    // DICTIONARY / XRECORD / LAYOUT / GROUP handle-set construction
    // moved below to the `canWriteFixedTypeObjects` block
    // (PR 13a/b/c) so the broadened gate applies even when
    // canWriteModernObjects is false (AC1015/AC1018 export path).
    // RASTERVARIABLES / GEODATA / SPATIAL_FILTER handle-set
    // construction moved to the `canRegisterCustomClassObjects`
    // block (PR 13f).
    // PR 8d.2a — five small no-storage OBJECTS families.
    // Handle-set construction moved to the
    // `canRegisterCustomClassObjects` block (PR 13g).
    // PR 8d.2b — four larger no-storage OBJECTS families.
    // Handle-set construction moved to the
    // `canRegisterCustomClassObjects` block (PR 13h).
  }
  // PR 13f — RASTERVARIABLES / GEODATA / SPATIAL_FILTER handle-set
  // construction sits in its own broadened block (≥AC1015) so the
  // raw-replay blocker (below) skips raw bytes for these handles at
  // AC1015/AC1018 too.
  if (canRegisterCustomClassObjects) {
    for (const auto &record : metadata.materials()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawMaterial(metadata, record.handle,
                                    filter.m_dwgW->getVersion())) {
        DRW_Material material = materialFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(material)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeMaterialHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.lightLists()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawLightList(
              metadata, record.handle, filter.m_dwgW->getVersion(),
              [this](std::uint32_t handle) {
                return filter.isDwgWriteOpaqueReferenceStable(handle);
              })) {
        DRW_LightList lightList = lightListFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(lightList)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeLightListHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.backgrounds()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawBackground(metadata, record.handle,
                                      filter.m_dwgW->getVersion())) {
        DRW_Background background = backgroundFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(background)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeBackgroundHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.sunStudies()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawSunStudy(metadata, record.handle,
                                    filter.m_dwgW->getVersion())) {
        DRW_SunStudy study = sunStudyFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(study)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeSunStudyHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.motionPaths()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawMotionPath(metadata, record.handle,
                                      filter.m_dwgW->getVersion())) {
        DRW_MotionPath path = motionPathFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(path)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeMotionPathHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.curvePaths()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawCurvePath(metadata, record.handle,
                                     filter.m_dwgW->getVersion())) {
        DRW_CurvePath path = curvePathFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(path)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeCurvePathHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.pointPaths()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawPointPath(metadata, record.handle,
                                     filter.m_dwgW->getVersion())) {
        DRW_PointPath path = pointPathFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(path)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativePointPathHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.objectPtrs()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawObjectPtr(metadata, record.handle,
                                     filter.m_dwgW->getVersion())) {
        DRW_ObjectPtr object = objectPtrFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(object)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeObjectPtrHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.partialViewingIndexes()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawPartialViewingIndex(metadata, record.handle,
                                               filter.m_dwgW->getVersion())) {
        DRW_PartialViewingIndex index = partialViewingIndexFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(index)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativePartialViewingIndexHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.renderSettings()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawRenderSettings(metadata, record.handle, record.kind,
                                          filter.m_dwgW->getVersion())) {
        DRW_RenderSettings settings = renderSettingsFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(settings)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeRenderSettingsHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.visualStyles()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawVisualStyle(metadata, record.handle,
                                       filter.m_dwgW->getVersion())) {
        DRW_VisualStyle style = visualStyleFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(style)) {
          RS_DEBUG->print(RS_Debug::D_WARNING,
                          "RS_FilterDXFRW: cannot convert DXF VISUALSTYLE "
                          "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativeVisualStyleHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.tvDeviceProperties()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_TvDeviceProperties properties =
            tvDevicePropertiesFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(properties)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeTvDevicePropertiesHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.vxControls()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawVxControl(metadata, record.handle,
                                     filter.m_dwgW->getVersion())) {
        DRW_VxControl control = vxControlFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(control)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeVxControlHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.vxTableRecords()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawVxTableRecord(metadata, record.handle,
                                         filter.m_dwgW->getVersion())) {
        DRW_VxTableRecord tableRecord = vxTableRecordFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(tableRecord)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeVxTableRecordHandles.insert(record.handle);
      }
    }
    // RASTERVARIABLES (AcDbRasterVariables, custom class 505) —
    // round-trip-grade RasterVariablesRecord captures every encoder
    // field (classVersion, imageFrame, imageQuality, units).  PR 8d.1.
    for (const auto &record : metadata.rasterVariables()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_RasterVariables rv = rasterVariablesFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(rv)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeRasterVariablesHandles.insert(record.handle);
      }
    }
    // WIPEOUTVARIABLES (AcDbWipeoutVariables, custom class 529).
    for (const auto &record : metadata.wipeoutVariables()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_WipeoutVariables wv = wipeoutVariablesFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(wv)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeWipeoutVariablesHandles.insert(record.handle);
      }
    }
    // GEODATA (AcDbGeoData, custom class 506) — round-trip-grade
    // GeoDataRecord extended in PR 8d.1c to capture all encoder
    // fields (designPoint, referencePoint, up/north direction,
    // scale estimation, sea-level correction, observation tags,
    // mesh points + faces).
    for (const auto &record : metadata.geoData()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_GeoData gd = geoDataFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(gd)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeGeoDataHandles.insert(record.handle);
      }
    }
    // SPATIAL_FILTER (AcDbSpatialFilter, custom class 507) —
    // round-trip-grade SpatialFilterRecord extended in PR 8d.1d to
    // capture boundary points + 4x3 clip transform matrices.
    for (const auto &record : metadata.spatialFilters()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_SpatialFilter sf = spatialFilterFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(sf)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeSpatialFilterHandles.insert(record.handle);
      }
    }
    // PR 13g — SCALE / IDBUFFER / LAYER_INDEX / SPATIAL_INDEX /
    // DICTIONARYVAR (custom classes 508-512) handle-set
    // construction.
    for (const auto &record : metadata.scales()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_Scale scale = scaleFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(scale)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeScaleHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.idBuffers()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_IDBuffer idBuffer = idBufferFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(idBuffer)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeIDBufferHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.layerIndexes()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_LayerIndex layerIndex = layerIndexFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(layerIndex)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeLayerIndexHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.spatialIndexes()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawSpatialIndex(metadata, record.handle,
                                        filter.m_dwgW->getVersion())) {
        DRW_SpatialIndex spatialIndex = spatialIndexFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(spatialIndex)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeSpatialIndexHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.dictionaryVars()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_DictionaryVar dictionaryVar = dictionaryVarFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(dictionaryVar)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeDictionaryVarHandles.insert(record.handle);
      }
    }
    // PR 13h — DICTIONARYWDFLT / SORTENTSTABLE / FIELDLIST / FIELD
    // (custom classes 513-516) handle-set construction.
    for (const auto &record : metadata.dictionariesWithDefault()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        if (!canWriteDwgDictionaryWithDefaultRecord(
                metadata, record, filter.m_dwgW->getVersion())) {
          if (!metadata.hasRawObjectForHandle(record.handle))
            filter.m_writeFailed = true;
          continue;
        }
        nativeDictionaryWithDefaultHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.sortEntsTables()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_SortEntsTable sortEntsTable = sortEntsTableFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(sortEntsTable)) {
          filter.m_writeFailed = true;
          continue;
        }
        const bool hasUnresolvedSortKey = std::any_of(
            sortEntsTable.m_sortHandles.cbegin(),
            sortEntsTable.m_sortHandles.cend(), [this](std::uint32_t handle) {
              if (handle == DRW::NoHandle)
                return false;
              std::uint32_t outputHandle = 0;
              DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
              const DwgWriteReferenceStatus status =
                  filter.resolveDwgWriteCommonHandle(handle, &outputHandle,
                                                     &targetKind);
              return !isLiveDwgWriteReference(status) || outputHandle == 0;
            });
        if (hasReplayableRawSortEntsTable(metadata, record.handle,
                                          filter.m_dwgW->getVersion()) &&
            hasUnresolvedSortKey) {
          // Keep the validated source frame authoritative when the typed
          // view contains a dangling sort key.
          continue;
        }
        nativeSortEntsTableHandles.insert(record.handle);
      }
    }
    for (const auto &candidate : filter.m_dwgFieldWritePlan.fieldCandidates) {
      if (candidate.classAdmitted)
        nativeFieldHandles.insert(candidate.sourceHandle);
    }
    for (const auto &candidate :
         filter.m_dwgFieldWritePlan.fieldListCandidates) {
      if (candidate.classAdmitted)
        nativeFieldListHandles.insert(candidate.sourceHandle);
    }
    for (const auto &record : metadata.underlayDefinitions()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_UnderlayDefinition definition =
            underlayDefinitionFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: cannot convert DXF UNDERLAYDEFINITION "
              "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativeUnderlayDefinitionHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.pointCloudDefinitions()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_PointCloudDef definition = pointCloudDefinitionFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: cannot convert DXF POINTCLOUDDEFINITION "
              "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativePointCloudDefinitionHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.navisworksModelDefinitions()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_NavisworksModelDef definition =
            navisworksModelDefinitionFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(definition)) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: cannot convert DXF NAVISWORKSMODELDEF "
              "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativeNavisworksModelDefinitionHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.pointCloudColorMaps()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_PointCloudColorMap colorMap =
            pointCloudColorMapFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(colorMap)) {
          RS_DEBUG->print(
              RS_Debug::D_WARNING,
              "RS_FilterDXFRW: cannot convert DXF POINTCLOUDCOLORMAP "
              "application data to DWG");
          filter.m_writeFailed = true;
          continue;
        }
        nativePointCloudColorMapHandles.insert(record.handle);
      }
    }
  }
  // PR 13a/b/c — DICTIONARY / XRECORD / GROUP / LAYOUT handle-set
  // construction sits in its own broadened block (≥ AC1015) so the
  // raw-replay blocker (below) skips raw bytes for these handles at
  // AC1015/AC1018 too.
  if (canWriteFixedTypeObjects) {
    for (const auto &record : metadata.viewportEntityHeaders()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        nativeViewportEntityHeaderHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.placeholders()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_AcDbPlaceholder placeholder = placeholderFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(placeholder)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativePlaceholderHandles.insert(record.handle);
      }
    }
    for (const auto &project : metadata.vbaProjects()) {
      if (project.handle != 0 &&
          !hasReplayableRawVbaProject(metadata, project.handle,
                                      filter.m_dwgW->getVersion())) {
        if (project.hasDataStorageBinaryData() ||
            hasDxfTableAppDataUnsupportedByDwg(project)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeVbaProjectHandles.insert(project.handle);
      }
    }
    for (const auto &record : metadata.dictionaries()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          record.handle != DRW::DwgNamedObjectsDictionaryHandle &&
          record.handle != DRW::DwgAcadGroupDictionaryHandle) {
        if (!canWriteDwgDictionaryRecord(metadata, record,
                                         filter.m_dwgW->getVersion())) {
          if (!metadata.hasRawObjectForHandle(record.handle))
            filter.m_writeFailed = true;
          continue;
        }
        nativeDictionaryHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.xrecords()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        nativeXRecordHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.groups()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        nativeGroupHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.mlineStyles()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        nativeMLineStyleHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.layouts()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        nativeLayoutHandles.insert(record.handle);
      }
    }
  }
  if (canRegisterCustomClassObjects &&
      filter.m_dwgW->getVersion() <= DRW::AC1021) {
    for (const auto &record : metadata.tables()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0 || !record.nativeTableStyle ||
          !filter.isDwgDataStorageTypedSelected(record.handle))
        continue;
      DRW_TableStyle style = *record.nativeTableStyle;
      if (hasDxfTableAppDataUnsupportedByDwg(style) ||
          !style.validateDwgPayload(filter.m_dwgW->getVersion())) {
        filter.m_writeFailed = true;
        continue;
      }
      // The class was admitted before CLASSES was emitted. The
      // OBJECTS pass only selects the matching typed carrier.
      nativeTableStyleHandles.insert(record.handle);
    }
  }
  if (canRegisterCustomClassObjects) {
    for (const auto &record : metadata.mleaderStyles()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          !hasReplayableRawMLeaderStyle(metadata, record.handle,
                                        filter.m_dwgW->getVersion())) {
        nativeMLeaderStyleHandles.insert(record.handle);
      }
    }
  }
  if (canWriteDbColor) {
    for (const auto &record : metadata.dbColors()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        DRW_DbColor color = dbColorFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(color)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeDbColorHandles.insert(record.handle);
      }
    }
  }
  if (canWriteAssociativeObjects) {
    for (const auto &record : metadata.dimensionAssociations()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        const DRW_DimensionAssociation association =
            dimensionAssociationFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(association) ||
            !canWriteNativeDimensionAssociation(association)) {
          if (hasDxfTableAppDataUnsupportedByDwg(association))
            filter.m_writeFailed = true;
          continue;
        }
        nativeDimensionAssociationHandles.insert(record.handle);
      }
    }
    for (const auto &record : metadata.evaluationGraphs()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0) {
        const DRW_EvaluationGraph graph = evaluationGraphFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(graph) ||
            !canWriteNativeEvaluationGraph(graph)) {
          if (hasDxfTableAppDataUnsupportedByDwg(graph))
            filter.m_writeFailed = true;
          continue;
        }
        nativeEvaluationGraphHandles.insert(record.handle);
      }
    }
  }

  if (canWriteFixedTypeObjects) {
    for (const auto &record : metadata.blockRepresentationData()) {
      if (record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed &&
          record.handle != 0 &&
          (filter.m_dwgW->getVersion() <= DRW::AC1024 || !record.hasDsData)) {
        DRW_BlockRepresentationData data =
            blockRepresentationFromMetadata(record);
        if (hasDxfTableAppDataUnsupportedByDwg(data)) {
          filter.m_writeFailed = true;
          continue;
        }
        nativeBlockRepresentationHandles.insert(record.handle);
      }
    }
  }

  // Handles reserved above are not necessarily emitted: version gates,
  // replay state, and native/raw replacement policy can skip a record.
  // Only records selected by the matching writer paths are valid future
  // OBJECTS targets; entity references are outside this object-only set.
  auto markNativeHandles = [this](auto &handles) {
    // A raw DataStorage decision replaces its typed metadata carrier.
    // Remove it before publishing the native set, otherwise the raw
    // replay loop sees an artificial same-handle collision and the
    // typed OBJECTS loop can emit a second instance.
    for (auto it = handles.begin(); it != handles.end();) {
      if (filter.isDwgDataStorageRawSelected(*it))
        it = handles.erase(it);
      else
        ++it;
    }
    filter.m_dwgWriteKnownHandles.insert(handles.begin(), handles.end());
    nativeObjectHandles.insert(handles.begin(), handles.end());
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
  markNativeHandles(nativeViewportEntityHeaderHandles);
  markNativeHandles(nativeVxControlHandles);
  markNativeHandles(nativeVxTableRecordHandles);
  markNativeHandles(nativePlaceholderHandles);
  markNativeHandles(nativeVbaProjectHandles);
  markNativeHandles(nativeMLeaderStyleHandles);
  markNativeHandles(nativeMaterialHandles);
  markNativeHandles(nativeLightListHandles);
  markNativeHandles(nativeDictionaryHandles);
  markNativeHandles(nativeXRecordHandles);
  markNativeHandles(nativeLayoutHandles);
  markNativeHandles(nativeGroupHandles);
  markNativeHandles(nativeMLineStyleHandles);
  markNativeHandles(nativeTableStyleHandles);
  markNativeHandles(nativeDbColorHandles);
  markNativeHandles(nativeDimensionAssociationHandles);
  markNativeHandles(nativeEvaluationGraphHandles);
  markNativeHandles(nativeBlockRepresentationHandles);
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
  markNativeHandles(nativeSectionHandles);

  for (const auto &entry :
       filter.m_dwgExportAdmissionPlan.opaqueTableRecordIndexes) {
    const auto &graph = entry.second.ownerGraph;
    if (!graph.has_value())
      continue;
    if (graph->rootDictionaryIndex >= metadata.dictionaries().size() ||
        graph->childDictionaryIndex >= metadata.dictionaries().size() ||
        graph->rootDictionaryIndex == graph->childDictionaryIndex ||
        nativeDictionaryHandles.count(graph->childOutputHandle) == 0 ||
        !ownerGraphDictionaryIndexes.insert(graph->rootDictionaryIndex)
             .second ||
        !ownerGraphDictionaryIndexes.insert(graph->childDictionaryIndex)
             .second) {
      filter.m_writeFailed = true;
      filter.m_dwgW->markDwgWriteFailure();
      return false;
    }
  }

  return true;
}

void RS_FilterDXFRW::DwgObjectWriter::writeFixedObjects() {
  if (canWriteModernObjects) {
    // ACDBPLACEHOLDER dispatch moved below to the
    // `canWriteFixedTypeObjects` block (PR 13d).
    // PR 13d — SUN stays gated AC1021+ — custom class 503 was
    // introduced in R2007 and the encoder explicitly rejects
    // below AC1021 (see DRW_Sun::encodeDwg at drw_objects.cpp:
    // `if (buf == nullptr || version < DRW::AC1021) return
    // false`).  Do not move into canWriteFixedTypeObjects.
    for (const auto &record : metadata.suns()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_Sun sun = sunFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(sun)) {
        rejectObject();
        continue;
      }
      remapEntry(sun);
      if (!sanitizeCommonObjectReferences(sun, "SUN common reference")) {
        rejectObject();
        continue;
      }
      sun.setDwgCommonObjectState(
          static_cast<std::int32_t>(sun.reactorHandles.size()),
          sun.extensionDictionaryFlag(),
          filter.encodedDwgDataStoragePresenceBit(
              record.handle, sun.hasDataStorageBinaryData()));
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&sun, this] {
                           return filter.m_dwgW->writeSun(&sun);
                         })) {
        ++nativeSunObjects;
      } else {
        rejectObject();
      }
    }
    // DICTIONARY / XRECORD / LAYOUT / GROUP dispatch moved below
    // to the `canWriteFixedTypeObjects` block (PR 13a/b/c).
    // RASTERVARIABLES / GEODATA / SPATIAL_FILTER dispatch moved
    // to the `canRegisterCustomClassObjects` block (PR 13f).
    // PR 8d.2a — SCALE / IDBUFFER / LAYER_INDEX / SPATIAL_INDEX /
    // DICTIONARYVAR dispatch moved to the
    // `canRegisterCustomClassObjects` block (PR 13g).
    // PR 8d.2b — four larger no-storage OBJECTS families.
    // Dispatch moved to the `canRegisterCustomClassObjects` block
    // (PR 13h).
  }
  // PR 13a/b/c/d — DICTIONARY / XRECORD / GROUP / LAYOUT /
  // ACDBPLACEHOLDER native dispatch.  Gate broadened from AC1021+ to
  // AC1015+ now that the encoder smoke tests cover the full
  // AC1015/AC1018/AC1024/AC1027/AC1032 range (see
  // `[dwg-write][dictionary]`, `[dwg-write][xrecord]`,
  // `[dwg-write][group]`, `[dwg-write][layout]`,
  // `[dwg-write][placeholder]` cases).  Sits outside the `if
  // (canWriteModernObjects)` block so the broadened gate also
  // applies at AC1015/AC1018.
  if (canWriteFixedTypeObjects) {
    for (const auto &project : metadata.vbaProjects()) {
      if (nativeVbaProjectHandles.count(project.handle) == 0)
        continue;
      DRW_VbaProject object = project;
      remapEntry(object);
      if (object.hasDataStorageBinaryData() ||
          hasDxfTableAppDataUnsupportedByDwg(object)) {
        rejectObject();
        continue;
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         project.handle, [&object, this] {
                           return filter.m_dwgW->writeVbaProject(&object);
                         })) {
        ++nativeVbaProjectObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.placeholders()) {
      if (record.replayState !=
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          record.handle == 0) {
        continue;
      }
      DRW_AcDbPlaceholder placeholder = placeholderFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(placeholder)) {
        rejectObject();
        continue;
      }
      remapEntry(placeholder);
      if (!sanitizeCommonObjectReferences(placeholder,
                                          "ACDBPLACEHOLDER common reference")) {
        rejectObject();
        continue;
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&placeholder, this] {
                           return filter.m_dwgW->writeAcDbPlaceholder(
                               &placeholder);
                         })) {
        ++nativePlaceholderObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.blockRepresentationData()) {
      if (nativeBlockRepresentationHandles.count(record.handle) == 0)
        continue;
      DRW_BlockRepresentationData data =
          blockRepresentationFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(data)) {
        rejectObject();
        continue;
      }
      remapEntry(data);
      if (!sanitizeCommonObjectReferences(
              data, "BLOCKREPRESENTATIONDATA common reference")) {
        rejectObject();
        continue;
      }
      if (filter.m_dwgW->getVersion() <= DRW::AC1024 &&
          data.hasDataStorageBinaryData()) {
        data.setDwgCommonObjectState(data.reactorCount(),
                                     data.extensionDictionaryFlag(), false);
      }
      const std::uint32_t sourceBlock = data.m_blockHandle;
      data.m_blockHandle =
          remapBlockOwnerHandle(sourceBlock, "BLOCKREPRESENTATIONDATA block", 0,
                                DRW::DwgHardOwnership);
      if (sourceBlock != 0 && data.m_blockHandle == 0) {
        rejectObject();
        continue;
      }
      if (!writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                              DwgWriteSourceKind::Object,
                          record.handle, [&data, this] {
                            return filter.m_dwgW->writeBlockRepresentationData(
                                &data);
                          })) {
        rejectObject();
      }
    }
    for (std::size_t index = 0; index < metadata.dictionaries().size();
         ++index) {
      if (ownerGraphDictionaryIndexes.count(index) != 0)
        continue;
      const auto &record = metadata.dictionaries()[index];
      if (nativeDictionaryHandles.count(record.handle) == 0)
        continue;
      DRW_Dictionary dictionary = dictionaryFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(dictionary)) {
        rejectObject();
        continue;
      }
      sanitizeDictionaryOwner(dictionary.parentHandle, "dictionary");
      remapEntryHandle(dictionary);
      if (!sanitizeDictionaryEntries(dictionary) ||
          !sanitizeCommonObjectReferences(dictionary,
                                          "DICTIONARY common reference")) {
        rejectObject();
        continue;
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&dictionary, this] {
                           return filter.m_dwgW->writeDictionary(&dictionary);
                         })) {
        ++nativeDictionaryObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.xrecords()) {
      if (nativeXRecordHandles.count(record.handle) == 0)
        continue;
      DRW_XRecord xrecord = xrecordFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(xrecord)) {
        rejectObject();
        continue;
      }
      remapEntry(xrecord);
      for (std::size_t ordinal = 0; ordinal < xrecord.m_handleValues.size();
           ++ordinal)
        sanitizeObjectHandle(xrecord.m_handleValues[ordinal].second, "XRECORD",
                             static_cast<std::uint32_t>(ordinal));
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&xrecord, this] {
                           return filter.m_dwgW->writeXRecord(&xrecord);
                         })) {
        ++nativeXRecordObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.groups()) {
      if (nativeGroupHandles.count(record.handle) == 0)
        continue;
      DRW_Group group = groupFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(group)) {
        rejectObject();
        continue;
      }
      remapEntry(group);
      if (!remapRequiredEntityList(group.m_entityHandles, "GROUP member")) {
        rejectObject();
        continue;
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&group, this] {
                           return filter.m_dwgW->writeGroup(&group);
                         })) {
        ++nativeGroupObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.mlineStyles()) {
      if (nativeMLineStyleHandles.count(record.handle) == 0)
        continue;
      DRW_MLineStyle style = mlineStyleFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(style)) {
        rejectObject();
        continue;
      }
      remapEntry(style);
      if (filter.m_dwgW->getVersion() >= DRW::AC1032) {
        for (std::size_t i = 0; i < style.elements.size(); ++i) {
          const auto &element = style.elements[i];
          const std::string sourceName =
              !element.linetype.empty()
                  ? element.linetype
                  : metadata.lineTypeNameForHandle(element.linetypeHandle);
          const auto outputIt = filter.m_dwgWriteLTypeHandleByName.find(
              normalizeDwgTableName(sourceName));
          if (outputIt != filter.m_dwgWriteLTypeHandleByName.end()) {
            style.elements[i].linetypeHandle = outputIt->second;
            continue;
          }
          if (element.linetypeHandle != 0) {
            RS_DEBUG->print(RS_Debug::D_WARNING,
                            "RS_FilterDXFRW: dropping unresolved DWG "
                            "MLINESTYLE element LTYPE 0x%X",
                            element.linetypeHandle);
            style.elements[i].linetypeHandle = 0;
          }
        }
      }
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&style, this] {
                           return filter.m_dwgW->writeMLineStyle(&style);
                         })) {
        ++nativeMLineStyleObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.layouts()) {
      if (nativeLayoutHandles.count(record.handle) == 0)
        continue;
      DRW_Layout layout = layoutFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(layout)) {
        rejectObject();
        continue;
      }
      remapEntry(layout);
      if (filter.m_dwgW->getVersion() < DRW::AC1018) {
        // R2000 stores the plot view by name; later versions use
        // a handle in the object tail. Resolve the source handle
        // before dropping the unavailable legacy tail field.
        if (layout.plotViewName.empty() &&
            record.plotViewHandle != DRW::NoHandle) {
          const auto *view = metadata.findViewByHandle(record.plotViewHandle);
          if (view != nullptr)
            layout.plotViewName = view->name;
        }
        layout.plotViewHandle.ref = 0;
      } else {
        layout.plotViewHandle.ref =
            remapViewHandle(record.plotViewHandle, "LAYOUT plot VIEW");
      }
      layout.shadePlotHandle.ref = 0;
      sanitizeObjectHandle(layout.shadePlotHandle.ref, "LAYOUT shade plot");
      layout.paperSpaceBlockRecordHandle.ref =
          remapBlockOwnerHandle(record.paperSpaceBlockRecordHandle);
      layout.lastActiveViewportHandle.ref = remapVportHandle(
          record.lastActiveViewportHandle, "LAYOUT active VPORT");
      layout.namedUcsHandle.ref =
          remapUcsHandle(record.namedUcsHandle, "LAYOUT named UCS");
      layout.baseUcsHandle.ref =
          remapUcsHandle(record.baseUcsHandle, "LAYOUT base UCS");
      layout.viewportHandles.clear();
      layout.viewportHandles.reserve(record.viewportHandles.size());
      for (const std::uint32_t sourceHandle : record.viewportHandles) {
        const std::uint32_t remapped =
            remapVportHandle(sourceHandle, "LAYOUT VPORT");
        if (remapped != 0)
          layout.viewportHandles.push_back(remapped);
      }
      layout.viewportCount =
          static_cast<std::int32_t>(layout.viewportHandles.size());
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&layout, this] {
                           return filter.m_dwgW->writeLayout(&layout);
                         })) {
        ++nativeLayoutObjects;
      } else {
        rejectObject();
      }
    }
  }
  if (canWriteDbColor) {
    for (const auto &record : metadata.dbColors()) {
      if (nativeDbColorHandles.count(record.handle) == 0)
        continue;
      DRW_DbColor color = dbColorFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(color)) {
        rejectObject();
        continue;
      }
      remapEntry(color);
      if (!sanitizeCommonObjectReferences(color, "DBCOLOR common reference")) {
        rejectObject();
        continue;
      }
      color.setDwgCommonObjectState(
          static_cast<std::int32_t>(color.reactorHandles.size()),
          color.extensionDictionaryFlag(),
          filter.encodedDwgDataStoragePresenceBit(
              record.handle, color.hasDataStorageBinaryData()));
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&color, this] {
                           return filter.m_dwgW->writeDbColor(&color);
                         })) {
        ++nativeDbColorObjects;
      } else {
        rejectObject();
      }
    }
  }
  if (canWriteAssociativeObjects) {
    for (const auto &record : metadata.dimensionAssociations()) {
      if (nativeDimensionAssociationHandles.count(record.handle) == 0)
        continue;
      DRW_DimensionAssociation association =
          dimensionAssociationFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(association)) {
        rejectObject();
        continue;
      }
      remapEntry(association);
      sanitizeOptionalEntityHandle(association.m_dimensionHandle,
                                   "DIMASSOC dimension");
      if (filter.m_writeFailed) {
        rejectObject();
        continue;
      }
      for (std::size_t ordinal = 0; ordinal < association.m_osnapRefs.size();
           ++ordinal)
        sanitizeOptionalCommonHandle(
            association.m_osnapRefs[ordinal].m_objectHandle, "DIMASSOC osnap",
            static_cast<std::uint32_t>(ordinal));
      if (filter.m_writeFailed) {
        rejectObject();
        continue;
      }
      if (!sanitizeCommonObjectReferences(association,
                                          "DIMASSOC common reference")) {
        rejectObject();
        continue;
      }
      association.setDwgCommonObjectState(
          static_cast<std::int32_t>(association.reactorHandles.size()),
          association.extensionDictionaryFlag(),
          filter.encodedDwgDataStoragePresenceBit(
              record.handle, association.hasDataStorageBinaryData()));
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&association, this] {
                           return filter.m_dwgW->writeDimensionAssociation(
                               &association);
                         })) {
        ++nativeDimensionAssociationObjects;
      } else {
        rejectObject();
      }
    }
    for (const auto &record : metadata.evaluationGraphs()) {
      if (nativeEvaluationGraphHandles.count(record.handle) == 0)
        continue;
      DRW_EvaluationGraph graph = evaluationGraphFromMetadata(record);
      if (hasDxfTableAppDataUnsupportedByDwg(graph)) {
        rejectObject();
        continue;
      }
      remapEntry(graph);
      for (std::size_t ordinal = 0; ordinal < graph.m_nodes.size(); ++ordinal)
        sanitizeObjectHandle(graph.m_nodes[ordinal].m_expressionHandle,
                             "evaluation-graph",
                             static_cast<std::uint32_t>(ordinal));
      if (!sanitizeCommonObjectReferences(
              graph, "EVALUATION_GRAPH common reference")) {
        rejectObject();
        continue;
      }
      graph.setDwgCommonObjectState(
          static_cast<std::int32_t>(graph.reactorHandles.size()),
          graph.extensionDictionaryFlag(),
          filter.encodedDwgDataStoragePresenceBit(
              record.handle, graph.hasDataStorageBinaryData()));
      if (writeDwgObject(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                             DwgWriteSourceKind::Object,
                         record.handle, [&graph, this] {
                           return filter.m_dwgW->writeEvaluationGraph(&graph);
                         })) {
        ++nativeEvaluationGraphObjects;
      } else {
        rejectObject();
      }
    }
  }
  for (const auto &record : metadata.sections()) {
    if (nativeSectionHandles.count(record.handle) == 0)
      continue;
    DRW_Section section = sectionFromMetadata(record);
    if (hasDxfTableAppDataUnsupportedByDwg(section)) {
      rejectObject();
      continue;
    }
    remapEntry(section);
    if (!sanitizeCommonObjectReferences(section, "SECTION common reference")) {
      rejectObject();
      continue;
    }
    section.setDwgCommonObjectState(
        static_cast<std::int32_t>(section.reactorHandles.size()),
        section.extensionDictionaryFlag(),
        filter.encodedDwgDataStoragePresenceBit(
            record.handle, section.hasDataStorageBinaryData()));
    if (section.m_kind == DRW_Section::Manager) {
      section.m_sectionHandles.erase(
          std::remove_if(
              section.m_sectionHandles.begin(), section.m_sectionHandles.end(),
              [this](std::uint32_t &handle) {
                handle = remapSectionObjectHandle(handle, "SECTION manager");
                return handle == 0;
              }),
          section.m_sectionHandles.end());
      section.m_sectionCount =
          static_cast<std::int32_t>(section.m_sectionHandles.size());
    } else {
      for (auto &type : section.m_types) {
        type.m_sourceHandles.erase(
            std::remove_if(
                type.m_sourceHandles.begin(), type.m_sourceHandles.end(),
                [this](std::uint32_t &handle) {
                  handle = remapSectionObjectHandle(handle, "SECTION source");
                  return handle == 0;
                }),
            type.m_sourceHandles.end());
        type.m_numSources =
            static_cast<std::int32_t>(type.m_sourceHandles.size());
        type.m_destinationBlockHandle =
            remapBlockOwnerHandle(type.m_destinationBlockHandle);
      }
      section.m_typeCount = static_cast<std::int32_t>(section.m_types.size());
    }
    if (writeDwgObject(
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Object,
            record.handle, [&section, this] {
              return filter.m_dwgW->writeSection(&section);
            })) {
      ++nativeSectionObjects;
    } else {
      rejectObject();
    }
  }
}
