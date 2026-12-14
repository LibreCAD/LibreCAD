/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's export entry point, block preparation, block records and the header.

#include "lc_filterdxfrwdetail.h"
#include "lc_filterdxfrwinsertattribsidecar.h"

using namespace LC_FilterDxfrwDetail;

namespace {

template <typename T, typename = void>
struct hasDwgReplayState : std::false_type {};

template <typename T>
struct hasDwgReplayState<
    T, std::void_t<decltype(std::declval<const T &>().replayState)>>
    : std::true_type {};

// Callback members observe only the writer owned by their current export.
// Clear the observer before destruction on success, failure or exception.
template <typename Writer> class ExportWriterScope final {
public:
  ExportWriterScope(Writer *&observer, std::unique_ptr<Writer> owner) noexcept
      : m_observer(observer), m_owner(std::move(owner)) {
    m_observer = m_owner.get();
  }
  ~ExportWriterScope() { reset(); }
  ExportWriterScope(const ExportWriterScope &) = delete;
  ExportWriterScope &operator=(const ExportWriterScope &) = delete;
  void reset() noexcept {
    m_observer = nullptr;
    m_owner.reset();
  }

private:
  Writer *&m_observer;
  std::unique_ptr<Writer> m_owner;
};

bool sameDxfClassDefinition(const DRW_Class &lhs, const DRW_Class &rhs) {
  // instanceCount is recomputed from emitted records, while DWG-only fields
  // do not participate in the DXF CLASS record. Compare only values that can
  // change the emitted definition.
  return lhs.className == rhs.className && lhs.appName == rhs.appName &&
         lhs.proxyFlag == rhs.proxyFlag &&
         lhs.wasaProxyFlag == rhs.wasaProxyFlag &&
         lhs.entityFlag == rhs.entityFlag;
}

const char *pointCloudDefinitionRecordName(int kind) {
  switch (static_cast<DRW_PointCloudDef::Kind>(kind)) {
  case DRW_PointCloudDef::Definition:
    return "POINTCLOUDDEFINITION";
  case DRW_PointCloudDef::DefinitionEx:
    return "POINTCLOUDDEFINITIONEX";
  case DRW_PointCloudDef::Reactor:
    return "POINTCLOUDDEFREACTOR";
  case DRW_PointCloudDef::ReactorEx:
    return "POINTCLOUDDEFREACTOREX";
  }
  return nullptr;
}

} // namespace

/**
 * Implementation of the method used for RS_Export to communicate
 * with this filter.
 *
 * @param g
 * @param file Full path to the DXF file that will be written.
 * @param type
 */
bool RS_FilterDXFRW::fileExport(RS_Graphic &g, const QString &file,
                                const RS2::FormatType type) {
  // Also protect callers using the filter directly rather than RS_FileIO.
  if (g.isDxfRecoverySourceFile(file)) {
    m_errorCode = DRW::BAD_OPEN;
    RS_DIALOGFACTORY->commandMessage(QObject::tr(
        "The original legacy DXF is protected. Save the recovered drawing to a different file."));
    return false;
  }
  RS_DEBUG->print("RS_FilterDXFDW::fileExport: exporting file '%s'...",
                  (const char *)QFile::encodeName(file));
  RS_DEBUG->print("RS_FilterDXFDW::fileExport: file type '%d'", type);

  // A callback may not replace the active writer or the outer operation's
  // graphic/failure state. In particular, do not clear its observer here.
  if (m_dxfW != nullptr
#ifdef DWGSUPPORT
      || m_dwgW != nullptr
#endif
  ) {
    LC_ERR << "Cannot start a reentrant export on an active DXF/DWG filter";
    return false;
  }

  this->m_graphic = &g;
  m_activeOutputPath = QFileInfo(file).absoluteFilePath();
  m_activeOutputSourceIdentity = g.sourceFileIdentity();
  const QFileInfo outputIdentityInfo(file);
  const bool targetHasSourceCanonicalPath =
      m_activeOutputSourceIdentity.valid &&
      outputIdentityInfo.canonicalFilePath() ==
          m_activeOutputSourceIdentity.canonicalPath;
  m_activeOutputTargetsSource = m_activeOutputSourceIdentity.valid &&
      (m_activeOutputSourceIdentity.refersToPath(file) ||
       targetHasSourceCanonicalPath ||
       m_activeOutputSourceIdentity.refersToSameObject(file));
  const auto activeOutputGuard = qScopeGuard([this] {
    m_activeOutputPath.clear();
    m_activeOutputSourceIdentity = {};
    m_activeOutputTargetsSource = false;
  });
  if (m_activeOutputTargetsSource &&
      !m_activeOutputSourceIdentity.matches(m_activeOutputPath)) {
    m_errorCode = DRW::BAD_OPEN;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: refusing export over a changed source file");
    return false;
  }
  m_writeFailed = false;
  m_offsetOutputContext.reset();
  m_offsetOutputVersion = DRW::UNKNOWNV;
  m_offsetOutputDwg = false;
  const auto offsetOutputGuard = qScopeGuard([this] {
    m_offsetOutputContext.reset();
    m_offsetOutputVersion = DRW::UNKNOWNV;
    m_offsetOutputDwg = false;
  });
  m_dxfLeftOutRawRecords = 0;
  m_writeLeftOut.clear();
  m_shapeLeftOut.clear();
  m_shapeExportDirectory = QFileInfo(file).absoluteDir().canonicalPath();
  m_exportAttribScaleDataLeftOut = 0;
  // What becomes of each block attribute's text is the same for every
  // callback of this export, the DWG handle pre-pass included.
  buildInsertAttribPlan();
  struct InsertAttribPlanGuard {
    InsertAttribPlan &plan;
    ~InsertAttribPlanGuard() { plan = {}; }
  } insertAttribPlanGuard{m_insertAttribPlan};

  // check if we can write to that directory:
#ifndef Q_OS_WIN

  QString path = QFileInfo(file).absolutePath();
  if (QFileInfo(path).isWritable() == false) {
    RS_DEBUG->print("RS_FilterDXFRW::fileExport: can't write file: "
                    "no permission");
    return false;
  }
  //
#endif

#ifdef DWGSUPPORT
  auto dwgVersionForFormat = [](RS2::FormatType format) {
    switch (format) {
    case RS2::FormatDWG:
      return DRW::AC1015;
    case RS2::FormatDWG2004:
      return DRW::AC1018;
    case RS2::FormatDWG2007:
      return DRW::AC1021;
    case RS2::FormatDWG2010:
      return DRW::AC1024;
    case RS2::FormatDWG2013:
      return DRW::AC1027;
    case RS2::FormatDWG2018:
      return DRW::AC1032;
    default:
      return DRW::UNKNOWNV;
    }
  };
  DRW::Version dwgVer = dwgVersionForFormat(type);
  if (dwgVer != DRW::UNKNOWNV) {
    m_offsetOutputDwg = true;
    m_offsetOutputVersion = dwgVer;
    switch (dwgVer) {
    case DRW::AC1015:
      m_version = 1015;
      break;
    case DRW::AC1018:
      m_version = 1018;
      break;
    case DRW::AC1021:
      m_version = 1021;
      break;
    case DRW::AC1024:
      m_version = 1024;
      break;
    case DRW::AC1027:
      m_version = 1027;
      break;
    case DRW::AC1032:
      m_version = 1032;
      break;
    default:
      break;
    }
    m_exactColor = false;
    m_lastDwgWriteSkipCounters = {};
    m_lastDwgOptionalReferenceDropCount = 0;
    // Keep failed filter-side validation from exposing a partial target.
    // The low-level writer already removes its own incomplete output, but
    // the filter can discover dropped metadata after that writer succeeds.
    const QFileInfo outputInfo(file);
    QTemporaryFile stagedOutput(outputInfo.absolutePath() + "/." +
                                outputInfo.fileName() + ".librecad-XXXXXX");
    stagedOutput.setAutoRemove(true);
    if (!stagedOutput.open()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot create staged DWG output");
      return false;
    }
    const QString stagedOutputPath = stagedOutput.fileName();
    stagedOutput.close();
    // QTemporaryFile creates the name eagerly. Remove its empty placeholder
    // before dwgRW opens its own transaction: Windows cannot reliably replace
    // that still-associated temporary path with MoveFileExW. The unique name
    // remains reserved for this process, and the outer staged commit still
    // protects the caller's destination from partial output.
    if (!stagedOutput.remove()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot release staged DWG path");
      return false;
    }
    // Having given the name up, the QTemporaryFile no longer removes it. An
    // export that fails after the low-level writer published the staged file
    // has to remove it here, or it stays beside the caller's destination. A
    // committed export has moved it away and leaves nothing to remove.
    const auto removeStagedOutput =
        qScopeGuard([&stagedOutputPath] { QFile::remove(stagedOutputPath); });
    ExportWriterScope<dwgRW> activeWriter(
        m_dwgW, std::make_unique<dwgRW>(QFile::encodeName(stagedOutputPath).constData()));
    prepareShapesForExport();
    if (m_writeFailed)
      return false;
    clearDwgWriteIdentity();
    m_dwgExportAdmissionPlan = {};
    m_dwgFieldWritePlan = {};
    m_dwgOpaqueTableRuntimeFailures.clear();
    m_dwgDataStorageCommittedKinds.clear();
    m_dwgDataStorageCommitReceipts.clear();
    m_dwgWriteDataStorageKnownHandles.clear();
    if (!registerDwgWriteFixedStructuralIdentity(
            DRW::DwgNamedObjectsDictionaryHandle) ||
        !registerDwgWriteFixedStructuralIdentity(
            DRW::DwgAcadGroupDictionaryHandle)) {
      return false;
    }
    if (!prepareDwgDataStorageReplayPlan(dwgVer)) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: invalid DWG DataStorage replay plan");
      return false;
    }
    bool duplicateDwgMetadataHandle = false;
    // P3 #1: reserve every preserved fixed-type OBJECT + raw-object handle
    // BEFORE write() so defineBlock() (which mints user-block handles from
    // 0x30) can never mint a handle a later object re-emits -> no duplicate
    // object-map entry -> no writeDwgHandles() failure -> no BAD_OPEN whole-
    // file abort. Mirrors the DXF reserve pass (this DWG branch previously
    // had none); reserving a handle that is ultimately not emitted is
    // harmless (next() simply skips it). Validated by the [dwg-write][reserve]
    // unit test.
    {
      const auto &md = g.dwgAdvancedMetadata();
      // High-water mark over every preserved handle; remap targets are
      // minted above it (and above 0x2F, the writer's minting floor).
      std::uint32_t highWater = 0x2F;
      for (std::uint32_t handle = 1;
           handle <= DRW::DwgPaperSpaceEndBlockEntityHandle; ++handle) {
        if (isFixedStructuralDwgHandle(handle))
          m_dwgWriteKnownHandles.insert(handle);
      }
      m_dwgWriteKnownHandles.insert(DRW::DwgNamedObjectsDictionaryHandle);
      m_dwgWriteKnownHandles.insert(DRW::DwgAcadGroupDictionaryHandle);
      const auto isVersionEffectiveTarget = [dwgVer](const char *kind) {
        // These object families are not emitted before their native
        // writer gate. They must not validate references in older
        // output just because their source handles were reserved.
        if (std::strcmp(kind, "SUN") == 0 ||
            std::strcmp(kind, "DIMENSIONASSOCIATION") == 0 ||
            std::strcmp(kind, "EVALUATIONGRAPH") == 0 ||
            std::strcmp(kind, "SECTION") == 0)
          return dwgVer >= DRW::AC1021;
        if (std::strcmp(kind, "DBCOLOR") == 0)
          return dwgVer >= DRW::AC1018;
        return true;
      };
      std::map<std::uint32_t, const char *> metadataHandleOwners;
      auto reserveAll = [&](const auto &records, const char *kind,
                            bool includeInKnownHandles = true,
                            RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                DwgWriteSourceKind sourceKind =
                                    RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                        DwgWriteSourceKind::Object) {
        for (const auto &r : records)
          if (r.handle != 0) {
            noteDwgWriteSourceKind(r.handle, sourceKind);
            const auto [it, inserted] =
                metadataHandleOwners.emplace(r.handle, kind);
            if (!inserted) {
              RS_DEBUG->print(RS_Debug::D_WARNING,
                              "RS_FilterDXFRW: duplicate DWG metadata "
                              "handle 0x%X (%s and %s)",
                              r.handle, it->second, kind);
              duplicateDwgMetadataHandle = true;
            }
            m_dwgW->reserveHandle(r.handle);
            highWater = std::max<std::uint32_t>(highWater, r.handle);
            // Reservation protects the allocator even when a
            // record is later suppressed.  Reference validation
            // must use only identities that the current replay
            // state permits us to emit.
            if constexpr (hasDwgReplayState<std::decay_t<decltype(r)>>::value) {
              if (includeInKnownHandles && isVersionEffectiveTarget(kind) &&
                  r.replayState ==
                      LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
                m_dwgWriteKnownHandles.insert(r.handle);
            }
          }
      };
      // Reservation protects a source handle from allocator collisions,
      // but dictionary targets must only include objects that this
      // export can actually emit.  A cross-version, fixed-handle, or
      // malformed raw carrier is reserved below but is not a valid
      // dictionary target.
      for (const auto &r : md.rawObjects()) {
        if (r.handle == 0)
          continue;
        noteDwgWriteSourceKind(
            r.handle, r.isEntity ? RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                       DwgWriteSourceKind::Entity
                                 : RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                       DwgWriteSourceKind::Object);
        m_dwgW->reserveHandle(r.handle);
        highWater = std::max<std::uint32_t>(highWater, r.handle);
        if (!r.isEntity && sameRawObjectEncodingFamily(r.version, dwgVer) &&
            !isFixedStructuralDwgHandle(r.handle) &&
            LC_DwgAdvancedMetadata::rawReplayBlocker(r) ==
                LC_DwgAdvancedMetadata::ReplayBlocker::None &&
            !r.hasDataStorage) {
          // DataStorage-backed raw objects are admitted only by the
          // frozen owner decision in writeDwgClasses()/OBJECTS.
          // This early pass only publishes ordinary raw targets;
          // every raw handle is reserved above regardless.
          m_dwgWriteKnownHandles.insert(r.handle);
        }
      }
      // These table records are emitted by deferred writers or by the
      // later OBJECTS pass. Reserve their source identities before
      // structural remap targets are minted. They are published as
      // reference targets only after their matching writer accepts
      // them.
      reserveAll(md.views(), "VIEW", false);
      reserveAll(md.ucsRecords(), "UCS", false);
      reserveAll(md.vports(), "VPORT", false);
      reserveAll(md.tables(), "TABLE", false);
      reserveAll(md.shapes(), "SHAPE", false, DwgWriteSourceKind::Entity);
      reserveAll(md.placeholders(), "PLACEHOLDER");
      reserveAll(md.dictionaries(), "DICTIONARY");
      reserveAll(md.xrecords(), "XRECORD");
      reserveAll(md.groups(), "GROUP");
      reserveAll(md.layouts(), "LAYOUT");
      reserveAll(md.mlineStyles(), "MLINESTYLE");
      reserveAll(md.dictionaryVars(), "DICTIONARYVAR");
      reserveAll(md.fieldLists(), "FIELDLIST");
      reserveAll(md.fields(), "FIELD");
      reserveAll(md.suns(), "SUN");
      reserveAll(md.mleaderStyles(), "MLEADERSTYLE");
      reserveAll(md.materials(), "MATERIAL");
      reserveAll(md.lights(), "LIGHT");
      reserveAll(md.lightLists(), "LIGHTLIST");
      if (dwgVer >= DRW::AC1021) {
        for (const auto &light : md.lights()) {
          if (light.handle != 0 &&
              light.replayState ==
                  LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed) {
            m_dwgWriteLightHandlesPlanned.insert(light.handle);
          }
        }
      }
      // DRW_VbaProject is a low-level carrier without ReplayState. Its
      // handle must remain reserved, but it is not a typed reference
      // target in the current writer contract.
      reserveAll(md.vbaProjects(), "VBA_PROJECT", false);
      // PLOTSETTINGS is likewise emitted only as an owned custom
      // object, never as a typed reference target in this writer.
      reserveAll(md.plotSettings(), "PLOTSETTINGS", false);
      reserveAll(md.rasterVariables(), "RASTERVARIABLES");
      reserveAll(md.wipeoutVariables(), "WIPEOUTVARIABLES");
      reserveAll(md.geoData(), "GEODATA");
      reserveAll(md.spatialFilters(), "SPATIAL_FILTER");
      reserveAll(md.scales(), "SCALE");
      reserveAll(md.idBuffers(), "IDBUFFER");
      reserveAll(md.layerIndexes(), "LAYER_INDEX");
      reserveAll(md.spatialIndexes(), "SPATIAL_INDEX");
      reserveAll(md.dictionariesWithDefault(), "DICTIONARYWDFLT");
      reserveAll(md.sortEntsTables(), "SORTENTSTABLE");
      // Sort keys need not name objects; reserve them before allocating handles.
      for (const auto &record : md.sortEntsTables()) {
        if (record.replayState !=
            LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
          continue;
        for (const std::uint32_t sortHandle : record.sortHandles) {
          if (sortHandle == DRW::NoHandle)
            continue;
          m_dwgW->reserveHandle(sortHandle);
          highWater = std::max<std::uint32_t>(highWater, sortHandle);
        }
      }
      reserveAll(md.dbColors(), "DBCOLOR");
      reserveAll(md.underlayDefinitions(), "UNDERLAYDEFINITION");
      reserveAll(md.pointCloudDefinitions(), "POINTCLOUDDEF");
      reserveAll(md.navisworksModelDefinitions(), "NAVISWORKSMODELDEF");
      reserveAll(md.navisworksModels(), "NAVISWORKSMODEL");
      reserveAll(md.pointCloudColorMaps(), "POINTCLOUDCOLORMAP");
      reserveAll(md.cameras(), "CAMERA");
      reserveAll(md.geoPositionMarkers(), "GEOPOSITIONMARKER");
      reserveAll(md.sectionObjects(), "SECTIONOBJECT");
      reserveAll(md.tvDeviceProperties(), "TVDEVICEPROPERTIES");
      reserveAll(md.backgrounds(), "BACKGROUND", false);
      reserveAll(md.renderSettings(), "RENDERSETTINGS", false);
      reserveAll(md.visualStyles(), "VISUALSTYLE", false);
      reserveAll(md.sunStudies(), "SUNSTUDY", false);
      reserveAll(md.dimensionAssociations(), "DIMENSIONASSOCIATION", false);
      reserveAll(md.evaluationGraphs(), "EVALUATIONGRAPH", false);
      reserveAll(md.sections(), "SECTION", false);
      reserveAll(md.viewportEntityHeaders(), "VPEHEADER", true,
                 RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::
                     TableRecord);
      reserveAll(md.vxControls(), "VXCONTROL");
      reserveAll(md.vxTableRecords(), "VXTABLERECORD");
      reserveAll(md.motionPaths(), "MOTIONPATH");
      reserveAll(md.curvePaths(), "CURVEPATH");
      reserveAll(md.pointPaths(), "POINTPATH");
      reserveAll(md.objectPtrs(), "OBJECT_PTR");
      reserveAll(md.partialViewingIndexes(), "PARTIALVIEWINGINDEX");
      reserveAll(md.blockRepresentationData(), "BLOCKREPRESENTATIONDATA");
      // P3 #2: structural-collision remap. The writer emits its control
      // objects / canonical table records at FIXED low handles (LTYPE
      // control 0x05, VIEW control 0x06, UCS control 0x07, ...) that
      // AC1021+ sources reuse for ordinary preserved OBJECTS. Reserving
      // alone cannot break that tie (both sides want the same handle),
      // so colliding typed objects are moved to fresh handles above the
      // high-water mark; writeObjects rewrites the object's own handle
      // and every typed reference to it. Colliding raw objects are
      // blocked in writeObjects instead (verbatim bytes cannot be
      // rewritten).
      auto remapIfColliding = [&](const auto &records,
                                  bool skipGeneratedDictionaries = false) {
        for (const auto &r : records) {
          if (r.handle == 0 || !isFixedStructuralDwgHandle(r.handle))
            continue;
          if (skipGeneratedDictionaries &&
              (r.handle == DRW::DwgNamedObjectsDictionaryHandle ||
               r.handle == DRW::DwgAcadGroupDictionaryHandle))
            continue;
          if (m_dwgWriteHandleRemap.count(r.handle) != 0)
            continue;
          const std::uint32_t target = ++highWater;
          m_dwgW->reserveHandle(target);
          m_dwgWriteHandleRemap.emplace(r.handle, target);
        }
      };
      remapIfColliding(md.placeholders());
      remapIfColliding(md.dictionaries(), true);
      remapIfColliding(md.xrecords());
      remapIfColliding(md.groups());
      remapIfColliding(md.layouts());
      remapIfColliding(md.mlineStyles());
      remapIfColliding(md.dictionaryVars());
      remapIfColliding(md.fieldLists());
      remapIfColliding(md.fields());
      remapIfColliding(md.suns());
      remapIfColliding(md.mleaderStyles());
      remapIfColliding(md.materials());
      remapIfColliding(md.lights());
      remapIfColliding(md.lightLists());
      remapIfColliding(md.vbaProjects());
      remapIfColliding(md.plotSettings());
      remapIfColliding(md.rasterVariables());
      remapIfColliding(md.wipeoutVariables());
      remapIfColliding(md.geoData());
      remapIfColliding(md.spatialFilters());
      remapIfColliding(md.scales());
      remapIfColliding(md.idBuffers());
      remapIfColliding(md.layerIndexes());
      remapIfColliding(md.spatialIndexes());
      remapIfColliding(md.dictionariesWithDefault());
      remapIfColliding(md.sortEntsTables());
      remapIfColliding(md.dbColors());
      remapIfColliding(md.underlayDefinitions());
      remapIfColliding(md.pointCloudDefinitions());
      remapIfColliding(md.navisworksModelDefinitions());
      remapIfColliding(md.navisworksModels());
      remapIfColliding(md.pointCloudColorMaps());
      remapIfColliding(md.cameras());
      remapIfColliding(md.shapes());
      remapIfColliding(md.geoPositionMarkers());
      remapIfColliding(md.sectionObjects());
      remapIfColliding(md.tvDeviceProperties());
      remapIfColliding(md.backgrounds());
      remapIfColliding(md.renderSettings());
      remapIfColliding(md.visualStyles());
      remapIfColliding(md.sunStudies());
      remapIfColliding(md.dimensionAssociations());
      remapIfColliding(md.evaluationGraphs());
      remapIfColliding(md.sections());
      remapIfColliding(md.tables());
      remapIfColliding(md.viewportEntityHeaders());
      remapIfColliding(md.vxControls());
      remapIfColliding(md.vxTableRecords());
      remapIfColliding(md.motionPaths());
      remapIfColliding(md.curvePaths());
      remapIfColliding(md.pointPaths());
      remapIfColliding(md.objectPtrs());
      remapIfColliding(md.partialViewingIndexes());
      remapIfColliding(md.blockRepresentationData());
    }
    if (duplicateDwgMetadataHandle) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: refusing DWG export with duplicate "
                      "typed metadata identities");
      return false;
    }
    bool success = m_dwgW->writeGuarded(
                       this, dwgVer, false,
                       &RS_FilterDXFRW::outputPublishGuard, this) &&
                   !m_writeFailed;
    m_lastDwgWriteSkipCounters = m_dwgW->getWriteSkipCounters();
    m_writeLeftOut = m_dwgW->leftOut();
    m_lastDwgOptionalReferenceDropCount = dwgWriteOptionalReferenceDropCount();
    if (!success) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG low-level write failed (error=%d, "
                      "filterFailed=%d, skips=%zu)",
                      static_cast<int>(m_dwgW->getError()),
                      m_writeFailed ? 1 : 0,
                      m_lastDwgWriteSkipCounters.total());
    }
    // Geometry / typed-object / class-registration skips mean the save is
    // incomplete. Raw same-version replay may still skip cross-family
    // blobs; those are counted but do not alone fail the save.
    const auto &skips = m_lastDwgWriteSkipCounters;
    const std::size_t hardSkips = skips.entityWrites + skips.objectWrites +
                                  skips.classRegistrations +
                                  skips.blockDefinitions;
    if (success && hardSkips > 0) {
      success = false;
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: DWG write dropped %zu typed item(s) "
                      "(entities=%zu objects=%zu classes=%zu blocks=%zu; "
                      "raw skips=%zu)",
                      hardSkips, skips.entityWrites, skips.objectWrites,
                      skips.classRegistrations, skips.blockDefinitions,
                      skips.rawObjectWrites + skips.rawSectionWrites);
    }
    activeWriter.reset();
    if (!success)
      return false;

    // QFile::rename() does not replace an existing destination on every
    // supported platform. Preserve the old file while committing the
    // completed staged output, and restore it if the commit fails.
    const auto commitStagedOutput = [&]() {
      if (m_testBeforeDwgStagedPublish) {
        auto hook = std::move(m_testBeforeDwgStagedPublish);
        m_testBeforeDwgStagedPublish = {};
        hook();
      }
      if (!verifyOutputTargetForPublication())
        return false;
      if (!QFileInfo::exists(file))
        return QFile::rename(stagedOutputPath, file);
      // Only a file is moved aside. A directory of that name would go to the
      // backup name as well, and stay there: the backup is removed as a file.
      if (!QFileInfo(file).isFile())
        return false;

      QTemporaryFile backup(outputInfo.absolutePath() + "/." +
                            outputInfo.fileName() + ".librecad-backup-XXXXXX");
      backup.setAutoRemove(false);
      if (!backup.open())
        return false;
      const QString backupPath = backup.fileName();
      // Release the reserved name through the object, as for the staged path
      // above: QTemporaryFile::close() keeps the native handle, and Windows
      // deletes no file that is open without FILE_SHARE_DELETE. A static
      // QFile::remove() of this path failed there, so no DWG could be saved
      // over an existing file.
      if (!backup.remove() || !QFile::rename(file, backupPath)) {
        QFile::remove(backupPath);
        return false;
      }
      if (m_testBeforeDwgStageRename) {
        auto hook = std::move(m_testBeforeDwgStageRename);
        m_testBeforeDwgStageRename = {};
        hook(stagedOutputPath);
      }
      if (QFile::rename(stagedOutputPath, file)) {
        QFile::remove(backupPath);
        return true;
      }
      if (!QFile::rename(backupPath, file)) {
        // Never remove the backup here: it is the only copy of the old file.
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: cannot restore '%s', its previous "
                        "content is kept as '%s'",
                        qPrintable(file), qPrintable(backupPath));
      }
      return false;
    };
    if (!commitStagedOutput()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: cannot commit staged DWG output");
      m_writeFailed = true;
      return false;
    }
    return true;
  }
#endif

  // set version for DXF filter:
  m_exactColor = false;
  DRW::Version exportVersion;
  if (type == RS2::FormatDXFRW12) {
    exportVersion = DRW::AC1009;
    m_version = 1009;
  } else if (type == RS2::FormatDXFRW14) {
    exportVersion = DRW::AC1014;
    m_version = 1014;
  } else if (type == RS2::FormatDXFRW2000) {
    exportVersion = DRW::AC1015;
    m_version = 1015;
  } else if (type == RS2::FormatDXFRW2004) {
    exportVersion = DRW::AC1018;
    m_version = 1018;
    m_exactColor = true;
  } else if (type == RS2::FormatDXFRW) {
    exportVersion = DRW::AC1021;
    m_version = 1021;
    m_exactColor = true;
  } else if (type == RS2::FormatDXFRW2010) {
    exportVersion = DRW::AC1024;
    m_version = 1024;
    m_exactColor = true;
  } else if (type == RS2::FormatDXFRW2013) {
    exportVersion = DRW::AC1027;
    m_version = 1027;
    m_exactColor = true;
  } else {
    exportVersion = DRW::AC1032;
    m_version = 1032;
    m_exactColor = true;
  }
  m_dxfExportVersion = exportVersion;
  m_offsetOutputVersion = exportVersion;
  /**
   * fixme - sand - files - RESTORE!!! Under win, encodeName() prevents using
   * unicode file names!!! Due to that, blocks/files may be saved incorrectly if
   * name is localized
   */
  ExportWriterScope<dxfRW> activeWriter(
      m_dxfW, std::make_unique<dxfRW>(QFile::encodeName(file).constData()));
  prepareShapesForExport();
  if (m_writeFailed)
    return false;
  m_dxfBlockInsertHandles.clear();
  m_dxfExtraPaperSpaces.clear();
  m_dxfEmittedObjectHandles.clear();
  // fixme - sand - save to binary format enabling/disabling!!
  const bool binary = false;

  // Before write(): (1) reserve every verbatim code-5 handle preserved in the
  // raw-passthrough net (rawDxfObjects/rawDxfEntities re-emit their original
  // handle) in the codec's HandleAllocator so a minted handle can never
  // collide with a preserved raw handle, AND a preserved raw handle that lands
  // in the codec's fixed-low band (0x10-0x25) is skipped by next() too — this
  // is the DWG-path reserve-and-preserve mechanism (dwgWriter::reserveHandle),
  // and (2) register a DXF CLASS record for each custom-class object present in
  // the raw net so AutoCAD/ODA accept those instances (entry + instance
  // co-emit).
  {
    const auto &metadata = g.dwgAdvancedMetadata();
    std::vector<DRW_Class> classes;
    std::map<std::string, std::size_t> classIdx;
    std::map<std::string, DRW_Class> sourceClasses;
    std::vector<DRW_Class> emptyRecordNameClasses;
    std::set<std::string> conflictingSourceClasses;
    for (const DRW_Class &cls : metadata.dxfClasses()) {
      if (cls.recName.empty()) {
        DRW_Class preserved = cls;
        preserved.instanceCount = 0;
        emptyRecordNameClasses.push_back(std::move(preserved));
        continue;
      }
      const std::string normalizedName = normalizeDwgTableName(cls.recName);
      const auto [it, inserted] = sourceClasses.emplace(normalizedName, cls);
      if (!inserted && !sameDxfClassDefinition(it->second, cls))
        conflictingSourceClasses.insert(normalizedName);
    }
    bool classPlanningFailed = !conflictingSourceClasses.empty();
    for (const auto &entry : sourceClasses) {
      DRW_Class preserved = entry.second;
      preserved.instanceCount = 0;
      classIdx.emplace(entry.first, classes.size());
      classes.push_back(std::move(preserved));
    }
    for (DRW_Class &cls : emptyRecordNameClasses)
      classes.push_back(std::move(cls));
    auto registerClassFor = [&](const std::string &recordName) {
      DRW_Class cls;
      const std::string normalizedName = normalizeDwgTableName(recordName);
      if (conflictingSourceClasses.count(normalizedName) != 0) {
        classPlanningFailed = true;
        return;
      }
      auto sourceIt = sourceClasses.find(normalizedName);
      if (sourceIt != sourceClasses.end()) {
        cls = sourceIt->second;
      } else if (!dxfRW::dxfClassForRecordName(recordName, cls) &&
                 !dxfRW::dxfClassForRecordName(normalizedName, cls)) {
        return;
      }
      auto it = classIdx.find(normalizedName);
      if (it == classIdx.end()) {
        cls.instanceCount = 1;
        classIdx.emplace(normalizedName, classes.size());
        classes.push_back(cls);
      } else {
        ++classes[it->second].instanceCount;
      }
    };
    // A raw record is replayed only into the version it was read from; one
    // read from another is left out of this file, with every reference to it.
    std::set<std::uint32_t> rawObjectHandles;
    std::set<std::uint32_t> leftOutRawHandles;
    for (const DRW_RawDxfObject &o : metadata.rawDxfObjects()) {
      if (!replaysInDxfExport(o.m_version)) {
        ++m_dxfLeftOutRawRecords;
        if (o.handle != 0)
          leftOutRawHandles.insert(o.handle);
        continue;
      }
      if (o.handle != 0) {
        m_dxfW->reserveHandle(o.handle);
        rawObjectHandles.insert(o.handle);
      }
      registerClassFor(o.name);
    }
    for (const DRW_RawDxfObject &e : metadata.rawDxfEntities()) {
      if (!replaysInDxfExport(e.m_version)) {
        ++m_dxfLeftOutRawRecords;
        if (e.handle != 0)
          leftOutRawHandles.insert(e.handle);
        continue;
      }
      if (e.handle != 0)
        m_dxfW->reserveHandle(e.handle);
      registerClassFor(e.name); // custom ENTITIES need a CLASS too
    }
    // These polylines are written as native underlays by writeEntities().
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{g, RS2::ResolveNone}.entities()) {
      DwgUnderlaySidecar sidecar;
      if (!entity->getFlag(RS2::FlagDeleted) &&
          parseDwgUnderlaySidecar(entity, sidecar)) {
        const auto kind = sidecar.value.kind;
        registerClassFor(kind == DRW_Underlay::DGN ? "DGNUNDERLAY"
                         : kind == DRW_Underlay::DWF ? "DWFUNDERLAY"
                                                    : "PDFUNDERLAY");
      }
    }
    std::vector<DRW_RawDxfSection> rawSections;
    for (const DRW_RawDxfSection &section : metadata.rawDxfSections()) {
      if (replaysInDxfExport(section.m_version))
        rawSections.push_back(section);
      else
        ++m_dxfLeftOutRawRecords;
    }

    std::set<std::uint32_t> plotSettingsHandles;
    bool plotSettingsPlanningFailed = false;
    for (const DRW_PlotSettings &settings : metadata.plotSettings()) {
      if (settings.handle == 0)
        continue;
      if (!plotSettingsHandles.insert(settings.handle).second ||
          !m_dxfW->reserveHandle(settings.handle)) {
        plotSettingsPlanningFailed = true;
        break;
      }
    }

    if (classPlanningFailed || plotSettingsPlanningFailed) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          classPlanningFailed
              ? "RS_FilterDXFRW: refusing DXF export with conflicting "
                "case-insensitive CLASS metadata"
              : "RS_FilterDXFRW: refusing DXF export with duplicate "
                "typed PLOTSETTINGS handles");
      return false;
    }

    auto rawSectionHandle = [](const DRW_Variant &group,
                               std::uint32_t &handle) {
      if ((group.code() != 5 && group.code() != 105) ||
          group.type() != DRW_Variant::STRING || group.c_str() == nullptr)
        return false;
      const char *text = group.c_str();
      char *end = nullptr;
      errno = 0;
      const unsigned long value = std::strtoul(text, &end, 16);
      if (errno == ERANGE || end == text || *end != '\0' ||
          value > std::numeric_limits<std::uint32_t>::max())
        return false;
      handle = static_cast<std::uint32_t>(value);
      return true;
    };
    for (const DRW_RawDxfSection &section : rawSections) {
      for (const DRW_Variant &group : section.m_groups) {
        std::uint32_t handle = 0;
        if (rawSectionHandle(group, handle) && handle != 0)
          m_dxfW->reserveHandle(handle);
      }
    }

    // F4: the routed data-only OBJECTS (SUN/SCALE/DICTIONARYVAR/
    // RASTERVARIABLES) are typed-emitted on DWG->DXF (the DWG reader does NOT
    // put them in the raw net — see writeObjects). For each such record that
    // will be typed-emitted (ReplayAllowed, nonzero handle, NOT already in the
    // raw net → not double-counted), reserve its verbatim code-5 handle so a
    // minted handle can't collide, and register the same CLASS the raw-net
    // objects use (else AutoCAD/ezdxf drop the instance). Dedup matches
    // writeObjects' emitTyped; minVersion matches the codec writer's gate.
    // A typed record written in place of a raw one left out keeps its handle,
    // and references to it stay: it is not left out.
    const auto standsInForLeftOut = [&](std::uint32_t handle) {
      if (leftOutRawHandles.erase(handle) != 0 && m_dxfLeftOutRawRecords > 0)
        --m_dxfLeftOutRawRecords;
    };
    // Handles of the typed objects writeObjects emits, for the
    // structural-collision remap; typed entities are written elsewhere.
    std::vector<std::uint32_t> typedHandles;
    auto reserveTyped = [&](std::uint32_t handle,
                            LC_DwgAdvancedMetadata::ReplayState state,
                            const char *recordName,
                            DRW::Version minVersion = DRW::UNKNOWNV,
                            bool isObject = true) {
      if (exportVersion < minVersion || handle == 0 ||
          state != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          rawObjectHandles.count(handle) != 0)
        return;
      m_dxfW->reserveHandle(handle);
      if (isObject)
        typedHandles.push_back(handle);
      registerClassFor(recordName);
      standsInForLeftOut(handle);
    };
    for (const auto &record : metadata.suns())
      reserveTyped(record.handle, record.replayState, "SUN");
    for (const auto &record : metadata.scales())
      reserveTyped(record.handle, record.replayState, "SCALE");
    for (const auto &record : metadata.dictionaryVars())
      reserveTyped(record.handle, record.replayState, "DICTIONARYVAR");
    for (const auto &record : metadata.rasterVariables())
      reserveTyped(record.handle, record.replayState, "RASTERVARIABLES");
    for (const auto &record : metadata.mleaderStyles())
      reserveTyped(record.handle, record.replayState, "MLEADERSTYLE",
                   DRW::AC1021);
    for (const auto &record : metadata.geoData())
      reserveTyped(record.handle, record.replayState, "GEODATA");
    for (const auto &record : metadata.spatialFilters())
      reserveTyped(record.handle, record.replayState, "SPATIAL_FILTER");
    for (const auto &record : metadata.sortEntsTables())
      reserveTyped(record.handle, record.replayState, "SORTENTSTABLE");
    for (const auto &record : metadata.fields())
      reserveTyped(record.handle, record.replayState, "FIELD", DRW::AC1015);
    for (const auto &record : metadata.partialViewingIndexes())
      reserveTyped(record.handle, record.replayState, "PARTIALVIEWINGINDEX");
    for (const auto &record : metadata.fieldLists())
      reserveTyped(record.handle, record.replayState, "FIELDLIST", DRW::AC1015);
    // SLICE 2: WIPEOUTVARIABLES is a CUSTOM class -> reserve + register CLASS.
    for (const auto &record : metadata.wipeoutVariables())
      reserveTyped(record.handle, record.replayState, "WIPEOUTVARIABLES");
    for (const auto &record : metadata.pointCloudDefinitions())
      reserveTyped(record.handle, record.replayState,
                   pointCloudDefinitionRecordName(record.kind));
    for (const auto &record : metadata.navisworksModelDefinitions())
      reserveTyped(record.handle, record.replayState, "NAVISWORKSMODELDEF");
    if (exportVersion >= DRW::AC1015) {
      for (const auto &record : metadata.navisworksModels())
        reserveTyped(record.handle, record.replayState, "NAVISWORKSMODEL",
                     DRW::UNKNOWNV, false);
    }
    for (const auto &record : metadata.pointCloudColorMaps())
      reserveTyped(record.handle, record.replayState, "POINTCLOUDCOLORMAP");
    for (const auto &record : metadata.backgrounds())
      reserveTyped(record.handle, record.replayState,
                   backgroundRecordName(record.kind));
    for (const auto &record : metadata.materials())
      reserveTyped(record.handle, record.replayState, "MATERIAL");
    for (const auto &record : metadata.renderSettings())
      reserveTyped(record.handle, record.replayState,
                   renderSettingsRecordName(record.kind));
    for (const auto &record : metadata.sunStudies())
      reserveTyped(record.handle, record.replayState, "SUNSTUDY");
    for (const auto &record : metadata.motionPaths())
      reserveTyped(record.handle, record.replayState, "MOTIONPATH");
    for (const auto &record : metadata.curvePaths())
      reserveTyped(record.handle, record.replayState, "ACDBCURVEPATH");
    for (const auto &record : metadata.pointPaths())
      reserveTyped(record.handle, record.replayState, "ACDBPOINTPATH");
    for (const auto &record : metadata.objectPtrs())
      reserveTyped(record.handle, record.replayState, "OBJECTPTR");
    for (const auto &record : metadata.dbColors())
      reserveTyped(record.handle, record.replayState, "DBCOLOR");
    for (const auto &record : metadata.dimensionAssociations())
      reserveTyped(record.handle, record.replayState, "DIMASSOC");
    for (const auto &record : metadata.evaluationGraphs()) {
      if (exportVersion >= DRW::AC1021 &&
          canWriteNativeEvaluationGraph(evaluationGraphFromMetadata(record)))
        reserveTyped(record.handle, record.replayState, "EVALUATION_GRAPH");
    }
    for (const auto &record : metadata.sections())
      reserveTyped(record.handle, record.replayState,
                   sectionRecordName(record.kind));
    for (const auto &record : metadata.cameras()) {
      if (record.handle != 0 &&
          record.replayState ==
              LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
        m_dxfW->reserveHandle(record.handle);
    }
    // SLICE 1: fixed built-ins -> reserve handles but register NO CLASS.
    auto reserveFixedTyped = [&](std::uint32_t handle,
                                 LC_DwgAdvancedMetadata::ReplayState state,
                                 bool isObject = true) {
      if (handle == 0 ||
          state != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          rawObjectHandles.count(handle) != 0)
        return;
      m_dxfW->reserveHandle(handle);
      if (isObject)
        typedHandles.push_back(handle);
      standsInForLeftOut(handle);
    };
    for (const auto &record : metadata.mlineStyles())
      reserveFixedTyped(record.handle, record.replayState);
    for (const auto &record : metadata.layouts())
      reserveFixedTyped(record.handle, record.replayState);
    for (const auto &record : metadata.geoPositionMarkers())
      reserveFixedTyped(record.handle, record.replayState, false);
    for (const auto &record : metadata.sectionObjects())
      reserveFixedTyped(record.handle, record.replayState, false);

    // R12 has no CLASSES section, and none of the objects a CLASS describes.
    if (exportVersion <= DRW::AC1009)
      classes.clear();
    // A source CLASS no written record uses gives way to a used one of the
    // same class name under another record name, e.g. a typed object written
    // in place of a raw one left out: two CLASS records may not share a name.
    {
      std::set<std::string> usedClassNames;
      for (const DRW_Class &cls : classes) {
        if (cls.instanceCount > 0)
          usedClassNames.insert(normalizeDwgTableName(cls.className));
      }
      classes.erase(std::remove_if(classes.begin(), classes.end(),
                                   [&usedClassNames](const DRW_Class &cls) {
                                     return cls.instanceCount == 0 &&
                                            usedClassNames.count(normalizeDwgTableName(
                                                cls.className)) != 0;
                                   }),
                    classes.end());
    }
    if (!classes.empty())
      m_dxfW->setDxfClasses(classes);

    // (3) Re-attach raw-net-routed named dictionaries to the codec's
    // regenerated root NamedObjectsDictionary (handle C). The child dict NAME
    // is not on the child object — it lives in the SOURCE root dict's entry
    // list (the typed DictionaryRecord with parentHandle==0). Build the
    // (name, verbatim-handle) entries for the codec, and a suppression set so
    // the source ACAD_GROUP dict (codec regenerates it at D) and any C/D
    // collisions are not re-emitted. The source root dict itself is never in
    // the raw net (processDictionary skips parentHandle==0).
    m_dxfSuppressedObjectHandles.clear();
    m_dxfEmittedNamedDictHandles.clear();
    std::uint32_t sourceRootHandle = 0;
    std::uint32_t acadGroupHandle = 0;
    std::map<std::uint32_t, std::string> rootEntryName; // child handle -> name
    for (const auto &d : metadata.dictionaries()) {
      if (d.parentHandle != 0)
        continue;
      sourceRootHandle = d.handle;
      for (const auto &e : d.entries) {
        if (e.name == "ACAD_GROUP")
          acadGroupHandle = e.handle;
        else
          rootEntryName.emplace(e.handle, e.name);
      }
    }
    if (acadGroupHandle != 0)
      m_dxfSuppressedObjectHandles.insert(acadGroupHandle);

    // (3a) Structural-collision remap. The codec emits its own table/block
    // records and root dictionaries at FIXED low handles (table heads, LAYER
    // 0x10, APPID 0x12, LTYPE 0x14-0x16, BLOCK_RECORD/BLOCK/ENDBLK 0x1C-0x21,
    // root C / ACAD_GROUP D). Real source files reuse those very handles for
    // unrelated OBJECTS (extension dicts, material dicts, xrecords) preserved
    // verbatim in the raw net — an unavoidable raw-vs-fixed-structural
    // collision the reserve-and-preserve mechanism alone cannot break (both
    // want the same handle). The fixed structural set is non-negotiable (the
    // codec's 330/350 cross-refs are literals), so the colliding raw objects
    // are remapped to fresh allocator handles; writeRawDxfObject rewrites the
    // object's own handle AND every reference to a remapped handle, keeping
    // the raw subtree internally consistent. 0xC/0xD raw dicts are suppressed
    // (the codec regenerates root/group) and so are NOT remapped.
    static const std::set<std::uint32_t> kFixedStructural = {
        0x1,  0x2,  0x3,  0x5,  0x6,  0x7,  0x8,  0x9,  0xA,  0x10,
        0x12, 0x14, 0x15, 0x16, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21};

    // A GROUP keeps its source handle, like the typed objects reserved above:
    // its members' reactors are written with the entities, before OBJECTS,
    // and must still name it. The reactors drop a GROUP that is not written or
    // whose handle is structural (the codec gives it a fresh one); a GROUP
    // whose handle another object holds gets a fresh one too, and references
    // to the handle stay with that object. Reserved before the remap below
    // allocates any handle.
    m_dxfDroppedReferenceHandles.clear();
    std::vector<bool> groupKeepsHandle;
    groupKeepsHandle.reserve(metadata.groups().size());
    std::set<std::uint32_t> keptGroupHandles;
    for (const auto &record : metadata.groups()) {
      const std::uint32_t h = record.handle;
      const bool written = record.replayState ==
                           LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
      const bool structural =
          kFixedStructural.count(h) != 0 || h == 0xCu || h == 0xDu;
      const bool keep = written && h != 0 && !structural &&
                        !m_dxfW->isReservedHandle(h) &&
                        m_dxfW->reserveHandle(h);
      groupKeepsHandle.push_back(keep);
      if (keep)
        keptGroupHandles.insert(h);
      else if (h != 0 && (!written || structural))
        m_dxfDroppedReferenceHandles.insert(h);
    }
    m_dxfDroppedReferenceHandles.insert(leftOutRawHandles.cbegin(),
                                        leftOutRawHandles.cend());
    for (const std::uint32_t h : keptGroupHandles)
      m_dxfDroppedReferenceHandles.erase(h);
    for (const DRW_PlotSettings &settings : metadata.plotSettings()) {
      if (settings.handle != 0 &&
          kFixedStructural.count(settings.handle) != 0) {
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: refusing DXF export with PLOTSETTINGS "
                        "handle colliding with a structural record");
        return false;
      }
    }
    std::map<std::uint32_t, std::uint32_t> handleRemap;
    bool remapFailed = false;
    auto remapIfColliding = [&](std::uint32_t h) {
      if (h == 0 || kFixedStructural.count(h) == 0)
        return;
      if (h == 0xCu || h == 0xDu || m_dxfSuppressedObjectHandles.count(h) != 0)
        return; // suppressed, not emitted -> nothing to remap
      if (remapFailed || handleRemap.count(h) != 0)
        return;
      const std::uint32_t replacement = m_dxfW->allocHandle();
      // allocHandle() runs before dxfRW::write(), whose new-session reset
      // clears generated handles. Keep the remap explicit so that reset
      // cannot reissue this handle to a structural record.
      if (replacement == 0 || !m_dxfW->reserveHandle(replacement)) {
        remapFailed = true;
        return;
      }
      handleRemap.emplace(h, replacement);
    };
    for (const DRW_RawDxfObject &o : metadata.rawDxfObjects()) {
      if (replaysInDxfExport(o.m_version))
        remapIfColliding(o.handle);
    }
    for (const DRW_RawDxfObject &e : metadata.rawDxfEntities()) {
      if (replaysInDxfExport(e.m_version))
        remapIfColliding(e.handle);
    }
    // Typed objects keep their source handle too, so the same collisions
    // happen there (a DWG's LAYOUT or MATERIAL at 1E or 1F): writeObjects
    // writes them, and references to them, under the replacement.
    for (const std::uint32_t h : typedHandles)
      remapIfColliding(h);
    // The codec writes the root dictionary at C; references to the source's
    // own root, such as its children's owners and reactors, follow it there.
    if (sourceRootHandle != 0 && sourceRootHandle != 0xCu)
      handleRemap.emplace(sourceRootHandle, 0xCu);
    for (const DRW_RawDxfSection &section : rawSections) {
      for (const DRW_Variant &group : section.m_groups) {
        std::uint32_t handle = 0;
        if (rawSectionHandle(group, handle))
          remapIfColliding(handle);
      }
    }
    if (remapFailed) {
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: DXF handle space exhausted while remapping");
      return false;
    }
    if (!rawSections.empty())
      m_dxfW->setRawDxfSections(rawSections);
    // setHandleRemap is pushed AFTER the named-dict block below so any remap
    // a colliding named-dict handle adds is included in the codec's table.

    std::vector<std::pair<std::string, std::string>> rootEntries;
    for (const DRW_RawDxfObject &o : metadata.rawDxfObjects()) {
      if (o.name != "DICTIONARY" && o.name != "ACDBDICTIONARYWDFLT")
        continue;
      if (o.handle == 0xCu || o.handle == 0xDu) { // collide with fixed C/D
        m_dxfSuppressedObjectHandles.insert(o.handle);
        continue;
      }
      if (o.handle == acadGroupHandle || !replaysInDxfExport(o.m_version))
        continue; // already suppressed, or left out
      if (o.parentHandle != sourceRootHandle)
        continue; // only direct root children get a root entry
      auto it = rootEntryName.find(o.handle);
      if (it == rootEntryName.end())
        continue;            // name not recoverable -> cannot re-attach
      std::string handleStr; // code-5; matches the (possibly remapped) re-emit
      for (const DRW_Variant &g : o.groups)
        if (g.code() == 5) {
          handleStr = g.c_str();
          break;
        }
      // If this child dict's handle was remapped (structural collision), the
      // root entry must point at the NEW handle so the 350 ref resolves.
      auto rm = handleRemap.find(o.handle);
      if (rm != handleRemap.end())
        handleStr = m_dxfW->toHexStrHandle(rm->second);
      if (!handleStr.empty())
        rootEntries.emplace_back(it->second, handleStr);
    }

    // (3b) F4-followup: DWG->DXF parent dictionaries for the data-only
    // OBJECTS. On the DWG path the only INVALID_OWNER_HANDLE fixes ezdxf
    // applies are typed OBJECTS (SUN / SCALE / DICTIONARYVAR /
    // RASTERVARIABLES / LAYOUT / ...) whose 330 owner is a named dictionary
    // that LibreCAD does not regenerate (e.g. ACAD_DICTIONARYVAR @0x70
    // owning the DICTIONARYVARs). Emit EXACTLY those parent dictionaries as
    // real, C-owned OBJECTS so the children resolve to a valid owner; keep ONLY
    // the entries that target an object we actually emit (the data-only
    // children) so the dict introduces no new dangling 350. We deliberately do
    // NOT emit the dictionaries whose children are unmodeled objects LibreCAD
    // drops: emitting those would replace one missing-owner fix with many
    // dangling-entry fixes and corrupt cross-refs.
    //
    // The set of objects we emit on this path (their code-5 handles):
    // the version-supported, ReplayAllowed, non-raw-net data-only records,
    // plus the raw-net objects (re-emitted verbatim above).
    std::set<std::uint32_t> emittedObjectHandles = rawObjectHandles;
    std::set<std::uint32_t> neededParents; // 330 owners we must materialize
    auto noteDataOnly = [&](std::uint32_t handle, std::uint32_t parent,
                            LC_DwgAdvancedMetadata::ReplayState state,
                            DRW::Version minVersion = DRW::UNKNOWNV) {
      if (exportVersion < minVersion || handle == 0 ||
          state != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
          rawObjectHandles.count(handle) != 0)
        return; // not emitted on this path
      emittedObjectHandles.insert(handle);
      if (parent != 0)
        neededParents.insert(parent);
    };
    for (const auto &r : metadata.suns())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.scales())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.dictionaryVars())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.rasterVariables())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.mleaderStyles())
      noteDataOnly(r.handle, r.parentHandle, r.replayState, DRW::AC1021);
    for (const auto &r : metadata.geoData())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.spatialFilters())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.sortEntsTables())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.fields())
      noteDataOnly(r.handle, r.parentHandle, r.replayState, DRW::AC1015);
    for (const auto &r : metadata.fieldLists())
      noteDataOnly(r.handle, r.parentHandle, r.replayState, DRW::AC1015);
    for (const auto &r : metadata.mlineStyles())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.layouts())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.wipeoutVariables())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.pointCloudDefinitions())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.navisworksModelDefinitions())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const auto &r : metadata.pointCloudColorMaps())
      noteDataOnly(r.handle, r.parentHandle, r.replayState);
    for (const DRW_PlotSettings &settings : metadata.plotSettings()) {
      if (settings.handle != 0) {
        emittedObjectHandles.insert(settings.handle);
        if (settings.parentHandle != 0)
          neededParents.insert(
              static_cast<std::uint32_t>(settings.parentHandle));
      }
    }
    m_dxfEmittedObjectHandles = emittedObjectHandles;
    for (const std::uint32_t h : m_dxfSuppressedObjectHandles)
      m_dxfEmittedObjectHandles.erase(h);

    std::vector<DRW_Dictionary> namedDicts;
    std::set<std::uint32_t> emittedDictHandles;
    for (const auto &d : metadata.dictionaries()) {
      if (d.parentHandle == 0)
        continue; // source root: harvested for names only
      if (d.handle == 0 || d.handle == 0xCu || d.handle == 0xDu)
        continue;
      if (d.handle == acadGroupHandle)
        continue;
      if (m_dxfSuppressedObjectHandles.count(d.handle) != 0)
        continue;
      if (rawObjectHandles.count(d.handle) != 0)
        continue; // DXF-read dict already round-tripped via the raw net
      if (neededParents.count(d.handle) == 0)
        continue; // not a parent of any object we emit -> skip
      if (emittedDictHandles.count(d.handle) != 0)
        continue; // de-dup (dictionaries() may list a handle once, guard
                  // anyway)

      // Reserve + structural-collision remap, mirroring the raw path so a
      // dict handle landing on a fixed literal is moved.
      m_dxfW->reserveHandle(d.handle);
      remapIfColliding(d.handle);
      auto remapOf = [&](std::uint32_t h) {
        auto rm = handleRemap.find(h);
        return rm != handleRemap.end() ? rm->second : h;
      };
      DRW_Dictionary dict = dictionaryFromMetadata(d);
      dict.handle = remapOf(d.handle);
      // Owner: re-point a child of the source root at C (handle 0 ->
      // writeObjectOwner emits "C"). If the explicit parent is itself an
      // emitted dict, keep it (remapped); otherwise fall back to C so the
      // dict is never itself a dangling-owner object.
      std::uint32_t parent = static_cast<std::uint32_t>(d.parentHandle);
      if (parent == sourceRootHandle || neededParents.count(parent) == 0)
        dict.parentHandle = 0;
      else
        dict.parentHandle = static_cast<int>(remapOf(parent));
      // Keep ONLY entries whose target is an object we actually emit, so the
      // dict adds no dangling 350.
      std::vector<DRW_Dictionary::Entry> keptEntries;
      keptEntries.reserve(dict.m_entries.size());
      for (auto &entry : dict.m_entries) {
        if (emittedObjectHandles.count(entry.m_handle) == 0)
          continue;
        entry.m_handle = remapOf(entry.m_handle);
        keptEntries.push_back(entry);
      }
      dict.m_entries = std::move(keptEntries);
      namedDicts.push_back(std::move(dict));
      emittedDictHandles.insert(d.handle);
      m_dxfEmittedNamedDictHandles.insert(d.handle);

      // Re-attach under root C so the dict object is reachable. Use the
      // harvested name if known, else the source dict name, else a synthetic.
      auto nameIt = rootEntryName.find(d.handle);
      std::string entryName = nameIt != rootEntryName.end()
                                  ? nameIt->second
                                  : (!d.name.empty() ? d.name : std::string());
      if (!entryName.empty())
        rootEntries.emplace_back(entryName,
                                 m_dxfW->toHexStrHandle(remapOf(d.handle)));
    }
    if (!namedDicts.empty())
      m_dxfW->setNamedDictObjects(namedDicts);
    for (const std::uint32_t h : m_dxfEmittedNamedDictHandles)
      m_dxfDroppedReferenceHandles.erase(h);

    // (4) F3: typed GROUP emit (both directions). GROUP is read into typed
    // metadata only (processGroup -> addGroup; never routed to the DXF raw
    // net — confirmed against the DXF reader's processGroup which makes no
    // addRawDxfObject call), so there is no raw-net dedup to do here. The
    // codec mints each group's handle, augments the ACAD_GROUP D dict, and
    // resolves member entityHandles (SOURCE handles) through the source->minted
    // map captured during writeEntity. The source ACAD_GROUP dict is already
    // suppressed above (acadGroupHandle); the codec regenerates D.
    //
    // Group NAMES live in the ACAD_GROUP dict's entries (groupName ->
    // groupHandle), not on the GROUP record; harvest them. Unnamed groups
    // (isUnnamed) carry a generated "*An" name AutoCAD assigns; synthesize a
    // stable "*A<n>" when no name is recoverable so the D-dict entry + GROUP
    // are still well-formed.
    std::map<std::uint32_t, std::string> groupHandleToName;
    for (const auto &d : metadata.dictionaries()) {
      if (d.handle != acadGroupHandle || acadGroupHandle == 0)
        continue;
      for (const auto &e : d.entries)
        groupHandleToName.emplace(e.handle, e.name);
    }
    std::vector<DRW_Group> groupsToWrite;
    groupsToWrite.reserve(metadata.groups().size());
    int unnamedSeq = 0;
    for (std::size_t i = 0; i < metadata.groups().size(); ++i) {
      const auto &record = metadata.groups()[i];
      if (record.replayState !=
          LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
        continue;
      DRW_Group group = groupFromMetadata(record);
      if (!groupKeepsHandle[i])
        group.handle = 0; // the codec mints one
      auto nameIt = groupHandleToName.find(record.handle);
      if (nameIt != groupHandleToName.end() && !nameIt->second.empty())
        group.name = nameIt->second;
      else
        group.name = "*A" + std::to_string(++unnamedSeq);
      groupsToWrite.push_back(std::move(group));
    }
    if (!groupsToWrite.empty())
      m_dxfW->setGroups(groupsToWrite);
    m_dxfW->setReferenceResolver(
        [this](std::uint32_t source) { return dxfReference(source); });

    if (!handleRemap.empty())
      m_dxfW->setHandleRemap(handleRemap);

    if (!rootEntries.empty())
      m_dxfW->setRootDictEntries(rootEntries);
  }

  //    bool success = m_dxfW->write(this, exportVersion, false); //ascii
  const bool success =
      m_dxfW->writeGuarded(this, exportVersion, binary,
                           &RS_FilterDXFRW::outputPublishGuard, this) &&
      !m_writeFailed; // binary
  m_writeLeftOut = m_dxfW->leftOut();
  activeWriter.reset();

  if (!success) {
    RS_DEBUG->print("RS_FilterDXFDW::fileExport: can't write file");
    return false;
  }
  /*RLZ pte*/
  /*    RS_DEBUG->print("writing tables...");
      dw->sectionTables();
      // VPORT:
      dxf.writeVPort(*dw);
      dw->tableEnd();

      // VIEW:
      RS_DEBUG->print("writing views...");
      dxf.writeView(*dw);

      // UCS:
      RS_DEBUG->print("writing ucs...");
      dxf.writeUcs(*dw);

      // Appid:
      RS_DEBUG->print("writing appid...");
      dw->tableAppid(1);
      writeAppid(*dw, "ACAD");
      dw->tableEnd();
  */
  return success;
}

/**
 * Prepare unnamed blocks.
 */
void RS_FilterDXFRW::prepareBlocks() {
  int dimNum = 0;
  int hatchNum = 0;

  // check for existing *D?? or  *U??
  for (unsigned i = 0; i < m_graphic->countBlocks(); i++) {
    const RS_Block *blk = m_graphic->blockAt(i);
    const QString prefix = blk->getName().left(2).toUpper();
    QString sufix = blk->getName().mid(2);
    if (prefix == "*D") {
      if (sufix.toInt() > dimNum) {
        dimNum = sufix.toInt();
      }
    } else if (prefix == "*U") {
      if (sufix.toInt() > hatchNum) {
        hatchNum = sufix.toInt();
      }
    }
  }
  // Add a name to each dimension, in dxfR12 also for hatches
  for (RS_Entity *e :
       lc::LC_ContainerTraverser{*m_graphic, RS2::ResolveNone}.entities()) {
    if (e->isAlive()) {
      switch (e->rtti()) {
      case RS2::EntityDimLinear:
      case RS2::EntityDimOrdinate:
      case RS2::EntityDimAligned:
      case RS2::EntityDimAngular:
      case RS2::EntityDimRadial:
      case RS2::EntityDimDiametric:
      case RS2::EntityDimArc:
      case RS2::EntityDimLeader: {
        const QString prefix = "*D" + QString::number(++dimNum);
        m_noNameBlock[e] = prefix;
        break;
      }
      case RS2::EntityHatch: {
        if (m_version == 1009) {
          if (!static_cast<RS_Hatch *>(e)->isSolid()) {
            const QString prefix = "*U" + QString::number(++hatchNum);
            m_noNameBlock[e] = prefix;
          }
        }
        break;
      }
      default:
        break;
      } // end switch
    } // end if !RS2::FlagUndone
  }
  // R12 writes every pattern hatch into a *U block of its own. When the
  // density guard tripped the hatch has no pattern pieces, so the *U block
  // and its INSERT end up empty. Warn the user once per export.
  if (m_version == 1009) {
    int r12DenseCount = 0;
    for (RS_Entity *e :
         lc::LC_ContainerTraverser{*m_graphic, RS2::ResolveNone}.entities()) {
      if (e != nullptr && e->isAlive() && e->rtti() == RS2::EntityHatch) {
        const auto *h = static_cast<const RS_Hatch *>(e);
        if (!h->isSolid()
            && h->getUpdateError() == RS_Hatch::HATCH_TOO_DENSE) {
          ++r12DenseCount;
        }
      }
    }
    if (r12DenseCount > 0) {
      RS_DIALOGFACTORY->commandMessage(
          LC_HatchDensityText::r12Warning(r12DenseCount));
    }
  }
}

/**
 * Decides, for the export in progress, what becomes of each text read as a
 * block attribute. A text names its INSERT by lineage (RS_Entity::lineage()):
 * the pair survives the clones that replace either on an edit, and a copy of
 * both is a pair of its own. One pass per container; deleted entities take no
 * part.
 */
void RS_FilterDXFRW::buildInsertAttribPlan() {
  m_insertAttribPlan = {};
  if (m_graphic == nullptr)
    return;
  const auto showsNothing = [](const RS_Entity *text) {
    if (!text->getFlag(RS2::FlagVisible))
      return true;
    return text->rtti() == RS2::EntityText
               ? static_cast<const RS_Text *>(text)->getText().isEmpty()
               : RS_MText::toPlainLine(static_cast<const RS_MText *>(text)->getText()).isEmpty();
  };
  const auto scan = [this, &showsNothing](RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    std::vector<RS_Entity *> texts;
    for (RS_Entity *entity : *container) {
      if (entity != nullptr && !entity->getFlag(RS2::FlagDeleted) &&
          entity->ownerLineage() != 0 &&
          (entity->rtti() == RS2::EntityText ||
           entity->rtti() == RS2::EntityMText)) {
        texts.push_back(entity);
      }
    }
    // Most containers hold no text of an attribute, whatever the number of
    // their INSERTs: those are looked up only for a text that names one.
    if (texts.empty())
      return;
    std::map<unsigned long long, const RS_Entity *> inserts;
    for (const RS_Entity *entity : *container) {
      if (entity != nullptr && !entity->getFlag(RS2::FlagDeleted) &&
          entity->rtti() == RS2::EntityInsert) {
        // The first keeps a lineage two INSERTs share (clones put into a
        // container without an undo section).
        inserts.emplace(entity->lineage(), entity);
      }
    }
    std::map<const RS_Entity *, std::vector<std::pair<int, RS_Entity *>>> found;
    for (RS_Entity *text : texts) {
      const auto owner = inserts.find(text->ownerLineage());
      if (owner != inserts.end()) {
        if (const auto sidecar = extractInsertAttribSidecar(text)) {
          found[owner->second].emplace_back(sidecar->ordinal, text);
          continue;
        }
      }
      // No INSERT writes this text. One that shows is written as a text of its
      // own (writeText(), writeMText()); a hidden or empty one was data of its
      // INSERT only and no selection can reach it.
      if (showsNothing(text))
        m_insertAttribPlan.leftOut.insert(text);
    }
    for (auto &[insert, attributes] : found) {
      // Container order decides between texts of one ordinal.
      std::stable_sort(attributes.begin(), attributes.end(),
                       [](const auto &lhs, const auto &rhs) {
                         return lhs.first < rhs.first;
                       });
      auto &children = m_insertAttribPlan.children[insert];
      children.reserve(attributes.size());
      for (const auto &attribute : attributes) {
        children.push_back(attribute.second);
        m_insertAttribPlan.claimed.insert(attribute.second);
      }
    }
  };
  scan(m_graphic);
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted())
      scan(block);
  }
}

/**
 * Writes block records (just the name, not the entities in it).
 */
void RS_FilterDXFRW::prepareDxfEntityHandleMap() {
  if (m_dxfW == nullptr || m_graphic == nullptr)
    return;

  m_dxfBlockInsertHandles.clear();
  std::map<std::uint32_t, std::size_t> sourceHandleCounts;
  std::set<std::uint32_t> attribChildHandles;
  std::set<std::uint32_t> rawEntityHandles;
  std::set<std::uint32_t> rawObjectHandles;
  auto scanEntities = [&](RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
          m_insertAttribPlan.leftOut.count(entity) != 0) {
        continue;
      }
      const std::uint32_t sourceHandle = entity->sourceHandle();
      if (sourceHandle == 0)
        continue;
      ++sourceHandleCounts[sourceHandle];
      // An ATTRIB is counted, so that a handle it shares names no entity, but
      // it takes its handle when its INSERT is written.
      if (isInsertAttribChild(entity))
        attribChildHandles.insert(sourceHandle);
    }
  };

  scanEntities(m_graphic);
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted())
      scanEntities(block);
  }

  // Raw records are emitted later than BLOCK_RECORDS but their identities are
  // needed now: typed entities and GROUP/raw references must know the final
  // handle before writeEntities starts. A zero convenience handle represents
  // either a legacy/null value or a wider-than-uint32 lexeme and is therefore
  // intentionally excluded from the map.
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  std::map<std::string, std::size_t> rawSelfHandleCounts;
  auto rawSelfHandleKey = [](const DRW_RawDxfObject &raw) {
    for (const DRW_Variant &group : raw.groups) {
      if (group.code() != 5 || group.type() != DRW_Variant::STRING ||
          group.c_str() == nullptr || group.c_str()[0] == '\0') {
        continue;
      }
      std::string key = group.c_str();
      std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
        return static_cast<char>(std::toupper(ch));
      });
      return key;
    }
    return std::string{};
  };
  auto noteRawSelfHandle = [&](const DRW_RawDxfObject &raw, bool suppressed) {
    if (suppressed)
      return;
    const std::string key = rawSelfHandleKey(raw);
    if (key.empty())
      return;
    const std::size_t count = ++rawSelfHandleCounts[key];
    if (count > 1) {
      m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: duplicate raw DXF self-handle %s; "
                      "export rejected",
                      key.c_str());
    }
  };
  for (const DRW_RawDxfObject &raw : metadata.rawDxfEntities())
    noteRawSelfHandle(raw, !replaysInDxfExport(raw.m_version));
  for (const DRW_RawDxfObject &raw : metadata.rawDxfObjects())
    noteRawSelfHandle(raw, m_dxfSuppressedObjectHandles.count(raw.handle) != 0 ||
                               !replaysInDxfExport(raw.m_version));

  for (const DRW_RawDxfObject &raw : metadata.rawDxfEntities()) {
    if (raw.handle != 0 && replaysInDxfExport(raw.m_version)) {
      ++sourceHandleCounts[raw.handle];
      rawEntityHandles.insert(raw.handle);
    }
  }
  for (const DRW_RawDxfObject &raw : metadata.rawDxfObjects()) {
    if (raw.handle == 0 || m_dxfSuppressedObjectHandles.count(raw.handle) != 0 ||
        !replaysInDxfExport(raw.m_version))
      continue;
    ++sourceHandleCounts[raw.handle];
    rawObjectHandles.insert(raw.handle);
  }

  // Only a unique source handle can safely be used as a lookup key. A
  // duplicate source handle is still written with the legacy minted-handle
  // path, but must not become a false BLOCK_RECORD reverse reference or a
  // guessed GROUP member target.
  for (const auto &[sourceHandle, count] : sourceHandleCounts) {
    if (count > 1) {
      m_dxfW->markSourceHandleAmbiguous(sourceHandle);
      RS_DEBUG->print(
          RS_Debug::D_WARNING,
          "RS_FilterDXFRW: source handle 0x%X is shared by %zu entities; "
          "deferred references will be omitted",
          sourceHandle, count);
      continue;
    }
    if (count != 1)
      continue;
    if (attribChildHandles.count(sourceHandle) != 0)
      continue;
    if (rawEntityHandles.count(sourceHandle) != 0 ||
        rawObjectHandles.count(sourceHandle) != 0) {
      // Raw records retain their source handle unless a fixed structural
      // handle collision requires the already-configured remap. Bind it
      // before entity emission so typed and raw deferred references agree.
      if (!m_dxfW->bindSourceEntityHandle(sourceHandle,
                                          m_dxfW->remapHandle(sourceHandle)))
        m_writeFailed = true;
    } else if (m_dxfW->preallocateEntityHandle(sourceHandle) == 0) {
      m_writeFailed = true;
    }
  }

  auto collectInsertRefs = [&](RS_EntityContainer *container) {
    if (container == nullptr)
      return;
    for (RS_Entity *entity :
         lc::LC_ContainerTraverser{*container, RS2::ResolveNone}.entities()) {
      if (entity == nullptr || entity->getFlag(RS2::FlagDeleted) ||
          entity->rtti() != RS2::EntityInsert) {
        continue;
      }
      const std::uint32_t sourceHandle = entity->sourceHandle();
      const auto count = sourceHandleCounts.find(sourceHandle);
      if (sourceHandle == 0 || count == sourceHandleCounts.end() ||
          count->second != 1) {
        continue;
      }
      const std::uint32_t emittedHandle =
          m_dxfW->preallocateEntityHandle(sourceHandle);
      const auto *insert = static_cast<const RS_Insert *>(entity);
      if (emittedHandle == 0 || insert->getName().isEmpty()) {
        if (emittedHandle == 0)
          m_writeFailed = true;
        continue;
      }
      auto &handles = m_dxfBlockInsertHandles[insert->getName().toUpper()];
      if (std::find(handles.cbegin(), handles.cend(), emittedHandle) ==
          handles.cend()) {
        handles.push_back(emittedHandle);
      }
    }
  };

  collectInsertRefs(m_graphic);
  for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
    RS_Block *block = m_graphic->blockAt(i);
    if (block != nullptr && !block->isDeleted())
      collectInsertRefs(block);
  }
}

void RS_FilterDXFRW::writeBlockRecords() {
  // first prepare and send unnamed blocks, the while loop can be omitted for
  // R12
  prepareBlocks();
  prepareDxfEntityHandleMap();
  const auto insertRefsFor =
      [this](const QString &name) -> const std::vector<std::uint32_t> & {
    static const std::vector<std::uint32_t> empty;
    const auto it = m_dxfBlockInsertHandles.find(name.toUpper());
    return it == m_dxfBlockInsertHandles.end() ? empty : it->second;
  };
  QHash<RS_Entity *, QString>::const_iterator it = m_noNameBlock.constBegin();
  while (it != m_noNameBlock.constEnd()) {
    noteDxfWrite(m_dxfW->writeBlockRecord(it.value().toStdString(), 0, {},
                                          insertRefsFor(it.value())));
    ++it;
  }

  // next send "normal" blocks
  for (unsigned i = 0; i < m_graphic->countBlocks(); i++) {
    const RS_Block *blk = m_graphic->blockAt(i);
    if (!blk->isDeleted()) {
      RS_DEBUG->print("writing block record: %s",
                      (const char *)blk->getName().toLocal8Bit());
      noteDxfWrite(m_dxfW->writeBlockRecord(
          blk->getName().toUtf8().data(), blk->getInsertionUnits(),
          blk->getPreviewData(), insertRefsFor(blk->getName())));
    }
  }

  // A layout's paper space other than the first (*Paper_Space0, ...) has no
  // LibreCAD block, but the layout needs its block record: write it, empty.
  m_dxfExtraPaperSpaces = dxfExtraPaperSpaceNames();
  for (const std::string &name : m_dxfExtraPaperSpaces)
    noteDxfWrite(m_dxfW->writeBlockRecord(name, 0, {}, {}));
}

std::vector<std::string> RS_FilterDXFRW::dxfExtraPaperSpaceNames() const {
  std::vector<std::string> names;
  if (m_version < 1015) // LAYOUT objects are R2000 and later
    return names;
  const auto &metadata = m_graphic->dwgAdvancedMetadata();
  const auto &spaces = metadata.spaceBlockRecords();
  std::set<std::string> seen;
  for (const auto &layout : metadata.layouts()) {
    if (layout.replayState !=
        LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed)
      continue;
    const auto space = spaces.find(layout.paperSpaceBlockRecordHandle);
    if (space == spaces.end())
      continue;
    const QString name = QString::fromUtf8(space->second.c_str());
    static const QRegularExpression numbered(
        QStringLiteral("^\\*paper_space\\d+$"),
        QRegularExpression::CaseInsensitiveOption);
    if (numbered.match(name).hasMatch() &&
        seen.insert(name.toLower().toStdString()).second)
      names.push_back(space->second);
  }
  return names;
}

void RS_FilterDXFRW::installDxfBlockRecordRemap() {
  // Block records are written under new handles; a reference to one follows
  // it by name. The model and paper space records have fixed handles.
  const auto written = [this](const std::string &name) {
    return m_dxfW->getBlockRecordHandleToWrite(name);
  };
  for (const auto &[source, name] :
       m_graphic->dwgAdvancedMetadata().spaceBlockRecords()) {
    const QString lower = QString::fromUtf8(name.c_str()).toLower();
    const std::uint32_t target = lower == QLatin1String("*model_space") ? 0x1Fu
                                 : lower == QLatin1String("*paper_space")
                                     ? 0x1Eu
                                     : written(name);
    if (target != DRW::NoHandle)
      m_dxfW->addDxfWriteHandleRemap(source, target);
  }
  for (unsigned i = 0; i < m_graphic->countBlocks(); i++) {
    const RS_Block *blk = m_graphic->blockAt(i);
    if (blk->isDeleted() || blk->sourceHandle() == 0)
      continue;
    const std::uint32_t target = written(blk->getName().toUtf8().toStdString());
    if (target != DRW::NoHandle)
      m_dxfW->addDxfWriteHandleRemap(blk->sourceHandle(), target);
  }
}

/**
 * Writes blocks.
 */
void RS_FilterDXFRW::writeBlocks() {
#ifdef DWGSUPPORT
  if (m_dwgW) {
    const auto identityCheckpoint = checkpointDwgWriteIdentity();
    const std::uint64_t blockTransaction =
        m_dwgW->beginDwgWriteTransaction(false, false, false);
    if (blockTransaction == 0) {
      m_writeFailed = true;
      return;
    }
    const auto rollbackBlockPhase = [&]() {
      (void)m_dwgW->rollbackDwgWriteTransaction(blockTransaction);
      restoreDwgWriteIdentity(identityCheckpoint);
      m_writeFailed = true;
    };
    if (!validateDwgExportAdmissionPlan(
            DwgOpaqueTableFailurePhase::PostClasses)) {
      rollbackBlockPhase();
      return;
    }
    const auto &blockPlan = m_dwgExportAdmissionPlan.blockDefinitions;
    std::vector<std::pair<RS_Block *, std::uint32_t>> blockHandles;
    blockHandles.reserve(blockPlan.size());

    // Register every block before encoding any contents. This makes a
    // nested INSERT resolvable even when its referenced definition is
    // later in the graphic's block list. Names were normalized and
    // admitted before CLASSES; do not rediscover them in this phase.
    for (const DwgBlockDefinitionPlanRecord &definition : blockPlan) {
      RS_Block *blk = definition.block;
      DRW_Coord bp{blk->getBasePoint().x, blk->getBasePoint().y,
                   blk->getBasePoint().z};
      const std::uint32_t handle = m_dwgW->defineBlock(
          blk->getName().toUtf8().constData(), bp, blk->getInsertionUnits());
      if (handle == 0) {
        m_writeFailed = true;
        continue;
      }
      if (!bindDwgWriteBlockName(definition.normalizedName, handle)) {
        m_writeFailed = true;
        continue;
      }
      const std::uint32_t sourceHandle = definition.sourceHandle;
      if (sourceHandle != 0) {
        noteDwgWriteSourceKind(
            sourceHandle,
            RS_FilterDXFRW_DwgWriteIdentityRegistry::DwgWriteSourceKind::Block);
        if (!selectDwgWriteIdentity(RS_FilterDXFRW_DwgWriteIdentityRegistry::
                                        DwgWriteSourceKind::Block,
                                    sourceHandle, handle)) {
          m_writeFailed = true;
          continue;
        }
        const bool inserted =
            m_dwgWriteBlockHandleRemap.emplace(sourceHandle, handle).second;
        if (!inserted)
          m_dwgWriteDuplicateBlockHandles.insert(sourceHandle);
      }
      blockHandles.emplace_back(blk, handle);
    }

    if (m_writeFailed) {
      rollbackBlockPhase();
      return;
    }

    prepareDwgEntityHandleMap();

    for (const auto &blockHandle : blockHandles) {
      RS_Block *blk = blockHandle.first;
      const bool failedBefore = m_writeFailed;
      if (!m_dwgW->beginBlockContent(blockHandle.second)) {
        rollbackBlockPhase();
        return;
      }
      std::set<RS_Entity *> consumed;
      reconstructPolylineSidecars(blk, consumed);
      if (m_writeFailed) {
        rollbackBlockPhase();
        return;
      }
      if (!reconstructSingleFrameSidecars(blk, consumed)) {
        rollbackBlockPhase();
        return;
      }
      for (RS_Entity *entity :
           lc::LC_ContainerTraverser{*blk, RS2::ResolveNone}.entities()) {
        if (!entity->getFlag(RS2::FlagDeleted) && consumed.count(entity) == 0 &&
            !writeDimArcSymbolAsArc(entity)) {
          writeEntity(entity);
        }
      }
      if (failedBefore || m_writeFailed) {
        rollbackBlockPhase();
        return;
      }
      const bool ended = m_dwgW->endBlockContent();
      if (!ended || m_writeFailed) {
        rollbackBlockPhase();
        return;
      }
    }

    if (!m_dwgW->commitDwgWriteTransaction(blockTransaction)) {
      rollbackBlockPhase();
      return;
    }
    return;
  }
#endif

  if (m_version > 1009)
    installDxfBlockRecordRemap();

  // write unnamed blocks
  QHash<RS_Entity *, QString>::const_iterator it = m_noNameBlock.constBegin();
  while (it != m_noNameBlock.constEnd()) {
    DRW_Block block;
    block.name = it.value().toStdString();
    block.basePoint.x = 0.0;
    block.basePoint.y = 0.0;
    block.basePoint.z = 0.0;
    block.flags = 1; // flag for unnamed block
    noteDxfWrite(m_dxfW->writeBlock(&block));
    const auto ct = static_cast<RS_EntityContainer *>(it.key());
    for (RS_Entity *e :
         lc::LC_ContainerTraverser{*ct, RS2::ResolveNone}.entities()) {
      if (e->isAlive() && !writeDimArcSymbolAsArc(e)) {
        writeEntity(e);
      }
    }
    ++it;
  }

  // next write "normal" blocks
  for (unsigned i = 0; i < m_graphic->countBlocks(); i++) {
    const RS_Block *blk = m_graphic->blockAt(i);
    if (!blk->isDeleted()) {
      RS_DEBUG->print("writing block: %s",
                      (const char *)blk->getName().toLocal8Bit());

      DRW_Block block;
      block.name = blk->getName().toUtf8().data();
      block.basePoint.x = blk->getBasePoint().x;
      block.basePoint.y = blk->getBasePoint().y;
      block.basePoint.z = blk->getBasePoint().z;
      noteDxfWrite(m_dxfW->writeBlock(&block));
      for (RS_Entity *e :
           lc::LC_ContainerTraverser{*blk, RS2::ResolveNone}.entities()) {
        if (!(e->getFlag(RS2::FlagDeleted))) {
          writeEntity(e);
        }
      }
      writeDxfShapes(blk->getName().toUtf8().toStdString());
    }
  }

  for (const std::string &name : m_dxfExtraPaperSpaces) {
    DRW_Block block;
    block.name = name;
    noteDxfWrite(m_dxfW->writeBlock(&block));
  }
}

void RS_FilterDXFRW::writeHeader(DRW_Header &data) {
  RS_Vector v;
  /*TODO $ISOMETRICGRID == $SNAPSTYLE and "GRID on/off" not handled because is
   part of active vport to save is required read/write VPORT table */
  QHash<QString, RS_Variable> vars = m_graphic->getVariableDict();
  if (!vars.contains("$DWGCODEPAGE")) {
    // RLZ: TODO verify this
    m_codePage = RS_SYSTEM->localeToISO(QLocale::system().name().toLocal8Bit());
    //        RS_Variable v(
    //        QString(RS_SYSTEM->localeToISO(QLocale::system().name().toLocal8Bit())),0
    //        );
    vars.insert(QString("$DWGCODEPAGE"), RS_Variable(m_codePage, 0));
  }
  const auto codePage = vars.value("$DWGCODEPAGE");
  m_offsetOutputContext = makeOffsetXDataContext(
      m_offsetOutputDwg, m_offsetOutputVersion,
      codePage.getType() == RS2::VariableString
          ? codePage.getString() : QStringLiteral("ANSI_1252"));
  if (!m_offsetOutputContext) m_writeFailed = true;

  QHash<QString, RS_Variable>::iterator it = vars.begin();
  while (it != vars.end()) {
    auto value = it.value();
    int code = value.getCode();
    auto key = it.key().toStdString();
    switch (value.getType()) {
    case RS2::VariableInt:
      data.addInt(key, value.getInt(), code);
      break;
    case RS2::VariableDouble:
      data.addDouble(key, value.getDouble(), code);
      break;
    case RS2::VariableString:
      data.addStr(key, value.getString().toUtf8().data(), code);
      break;
    case RS2::VariableVector:
      v = value.getVector();
      data.addCoord(key, DRW_Coord(v.x, v.y, v.z), code);
      break;
    default:
      break;
    }
    ++it;
  }
  // $EXTMIN must use getMin() and $EXTMAX getMax(); the previous code
  // overwrote vmin with getMax() before reading it, so $EXTMIN==$EXTMAX
  // (a degenerate point bbox → broken ZOOM-EXTENTS/auto-scale) on every
  // DWG+DXF write, and the Z extent was forced to 0. (write-review P3 #3)
  const RS_Vector vmin = m_graphic->getMin();
  const RS_Vector vmax = m_graphic->getMax();
  data.addCoord("$EXTMIN", DRW_Coord(vmin.x, vmin.y, vmin.z), 0);
  data.addCoord("$EXTMAX", DRW_Coord(vmax.x, vmax.y, vmax.z), 0);

  // when saving a block, there is no active layer. ignore it to avoid crash
  if (m_graphic->getActiveLayer() == nullptr) {
    return;
  }
  data.addStr("$CLAYER",
              (m_graphic->getActiveLayer()->getName()).toUtf8().data(), 8);

  const QHash<QString, RS_Variable> customVars =
      m_graphic->getCustomProperties();

  QHashIterator<QString, RS_Variable> customVar(customVars);
  while (customVar.hasNext()) {
    customVar.next();
    auto val = customVar.value().getString();
    if (!val.isEmpty()) {
      auto key = customVar.key().toStdString();
      data.addCustomVar(std::move(key), val.toStdString());
    }
  }
}
