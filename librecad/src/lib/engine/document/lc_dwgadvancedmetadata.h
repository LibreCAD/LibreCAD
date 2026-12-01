/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD (librecad.org)
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License as published by
** the Free Software Foundation either version 2 of the License, or (at your
** option) any later version.
**
**********************************************************************/

#ifndef LC_DWGADVANCEDMETADATA_H
#define LC_DWGADVANCEDMETADATA_H

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "drw_classes.h"
#include "drw_datastorage.h"
#include "drw_entities.h"
#include "drw_interface.h"
#include "drw_objects.h"

class LC_DwgAdvancedMetadata {
public:
  enum class ReplayState { ReplayAllowed, ReplayInvalidated, ReplayReplaced };
#ifdef LIBDXFRW_HAS_DXF_RASTER_SOURCE_HANDLER
  static constexpr std::size_t MaxDxfRasterSourcesPerKind = 512u;
  // Allow one reactor per retained image plus the previous fixed-field headroom.
  static constexpr std::size_t MaxDxfImageDefSourceGroups = MaxDxfRasterSourcesPerKind + 128u;
  // 30 fixed IMAGE groups plus two coordinates for each of 256 clip vertices.
  static constexpr std::size_t MaxDxfImageSourceGroups = 542u;
  // 512 images with distinct definitions require more than 4 MiB of
  // accounted source records. Both maps share this bounded logical budget.
  static constexpr std::size_t MaxDxfRasterSourceBytes = 6u * 1024u * 1024u;
#else
  static constexpr std::size_t MaxDxfRasterSourcesPerKind = 32u;
  static constexpr std::size_t MaxDxfImageDefSourceGroups = 64u;
  static constexpr std::size_t MaxDxfImageSourceGroups = 64u;
#endif

  struct DxfMaterialEntityReference {
    std::uint32_t source = 0, target = 0;
    bool block = false;
    std::string blockName;
    unsigned long long lineage = 0;
    bool operator==(const DxfMaterialEntityReference &other) const {
      return source == other.source && target == other.target &&
             block == other.block && blockName == other.blockName && lineage == other.lineage;
    }
  };
  enum class DxfMaterialSimpleKind : std::uint8_t { Line, Circle, Arc, Point, LWPolyline, Ellipse };

  enum class ReplayBlocker {
    None,
    Invalidated,
    Replaced,
    EntityReplayUnsupported,
    MissingRawBytes,
    MissingClassMetadata,
    WriterRejected,
    SemanticOnly,
    VersionMismatch
  };

  enum class AssociativeKind {
    Unknown,
    Network,
    Action,
    Dependency,
    GeometryDependency,
    PersistentSubentityManager,
    AlignedDimensionActionBody,
    VertexActionParam,
    OsnapPointRefActionParam
  };

  enum class AssociativeEdgeKind {
    OwnsAction,
    OwnsParameter,
    DependsOn,
    ReadDependency,
    WriteDependency,
    ActionBody,
    EvaluationExpression,
    HistoryNode,
    GeometryReference,
    UnknownHandleReference
  };

  enum class AssociativeEdgeConfidence {
    Unknown,
    ExplicitHandle,
    InferredFromClassLayout
  };

  enum class AssociativePrefixKind {
    AcDbAssocAction,
    AcDbAssocActionParam,
    AcDbAssocDependency,
    AcDbAssocGeomDependency,
    AcDbAssocNetwork,
    AcDbAssocActionBody,
    AcDbEvalExpr,
    AcDbShHistoryNode,
    AcShActionBody,
    AcDbAssocValueDependency,
    AcDbAssocDependencyBody,
    AcDbAssoc2dConstraintGroup,
    AcDbAssocVariable
  };

  enum class AssociativePrefixParseStatus {
    Complete,
    Partial,
    Missing,
    UnsupportedVersion,
    BoundedCountOverflow
  };

  enum class ModelerPayloadKind { Unknown, Sat, Sab };

  enum class ModelerPayloadSection { Unknown, Body, HandleStream, DataStorage };

  enum class ModelerPayloadRangeKind {
    Sat,
    Sab,
    History,
    Wire,
    Silhouette,
    UnknownTail,
    HandleStream
  };

  enum class ModelerPayloadRangeConsistency {
    Unknown,
    Exact,
    Truncated,
    Overrun
  };

  enum class ModelerPayloadRangeConfidence {
    Unknown,
    Marker,
    DeclaredSize,
    Inferred
  };

  enum class RawObjectFamily {
    Unknown,
    Associative,
    EvaluationGraph,
    DynamicBlock,
    ObjectContext
  };

  enum class GraphReplayFamily {
    Unknown,
    DimensionAssociation,
    EvaluationGraph,
    AcDbAssoc,
    DynamicBlock,
    ObjectContext,
    AcShHistory
  };

  enum class AdvancedEntityWriterFamily {
    Unknown,
    Mesh,
    Shape,
    Ole2Frame,
    OleFrame,
    RasterImage,
    Wipeout,
    Underlay,
    MLeader,
    ArcDimension
  };

  enum class AdvancedEntityWriterOdaCoverage { Complete, Partial, Absent };

  enum class TableFallbackRole { GridLine, CellText, Placeholder, Boundary };

  enum class TableContentStorageMode {
    LegacyDirectTable,
    SeparateTableContent,
    EmbeddedTableContent,
    Unsupported
  };

  enum class TableNativeWriterBlocker {
    NoSemanticTableContent,
    MissingFallbackAttachment,
    EditedFallback,
    UnresolvedTableStyle,
    UnresolvedCellStyleMap,
    UnknownSubrecordRange,
    IncompleteSubrecordRange,
    OverrideMask,
    BreakData,
    GeometryTail,
    MergedCell,
    FieldContent,
    BlockContent,
    AttributeContent,
    UnknownCellContent,
    IncompleteValuePayload,
    MissingOwnerHandle,
    UnsupportedTableVersion,
    AmbiguousTableContentStorage,
    AnonymousBlockPolicyUnresolved,
    UnresolvedTextStyle,
    UnresolvedLineType,
    RawReplayInvalidated,
    RawReplayReplaced,
    NonPositiveDimension
  };

  enum class MeshRawRangeStatus { Unknown, Complete, Missing, Incomplete };

  enum class ExternalReferencePathStatus {
    Unknown,
    Empty,
    Relative,
    AbsolutePresent,
    AbsoluteMissing,
    External,
    UnsupportedScheme,
    CaseMismatchCandidate
  };

  enum class ClipBoundaryStatus {
    Unknown,
    NoBoundary,
    Rectangular,
    Polygonal,
    Malformed
  };

  enum class DocumentMappingSource { View, Ucs, Vport };

  enum class VisualMetadataSource { View, Vport, VisualStyle, Light, Sun };

  enum class VisualMetadataSpecCoverage {
    OdaCovered,
    CrossReferenceSourced,
    RawOnly
  };

  struct RawObjectRecord {
    DRW::Version version = DRW::UNKNOWNV;
    int objectType = 0;
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    bool commonHandleDataValidated = false;
    DRW_DwgCommonLinkEvidence commonLinkEvidence =
        DRW_DwgCommonLinkEvidence::Unknown;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    std::uint32_t blockOwnerHandle = 0;
    std::uint32_t bodyBitSize = 0;
    std::uint64_t objectOffset = 0;
    std::uint32_t objectSize = 0;
    bool isEntity = false;
    bool isCustomClass = false;
    RawObjectFamily family = RawObjectFamily::Unknown;
    std::string recordName;
    std::string className;
    // Raw bytes are the validated DWG object body, not the enclosing
    // frame. The writer reconstructs the frame prefix and CRC.
    std::vector<std::uint8_t> rawBytes;
    bool typedPayloadValidated = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
    bool hasDataStorage = false;
    // Preserve the source CLASSES tuple for raw custom-object replay.
    // These fields are file-local metadata and must not be replaced by
    // writer defaults when a document is saved unchanged.
    bool hasClassDefinition = false;
    std::uint16_t classProxyFlag = 0x401;
    std::string classAppName;
    bool classWasProxy = false;
    std::uint16_t classEntityFlagRaw = 0x1F3;
    std::int32_t classDwgVersion = 0;
    std::int32_t classMaintenanceVersion = 0;
    std::int32_t classUnknown1 = 0;
    std::int32_t classUnknown2 = 0;
  };

  // Immutable, bounded table-frame evidence; it does not authorize output.
  struct DwgLayerSourceRecord {
    std::shared_ptr<const DRW_UnsupportedObject> raw;
    std::uint32_t offset = 0;
    std::uint64_t ordinal = 0;
    DRW_DwgFrameOffsetSpace space = DRW_DwgFrameOffsetSpace::Unknown;
  };
  struct DwgHeaderMaterialSourceRecord {
    std::uint32_t target = 0;
    std::uint8_t size = 0;
  };

  // A bounded, read-scoped refusal receipt. Even an eligible receipt is not
  // proof of complete HEADER interpretation or of source/output graph closure.
  struct DwgReadEvidence {
    bool available = false;
    bool readSucceeded = false;
    bool noReadError = false;
    DRW::Version version = DRW::UNKNOWNV;
    bool completeFrames = false;
    bool semanticGaps = false;
    bool incompleteDiagnostics = false;
    bool blockingDiagnostic = false;
    bool eligible() const noexcept {
      return available && readSucceeded && noReadError && version != DRW::UNKNOWNV &&
          completeFrames && !semanticGaps && !incompleteDiagnostics &&
          !blockingDiagnostic;
    }
    bool eligibleFor(DRW::Version sourceVersion) const noexcept {
      return eligible() && version == sourceVersion;
    }
  };

  // Identity-only physical observation. This is neither slot semantics nor
  // authority to publish an output graph.
  struct DwgPhysicalSourceReceipt {
    std::uint16_t schema = 0, kind = 0, version = 0;
    std::uint32_t handle = 0, offset = 0;
    std::uint64_t ordinal = 0;
    std::uint8_t offsetSpace = 0;
    std::uint32_t relatedHandle = 0, relatedOffset = 0;
  };

  struct DwgMaterialTypedDelivery {
    int type = 0;
    std::uint32_t parent = DRW::NoHandle;
    std::string blockName;
  };

  // Bounded typed LINE callback geometry, not a physical DWG frame proof.
  struct DwgPlanarLineSource {
    std::uint32_t handle = DRW::NoHandle;
    std::uint32_t layerHandle = DRW::NoHandle;
    std::uint8_t layerRole = 0;
    std::array<double, 4> coordinates{};
  };

#ifdef LIBDXFRW_HAS_DWG_AC1024_PLANAR_SOURCE
  // Owned copies of borrowed codec views; these are source observations,
  // not proof of exact wire spans or of supported output.
  enum class DwgPlanarBlockNameProfile : std::uint8_t {
    Unmatched, TerminatedSixZeroTail, UnterminatedNoTail
  };
  struct DwgPlanarBlockLinks {
    std::uint32_t parent = 0, block = 0, entity = 0, endBlock = 0, layout = 0;
    bool operator==(const DwgPlanarBlockLinks &other) const noexcept {
      return parent == other.parent && block == other.block && entity == other.entity &&
          endBlock == other.endBlock && layout == other.layout;
    }
  };
  struct DwgPlanarFrame {
    DRW_DwgAc1024PlanarSource::Kind kind;
    std::uint32_t handle, offset;
    std::uint64_t ordinal;
    DRW_DwgFrameOffsetSpace space;
    std::uint32_t bodyBitSize;
    std::vector<std::uint8_t> body;
    DwgPlanarLineSource line;
    bool planarValid = false;
    bool lineExact = false;
    DwgPlanarBlockNameProfile blockNameProfile = DwgPlanarBlockNameProfile::Unmatched;
    std::array<std::uint8_t, 51> classifiedBody{};
    std::string blockName;
    DwgPlanarBlockLinks block, verifiedBlock;
    bool blockObserved = false, blockReachable = false;
  };
  const std::vector<DwgPlanarFrame> &dwgPlanarFrames() const noexcept { return m_dwgPlanarFrames; }
  bool dwgPlanarFramesComplete() const noexcept { return m_dwgPlanarFramesComplete; }
#endif

  enum class DwgSourceGraphStatus { Complete, Refused };

  // Writer-facing proof for a FIELDLIST that was read from DWG. This is
  // intentionally narrower than the diagnostic source graph: an unrelated
  // source family must not decide whether this counted relation is writable.
  enum class DwgFieldListSourceAuthorizationStatus {
    NotDwgSource,
    Authorized,
    OrphanMembership,
    FrameCoverageIncomplete,
    DuplicateSourceFrame,
    InvalidSourceFrame,
    MissingSourceCoverage,
    MismatchedSourceCoverage,
    MissingMembership,
    DuplicateMembership,
    IncompleteMembership,
    InvalidMembership,
    MismatchedMembership,
    MissingFieldEndpoint,
    DuplicateFieldEndpoint,
    InvalidFieldEndpoint
  };

  struct DwgFieldListSourceAuthorization {
    DwgFieldListSourceAuthorizationStatus status =
        DwgFieldListSourceAuthorizationStatus::NotDwgSource;
    //! Ordinals of the members that name no object frame of the file the
    //! list was read from. Only the export-tolerant authorization fills it
    //! (authorizeDwgFieldListSourceForExport); the strict one refuses such a
    //! member as MissingFieldEndpoint.
    std::vector<std::uint32_t> framelessMembers;

    bool isDwgSource() const noexcept {
      return status != DwgFieldListSourceAuthorizationStatus::NotDwgSource;
    }
    bool authorized() const noexcept {
      return status == DwgFieldListSourceAuthorizationStatus::Authorized;
    }
  };

  // Writer-facing proof for an AcDbField object read from DWG. FIELD has a
  // semantic payload in addition to FIELDLIST's counted links, so replacing
  // its raw frame requires an exact immutable payload receipt.
  enum class DwgFieldSourceAuthorizationStatus {
    NotDwgSource,
    Authorized,
    OrphanPayload,
    FrameCoverageIncomplete,
    DuplicateSourceFrame,
    InvalidSourceFrame,
    MissingSourceCoverage,
    MismatchedSourceCoverage,
    MissingPayload,
    DuplicatePayload,
    IncompletePayload,
    InvalidPayload,
    MismatchedPayload
  };

  struct DwgFieldSourceAuthorization {
    DwgFieldSourceAuthorizationStatus status =
        DwgFieldSourceAuthorizationStatus::NotDwgSource;

    bool isDwgSource() const noexcept {
      return status != DwgFieldSourceAuthorizationStatus::NotDwgSource;
    }
    bool authorized() const noexcept {
      return status == DwgFieldSourceAuthorizationStatus::Authorized;
    }
  };

  // Writer-facing proof for a fixed DICTIONARY read from DWG. A dictionary
  // list is an ordered, ownership-bearing relation, so it is authorized
  // independently of the broader diagnostic source graph.
  enum class DwgDictionarySourceAuthorizationStatus {
    NotDwgSource,
    Authorized,
    OrphanMembership,
    FrameCoverageIncomplete,
    DuplicateSourceFrame,
    InvalidSourceFrame,
    MissingSourceCoverage,
    MismatchedSourceCoverage,
    MissingMembership,
    DuplicateMembership,
    IncompleteMembership,
    InvalidMembership,
    MismatchedMembership
  };

  struct DwgDictionarySourceAuthorization {
    DwgDictionarySourceAuthorizationStatus status =
        DwgDictionarySourceAuthorizationStatus::NotDwgSource;

    bool isDwgSource() const noexcept {
      return status != DwgDictionarySourceAuthorizationStatus::NotDwgSource;
    }
    bool authorized() const noexcept {
      return status == DwgDictionarySourceAuthorizationStatus::Authorized;
    }
  };

  // Writer-facing proof for an AcDbDictionaryWithDefault object read from
  // DWG. Its inherited entries and required default pointer must agree with
  // one source receipt before the raw custom frame may be replaced.
  enum class DwgDictionaryWithDefaultSourceAuthorizationStatus {
    NotDwgSource,
    Authorized,
    OrphanMembership,
    FrameCoverageIncomplete,
    DuplicateSourceFrame,
    InvalidSourceFrame,
    MissingSourceCoverage,
    MismatchedSourceCoverage,
    MissingMembership,
    DuplicateMembership,
    IncompleteMembership,
    InvalidMembership,
    MismatchedMembership
  };

  struct DwgDictionaryWithDefaultSourceAuthorization {
    DwgDictionaryWithDefaultSourceAuthorizationStatus status =
        DwgDictionaryWithDefaultSourceAuthorizationStatus::NotDwgSource;

    bool isDwgSource() const noexcept {
      return status !=
             DwgDictionaryWithDefaultSourceAuthorizationStatus::NotDwgSource;
    }
    bool authorized() const noexcept {
      return status ==
             DwgDictionaryWithDefaultSourceAuthorizationStatus::Authorized;
    }
  };

  enum class DwgSourceGraphRefusal {
    None,
    FrameCoverageIncomplete,
    FramePublicationConflict,
    InvalidFrameHandle,
    DuplicateFrameHandle,
    DuplicateFrameOrdinal,
    MissingFramePublication,
    ExtraFramePublication,
    MismatchedFramePublication,
    MissingDictionaryMembership,
    ExtraDictionaryMembership,
    MismatchedDictionaryMembership,
    IncompleteDictionaryMembership,
    InvalidDictionaryMembership,
    DuplicateDictionaryKey,
    DuplicateDictionaryMember,
    MissingGroupMembership,
    ExtraGroupMembership,
    MismatchedGroupMembership,
    IncompleteGroupMembership,
    InvalidGroupMembership,
    DuplicateGroupMembership,
    MissingSortEntsMembership,
    ExtraSortEntsMembership,
    MismatchedSortEntsMembership,
    IncompleteSortEntsMembership,
    InvalidSortEntsMembership,
    DuplicateSortEntsMembership,
    MissingFieldListMembership,
    ExtraFieldListMembership,
    MismatchedFieldListMembership,
    IncompleteFieldListMembership,
    InvalidFieldListMembership,
    DuplicateFieldListMembership,
    MissingTypedReference,
    ExtraTypedReference,
    MismatchedTypedReference,
    IncompleteTypedReference,
    InvalidTypedReference,
    DuplicateTypedReference,
    MissingBlockReachability,
    ExtraBlockReachability,
    MismatchedBlockReachability,
    IncompleteBlockReachability,
    InvalidBlockReachability,
    DuplicateBlockReachability,
    InconsistentCommonLinkEvidence,
    ClassCoverageIncomplete,
    MissingCustomClassOrdinal,
    InvalidCustomClassOrdinal,
    UnpublishedClass,
    CustomClassMismatch,
    UnknownCommonLinks,
    InvalidValidatedAbsentLinks,
    ReactorCountMismatch,
    InvalidControlReceipt,
    MissingLinkEndpoint,
    DuplicateLink,
    HierarchyCycle,
    AllocationFailure
  };

  enum class DwgSourceGraphNodeKind { Frame, Class };

  enum class DwgSourceGraphEdgeKind {
    Owner,
    Reactor,
    ExtensionDictionary,
    DictionaryMember,
    GroupMember,
    SortEntsBlockOwner,
    SortEntsEntity,
    SortEntsSortKey,
    FieldListMember,
    TypedReference,
    BlockReachability,
    ControlChild,
    ClassUse
  };

  struct DwgSourceGraphSource {
    std::uint32_t handle = DRW::NoHandle;
    std::uint32_t offset = 0;
    std::uint64_t mapOrdinal = 0;
    DRW_DwgFrameOffsetSpace offsetSpace = DRW_DwgFrameOffsetSpace::Unknown;
  };

  struct DwgSourceGraphNode {
    DwgSourceGraphNodeKind kind = DwgSourceGraphNodeKind::Frame;
    DwgSourceGraphSource source;
    std::uint64_t classStreamOrdinal = 0;
    bool hasClassStreamOrdinal = false;
    std::uint16_t classNumber = 0;
    int encodedType = 0;
    int resolvedType = 0;
    bool isEntity = false;
    bool isCustomClass = false;
    DRW_DwgCommonLinkEvidence commonLinkEvidence =
        DRW_DwgCommonLinkEvidence::Unknown;
    std::string recordName;
    std::string className;
  };

  struct DwgSourceGraphEdge {
    std::size_t sourceNode = 0;
    std::size_t targetNode = 0;
    DwgSourceGraphEdgeKind kind = DwgSourceGraphEdgeKind::Owner;
    DRW_DwgTypedReferenceField typedReferenceField =
        DRW_DwgTypedReferenceField::Unknown;
    std::uint32_t membershipOrdinal = 0;
  };

  struct DwgSourceGraphResult {
    DwgSourceGraphStatus status = DwgSourceGraphStatus::Refused;
    DwgSourceGraphRefusal refusal = DwgSourceGraphRefusal::None;
    std::optional<DwgSourceGraphSource> source;
    std::optional<std::uint64_t> classStreamOrdinal;
    std::vector<DwgSourceGraphNode> nodes;
    std::vector<DwgSourceGraphEdge> edges;

    bool complete() const {
      return status == DwgSourceGraphStatus::Complete &&
             refusal == DwgSourceGraphRefusal::None;
    }
  };

  struct RawDwgSectionRecord {
    std::string name;
    DRW::Version version = DRW::UNKNOWNV;
    std::vector<std::uint8_t> data;
    std::uint64_t encoding = 4;
    std::uint64_t encrypted = 0;
    std::uint64_t maxSize = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DataStorageRecord {
    std::string name;
    DRW::Version version = DRW::UNKNOWNV;
    std::uint32_t segmentIndexEntryCount = 0;
    std::int32_t dataIndexSegmentIndex = -1;
    std::uint32_t fileSize = 0;
    std::size_t sectionByteLength = 0;
    size_t segmentCount = 0;
    size_t dataIndexEntryCount = 0;
    size_t recordCount = 0;
    size_t diagnosticCount = 0;
    size_t orphanRecordCount = 0;
    bool payloadsRetained = false;
    bool parseFailed = false;
    bool structurallyValid = true;
    bool replayAllowed = true;
    //! Stable handle list for tests/oracles (not full payload).
    std::vector<std::uint64_t> recordHandles;
    DRW_DataStorageSection full;
  };

  struct RawObjectFamilyCounts {
    size_t unknown = 0;
    size_t associative = 0;
    size_t evaluationGraph = 0;
    size_t dynamicBlock = 0;
    size_t objectContext = 0;

    size_t total() const {
      return unknown + associative + evaluationGraph + dynamicBlock +
             objectContext;
    }
  };

  struct GraphReplayFamilyCounts {
    size_t unknown = 0;
    size_t dimensionAssociation = 0;
    size_t evaluationGraph = 0;
    size_t acDbAssoc = 0;
    size_t dynamicBlock = 0;
    size_t objectContext = 0;
    size_t acShHistory = 0;

    size_t total() const {
      return unknown + dimensionAssociation + evaluationGraph + acDbAssoc +
             dynamicBlock + objectContext + acShHistory;
    }
  };

  struct GraphReplayPolicyCounts {
    GraphReplayFamilyCounts preserved;
    GraphReplayFamilyCounts suppressed;
    size_t invalidated = 0;
    size_t replaced = 0;
    size_t entityReplayUnsupported = 0;
    size_t missingRawBytes = 0;
    size_t missingClassMetadata = 0;
    size_t semanticOnlyAssociative = 0;
    size_t semanticOnlyAcSh = 0;
    size_t editedEntity = 0;
    size_t missingTarget = 0;
    size_t unsupportedEvaluator = 0;
    size_t parserPartial = 0;
    size_t fallbackGeometryEdited = 0;
    size_t nativeReplacement = 0;
    size_t cyclePathInvalidated = 0;
    size_t ownerDeleted = 0;

    size_t totalSemanticOnly() const {
      return semanticOnlyAssociative + semanticOnlyAcSh;
    }

    size_t totalReasons() const {
      return editedEntity + missingTarget + unsupportedEvaluator +
             parserPartial + fallbackGeometryEdited + nativeReplacement +
             cyclePathInvalidated + ownerDeleted;
    }
  };

  struct AdvancedEntityWriterReadiness {
    AdvancedEntityWriterFamily family = AdvancedEntityWriterFamily::Unknown;
    AdvancedEntityWriterOdaCoverage odaCoverage =
        AdvancedEntityWriterOdaCoverage::Absent;
    std::uint32_t handle = 0;
    std::string recordName;
    std::string className;
    bool nativeWriterAvailable = false;
    bool rawReplayAvailable = false;
    bool fallbackAvailable = false;
    bool editedFallbackInvalidated = false;
    bool missingRequiredMetadata = false;
    bool missingPayloadBytes = false;
    bool unsupportedAdvancedContent = false;
  };

  struct AdvancedEntityWriterBlockerCounts {
    size_t recordCount = 0;
    size_t mesh = 0;
    size_t shape = 0;
    size_t ole2Frame = 0;
    size_t oleFrame = 0;
    size_t rasterImage = 0;
    size_t wipeout = 0;
    size_t underlay = 0;
    size_t mleader = 0;
    size_t arcDimension = 0;
    size_t unknown = 0;
    size_t nativeWriterAvailable = 0;
    size_t rawReplayAvailable = 0;
    size_t fallbackAvailable = 0;
    size_t editedFallbackInvalidated = 0;
    size_t missingRequiredMetadata = 0;
    size_t missingPayloadBytes = 0;
    size_t unsupportedAdvancedContent = 0;
    size_t odaComplete = 0;
    size_t odaPartial = 0;
    size_t odaAbsent = 0;

    size_t totalBlockers() const {
      return editedFallbackInvalidated + missingRequiredMetadata +
             missingPayloadBytes + unsupportedAdvancedContent;
    }
  };

  struct MeshRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    bool isSubDMesh = false;
    int schemaVersion = 0;
    int classVersion = 0;
    int subdivisionLevel = 0;
    int vertexCount = 0;
    int faceCount = 0;
    int edgeCount = 0;
    int creaseCount = 0;
    int smoothM = 0;
    int smoothN = 0;
    int curveType = 0;
    int flags = 0;
    size_t preservedVertexCount = 0;
    bool hasCreaseData = false;
    bool fallbackPreviewGenerated = false;
    bool fallbackInvalidated = false;
    MeshRawRangeStatus rawRangeStatus = MeshRawRangeStatus::Unknown;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MeshSidecarRecord {
    std::uint32_t sourceHandle = 0;
    unsigned long long fallbackEntityId = 0;
    std::string meshId;
    std::string role;
    int elementIndex = -1;
    int elementCount = 0;
    int roleIndex = -1;
    int flags = 0;
    int mCount = 0;
    int nCount = 0;
    int smoothM = 0;
    int smoothN = 0;
    int curveType = 0;
    size_t sourceVertexCount = 0;
    bool anchor = false;
    bool editedFallback = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MeshWriterBlockerCounts {
    size_t meshCount = 0;
    size_t sidecarCount = 0;
    size_t completeRawRange = 0;
    size_t missingRawRange = 0;
    size_t incompleteRawRange = 0;
    size_t missingCreaseData = 0;
    size_t unsupportedSubdivisionData = 0;
    size_t fallbackOnlyPreview = 0;
    size_t editedFallback = 0;
    size_t missingOwnerOrClassHandle = 0;
    size_t malformedCountRelationships = 0;
    size_t invalidated = 0;
    size_t replaced = 0;

    size_t totalBlockers() const {
      return missingCreaseData + unsupportedSubdivisionData +
             fallbackOnlyPreview + editedFallback + missingOwnerOrClassHandle +
             malformedCountRelationships + invalidated + replaced;
    }
  };

  struct ExternalReferencePathDiagnostic {
    std::string path;
    ExternalReferencePathStatus status = ExternalReferencePathStatus::Unknown;
    bool caseMismatchCandidate = false;
  };

  struct RasterImageRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    bool isWipeout = false;
    std::uint32_t definitionHandle = 0;
    DRW_Coord basePoint;
    DRW_Coord uVector;
    DRW_Coord vVector;
    double sizeU = 0.0;
    double sizeV = 0.0;
    int classVersion = 0;
    int displayProps = 0;
    int clip = 0;
    int brightness = 50;
    int contrast = 50;
    int fade = 0;
    bool clipMode = false;
    size_t clipVertexCount = 0;
    int clipBoundaryType = 0;
    std::vector<DRW_Coord> clipPath;
    ClipBoundaryStatus clipStatus = ClipBoundaryStatus::Unknown;
    bool invertedClip = false;
    bool frameVisible = true;
    bool hasDefinitionHandle = false;
    std::uint32_t reactorHandle = 0;
    bool hasReactorHandle = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ImageDefinitionRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string path;
    int classVersion = 0;
    double imageSizeU = 0.0;
    double imageSizeV = 0.0;
    double pixelSizeU = 0.0;
    double pixelSizeV = 0.0;
    int loaded = 0;
    int resolution = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> commonReactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ExternalReferencePathDiagnostic pathDiagnostic;
    bool hasReactorHandle = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct UnderlayRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t definitionHandle = 0;
    int kind = 0;
    DRW_Coord position;
    DRW_Coord scale;
    double rotation = 0.0;
    std::uint8_t flags = 0;
    std::uint8_t contrast = 0;
    std::uint8_t fade = 0;
    size_t clipVertexCount = 0;
    ClipBoundaryStatus clipStatus = ClipBoundaryStatus::Unknown;
    bool frameVisible = true;
    bool fallbackPreviewGenerated = false;
    bool fallbackInvalidated = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct UnderlayDefinitionRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int kind = 0;
    std::string path;
    std::string sheetName;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ExternalReferencePathDiagnostic pathDiagnostic;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct PointCloudDefinitionRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int kind = 0;
    std::int32_t classVersion = 0;
    std::string sourceFilename;
    bool isLoaded = false;
    std::uint64_t pointCount = 0;
    DRW_Coord extentsMin;
    DRW_Coord extentsMax;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct NavisworksModelDefinitionRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t flags = 0;
    std::string path;
    bool status = false;
    DRW_Coord minExtent;
    DRW_Coord maxExtent;
    bool hostDrawingVisibility = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct NavisworksModelRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint16_t flags = 0;
    std::uint32_t definitionHandle = 0;
    std::array<double, 16> transform{};
    double unitFactor = 1.0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct PointCloudColorMapRampRecord {
    std::int32_t classVersion = 0;
    std::uint32_t declaredColorCount = 0;
    std::vector<std::string> colorSchemes;
  };

  struct PointCloudColorMapRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t classVersion = 0;
    std::string defaultIntensityColorScheme;
    std::string defaultElevationColorScheme;
    std::string defaultClassificationColorScheme;
    std::uint32_t declaredColorRampCount = 0;
    std::vector<PointCloudColorMapRampRecord> colorRamps;
    std::uint32_t declaredClassificationColorRampCount = 0;
    std::vector<PointCloudColorMapRampRecord> classificationColorRamps;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct RasterVariablesRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int classVersion = 0;
    int imageFrame = 0;
    int imageQuality = 0;
    int units = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ExternalReferenceCounts {
    size_t imageEntities = 0;
    size_t wipeouts = 0;
    size_t imageDefinitions = 0;
    size_t underlays = 0;
    size_t underlayDefinitions = 0;
    size_t rasterVariables = 0;
    size_t emptyPaths = 0;
    size_t relativePaths = 0;
    size_t absoluteMissingPaths = 0;
    size_t externalPaths = 0;
    size_t unsupportedSchemes = 0;
    size_t caseMismatchCandidates = 0;
    size_t missingDefinitionHandles = 0;
    size_t definitionsWithoutEntities = 0;
    size_t noBoundaryClips = 0;
    size_t rectangularClips = 0;
    size_t polygonalClips = 0;
    size_t malformedClips = 0;
    size_t invertedClips = 0;
    size_t hiddenFrames = 0;

    size_t totalPathIssues() const {
      return emptyPaths + absoluteMissingPaths + unsupportedSchemes +
             caseMismatchCandidates;
    }
  };

  struct ShapeRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t shapeFileHandle = 0;
    std::uint16_t shapeIndex = 0;
    std::string styleName; // DXF glyph name; DWG STYLE names are not glyph names.
    std::string sourceDirectory;
    std::string ownerBlockName;
    std::string layer = "0";
    std::string lineType = "BYLAYER";
    int color = DRW::ColorByLayer;
    int color24 = -1;
    DRW_LW_Conv::lineWidth lineWeight = DRW_LW_Conv::widthByLayer;
    DRW::Space space = DRW::ModelSpace;
    bool visible = true;
    double lineTypeScale = 1.0;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    DRW_Coord insertionPoint;
    DRW_Coord extrusion;
    double scale = 1.0;
    double rotation = 0.0;
    double oblique = 0.0;
    double widthFactor = 1.0;
    double thickness = 0.0;
    size_t rawByteCount = 0;
    MeshRawRangeStatus rawRangeStatus = MeshRawRangeStatus::Unknown;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct Ole2FrameRecord {
    bool unsafeDxfPlacement = false; // Observed block/paper or unresolved callback scope.
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint16_t flags = 0;
    std::uint16_t mode = 0;
    std::uint32_t declaredPayloadLength = 0;
    std::uint32_t payloadByteCount = 0;
    std::uint64_t payloadStartBit = 0;
    bool payloadPresent = false;
    bool payloadTruncated = false;
    bool payloadTooLarge = false;
    bool hasR2000TrailingByte = false;
    std::uint8_t r2000TrailingByte = 0;
    std::uint8_t lockAspect = 3;
    size_t rawByteCount = 0;
    bool previewFrameAvailable = false;
    bool previewFrameInvalidated = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
    std::uint16_t oleVersion = 2;           // DXF 70
    std::string oleClient = "OLE";          // DXF 3
    DRW_Coord pt1;                          // DXF 10/20/30 upper-left
    DRW_Coord pt2;                          // DXF 11/21/31 lower-right
    std::vector<std::uint8_t> payloadBytes; // opaque OLE payload (DXF 310)
  };

  struct OleFrameRecord {
    bool unsafeDxfPlacement = false; // Observed block/paper or unresolved callback scope.
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint16_t flags = 0;
    std::uint16_t mode = 0;
    std::uint32_t declaredPayloadLength = 0;
    std::uint32_t payloadByteCount = 0;
    bool payloadPresent = false;
    bool payloadTruncated = false;
    bool payloadTooLarge = false;
    size_t rawByteCount = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
    std::vector<std::uint8_t> payloadBytes;
  };

  struct ShapeOleWriterBlockerCounts {
    size_t shapeCount = 0;
    size_t ole2FrameCount = 0;
    size_t missingStyleHandle = 0;
    size_t unresolvedShapeStyle = 0;
    size_t missingOlePayload = 0;
    size_t truncatedOlePayload = 0;
    size_t oversizedOlePayload = 0;
    size_t editedPreviewFrame = 0;
    size_t unsupportedOlePayloadRegeneration = 0;
    size_t missingRawRange = 0;
    size_t incompleteRawRange = 0;
    size_t invalidated = 0;
    size_t replaced = 0;

    size_t totalBlockers() const {
      return missingStyleHandle + unresolvedShapeStyle + missingOlePayload +
             truncatedOlePayload + oversizedOlePayload + editedPreviewFrame +
             unsupportedOlePayloadRegeneration + missingRawRange +
             incompleteRawRange + invalidated + replaced;
    }
  };

  struct ViewRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    DRW_Coord size;
    DRW_Coord center;
    DRW_Coord viewDirectionFromTarget;
    DRW_Coord targetPoint;
    double lensLen = 0.0;
    double frontClippingPlaneOffset = 0.0;
    double backClippingPlaneOffset = 0.0;
    double twistAngle = 0.0;
    int viewMode = 0;
    unsigned int renderMode = 0;
    bool hasUcs = false;
    bool cameraPlottable = false;
    DRW_Coord ucsOrigin;
    DRW_Coord ucsXAxis;
    DRW_Coord ucsYAxis;
    int ucsOrthoType = 0;
    double ucsElevation = 0.0;
    std::uint32_t namedUcsHandle = 0;
    std::uint32_t baseUcsHandle = 0;
    std::uint32_t backgroundHandle = 0;
    std::uint32_t visualStyleHandle = 0;
    std::uint32_t sunHandle = 0;
    std::uint32_t liveSectionHandle = 0;
    bool hasUcsHandleRefs = false;
    bool hasVisualHandleRefs = false;
    bool sunResolved = false;
    bool useDefaultLights = true;
    std::uint8_t defaultLightingType = 1;
    double brightness = 0.0;
    double contrast = 0.0;
    std::uint32_t ambientColor = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct UcsRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    DRW_Coord origin;
    DRW_Coord xAxisDirection;
    DRW_Coord yAxisDirection;
    DRW_Coord orthoOrigin;
    double elevation = 0.0;
    int orthoType = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VportRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    DRW_Coord center;
    DRW_Coord viewTarget;
    DRW_Coord viewDirection;
    double height = 0.0;
    double ratio = 0.0;
    int viewMode = 0;
    int grid = 0;
    int snap = 0;
    int gridBehavior = 0;
    std::uint32_t backgroundHandle = 0;
    std::uint32_t visualStyleHandle = 0;
    std::uint32_t sunHandle = 0;
    std::uint32_t namedUcsHandle = 0;
    std::uint32_t baseUcsHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    bool imported = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ViewportEntityHeaderRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    int flags = 0;
    bool isOn = false;
    std::uint32_t xrefBlockHandle = 0;
    std::uint32_t viewportEntityHandle = 0;
    std::uint32_t previousViewportEntityHeaderHandle = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VxControlRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::uint32_t classVersion = 0;
    std::uint32_t flags = 0;
    std::vector<std::uint32_t> recordHandles;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VxTableRecordRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::string name;
    std::uint32_t classVersion = 0;
    std::uint32_t flags = 0;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DocumentMappingRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t sourceHandle = 0;
    DocumentMappingSource sourceType = DocumentMappingSource::View;
    std::string sourceName;
    std::string documentItemName;
    int documentItemIndex = -1;
    std::uint32_t ownerHandle = 0;
    std::uint32_t layoutHandle = 0;
    std::uint32_t associatedUcsHandle = 0;
    std::uint32_t baseUcsHandle = 0;
    std::uint32_t namedUcsHandle = 0;
    std::uint32_t plotViewHandle = 0;
    std::uint32_t backgroundHandle = 0;
    std::uint32_t visualStyleHandle = 0;
    std::uint32_t sunHandle = 0;
    std::uint32_t liveSectionHandle = 0;
    std::uint32_t viewportHeaderHandle = 0;
    std::uint32_t layoutBlockRecordHandle = 0;
    size_t unresolvedReferenceCount = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;

    bool isMappedToDocumentItem() const { return documentItemIndex >= 0; }
  };

  struct DocumentMappingCounts {
    size_t viewMappings = 0;
    size_t ucsMappings = 0;
    size_t vportMappings = 0;
    size_t mappedDocumentItems = 0;
    size_t unresolvedReferences = 0;
    size_t invalidated = 0;
    size_t replaced = 0;
  };

  struct VisualStyleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::string name;
    std::string description;
    std::int32_t type =
        0; // mirrors DRW_VisualStyle::type widening BS->BL (P3.3)
    DRW_VisualStyleBody body;
    bool bodyDecoded = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VisualMetadataSummaryRecord {
    VisualMetadataSource sourceType = VisualMetadataSource::View;
    VisualMetadataSpecCoverage specCoverage =
        VisualMetadataSpecCoverage::OdaCovered;
    std::string displayName;
    std::uint32_t handle = 0;
    std::uint32_t ownerHandle = 0;
    std::uint32_t layoutHandle = 0;
    std::uint32_t lightOrSunType = 0;
    bool lightOrSunEnabled = false;
    double intensity = 0.0;
    std::uint32_t color = 0;
    std::int32_t julianDay = 0;
    std::int32_t milliseconds = 0;
    bool daylightSavings = false;
    std::uint32_t referencedSunHandle = 0;
    std::uint32_t referencedVisualStyleHandle = 0;
    std::uint32_t referencedBackgroundHandle = 0;
    std::uint32_t referencedLiveSectionHandle = 0;
    size_t unresolvedReferenceCount = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VisualMetadataSummaryCounts {
    size_t view = 0;
    size_t vport = 0;
    size_t visualStyle = 0;
    size_t light = 0;
    size_t sun = 0;
    size_t odaCovered = 0;
    size_t crossReferenceSourced = 0;
    size_t rawOnly = 0;
    size_t invalidated = 0;
    size_t replaced = 0;
    size_t unresolvedReferences = 0;
    size_t ownerMapped = 0;
    size_t layoutMapped = 0;
  };

  struct VisualMetadataReplayEligibility {
    VisualMetadataSource sourceType = VisualMetadataSource::View;
    std::uint32_t handle = 0;
    bool hasSemanticRecord = false;
    bool hasRawPayload = false;
    bool rawReplayable = false;
    bool nativeWriterAvailable = false;
    bool unsupportedNativeWriter = false;
    ReplayBlocker rawBlocker = ReplayBlocker::SemanticOnly;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct VisualMetadataWriterBlockerCounts {
    size_t recordCount = 0;
    size_t rawPayloads = 0;
    size_t replayableRawPayloads = 0;
    size_t suppressedRawPayloads = 0;
    size_t unresolvedUcs = 0;
    size_t unresolvedBaseUcs = 0;
    size_t unresolvedVisualStyle = 0;
    size_t unresolvedSun = 0;
    size_t unresolvedBackground = 0;
    size_t unresolvedLiveSection = 0;
    size_t missingOwnerOrLayout = 0;
    size_t invalidatedRawPayload = 0;
    size_t replacedNativeUnavailablePayload = 0;
    size_t unsupportedVisualStyleWriter = 0;

    size_t totalBlockers() const {
      return unresolvedUcs + unresolvedBaseUcs + unresolvedVisualStyle +
             unresolvedSun + unresolvedBackground + unresolvedLiveSection +
             missingOwnerOrLayout + invalidatedRawPayload +
             replacedNativeUnavailablePayload + unsupportedVisualStyleWriter;
    }
  };

  struct LightRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t classVersion = 0;
    std::string name;
    std::uint32_t type = 0;
    bool status = false;
    std::uint32_t color = 0;
    bool plotGlyph = false;
    double intensity = 0.0;
    DRW_Coord position;
    DRW_Coord target;
    std::uint32_t attenuationType = 0;
    bool useAttenuationLimits = false;
    double attenuationStartLimit = 0.0;
    double attenuationEndLimit = 0.0;
    double hotspotAngle = 0.0;
    double falloffAngle = 0.0;
    bool castShadows = false;
    std::uint32_t shadowType = 0;
    std::uint16_t shadowMapSize = 0;
    std::uint8_t shadowMapSoftness = 0;
    bool hasPhotometricData = false;
    bool hasWebFile = false;
    std::string webFile;
    std::uint16_t physicalIntensityMethod = 0;
    double physicalIntensity = 0.0;
    double illuminanceDistance = 0.0;
    std::uint16_t lampColorType = 0;
    double lampColorTemperature = 0.0;
    std::uint16_t lampColorPreset = 0;
    DRW_Coord webRotation{1.0, 0.0, 0.0};
    std::uint16_t extendedLightShape = 0;
    double extendedLightLength = 0.0;
    double extendedLightWidth = 0.0;
    double extendedLightRadius = 0.0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct CameraRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t viewHandle = 0;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct LightListEntryRecord {
    std::uint32_t handle = 0;
    std::string name;
  };

  struct LightListRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t classVersion = 0;
    std::uint32_t lightCount = 0;
    std::vector<LightListEntryRecord> lights;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct LayerFilterRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t nameCount = 0;
    std::vector<std::string> names;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DataLinkCustomDataRecord {
    std::uint32_t targetHandle = 0;
    std::string text;
  };

  struct DataLinkRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string dataAdapter;
    std::string description;
    std::string tooltip;
    std::string connectionString;
    std::int32_t option = 0;
    std::int32_t updateOption = 0;
    std::int32_t value92 = 0;
    std::int16_t year = 0;
    std::int16_t month = 0;
    std::int16_t day = 0;
    std::int16_t hour = 0;
    std::int16_t minute = 0;
    std::int16_t seconds = 0;
    std::int16_t milliseconds = 0;
    std::int16_t pathOption = 0;
    std::int32_t value93 = 0;
    std::string updateStatus;
    std::int32_t customDataCount = 0;
    std::vector<DataLinkCustomDataRecord> customData;
    std::uint32_t hardOwnerHandle = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct GeoMapImageRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::int32_t classVersion = 0;
    DRW_Coord insertionPoint;
    DRW_Coord imageSize;
    std::uint16_t displayProps = 0;
    bool clipping = false;
    std::uint8_t brightness = 0;
    std::uint8_t contrast = 0;
    std::uint8_t fade = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct GeoPositionMarkerRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t classVersion = 0;
    DRW_Coord position;
    double radius = 0.0;
    std::string notes;
    double landingGap = 0.0;
    bool mtextVisible = false;
    std::uint8_t textAlignment = 0;
    bool enableFrameText = false;
    std::shared_ptr<const DRW_MText> embeddedMText;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SectionObjectRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t state = 0;
    std::uint32_t flags = 0;
    std::string name;
    DRW_Coord vertDir;
    double topHeight = 0.0;
    double bottomHeight = 0.0;
    std::uint16_t indicatorAlpha = 0;
    std::uint32_t indicatorColor = 0;
    std::vector<DRW_Coord> verts;
    std::vector<DRW_Coord> blVerts;
    std::uint32_t sectionSettingsHandle = 0;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct TvDevicePropertiesRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::int32_t flags = 0;
    std::int32_t maxRegenThreads = 0;
    std::int32_t useLutPalette = 0;
    std::uint64_t alternateHighlight = 0;
    std::uint64_t alternateHighlightColor = 0;
    std::uint64_t geometryShaderUsage = 0;
    std::int32_t blendingMode = 0;
    double antialiasingLevel = 0.0;
    double valueBd2 = 0.0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SunRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::uint32_t classVersion = 0;
    bool isOn = false;
    std::uint32_t color = 0;
    double intensity = 0.0;
    bool hasShadow = false;
    std::int32_t julianDay = 0;
    std::int32_t milliseconds = 0;
    bool isDaylightSavings = false;
    std::uint32_t shadowType = 0;
    std::uint16_t shadowMapSize = 0;
    std::uint8_t shadowSoftness = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct BackgroundRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    DRW_Background::Kind kind = DRW_Background::Solid;
    std::int32_t classVersion = 0;
    int solidColor = 0;
    int colorTop = 0;
    int colorMiddle = 0;
    int colorBottom = 0;
    double horizon = 0.0;
    double height = 0.0;
    double rotation = 0.0;
    int colorSkyZenith = 0;
    int colorSkyHorizon = 0;
    int colorUndergroundHorizon = 0;
    int colorUndergroundAzimuth = 0;
    int colorNear = 0;
    int colorFar = 0;
    std::string fileName;
    bool fitToScreen = false;
    bool maintainAspect = false;
    bool useTiling = false;
    DRW_Coord offset;
    DRW_Coord scale{1.0, 1.0, 0.0};
    std::string iblName;
    bool enabled = false;
    bool displayImage = false;
    std::uint32_t secondaryBackgroundHandle = 0;
    std::uint32_t sunHandle = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MaterialRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    std::string description;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    // Bounded, immutable source state for the first three default materials.
    // Semantic completeness and source/output checks remain separate gates.
    std::shared_ptr<const DRW_Material> dwgMaterialSnapshot;
    // A partial DXF MATERIAL must never be reconstructed as a complete typed
    // record when its raw carrier is unavailable or targets another version.
    bool requiresRawDxfReplay = false;
    // Optional immutable source copy for a bounded raw-only DXF profile.
    // Absence or a conflict never authorizes replay.
    std::shared_ptr<const DRW_RawDxfObject> rawDxfSource;
    bool rawDxfSourceConflict = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct RenderSettingsRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    DRW_RenderSettings::Kind kind = DRW_RenderSettings::Settings;
    std::int32_t classVersion = 0;
    std::string name;
    std::vector<std::int32_t> longs;
    std::vector<std::string> strings;
    std::vector<bool> bools;
    std::vector<std::int32_t> shorts;
    std::vector<std::int32_t> bytes;
    std::vector<double> doubles;
    bool fogEnabled = false;
    bool fogBackgroundEnabled = false;
    bool backfacesEnabled = false;
    bool environmentImageEnabled = false;
    std::string environmentImageFilename;
    std::string description;
    std::int32_t displayIndex = 0;
    bool hasPredefined = false;
    bool hasPredefinedPresent = false;
    int fogColorR = 0;
    int fogColorG = 0;
    int fogColorB = 0;
    double fogDensityNear = 0.0;
    double fogDensityFar = 0.0;
    double fogDistanceNear = 0.0;
    double fogDistanceFar = 0.0;
    std::int32_t procedure = 0;
    std::int32_t destination = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SunStudyRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t classVersion = 0;
    std::string setupName;
    std::string description;
    std::string sheetSetName;
    std::string sheetSubsetName;
    std::int32_t outputType = 0;
    bool useSubset = false;
    bool selectDatesFromCalendar = false;
    bool selectRangeOfDates = false;
    bool lockViewports = false;
    bool labelViewports = false;
    std::int32_t startTime = 0;
    std::int32_t endTime = 0;
    std::int32_t interval = 0;
    std::int32_t shadePlotType = 0;
    std::int32_t viewportCount = 0;
    std::int32_t rowCount = 0;
    std::int32_t columnCount = 0;
    double spacing = 0.0;
    std::vector<DRW_SunStudyDate> dates;
    std::vector<bool> hours;
    std::uint32_t pageSetupWizardHandle = 0;
    std::uint32_t viewHandle = 0;
    std::uint32_t visualStyleHandle = 0;
    std::uint32_t textStyleHandle = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MotionPathRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t classVersion = 0;
    std::uint32_t cameraPathHandle = 0;
    std::uint32_t targetPathHandle = 0;
    std::uint32_t viewTableHandle = 0;
    std::int32_t frames = 0;
    std::int32_t frameRate = 0;
    bool cornerDeceleration = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct CurvePathRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t classVersion = 0;
    std::uint32_t entityHandle = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct PointPathRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::int32_t classVersion = 0;
    DRW_Coord point;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ObjectPtrRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct PartialViewingIndexRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::uint32_t entryCount = 0;
    bool hasEntries = false;
    std::vector<DRW_PartialViewingIndexEntry> entries;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DbColorRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::string name;
    int rgb = -1;
    std::uint16_t colorIndex = 0;
    std::uint8_t colorMethod = 0;
    std::string bookName;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DimensionAssociationRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::uint32_t dimensionHandle = 0;
    std::uint32_t associativityFlags = 0;
    bool isTransSpace = false;
    std::uint8_t rotatedDimensionType = 0;
    std::vector<DRW_DimensionAssociationOsnapRef> osnapRefs;
    bool hasUnrepresentableDetail = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct EvaluationGraphRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::int32_t value96 = 0;
    std::int32_t value97 = 0;
    std::vector<DRW_EvaluationGraphNode> nodes;
    std::vector<DRW_EvaluationGraphEdge> edges;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct BlockRepresentationRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::uint16_t flag = 0;
    std::uint32_t blockHandle = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SectionRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint8_t xDictFlag = 0;
    std::int32_t numReactors = 0;
    bool hasDsData = false;
    std::vector<std::uint8_t> rawData;
    std::uint32_t rawDataBitSize = 0;
    DRW::Version rawDataVersion = DRW::UNKNOWNV;
    bool rawDataValid = false;
    DRW_Section::Kind kind = DRW_Section::Manager;
    bool isLive = false;
    std::int32_t sectionCount = 0;
    std::vector<std::uint32_t> sectionHandles;
    std::int32_t classVersion = 0;
    std::int32_t sectionType = 0;
    std::int32_t generationOptions = 0;
    std::int32_t currentType = 0;
    std::int32_t typeCount = 0;
    std::vector<DRW_SectionTypeSettings> types;
    std::uint32_t sourceHandle = 0;
    std::uint32_t destinationBlockHandle = 0;
    std::uint32_t destinationFileHandle = 0;
    std::string destinationFile;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ModelerPayloadRangeRecord {
    ModelerPayloadRangeKind kind = ModelerPayloadRangeKind::UnknownTail;
    ModelerPayloadSection section = ModelerPayloadSection::Unknown;
    size_t offset = 0;
    size_t length = 0;
    size_t declaredByteSize = 0;
    ModelerPayloadRangeConsistency consistency =
        ModelerPayloadRangeConsistency::Unknown;
    ModelerPayloadRangeConfidence confidence =
        ModelerPayloadRangeConfidence::Unknown;
    std::string markerText;
  };

  struct ModelerGeometryRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    DRW::ETYPE type = DRW::UNKNOWN;
    std::uint16_t modelerVersion = 0;
    std::uint32_t bodyBitSize = 0;
    std::uint32_t objectSize = 0;
    bool isEmpty = false;
    bool hasModelerData = false;
    bool modelerDataUnknownBit = false;
    bool hasWireframe = false;
    bool hasRawPayload = false;
    bool hasDataStorageRecord = false;
    bool hasDsData = false;
    std::uint64_t dataStorageHandle = 0;
    std::string dataStorageHandleKey;
    std::vector<std::uint8_t> dataStorageData;
    std::uint32_t dataStorageSegmentIndex = 0;
    std::uint32_t dataStorageSchemaIndex = 0;
    ModelerPayloadKind payloadKind = ModelerPayloadKind::Unknown;
    size_t markerOffset = 0;
    size_t markerLength = 0;
    std::string markerText;
    bool rawByteSplitKnown = false;
    bool rawByteSplitConsistent = true;
    size_t rawBodyByteCount = 0;
    size_t rawHandleByteCount = 0;
    ModelerPayloadSection markerSection = ModelerPayloadSection::Unknown;
    std::uint32_t historyHandle = 0;
    size_t rawByteCount = 0;
    std::vector<std::uint8_t> rawBytes;
    std::vector<ModelerPayloadRangeRecord> payloadRanges;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SurfaceGeometryRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    DRW::ETYPE type = DRW::UNKNOWN;
    int uIsolines = 0;
    int vIsolines = 0;
    int modelerFormatVersion = 0;
    bool acisEmpty = false;
    int acisVersion = 0;
    bool hasDataStorageRecord = false;
    bool hasDsData = false;
    std::uint64_t dataStorageHandle = 0;
    std::string dataStorageHandleKey;
    std::vector<std::uint8_t> dataStorageData;
    std::uint32_t dataStorageSegmentIndex = 0;
    std::uint32_t dataStorageSchemaIndex = 0;
    ModelerPayloadKind payloadKind = ModelerPayloadKind::Unknown;
    size_t markerOffset = 0;
    size_t markerLength = 0;
    std::string markerText;
    ModelerPayloadSection markerSection = ModelerPayloadSection::Unknown;
    std::vector<std::uint8_t> rawAcisData;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct TableMergedRangeRecord {
    int topRow = 0;
    int leftColumn = 0;
    int bottomRow = 0;
    int rightColumn = 0;
  };

  struct TableCellRecord {
    int row = 0;
    int column = 0;
    int flags = 0;
    int type = 0;
    int styleId = 0;
    std::uint32_t overrideFlags = 0;
    std::uint32_t valueHandle = 0;
    std::uint32_t textStyleHandle = 0;
    std::uint32_t textStyleOverrideHandle = 0;
    std::uint32_t blockHandle = 0;
    std::uint32_t geometryHandle = 0;
    bool isMerged = false;
    bool autoFit = false;
    size_t contentCount = 0;
    size_t textContentCount = 0;
    size_t fieldContentCount = 0;
    size_t blockContentCount = 0;
    size_t attributeCount = 0;
    size_t attributeHandleCount = 0;
    size_t unknownContentCount = 0;
    std::vector<std::string> texts;
    std::vector<std::string> attributeTexts;
    std::vector<std::uint32_t> contentHandles;
    std::vector<std::uint32_t> attributeHandles;
  };

  struct TableWriterBlockerCounts {
    size_t tableCount = 0;
    size_t fallbackRendered = 0;
    size_t incompleteSemanticParse = 0;
    size_t unresolvedStyle = 0;
    size_t fieldContent = 0;
    size_t blockContent = 0;
    size_t attributeContent = 0;
    size_t overrideCells = 0;
    size_t geometryCells = 0;
    size_t unknownRanges = 0;
    size_t incompleteRanges = 0;
    size_t overrideMasks = 0;
    size_t breakRanges = 0;
    size_t tableGeometryTailRanges = 0;
    size_t editedFallbackEntities = 0;
    size_t missingFallbackAttachments = 0;

    size_t totalBlockers() const {
      return fallbackRendered + incompleteSemanticParse + unresolvedStyle +
             fieldContent + blockContent + attributeContent + overrideCells +
             geometryCells + unknownRanges + incompleteRanges + overrideMasks +
             breakRanges + tableGeometryTailRanges + editedFallbackEntities +
             missingFallbackAttachments;
    }
  };

  struct TableNativeWriterEligibility {
    std::uint32_t tableHandle = 0;
    std::string recordName;
    DRW::Version writerVersion = DRW::UNKNOWNV;
    TableContentStorageMode storageMode = TableContentStorageMode::Unsupported;
    bool eligibleTextOnly = false;
    std::vector<TableNativeWriterBlocker> blockers;

    bool hasBlocker(TableNativeWriterBlocker blocker) const {
      return std::find(blockers.begin(), blockers.end(), blocker) !=
             blockers.end();
    }
  };

  struct TableNativeWriterBlockerCounts {
    size_t tableCount = 0;
    size_t eligibleTextOnly = 0;
    size_t legacyDirectLayout = 0;
    size_t separateTableContentLayout = 0;
    size_t embeddedTableContentLayout = 0;
    size_t unsupportedLayout = 0;
    size_t noSemanticTableContent = 0;
    size_t missingFallbackAttachment = 0;
    size_t editedFallback = 0;
    size_t unresolvedTableStyle = 0;
    size_t unresolvedCellStyleMap = 0;
    size_t unknownSubrecordRange = 0;
    size_t incompleteSubrecordRange = 0;
    size_t overrideMask = 0;
    size_t breakData = 0;
    size_t geometryTail = 0;
    size_t mergedCell = 0;
    size_t fieldContent = 0;
    size_t blockContent = 0;
    size_t attributeContent = 0;
    size_t unknownCellContent = 0;
    size_t incompleteValuePayload = 0;
    size_t missingOwnerHandle = 0;
    size_t unsupportedTableVersion = 0;
    size_t ambiguousTableContentStorage = 0;
    size_t anonymousBlockPolicyUnresolved = 0;
    size_t unresolvedTextStyle = 0;
    size_t unresolvedLineType = 0;
    size_t rawReplayInvalidated = 0;
    size_t rawReplayReplaced = 0;
    size_t nonPositiveDimension = 0;

    size_t totalBlockers() const {
      return noSemanticTableContent + missingFallbackAttachment +
             editedFallback + unresolvedTableStyle + unresolvedCellStyleMap +
             unknownSubrecordRange + incompleteSubrecordRange + overrideMask +
             breakData + geometryTail + mergedCell + fieldContent +
             blockContent + attributeContent + unknownCellContent +
             incompleteValuePayload + missingOwnerHandle +
             unsupportedTableVersion + ambiguousTableContentStorage +
             anonymousBlockPolicyUnresolved + unresolvedTextStyle +
             unresolvedLineType + rawReplayInvalidated + rawReplayReplaced +
             nonPositiveDimension;
    }

    size_t countFor(TableNativeWriterBlocker blocker) const {
      switch (blocker) {
      case TableNativeWriterBlocker::NoSemanticTableContent:
        return noSemanticTableContent;
      case TableNativeWriterBlocker::MissingFallbackAttachment:
        return missingFallbackAttachment;
      case TableNativeWriterBlocker::EditedFallback:
        return editedFallback;
      case TableNativeWriterBlocker::UnresolvedTableStyle:
        return unresolvedTableStyle;
      case TableNativeWriterBlocker::UnresolvedCellStyleMap:
        return unresolvedCellStyleMap;
      case TableNativeWriterBlocker::UnknownSubrecordRange:
        return unknownSubrecordRange;
      case TableNativeWriterBlocker::IncompleteSubrecordRange:
        return incompleteSubrecordRange;
      case TableNativeWriterBlocker::OverrideMask:
        return overrideMask;
      case TableNativeWriterBlocker::BreakData:
        return breakData;
      case TableNativeWriterBlocker::GeometryTail:
        return geometryTail;
      case TableNativeWriterBlocker::MergedCell:
        return mergedCell;
      case TableNativeWriterBlocker::FieldContent:
        return fieldContent;
      case TableNativeWriterBlocker::BlockContent:
        return blockContent;
      case TableNativeWriterBlocker::AttributeContent:
        return attributeContent;
      case TableNativeWriterBlocker::UnknownCellContent:
        return unknownCellContent;
      case TableNativeWriterBlocker::IncompleteValuePayload:
        return incompleteValuePayload;
      case TableNativeWriterBlocker::MissingOwnerHandle:
        return missingOwnerHandle;
      case TableNativeWriterBlocker::UnsupportedTableVersion:
        return unsupportedTableVersion;
      case TableNativeWriterBlocker::AmbiguousTableContentStorage:
        return ambiguousTableContentStorage;
      case TableNativeWriterBlocker::AnonymousBlockPolicyUnresolved:
        return anonymousBlockPolicyUnresolved;
      case TableNativeWriterBlocker::UnresolvedTextStyle:
        return unresolvedTextStyle;
      case TableNativeWriterBlocker::UnresolvedLineType:
        return unresolvedLineType;
      case TableNativeWriterBlocker::RawReplayInvalidated:
        return rawReplayInvalidated;
      case TableNativeWriterBlocker::RawReplayReplaced:
        return rawReplayReplaced;
      case TableNativeWriterBlocker::NonPositiveDimension:
        return nonPositiveDimension;
      }
      return 0;
    }
  };

  struct MLeaderWriterBlockerCounts {
    size_t mleaderCount = 0;
    size_t unresolvedStyle = 0;
    size_t missingTextContent = 0;
    size_t blockContent = 0;
    size_t toleranceContent = 0;
    size_t overrideFlags = 0;
    size_t missingLeaderGeometry = 0;
    size_t invalidated = 0;
    size_t replaced = 0;

    size_t totalBlockers() const {
      return unresolvedStyle + missingTextContent + blockContent +
             toleranceContent + overrideFlags + missingLeaderGeometry +
             invalidated + replaced;
    }
  };

  struct ModelerPayloadCounts {
    size_t recordCount = 0;
    size_t sat = 0;
    size_t sab = 0;
    size_t unknown = 0;
    size_t rangeCount = 0;
    size_t satRanges = 0;
    size_t sabRanges = 0;
    size_t historyRanges = 0;
    size_t wireRanges = 0;
    size_t silhouetteRanges = 0;
    size_t unknownTailRanges = 0;
    size_t handleStreamRanges = 0;
    size_t exactRanges = 0;
    size_t truncatedRanges = 0;
    size_t overrunRanges = 0;
    size_t inconsistentSplit = 0;
    size_t markerInBody = 0;
    size_t markerInHandleStream = 0;
    size_t markerInDataStorage = 0;
  };

  struct AssociativeShellCounts {
    size_t recordCount = 0;
    size_t unknown = 0;
    size_t network = 0;
    size_t action = 0;
    size_t dependency = 0;
    size_t geometryDependency = 0;
    size_t persistentSubentityManager = 0;
    size_t alignedDimensionActionBody = 0;
    size_t vertexActionParam = 0;
    size_t osnapPointRefActionParam = 0;
    size_t valueParamRecords = 0;
    size_t parsedValueParamRecords = 0;
    size_t actionParamRecords = 0;
    size_t parsedActionParamPrefixes = 0;
    size_t singleDependencyActionParamPrefixes = 0;
    size_t compoundActionParamPrefixes = 0;
  };

  struct AssociativeEdgeCounts {
    size_t edgeCount = 0;
    size_t ownsAction = 0;
    size_t ownsParameter = 0;
    size_t dependsOn = 0;
    size_t readDependency = 0;
    size_t writeDependency = 0;
    size_t actionBody = 0;
    size_t evaluationExpression = 0;
    size_t historyNode = 0;
    size_t geometryReference = 0;
    size_t unknownHandleReference = 0;
    size_t explicitHandle = 0;
    size_t inferredFromClassLayout = 0;
    size_t invalidated = 0;
  };

  struct AssociativePrefixCounts {
    size_t prefixCount = 0;
    size_t assocAction = 0;
    size_t assocActionParam = 0;
    size_t assocDependency = 0;
    size_t assocGeomDependency = 0;
    size_t assocNetwork = 0;
    size_t assocActionBody = 0;
    size_t evalExpr = 0;
    size_t shHistoryNode = 0;
    size_t shActionBody = 0;
    size_t complete = 0;
    size_t partial = 0;
    size_t missing = 0;
    size_t unsupportedVersion = 0;
    size_t boundedCountOverflow = 0;
    size_t decodedHandleCount = 0;
    size_t decodedValueCount = 0;
    // Append new counters to preserve offsets of existing diagnostic fields.
    size_t assocValueDependency = 0;
    size_t assocDependencyBody = 0;
    size_t assoc2dConstraintGroup = 0;
    size_t assocVariable = 0;
  };

  struct TableRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    std::uint32_t tableStyleHandle = 0;
    int rowCount = 0;
    int columnCount = 0;
    size_t cellCount = 0;
    size_t contentCount = 0;
    size_t textContentCount = 0;
    size_t fieldContentCount = 0;
    size_t blockContentCount = 0;
    size_t attributeCount = 0;
    size_t unknownContentCount = 0;
    size_t valueHandleCount = 0;
    size_t blockHandleCount = 0;
    size_t fieldHandleCount = 0;
    size_t attributeHandleCount = 0;
    size_t textStyleHandleCount = 0;
    size_t lineTypeHandleCount = 0;
    size_t mergedRangeCount = 0;
    size_t overrideCellCount = 0;
    size_t geometryCellCount = 0;
    size_t rowStyleCount = 0;
    size_t cellStyleCount = 0;
    size_t borderCount = 0;
    size_t m_tableContentFormatCount = 0;
    size_t m_tableNamedCellStyleCount = 0;
    size_t m_tableVisibleBorderCount = 0;
    size_t m_tableMarginStyleCount = 0;
    size_t m_unknownRangeCount = 0;
    size_t m_incompleteRangeCount = 0;
    size_t m_overrideMaskCount = 0;
    size_t m_breakRangeCount = 0;
    size_t m_tableGeometryTailRangeCount = 0;
    size_t m_fallbackGridEntityCount = 0;
    size_t m_fallbackTextEntityCount = 0;
    size_t m_fallbackPlaceholderEntityCount = 0;
    size_t m_fallbackUnresolvedTextStyleCount = 0;
    size_t m_fallbackClampedDimensionCount = 0;
    int m_tableFlowDirection = 0;
    int m_tableFlags = 0;
    double m_tableHorizontalCellMargin = 0.0;
    double m_tableVerticalCellMargin = 0.0;
    std::uint32_t m_tableUnknownHandle = 0;
    bool titleSuppressed = false;
    bool headerSuppressed = false;
    bool hasTextContent = false;
    bool hasBlockContent = false;
    bool rawReplayAvailable = false;
    bool semanticParsed = false;
    bool styleResolved = false;
    bool fallbackRendered = false;
    bool fallbackInvalidated = false;
    std::vector<double> columnWidths;
    std::vector<double> rowHeights;
    std::vector<int> cellStyleIds;
    std::vector<std::string> cellTexts;
    std::vector<std::string> attributeTexts;
    std::vector<std::uint32_t> valueHandles;
    std::vector<std::uint32_t> blockHandles;
    std::vector<std::uint32_t> fieldHandles;
    std::vector<std::uint32_t> attributeHandles;
    std::vector<std::uint32_t> textStyleHandles;
    std::vector<std::uint32_t> lineTypeHandles;
    std::vector<std::uint32_t> geometryHandles;
    std::vector<int> m_tableStyleIds;
    std::vector<std::string> m_tableStyleNames;
    std::vector<double> m_tableTextHeights;
    std::vector<int> m_tableAlignments;
    std::vector<int> m_tableColors;
    // Complete legacy TABLESTYLE carrier. Keeping the parsed object here
    // lets the writer use the typed AC1015-AC1021 path without rebuilding
    // its positional row-style data from summaries.
    std::optional<DRW_TableStyle> nativeTableStyle;
    std::vector<TableMergedRangeRecord> mergedRanges;
    std::vector<TableCellRecord> cells;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct TableFallbackRenderSummary {
    std::uint32_t tableHandle = 0;
    size_t gridEntityCount = 0;
    size_t textEntityCount = 0;
    size_t placeholderEntityCount = 0;
    size_t unresolvedTextStyleCount = 0;
    size_t clampedDimensionCount = 0;
  };

  struct TableFallbackEntityRecord {
    std::uint32_t tableHandle = 0;
    std::uint32_t sourceHandle = 0;
    int row = -1;
    int column = -1;
    TableFallbackRole role = TableFallbackRole::Placeholder;
    unsigned long long entityId = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct CellStyleMapRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    size_t m_cellStyleCount = 0;
    size_t m_borderCount = 0;
    size_t m_contentFormatCount = 0;
    size_t m_namedCellStyleCount = 0;
    size_t m_visibleBorderCount = 0;
    size_t m_marginStyleCount = 0;
    size_t m_unknownRangeCount = 0;
    size_t m_incompleteRangeCount = 0;
    std::vector<int> m_styleIds;
    std::vector<int> m_styleClasses;
    std::vector<std::string> m_styleNames;
    std::vector<std::uint32_t> m_textStyleHandles;
    std::vector<std::uint32_t> m_lineTypeHandles;
    std::vector<double> m_textHeights;
    std::vector<int> m_alignments;
    std::vector<int> m_colors;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct AssociativePrefixStatusRecord {
    AssociativePrefixKind kind = AssociativePrefixKind::AcDbAssocAction;
    AssociativePrefixParseStatus status = AssociativePrefixParseStatus::Missing;
    std::uint64_t startBit = 0;
    std::uint64_t bitSize = 0;
    std::uint16_t classVersion = 0;
    size_t decodedHandleCount = 0;
    size_t decodedValueCount = 0;
    std::int32_t decodedCountValue = 0;
    std::string sourceAssumption;
  };

  struct AssociativeRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    AssociativeKind kind = AssociativeKind::Unknown;
    std::uint16_t classVersion = 0;
    std::int32_t geometryStatus = 0;
    std::uint32_t owningNetworkHandle = 0;
    std::uint32_t actionBodyHandle = 0;
    std::int32_t actionIndex = 0;
    std::int32_t maxDependencyIndex = 0;
    size_t dependencyCount = 0;
    size_t actionCount = 0;
    size_t valueParamCount = 0;
    size_t ownedParamPrefixCount = 0;
    bool valueParamsParsed = false;
    bool actionParamPrefixParsed = false;
    bool singleDependencyActionParamParsed = false;
    bool compoundActionParamParsed = false;
    std::vector<DRW_AssociativeHandleRef> dependencyRefs;
    std::vector<DRW_AssociativeHandleRef> actionRefs;
    std::vector<std::uint32_t> ownedParamHandles;
    std::vector<std::uint32_t> ownedActionHandles;
    std::uint32_t persistentSubentityCount = 0;
    std::vector<std::uint32_t> persistentSubentityHandles;
    std::uint32_t persistentUnknown0 = 0;
    std::uint32_t persistentUnknown2 = 0;
    std::uint32_t persistentAssocStepCount = 0;
    std::uint32_t persistentAssocSubentityCount = 0;
    std::vector<std::uint32_t> persistentSteps;
    std::vector<std::uint32_t> persistentSubentityIds;
    std::uint32_t dependencyHandle = 0;
    std::uint32_t readDependencyHandle = 0;
    std::uint32_t writeDependencyHandle = 0;
    std::uint32_t rNodeHandle = 0;
    std::uint32_t dNodeHandle = 0;
    std::int32_t status = 0;
    std::uint8_t osnapMode = 0;
    double parameter = 0.0;
    DRW_Coord point;
    std::vector<AssociativePrefixStatusRecord> prefixStatuses;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct AssociativeEdgeRecord {
    std::uint32_t sourceHandle = 0;
    std::uint32_t targetHandle = 0;
    std::string sourceRecordName;
    AssociativeKind sourceKind = AssociativeKind::Unknown;
    AssociativeEdgeKind edgeKind = AssociativeEdgeKind::UnknownHandleReference;
    int rawRangeIndex = -1;
    AssociativeEdgeConfidence confidence = AssociativeEdgeConfidence::Unknown;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct AcShRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t ownerHandle = 0;
    std::uint32_t historyNodeId = 0;
    bool showHistory = false;
    bool recordHistory = false;
    DRW_Coord direction;
    double draftAngle = 0.0;
    double startDraftDistance = 0.0;
    double endDraftDistance = 0.0;
    double scaleFactor = 1.0;
    double twistAngle = 0.0;
    double alignAngle = 0.0;
    size_t binaryBlob1Bytes = 0;
    size_t binaryBlob2Bytes = 0;
    size_t blobBytes = 0;
    std::vector<AssociativePrefixStatusRecord> prefixStatuses;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MLeaderRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint16_t classVersion = 0;
    std::uint32_t styleHandle = 0;
    std::int32_t overrideFlags = 0;
    std::uint16_t leaderType = 0;
    std::uint16_t styleContentType = 0;
    std::uint32_t leaderLineTypeHandle = 0;
    std::uint32_t arrowHeadHandle = 0;
    std::uint32_t textStyleHandle = 0;
    std::uint32_t blockHandle = 0;
    std::uint16_t effectiveContentType = 0;
    std::uint16_t effectiveLeaderType = 0;
    std::uint32_t effectiveLeaderLineTypeHandle = 0;
    std::uint32_t effectiveArrowHeadHandle = 0;
    std::uint32_t effectiveTextStyleHandle = 0;
    std::uint32_t effectiveBlockHandle = 0;
    size_t rootCount = 0;
    size_t leaderLineCount = 0;
    size_t pointCount = 0;
    size_t breakCount = 0;
    size_t columnCount = 0;
    size_t arrowHeadOverrideCount = 0;
    size_t blockLabelCount = 0;
    std::vector<std::uint32_t> arrowHeadOverrideHandles;
    std::vector<std::uint32_t> blockAttributeDefinitionHandles;
    std::vector<std::string> blockLabelTexts;
    double overallScale = 1.0;
    double landingDistance = 0.0;
    double defaultArrowHeadSize = 0.0;
    double textHeight = 0.0;
    bool styleResolved = false;
    bool landingEnabled = false;
    bool doglegEnabled = false;
    bool isAnnotative = false;
    bool hasTextLabel = false;
    bool hasTextContent = false;
    bool hasBlockContent = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct MLeaderStyleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::uint16_t styleVersion = 0;
    std::uint16_t contentType = 0;
    std::uint16_t drawMLeaderOrder = 0;
    std::uint16_t drawLeaderOrder = 0;
    std::int32_t maxLeaderPoints = 0;
    double firstSegmentAngle = 0.0;
    double secondSegmentAngle = 0.0;
    std::uint16_t leaderType = 0;
    int leaderColor = 0;
    std::uint32_t leaderLineTypeHandle = 0;
    std::int32_t leaderLineWeight = 0;
    bool landingEnabled = false;
    double landingGap = 0.0;
    bool autoIncludeLanding = false;
    double landingDistance = 0.0;
    std::string description;
    std::uint32_t arrowHeadBlockHandle = 0;
    std::uint32_t textStyleHandle = 0;
    std::uint32_t blockHandle = 0;
    double arrowHeadSize = 0.0;
    std::string textDefault;
    std::uint16_t leftAttachment = 0;
    std::uint16_t rightAttachment = 0;
    std::uint16_t textAngleType = 0;
    std::uint16_t textAlignmentType = 0;
    int textColor = 0;
    double textHeight = 0.0;
    bool textFrameEnabled = false;
    bool alwaysAlignTextLeft = false;
    double alignSpace = 0.0;
    int blockColor = 0;
    DRW_Coord blockScale{1.0, 1.0, 1.0};
    bool blockScaleEnabled = false;
    double blockRotation = 0.0;
    bool blockRotationEnabled = false;
    std::uint16_t blockConnectionType = 0;
    double scaleFactor = 1.0;
    bool propertyChanged = false;
    bool isAnnotative = false;
    double breakSize = 0.0;
    std::uint16_t attachmentDirection = 0;
    std::uint16_t topAttachment = 0;
    std::uint16_t bottomAttachment = 0;
    bool textExtended = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct DetailViewStyleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    std::string description;
    std::string displayName;
    std::uint16_t classVersion = 0;
    std::uint32_t flags = 0;
    std::uint32_t identifierStyleHandle = 0;
    std::uint32_t arrowSymbolHandle = 0;
    std::uint32_t viewLabelTextStyleHandle = 0;
    std::uint32_t boundaryLineTypeHandle = 0;
    std::uint32_t connectionLineTypeHandle = 0;
    std::uint32_t borderLineTypeHandle = 0;
    std::string viewLabelPattern;
    double identifierHeight = 0.0;
    double arrowSymbolSize = 0.0;
    double viewLabelTextHeight = 0.0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SectionViewStyleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;
    std::string description;
    std::string displayName;
    std::uint16_t classVersion = 0;
    std::uint32_t flags = 0;
    std::uint32_t identifierStyleHandle = 0;
    std::uint32_t arrowStartSymbolHandle = 0;
    std::uint32_t arrowEndSymbolHandle = 0;
    std::uint32_t planeLineTypeHandle = 0;
    std::uint32_t bendLineTypeHandle = 0;
    std::uint32_t viewLabelTextStyleHandle = 0;
    std::string viewLabelPattern;
    std::string hatchPattern;
    double identifierHeight = 0.0;
    double arrowSymbolSize = 0.0;
    double viewLabelTextHeight = 0.0;
    double hatchScale = 1.0;
    size_t hatchAngleCount = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct BreakDataRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t dimensionHandle = 0;
    std::vector<std::uint32_t> pointRefHandles;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct BreakPointRefRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct GroupRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string description;
    bool isUnnamed = false;
    bool selectable = true;
    std::vector<std::uint32_t> entityHandles;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct ImageDefinitionReactorRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::int32_t classVersion = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct SpatialFilterRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    size_t boundaryPointCount = 0;
    bool displayBoundary = false;
    bool clipFrontPlane = false;
    bool clipBackPlane = false;
    double frontDistance = 0.0;
    double backDistance = 0.0;
    // PR 8d.1d: extended fields needed for round-trip encoding.
    std::vector<DRW_Coord> boundaryPoints;
    DRW_Coord normal{0.0, 0.0, 1.0};
    DRW_Coord origin{0.0, 0.0, 0.0};
    std::vector<double> inverseInsertTransform; // 12 doubles (4x3 matrix)
    std::vector<double> insertTransform;        // 12 doubles
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct GeoMeshPointRecord {
    DRW_Coord source;
    DRW_Coord destination;
  };

  struct GeoMeshFaceRecord {
    std::int32_t index1 = 0;
    std::int32_t index2 = 0;
    std::int32_t index3 = 0;
  };

  struct GeoDataRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::uint32_t hostBlockHandle = 0;
    std::int32_t version = 0;
    std::int16_t coordinatesType = 0;
    std::int32_t horizontalUnits = 0;
    std::int32_t verticalUnits = 0;
    double horizontalUnitScale = 1.0;
    double verticalUnitScale = 1.0;
    std::string coordinateSystemDefinition;
    std::string geoRssTag;
    size_t meshPointCount = 0;
    size_t meshFaceCount = 0;
    // PR 8d.1c: extended fields needed for round-trip encoding.
    DRW_Coord designPoint;
    DRW_Coord referencePoint;
    DRW_Coord upDirection{0.0, 0.0, 1.0};
    DRW_Coord northDirection{0.0, 1.0, 0.0};
    std::int32_t scaleEstimationMethod = 0;
    double userSpecifiedScaleFactor = 1.0;
    bool enableSeaLevelCorrection = false;
    double seaLevelElevation = 0.0;
    double coordinateProjectionRadius = 0.0;
    std::string observationFromTag;
    std::string observationToTag;
    std::string observationCoverageTag;
    std::vector<GeoMeshPointRecord> meshPoints;
    std::vector<GeoMeshFaceRecord> meshFaces;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct TableGeometryRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::int32_t rowCount = 0;
    std::int32_t columnCount = 0;
    std::int32_t cellCount = 0;
    size_t contentCount = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  struct PlaceholderRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// DICTIONARY (named-object container, ODA fixed type 42).  Round-trip
  /// grade — captures every field DRW_Dictionary::encodeDwg consumes
  /// (cloning, hardOwner, name + per-entry (name, handle) pairs).
  struct DictionaryEntryRecord {
    std::string name;
    std::uint32_t handle = 0;
    // Zero means no DXF edge code was captured (for example, DWG input).
    std::uint16_t dxfHandleCode = 0;
  };
  struct DictionaryRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    int cloning = 0;
    int hardOwner = 0;
    std::string name;
    std::vector<DictionaryEntryRecord> entries;
    // Decode diagnostic only. Writers reconstruct the count from entries.
    std::optional<DRW_DictionaryCountCap> countCap;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    bool dwgCommonLinkTailValidated = false;
    bool typedPayloadComplete = true;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// XRECORD (extended data record, ODA fixed type 0x4f).  Round-trip
  /// grade — keeps the cloning flag, the DRW_Variant data list (carrying
  /// arbitrary DXF-coded primitives), and the (code, handle) handle-stream
  /// pairs.  Storing DRW_Variant directly mirrors existing records that
  /// already embed DRW_* types (DRW_Coord, DRW_TableMergedRangeRecord).
  struct XRecordRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    int cloning = 0;
    std::vector<DRW_Variant> values;
    std::vector<std::pair<int, std::uint32_t>> handleValues;
    std::vector<DRW_Variant> dataEntries;
    std::vector<std::uint8_t> rawData;
    bool rawDataValid = false;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// LAYOUT (paper-space layout, ODA fixed type 82, §20.4.84).  Round-trip
  /// grade — captures every PlotSettings-prefix field AND every Layout-
  /// specific field consumed by DRW_Layout::encodeDwg.  Surfaces in
  /// LibreCAD's UI via PR 9-11 (RS_Graphic::layouts() — thin view over
  /// this record).
  struct LayoutRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    // PlotSettings prefix (ODA §20.4.84 embeds these inline in LAYOUT).
    std::string pageSetupName;
    std::string printerConfig;
    int plotLayoutFlags = 0;
    double marginLeft = 0.0;
    double marginBottom = 0.0;
    double marginRight = 0.0;
    double marginTop = 0.0;
    double paperWidth = 0.0;
    double paperHeight = 0.0;
    std::string paperSize;
    double plotOriginX = 0.0;
    double plotOriginY = 0.0;
    int paperUnits = 0;
    int plotRotation = 0;
    int plotType = 0;
    double windowMinX = 0.0;
    double windowMinY = 0.0;
    double windowMaxX = 0.0;
    double windowMaxY = 0.0;
    std::string plotViewName;
    double realWorldUnits = 1.0;
    double drawingUnits = 1.0;
    std::string currentStyleSheet;
    int scaleType = 0;
    double scaleFactor = 1.0;
    double paperImageOriginX = 0.0;
    double paperImageOriginY = 0.0;
    int shadePlotMode = 0;
    int shadePlotResLevel = 0;
    int shadePlotCustomDPI = 0;
    // Layout-specific fields.
    std::string name;
    int layoutFlags = 0;
    int tabOrder = 0;
    DRW_Coord ucsOrigin;
    double limMinX = 0.0;
    double limMinY = 0.0;
    double limMaxX = 0.0;
    double limMaxY = 0.0;
    DRW_Coord insPoint;
    DRW_Coord ucsXAxis{1.0, 0.0, 0.0};
    DRW_Coord ucsYAxis{0.0, 1.0, 0.0};
    double elevation = 0.0;
    int orthoViewType = 0;
    DRW_Coord extMin;
    DRW_Coord extMax;
    std::int32_t viewportCount = 0;
    // Handle refs.
    std::uint32_t plotViewHandle = 0;
    std::uint32_t shadePlotHandle = 0;
    std::uint32_t paperSpaceBlockRecordHandle = 0;
    std::uint32_t lastActiveViewportHandle = 0;
    std::uint32_t baseUcsHandle = 0;
    std::uint32_t namedUcsHandle = 0;
    std::vector<std::uint32_t> viewportHandles;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// PR 8d.2a — five small no-storage OBJECTS families.  All round-trip-grade
  /// (capture every field DRW_X::encodeDwg consumes).

  /// SCALE (AcDbScale, custom class 508) — annotation-scale entry.
  /// Body fields: flag + name (in DRW_TableEntry) + paperUnits + drawingUnits
  /// + isUnitScale.  The SCALE encoder leaves the common-handle prefix to
  /// the wrapper (see dwgWriter15::emitScaleObject).
  struct ScaleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    std::string name;
    std::uint16_t flag = 0;
    double paperUnits = 1.0;
    double drawingUnits = 1.0;
    bool isUnitScale = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// OBJECTCONTEXTDATA annotation-scale payloads. LibreCAD has no
  /// annotation-scale renderer yet, so this is intentionally a metadata
  /// shell: typed enough for corpus validation and future scale resolution,
  /// with raw DWG replay still carried by RawObjectRecord.
  struct ObjectContextDataRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    DRW_ObjectContextData::Kind kind = DRW_ObjectContextData::Kind::Unknown;
    std::uint16_t classVersion = 0;
    bool defaultFlag = false;
    std::uint32_t scaleHandle = 0;
    std::uint32_t blockHandle = 0;
    std::uint32_t annotatedHandle = 0;
    std::int16_t horizontalMode = 0;
    std::int32_t attachment = 0;
    double rotation = 0.0;
    DRW_Coord insertionPoint;
    DRW_Coord alignmentPoint;
    DRW_Coord xAxisDir{1.0, 0.0, 0.0};
    double rectangleWidth = 0.0;
    double rectangleHeight = 0.0;
    double extentsWidth = 0.0;
    double extentsHeight = 0.0;
    std::int32_t columnType = 0;
    std::int32_t columnHeightCount = 0;
    std::int32_t fragmentCount = 0;
    double columnWidth = 0.0;
    double columnGutter = 0.0;
    bool columnAutoHeight = false;
    bool columnFlowReversed = false;
    std::vector<double> columnHeights;
    bool embeddedScaleEnabled = false;
    std::uint16_t embeddedScaleFlag = 0;
    std::string embeddedScaleName;
    double embeddedScalePaperUnits = 1.0;
    double embeddedScaleDrawingUnits = 1.0;
    bool embeddedScaleUnitScale = false;
    DRW_Coord definitionPoint;
    bool isDefaultTextLocation = false;
    bool dimTofl = false;
    bool dimOsxd = false;
    bool dimAtFit = false;
    bool dimTix = false;
    bool dimTMove = false;
    bool hasArrow2 = false;
    bool flipArrow2 = false;
    bool flipArrow1 = false;
    double textRotation = 0.0;
    std::int32_t overrideCode = 0;
    DRW_Coord featureLocationPoint;
    DRW_Coord leaderEndpoint;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// MLINESTYLE (AcDbMlineStyle, FIXED built-in type 73 — no CLASS record).
  /// Durable metadata so the DWG->DXF path can re-emit the style typed (the
  /// transient read cache in RS_FilterDXFRW is DXF-read-only).  Per-element
  /// lists mirror DRW_MLineStyle::elements (offset 49 / color 62 / linetype 6).
  struct MLineStyleElementRecord {
    double offset = 0.0;
    int color = 256;
    int color24 = -1;
    int linetypeIndex = -1;
    std::uint32_t linetypeHandle = 0;
    std::string linetype;
  };
  struct MLineStyleRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string name;        // DXF 2 (DRW_TableEntry::name)
    int flags = 0;           // DXF 70
    std::string description; // DXF 3
    int fillColor = 256;     // DXF 62 (before any element)
    double startAngle = 0.0; // DXF 51
    double endAngle = 0.0;   // DXF 52
    std::vector<MLineStyleElementRecord> elements;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// WIPEOUTVARIABLES (AcDbWipeoutVariables, custom class). Durable metadata so
  /// the DWG->DXF path can re-emit it typed (DXF read keeps it in the raw net;
  /// writeObjects dedups by handle). Only body field is the display-frame flag.
  struct WipeoutVariablesRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int displayFrame = 0; // DXF 70
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::uint32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// IDBUFFER (AcDbIdBuffer, custom class 509) — list of object handles
  /// (used by selection filters and LAYER_INDEX entries).
  struct IDBufferRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    int classVersion = 0;
    std::vector<std::uint32_t> objIds;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// INDEX (AcDbIndex) — generic index last-updated TIMEBLL.
  struct IndexRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::uint32_t timestamp1 = 0;
    std::uint32_t timestamp2 = 0;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// LAYER_INDEX (AcDbLayerIndex, custom class 510) — per-layer entity index
  /// for partial-load drawings.
  struct LayerIndexEntryRecord {
    int indexLong = 0;
    std::string name;
    std::uint32_t entryHandle = 0;
  };
  struct LayerIndexRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::uint32_t timestamp1 = 0;
    std::uint32_t timestamp2 = 0;
    std::vector<LayerIndexEntryRecord> entries;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// SPATIAL_INDEX (AcDbSpatialIndex, custom class 511) — spatial entity
  /// index.  Only timestamps are parsed (body beyond is opaque per ODA spec).
  struct SpatialIndexRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::uint32_t timestamp1 = 0;
    std::uint32_t timestamp2 = 0;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// DICTIONARYVAR (AcDbDictionaryVar, custom class 512) — schema + value
  /// pair stored under a named-object dictionary entry.
  struct DictionaryVarRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int schema = 0;
    std::string value;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// PR 8d.2b — four larger no-storage OBJECTS families.  Round-trip-grade
  /// capture mirroring the DRW_X::encodeDwg field set.

  /// DICTIONARYWDFLT (AcDbDictionaryWithDefault, custom class 513) — a
  /// regular dictionary plus a single fallback handle returned when a
  /// lookup misses.  Stores the full dictionary state plus the default.
  struct DictionaryWithDefaultEntryRecord {
    std::string name;
    std::uint32_t handle = 0;
  };
  struct DictionaryWithDefaultRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    int cloning = 0;
    int hardOwner = 0;
    std::string name;
    std::vector<DictionaryWithDefaultEntryRecord> entries;
    std::uint32_t defaultEntryHandle = 0;
    // Decode diagnostic only. Writers reconstruct the count from entries.
    std::optional<DRW_DictionaryCountCap> countCap;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    bool typedPayloadComplete = true;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// SORTENTSTABLE (AcDbSortentsTable, custom class 514) — per-block draw-
  /// order override.  Stores parallel sort + entity handle lists plus the
  /// block-owner handle.
  struct SortEntsTableRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> sortHandles;
    std::uint32_t blockOwnerHandle = 0;
    std::vector<std::uint32_t> entityHandles;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// FIELDLIST (AcDbFieldList, custom class 515) — handle list of FIELD
  /// children plus the "unknown" bit captured by the parser.
  struct FieldListRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    int unknown = 0;
    std::vector<std::uint32_t> fieldHandles;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// DATATABLE (AcDbDataTable, custom class 520) — a hidden key/value table
  /// (no geometry).  We mirror the decoded prefix (flags + column/row counts
  /// + table name) and the best-effort column/row body captured by the
  /// parser.  The full byte image is additionally preserved on the raw shelf
  /// (addUnsupportedObject) so the round-trip stays lossless even when the
  /// DEBUG-class body walk drifts.
  struct DataTableRowRecord {
    std::int32_t dataLong = 0;
    double dataDouble = 0.0;
    std::string dataString;
  };
  struct DataTableColumnRecord {
    std::int32_t type = 0;
    std::string text;
    std::vector<DataTableRowRecord> rows;
  };
  struct DataTableRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    int flags = 0;
    int columnCount = 0;
    int rowCount = 0;
    std::string tableName;
    std::vector<DataTableColumnRecord> columns;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// Dynamic-block object family (BLOCK*PARAMETER / BLOCK*ACTION / BLOCK*GRIP /
  /// BLOCKGRIPLOCATIONCOMPONENT / DYNAMICBLOCK* + singletons) — the largest
  /// custom-class family.  None has a native LibreCAD consumer, so we mirror
  /// the typed CAPTURE the parser delivers: the shared AcDbEvalExpr prefix for
  /// every evalexpr-bearing class, plus the AcDbBlockElement /
  /// AcDbBlockParameter element data for the parameter/grip/action classes, and
  /// the full body for BLOCKPOINTPARAMETER / BLOCKBASEPOINTPARAMETER /
  /// BLOCKLOOKUPPARAMETER / BLOCKFLIPPARAMETER / BLOCKROTATIONPARAMETER /
  /// BLOCKLINEARPARAMETER / BLOCKPOLARPARAMETER / BLOCKALIGNMENTPARAMETER /
  /// BLOCKXYPARAMETER /
  /// BLOCKALIGNEDCONSTRAINTPARAMETER / BLOCKHORIZONTALCONSTRAINTPARAMETER /
  /// BLOCKVERTICALCONSTRAINTPARAMETER /
  /// BLOCKVISIBILITYPARAMETER / BLOCKMOVEACTION.  The exact byte image is
  /// preserved on the raw shelf (addUnsupportedObject) so the round-trip stays
  /// lossless regardless of how deep the typed decode reached.
  struct DynamicBlockRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string recordName;
    int kind = 0; ///< DRW_DynamicBlockObject::Kind
    // AcDbEvalExpr prefix.
    bool evalExprParsed = false;
    std::uint32_t parentId = 0;
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    int valueCode = 0;
    std::uint32_t valueHandle = 0;
    std::uint32_t nodeId = 0;
    // AcDbDynamicBlockPurgePreventer.
    std::uint16_t purgeFlag = 0;
    std::uint32_t purgeBlockHandle = 0;
    // AcDbBlockElement prefix.
    bool elementParsed = false;
    std::string elementName;
    std::int32_t eed1071 = 0;
    // AcDbBlockParameter.
    bool showProperties = false;
    bool chainActions = false;
    // AcDbBlockGripExpr (BLOCKGRIPLOCATIONCOMPONENT).
    std::int32_t gripType = 0;
    std::string gripExpr;
    // AcDbBlockGrip body.
    std::int32_t gripValue91 = 0;
    std::int32_t gripValue92 = 0;
    double gripLocationX = 0.0;
    double gripLocationY = 0.0;
    double gripLocationZ = 0.0;
    bool gripValue280 = false;
    std::int32_t gripValue93 = 0;
    std::int32_t gripCombinedState = 0;
    bool gripHasOrientation = false;
    double gripOrientationX = 0.0;
    double gripOrientationY = 0.0;
    double gripOrientationZ = 0.0;
    // Shared AcDbBlock1PtParameter body.
    double defPointX = 0.0;
    double defPointY = 0.0;
    double defPointZ = 0.0;
    std::int32_t propertyInfo1Count = 0;
    std::vector<std::int32_t> propertyInfo1Codes;
    std::vector<std::string> propertyInfo1Names;
    std::int32_t propertyInfo2Count = 0;
    std::vector<std::int32_t> propertyInfo2Codes;
    std::vector<std::string> propertyInfo2Names;
    std::int32_t propertyInfoCount = 0;
    std::int16_t parameterValue170 = 0;
    std::int16_t parameterValue171 = 0;
    std::int32_t parameterValue93 = 0;
    // Shared AcDbBlock2PtParameter body.
    double firstPointX = 0.0;
    double firstPointY = 0.0;
    double firstPointZ = 0.0;
    double secondPointX = 0.0;
    double secondPointY = 0.0;
    double secondPointZ = 0.0;
    std::array<std::vector<std::int32_t>, 4> twoPointPropertyCodes;
    std::array<std::vector<std::string>, 4> twoPointPropertyNames;
    std::array<std::int32_t, 4> propertyStates{};
    std::int16_t parameterBaseLocation = 0;
    // BLOCKFLIPPARAMETER body.
    std::string flipCaption;
    std::string flipDescription;
    std::string flipBaseStateName;
    std::string flipFlippedStateName;
    double flipCaptionLocationX = 0.0;
    double flipCaptionLocationY = 0.0;
    double flipCaptionLocationZ = 0.0;
    std::string flipTooltip;
    std::int32_t flipValue96 = 0;
    // BLOCKROTATIONPARAMETER body.
    double rotationBaseAnglePointX = 0.0;
    double rotationBaseAnglePointY = 0.0;
    double rotationBaseAnglePointZ = 0.0;
    std::string rotationAngleName;
    std::string rotationAngleDescription;
    double rotationAngle = 0.0;
    std::int32_t rotationValueSetFlags = 0;
    double rotationMinimum = 0.0;
    double rotationMaximum = 0.0;
    double rotationIncrement = 0.0;
    std::uint16_t rotationDeclaredValueCount = 0;
    std::vector<double> rotationValues;
    // BLOCKLINEARPARAMETER body.
    std::string linearDistanceName;
    std::string linearDistanceDescription;
    double linearDistance = 0.0;
    std::int32_t linearValue96 = 0;
    double linearValue141 = 0.0;
    double linearValue142 = 0.0;
    double linearValue143 = 0.0;
    std::uint16_t linearDeclaredValueCount = 0;
    std::vector<double> linearValues;
    // BLOCKPOLARPARAMETER body.
    std::string polarAngleName;
    std::string polarAngleDescription;
    std::string polarDistanceName;
    std::string polarDistanceDescription;
    double polarOffset = 0.0;
    std::int32_t polarAngleValueSetFlags = 0;
    double polarAngleMinimum = 0.0;
    double polarAngleMaximum = 0.0;
    double polarAngleIncrement = 0.0;
    std::uint16_t polarAngleDeclaredValueCount = 0;
    std::vector<double> polarAngleValues;
    std::int32_t polarDistanceValueSetFlags = 0;
    double polarDistanceMinimum = 0.0;
    double polarDistanceMaximum = 0.0;
    double polarDistanceIncrement = 0.0;
    std::uint16_t polarDistanceDeclaredValueCount = 0;
    std::vector<double> polarDistanceValues;
    // BLOCKALIGNMENTPARAMETER body.
    bool alignPerpendicular = false;
    // BLOCKXYPARAMETER body.  The DWG body stores the X value set first.
    std::string xyXLabel;
    std::string xyXDescription;
    std::string xyYLabel;
    std::string xyYDescription;
    double xyXValue = 0.0;
    double xyYValue = 0.0;
    std::int32_t xyXValueSetFlags = 0;
    double xyXMinimum = 0.0;
    double xyXMaximum = 0.0;
    double xyXIncrement = 0.0;
    std::uint16_t xyXDeclaredValueCount = 0;
    std::vector<double> xyXValues;
    std::int32_t xyYValueSetFlags = 0;
    double xyYMinimum = 0.0;
    double xyYMaximum = 0.0;
    double xyYIncrement = 0.0;
    std::uint16_t xyYDeclaredValueCount = 0;
    std::vector<double> xyYValues;
    // BLOCK*CONSTRAINTPARAMETER body.
    std::uint32_t constraintDependencyHandle = 0;
    std::string constraintExpressionName;
    std::string constraintExpressionDescription;
    double constraintValue = 0.0;
    std::int32_t constraintValueSetFlags = 0;
    double constraintMinimum = 0.0;
    double constraintMaximum = 0.0;
    double constraintIncrement = 0.0;
    std::uint16_t constraintDeclaredValueCount = 0;
    std::vector<double> constraintValues;
    double angularCenterPointX = 0.0;
    double angularCenterPointY = 0.0;
    double angularCenterPointZ = 0.0;
    double angularEndPointX = 0.0;
    double angularEndPointY = 0.0;
    double angularEndPointZ = 0.0;
    bool angularOrientationOnBothGrips = false;
    // BLOCKPOINTPARAMETER body.
    std::string positionName;
    std::string positionDescription;
    double labelPointX = 0.0;
    double labelPointY = 0.0;
    double labelPointZ = 0.0;
    // BLOCKBASEPOINTPARAMETER body.
    double pointX = 0.0;
    double pointY = 0.0;
    double pointZ = 0.0;
    double basePointX = 0.0;
    double basePointY = 0.0;
    double basePointZ = 0.0;
    // BLOCKLOOKUPPARAMETER body.
    std::int32_t lookupIndex = 0;
    std::string lookupName;
    std::string lookupDescription;
    std::string lookupUnknownText;
    // BLOCKVISIBILITYPARAMETER body.
    bool isInitialized = false;
    std::string visibilityName;
    std::string visibilityDescription;
    int blockCount = 0;
    int stateCount = 0;
    std::vector<std::string> stateNames;
    std::vector<std::uint32_t> blockHandles;
    std::vector<std::vector<std::uint32_t>> stateBlockHandles;
    std::vector<std::vector<std::uint32_t>> stateParameterHandles;
    // BLOCKMOVEACTION body.
    int dependencyCount = 0;
    int actionCount = 0;
    std::vector<std::uint32_t> dependencyHandles;
    double actionOffsetX = 0.0;
    double actionOffsetY = 0.0;
    double angleOffset = 0.0;
    std::vector<std::string> connectionNames;
    std::vector<std::int32_t> connectionCodes;
    double rotateActionOffsetX = 0.0;
    double rotateActionOffsetY = 0.0;
    double rotateActionOffsetZ = 0.0;
    std::vector<std::string> rotateBaseConnectionNames;
    std::vector<std::int32_t> rotateBaseConnectionCodes;
    bool rotateActionDependent = false;
    double rotateActionBasePointX = 0.0;
    double rotateActionBasePointY = 0.0;
    double rotateActionBasePointZ = 0.0;
    std::int32_t rotateConnectionCode = 0;
    std::string rotateConnectionName;
    double arrayColumnOffset = 0.0;
    double arrayRowOffset = 0.0;
    int lookupRowCount = 0;
    int lookupColumnCount = 0;
    std::vector<std::string> lookupExpressions;
    std::vector<std::vector<std::int32_t>> lookupConnectionCodes;
    std::vector<std::vector<std::string>> lookupConnectionNames;
    std::vector<bool> lookupEntryFlags282;
    std::vector<bool> lookupEntryFlags281;
    bool lookupFlag280 = false;
    int polarStretchPointCount = 0;
    std::vector<double> polarStretchPointCoordinates;
    int polarStretchHandleCount = 0;
    std::vector<std::uint32_t> polarStretchHandles;
    std::vector<std::int16_t> polarStretchHandleShorts;
    int polarStretchCodeCount = 0;
    std::vector<std::int32_t> polarStretchCodes;
    double scaleOffsetX = 0.0;
    double scaleOffsetY = 0.0;
    double scaleOffsetZ = 0.0;
    std::vector<std::string> baseConnectionNames;
    std::vector<std::int32_t> baseConnectionCodes;
    bool scaleDependent = false;
    double scaleBasePointX = 0.0;
    double scaleBasePointY = 0.0;
    double scaleBasePointZ = 0.0;
    std::vector<std::string> scaleConnectionNames;
    std::vector<std::int32_t> scaleConnectionCodes;
    int stretchPointCount = 0;
    std::vector<double> stretchPointCoordinates;
    int handleReferenceCount = 0;
    std::vector<std::uint32_t> handleReferenceHandles;
    std::vector<std::int32_t> handleReferenceIndexCounts;
    std::vector<std::vector<std::int32_t>> handleReferenceIndexes;
    int codeReferenceCount = 0;
    std::vector<std::int32_t> codeReferenceCodes;
    std::vector<std::int32_t> codeReferenceIndexCounts;
    std::vector<std::vector<std::int32_t>> codeReferenceIndexes;
    int adbVersion = 0;
    int dimensionBaseVersion = 0;
    std::string dependencyName;
    int classVersion = 0;
    bool bodyFullyDecoded = false;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  /// FIELD (AcDbField, custom class 516) — typed value with child field +
  /// object references and a CadValue payload.  We mirror the on-wire
  /// DRW_CadValue + ChildValue structs verbatim so the encoder can
  /// round-trip without lossy normalisation.
  struct CadValueRecord {
    int formatFlags = 0;
    int dataType = 0;
    std::uint32_t dataSize = 0;
    int unitType = 0;
    DRW_Variant value;
    std::string formatString;
    std::string valueString;
    std::uint32_t handle = 0;
    std::vector<std::uint8_t> rawData;
  };
  struct FieldChildValueRecord {
    std::string key;
    CadValueRecord value;
  };
  struct FieldRecord {
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string evaluatorId;
    std::string fieldCode;
    std::string formatString;
    int evaluationOptionFlags = 0;
    int filingOptionFlags = 0;
    int fieldStateFlags = 0;
    int evaluationStatusFlags = 0;
    int evaluationErrorCode = 0;
    std::string evaluationErrorMessage;
    CadValueRecord value;
    std::string valueString;
    int valueStringLength = 0;
    std::vector<std::uint32_t> childHandles;
    std::vector<std::uint32_t> objectHandles;
    std::vector<FieldChildValueRecord> childValues;
    std::list<std::list<DRW_Variant>> appData;
    std::vector<std::shared_ptr<DRW_Variant>> extData;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    std::int32_t numReactors = 0;
    std::uint8_t xDictFlag = 0;
    bool hasDsData = false;
    bool typedPayloadComplete = true;
    ReplayState replayState = ReplayState::ReplayAllowed;
  };

  const DwgReadEvidence &dwgReadEvidence() const noexcept { return m_dwgReadEvidence; }

  const DRW_DwgFramePublication *uniqueDwgSourcePublication(std::uint32_t handle) const noexcept {
    if (!m_dwgFramePublicationCoverageComplete) return nullptr;
    const DRW_DwgFramePublication *publication = nullptr;
    for (const auto &candidate : m_dwgFramePublications) {
      if (candidate.m_handle != handle) continue;
      if (publication) return nullptr;
      publication = &candidate;
    }
    if (!publication || !publication->m_hasSourceLocation ||
        (publication->m_sourceOffsetSpace != DRW_DwgFrameOffsetSpace::PhysicalFile &&
         publication->m_sourceOffsetSpace != DRW_DwgFrameOffsetSpace::DecodedBuffer)) return nullptr;
    unsigned count = 0;
    for (const auto &coverage : m_dwgFrameCoverageReport.m_entries) {
      if (coverage.m_handle != handle) continue;
      if (++count != 1u || coverage.m_sourceOffset != publication->m_sourceOffset ||
          coverage.m_sourceMapOrdinal != publication->m_sourceMapOrdinal ||
          coverage.m_sourceOffsetSpace != publication->m_sourceOffsetSpace ||
          coverage.m_disposition != DRW_DwgFrameDisposition::Published || coverage.m_publicationCount != 1u)
        return nullptr;
    }
    return count == 1u ? publication : nullptr;
  }

  const DwgPhysicalSourceReceipt *dwgPhysicalSourceReceipt() const noexcept {
    if (m_dwgPhysicalSourceRejected || !m_dwgPhysicalSourceReceipt || m_sourceDwgVersion != DRW::AC1024 ||
        !m_dwgReadEvidence.eligibleFor(m_sourceDwgVersion)) return nullptr;
    const auto &receipt = *m_dwgPhysicalSourceReceipt;
    const auto matches = [&](std::uint32_t handle, std::uint32_t offset, int type,
                             bool control) {
      const auto *found = uniqueDwgSourcePublication(handle);
      return found && found->m_version == DRW::AC1024 && found->m_sourceOffset == offset &&
          static_cast<std::uint8_t>(found->m_sourceOffsetSpace) == receipt.offsetSpace &&
          found->m_encodedType == type && found->m_resolvedType == type &&
          !found->m_isEntity && !found->m_isCustomClass &&
          (control ? found->m_sourceMapOrdinal == receipt.ordinal &&
                     found->m_carrier == DRW_DwgFramePublication::Carrier::Control
                   : found->m_carrier == DRW_DwgFramePublication::Carrier::Typed ||
                     found->m_carrier == DRW_DwgFramePublication::Carrier::TypedAndRaw);
    };
    return matches(receipt.handle, receipt.offset, DRW::DwgLTypeControlObjectType, true) &&
        matches(receipt.relatedHandle, receipt.relatedOffset, DRW::DwgLTypeObjectType, false)
        ? &receipt : nullptr;
  }

  void clear() {
    m_sourceDwgVersion = DRW::UNKNOWNV;
    m_dwgReadEvidence = {};
    m_dwgReadEvidenceSet = false;
    m_dwgPhysicalSourceReceipt.reset();
    m_dwgPhysicalSourceRejected = false;
    m_rawObjects.clear();
    m_dwgLayerSources.clear();
    m_dwgLayerSourceCaptureFailed = false;
    m_dwgHeaderMaterialSource.reset();
    m_dwgHeaderMaterialSourceFailed = false;
    m_plotRawSources.clear();
    m_plotTypedSources.clear();
    m_dwgFramePublications.clear();
    m_dwgMaterialFrameDeliveries.clear();
    m_dwgMaterialRawDeliveries.clear();
    m_dwgMaterialTypedDeliveries.clear();
    m_dwgPlanarLineSource.reset();
    m_dwgPlanarLineSourceFailed = false;
#ifdef LIBDXFRW_HAS_DWG_AC1024_PLANAR_SOURCE
    m_dwgPlanarFrames.clear();
    m_dwgPlanarFramesComplete = false;
    m_dwgPlanarFramesEnded = false;
    m_dwgPlanarFramesFailed = false;
#endif
    m_dwgMaterialDeliveryFailed = false;
    m_dwgLtypeDeliveryHandles.clear();
    m_dwgLtypeDeliveryFailed = false;
    m_dwgLtypeControlSeen = false;
    m_dwgLtypeControlDeliveryFailed = false;
    m_dwgDictionaryMemberships.clear();
    m_dwgGroupMemberships.clear();
    m_dwgSortEntsMemberships.clear();
    m_dwgFieldListMemberships.clear();
    m_dwgFieldPayloadReceipts.clear();
    m_dwgTypedReferences.clear();
    m_dwgBlockReachabilities.clear();
    m_dwgFramePublicationCoverageComplete = false;
    m_dwgFramePublicationConflicts.clear();
    m_dwgFrameCoverageReport = {};
    m_dwgClassCoverageReport = {};
    m_rawDwgSections.clear();
    m_dxfClasses.clear();
    m_lineTypeNames.clear();
    m_textStyleNames.clear();
    m_lineTypes.clear();
    m_textStyles.clear();
    m_lineTypeTableEntries.clear();
    m_textStyleTableEntries.clear();
    m_layerTableEntries.clear();
    m_layerTableIdentities.clear();
    m_dimStyleTableEntries.clear();
    m_appIdTableEntries.clear();
    m_spaceBlockRecords.clear();
    m_rawDxfObjects.clear();
    m_dxfRootDictionarySource.reset();
    m_dxfFixedGroupDictionarySource.reset();
    m_dxfMaterialDictionarySource.reset();
    m_dxfMaterialDictionarySourceConflict = false;
    m_dxfMaterialLayerSources.clear();
    m_dxfMaterialLayerSourceConflict = false;
    m_dxfMaterialHeaderSourceCaptured = false;
    m_dxfMaterialHeaderSourceConflict = false;
    m_dxfMaterialHeaderSource.reset();
    m_dxfMaterialEntitySources.reset();
    m_dxfMaterialTrueColorFallbacks.clear();
    m_dxfMaterialEntitySourcesConflict = false;
    m_dxfMaterialEntitySourcesComplete = false;
    m_dxfMaterialHeaderSourceVersion = DRW::UNKNOWNV;
#ifdef LIBDXFRW_HAS_DXF_HEADER_MATERIAL_SOURCE_HANDLER
    m_dxfMaterialHeaderPhysicalSource.reset();
#endif
    m_dxfImageDefSources.clear();
    m_dxfImageSources.clear();
    m_dxfRasterSourceBytes = 0;
    m_dxfRasterSourceConflict = false;
    m_dxfDictionarySourceConflict = false;
    m_rawDxfEntities.clear();
    m_rawDxfSections.clear();
    m_views.clear();
    m_ucsRecords.clear();
    m_vports.clear();
    m_vportTableEntries.clear();
    m_viewportEntityHeaders.clear();
    m_lights.clear();
    m_cameras.clear();
    m_lightLists.clear();
    m_dataLinks.clear();
    m_geoMapImages.clear();
    m_layerFilters.clear();
    m_geoPositionMarkers.clear();
    m_sectionObjects.clear();
    m_tvDeviceProperties.clear();
    m_vxControls.clear();
    m_vxTableRecords.clear();
    m_suns.clear();
    m_backgrounds.clear();
    m_materials.clear();
    m_sourceHatchBoundaries.clear();
    m_dxfEntitySourceOwners.clear();
    m_dxfEntitySourceOwnersAvailable = true;
    m_unidentifiedHatchBoundaries.clear();
    m_renderSettings.clear();
    m_sunStudies.clear();
    m_motionPaths.clear();
    m_curvePaths.clear();
    m_pointPaths.clear();
    m_objectPtrs.clear();
    m_partialViewingIndexes.clear();
    m_dbColors.clear();
    m_dimensionAssociations.clear();
    m_evaluationGraphs.clear();
    m_blockRepresentationData.clear();
    m_sections.clear();
    m_modelerGeometry.clear();
    m_surfaceGeometry.clear();
    m_tables.clear();
    m_tableFallbackEntities.clear();
    m_associativeObjects.clear();
    m_associativeEdges.clear();
    m_acshObjects.clear();
    m_mleaders.clear();
    m_mleaderStyles.clear();
    m_detailViewStyles.clear();
    m_sectionViewStyles.clear();
    m_breakData.clear();
    m_breakPointRefs.clear();
    m_groups.clear();
    m_rasterImages.clear();
    m_imageDefinitions.clear();
    m_underlays.clear();
    m_underlayDefinitions.clear();
    m_pointCloudDefinitions.clear();
    m_navisworksModelDefinitions.clear();
    m_navisworksModels.clear();
    m_pointCloudColorMaps.clear();
    m_rasterVariables.clear();
    m_shapes.clear();
    m_ole2Frames.clear();
    m_oleFrames.clear();
    m_oleAmbiguousBlockScope = false;
    m_imageDefinitionReactors.clear();
    m_spatialFilters.clear();
    m_geoData.clear();
    m_tableGeometry.clear();
    m_placeholders.clear();
    m_dictionaries.clear();
    m_xrecords.clear();
    m_layouts.clear();
    m_scales.clear();
    m_objectContextData.clear();
    m_mlineStyles.clear();
    m_wipeoutVariables.clear();
    m_idBuffers.clear();
    m_indexes.clear();
    m_layerIndexes.clear();
    m_spatialIndexes.clear();
    m_dictionaryVars.clear();
    m_dictionariesWithDefault.clear();
    m_sortEntsTables.clear();
    m_fieldLists.clear();
    m_dataTables.clear();
    m_dynamicBlockObjects.clear();
    m_fields.clear();
    m_dataStorages.clear();
    m_csacDocumentOptions.clear();
    m_contextDataManagers.clear();
    m_proxyEntities.clear();
    m_vbaProjects.clear();
    m_plotSettings.clear();
    m_proxyObjects.clear();
    m_familyExposures.clear();
    m_familyExposureCounts.clear();
  }

  void addUnsupportedObject(const DRW_UnsupportedObject &object) {
    RawObjectRecord record;
    record.version = object.m_version;
    record.objectType = object.m_objectType;
    record.handle = object.m_handle;
    record.parentHandle = object.m_parentHandle;
    record.commonLinkEvidence = object.m_commonLinkEvidence;
    record.commonHandleDataValidated =
        drwDwgCommonLinkEvidenceValidated(record.commonLinkEvidence);
    record.reactorHandles = object.m_reactorHandles;
    record.xDictHandle = object.m_xDictHandle;
    record.numReactors = object.m_numReactors;
    record.xDictFlag = object.m_xDictFlag;
    record.blockOwnerHandle = object.m_blockOwnerHandle;
    record.bodyBitSize = object.m_bodyBitSize;
    record.objectOffset = object.m_objectOffset;
    record.objectSize = object.m_objectSize;
    record.isEntity = object.m_isEntity;
    record.isCustomClass = object.m_isCustomClass;
    record.recordName = object.m_recordName;
    record.className = object.m_className;
    record.family =
        rawObjectFamilyFromNames(record.recordName, record.className);
    record.rawBytes = object.m_rawBytes;
    record.typedPayloadValidated = object.m_typedPayloadValidated;
    record.hasDataStorage = object.m_hasDataStorage;
    record.hasClassDefinition = object.m_hasClassDefinition;
    record.classProxyFlag = object.m_classProxyFlag;
    record.classAppName = object.m_classAppName;
    record.classWasProxy = object.m_classWasProxy;
    record.classEntityFlagRaw = object.m_classEntityFlagRaw;
    record.classDwgVersion = object.m_classDwgVersion;
    record.classMaintenanceVersion = object.m_classMaintenanceVersion;
    record.classUnknown1 = object.m_classUnknown1;
    record.classUnknown2 = object.m_classUnknown2;
    if ((record.recordName == "PLOTSETTINGS" || record.className == "AcDbPlotSettings") &&
        record.parentHandle == 0u && record.rawBytes.size() <= 4096u) {
      const auto inserted = m_plotRawSources.emplace(record.handle, record);
      if (!inserted.second)
        inserted.first->second.handle = DRW::NoHandle;
    }
    m_rawObjects.push_back(std::move(record));
  }

  void addDwgAc1024LayerSource(const DRW_UnsupportedObject &raw,
                               std::uint32_t offset, std::uint64_t ordinal,
                               DRW_DwgFrameOffsetSpace space) noexcept {
    if (m_dwgLayerSourceCaptureFailed) return;
    try {
      if (raw.m_version != DRW::AC1024 || raw.m_objectType != 51 || raw.m_isEntity ||
          raw.m_isCustomClass || !raw.m_handle || raw.m_handle == DRW::NoHandle ||
          raw.m_rawBytes.empty() || raw.m_rawBytes.size() > 1024u ||
          !raw.m_bodyBitSize || raw.m_bodyBitSize >= raw.m_rawBytes.size() * 8u ||
          raw.m_reactorHandles.size() > 128u || raw.m_recordName.size() > 128u ||
          raw.m_className.size() > 128u || raw.m_classAppName.size() > 128u ||
          raw.m_objectSize != raw.m_rawBytes.size() || raw.m_objectOffset != offset ||
          (space != DRW_DwgFrameOffsetSpace::PhysicalFile &&
           space != DRW_DwgFrameOffsetSpace::DecodedBuffer) || m_dwgLayerSources.size() >= 3u ||
          m_dwgLayerSources.count(raw.m_handle)) {
        m_dwgLayerSources.clear();
        m_dwgLayerSourceCaptureFailed = true;
        return;
      }
      m_dwgLayerSources.emplace(raw.m_handle,
          DwgLayerSourceRecord{std::make_shared<const DRW_UnsupportedObject>(raw), offset, ordinal, space});
    } catch (...) {
      m_dwgLayerSources.clear();
      m_dwgLayerSourceCaptureFailed = true;
    }
  }

  const std::map<std::uint32_t, DwgLayerSourceRecord> &dwgLayerSources() const {
    return m_dwgLayerSources;
  }
  bool dwgLayerSourceCaptureFailed() const { return m_dwgLayerSourceCaptureFailed; }

  void addDwgAc1024HeaderMaterialSource(std::uint8_t role, std::uint8_t rawRole,
      std::uint8_t size, std::uint32_t target, std::uint64_t wideTarget) noexcept {
    if (m_dwgHeaderMaterialSourceFailed) return;
    if (m_dwgHeaderMaterialSource || role != 5u || rawRole != 5u || size == 0u || size > 4u ||
        target == 0u || target == DRW::NoHandle || wideTarget != target ||
        (size < 4u && size > 0u && target >= (std::uint32_t{1} << (size * 8u)))) {
      m_dwgHeaderMaterialSource.reset();
      m_dwgHeaderMaterialSourceFailed = true;
      return;
    }
    m_dwgHeaderMaterialSource = DwgHeaderMaterialSourceRecord{target, size};
  }
  const std::optional<DwgHeaderMaterialSourceRecord> &dwgHeaderMaterialSource() const {
    return m_dwgHeaderMaterialSource;
  }
  bool dwgHeaderMaterialSourceFailed() const { return m_dwgHeaderMaterialSourceFailed; }
  void invalidateDwgHeaderMaterialSource() noexcept {
    m_dwgHeaderMaterialSource.reset();
    m_dwgHeaderMaterialSourceFailed = true;
  }

  const RawObjectRecord *plotRawSource(std::uint32_t handle) const {
    const auto found = m_plotRawSources.find(handle);
    return found == m_plotRawSources.end() ? nullptr : &found->second;
  }

  const DRW_PlotSettings *plotTypedSource(std::uint32_t handle) const {
    const auto found = m_plotTypedSources.find(handle);
    return found == m_plotTypedSources.end() ? nullptr : &found->second;
  }

  // Bounded callback census for the first 32-frame MATERIAL source profile.
  // Exceeding it changes only candidate eligibility, never normal import.
  void noteDwgMaterialFrameDelivery(std::uint32_t handle) noexcept {
    noteDwgMaterialDelivery(m_dwgMaterialFrameDeliveries, handle, 32u);
  }
  void noteDwgMaterialRawDelivery(std::uint32_t handle) noexcept {
    noteDwgMaterialDelivery(m_dwgMaterialRawDeliveries, handle, 8u);
  }
  void noteDwgMaterialTypedDelivery(std::uint32_t handle, int type, std::uint32_t parent,
                                    const std::string &blockName) noexcept {
    if (m_dwgMaterialDeliveryFailed) return;
    if (!handle || handle == DRW::NoHandle || blockName.size() > 64u ||
        m_dwgMaterialTypedDeliveries.size() >= 15u) {
      m_dwgMaterialDeliveryFailed = true;
      return;
    }
    try {
      if (!m_dwgMaterialTypedDeliveries.emplace(handle, DwgMaterialTypedDelivery{type, parent, blockName}).second)
        m_dwgMaterialDeliveryFailed = true;
    } catch (...) { m_dwgMaterialDeliveryFailed = true; }
  }
  void noteDwgPlanarLineSource(const DwgPlanarLineSource &source, bool valid) noexcept {
    if (m_dwgPlanarLineSourceFailed) return;
    if (!valid || m_dwgPlanarLineSource || !source.handle || source.handle == DRW::NoHandle) {
      m_dwgPlanarLineSource.reset();
      m_dwgPlanarLineSourceFailed = true;
      return;
    }
    m_dwgPlanarLineSource = source;
  }
  const std::optional<DwgPlanarLineSource> &dwgPlanarLineSource() const noexcept { return m_dwgPlanarLineSource; }
  bool dwgPlanarLineSourceFailed() const noexcept { return m_dwgPlanarLineSourceFailed; }
  bool dwgMaterialDeliveryFailed() const noexcept { return m_dwgMaterialDeliveryFailed; }
  const std::set<std::uint32_t> &dwgMaterialFrameDeliveries() const noexcept { return m_dwgMaterialFrameDeliveries; }
  const std::set<std::uint32_t> &dwgMaterialRawDeliveries() const noexcept { return m_dwgMaterialRawDeliveries; }
  const std::map<std::uint32_t, DwgMaterialTypedDelivery> &dwgMaterialTypedDeliveries() const noexcept {
    return m_dwgMaterialTypedDeliveries;
  }

  void noteDwgLtypeControlDelivery(const DRW_DwgFramePublication &publication) noexcept {
    if (publication.m_recordName != "LTYPE_CONTROL" &&
        publication.m_encodedType != DRW::DwgLTypeControlObjectType &&
        publication.m_resolvedType != DRW::DwgLTypeControlObjectType) return;
    if (m_dwgLtypeControlSeen) m_dwgLtypeControlDeliveryFailed = true;
    m_dwgLtypeControlSeen = true;
  }
  void noteDwgLtypeDelivery(const DRW_LType &record) noexcept {
    if (m_dwgLtypeDeliveryFailed) return;
    if (!record.handle || record.handle == DRW::NoHandle || record.name.empty() ||
        m_dwgLtypeDeliveryHandles.size() >= 100000u) {
      m_dwgLtypeDeliveryFailed = true;
      return;
    }
    try {
      if (!m_dwgLtypeDeliveryHandles.insert(record.handle).second)
        m_dwgLtypeDeliveryFailed = true;
    } catch (...) { m_dwgLtypeDeliveryFailed = true; }
  }
  bool dwgLtypeDeliveryFailed() const noexcept { return m_dwgLtypeDeliveryFailed; }
  bool dwgLtypeControlDeliveryFailed() const noexcept { return m_dwgLtypeControlDeliveryFailed; }
  bool dwgLtypeControlSeen() const noexcept { return m_dwgLtypeControlSeen; }
  const std::set<std::uint32_t> &dwgLtypeDeliveryHandles() const noexcept { return m_dwgLtypeDeliveryHandles; }

  void addDwgFramePublication(const DRW_DwgFramePublication &publication) {
    const auto existing = std::find_if(
        m_dwgFramePublications.begin(), m_dwgFramePublications.end(),
        [&publication](const DRW_DwgFramePublication &candidate) {
          return candidate.m_handle == publication.m_handle;
        });
    if (existing == m_dwgFramePublications.end()) {
      m_dwgFramePublications.push_back(publication);
      return;
    }
    if (sameDwgFrameIdentity(*existing, publication) &&
        canMergeDwgFrameCarriers(existing->m_carrier, publication.m_carrier)) {
      existing->m_carrier =
          mergedDwgFrameCarrier(existing->m_carrier, publication.m_carrier);
      return;
    }
    m_dwgFramePublicationCoverageComplete = false;
    if (std::find(m_dwgFramePublicationConflicts.cbegin(),
                  m_dwgFramePublicationConflicts.cend(),
                  publication.m_handle) ==
        m_dwgFramePublicationConflicts.cend()) {
      m_dwgFramePublicationConflicts.push_back(publication.m_handle);
    }
    m_dwgFramePublications.push_back(publication);
  }

  void
  addDwgDictionaryMembership(const DRW_DwgDictionaryMembership &membership) {
    m_dwgDictionaryMemberships.push_back(membership);
  }

  void addDwgDictionaryWithDefaultMembership(
      const DRW_DwgDictionaryWithDefaultMembership &membership) {
    m_dwgDictionaryWithDefaultMemberships.push_back(membership);
  }

  void addDwgGroupMembership(const DRW_DwgGroupMembership &membership) {
    m_dwgGroupMemberships.push_back(membership);
  }

  void addDwgSortEntsMembership(const DRW_DwgSortEntsMembership &membership) {
    m_dwgSortEntsMemberships.push_back(membership);
  }

  void addDwgFieldListMembership(const DRW_DwgFieldListMembership &membership) {
    m_dwgFieldListMemberships.push_back(membership);
  }

  void addDwgFieldPayloadReceipt(const DRW_DwgFieldPayloadReceipt &receipt) {
    m_dwgFieldPayloadReceipts.push_back(receipt);
  }

  void addDwgTypedReference(const DRW_DwgTypedReference &reference) {
    m_dwgTypedReferences.push_back(reference);
  }

  void addDwgBlockReachability(const DRW_DwgBlockReachability &reachability) {
    m_dwgBlockReachabilities.push_back(reachability);
  }

  void addDwgFrameCoverageReport(const DRW_DwgFrameCoverageReport &report) {
    m_dwgFrameCoverageReport = report;
    m_dwgFramePublicationCoverageComplete =
        report.m_status == DRW_DwgFrameCoverageStatus::FinalizedComplete &&
        report.m_complete && m_dwgFramePublicationConflicts.empty();
  }

  void addDwgClassCoverageReport(const DRW_DwgClassCoverageReport &report) {
    m_dwgClassCoverageReport = report;
  }

  void addRawDwgSection(const DRW_RawDwgSection &section) {
    RawDwgSectionRecord record;
    record.name = section.m_name;
    record.version = section.m_version;
    record.data = section.m_data;
    record.encoding = section.m_encoding;
    record.encrypted = section.m_encrypted;
    record.maxSize = section.m_maxSize;
    for (const DataStorageRecord &storage : m_dataStorages) {
      if (storage.name == record.name && storage.version == record.version &&
          (storage.parseFailed || !storage.structurallyValid ||
           !storage.replayAllowed)) {
        record.replayState = ReplayState::ReplayInvalidated;
        break;
      }
    }
    m_rawDwgSections.push_back(std::move(record));
  }

  void addDataStorage(const DRW_DataStorageSection &storage) {
    DataStorageRecord record;
    record.name = storage.m_name;
    record.version = storage.m_version;
    record.segmentIndexEntryCount = storage.segmentIndexEntryCount;
    record.dataIndexSegmentIndex = storage.dataIndexSegmentIndex;
    record.fileSize = storage.fileSize;
    record.sectionByteLength = storage.sectionByteLength;
    record.segmentCount = storage.segments.size();
    record.dataIndexEntryCount = storage.dataIndexEntries.size();
    record.recordCount = storage.records.size();
    record.diagnosticCount = storage.diagnostics.size();
    record.orphanRecordCount = storage.orphanRecordCount;
    record.payloadsRetained = storage.payloadsRetained;
    record.parseFailed = storage.parseFailed;
    record.structurallyValid = storage.structurallyValid;
    record.replayAllowed = storage.replayAllowed;
    record.recordHandles.reserve(storage.records.size());
    for (const DRW_DataStorageRecord &r : storage.records)
      record.recordHandles.push_back(r.handle);
    record.full = storage;
    m_dataStorages.push_back(std::move(record));

    if (storage.parseFailed || !storage.structurallyValid ||
        !storage.replayAllowed) {
      for (RawDwgSectionRecord &raw : m_rawDwgSections) {
        if (raw.name == storage.m_name && raw.version == storage.m_version) {
          raw.replayState = ReplayState::ReplayInvalidated;
        }
      }
    }
  }

  // Retain complete typed modern carriers alongside their raw shells. The
  // typed values are metadata-only until LibreCAD has native object models;
  // same-version raw replay remains authoritative for writing.
  void addCsacDocumentOptions(const DRW_CsacDocumentOptions &data) {
    m_csacDocumentOptions.push_back(data);
    noteFamilyExposure("CSACDOCUMENTOPTIONS", data.handle,
                       static_cast<std::uint32_t>(data.parentHandle),
                       "typed metadata-only carrier");
  }

  void addContextDataManager(const DRW_ContextDataManager &data) {
    m_contextDataManagers.push_back(data);
    noteFamilyExposure("CONTEXTDATAMANAGER", data.handle,
                       static_cast<std::uint32_t>(data.parentHandle),
                       "typed metadata-only carrier");
  }

  void addProxyEntity(const DRW_ProxyEntity &data) {
    m_proxyEntities.push_back(data);
    noteFamilyExposure("ACAD_PROXY_ENTITY", data.handle, data.parentHandle,
                       "typed metadata-only carrier");
  }

  void addVbaProject(const DRW_VbaProject &data) {
    m_vbaProjects.push_back(data);
    noteFamilyExposure("VBA_PROJECT", data.handle,
                       static_cast<std::uint32_t>(data.parentHandle),
                       "typed metadata-only carrier");
  }

  void addPlotSettings(const DRW_PlotSettings &data) {
    if (data.parentHandle == 0u && data.extData.empty() && data.appData.empty()) {
      const auto inserted = m_plotTypedSources.emplace(data.handle, data);
      if (!inserted.second)
        inserted.first->second.handle = DRW::NoHandle;
    }
    m_plotSettings.push_back(data);
    noteFamilyExposure("PLOTSETTINGS", data.handle,
                       static_cast<std::uint32_t>(data.parentHandle),
                       "typed metadata-only carrier");
  }

  void addProxyObject(const DRW_ProxyObject &data) {
    m_proxyObjects.push_back(data);
    noteFamilyExposure("ACAD_PROXY_OBJECT", data.handle,
                       static_cast<std::uint32_t>(data.parentHandle),
                       "typed metadata-only carrier");
  }

  // Slice A2: lossless DXF passthrough store (group-text records captured by
  // the DXF reader's processRawObject/processRawEntity). Kept on the graphic so
  // a read filter and a later write filter share them across a DXF round-trip.
  // Source associations are kept separately from reconstructed hatch loops:
  // the latter can be reordered or edited and cannot yet replay these links.
  // An imported owner is a decoded candidate, not proof of an unambiguous
  // physical record. Duplicate identities and capture overflow fail closed.
  void addDxfEntitySourceOwner(std::uint32_t handle, std::uint32_t owner) {
    if (!m_dxfEntitySourceOwnersAvailable || handle == 0 || handle == DRW::NoHandle)
      return;
    try {
      const auto found = m_dxfEntitySourceOwners.find(handle);
      if (found != m_dxfEntitySourceOwners.end()) {
        found->second = 0;
      } else if (m_dxfEntitySourceOwners.size() == 65536u) {
        m_dxfEntitySourceOwners.clear();
        m_dxfEntitySourceOwnersAvailable = false;
      } else {
        m_dxfEntitySourceOwners.emplace(handle, owner == DRW::NoHandle ? 0u : owner);
      }
    } catch (...) {
      m_dxfEntitySourceOwners.clear();
      m_dxfEntitySourceOwnersAvailable = false;
    }
  }

  bool dxfEntitySourceOwner(std::uint32_t handle, std::uint32_t &owner) const {
    const auto found = m_dxfEntitySourceOwners.find(handle);
    if (!m_dxfEntitySourceOwnersAvailable || found == m_dxfEntitySourceOwners.end() ||
        found->second == 0 || found->second == DRW::NoHandle) return false;
    owner = found->second;
    return true;
  }

  void addSourceHatchBoundaries(std::uint32_t hatch,
                                const std::vector<std::uint32_t> &boundaries) {
    if (hatch == 0 || hatch == DRW::NoHandle) {
      m_unidentifiedHatchBoundaries.insert(boundaries.begin(), boundaries.end());
      return;
    }
    auto &stored = m_sourceHatchBoundaries[hatch];
    for (const auto boundary : boundaries) {
      if (boundary != 0 && boundary != DRW::NoHandle)
        stored.insert(boundary);
    }
  }

  const std::set<std::uint32_t> &unidentifiedHatchBoundaries() const {
    return m_unidentifiedHatchBoundaries;
  }

  bool hasSourceHatchAssociation(std::uint32_t hatch) const {
    return m_sourceHatchBoundaries.count(hatch) != 0;
  }

  bool isSourceHatchBoundary(std::uint32_t hatch,
                             std::uint32_t boundary) const {
    const auto it = m_sourceHatchBoundaries.find(hatch);
    return it != m_sourceHatchBoundaries.end() &&
           it->second.count(boundary) != 0;
  }

  void addRawDxfObject(const DRW_RawDxfObject &object) {
    m_rawDxfObjects.push_back(object);
  }

  // The codec publishes the typed MATERIAL immediately before its raw
  // carrier. Capture only that bounded raw-only source, and fail closed on
  // duplicate identities or allocation failure. This does not admit replay.
  void addDxfRawMaterialSource(const DRW_RawDxfObject &source) {
    if (source.name != "MATERIAL" || m_materials.empty())
      return;
    if (source.handle == 0 || source.handle == DRW::NoHandle) {
      markDxfRawMaterialSourceUnavailable(source.handle);
      return;
    }
    auto &current = m_materials.back();
    if (!current.requiresRawDxfReplay || current.handle != source.handle)
      return;
    // This first source profile is limited to three total materials. The
    // bound also keeps repeated capture attempts from scanning an unbounded
    // list; larger graphs remain outside the replay profile.
    if (m_materials.size() > 3u || source.m_version == DRW::UNKNOWNV ||
        source.groups.size() > 64u || source.rawValues.size() > 64u ||
        (source.hasRawValues && source.rawValues.size() != source.groups.size())) {
      current.rawDxfSourceConflict = true;
      return;
    }
    std::size_t captured = 0;
    for (auto &material : m_materials) {
      if (material.rawDxfSource)
        ++captured;
      if (&material != &current && material.handle == source.handle) {
        material.rawDxfSource.reset();
        material.rawDxfSourceConflict = true;
        current.rawDxfSourceConflict = true;
      }
    }
    if (current.rawDxfSource || current.rawDxfSourceConflict || captured >= 3u) {
      current.rawDxfSource.reset();
      current.rawDxfSourceConflict = true;
      return;
    }
    try {
      current.rawDxfSource = std::make_shared<const DRW_RawDxfObject>(source);
    } catch (...) {
      current.rawDxfSourceConflict = true;
    }
  }

  void markDxfRawMaterialSourceUnavailable(std::uint32_t handle) noexcept {
    if (m_materials.empty())
      return;
    auto &current = m_materials.back();
    if (current.requiresRawDxfReplay && current.handle == handle) {
      current.rawDxfSource.reset();
      current.rawDxfSourceConflict = true;
    }
  }

  void addDxfRootDictionarySource(const DRW_RawDxfObject &source) {
    if (m_dxfRootDictionarySource)
      m_dxfDictionarySourceConflict = true;
    else {
      try {
        m_dxfRootDictionarySource = source;
      } catch (...) {
        m_dxfDictionarySourceConflict = true;
      }
    }
  }

  void addDxfFixedGroupDictionarySource(const DRW_RawDxfObject &source) {
    if (m_dxfFixedGroupDictionarySource)
      m_dxfDictionarySourceConflict = true;
    else {
      try {
        m_dxfFixedGroupDictionarySource = source;
      } catch (...) {
        m_dxfDictionarySourceConflict = true;
      }
    }
  }

  const DRW_RawDxfObject *dxfRootDictionarySource() const {
    return m_dxfDictionarySourceConflict || !m_dxfRootDictionarySource
               ? nullptr : &*m_dxfRootDictionarySource;
  }

  const DRW_RawDxfObject *dxfFixedGroupDictionarySource() const {
    return m_dxfDictionarySourceConflict || !m_dxfFixedGroupDictionarySource
               ? nullptr : &*m_dxfFixedGroupDictionarySource;
  }

  void addDxfMaterialDictionarySource(const DRW_RawDxfObject &source) {
    if (m_dxfMaterialDictionarySource || m_dxfMaterialDictionarySourceConflict) {
      m_dxfMaterialDictionarySource.reset();
      m_dxfMaterialDictionarySourceConflict = true;
      return;
    }
    try {
      m_dxfMaterialDictionarySource = source;
    } catch (...) {
      m_dxfMaterialDictionarySourceConflict = true;
    }
  }

  const DRW_RawDxfObject *dxfMaterialDictionarySource() const {
    return m_dxfMaterialDictionarySourceConflict || !m_dxfMaterialDictionarySource
               ? nullptr : &*m_dxfMaterialDictionarySource;
  }

  void markDxfMaterialLayerSourceUnavailable() {
    m_dxfMaterialLayerSources.clear();
    m_dxfMaterialLayerSourceConflict = true;
  }

  void addDxfMaterialLayerSource(const DRW_RawDxfObject &source) {
    if (m_dxfMaterialLayerSourceConflict || source.handle == 0 ||
        source.handle == DRW::NoHandle || m_dxfMaterialLayerSources.size() >= 32u) {
      markDxfMaterialLayerSourceUnavailable();
      return;
    }
    try {
      if (!m_dxfMaterialLayerSources.emplace(source.handle, source).second)
        markDxfMaterialLayerSourceUnavailable();
    } catch (...) {
      markDxfMaterialLayerSourceUnavailable();
    }
  }

  const DRW_RawDxfObject *dxfMaterialLayerSource(std::uint32_t handle) const {
    if (m_dxfMaterialLayerSourceConflict)
      return nullptr;
    const auto found = m_dxfMaterialLayerSources.find(handle);
    return found == m_dxfMaterialLayerSources.end() ? nullptr : &found->second;
  }

  void beginDxfMaterialEntitySources(bool physical) {
    m_dxfMaterialEntitySources.emplace();
    m_dxfMaterialEntitySourcesConflict = false;
    m_dxfMaterialEntitySourcesComplete = false;
    m_dxfMaterialPhysicalRequested = physical;
    m_dxfMaterialAutomaticReplayCandidate = physical;
    m_dxfMaterialPhysicalEntities = m_dxfMaterialPhysicalBlocks = m_dxfMaterialExpectedBlocks = 0;
    m_dxfMaterialInventoryEntities = m_dxfMaterialInventoryBlocks = 0;
    m_dxfMaterialInventoryVerified = false;
    m_dxfMaterialPhysicalReferences.clear();
    m_dxfMaterialPhysicalRecords.clear();
    m_dxfMaterialPhysicalSimple.clear();
    m_dxfMaterialDeliveredSimple.clear();
    m_dxfMaterialTrueColorFallbacks.clear();
  }

  void expectDxfMaterialPhysicalBlock() { ++m_dxfMaterialExpectedBlocks; }
  bool dxfMaterialPhysicalRequested() const { return m_dxfMaterialPhysicalRequested; }
  void rejectDxfMaterialAutomaticReplay() { m_dxfMaterialAutomaticReplayCandidate = false; }
  bool dxfMaterialAutomaticReplayEligible() const {
    return m_dxfMaterialAutomaticReplayCandidate && m_dxfMaterialEntitySourcesComplete &&
           !m_dxfMaterialEntitySourcesConflict && m_dxfMaterialPhysicalEntities == 1u &&
           !m_dxfMaterialPhysicalSimple.empty() &&
           m_dxfMaterialPhysicalSimple.size() == m_dxfMaterialPhysicalRecords.size();
  }
  using DxfMaterialTrueColorFallbacks = std::map<std::uint32_t, std::pair<int, int>>;
  // An indexed entity with a non-BYLAYER delivered width also needs a
  // temporary observation until its physical appearance has been checked.
  static constexpr int DxfMaterialIndexedWidthMarker = -2;
  void addDxfMaterialTypedColor(std::uint32_t handle, int aci, int rgb, int width) {
    if (!m_dxfMaterialPhysicalRequested || (rgb < 0 && width == -1)) return;
    if (!handle || handle == DRW::NoHandle || m_dxfMaterialTrueColorFallbacks.size() >= 4096u) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    try {
      if (!m_dxfMaterialTrueColorFallbacks.emplace(
              handle, std::make_pair(aci, rgb < 0 ? DxfMaterialIndexedWidthMarker : rgb)).second)
        markDxfMaterialEntitySourcesUnavailable();
    } catch (...) { markDxfMaterialEntitySourcesUnavailable(); }
  }
  void setDxfMaterialTrueColorFallbacks(DxfMaterialTrueColorFallbacks values) {
    m_dxfMaterialTrueColorFallbacks = std::move(values);
  }
  const std::pair<int, int> *dxfMaterialTrueColorFallback(std::uint32_t handle) const {
    const auto found = m_dxfMaterialTrueColorFallbacks.find(handle);
    return found == m_dxfMaterialTrueColorFallbacks.end() ? nullptr : &found->second;
  }
  void addDxfMaterialPhysicalScope(bool block) {
    if (block) ++m_dxfMaterialPhysicalBlocks;
    else ++m_dxfMaterialPhysicalEntities;
  }
  void addDxfMaterialPhysicalRecord(std::size_t begin, std::size_t end) {
    if (!begin || end <= begin || m_dxfMaterialPhysicalRecords.size() >= 65536u) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    try { m_dxfMaterialPhysicalRecords.emplace_back(begin, end); }
    catch (...) { markDxfMaterialEntitySourcesUnavailable(); }
  }
  void verifyDxfMaterialPhysicalInventory(std::size_t entities, std::size_t blocks,
      std::vector<std::pair<std::size_t, std::size_t>> records) {
    if (m_dxfMaterialInventoryVerified || entities > 1u ||
        records.size() != m_dxfMaterialPhysicalRecords.size()) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    std::sort(records.begin(), records.end());
    std::sort(m_dxfMaterialPhysicalRecords.begin(), m_dxfMaterialPhysicalRecords.end());
    if (records != m_dxfMaterialPhysicalRecords ||
        std::adjacent_find(records.begin(), records.end()) != records.end()) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    m_dxfMaterialInventoryEntities = entities;
    m_dxfMaterialInventoryBlocks = blocks;
    m_dxfMaterialInventoryVerified = true;
  }
  void addDxfMaterialPhysicalReference(std::uint32_t source, std::uint32_t target) {
    if (!source || source == DRW::NoHandle || !target || target == DRW::NoHandle ||
        m_dxfMaterialPhysicalReferences.size() >= 4096u) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    try { m_dxfMaterialPhysicalReferences.emplace_back(source, target); }
    catch (...) { markDxfMaterialEntitySourcesUnavailable(); }
  }

  void addDxfMaterialSimpleDelivery(std::uint32_t source, bool block,
                                    DxfMaterialSimpleKind kind, bool physical) {
    if (!m_dxfMaterialPhysicalRequested) return;
    auto &entities = physical ? m_dxfMaterialPhysicalSimple : m_dxfMaterialDeliveredSimple;
    if (!source || source == DRW::NoHandle || entities.size() >= 4096u) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    try { entities.emplace_back(source, block, kind); }
    catch (...) { markDxfMaterialEntitySourcesUnavailable(); }
  }

  void markDxfMaterialEntitySourcesUnavailable() {
    m_dxfMaterialEntitySourcesConflict = true;
  }

  void addDxfMaterialEntitySource(DxfMaterialEntityReference source) {
    if (!m_dxfMaterialEntitySources || m_dxfMaterialEntitySourcesConflict ||
        !source.source || source.source == DRW::NoHandle || !source.target || !source.lineage ||
        source.target == DRW::NoHandle || source.blockName.size() > 1024u ||
        m_dxfMaterialEntitySources->size() >= 4096u) {
      markDxfMaterialEntitySourcesUnavailable();
      return;
    }
    try { m_dxfMaterialEntitySources->push_back(std::move(source)); }
    catch (...) { markDxfMaterialEntitySourcesUnavailable(); }
  }

  void finishDxfMaterialEntitySources() {
    if (!m_dxfMaterialEntitySources || m_dxfMaterialEntitySourcesConflict) return;
    auto &sources = *m_dxfMaterialEntitySources;
    std::sort(sources.begin(), sources.end(), [](const auto &a, const auto &b) { return a.source < b.source; });
    std::sort(m_dxfMaterialPhysicalReferences.begin(), m_dxfMaterialPhysicalReferences.end());
    std::sort(m_dxfMaterialPhysicalSimple.begin(), m_dxfMaterialPhysicalSimple.end());
    std::sort(m_dxfMaterialDeliveredSimple.begin(), m_dxfMaterialDeliveredSimple.end());
    if (!m_dxfMaterialPhysicalRequested || !m_dxfMaterialInventoryVerified ||
        m_dxfMaterialPhysicalEntities != m_dxfMaterialInventoryEntities ||
        m_dxfMaterialPhysicalBlocks != m_dxfMaterialInventoryBlocks ||
        m_dxfMaterialPhysicalBlocks != m_dxfMaterialExpectedBlocks ||
        m_dxfMaterialPhysicalSimple != m_dxfMaterialDeliveredSimple ||
        std::adjacent_find(m_dxfMaterialPhysicalSimple.begin(), m_dxfMaterialPhysicalSimple.end(),
            [](const auto &a, const auto &b) { return std::get<0>(a) == std::get<0>(b); }) != m_dxfMaterialPhysicalSimple.end() ||
        m_dxfMaterialPhysicalReferences.size() != sources.size()) {
      markDxfMaterialEntitySourcesUnavailable(); return;
    }
    for (std::size_t i = 0; i < sources.size(); ++i)
      if ((i && sources[i - 1].source == sources[i].source) ||
          m_dxfMaterialPhysicalReferences[i] != std::make_pair(sources[i].source, sources[i].target)) {
        markDxfMaterialEntitySourcesUnavailable(); return;
      }
    m_dxfMaterialEntitySourcesComplete = true;
  }

  const std::vector<DxfMaterialEntityReference> *dxfMaterialEntitySources() const {
    return m_dxfMaterialEntitySourcesComplete && !m_dxfMaterialEntitySourcesConflict && m_dxfMaterialEntitySources
        ? &*m_dxfMaterialEntitySources : nullptr;
  }

  void addDxfMaterialHeaderSource(DRW::Version version,
                                  std::optional<std::uint32_t> handle) {
    if (m_dxfMaterialHeaderSourceCaptured || version == DRW::UNKNOWNV) {
      m_dxfMaterialHeaderSourceConflict = true;
      return;
    }
    m_dxfMaterialHeaderSourceCaptured = true;
    m_dxfMaterialHeaderSourceVersion = version;
    m_dxfMaterialHeaderSource = handle;
  }

#ifdef LIBDXFRW_HAS_DXF_HEADER_MATERIAL_SOURCE_HANDLER
  void addDxfMaterialHeaderPhysicalSource(const DRW_DxfHeaderMaterialSource &source) {
    if (m_dxfMaterialHeaderPhysicalSource ||
        source.status != DRW_DxfHeaderMaterialSource::Status::Complete ||
        source.version == DRW::UNKNOWNV) {
      m_dxfMaterialHeaderSourceConflict = true;
      return;
    }
    m_dxfMaterialHeaderPhysicalSource = source;
  }

  const DRW_DxfHeaderMaterialSource *dxfMaterialHeaderPhysicalSource() const {
    return !m_dxfMaterialHeaderSourceConflict && m_dxfMaterialHeaderPhysicalSource
        ? &*m_dxfMaterialHeaderPhysicalSource : nullptr;
  }
#endif

  void markDxfMaterialHeaderSourceUnavailable() {
    m_dxfMaterialHeaderSourceConflict = true;
  }

  bool dxfMaterialHeaderSource(DRW::Version version, bool &present,
                               std::uint32_t &handle) const {
    if (!m_dxfMaterialHeaderSourceCaptured || m_dxfMaterialHeaderSourceConflict ||
        m_dxfMaterialHeaderSourceVersion != version)
      return false;
    present = m_dxfMaterialHeaderSource.has_value();
    handle = m_dxfMaterialHeaderSource.value_or(0);
    return true;
  }

  void addDxfRasterSource(std::map<std::uint32_t, DRW_RawDxfObject> &sources,
                          const DRW_RawDxfObject &source, const char *kind) {
    if (m_dxfRasterSourceConflict)
      return;
    const auto maxGroups = source.name == "IMAGEDEF" ? MaxDxfImageDefSourceGroups :
                           source.name == "IMAGE" ? MaxDxfImageSourceGroups : 64u;
    if (source.name != kind || source.handle == 0 || source.handle == DRW::NoHandle ||
        source.m_version == DRW::UNKNOWNV || sources.size() >= MaxDxfRasterSourcesPerKind ||
        source.groups.size() > maxGroups || source.rawValues.size() > maxGroups ||
        (source.hasRawValues && source.rawValues.size() != source.groups.size())) {
      m_dxfRasterSourceConflict = true;
      return;
    }
    std::size_t charge = 0;
#ifdef LIBDXFRW_HAS_DXF_RASTER_SOURCE_HANDLER
    // Bound both maps together, including copied vector elements and payloads.
    // This is logical retained storage, not allocator-capacity or RSS accounting.
    const std::size_t fixed = sizeof(std::pair<const std::uint32_t, DRW_RawDxfObject>) +
        4u * sizeof(void *) + source.groups.size() * sizeof(DRW_Variant) +
        source.rawValues.size() * sizeof(std::string);
    if (m_dxfRasterSourceBytes > MaxDxfRasterSourceBytes ||
        fixed > MaxDxfRasterSourceBytes - m_dxfRasterSourceBytes) {
      m_dxfRasterSourceConflict = true;
      return;
    }
    const std::size_t allowance = std::min<std::size_t>(64u * 1024u,
        MaxDxfRasterSourceBytes - m_dxfRasterSourceBytes - fixed);
    std::size_t remaining = allowance;
    if (source.name.size() >= remaining) {
      m_dxfRasterSourceConflict = true;
      return;
    }
    remaining -= source.name.size() + 1u;
    for (const auto &group : source.groups) {
      std::size_t bytes = 0;
      if (!group.estimateRetainedPayloadBytes(remaining, bytes)) {
        m_dxfRasterSourceConflict = true;
        return;
      }
      remaining -= bytes;
    }
    for (const auto &value : source.rawValues) {
      if (value.size() >= remaining) {
        m_dxfRasterSourceConflict = true;
        return;
      }
      remaining -= value.size() + 1u;
    }
    charge = fixed + allowance - remaining;
#endif
    try {
      if (!sources.emplace(source.handle, source).second)
        m_dxfRasterSourceConflict = true;
      else
        m_dxfRasterSourceBytes += charge;
    } catch (...) {
      m_dxfRasterSourceConflict = true;
    }
  }

  const DRW_RawDxfObject *dxfRasterSource(
      const std::map<std::uint32_t, DRW_RawDxfObject> &sources,
      std::uint32_t handle) const {
    if (m_dxfDictionarySourceConflict || m_dxfRasterSourceConflict || sources.empty())
      return nullptr;
    if (handle == 0)
      return sources.size() == 1u ? &sources.begin()->second : nullptr;
    const auto found = sources.find(handle);
    return found == sources.end() ? nullptr : &found->second;
  }

  void markDxfRasterSourceUnavailable() { m_dxfRasterSourceConflict = true; }

  void addDxfImageDefSource(const DRW_RawDxfObject &source) {
    addDxfRasterSource(m_dxfImageDefSources, source, "IMAGEDEF");
  }

  const DRW_RawDxfObject *dxfImageDefSource(std::uint32_t handle = 0) const {
    return dxfRasterSource(m_dxfImageDefSources, handle);
  }

  void addDxfImageSource(const DRW_RawDxfObject &source) {
    addDxfRasterSource(m_dxfImageSources, source, "IMAGE");
  }

  const DRW_RawDxfObject *dxfImageSource(std::uint32_t handle = 0) const {
    return dxfRasterSource(m_dxfImageSources, handle);
  }

  void addRawDxfEntity(const DRW_RawDxfObject &entity) {
    m_rawDxfEntities.push_back(entity);
  }

  void addRawDxfSection(const DRW_RawDxfSection &section) {
    m_rawDxfSections.push_back(section);
  }

  void addDxfClass(const DRW_Class &cls) { m_dxfClasses.push_back(cls); }

  void addLineTypeName(const DRW_LType &data) {
    if (data.name.empty())
      return;
    m_lineTypeTableEntries[data.name] = data;
    if (data.handle != 0) {
      m_lineTypeNames[data.handle] = data.name;
      m_lineTypes[data.handle] = data;
    }
  }

  void addTextStyleName(const DRW_Textstyle &data) {
    if (data.name.empty() && ((data.flags & 1) == 0 || data.handle == 0))
      return;
    // SHAPEFILE styles legitimately have no name. Keep them in the handle
    // map; a name-keyed map would merge distinct shape files.
    if (!data.name.empty())
      m_textStyleTableEntries[data.name] = data;
    if (data.handle != 0) {
      m_textStyleNames[data.handle] = data.name;
      m_textStyles[data.handle] = data;
    }
  }

  void addLayerTableEntry(const DRW_Layer &data,
                          const std::shared_ptr<const void> &identity = {}) {
    if (!data.name.empty()) {
      m_layerTableEntries[data.name] = data;
      if (identity)
        m_layerTableIdentities[identity] = data.name;
    }
  }

  void addDimStyleTableEntry(const DRW_Dimstyle &data) {
    if (!data.name.empty())
      m_dimStyleTableEntries[data.name] = data;
  }

  void addAppIdTableEntry(const DRW_AppId &data) {
    if (!data.name.empty())
      m_appIdTableEntries[data.name] = data;
  }

  // The model and paper space block records (*Model_Space, *Paper_Space,
  // *Paper_Space0, ...), by source handle. LibreCAD keeps no block for them,
  // but layouts and other objects name them.
  void addSpaceBlockRecord(std::uint32_t handle, const std::string &name) {
    if (handle != 0 && !name.empty())
      m_spaceBlockRecords[handle] = name;
  }
  const std::map<std::uint32_t, std::string> &spaceBlockRecords() const {
    return m_spaceBlockRecords;
  }

  void addView(const DRW_View &view) {
    ViewRecord record;
    record.handle = view.handle;
    record.parentHandle = view.parentHandle;
    record.name = view.name;
    record.size = view.size;
    record.center = view.center;
    record.viewDirectionFromTarget = view.viewDirectionFromTarget;
    record.targetPoint = view.targetPoint;
    record.lensLen = view.lensLen;
    record.frontClippingPlaneOffset = view.frontClippingPlaneOffset;
    record.backClippingPlaneOffset = view.backClippingPlaneOffset;
    record.twistAngle = view.twistAngle;
    record.viewMode = view.viewMode;
    record.renderMode = view.renderMode;
    record.hasUcs = view.hasUCS;
    record.cameraPlottable = view.cameraPlottable;
    record.ucsOrigin = view.ucsOrigin;
    record.ucsXAxis = view.ucsXAxis;
    record.ucsYAxis = view.ucsYAxis;
    record.ucsOrthoType = view.ucsOrthoType;
    record.ucsElevation = view.ucsElevation;
    record.namedUcsHandle = view.namedUCS_ID;
    record.baseUcsHandle = view.baseUCS_ID;
    record.backgroundHandle = view.m_backgroundHandle;
    record.visualStyleHandle = view.m_visualStyleHandle;
    record.sunHandle = view.m_sunHandle;
    record.liveSectionHandle = view.m_liveSectionHandle;
    record.hasUcsHandleRefs =
        record.namedUcsHandle != 0 || record.baseUcsHandle != 0;
    record.hasVisualHandleRefs =
        record.backgroundHandle != 0 || record.visualStyleHandle != 0 ||
        record.sunHandle != 0 || record.liveSectionHandle != 0;
    record.sunResolved =
        record.sunHandle != 0 && findSunByHandle(record.sunHandle) != nullptr;
    record.useDefaultLights = view.m_useDefaultLights;
    record.defaultLightingType = view.m_defaultLightingType;
    record.brightness = view.m_brightness;
    record.contrast = view.m_contrast;
    record.ambientColor = view.m_ambientColor;
    record.appData = view.appData;
    record.extData = copyTableEntryExtData(view.extData);
    record.reactorHandles = view.reactorHandles;
    record.xDictHandle = view.xDictHandle;
    m_views.push_back(record);
    upsertDocumentMapping(documentMappingFromView(record, -1));
  }

  void addUcs(const DRW_UCS &ucs) {
    UcsRecord record;
    record.handle = ucs.handle;
    record.parentHandle = ucs.parentHandle;
    record.name = ucs.name;
    record.origin = ucs.origin;
    record.xAxisDirection = ucs.xAxisDirection;
    record.yAxisDirection = ucs.yAxisDirection;
    record.orthoOrigin = ucs.orthoOrigin;
    record.elevation = ucs.elevation;
    record.orthoType = ucs.orthoType;
    record.appData = ucs.appData;
    record.extData = copyTableEntryExtData(ucs.extData);
    record.reactorHandles = ucs.reactorHandles;
    record.xDictHandle = ucs.xDictHandle;
    m_ucsRecords.push_back(record);
    upsertDocumentMapping(documentMappingFromUcs(record, -1));
    refreshDocumentMappingUnresolvedReferenceCounts();
  }

  void addVport(const DRW_Vport &vport) {
    VportRecord record;
    record.handle = vport.handle;
    record.parentHandle = vport.parentHandle;
    record.name = vport.name;
    record.center = vport.center;
    record.viewTarget = vport.viewTarget;
    record.viewDirection = vport.viewDir;
    record.height = vport.height;
    record.ratio = vport.ratio;
    record.viewMode = vport.viewMode;
    record.grid = vport.grid;
    record.snap = vport.snap;
    record.gridBehavior = vport.gridBehavior;
    record.backgroundHandle = vport.backgroundHandle;
    record.visualStyleHandle = vport.visualStyleHandle;
    record.sunHandle = vport.m_sunHandle;
    record.namedUcsHandle = vport.namedUcsHandle;
    record.baseUcsHandle = vport.baseUcsHandle;
    record.appData = vport.appData;
    record.extData = copyTableEntryExtData(vport.extData);
    record.reactorHandles = vport.reactorHandles;
    record.xDictHandle = vport.xDictHandle;
    m_vports.push_back(record);
    if (!vport.name.empty())
      m_vportTableEntries[vport.name] = vport;
    upsertDocumentMapping(documentMappingFromVport(record, -1));
  }

  void addVxControl(const DRW_VxControl &control) {
    VxControlRecord record;
    record.handle = control.handle;
    record.parentHandle = static_cast<std::uint32_t>(control.parentHandle);
    record.appData = control.appData;
    record.extData = copyTableEntryExtData(control.extData);
    record.classVersion = control.classVersion;
    record.flags = control.flags;
    record.recordHandles = control.recordHandles;
    record.rawData = control.dwgRawData();
    record.rawDataBitSize = control.dwgRawDataBitSize();
    record.rawDataVersion = control.dwgRawDataVersion();
    record.rawDataValid = control.hasDwgRawData();
    record.reactorHandles = control.reactorHandles;
    record.xDictHandle = control.xDictHandle;
    record.numReactors = control.reactorCount();
    record.xDictFlag = control.extensionDictionaryFlag();
    record.hasDsData = control.hasDataStorageBinaryData();
    m_vxControls.push_back(std::move(record));
  }

  void addViewportEntityHeader(const DRW_ViewportEntityHeader &header) {
    ViewportEntityHeaderRecord record;
    record.handle = header.handle;
    record.parentHandle = static_cast<std::uint32_t>(header.parentHandle);
    record.name = header.name;
    record.flags = header.flags;
    record.isOn = header.isOn;
    record.xrefBlockHandle = header.xrefBlockHandle;
    record.viewportEntityHandle = header.viewportEntityHandle;
    record.previousViewportEntityHeaderHandle =
        header.previousViewportEntityHeaderHandle;
    record.reactorHandles = header.reactorHandles;
    record.xDictHandle = header.xDictHandle;
    record.numReactors = header.reactorCount();
    record.xDictFlag = header.extensionDictionaryFlag();
    record.hasDsData = header.hasDataStorageBinaryData();
    m_viewportEntityHeaders.push_back(std::move(record));
  }

  void addVxTableRecord(const DRW_VxTableRecord &tableRecord) {
    VxTableRecordRecord record;
    record.handle = tableRecord.handle;
    record.parentHandle = static_cast<std::uint32_t>(tableRecord.parentHandle);
    record.appData = tableRecord.appData;
    record.extData = copyTableEntryExtData(tableRecord.extData);
    record.name = tableRecord.name;
    record.classVersion = tableRecord.classVersion;
    record.flags = tableRecord.flags;
    record.rawData = tableRecord.dwgRawData();
    record.rawDataBitSize = tableRecord.dwgRawDataBitSize();
    record.rawDataVersion = tableRecord.dwgRawDataVersion();
    record.rawDataValid = tableRecord.hasDwgRawData();
    record.reactorHandles = tableRecord.reactorHandles;
    record.xDictHandle = tableRecord.xDictHandle;
    record.numReactors = tableRecord.reactorCount();
    record.xDictFlag = tableRecord.extensionDictionaryFlag();
    record.hasDsData = tableRecord.hasDataStorageBinaryData();
    m_vxTableRecords.push_back(std::move(record));
  }

  void addVisualStyle(const DRW_VisualStyle &visualStyle) {
    VisualStyleRecord record;
    record.handle = visualStyle.handle;
    record.parentHandle = visualStyle.parentHandle;
    record.appData = visualStyle.appData;
    record.extData = copyTableEntryExtData(visualStyle.extData);
    record.name = visualStyle.name;
    record.description = visualStyle.desc;
    record.type = visualStyle.type;
    record.body = visualStyle.m_body;
    record.bodyDecoded = visualStyle.m_bodyDecoded;
    record.reactorHandles = visualStyle.reactorHandles;
    record.xDictHandle = visualStyle.xDictHandle;
    record.numReactors = visualStyle.reactorCount();
    record.xDictFlag = visualStyle.extensionDictionaryFlag();
    record.hasDsData = visualStyle.hasDataStorageBinaryData();
    m_visualStyles.push_back(record);
    refreshDocumentMappingUnresolvedReferenceCounts();
  }

  void addLight(const DRW_Light &light) {
    LightRecord record;
    record.handle = light.handle;
    record.parentHandle = light.parentHandle;
    record.classVersion = light.m_classVersion;
    record.name = light.m_name;
    record.type = light.m_type;
    record.status = light.m_status;
    record.color = light.m_color;
    record.plotGlyph = light.m_plotGlyph;
    record.intensity = light.m_intensity;
    record.position = light.m_position;
    record.target = light.m_target;
    record.attenuationType = light.m_attenuationType;
    record.useAttenuationLimits = light.m_useAttenuationLimits;
    record.attenuationStartLimit = light.m_attenuationStartLimit;
    record.attenuationEndLimit = light.m_attenuationEndLimit;
    record.hotspotAngle = light.m_hotspotAngle;
    record.falloffAngle = light.m_falloffAngle;
    record.castShadows = light.m_castShadows;
    record.shadowType = light.m_shadowType;
    record.shadowMapSize = light.m_shadowMapSize;
    record.shadowMapSoftness = light.m_shadowMapSoftness;
    record.hasPhotometricData = light.m_hasPhotometricData;
    record.hasWebFile = light.m_hasWebFile;
    record.webFile = light.m_webFile;
    record.physicalIntensityMethod = light.m_physicalIntensityMethod;
    record.physicalIntensity = light.m_physicalIntensity;
    record.illuminanceDistance = light.m_illuminanceDistance;
    record.lampColorType = light.m_lampColorType;
    record.lampColorTemperature = light.m_lampColorTemperature;
    record.lampColorPreset = light.m_lampColorPreset;
    record.webRotation = light.m_webRotation;
    record.extendedLightShape = light.m_extendedLightShape;
    record.extendedLightLength = light.m_extendedLightLength;
    record.extendedLightWidth = light.m_extendedLightWidth;
    record.extendedLightRadius = light.m_extendedLightRadius;
    m_lights.push_back(record);
  }

  void addCamera(const DRW_Camera &camera) {
    CameraRecord record;
    record.handle = camera.handle;
    record.parentHandle = camera.parentHandle;
    record.viewHandle = camera.m_viewHandle;
    record.extData = camera.extData;
    m_cameras.push_back(record);
  }

  void addLightList(const DRW_LightList &lightList) {
    LightListRecord record;
    record.handle = lightList.handle;
    record.parentHandle = static_cast<std::uint32_t>(lightList.parentHandle);
    record.classVersion = lightList.m_classVersion;
    record.lightCount = lightList.m_lightCount;
    record.lights.reserve(lightList.m_lights.size());
    for (const DRW_LightListEntry &light : lightList.m_lights) {
      LightListEntryRecord entry;
      entry.handle = light.m_handle;
      entry.name = light.m_name;
      record.lights.push_back(std::move(entry));
    }
    record.appData = lightList.appData;
    record.extData = copyTableEntryExtData(lightList.extData);
    record.reactorHandles = lightList.reactorHandles;
    record.xDictHandle = lightList.xDictHandle;
    record.numReactors = lightList.reactorCount();
    record.xDictFlag = lightList.extensionDictionaryFlag();
    record.hasDsData = lightList.hasDataStorageBinaryData();
    m_lightLists.push_back(std::move(record));
  }

  void addLayerFilter(const DRW_LayerFilter &layerFilter) {
    LayerFilterRecord record;
    record.handle = layerFilter.handle;
    record.parentHandle = static_cast<std::uint32_t>(layerFilter.parentHandle);
    record.nameCount = layerFilter.m_nameCount;
    record.names.reserve(layerFilter.m_names.size());
    for (const std::string &name : layerFilter.m_names)
      record.names.push_back(name);
    m_layerFilters.push_back(std::move(record));
  }

  void addDataLink(const DRW_DataLink &dataLink) {
    DataLinkRecord record;
    record.handle = dataLink.handle;
    record.parentHandle = static_cast<std::uint32_t>(dataLink.parentHandle);
    record.dataAdapter = dataLink.m_dataAdapter;
    record.description = dataLink.m_description;
    record.tooltip = dataLink.m_tooltip;
    record.connectionString = dataLink.m_connectionString;
    record.option = dataLink.m_option;
    record.updateOption = dataLink.m_updateOption;
    record.value92 = dataLink.m_value92;
    record.year = dataLink.m_year;
    record.month = dataLink.m_month;
    record.day = dataLink.m_day;
    record.hour = dataLink.m_hour;
    record.minute = dataLink.m_minute;
    record.seconds = dataLink.m_seconds;
    record.milliseconds = dataLink.m_milliseconds;
    record.pathOption = dataLink.m_pathOption;
    record.value93 = dataLink.m_value93;
    record.updateStatus = dataLink.m_updateStatus;
    record.customDataCount = dataLink.m_customDataCount;
    record.customData.reserve(dataLink.m_customData.size());
    for (const DRW_DataLinkCustomData &custom : dataLink.m_customData) {
      DataLinkCustomDataRecord entry;
      entry.targetHandle = custom.m_targetHandle;
      entry.text = custom.m_text;
      record.customData.push_back(std::move(entry));
    }
    record.hardOwnerHandle = dataLink.m_hardOwnerHandle;
    m_dataLinks.push_back(std::move(record));
  }

  void addGeoMapImage(const DRW_GeoMapImage &image) {
    GeoMapImageRecord record;
    record.handle = image.handle;
    record.parentHandle = static_cast<std::uint32_t>(image.parentHandle);
    record.classVersion = image.m_classVersion;
    record.insertionPoint = image.m_insertionPoint;
    record.imageSize = image.m_imageSize;
    record.displayProps = image.m_displayProps;
    record.clipping = image.m_clipping;
    record.brightness = image.m_brightness;
    record.contrast = image.m_contrast;
    record.fade = image.m_fade;
    m_geoMapImages.push_back(std::move(record));
  }

  void addGeoPositionMarker(const DRW_GeoPositionMarker &marker) {
    GeoPositionMarkerRecord record;
    record.handle = marker.handle;
    record.parentHandle = marker.parentHandle;
    record.classVersion = marker.m_classVersion;
    record.position = marker.m_position;
    record.radius = marker.m_radius;
    record.notes = marker.m_notes;
    record.landingGap = marker.m_landingGap;
    record.mtextVisible = marker.m_mtextVisible;
    record.textAlignment = marker.m_textAlignment;
    record.enableFrameText = marker.m_enableFrameText;
    if (marker.mtext != nullptr) {
      record.embeddedMText = std::make_shared<DRW_MText>(*marker.mtext);
    }
    record.extData = marker.extData;
    m_geoPositionMarkers.push_back(std::move(record));
  }

  void addSectionObject(const DRW_SectionObject &section) {
    SectionObjectRecord record;
    record.handle = section.handle;
    record.parentHandle = section.parentHandle;
    record.state = section.m_state;
    record.flags = section.m_flags;
    record.name = section.m_name;
    record.vertDir = section.m_vertDir;
    record.topHeight = section.m_topHeight;
    record.bottomHeight = section.m_bottomHeight;
    record.indicatorAlpha = section.m_indicatorAlpha;
    record.indicatorColor = section.m_indicatorColor;
    record.verts = section.m_verts;
    record.blVerts = section.m_blVerts;
    record.sectionSettingsHandle = section.m_sectionSettingsHandle;
    record.extData = section.extData;
    m_sectionObjects.push_back(std::move(record));
  }

  void addTvDeviceProperties(const DRW_TvDeviceProperties &properties) {
    TvDevicePropertiesRecord record;
    record.handle = properties.handle;
    record.parentHandle = static_cast<std::uint32_t>(properties.parentHandle);
    record.flags = properties.flags;
    record.maxRegenThreads = properties.maxRegenThreads;
    record.useLutPalette = properties.useLutPalette;
    record.alternateHighlight = properties.alternateHighlight;
    record.alternateHighlightColor = properties.alternateHighlightColor;
    record.geometryShaderUsage = properties.geometryShaderUsage;
    record.blendingMode = properties.blendingMode;
    record.antialiasingLevel = properties.antialiasingLevel;
    record.valueBd2 = properties.valueBd2;
    record.appData = properties.appData;
    record.extData = copyTableEntryExtData(properties.extData);
    record.reactorHandles = properties.reactorHandles;
    record.xDictHandle = properties.xDictHandle;
    record.numReactors = properties.reactorCount();
    record.xDictFlag = properties.extensionDictionaryFlag();
    record.hasDsData = properties.hasDataStorageBinaryData();
    m_tvDeviceProperties.push_back(std::move(record));
  }

  void addSun(const DRW_Sun &sun) {
    SunRecord record;
    record.handle = sun.handle;
    record.parentHandle = sun.parentHandle;
    record.appData = sun.appData;
    record.extData = copyTableEntryExtData(sun.extData);
    record.classVersion = sun.m_classVersion;
    record.isOn = sun.m_isOn;
    record.color = sun.m_color;
    record.intensity = sun.m_intensity;
    record.hasShadow = sun.m_hasShadow;
    record.julianDay = sun.m_julianDay;
    record.milliseconds = sun.m_milliseconds;
    record.isDaylightSavings = sun.m_isDaylightSavings;
    record.shadowType = sun.m_shadowType;
    record.shadowMapSize = sun.m_shadowMapSize;
    record.shadowSoftness = sun.m_shadowSoftness;
    record.reactorHandles = sun.reactorHandles;
    record.xDictHandle = sun.xDictHandle;
    record.numReactors = sun.reactorCount();
    record.xDictFlag = sun.extensionDictionaryFlag();
    record.hasDsData = sun.hasDataStorageBinaryData();
    m_suns.push_back(record);
    for (ViewRecord &view : m_views) {
      if (view.sunHandle == record.handle)
        view.sunResolved = true;
    }
    refreshDocumentMappingUnresolvedReferenceCounts();
  }

  void addBackground(const DRW_Background &background) {
    BackgroundRecord record;
    record.handle = background.handle;
    record.parentHandle = background.parentHandle;
    record.appData = background.appData;
    record.extData = copyTableEntryExtData(background.extData);
    record.kind = background.m_kind;
    record.classVersion = background.m_classVersion;
    record.solidColor = background.m_solidColor;
    record.colorTop = background.m_colorTop;
    record.colorMiddle = background.m_colorMiddle;
    record.colorBottom = background.m_colorBottom;
    record.horizon = background.m_horizon;
    record.height = background.m_height;
    record.rotation = background.m_rotation;
    record.colorSkyZenith = background.m_colorSkyZenith;
    record.colorSkyHorizon = background.m_colorSkyHorizon;
    record.colorUndergroundHorizon = background.m_colorUndergroundHorizon;
    record.colorUndergroundAzimuth = background.m_colorUndergroundAzimuth;
    record.colorNear = background.m_colorNear;
    record.colorFar = background.m_colorFar;
    record.fileName = background.m_fileName;
    record.fitToScreen = background.m_fitToScreen;
    record.maintainAspect = background.m_maintainAspect;
    record.useTiling = background.m_useTiling;
    record.offset = background.m_offset;
    record.scale = background.m_scale;
    record.iblName = background.m_iblName;
    record.enabled = background.m_enabled;
    record.displayImage = background.m_displayImage;
    record.secondaryBackgroundHandle = background.m_secondaryBackgroundHandle;
    record.sunHandle = background.m_sunHandle;
    record.reactorHandles = background.reactorHandles;
    record.xDictHandle = background.xDictHandle;
    record.numReactors = background.reactorCount();
    record.xDictFlag = background.extensionDictionaryFlag();
    record.hasDsData = background.hasDataStorageBinaryData();
    m_backgrounds.push_back(std::move(record));
  }

  template <typename Material>
  static auto materialRequiresRawDxfReplay(const Material &material, int)
      -> decltype(material.requiresRawDxfMaterialReplay(), bool()) {
    return material.requiresRawDxfMaterialReplay();
  }

  template <typename Material>
  static bool materialRequiresRawDxfReplay(const Material &, long) {
    return false; // Bundled codecs without the optional raw-only marker.
  }

  template <typename Material>
  static auto captureDefaultDwgMaterial(const Material &material, int)
      -> decltype(material.hasCompleteDwgSemanticFields(), std::shared_ptr<const DRW_Material>{}) {
    const bool defaultName = material.m_name == "Global" || material.m_name == "ByLayer" ||
                             material.m_name == "ByBlock";
    if (!defaultName || !material.hasDwgRawData() ||
        material.dwgRawData().size() > 4096u || !material.m_description.empty() ||
        material.name.size() > 256u || !material.appData.empty() || !material.extData.empty() ||
        material.reactorHandles.size() > 16u || !material.pendingAppIdResolutions.empty() ||
        !material.pendingLayerRefResolutions.empty() || !material.m_diffuseMapFileName.empty() ||
        !material.m_specularMapFileName.empty() || !material.m_reflectionMapFileName.empty() ||
        !material.m_opacityMapFileName.empty() || !material.m_bumpMapFileName.empty() ||
        !material.m_refractionMapFileName.empty() || !material.m_normalMapFileName.empty()) return {};
    return std::make_shared<const DRW_Material>(material);
  }

  template <typename Material>
  static std::shared_ptr<const DRW_Material> captureDefaultDwgMaterial(const Material &, long) {
    return {}; // Bundled codecs without complete DWG material fields.
  }

  void addMaterial(const DRW_Material &material) {
    MaterialRecord record;
    record.requiresRawDxfReplay = materialRequiresRawDxfReplay(material, 0);
    record.handle = material.handle;
    record.parentHandle = material.parentHandle;
    record.name = material.m_name;
    record.description = material.m_description;
    record.appData = material.appData;
    record.extData = copyTableEntryExtData(material.extData);
    record.reactorHandles = material.reactorHandles;
    record.xDictHandle = material.xDictHandle;
    record.numReactors = material.reactorCount();
    record.xDictFlag = material.extensionDictionaryFlag();
    record.hasDsData = material.hasDataStorageBinaryData();
    record.rawData = material.dwgRawData();
    record.rawDataBitSize = material.dwgRawDataBitSize();
    record.rawDataVersion = material.dwgRawDataVersion();
    record.rawDataValid = material.hasDwgRawData();
    if (m_materials.size() < 3u)
      record.dwgMaterialSnapshot = captureDefaultDwgMaterial(material, 0);
    m_materials.push_back(std::move(record));
  }

  void addRenderSettings(const DRW_RenderSettings &settings) {
    RenderSettingsRecord record;
    record.handle = settings.handle;
    record.parentHandle = settings.parentHandle;
    record.appData = settings.appData;
    record.extData = copyTableEntryExtData(settings.extData);
    record.kind = settings.m_kind;
    record.classVersion = settings.m_classVersion;
    record.name = settings.m_name;
    record.longs = settings.m_longs;
    record.strings = settings.m_strings;
    record.bools = settings.m_bools;
    record.shorts = settings.m_shorts;
    record.bytes = settings.m_bytes;
    record.doubles = settings.m_doubles;
    record.fogEnabled = settings.m_fogEnabled;
    record.fogBackgroundEnabled = settings.m_fogBackgroundEnabled;
    record.backfacesEnabled = settings.m_backfacesEnabled;
    record.environmentImageEnabled = settings.m_environmentImageEnabled;
    record.environmentImageFilename = settings.m_environmentImageFilename;
    record.description = settings.m_description;
    record.displayIndex = settings.m_displayIndex;
    record.hasPredefined = settings.m_hasPredefined;
    record.hasPredefinedPresent = settings.m_hasPredefinedPresent;
    record.fogColorR = settings.m_fogColorR;
    record.fogColorG = settings.m_fogColorG;
    record.fogColorB = settings.m_fogColorB;
    record.fogDensityNear = settings.m_fogDensityNear;
    record.fogDensityFar = settings.m_fogDensityFar;
    record.fogDistanceNear = settings.m_fogDistanceNear;
    record.fogDistanceFar = settings.m_fogDistanceFar;
    record.procedure = settings.m_procedure;
    record.destination = settings.m_destination;
    record.reactorHandles = settings.reactorHandles;
    record.xDictHandle = settings.xDictHandle;
    record.numReactors = settings.reactorCount();
    record.xDictFlag = settings.extensionDictionaryFlag();
    record.hasDsData = settings.hasDataStorageBinaryData();
    record.rawData = settings.dwgRawData();
    record.rawDataBitSize = settings.dwgRawDataBitSize();
    record.rawDataVersion = settings.dwgRawDataVersion();
    record.rawDataValid = settings.hasDwgRawData();
    m_renderSettings.push_back(std::move(record));
  }

  void addSunStudy(const DRW_SunStudy &study) {
    SunStudyRecord record;
    record.handle = study.handle;
    record.parentHandle = study.parentHandle;
    record.appData = study.appData;
    record.extData = copyTableEntryExtData(study.extData);
    record.classVersion = study.m_classVersion;
    record.setupName = study.m_setupName;
    record.description = study.m_description;
    record.sheetSetName = study.m_sheetSetName;
    record.sheetSubsetName = study.m_sheetSubsetName;
    record.outputType = study.m_outputType;
    record.useSubset = study.m_useSubset;
    record.selectDatesFromCalendar = study.m_selectDatesFromCalendar;
    record.selectRangeOfDates = study.m_selectRangeOfDates;
    record.lockViewports = study.m_lockViewports;
    record.labelViewports = study.m_labelViewports;
    record.startTime = study.m_startTime;
    record.endTime = study.m_endTime;
    record.interval = study.m_interval;
    record.shadePlotType = study.m_shadePlotType;
    record.viewportCount = study.m_viewportCount;
    record.rowCount = study.m_rowCount;
    record.columnCount = study.m_columnCount;
    record.spacing = study.m_spacing;
    record.dates = study.m_dates;
    record.hours = study.m_hours;
    record.pageSetupWizardHandle = study.m_pageSetupWizardHandle;
    record.viewHandle = study.m_viewHandle;
    record.visualStyleHandle = study.m_visualStyleHandle;
    record.textStyleHandle = study.m_textStyleHandle;
    record.reactorHandles = study.reactorHandles;
    record.xDictHandle = study.xDictHandle;
    record.numReactors = study.reactorCount();
    record.xDictFlag = study.extensionDictionaryFlag();
    record.hasDsData = study.hasDataStorageBinaryData();
    m_sunStudies.push_back(std::move(record));
  }

  void addMotionPath(const DRW_MotionPath &path) {
    MotionPathRecord record;
    record.handle = path.handle;
    record.parentHandle = path.parentHandle;
    record.appData = path.appData;
    record.extData = copyTableEntryExtData(path.extData);
    record.classVersion = path.m_classVersion;
    record.cameraPathHandle = path.m_cameraPathHandle;
    record.targetPathHandle = path.m_targetPathHandle;
    record.viewTableHandle = path.m_viewTableHandle;
    record.frames = path.m_frames;
    record.frameRate = path.m_frameRate;
    record.cornerDeceleration = path.m_cornerDeceleration;
    record.reactorHandles = path.reactorHandles;
    record.xDictHandle = path.xDictHandle;
    record.numReactors = path.reactorCount();
    record.xDictFlag = path.extensionDictionaryFlag();
    record.hasDsData = path.hasDataStorageBinaryData();
    m_motionPaths.push_back(std::move(record));
  }

  void addCurvePath(const DRW_CurvePath &path) {
    CurvePathRecord record;
    record.handle = path.handle;
    record.parentHandle = path.parentHandle;
    record.appData = path.appData;
    record.extData = copyTableEntryExtData(path.extData);
    record.classVersion = path.m_classVersion;
    record.entityHandle = path.m_entityHandle;
    record.reactorHandles = path.reactorHandles;
    record.xDictHandle = path.xDictHandle;
    record.numReactors = path.reactorCount();
    record.xDictFlag = path.extensionDictionaryFlag();
    record.hasDsData = path.hasDataStorageBinaryData();
    m_curvePaths.push_back(std::move(record));
  }

  void addPointPath(const DRW_PointPath &path) {
    PointPathRecord record;
    record.handle = path.handle;
    record.parentHandle = path.parentHandle;
    record.appData = path.appData;
    record.extData = copyTableEntryExtData(path.extData);
    record.classVersion = path.m_classVersion;
    record.point = path.m_point;
    record.reactorHandles = path.reactorHandles;
    record.xDictHandle = path.xDictHandle;
    record.numReactors = path.reactorCount();
    record.xDictFlag = path.extensionDictionaryFlag();
    record.hasDsData = path.hasDataStorageBinaryData();
    m_pointPaths.push_back(std::move(record));
  }

  void addObjectPtr(const DRW_ObjectPtr &object) {
    ObjectPtrRecord record;
    record.handle = object.handle;
    record.parentHandle = object.parentHandle;
    record.appData = object.appData;
    record.extData = copyTableEntryExtData(object.extData);
    record.reactorHandles = object.reactorHandles;
    record.xDictHandle = object.xDictHandle;
    record.numReactors = object.reactorCount();
    record.xDictFlag = object.extensionDictionaryFlag();
    record.hasDsData = object.hasDataStorageBinaryData();
    m_objectPtrs.push_back(std::move(record));
  }

  void addPartialViewingIndex(const DRW_PartialViewingIndex &index) {
    PartialViewingIndexRecord record;
    record.handle = index.handle;
    record.parentHandle = index.parentHandle;
    record.appData = index.appData;
    record.extData = copyTableEntryExtData(index.extData);
    record.entryCount = index.m_entryCount;
    record.hasEntries = index.m_hasEntries;
    record.entries = index.m_entries;
    record.reactorHandles = index.reactorHandles;
    record.xDictHandle = index.xDictHandle;
    record.numReactors = index.reactorCount();
    record.xDictFlag = index.extensionDictionaryFlag();
    record.hasDsData = index.hasDataStorageBinaryData();
    m_partialViewingIndexes.push_back(std::move(record));
  }

  void addDbColor(const DRW_DbColor &color) {
    DbColorRecord record;
    record.handle = color.handle;
    record.parentHandle = color.parentHandle;
    record.appData = color.appData;
    record.extData = copyTableEntryExtData(color.extData);
    record.reactorHandles = color.reactorHandles;
    record.xDictHandle = color.xDictHandle;
    record.numReactors = color.reactorCount();
    record.xDictFlag = color.extensionDictionaryFlag();
    record.hasDsData = color.hasDataStorageBinaryData();
    record.name = color.name;
    record.rgb = color.rgb;
    record.colorIndex = color.colorIndex;
    record.colorMethod = color.colorMethod;
    record.bookName = color.bookName;
    m_dbColors.push_back(std::move(record));
  }

  void addDimensionAssociation(const DRW_DimensionAssociation &association) {
    DimensionAssociationRecord record;
    record.handle = association.handle;
    record.parentHandle = association.parentHandle;
    record.appData = association.appData;
    record.extData = copyTableEntryExtData(association.extData);
    record.reactorHandles = association.reactorHandles;
    record.xDictHandle = association.xDictHandle;
    record.numReactors = association.reactorCount();
    record.xDictFlag = association.extensionDictionaryFlag();
    record.hasDsData = association.hasDataStorageBinaryData();
    record.dimensionHandle = association.m_dimensionHandle;
    record.associativityFlags = association.m_associativityFlags;
    record.isTransSpace = association.m_isTransSpace;
    record.rotatedDimensionType = association.m_rotatedDimensionType;
    record.osnapRefs = association.m_osnapRefs;
    record.hasUnrepresentableDetail = association.m_hasUnrepresentableDetail;
    m_dimensionAssociations.push_back(std::move(record));
  }

  void addEvaluationGraph(const DRW_EvaluationGraph &graph) {
    EvaluationGraphRecord record;
    record.handle = graph.handle;
    record.parentHandle = graph.parentHandle;
    record.appData = graph.appData;
    record.extData = copyTableEntryExtData(graph.extData);
    record.reactorHandles = graph.reactorHandles;
    record.xDictHandle = graph.xDictHandle;
    record.numReactors = graph.reactorCount();
    record.xDictFlag = graph.extensionDictionaryFlag();
    record.hasDsData = graph.hasDataStorageBinaryData();
    record.value96 = graph.m_value96;
    record.value97 = graph.m_value97;
    record.nodes = graph.m_nodes;
    record.edges = graph.m_edges;
    m_evaluationGraphs.push_back(std::move(record));
  }

  void addBlockRepresentationData(const DRW_BlockRepresentationData &data) {
    BlockRepresentationRecord record;
    record.handle = data.handle;
    record.parentHandle = data.parentHandle;
    record.appData = data.appData;
    record.extData = copyTableEntryExtData(data.extData);
    record.reactorHandles = data.reactorHandles;
    record.xDictHandle = data.xDictHandle;
    record.numReactors = data.reactorCount();
    record.xDictFlag = data.extensionDictionaryFlag();
    record.hasDsData = data.hasDataStorageBinaryData();
    record.flag = data.m_flag;
    record.blockHandle = data.m_blockHandle;
    m_blockRepresentationData.push_back(std::move(record));
  }

  void addSection(const DRW_Section &section) {
    SectionRecord record;
    record.handle = section.handle;
    record.parentHandle = section.parentHandle;
    record.appData = section.appData;
    record.extData = copyTableEntryExtData(section.extData);
    record.reactorHandles = section.reactorHandles;
    record.xDictHandle = section.xDictHandle;
    record.xDictFlag = section.extensionDictionaryFlag();
    record.numReactors = section.reactorCount();
    record.hasDsData = section.hasDataStorageBinaryData();
    record.rawData = section.dwgRawData();
    record.rawDataBitSize = section.dwgRawDataBitSize();
    record.rawDataVersion = section.dwgRawDataVersion();
    record.rawDataValid = section.hasDwgRawData();
    record.kind = section.m_kind;
    record.isLive = section.m_isLive;
    record.sectionCount = section.m_sectionCount;
    record.sectionHandles = section.m_sectionHandles;
    record.classVersion = section.m_classVersion;
    record.sectionType = section.m_sectionType;
    record.generationOptions = section.m_generationOptions;
    record.currentType = section.m_currentType;
    record.typeCount = section.m_typeCount;
    record.types = section.m_types;
    record.sourceHandle = section.m_sourceHandle;
    record.destinationBlockHandle = section.m_destinationBlockHandle;
    record.destinationFileHandle = section.m_destinationFileHandle;
    record.destinationFile = section.m_destinationFile;
    m_sections.push_back(std::move(record));
  }

  // ── Cross-read parity: metadata-only family exposure (PR-4a/4c/5) ─────
  // Lightweight sidecar for families that must not silently drop on import.
  // No document geometry (point cloud / Navisworks stay metadata-only).
  struct FamilyExposureRecord {
    std::string family;
    std::uint32_t handle = 0;
    std::uint32_t parentHandle = 0;
    std::string detail;
  };

  void noteFamilyExposure(const std::string &family, std::uint32_t handle,
                          std::uint32_t parentHandle = 0,
                          const std::string &detail = {}) {
    FamilyExposureRecord rec;
    rec.family = family;
    rec.handle = handle;
    rec.parentHandle = parentHandle;
    rec.detail = detail;
    m_familyExposures.push_back(rec);
    m_familyExposureCounts[family] += 1;
  }

  const std::vector<FamilyExposureRecord> &familyExposures() const {
    return m_familyExposures;
  }
  int familyExposureCount(const std::string &family) const {
    auto it = m_familyExposureCounts.find(family);
    return it == m_familyExposureCounts.end() ? 0 : it->second;
  }
  const std::map<std::string, int> &familyExposureCounts() const {
    return m_familyExposureCounts;
  }

  void addModelerGeometry(const DRW_ModelerGeometry &geometry) {
    ModelerGeometryRecord record;
    record.handle = geometry.handle;
    record.parentHandle = geometry.parentHandle;
    record.type = geometry.eType;
    record.modelerVersion = geometry.m_modelerVersion;
    record.bodyBitSize = geometry.m_bodyBitSize;
    record.objectSize = geometry.m_objectSize;
    record.isEmpty = geometry.m_isEmpty;
    record.hasModelerData = geometry.m_hasModelerData;
    record.modelerDataUnknownBit = geometry.m_modelerDataUnknownBit;
    record.hasWireframe = geometry.m_hasWireframe;
    record.hasRawPayload = !geometry.m_rawBytes.empty();
    record.hasDataStorageRecord = geometry.hasDataStorageRecord;
    record.hasDsData = geometry.hasDataStorageBinaryData();
    record.dataStorageHandle = geometry.dataStorageHandle;
    record.dataStorageHandleKey = geometry.dataStorageHandleKey;
    record.dataStorageData = geometry.dataStorageData;
    record.dataStorageSegmentIndex = geometry.dataStorageSegmentIndex;
    record.dataStorageSchemaIndex = geometry.dataStorageSchemaIndex;
    const ModelerPayloadMarker marker =
        geometry.hasDataStoragePayloadMarker
            ? ModelerPayloadMarker{ModelerPayloadKind::Sab,
                                   geometry.dataStoragePayloadMarkerOffset,
                                   geometry.dataStoragePayloadMarkerLength,
                                   "ACIS BinaryFile"}
            : scanModelerPayloadMarker(geometry.m_rawBytes);
    record.payloadKind = marker.kind;
    record.markerOffset = marker.offset;
    record.markerLength = marker.length;
    record.markerText = marker.text;
    record.markerSection = geometry.hasDataStoragePayloadMarker
                               ? ModelerPayloadSection::DataStorage
                               : ModelerPayloadSection::Unknown;
    record.historyHandle = geometry.m_historyHandle;
    record.rawByteCount = geometry.m_rawBytes.size();
    const ModelerRawByteSplit split =
        splitModelerRawBytes(geometry.m_bodyBitSize, record.rawByteCount);
    record.rawByteSplitKnown = split.known;
    record.rawByteSplitConsistent = split.consistent;
    record.rawBodyByteCount = split.bodyByteCount;
    record.rawHandleByteCount = split.handleByteCount;
    if (!geometry.hasDataStoragePayloadMarker) {
      record.markerSection =
          modelerPayloadSectionForMarker(marker, split, record.rawByteCount);
    }
    record.payloadRanges = scanModelerPayloadRanges(
        geometry.m_rawBytes, geometry.m_bodyBitSize, geometry.m_hasWireframe);
    record.rawBytes = geometry.m_rawBytes;
    record.extData = geometry.extData;
    m_modelerGeometry.push_back(std::move(record));
  }

  void addSurface(const DRW_Surface &surface) {
    SurfaceGeometryRecord record;
    record.handle = surface.handle;
    record.parentHandle = surface.parentHandle;
    record.type = surface.eType;
    record.uIsolines = surface.uIsolines;
    record.vIsolines = surface.vIsolines;
    record.modelerFormatVersion = surface.modelerFormatVersion;
    record.acisEmpty = surface.acisEmpty;
    record.acisVersion = surface.acisVersion;
    record.hasDataStorageRecord = surface.hasDataStorageRecord;
    record.hasDsData = surface.hasDataStorageBinaryData();
    record.dataStorageHandle = surface.dataStorageHandle;
    record.dataStorageHandleKey = surface.dataStorageHandleKey;
    record.dataStorageData = surface.dataStorageData;
    record.dataStorageSegmentIndex = surface.dataStorageSegmentIndex;
    record.dataStorageSchemaIndex = surface.dataStorageSchemaIndex;
    const ModelerPayloadMarker marker =
        surface.hasDataStoragePayloadMarker
            ? ModelerPayloadMarker{ModelerPayloadKind::Sab,
                                   surface.dataStoragePayloadMarkerOffset,
                                   surface.dataStoragePayloadMarkerLength,
                                   "ACIS BinaryFile"}
            : scanModelerPayloadMarker(surface.rawAcisData);
    record.payloadKind = marker.kind;
    record.markerOffset = marker.offset;
    record.markerLength = marker.length;
    record.markerText = marker.text;
    if (surface.hasDataStoragePayloadMarker) {
      record.markerSection = ModelerPayloadSection::DataStorage;
    } else if (marker.kind != ModelerPayloadKind::Unknown) {
      record.markerSection = ModelerPayloadSection::Body;
    }
    record.rawAcisData = surface.rawAcisData;
    m_surfaceGeometry.push_back(std::move(record));
  }

  void addMeshPolyline(const DRW_Polyline &polyline,
                       bool fallbackPreviewGenerated) {
    MeshRecord record;
    record.handle = polyline.handle;
    record.parentHandle = polyline.parentHandle;
    record.recordName = "POLYLINE_MESH";
    record.vertexCount = polyline.vertexcount;
    record.faceCount = polyline.facecount;
    record.smoothM = polyline.smoothM;
    record.smoothN = polyline.smoothN;
    record.curveType = polyline.curvetype;
    record.flags = polyline.flags;
    record.preservedVertexCount = polyline.vertlist.size();
    record.fallbackPreviewGenerated = fallbackPreviewGenerated;
    record.rawRangeStatus = meshRawRangeStatus(
        record.vertexCount, record.faceCount, record.preservedVertexCount);
    m_meshes.push_back(std::move(record));
  }

  void addMeshRecord(MeshRecord record) {
    if (record.rawRangeStatus == MeshRawRangeStatus::Unknown) {
      record.rawRangeStatus = meshRawRangeStatus(
          record.vertexCount, record.faceCount, record.preservedVertexCount);
    }
    m_meshes.push_back(std::move(record));
  }

  void addMeshSidecar(MeshSidecarRecord record) {
    m_meshSidecars.push_back(std::move(record));
  }

  void addTableStyle(const DRW_TableStyle &style) {
    TableRecord record;
    record.handle = style.handle;
    record.parentHandle = style.parentHandle;
    record.recordName = style.m_name;
    record.nativeTableStyle = style;
    record.hasDsData = style.hasDataStorageBinaryData();
    record.m_tableFlowDirection = style.m_flowDirection;
    record.m_tableFlags = style.m_flags;
    record.m_tableHorizontalCellMargin = style.m_horizontalCellMargin;
    record.m_tableVerticalCellMargin = style.m_verticalCellMargin;
    record.m_tableUnknownHandle = style.m_unknownHandle;
    collectTableSubrecordRangeSummary(record, style.m_subrecordRanges);
    record.rowStyleCount = style.m_rowStyles.size();
    record.cellStyleCount = style.m_cellStyles.size();
    record.borderCount = style.m_tableCellStyle.m_borders.size();
    collectTableStyleCellHandles(record, style.m_tableCellStyle);
    collectTableStyleCellSummary(record, style.m_tableCellStyle);
    for (const DRW_TableStyleRowStyle &rowStyle : style.m_rowStyles) {
      record.borderCount += rowStyle.m_borders.size();
      collectTableStyleRowHandles(record, rowStyle);
      collectTableStyleRowSummary(record, rowStyle);
    }
    for (const DRW_TableStyleCellStyle &cellStyle : style.m_cellStyles) {
      record.borderCount += cellStyle.m_borders.size();
      collectTableStyleCellHandles(record, cellStyle);
      collectTableStyleCellSummary(record, cellStyle);
    }
    record.textStyleHandleCount = record.textStyleHandles.size();
    record.lineTypeHandleCount = record.lineTypeHandles.size();
    record.m_tableNamedCellStyleCount = record.m_tableStyleNames.size();
    record.titleSuppressed = style.m_titleSuppressed;
    record.headerSuppressed = style.m_headerSuppressed;
    record.semanticParsed = true;
    record.styleResolved = true;
    m_tables.push_back(record);
    for (TableRecord &table : m_tables)
      resolveTableStyle(table, record);
  }

  void addTable(const DRW_Table &table, bool fallbackRendered) {
    TableRecord record;
    record.handle = table.handle;
    record.parentHandle = table.parentHandle;
    record.recordName = "ACAD_TABLE";
    record.rowCount = static_cast<int>(table.m_content.m_rows.size());
    record.columnCount = static_cast<int>(table.m_content.m_columns.size());
    record.tableStyleHandle = table.m_tableStyleHandle != 0
                                  ? table.m_tableStyleHandle
                                  : table.m_content.m_tableStyleHandle;
    populateTableContentSummary(record, table.m_content);
    record.semanticParsed =
        table.m_hasSemanticContent && table.m_semanticContentComplete;
    resolveTableStyle(record);
    record.fallbackRendered = fallbackRendered;
    record.replayState = fallbackRendered ? ReplayState::ReplayReplaced
                                          : ReplayState::ReplayAllowed;
    m_tables.push_back(record);
  }

  void addTableContent(const DRW_TableContentObject &table) {
    TableRecord record;
    record.handle = table.handle;
    record.parentHandle = table.parentHandle;
    record.recordName = "TABLECONTENT";
    record.rowCount = static_cast<int>(table.m_content.m_rows.size());
    record.columnCount = static_cast<int>(table.m_content.m_columns.size());
    record.tableStyleHandle = table.m_content.m_tableStyleHandle;
    populateTableContentSummary(record, table.m_content);
    record.semanticParsed = table.m_parseComplete;
    resolveTableStyle(record);
    record.fallbackRendered = false;
    m_tables.push_back(record);
  }

  void addTableFallbackEntity(const TableFallbackEntityRecord &record) {
    if (record.tableHandle == 0 || record.entityId == 0)
      return;
    m_tableFallbackEntities.push_back(record);
  }

  void
  updateTableFallbackRenderSummary(const TableFallbackRenderSummary &summary) {
    if (summary.tableHandle == 0)
      return;
    for (TableRecord &record : m_tables) {
      if (record.handle != summary.tableHandle)
        continue;
      record.m_fallbackGridEntityCount = summary.gridEntityCount;
      record.m_fallbackTextEntityCount = summary.textEntityCount;
      record.m_fallbackPlaceholderEntityCount = summary.placeholderEntityCount;
      record.m_fallbackUnresolvedTextStyleCount =
          summary.unresolvedTextStyleCount;
      record.m_fallbackClampedDimensionCount = summary.clampedDimensionCount;
      return;
    }
  }

  void addCellStyleMap(const DRW_CellStyleMap &map) {
    CellStyleMapRecord record;
    record.handle = map.handle;
    record.parentHandle = map.parentHandle;
    record.m_cellStyleCount = map.m_cellStyles.size();
    for (const DRW_TableStyleCellStyle &cellStyle : map.m_cellStyles)
      collectCellStyleMapSummary(record, cellStyle);
    collectCellStyleMapSubrecordRangeSummary(record, map.m_subrecordRanges);
    record.m_namedCellStyleCount = record.m_styleNames.size();
    m_cellStyleMaps.push_back(std::move(record));
  }

  void addAssociativeObject(const DRW_AssociativeObject &object) {
    AssociativeRecord record;
    record.handle = object.handle;
    record.parentHandle = object.parentHandle;
    record.recordName = object.m_recordName;
    record.kind = associativeKindFromRecordName(record.recordName);
    record.classVersion = object.m_classVersion;
    record.geometryStatus = object.m_geometryStatus;
    record.owningNetworkHandle = object.m_owningNetworkHandle;
    record.actionBodyHandle = object.m_actionBodyHandle;
    record.actionIndex = object.m_actionIndex;
    record.maxDependencyIndex = object.m_maxDependencyIndex;
    record.dependencyCount = object.m_dependencies.size();
    record.actionCount = object.m_actions.size();
    record.valueParamCount = object.m_valueParamCount;
    record.ownedParamPrefixCount = object.m_ownedParamPrefixCount;
    record.valueParamsParsed = object.m_valueParamsParsed;
    record.actionParamPrefixParsed = object.m_actionParamPrefixParsed;
    record.singleDependencyActionParamParsed =
        object.m_singleDependencyActionParamParsed;
    record.compoundActionParamParsed = object.m_compoundActionParamParsed;
    record.dependencyRefs = object.m_dependencies;
    record.actionRefs = object.m_actions;
    record.ownedParamHandles = object.m_ownedParams;
    record.ownedActionHandles = object.m_ownedActions;
    record.persistentSubentityCount = object.m_persistentSubentityCount;
    record.persistentSubentityHandles = object.m_persistentSubentityHandles;
    record.persistentUnknown0 = object.m_persistentUnknown0;
    record.persistentUnknown2 = object.m_persistentUnknown2;
    record.persistentAssocStepCount = object.m_persistentAssocStepCount;
    record.persistentAssocSubentityCount =
        object.m_persistentAssocSubentityCount;
    record.persistentSteps = object.m_persistentSteps;
    record.persistentSubentityIds = object.m_persistentSubentityIds;
    record.dependencyHandle = object.m_dependencyHandle;
    record.readDependencyHandle = object.m_readDependencyHandle;
    record.writeDependencyHandle = object.m_writeDependencyHandle;
    record.rNodeHandle = object.m_rNodeHandle;
    record.dNodeHandle = object.m_dNodeHandle;
    record.status = object.m_status;
    record.osnapMode = object.m_osnapMode;
    record.parameter = object.m_parameter;
    record.point = object.m_point;
    for (const DRW_AssociativePrefixStatus &prefix : object.m_prefixStatuses) {
      record.prefixStatuses.push_back(makeAssociativePrefixStatus(prefix));
    }
    m_associativeObjects.push_back(std::move(record));
    appendAssociativeEdges(m_associativeObjects.back());
  }

  void addAcShObject(const DRW_AcShHistoryObject &object) {
    AcShRecord record;
    record.handle = object.handle;
    record.parentHandle = object.parentHandle;
    record.recordName = object.m_recordName;
    record.major = object.m_major;
    record.minor = object.m_minor;
    record.ownerHandle = object.m_ownerHandle;
    record.historyNodeId = object.m_historyNodeId;
    record.showHistory = object.m_showHistory;
    record.recordHistory = object.m_recordHistory;
    record.direction = object.m_direction;
    record.draftAngle = object.m_draftAngle;
    record.startDraftDistance = object.m_startDraftDistance;
    record.endDraftDistance = object.m_endDraftDistance;
    record.scaleFactor = object.m_scaleFactor;
    record.twistAngle = object.m_twistAngle;
    record.alignAngle = object.m_alignAngle;
    record.binaryBlob1Bytes = object.m_binaryBlob1.size();
    record.binaryBlob2Bytes = object.m_binaryBlob2.size();
    record.blobBytes =
        object.m_binaryBlob1.size() + object.m_binaryBlob2.size();
    for (const DRW_AssociativePrefixStatus &prefix : object.m_prefixStatuses) {
      record.prefixStatuses.push_back(makeAssociativePrefixStatus(prefix));
    }
    m_acshObjects.push_back(record);
    appendAssociativeEdges(m_acshObjects.back());
  }

  void addMLeader(const DRW_MLeader &mleader) {
    MLeaderRecord record;
    record.handle = mleader.handle;
    record.parentHandle = mleader.parentHandle;
    record.classVersion = mleader.classVersion;
    record.styleHandle = mleader.styleHandle.ref;
    record.overrideFlags = mleader.overrideFlags;
    record.leaderType = mleader.leaderType;
    record.styleContentType = mleader.styleContentType;
    record.leaderLineTypeHandle = mleader.leaderLineTypeHandle.ref;
    record.arrowHeadHandle = mleader.arrowHeadHandle.ref;
    record.textStyleHandle = mleader.styleTextStyleHandle.ref != 0
                                 ? mleader.styleTextStyleHandle.ref
                                 : mleader.context.textStyleHandle.ref;
    record.blockHandle = mleader.styleBlockHandle.ref != 0
                             ? mleader.styleBlockHandle.ref
                             : mleader.context.blockTableRecordHandle.ref;
    record.effectiveContentType = record.styleContentType;
    record.effectiveLeaderType = record.leaderType;
    record.effectiveLeaderLineTypeHandle = record.leaderLineTypeHandle;
    record.effectiveArrowHeadHandle = record.arrowHeadHandle;
    record.effectiveTextStyleHandle = record.textStyleHandle;
    record.effectiveBlockHandle = record.blockHandle;
    resolveMLeaderStyle(record);
    record.rootCount = mleader.context.roots.size();
    for (const DRW_MLeaderRoot &root : mleader.context.roots) {
      record.breakCount += root.breaks.size();
      record.leaderLineCount += root.leaderLines.size();
      for (const DRW_MLeaderLeaderLine &leaderLine : root.leaderLines) {
        record.pointCount += leaderLine.points.size();
        record.breakCount += leaderLine.breaks.size();
      }
    }
    record.columnCount = mleader.context.columnSizes.size();
    record.arrowHeadOverrideCount = mleader.arrowHeads.size();
    record.blockLabelCount = mleader.blockLabels.size();
    record.arrowHeadOverrideHandles.reserve(mleader.arrowHeads.size());
    for (const DRW_MLeader::ArrowHeadEntry &arrowHead : mleader.arrowHeads)
      record.arrowHeadOverrideHandles.push_back(arrowHead.handle.ref);
    record.blockAttributeDefinitionHandles.reserve(mleader.blockLabels.size());
    record.blockLabelTexts.reserve(mleader.blockLabels.size());
    for (const DRW_MLeader::BlockLabelEntry &blockLabel : mleader.blockLabels) {
      record.blockAttributeDefinitionHandles.push_back(
          blockLabel.attDefHandle.ref);
      record.blockLabelTexts.push_back(blockLabel.labelText);
    }
    record.overallScale = mleader.context.overallScale;
    record.landingDistance = mleader.landingDistance;
    record.defaultArrowHeadSize = mleader.defaultArrowHeadSize;
    record.textHeight = mleader.context.textHeight;
    record.landingEnabled = mleader.landingEnabled;
    record.doglegEnabled = mleader.doglegEnabled;
    record.isAnnotative = mleader.isAnnotative;
    record.hasTextLabel = !mleader.context.textLabel.empty();
    record.hasTextContent = mleader.context.hasTextContents;
    record.hasBlockContent = mleader.context.hasContentsBlock;
    m_mleaders.push_back(record);
  }

  void addMLeaderStyle(const DRW_MLeaderStyle &style) {
    MLeaderStyleRecord record;
    record.handle = style.handle;
    record.parentHandle = style.parentHandle;
    record.name = style.name;
    record.appData = style.appData;
    record.extData = copyTableEntryExtData(style.extData);
    record.reactorHandles = style.reactorHandles;
    record.xDictHandle = style.xDictHandle;
    record.numReactors = style.reactorCount();
    record.xDictFlag = style.extensionDictionaryFlag();
    record.hasDsData = style.hasDataStorageBinaryData();
    record.styleVersion = style.styleVersion;
    record.contentType = style.contentType;
    record.drawMLeaderOrder = style.drawMLeaderOrder;
    record.drawLeaderOrder = style.drawLeaderOrder;
    record.maxLeaderPoints = style.maxLeaderPoints;
    record.firstSegmentAngle = style.firstSegmentAngle;
    record.secondSegmentAngle = style.secondSegmentAngle;
    record.leaderType = style.leaderType;
    record.leaderColor = style.leaderColor;
    record.leaderLineTypeHandle = style.leaderLineTypeHandle.ref;
    record.leaderLineWeight = style.leaderLineWeight;
    record.landingEnabled = style.landingEnabled;
    record.landingGap = style.landingGap;
    record.autoIncludeLanding = style.autoIncludeLanding;
    record.landingDistance = style.landingDistance;
    record.description = style.description;
    record.arrowHeadBlockHandle = style.arrowHeadBlockHandle.ref;
    record.textStyleHandle = style.textStyleHandle.ref;
    record.blockHandle = style.blockHandle.ref;
    record.arrowHeadSize = style.arrowHeadSize;
    record.textDefault = style.textDefault;
    record.leftAttachment = style.leftAttachment;
    record.rightAttachment = style.rightAttachment;
    record.textAngleType = style.textAngleType;
    record.textAlignmentType = style.textAlignmentType;
    record.textColor = style.textColor;
    record.textHeight = style.textHeight;
    record.textFrameEnabled = style.textFrameEnabled;
    record.alwaysAlignTextLeft = style.alwaysAlignTextLeft;
    record.alignSpace = style.alignSpace;
    record.blockColor = style.blockColor;
    record.blockScale = style.blockScale;
    record.blockScaleEnabled = style.blockScaleEnabled;
    record.blockRotation = style.blockRotation;
    record.blockRotationEnabled = style.blockRotationEnabled;
    record.blockConnectionType = style.blockConnectionType;
    record.scaleFactor = style.scaleFactor;
    record.propertyChanged = style.propertyChanged;
    record.isAnnotative = style.isAnnotative;
    record.breakSize = style.breakSize;
    record.attachmentDirection = style.attachmentDirection;
    record.topAttachment = style.topAttachment;
    record.bottomAttachment = style.bottomAttachment;
    record.textExtended = style.textExtended;
    m_mleaderStyles.push_back(record);
    resolveDictionaryMLeaderStyleNames();
    for (MLeaderRecord &mleader : m_mleaders)
      resolveMLeaderStyle(mleader, record);
  }

  void addDetailViewStyle(const DRW_DetailViewStyle &style) {
    DetailViewStyleRecord record;
    record.handle = style.handle;
    record.parentHandle = style.parentHandle;
    record.name = style.name;
    record.description = style.m_modelDoc.m_description;
    record.displayName = style.m_modelDoc.m_displayName;
    record.classVersion = style.m_classVersion;
    record.flags = style.m_flags;
    record.identifierStyleHandle = style.m_identifierStyleHandle;
    record.arrowSymbolHandle = style.m_arrowSymbolHandle;
    record.viewLabelTextStyleHandle = style.m_viewLabelTextStyleHandle;
    record.boundaryLineTypeHandle = style.m_boundaryLineTypeHandle;
    record.connectionLineTypeHandle = style.m_connectionLineTypeHandle;
    record.borderLineTypeHandle = style.m_borderLineTypeHandle;
    record.viewLabelPattern = style.m_viewLabelPattern;
    record.identifierHeight = style.m_identifierHeight;
    record.arrowSymbolSize = style.m_arrowSymbolSize;
    record.viewLabelTextHeight = style.m_viewLabelTextHeight;
    m_detailViewStyles.push_back(record);
  }

  void addSectionViewStyle(const DRW_SectionViewStyle &style) {
    SectionViewStyleRecord record;
    record.handle = style.handle;
    record.parentHandle = style.parentHandle;
    record.name = style.name;
    record.description = style.m_modelDoc.m_description;
    record.displayName = style.m_modelDoc.m_displayName;
    record.classVersion = style.m_classVersion;
    record.flags = style.m_flags;
    record.identifierStyleHandle = style.m_identifierStyleHandle;
    record.arrowStartSymbolHandle = style.m_arrowStartSymbolHandle;
    record.arrowEndSymbolHandle = style.m_arrowEndSymbolHandle;
    record.planeLineTypeHandle = style.m_planeLineTypeHandle;
    record.bendLineTypeHandle = style.m_bendLineTypeHandle;
    record.viewLabelTextStyleHandle = style.m_viewLabelTextStyleHandle;
    record.viewLabelPattern = style.m_viewLabelPattern;
    record.hatchPattern = style.m_hatchPattern;
    record.identifierHeight = style.m_identifierHeight;
    record.arrowSymbolSize = style.m_arrowSymbolSize;
    record.viewLabelTextHeight = style.m_viewLabelTextHeight;
    record.hatchScale = style.m_hatchScale;
    record.hatchAngleCount = style.m_hatchAngles.size();
    m_sectionViewStyles.push_back(record);
  }

  void addBreakData(const DRW_BreakData &data) {
    BreakDataRecord record;
    record.handle = data.handle;
    record.parentHandle = data.parentHandle;
    record.dimensionHandle = data.m_dimensionHandle;
    record.pointRefHandles = data.m_pointRefHandles;
    m_breakData.push_back(std::move(record));
  }

  void addBreakPointRef(const DRW_BreakPointRef &data) {
    BreakPointRefRecord record;
    record.handle = data.handle;
    record.parentHandle = data.parentHandle;
    m_breakPointRefs.push_back(record);
  }

  void addGroup(const DRW_Group &group) {
    GroupRecord record;
    record.handle = group.handle;
    record.parentHandle = group.parentHandle;
    record.description = group.m_description;
    record.isUnnamed = group.m_isUnnamed;
    record.selectable = group.m_selectable;
    record.entityHandles = group.m_entityHandles;
    record.appData = group.appData;
    record.extData = copyTableEntryExtData(group.extData);
    record.reactorHandles = group.reactorHandles;
    record.xDictHandle = group.xDictHandle;
    record.numReactors = group.reactorCount();
    record.xDictFlag = group.extensionDictionaryFlag();
    record.hasDsData = group.hasDataStorageBinaryData();
    m_groups.push_back(std::move(record));
  }

  void addImageDefinitionReactor(const DRW_ImageDefinitionReactor &reactor) {
    ImageDefinitionReactorRecord record;
    record.handle = reactor.handle;
    record.parentHandle = reactor.parentHandle;
    record.classVersion = reactor.m_classVersion;
    record.appData = reactor.appData;
    record.extData = copyTableEntryExtData(reactor.extData);
    record.reactorHandles = reactor.reactorHandles;
    record.xDictHandle = reactor.xDictHandle;
    record.numReactors = reactor.reactorCount();
    record.xDictFlag = reactor.extensionDictionaryFlag();
    record.hasDsData = reactor.hasDataStorageBinaryData();
    m_imageDefinitionReactors.push_back(record);
  }

  void addSpatialFilter(const DRW_SpatialFilter &filter) {
    SpatialFilterRecord record;
    record.handle = filter.handle;
    record.parentHandle = filter.parentHandle;
    record.appData = filter.appData;
    record.extData = copyTableEntryExtData(filter.extData);
    record.reactorHandles = filter.reactorHandles;
    record.xDictHandle = filter.xDictHandle;
    record.numReactors = filter.reactorCount();
    record.xDictFlag = filter.extensionDictionaryFlag();
    record.hasDsData = filter.hasDataStorageBinaryData();
    record.boundaryPointCount = filter.m_boundaryPoints.size();
    record.displayBoundary = filter.m_displayBoundary;
    record.clipFrontPlane = filter.m_clipFrontPlane;
    record.clipBackPlane = filter.m_clipBackPlane;
    record.frontDistance = filter.m_frontDistance;
    record.backDistance = filter.m_backDistance;
    // PR 8d.1d: extended fields for round-trip encoding.
    record.boundaryPoints = filter.m_boundaryPoints;
    record.normal = filter.m_normal;
    record.origin = filter.m_origin;
    record.inverseInsertTransform = filter.m_inverseInsertTransform;
    record.insertTransform = filter.m_insertTransform;
    m_spatialFilters.push_back(std::move(record));
  }

  void addRasterVariables(const DRW_RasterVariables &rasterVariables) {
    RasterVariablesRecord record;
    record.handle = rasterVariables.handle;
    record.parentHandle = rasterVariables.parentHandle;
    record.appData = rasterVariables.appData;
    record.extData = copyTableEntryExtData(rasterVariables.extData);
    record.classVersion = rasterVariables.m_classVersion;
    record.imageFrame = rasterVariables.m_imageFrame;
    record.imageQuality = rasterVariables.m_imageQuality;
    record.units = rasterVariables.m_units;
    record.reactorHandles = rasterVariables.reactorHandles;
    record.xDictHandle = rasterVariables.xDictHandle;
    record.numReactors = rasterVariables.reactorCount();
    record.xDictFlag = rasterVariables.extensionDictionaryFlag();
    record.hasDsData = rasterVariables.hasDataStorageBinaryData();
    m_rasterVariables.push_back(record);
  }

  void addImageDefinition(const DRW_ImageDef &imageDefinition) {
    ImageDefinitionRecord record;
    record.handle = imageDefinition.handle;
    record.parentHandle = imageDefinition.parentHandle;
    record.path = imageDefinition.name;
    record.classVersion = imageDefinition.imgVersion;
    record.imageSizeU = imageDefinition.u;
    record.imageSizeV = imageDefinition.v;
    record.pixelSizeU = imageDefinition.up;
    record.pixelSizeV = imageDefinition.vp;
    record.loaded = imageDefinition.loaded;
    record.resolution = imageDefinition.resolution;
    record.appData = imageDefinition.appData;
    record.extData = copyTableEntryExtData(imageDefinition.extData);
    record.commonReactorHandles = imageDefinition.reactorHandles;
    record.xDictHandle = imageDefinition.xDictHandle;
    record.numReactors = imageDefinition.reactorCount();
    record.xDictFlag = imageDefinition.extensionDictionaryFlag();
    record.hasDsData = imageDefinition.hasDataStorageBinaryData();
    for (const auto &reactor : imageDefinition.reactors) {
      const std::uint32_t handle = parseHexHandle(reactor.first);
      if (handle != 0)
        record.reactorHandles.push_back(handle);
    }
    record.pathDiagnostic = externalReferencePathDiagnostic(record.path);
    record.hasReactorHandle = !record.reactorHandles.empty();
    m_imageDefinitions.push_back(record);
  }

  void addRasterImage(const DRW_Image &image, bool isWipeout) {
    RasterImageRecord record;
    record.handle = image.handle;
    record.parentHandle = image.parentHandle;
    record.isWipeout = isWipeout;
    record.definitionHandle = image.ref;
    record.basePoint = image.basePoint;
    record.uVector = image.secPoint;
    record.vVector = image.vVector;
    record.sizeU = image.sizeu;
    record.sizeV = image.sizev;
    record.classVersion = image.m_classVersion;
    record.displayProps = image.m_displayProps;
    record.clip = image.clip;
    record.brightness = image.brightness;
    record.contrast = image.contrast;
    record.fade = image.fade;
    record.clipMode = image.clipMode;
    record.clipVertexCount = image.clipPath.size();
    record.clipBoundaryType = image.m_clipBoundaryType;
    record.clipPath = image.clipPath;
    record.clipStatus =
        clipBoundaryStatus(image.clip, image.clipPath.size(), isWipeout);
    record.invertedClip = image.clipMode;
    record.frameVisible = image.clip != 0;
    record.hasDefinitionHandle = image.ref != 0;
    record.reactorHandle = image.m_imageDefReactorHandle;
    record.hasReactorHandle = record.reactorHandle != 0;
    m_rasterImages.push_back(record);
  }

  void addUnderlayDefinition(const DRW_UnderlayDefinition &definition) {
    UnderlayDefinitionRecord record;
    record.handle = definition.handle;
    record.parentHandle = definition.parentHandle;
    record.appData = definition.appData;
    record.extData = copyTableEntryExtData(definition.extData);
    record.kind = static_cast<int>(definition.kind);
    record.path = definition.filename;
    record.sheetName = definition.sheetName;
    record.reactorHandles = definition.reactorHandles;
    record.xDictHandle = definition.xDictHandle;
    record.numReactors = definition.reactorCount();
    record.xDictFlag = definition.extensionDictionaryFlag();
    record.hasDsData = definition.hasDataStorageBinaryData();
    record.pathDiagnostic = externalReferencePathDiagnostic(record.path);
    m_underlayDefinitions.push_back(record);
  }

  void addUnderlay(const DRW_Underlay &underlay,
                   bool fallbackPreviewGenerated) {
    UnderlayRecord record;
    record.handle = underlay.handle;
    record.parentHandle = underlay.parentHandle;
    record.definitionHandle = underlay.definitionHandle;
    record.kind = static_cast<int>(underlay.kind);
    record.position = underlay.position;
    record.scale = underlay.scale;
    record.rotation = underlay.rotation;
    record.flags = underlay.flags;
    record.contrast = underlay.contrast;
    record.fade = underlay.fade;
    record.clipVertexCount = underlay.clipBoundary.size();
    record.clipStatus =
        underlayClipBoundaryStatus(underlay.clipBoundary.size());
    record.frameVisible = (underlay.flags & 2u) != 0;
    record.fallbackPreviewGenerated = fallbackPreviewGenerated;
    m_underlays.push_back(record);
  }

  void addPointCloudDef(const DRW_PointCloudDef &definition) {
    PointCloudDefinitionRecord record;
    record.handle = definition.handle;
    record.parentHandle = static_cast<std::uint32_t>(definition.parentHandle);
    record.appData = definition.appData;
    record.extData = copyTableEntryExtData(definition.extData);
    record.kind = static_cast<int>(definition.m_kind);
    record.classVersion = definition.m_classVersion;
    record.sourceFilename = definition.m_sourceFilename;
    record.isLoaded = definition.m_isLoaded;
    record.pointCount = definition.m_pointCount;
    record.extentsMin = definition.m_extentsMin;
    record.extentsMax = definition.m_extentsMax;
    record.reactorHandles = definition.reactorHandles;
    record.xDictHandle = definition.xDictHandle;
    record.numReactors = definition.reactorCount();
    record.xDictFlag = definition.extensionDictionaryFlag();
    record.hasDsData = definition.hasDataStorageBinaryData();
    m_pointCloudDefinitions.push_back(std::move(record));
  }

  void addNavisworksModelDef(const DRW_NavisworksModelDef &definition) {
    NavisworksModelDefinitionRecord record;
    record.handle = definition.handle;
    record.parentHandle = static_cast<std::uint32_t>(definition.parentHandle);
    record.appData = definition.appData;
    record.extData = copyTableEntryExtData(definition.extData);
    record.flags = definition.m_flags;
    record.path = definition.m_path;
    record.status = definition.m_status;
    record.minExtent = definition.m_minExtent;
    record.maxExtent = definition.m_maxExtent;
    record.hostDrawingVisibility = definition.m_hostDrawingVisibility;
    record.reactorHandles = definition.reactorHandles;
    record.xDictHandle = definition.xDictHandle;
    record.numReactors = definition.reactorCount();
    record.xDictFlag = definition.extensionDictionaryFlag();
    record.hasDsData = definition.hasDataStorageBinaryData();
    m_navisworksModelDefinitions.push_back(std::move(record));
  }

  void addNavisworksModel(const DRW_NavisworksModel &model) {
    NavisworksModelRecord record;
    record.handle = model.handle;
    record.parentHandle = model.parentHandle;
    record.flags = model.flags;
    record.definitionHandle = model.definitionHandle;
    record.transform = model.transform;
    record.unitFactor = model.unitFactor;
    m_navisworksModels.push_back(std::move(record));
  }

  void addPointCloudColorMap(const DRW_PointCloudColorMap &colorMap) {
    PointCloudColorMapRecord record;
    record.handle = colorMap.handle;
    record.parentHandle = static_cast<std::uint32_t>(colorMap.parentHandle);
    record.appData = colorMap.appData;
    record.extData = copyTableEntryExtData(colorMap.extData);
    record.classVersion = colorMap.m_classVersion;
    record.defaultIntensityColorScheme = colorMap.m_defaultIntensityColorScheme;
    record.defaultElevationColorScheme = colorMap.m_defaultElevationColorScheme;
    record.defaultClassificationColorScheme =
        colorMap.m_defaultClassificationColorScheme;
    record.declaredColorRampCount = colorMap.m_colorRampCount;
    record.declaredClassificationColorRampCount =
        colorMap.m_classificationColorRampCount;
    const auto copyRamps = [](const auto &source, auto &destination) {
      destination.reserve(source.size());
      for (const auto &ramp : source) {
        PointCloudColorMapRampRecord copied;
        copied.classVersion = ramp.m_classVersion;
        copied.declaredColorCount = ramp.m_rampCount;
        copied.colorSchemes = ramp.m_colorSchemes;
        destination.push_back(std::move(copied));
      }
    };
    copyRamps(colorMap.m_colorRamps, record.colorRamps);
    copyRamps(colorMap.m_classificationColorRamps,
              record.classificationColorRamps);
    record.reactorHandles = colorMap.reactorHandles;
    record.xDictHandle = colorMap.xDictHandle;
    record.numReactors = colorMap.reactorCount();
    record.xDictFlag = colorMap.extensionDictionaryFlag();
    record.hasDsData = colorMap.hasDataStorageBinaryData();
    m_pointCloudColorMaps.push_back(std::move(record));
  }

  void addShape(const DRW_Shape &shape, const std::string &sourceDirectory = {},
                const std::string &ownerBlockName = {}) {
    ShapeRecord record;
    record.handle = shape.handle;
    record.parentHandle = shape.parentHandle;
    record.shapeFileHandle = shape.m_shapeFileHandle;
    record.shapeIndex = shape.m_shapeIndex;
    record.styleName = shape.m_styleName;
    record.sourceDirectory = sourceDirectory;
    record.ownerBlockName = ownerBlockName;
    record.layer = shape.layer;
    record.lineType = shape.lineType;
    record.color = shape.color;
    record.color24 = shape.color24;
    record.lineWeight = shape.lWeight;
    record.space = shape.space;
    record.visible = shape.visible;
    record.lineTypeScale = shape.ltypeScale;
    record.extData = shape.extData;
    record.insertionPoint = shape.m_insertionPoint;
    record.extrusion = shape.m_extrusion;
    record.scale = shape.m_scale;
    record.rotation = shape.m_rotation;
    record.oblique = shape.m_oblique;
    record.widthFactor = shape.m_widthFactor;
    record.thickness = shape.m_thickness;
    record.rawByteCount = shape.m_rawBytes.size();
    record.rawRangeStatus = shape.m_rawBytes.empty()
                                ? MeshRawRangeStatus::Missing
                                : MeshRawRangeStatus::Complete;
    m_shapes.push_back(record);
  }

  void addOle2Frame(const DRW_Ole2Frame &ole2Frame, bool unsafeDxfPlacement = false) {
    Ole2FrameRecord record;
    record.unsafeDxfPlacement = unsafeDxfPlacement;
    record.handle = ole2Frame.handle;
    record.parentHandle = ole2Frame.parentHandle;
    record.flags = ole2Frame.m_flags;
    record.mode = ole2Frame.m_mode;
    record.declaredPayloadLength = ole2Frame.m_declaredPayloadLength;
    record.payloadByteCount = ole2Frame.m_payloadByteCount;
    record.payloadStartBit = ole2Frame.m_payloadStartBit;
    record.payloadPresent = ole2Frame.m_payloadPresent;
    record.payloadTruncated = ole2Frame.m_payloadTruncated;
    record.payloadTooLarge = ole2Frame.m_payloadTooLarge;
    record.hasR2000TrailingByte = ole2Frame.m_hasR2000TrailingByte;
    record.r2000TrailingByte = ole2Frame.m_r2000TrailingByte;
    record.lockAspect = ole2Frame.m_lockAspect;
    record.rawByteCount = ole2Frame.m_rawBytes.size();
    record.oleVersion = ole2Frame.m_oleVersion;
    record.oleClient = ole2Frame.m_oleClient;
    record.pt1 = ole2Frame.m_pt1;
    record.pt2 = ole2Frame.m_pt2;
    record.payloadBytes = ole2Frame.m_payloadBytes;
    m_ole2Frames.push_back(std::move(record));
  }

  void addOleFrame(const DRW_OleFrame &oleFrame, bool unsafeDxfPlacement = false) {
    OleFrameRecord record;
    record.unsafeDxfPlacement = unsafeDxfPlacement;
    record.handle = oleFrame.handle;
    record.parentHandle = oleFrame.parentHandle;
    record.flags = oleFrame.m_flags;
    record.mode = oleFrame.m_mode;
    record.declaredPayloadLength = oleFrame.m_declaredPayloadLength;
    record.payloadByteCount = oleFrame.m_payloadByteCount;
    record.payloadPresent = oleFrame.m_payloadPresent;
    record.payloadTruncated = oleFrame.m_payloadTruncated;
    record.payloadTooLarge = oleFrame.m_payloadTooLarge;
    record.rawByteCount = oleFrame.m_rawBytes.size();
    record.payloadBytes = oleFrame.m_payloadBytes;
    m_oleFrames.push_back(std::move(record));
  }

  void addGeoData(const DRW_GeoData &geoData) {
    GeoDataRecord record;
    record.handle = geoData.handle;
    record.parentHandle = geoData.parentHandle;
    record.appData = geoData.appData;
    record.extData = copyTableEntryExtData(geoData.extData);
    record.reactorHandles = geoData.reactorHandles;
    record.xDictHandle = geoData.xDictHandle;
    record.numReactors = geoData.reactorCount();
    record.xDictFlag = geoData.extensionDictionaryFlag();
    record.hasDsData = geoData.hasDataStorageBinaryData();
    record.hostBlockHandle = geoData.m_hostBlockHandle;
    record.version = geoData.m_version;
    record.coordinatesType = geoData.m_coordinatesType;
    record.horizontalUnits = geoData.m_horizontalUnits;
    record.verticalUnits = geoData.m_verticalUnits;
    record.horizontalUnitScale = geoData.m_horizontalUnitScale;
    record.verticalUnitScale = geoData.m_verticalUnitScale;
    record.coordinateSystemDefinition = geoData.m_coordinateSystemDefinition;
    record.geoRssTag = geoData.m_geoRssTag;
    record.meshPointCount = geoData.m_points.size();
    record.meshFaceCount = geoData.m_faces.size();
    // PR 8d.1c: extended fields for round-trip encoding.
    record.designPoint = geoData.m_designPoint;
    record.referencePoint = geoData.m_referencePoint;
    record.upDirection = geoData.m_upDirection;
    record.northDirection = geoData.m_northDirection;
    record.scaleEstimationMethod = geoData.m_scaleEstimationMethod;
    record.userSpecifiedScaleFactor = geoData.m_userSpecifiedScaleFactor;
    record.enableSeaLevelCorrection = geoData.m_enableSeaLevelCorrection;
    record.seaLevelElevation = geoData.m_seaLevelElevation;
    record.coordinateProjectionRadius = geoData.m_coordinateProjectionRadius;
    record.observationFromTag = geoData.m_observationFromTag;
    record.observationToTag = geoData.m_observationToTag;
    record.observationCoverageTag = geoData.m_observationCoverageTag;
    record.meshPoints.reserve(geoData.m_points.size());
    for (const DRW_GeoMeshPoint &point : geoData.m_points) {
      GeoMeshPointRecord mp;
      mp.source = point.m_source;
      mp.destination = point.m_destination;
      record.meshPoints.push_back(mp);
    }
    record.meshFaces.reserve(geoData.m_faces.size());
    for (const DRW_GeoMeshFace &face : geoData.m_faces) {
      GeoMeshFaceRecord mf;
      mf.index1 = face.m_index1;
      mf.index2 = face.m_index2;
      mf.index3 = face.m_index3;
      record.meshFaces.push_back(mf);
    }
    m_geoData.push_back(std::move(record));
  }

  void addTableGeometry(const DRW_TableGeometry &geometry) {
    TableGeometryRecord record;
    record.handle = geometry.handle;
    record.parentHandle = geometry.parentHandle;
    record.rowCount = geometry.m_rowCount;
    record.columnCount = geometry.m_columnCount;
    record.cellCount = geometry.m_cellCount;
    for (const DRW_TableGeometryCell &cell : geometry.m_cells) {
      record.contentCount += cell.m_contents.size();
    }
    m_tableGeometry.push_back(record);
  }

  void addAcDbPlaceholder(const DRW_AcDbPlaceholder &placeholder) {
    PlaceholderRecord record;
    record.handle = placeholder.handle;
    record.parentHandle = placeholder.parentHandle;
    record.appData = placeholder.appData;
    record.extData = copyTableEntryExtData(placeholder.extData);
    record.reactorHandles = placeholder.reactorHandles;
    record.xDictHandle = placeholder.xDictHandle;
    record.numReactors = placeholder.reactorCount();
    record.xDictFlag = placeholder.extensionDictionaryFlag();
    record.hasDsData = placeholder.hasDataStorageBinaryData();
    m_placeholders.push_back(record);
  }

  template <typename Entry>
  static auto dictionaryDxfHandleCode(const Entry &entry, int)
      -> decltype(entry.m_dxfHandleCode, std::uint16_t{}) {
    return static_cast<std::uint16_t>(entry.m_dxfHandleCode);
  }

  template <typename Entry>
  static std::uint16_t dictionaryDxfHandleCode(const Entry &, long) {
    return 0;
  }

  template <typename Dictionary>
  static auto dictionaryDwgCommonLinkTail(const Dictionary &dictionary, int)
      -> decltype(dictionary.hasDwgCommonLinkTail(), bool()) {
    return dictionary.hasDwgCommonLinkTail();
  }
  template <typename Dictionary>
  static bool dictionaryDwgCommonLinkTail(const Dictionary &, long) { return false; }

  void addDictionary(const DRW_Dictionary &dictionary) {
    DictionaryRecord record;
    record.handle = dictionary.handle;
    record.parentHandle = dictionary.parentHandle;
    record.cloning = dictionary.cloning;
    record.hardOwner = dictionary.hardOwner;
    record.name = dictionary.name;
    record.countCap = dictionary.countCap;
    record.appData = dictionary.appData;
    record.extData = copyTableEntryExtData(dictionary.extData);
    record.reactorHandles = dictionary.reactorHandles;
    record.xDictHandle = dictionary.xDictHandle;
    record.numReactors = dictionary.reactorCount();
    record.xDictFlag = dictionary.extensionDictionaryFlag();
    record.hasDsData = dictionary.hasDataStorageBinaryData();
    record.dwgCommonLinkTailValidated = dictionaryDwgCommonLinkTail(dictionary, 0);
    record.typedPayloadComplete = dictionary.hasCompleteDwgEntries();
    record.entries.reserve(dictionary.m_entries.size());
    for (const DRW_Dictionary::Entry &entry : dictionary.m_entries) {
      DictionaryEntryRecord er;
      er.name = entry.m_name;
      er.handle = entry.m_handle;
      er.dxfHandleCode = dictionaryDxfHandleCode(entry, 0);
      record.entries.push_back(std::move(er));
    }
    m_dictionaries.push_back(std::move(record));
    resolveDictionaryMLeaderStyleNames();
  }

  void addXRecord(const DRW_XRecord &xrecord) {
    XRecordRecord record;
    record.handle = xrecord.handle;
    record.parentHandle = xrecord.parentHandle;
    record.cloning = xrecord.m_cloning;
    record.values = xrecord.m_values;
    record.handleValues = xrecord.m_handleValues;
    record.dataEntries = xrecord.m_dataEntries;
    record.rawData = xrecord.m_rawData;
    record.rawDataValid = xrecord.m_rawDataValid;
    record.appData = xrecord.appData;
    record.extData = copyTableEntryExtData(xrecord.extData);
    record.reactorHandles = xrecord.reactorHandles;
    record.xDictHandle = xrecord.xDictHandle;
    record.numReactors = xrecord.reactorCount();
    record.xDictFlag = xrecord.extensionDictionaryFlag();
    record.hasDsData = xrecord.hasDataStorageBinaryData();
    m_xrecords.push_back(std::move(record));
  }

  void addLayout(const DRW_Layout &layout) {
    LayoutRecord record;
    record.handle = layout.handle;
    record.parentHandle = layout.parentHandle;
    record.appData = layout.appData;
    record.extData = copyTableEntryExtData(layout.extData);
    record.reactorHandles = layout.reactorHandles;
    record.xDictHandle = layout.xDictHandle;
    record.numReactors = layout.reactorCount();
    record.xDictFlag = layout.extensionDictionaryFlag();
    record.hasDsData = layout.hasDataStorageBinaryData();
    // PlotSettings prefix.
    record.pageSetupName = layout.pageSetupName;
    record.printerConfig = layout.printerConfig;
    record.plotLayoutFlags = layout.plotLayoutFlags;
    record.marginLeft = layout.marginLeft;
    record.marginBottom = layout.marginBottom;
    record.marginRight = layout.marginRight;
    record.marginTop = layout.marginTop;
    record.paperWidth = layout.paperWidth;
    record.paperHeight = layout.paperHeight;
    record.paperSize = layout.paperSize;
    record.plotOriginX = layout.plotOriginX;
    record.plotOriginY = layout.plotOriginY;
    record.paperUnits = layout.paperUnits;
    record.plotRotation = layout.plotRotation;
    record.plotType = layout.plotType;
    record.windowMinX = layout.windowMinX;
    record.windowMinY = layout.windowMinY;
    record.windowMaxX = layout.windowMaxX;
    record.windowMaxY = layout.windowMaxY;
    record.plotViewName = layout.plotViewName;
    record.realWorldUnits = layout.realWorldUnits;
    record.drawingUnits = layout.drawingUnits;
    record.currentStyleSheet = layout.currentStyleSheet;
    record.scaleType = layout.scaleType;
    record.scaleFactor = layout.scaleFactor;
    record.paperImageOriginX = layout.paperImageOriginX;
    record.paperImageOriginY = layout.paperImageOriginY;
    record.shadePlotMode = layout.shadePlotMode;
    record.shadePlotResLevel = layout.shadePlotResLevel;
    record.shadePlotCustomDPI = layout.shadePlotCustomDPI;
    // Layout-specific.
    record.name = layout.name;
    record.layoutFlags = layout.layoutFlags;
    record.tabOrder = layout.tabOrder;
    record.ucsOrigin = layout.ucsOrigin;
    record.limMinX = layout.limMinX;
    record.limMinY = layout.limMinY;
    record.limMaxX = layout.limMaxX;
    record.limMaxY = layout.limMaxY;
    record.insPoint = layout.insPoint;
    record.ucsXAxis = layout.ucsXAxis;
    record.ucsYAxis = layout.ucsYAxis;
    record.elevation = layout.elevation;
    record.orthoViewType = layout.orthoViewType;
    record.extMin = layout.extMin;
    record.extMax = layout.extMax;
    record.viewportCount = layout.viewportCount;
    record.plotViewHandle = layout.plotViewHandle.ref;
    record.shadePlotHandle = layout.shadePlotHandle.ref;
    record.paperSpaceBlockRecordHandle = layout.paperSpaceBlockRecordHandle.ref;
    record.lastActiveViewportHandle = layout.lastActiveViewportHandle.ref;
    record.baseUcsHandle = layout.baseUcsHandle.ref;
    record.namedUcsHandle = layout.namedUcsHandle.ref;
    record.viewportHandles = layout.viewportHandles;
    m_layouts.push_back(std::move(record));
  }

  // PR 8d.2a — five small no-storage OBJECTS families.  Round-trip-grade
  // capture mirroring the DRW_X::encodeDwg field set.
  void addScale(const DRW_Scale &scale) {
    ScaleRecord record;
    record.handle = scale.handle;
    record.parentHandle = scale.parentHandle;
    record.appData = scale.appData;
    record.extData = copyTableEntryExtData(scale.extData);
    record.reactorHandles = scale.reactorHandles;
    record.xDictHandle = scale.xDictHandle;
    record.numReactors = scale.reactorCount();
    record.xDictFlag = scale.extensionDictionaryFlag();
    record.hasDsData = scale.hasDataStorageBinaryData();
    record.name = scale.name;
    record.flag = scale.flag;
    record.paperUnits = scale.paperUnits;
    record.drawingUnits = scale.drawingUnits;
    record.isUnitScale = scale.isUnitScale;
    m_scales.push_back(std::move(record));
  }

  void addObjectContextData(const DRW_ObjectContextData &context) {
    ObjectContextDataRecord record;
    record.handle = context.handle;
    record.parentHandle = context.parentHandle;
    record.recordName = context.m_recordName;
    record.kind = context.m_kind;
    record.classVersion = context.m_classVersion;
    record.defaultFlag = context.m_defaultFlag;
    record.scaleHandle = context.m_scaleHandle;
    record.blockHandle = context.m_blockHandle;
    record.annotatedHandle = context.m_annotatedHandle;
    record.horizontalMode = context.m_horizontalMode;
    record.attachment = context.m_attachment;
    record.rotation = context.m_rotation;
    record.insertionPoint = context.m_insertionPoint;
    record.alignmentPoint = context.m_alignmentPoint;
    record.xAxisDir = context.m_xAxisDir;
    record.rectangleWidth = context.m_rectangleWidth;
    record.rectangleHeight = context.m_rectangleHeight;
    record.extentsWidth = context.m_extentsWidth;
    record.extentsHeight = context.m_extentsHeight;
    record.columnType = context.m_columnType;
    record.columnHeightCount = context.m_columnHeightCount;
    record.fragmentCount = context.m_fragmentCount;
    record.columnWidth = context.m_columnWidth;
    record.columnGutter = context.m_columnGutter;
    record.columnAutoHeight = context.m_columnAutoHeight;
    record.columnFlowReversed = context.m_columnFlowReversed;
    record.columnHeights = context.m_columnHeights;
    record.embeddedScaleEnabled = context.m_embeddedScaleEnabled;
    record.embeddedScaleFlag = context.m_embeddedScaleFlag;
    record.embeddedScaleName = context.m_embeddedScaleName;
    record.embeddedScalePaperUnits = context.m_embeddedScalePaperUnits;
    record.embeddedScaleDrawingUnits = context.m_embeddedScaleDrawingUnits;
    record.embeddedScaleUnitScale = context.m_embeddedScaleUnitScale;
    record.definitionPoint = context.m_definitionPoint;
    record.isDefaultTextLocation = context.m_isDefaultTextLocation;
    record.dimTofl = context.m_dimTofl;
    record.dimOsxd = context.m_dimOsxd;
    record.dimAtFit = context.m_dimAtFit;
    record.dimTix = context.m_dimTix;
    record.dimTMove = context.m_dimTMove;
    record.hasArrow2 = context.m_hasArrow2;
    record.flipArrow2 = context.m_flipArrow2;
    record.flipArrow1 = context.m_flipArrow1;
    record.textRotation = context.m_textRotation;
    record.overrideCode = context.m_overrideCode;
    record.featureLocationPoint = context.m_featureLocationPoint;
    record.leaderEndpoint = context.m_leaderEndpoint;
    m_objectContextData.push_back(std::move(record));
  }

  void addMLineStyle(const DRW_MLineStyle &style) {
    MLineStyleRecord record;
    record.handle = style.handle;
    record.parentHandle = style.parentHandle;
    record.name = style.name;
    record.flags = style.flags;
    record.description = style.description;
    record.fillColor = style.fillColor;
    record.startAngle = style.startAngle;
    record.endAngle = style.endAngle;
    record.appData = style.appData;
    record.extData = copyTableEntryExtData(style.extData);
    record.reactorHandles = style.reactorHandles;
    record.xDictHandle = style.xDictHandle;
    record.numReactors = style.reactorCount();
    record.xDictFlag = style.extensionDictionaryFlag();
    record.hasDsData = style.hasDataStorageBinaryData();
    record.elements.reserve(style.elements.size());
    for (const DRW_MLineElement &e : style.elements) {
      MLineStyleElementRecord er;
      er.offset = e.offset;
      er.color = e.color;
      er.color24 = e.color24;
      er.linetypeIndex = e.linetypeIndex;
      er.linetypeHandle = e.linetypeHandle;
      er.linetype = e.linetype;
      record.elements.push_back(std::move(er));
    }
    m_mlineStyles.push_back(std::move(record));
  }

  void addWipeoutVariables(const DRW_WipeoutVariables &wv) {
    WipeoutVariablesRecord record;
    record.handle = wv.handle;
    record.parentHandle = wv.parentHandle;
    record.appData = wv.appData;
    record.extData = copyTableEntryExtData(wv.extData);
    record.displayFrame = wv.m_displayFrame;
    record.reactorHandles = wv.reactorHandles;
    record.xDictHandle = wv.xDictHandle;
    record.numReactors = wv.reactorCount();
    record.xDictFlag = wv.extensionDictionaryFlag();
    record.hasDsData = wv.hasDataStorageBinaryData();
    m_wipeoutVariables.push_back(std::move(record));
  }

  void addIDBuffer(const DRW_IDBuffer &idBuffer) {
    IDBufferRecord record;
    record.handle = idBuffer.handle;
    record.parentHandle = idBuffer.parentHandle;
    record.appData = idBuffer.appData;
    record.extData = copyTableEntryExtData(idBuffer.extData);
    record.reactorHandles = idBuffer.reactorHandles;
    record.xDictHandle = idBuffer.xDictHandle;
    record.numReactors = idBuffer.reactorCount();
    record.xDictFlag = idBuffer.extensionDictionaryFlag();
    record.hasDsData = idBuffer.hasDataStorageBinaryData();
    record.classVersion = idBuffer.classVersion;
    record.objIds = idBuffer.objIds;
    m_idBuffers.push_back(std::move(record));
  }

  void addIndex(const DRW_Index &index) {
    IndexRecord record;
    record.handle = index.handle;
    record.parentHandle = static_cast<std::uint32_t>(index.parentHandle);
    record.timestamp1 = index.timestamp1;
    record.timestamp2 = index.timestamp2;
    m_indexes.push_back(std::move(record));
  }

  void addLayerIndex(const DRW_LayerIndex &layerIndex) {
    LayerIndexRecord record;
    record.handle = layerIndex.handle;
    record.parentHandle = layerIndex.parentHandle;
    record.appData = layerIndex.appData;
    record.extData = copyTableEntryExtData(layerIndex.extData);
    record.timestamp1 = layerIndex.timestamp1;
    record.timestamp2 = layerIndex.timestamp2;
    record.entries.reserve(layerIndex.entries.size());
    for (const DRW_LayerIndexEntry &e : layerIndex.entries) {
      LayerIndexEntryRecord er;
      er.indexLong = e.indexLong;
      er.name = e.name;
      er.entryHandle = e.entryHandle;
      record.entries.push_back(std::move(er));
    }
    record.reactorHandles = layerIndex.reactorHandles;
    record.xDictHandle = layerIndex.xDictHandle;
    record.numReactors = layerIndex.reactorCount();
    record.xDictFlag = layerIndex.extensionDictionaryFlag();
    record.hasDsData = layerIndex.hasDataStorageBinaryData();
    m_layerIndexes.push_back(std::move(record));
  }

  void addSpatialIndex(const DRW_SpatialIndex &spatialIndex) {
    SpatialIndexRecord record;
    record.handle = spatialIndex.handle;
    record.parentHandle = spatialIndex.parentHandle;
    record.appData = spatialIndex.appData;
    record.extData = copyTableEntryExtData(spatialIndex.extData);
    record.timestamp1 = spatialIndex.timestamp1;
    record.timestamp2 = spatialIndex.timestamp2;
    record.reactorHandles = spatialIndex.reactorHandles;
    record.xDictHandle = spatialIndex.xDictHandle;
    record.numReactors = spatialIndex.reactorCount();
    record.xDictFlag = spatialIndex.extensionDictionaryFlag();
    record.hasDsData = spatialIndex.hasDataStorageBinaryData();
    m_spatialIndexes.push_back(std::move(record));
  }

  void addDictionaryVar(const DRW_DictionaryVar &dictionaryVar) {
    DictionaryVarRecord record;
    record.handle = dictionaryVar.handle;
    record.parentHandle = dictionaryVar.parentHandle;
    record.appData = dictionaryVar.appData;
    record.extData = copyTableEntryExtData(dictionaryVar.extData);
    record.schema = dictionaryVar.m_schema;
    record.value = dictionaryVar.m_value;
    record.reactorHandles = dictionaryVar.reactorHandles;
    record.xDictHandle = dictionaryVar.xDictHandle;
    record.numReactors = dictionaryVar.reactorCount();
    record.xDictFlag = dictionaryVar.extensionDictionaryFlag();
    record.hasDsData = dictionaryVar.hasDataStorageBinaryData();
    m_dictionaryVars.push_back(std::move(record));
  }

  // PR 8d.2b — four larger no-storage OBJECTS families.
  void addDictionaryWithDefault(const DRW_DictionaryWithDefault &dictionary) {
    DictionaryWithDefaultRecord record;
    record.handle = dictionary.handle;
    record.parentHandle = dictionary.parentHandle;
    record.appData = dictionary.appData;
    record.extData = copyTableEntryExtData(dictionary.extData);
    record.cloning = dictionary.cloning;
    record.hardOwner = dictionary.hardOwner;
    record.name = dictionary.name;
    record.countCap = dictionary.countCap;
    record.entries.reserve(dictionary.m_entries.size());
    for (const auto &e : dictionary.m_entries) {
      DictionaryWithDefaultEntryRecord er;
      er.name = e.m_name;
      er.handle = e.m_handle;
      record.entries.push_back(std::move(er));
    }
    record.defaultEntryHandle = dictionary.m_defaultEntryHandle;
    record.reactorHandles = dictionary.reactorHandles;
    record.xDictHandle = dictionary.xDictHandle;
    record.numReactors = dictionary.reactorCount();
    record.xDictFlag = dictionary.extensionDictionaryFlag();
    record.hasDsData = dictionary.hasDataStorageBinaryData();
    record.typedPayloadComplete = dictionary.hasCompleteDwgEntries();
    m_dictionariesWithDefault.push_back(std::move(record));
  }

  void addSortEntsTable(const DRW_SortEntsTable &sortEntsTable) {
    SortEntsTableRecord record;
    record.handle = sortEntsTable.handle;
    record.parentHandle = sortEntsTable.parentHandle;
    record.appData = sortEntsTable.appData;
    record.extData = copyTableEntryExtData(sortEntsTable.extData);
    record.sortHandles = sortEntsTable.m_sortHandles;
    record.blockOwnerHandle = sortEntsTable.m_blockOwnerHandle;
    record.entityHandles = sortEntsTable.m_entityHandles;
    record.reactorHandles = sortEntsTable.reactorHandles;
    record.xDictHandle = sortEntsTable.xDictHandle;
    record.numReactors = sortEntsTable.reactorCount();
    record.xDictFlag = sortEntsTable.extensionDictionaryFlag();
    record.hasDsData = sortEntsTable.hasDataStorageBinaryData();
    m_sortEntsTables.push_back(std::move(record));
  }

  void addFieldList(const DRW_FieldList &fieldList) {
    FieldListRecord record;
    record.handle = fieldList.handle;
    record.parentHandle = fieldList.parentHandle;
    record.unknown = fieldList.m_unknown;
    record.fieldHandles = fieldList.m_fieldHandles;
    record.appData = fieldList.appData;
    record.extData = copyTableEntryExtData(fieldList.extData);
    record.reactorHandles = fieldList.reactorHandles;
    record.xDictHandle = fieldList.xDictHandle;
    record.numReactors = fieldList.reactorCount();
    record.xDictFlag = fieldList.extensionDictionaryFlag();
    record.hasDsData = fieldList.hasDataStorageBinaryData();
    m_fieldLists.push_back(std::move(record));
  }

  void addDataTable(const DRW_DataTable &dataTable) {
    DataTableRecord record;
    record.handle = dataTable.handle;
    record.parentHandle = dataTable.parentHandle;
    record.flags = dataTable.flags;
    record.columnCount = dataTable.columnCount;
    record.rowCount = dataTable.rowCount;
    record.tableName = dataTable.tableName;
    record.columns.reserve(dataTable.columns.size());
    for (const auto &col : dataTable.columns) {
      DataTableColumnRecord cr;
      cr.type = col.type;
      cr.text = col.text;
      cr.rows.reserve(col.rows.size());
      for (const auto &row : col.rows) {
        DataTableRowRecord rr;
        rr.dataLong = row.dataLong;
        rr.dataDouble = row.dataDouble;
        rr.dataString = row.dataString;
        cr.rows.push_back(std::move(rr));
      }
      record.columns.push_back(std::move(cr));
    }
    m_dataTables.push_back(std::move(record));
  }

  void addDynamicBlockObject(const DRW_DynamicBlockObject &obj) {
    DynamicBlockRecord record;
    record.handle = obj.handle;
    record.parentHandle = obj.parentHandle;
    record.recordName = obj.m_recordName;
    record.kind = static_cast<int>(obj.m_kind);
    record.evalExprParsed = obj.m_evalExprParsed;
    record.parentId = obj.m_parentId;
    record.major = obj.m_major;
    record.minor = obj.m_minor;
    record.valueCode = obj.m_valueCode;
    record.valueHandle = obj.m_valueHandle;
    record.nodeId = obj.m_nodeId;
    record.purgeFlag = obj.m_purgeFlag;
    record.purgeBlockHandle = obj.m_purgeBlockHandle;
    record.elementParsed = obj.m_elementParsed;
    record.elementName = obj.m_elementName;
    record.eed1071 = obj.m_eed1071;
    record.showProperties = obj.m_showProperties;
    record.chainActions = obj.m_chainActions;
    record.gripType = obj.m_gripType;
    record.gripExpr = obj.m_gripExpr;
    record.gripValue91 = obj.m_gripValue91;
    record.gripValue92 = obj.m_gripValue92;
    record.gripLocationX = obj.m_gripLocation.x;
    record.gripLocationY = obj.m_gripLocation.y;
    record.gripLocationZ = obj.m_gripLocation.z;
    record.gripValue280 = obj.m_gripValue280;
    record.gripValue93 = obj.m_gripValue93;
    record.gripCombinedState = obj.m_gripCombinedState;
    record.gripHasOrientation = obj.m_gripHasOrientation;
    record.gripOrientationX = obj.m_gripOrientation.x;
    record.gripOrientationY = obj.m_gripOrientation.y;
    record.gripOrientationZ = obj.m_gripOrientation.z;
    record.defPointX = obj.m_defPoint.x;
    record.defPointY = obj.m_defPoint.y;
    record.defPointZ = obj.m_defPoint.z;
    record.propertyInfo1Count = obj.m_propertyInfo1Count;
    record.propertyInfo1Codes = obj.m_propertyInfo1Codes;
    record.propertyInfo1Names.reserve(obj.m_propertyInfo1Names.size());
    for (const auto &n : obj.m_propertyInfo1Names)
      record.propertyInfo1Names.push_back(n);
    record.propertyInfo2Count = obj.m_propertyInfo2Count;
    record.propertyInfo2Codes = obj.m_propertyInfo2Codes;
    record.propertyInfo2Names.reserve(obj.m_propertyInfo2Names.size());
    for (const auto &n : obj.m_propertyInfo2Names)
      record.propertyInfo2Names.push_back(n);
    record.propertyInfoCount = obj.m_propertyInfoCount;
    record.parameterValue170 = obj.m_parameterValue170;
    record.parameterValue171 = obj.m_parameterValue171;
    record.parameterValue93 = obj.m_parameterValue93;
    record.firstPointX = obj.m_firstPoint.x;
    record.firstPointY = obj.m_firstPoint.y;
    record.firstPointZ = obj.m_firstPoint.z;
    record.secondPointX = obj.m_secondPoint.x;
    record.secondPointY = obj.m_secondPoint.y;
    record.secondPointZ = obj.m_secondPoint.z;
    record.twoPointPropertyCodes = obj.m_twoPointPropertyCodes;
    for (std::size_t i = 0; i < obj.m_twoPointPropertyNames.size(); ++i) {
      record.twoPointPropertyNames[i].reserve(
          obj.m_twoPointPropertyNames[i].size());
      for (const auto &n : obj.m_twoPointPropertyNames[i])
        record.twoPointPropertyNames[i].push_back(n);
    }
    record.propertyStates = obj.m_propertyStates;
    record.parameterBaseLocation = obj.m_parameterBaseLocation;
    record.flipCaption = obj.m_flipCaption;
    record.flipDescription = obj.m_flipDescription;
    record.flipBaseStateName = obj.m_flipBaseStateName;
    record.flipFlippedStateName = obj.m_flipFlippedStateName;
    record.flipCaptionLocationX = obj.m_flipCaptionLocation.x;
    record.flipCaptionLocationY = obj.m_flipCaptionLocation.y;
    record.flipCaptionLocationZ = obj.m_flipCaptionLocation.z;
    record.flipTooltip = obj.m_flipTooltip;
    record.flipValue96 = obj.m_flipValue96;
    record.rotationBaseAnglePointX = obj.m_rotationBaseAnglePoint.x;
    record.rotationBaseAnglePointY = obj.m_rotationBaseAnglePoint.y;
    record.rotationBaseAnglePointZ = obj.m_rotationBaseAnglePoint.z;
    record.rotationAngleName = obj.m_rotationAngleName;
    record.rotationAngleDescription = obj.m_rotationAngleDescription;
    record.rotationAngle = obj.m_rotationAngle;
    record.rotationValueSetFlags = obj.m_rotationValueSetFlags;
    record.rotationMinimum = obj.m_rotationMinimum;
    record.rotationMaximum = obj.m_rotationMaximum;
    record.rotationIncrement = obj.m_rotationIncrement;
    record.rotationDeclaredValueCount = obj.m_rotationDeclaredValueCount;
    record.rotationValues = obj.m_rotationValues;
    record.linearDistanceName = obj.m_linearDistanceName;
    record.linearDistanceDescription = obj.m_linearDistanceDescription;
    record.linearDistance = obj.m_linearDistance;
    record.linearValue96 = obj.m_linearValue96;
    record.linearValue141 = obj.m_linearValue141;
    record.linearValue142 = obj.m_linearValue142;
    record.linearValue143 = obj.m_linearValue143;
    record.linearDeclaredValueCount = obj.m_linearDeclaredValueCount;
    record.linearValues = obj.m_linearValues;
    record.polarAngleName = obj.m_polarAngleName;
    record.polarAngleDescription = obj.m_polarAngleDescription;
    record.polarDistanceName = obj.m_polarDistanceName;
    record.polarDistanceDescription = obj.m_polarDistanceDescription;
    record.polarOffset = obj.m_polarOffset;
    record.polarAngleValueSetFlags = obj.m_polarAngleValueSetFlags;
    record.polarAngleMinimum = obj.m_polarAngleMinimum;
    record.polarAngleMaximum = obj.m_polarAngleMaximum;
    record.polarAngleIncrement = obj.m_polarAngleIncrement;
    record.polarAngleDeclaredValueCount = obj.m_polarAngleDeclaredValueCount;
    record.polarAngleValues = obj.m_polarAngleValues;
    record.polarDistanceValueSetFlags = obj.m_polarDistanceValueSetFlags;
    record.polarDistanceMinimum = obj.m_polarDistanceMinimum;
    record.polarDistanceMaximum = obj.m_polarDistanceMaximum;
    record.polarDistanceIncrement = obj.m_polarDistanceIncrement;
    record.polarDistanceDeclaredValueCount =
        obj.m_polarDistanceDeclaredValueCount;
    record.polarDistanceValues = obj.m_polarDistanceValues;
    record.alignPerpendicular = obj.m_alignPerpendicular;
    record.xyXLabel = obj.m_xyXLabel;
    record.xyXDescription = obj.m_xyXDescription;
    record.xyYLabel = obj.m_xyYLabel;
    record.xyYDescription = obj.m_xyYDescription;
    record.xyXValue = obj.m_xyXValue;
    record.xyYValue = obj.m_xyYValue;
    record.xyXValueSetFlags = obj.m_xyXValueSetFlags;
    record.xyXMinimum = obj.m_xyXMinimum;
    record.xyXMaximum = obj.m_xyXMaximum;
    record.xyXIncrement = obj.m_xyXIncrement;
    record.xyXDeclaredValueCount = obj.m_xyXDeclaredValueCount;
    record.xyXValues = obj.m_xyXValues;
    record.xyYValueSetFlags = obj.m_xyYValueSetFlags;
    record.xyYMinimum = obj.m_xyYMinimum;
    record.xyYMaximum = obj.m_xyYMaximum;
    record.xyYIncrement = obj.m_xyYIncrement;
    record.xyYDeclaredValueCount = obj.m_xyYDeclaredValueCount;
    record.xyYValues = obj.m_xyYValues;
    record.constraintDependencyHandle = obj.m_constraintDependencyHandle;
    record.constraintExpressionName = obj.m_constraintExpressionName;
    record.constraintExpressionDescription =
        obj.m_constraintExpressionDescription;
    record.constraintValue = obj.m_constraintValue;
    record.constraintValueSetFlags = obj.m_constraintValueSetFlags;
    record.constraintMinimum = obj.m_constraintMinimum;
    record.constraintMaximum = obj.m_constraintMaximum;
    record.constraintIncrement = obj.m_constraintIncrement;
    record.constraintDeclaredValueCount = obj.m_constraintDeclaredValueCount;
    record.constraintValues = obj.m_constraintValues;
    record.angularCenterPointX = obj.m_angularCenterPoint.x;
    record.angularCenterPointY = obj.m_angularCenterPoint.y;
    record.angularCenterPointZ = obj.m_angularCenterPoint.z;
    record.angularEndPointX = obj.m_angularEndPoint.x;
    record.angularEndPointY = obj.m_angularEndPoint.y;
    record.angularEndPointZ = obj.m_angularEndPoint.z;
    record.angularOrientationOnBothGrips = obj.m_angularOrientationOnBothGrips;
    record.positionName = obj.m_positionName;
    record.positionDescription = obj.m_positionDescription;
    record.labelPointX = obj.m_labelPoint.x;
    record.labelPointY = obj.m_labelPoint.y;
    record.labelPointZ = obj.m_labelPoint.z;
    record.pointX = obj.m_point.x;
    record.pointY = obj.m_point.y;
    record.pointZ = obj.m_point.z;
    record.basePointX = obj.m_basePoint.x;
    record.basePointY = obj.m_basePoint.y;
    record.basePointZ = obj.m_basePoint.z;
    record.lookupIndex = obj.m_lookupIndex;
    record.lookupName = obj.m_lookupName;
    record.lookupDescription = obj.m_lookupDescription;
    record.lookupUnknownText = obj.m_lookupUnknownText;
    record.isInitialized = obj.m_isInitialized;
    record.visibilityName = obj.m_visibilityName;
    record.visibilityDescription = obj.m_visibilityDescription;
    record.blockCount = obj.m_blockCount;
    record.stateCount = obj.m_stateCount;
    record.stateNames.reserve(obj.m_stateNames.size());
    for (const auto &n : obj.m_stateNames)
      record.stateNames.push_back(n);
    record.blockHandles = obj.m_blockHandles;
    record.stateBlockHandles = obj.m_stateBlockHandles;
    record.stateParameterHandles = obj.m_stateParameterHandles;
    record.dependencyCount = obj.m_dependencyCount;
    record.actionCount = obj.m_actionCount;
    record.dependencyHandles = obj.m_dependencyHandles;
    record.actionOffsetX = obj.m_actionOffsetX;
    record.actionOffsetY = obj.m_actionOffsetY;
    record.angleOffset = obj.m_angleOffset;
    record.connectionNames.reserve(obj.m_connectionNames.size());
    for (const auto &n : obj.m_connectionNames)
      record.connectionNames.push_back(n);
    record.connectionCodes = obj.m_connectionCodes;
    record.rotateActionOffsetX = obj.m_rotateActionOffset.x;
    record.rotateActionOffsetY = obj.m_rotateActionOffset.y;
    record.rotateActionOffsetZ = obj.m_rotateActionOffset.z;
    record.rotateBaseConnectionNames.reserve(
        obj.m_rotateBaseConnectionNames.size());
    for (const auto &n : obj.m_rotateBaseConnectionNames)
      record.rotateBaseConnectionNames.push_back(n);
    record.rotateBaseConnectionCodes = obj.m_rotateBaseConnectionCodes;
    record.rotateActionDependent = obj.m_rotateActionDependent;
    record.rotateActionBasePointX = obj.m_rotateActionBasePoint.x;
    record.rotateActionBasePointY = obj.m_rotateActionBasePoint.y;
    record.rotateActionBasePointZ = obj.m_rotateActionBasePoint.z;
    record.rotateConnectionCode = obj.m_rotateConnectionCode;
    record.rotateConnectionName = obj.m_rotateConnectionName;
    record.arrayColumnOffset = obj.m_arrayColumnOffset;
    record.arrayRowOffset = obj.m_arrayRowOffset;
    record.lookupRowCount = obj.m_lookupRowCount;
    record.lookupColumnCount = obj.m_lookupColumnCount;
    for (const auto &expression : obj.m_lookupExpressions)
      record.lookupExpressions.push_back(expression);
    record.lookupConnectionCodes = obj.m_lookupConnectionCodes;
    for (const auto &names : obj.m_lookupConnectionNames) {
      std::vector<std::string> converted;
      converted.reserve(names.size());
      for (const auto &name : names)
        converted.push_back(name);
      record.lookupConnectionNames.push_back(std::move(converted));
    }
    record.lookupEntryFlags282 = obj.m_lookupEntryFlags282;
    record.lookupEntryFlags281 = obj.m_lookupEntryFlags281;
    record.lookupFlag280 = obj.m_lookupFlag280;
    record.polarStretchPointCount = obj.m_polarStretchPointCount;
    record.polarStretchPointCoordinates.reserve(
        obj.m_polarStretchPoints.size() * 3);
    for (const auto &point : obj.m_polarStretchPoints) {
      record.polarStretchPointCoordinates.push_back(point.x);
      record.polarStretchPointCoordinates.push_back(point.y);
      record.polarStretchPointCoordinates.push_back(point.z);
    }
    record.polarStretchHandleCount = obj.m_polarStretchHandleCount;
    record.polarStretchHandles = obj.m_polarStretchHandles;
    record.polarStretchHandleShorts = obj.m_polarStretchHandleShorts;
    record.polarStretchCodeCount = obj.m_polarStretchCodeCount;
    record.polarStretchCodes = obj.m_polarStretchCodes;
    record.scaleOffsetX = obj.m_scaleOffset.x;
    record.scaleOffsetY = obj.m_scaleOffset.y;
    record.scaleOffsetZ = obj.m_scaleOffset.z;
    record.baseConnectionNames.reserve(obj.m_baseConnectionNames.size());
    for (const auto &n : obj.m_baseConnectionNames)
      record.baseConnectionNames.push_back(n);
    record.baseConnectionCodes = obj.m_baseConnectionCodes;
    record.scaleDependent = obj.m_scaleDependent;
    record.scaleBasePointX = obj.m_scaleBasePoint.x;
    record.scaleBasePointY = obj.m_scaleBasePoint.y;
    record.scaleBasePointZ = obj.m_scaleBasePoint.z;
    record.scaleConnectionNames.reserve(obj.m_scaleConnectionNames.size());
    for (const auto &n : obj.m_scaleConnectionNames)
      record.scaleConnectionNames.push_back(n);
    record.scaleConnectionCodes = obj.m_scaleConnectionCodes;
    record.stretchPointCount = obj.m_stretchPointCount;
    record.stretchPointCoordinates.reserve(obj.m_stretchPoints.size() * 2);
    for (const auto &p : obj.m_stretchPoints) {
      record.stretchPointCoordinates.push_back(p.x);
      record.stretchPointCoordinates.push_back(p.y);
    }
    record.handleReferenceCount = obj.m_handleReferenceCount;
    record.handleReferenceHandles = obj.m_handleReferenceHandles;
    record.handleReferenceIndexCounts = obj.m_handleReferenceIndexCounts;
    record.handleReferenceIndexes = obj.m_handleReferenceIndexes;
    record.codeReferenceCount = obj.m_codeReferenceCount;
    record.codeReferenceCodes = obj.m_codeReferenceCodes;
    record.codeReferenceIndexCounts = obj.m_codeReferenceIndexCounts;
    record.codeReferenceIndexes = obj.m_codeReferenceIndexes;
    record.adbVersion = obj.m_adbVersion;
    record.dimensionBaseVersion = obj.m_dimensionBaseVersion;
    record.dependencyName = obj.m_dependencyName;
    record.classVersion = obj.m_classVersion;
    record.bodyFullyDecoded = obj.m_bodyFullyDecoded;
    m_dynamicBlockObjects.push_back(std::move(record));
  }

  static CadValueRecord cadValueFromDrw(const DRW_CadValue &v) {
    CadValueRecord c;
    c.formatFlags = v.m_formatFlags;
    c.dataType = v.m_dataType;
    c.dataSize = v.m_dataSize;
    c.unitType = v.m_unitType;
    c.value = v.m_value;
    c.formatString = v.m_formatString;
    c.valueString = v.m_valueString;
    c.handle = v.m_handle;
    c.rawData = v.m_rawData;
    return c;
  }

  void addField(const DRW_Field &field) {
    FieldRecord record;
    record.handle = field.handle;
    record.parentHandle = field.parentHandle;
    record.evaluatorId = field.m_evaluatorId;
    record.fieldCode = field.m_fieldCode;
    record.formatString = field.m_formatString;
    record.evaluationOptionFlags = field.m_evaluationOptionFlags;
    record.filingOptionFlags = field.m_filingOptionFlags;
    record.fieldStateFlags = field.m_fieldStateFlags;
    record.evaluationStatusFlags = field.m_evaluationStatusFlags;
    record.evaluationErrorCode = field.m_evaluationErrorCode;
    record.evaluationErrorMessage = field.m_evaluationErrorMessage;
    record.value = cadValueFromDrw(field.m_value);
    record.valueString = field.m_valueString;
    record.valueStringLength = field.m_valueStringLength;
    record.childHandles = field.m_childHandles;
    record.objectHandles = field.m_objectHandles;
    record.appData = field.appData;
    record.extData = copyTableEntryExtData(field.extData);
    record.reactorHandles = field.reactorHandles;
    record.xDictHandle = field.xDictHandle;
    record.numReactors = field.reactorCount();
    record.xDictFlag = field.extensionDictionaryFlag();
    record.hasDsData = field.hasDataStorageBinaryData();
    record.typedPayloadComplete = field.hasCompleteDwgPayload();
    record.childValues.reserve(field.m_childValues.size());
    for (const auto &cv : field.m_childValues) {
      FieldChildValueRecord cvr;
      cvr.key = cv.m_key;
      cvr.value = cadValueFromDrw(cv.m_value);
      record.childValues.push_back(std::move(cvr));
    }
    m_fields.push_back(std::move(record));
  }

  const std::vector<RawObjectRecord> &rawObjects() const {
    return m_rawObjects;
  }
  // "Object" here means a DWG OBJECT, not an ENTITY: callers use this to
  // decide whether a reference target that could not be written natively
  // still names a real source record whose ownership edge must not be
  // silently severed. An entity's handle is never a valid OBJECT reference
  // target in the first place, so it does not qualify even when a raw
  // record for it exists.
  bool hasRawObjectForHandle(std::uint32_t handle) const {
    return std::any_of(m_rawObjects.cbegin(), m_rawObjects.cend(),
                       [handle](const RawObjectRecord &record) {
                         return record.handle == handle && !record.isEntity;
                       });
  }
  const std::vector<DRW_DwgFramePublication> &dwgFramePublications() const {
    return m_dwgFramePublications;
  }
  const std::vector<DRW_DwgDictionaryMembership> &
  dwgDictionaryMemberships() const {
    return m_dwgDictionaryMemberships;
  }
  const std::vector<DRW_DwgDictionaryWithDefaultMembership> &
  dwgDictionaryWithDefaultMemberships() const {
    return m_dwgDictionaryWithDefaultMemberships;
  }
  const std::vector<DRW_DwgGroupMembership> &dwgGroupMemberships() const {
    return m_dwgGroupMemberships;
  }
  const std::vector<DRW_DwgSortEntsMembership> &dwgSortEntsMemberships() const {
    return m_dwgSortEntsMemberships;
  }
  const std::vector<DRW_DwgFieldListMembership> &
  dwgFieldListMemberships() const {
    return m_dwgFieldListMemberships;
  }
  const std::vector<DRW_DwgFieldPayloadReceipt> &
  dwgFieldPayloadReceipts() const {
    return m_dwgFieldPayloadReceipts;
  }
  const std::vector<DRW_DwgTypedReference> &dwgTypedReferences() const {
    return m_dwgTypedReferences;
  }
  const std::vector<DRW_DwgBlockReachability> &dwgBlockReachabilities() const {
    return m_dwgBlockReachabilities;
  }
  bool dwgFramePublicationCoverageComplete() const {
    return m_dwgFramePublicationCoverageComplete;
  }
  const std::vector<std::uint32_t> &dwgFramePublicationConflicts() const {
    return m_dwgFramePublicationConflicts;
  }
  const DRW_DwgFrameCoverageReport &dwgFrameCoverageReport() const {
    return m_dwgFrameCoverageReport;
  }
  const DRW_DwgClassCoverageReport &dwgClassCoverageReport() const {
    return m_dwgClassCoverageReport;
  }
  DwgSourceGraphResult buildDwgSourceGraph() const {
    return buildDwgSourceGraphInventory(
        m_dwgFrameCoverageReport, m_dwgClassCoverageReport,
        m_dwgFramePublications, m_dwgDictionaryMemberships,
        m_dwgGroupMemberships, m_dwgSortEntsMemberships,
        m_dwgFieldListMemberships, m_dwgTypedReferences,
        m_dwgBlockReachabilities, m_dwgFramePublicationConflicts);
  }
  bool hasDwgFramePublicationForHandle(std::uint32_t handle) const {
    return std::any_of(m_dwgFramePublications.cbegin(),
                       m_dwgFramePublications.cend(),
                       [handle](const DRW_DwgFramePublication &publication) {
                         return publication.m_handle == handle;
                       });
  }
  //! Strict receipt proof: every non-null member must have a source FIELD
  //! frame, exactly as read.
  DwgFieldListSourceAuthorization
  authorizeDwgFieldListSource(const FieldListRecord &record) const {
    return authorizeDwgFieldListSourceImpl(record, false);
  }

  //! The proof the exporter needs. Identical to the strict one except for a
  //! member whose handle names no object frame of the source file at all: no
  //! FIELD frame published for it and no frame of any kind in the coverage
  //! report. Such a member points at nothing, so it neither proves nor
  //! disproves anything about the list; the exporter may drop it (it is
  //! reported in framelessMembers). Everything else still refuses: a member
  //! that has a frame but not a valid FIELD one, an ambiguous frame, a
  //! receipt that does not match the record, incomplete coverage.
  DwgFieldListSourceAuthorization
  authorizeDwgFieldListSourceForExport(const FieldListRecord &record) const {
    return authorizeDwgFieldListSourceImpl(record, true);
  }

private:
  DwgFieldListSourceAuthorization
  authorizeDwgFieldListSourceImpl(const FieldListRecord &record,
                                  bool tolerateFramelessMembers) const {
    const auto publicationMatches =
        [&record](const DRW_DwgFramePublication &value) {
          return value.m_handle == record.handle;
        };
    const auto membershipMatches =
        [&record](const DRW_DwgFieldListMembership &value) {
          return value.m_listHandle == record.handle;
        };
    const auto coverageMatches =
        [](const DRW_DwgFrameCoverageEntry &coverage,
           const DRW_DwgFramePublication &publication) {
          return coverage.m_handle == publication.m_handle &&
                 coverage.m_sourceOffset == publication.m_sourceOffset &&
                 coverage.m_sourceMapOrdinal ==
                     publication.m_sourceMapOrdinal &&
                 coverage.m_sourceOffsetSpace ==
                     publication.m_sourceOffsetSpace &&
                 coverage.m_disposition == DRW_DwgFrameDisposition::Published &&
                 coverage.m_publicationCount == 1u;
        };
    const auto hasExactCoverage =
        [&coverageMatches, this](const DRW_DwgFramePublication &publication) {
          return std::count_if(m_dwgFrameCoverageReport.m_entries.cbegin(),
                               m_dwgFrameCoverageReport.m_entries.cend(),
                               [&coverageMatches, &publication](
                                   const DRW_DwgFrameCoverageEntry &coverage) {
                                 return coverageMatches(coverage, publication);
                               }) == 1u;
        };

    std::vector<const DRW_DwgFramePublication *> publications;
    for (const DRW_DwgFramePublication &publication : m_dwgFramePublications) {
      if (publicationMatches(publication))
        publications.push_back(&publication);
    }
    std::vector<const DRW_DwgFieldListMembership *> memberships;
    for (const DRW_DwgFieldListMembership &membership :
         m_dwgFieldListMemberships) {
      if (membershipMatches(membership))
        memberships.push_back(&membership);
    }
    if (publications.empty()) {
      return {memberships.empty()
                  ? DwgFieldListSourceAuthorizationStatus::NotDwgSource
                  : DwgFieldListSourceAuthorizationStatus::OrphanMembership};
    }
    if (publications.size() != 1u) {
      return {DwgFieldListSourceAuthorizationStatus::DuplicateSourceFrame};
    }
    const DRW_DwgFramePublication &publication = *publications.front();
    if (!isDwgFieldListPublication(publication) ||
        publication.m_version < DRW::AC1015 ||
        !publication.m_hasSourceLocation ||
        !publication.m_classStreamOrdinal.has_value()) {
      return {DwgFieldListSourceAuthorizationStatus::InvalidSourceFrame};
    }
    const std::size_t sameHandleCoverage = std::count_if(
        m_dwgFrameCoverageReport.m_entries.cbegin(),
        m_dwgFrameCoverageReport.m_entries.cend(),
        [&publication](const DRW_DwgFrameCoverageEntry &coverage) {
          return coverage.m_handle == publication.m_handle;
        });
    if (sameHandleCoverage == 0u) {
      return {DwgFieldListSourceAuthorizationStatus::MissingSourceCoverage};
    }
    if (sameHandleCoverage != 1u || !hasExactCoverage(publication)) {
      return {DwgFieldListSourceAuthorizationStatus::MismatchedSourceCoverage};
    }
    if (memberships.empty()) {
      return {DwgFieldListSourceAuthorizationStatus::MissingMembership};
    }
    if (memberships.size() != 1u) {
      return {DwgFieldListSourceAuthorizationStatus::DuplicateMembership};
    }
    const DRW_DwgFieldListMembership &membership = *memberships.front();
    if (!membership.m_complete || !membership.m_hasSourceLocation) {
      return {DwgFieldListSourceAuthorizationStatus::IncompleteMembership};
    }
    if (membership.m_entries.size() > DRW_Field::kMaxItems ||
        membership.m_version < DRW::AC1015 ||
        !membership.m_classStreamOrdinal.has_value()) {
      return {DwgFieldListSourceAuthorizationStatus::InvalidMembership};
    }
    if (membership.m_version != publication.m_version ||
        membership.m_sourceOffset != publication.m_sourceOffset ||
        membership.m_sourceMapOrdinal != publication.m_sourceMapOrdinal ||
        membership.m_sourceOffsetSpace != publication.m_sourceOffsetSpace ||
        membership.m_encodedType != publication.m_encodedType ||
        membership.m_resolvedType != publication.m_resolvedType ||
        membership.m_recordName != publication.m_recordName ||
        membership.m_className != publication.m_className ||
        membership.m_classStreamOrdinal != publication.m_classStreamOrdinal ||
        membership.m_entries.size() != record.fieldHandles.size()) {
      return {DwgFieldListSourceAuthorizationStatus::MismatchedMembership};
    }
    std::vector<std::uint32_t> framelessMembers;
    for (std::size_t ordinal = 0; ordinal < membership.m_entries.size();
         ++ordinal) {
      const DRW_DwgFieldListMembership::Entry &entry =
          membership.m_entries[ordinal];
      if (entry.m_ordinal != static_cast<std::uint32_t>(ordinal)) {
        return {DwgFieldListSourceAuthorizationStatus::InvalidMembership};
      }
      if (entry.m_fieldHandle != record.fieldHandles[ordinal]) {
        return {DwgFieldListSourceAuthorizationStatus::MismatchedMembership};
      }
      if (entry.m_fieldHandle == DRW::NoHandle)
        continue;
      std::vector<const DRW_DwgFramePublication *> fields;
      for (const DRW_DwgFramePublication &candidate : m_dwgFramePublications) {
        if (candidate.m_handle == entry.m_fieldHandle)
          fields.push_back(&candidate);
      }
      if (fields.empty()) {
        // No FIELD frame was published for the member. It names no object
        // frame of the file when the coverage report -- which lists every
        // frame of the file, published or not -- has no entry for it either.
        // A frame that exists but was never published is a real problem (a
        // FIELD that could not be read), not a dangling pointer: refused.
        const bool namesAFrame = std::any_of(
            m_dwgFrameCoverageReport.m_entries.cbegin(),
            m_dwgFrameCoverageReport.m_entries.cend(),
            [&entry](const DRW_DwgFrameCoverageEntry &coverage) {
              return coverage.m_handle == entry.m_fieldHandle;
            });
        if (tolerateFramelessMembers && !namesAFrame) {
          framelessMembers.push_back(static_cast<std::uint32_t>(ordinal));
          continue;
        }
        return {DwgFieldListSourceAuthorizationStatus::MissingFieldEndpoint};
      }
      if (fields.size() != 1u) {
        return {DwgFieldListSourceAuthorizationStatus::DuplicateFieldEndpoint};
      }
      const DRW_DwgFramePublication &field = *fields.front();
      if (!isDwgFieldPublication(field) || !field.m_hasSourceLocation ||
          !field.m_classStreamOrdinal.has_value() || !hasExactCoverage(field)) {
        return {DwgFieldListSourceAuthorizationStatus::InvalidFieldEndpoint};
      }
    }
    if (!m_dwgFramePublicationCoverageComplete) {
      return {DwgFieldListSourceAuthorizationStatus::FrameCoverageIncomplete};
    }
    DwgFieldListSourceAuthorization authorization;
    authorization.status = DwgFieldListSourceAuthorizationStatus::Authorized;
    authorization.framelessMembers = std::move(framelessMembers);
    return authorization;
  }

  static bool sameDwgFieldVariant(const DRW_Variant &left,
                                  const DRW_Variant &right) {
    if (left.code() != right.code() || left.type() != right.type() ||
        left.isLayerRef() != right.isLayerRef()) {
      return false;
    }
    switch (left.type()) {
    case DRW_Variant::STRING:
      return std::string(left.c_str()) == std::string(right.c_str());
    case DRW_Variant::INTEGER:
      return left.i_val() == right.i_val();
    case DRW_Variant::INTEGER64:
      return left.i64_val() == right.i64_val();
    case DRW_Variant::DOUBLE:
      return left.d_val() == right.d_val();
    case DRW_Variant::COORD: {
      const DRW_Coord *leftCoord = left.coord();
      const DRW_Coord *rightCoord = right.coord();
      return leftCoord != nullptr && rightCoord != nullptr &&
             leftCoord->x == rightCoord->x && leftCoord->y == rightCoord->y &&
             leftCoord->z == rightCoord->z;
    }
    case DRW_Variant::BINARY: {
      const auto *leftBinary = left.binary();
      const auto *rightBinary = right.binary();
      return leftBinary != nullptr && rightBinary != nullptr &&
             *leftBinary == *rightBinary;
    }
    case DRW_Variant::INVALID:
      return true;
    }
    return false;
  }

  static bool sameDwgFieldCadValue(const CadValueRecord &left,
                                   const DRW_CadValue &right) {
    return left.formatFlags == right.m_formatFlags &&
           left.dataType == right.m_dataType &&
           left.dataSize == right.m_dataSize &&
           left.unitType == right.m_unitType &&
           sameDwgFieldVariant(left.value, right.m_value) &&
           left.formatString == right.m_formatString &&
           left.valueString == right.m_valueString &&
           left.handle == right.m_handle && left.rawData == right.m_rawData;
  }

  static bool
  sameDwgFieldAppData(const std::list<std::list<DRW_Variant>> &left,
                      const std::list<std::list<DRW_Variant>> &right) {
    if (left.size() != right.size())
      return false;
    auto leftGroup = left.cbegin();
    auto rightGroup = right.cbegin();
    for (; leftGroup != left.cend(); ++leftGroup, ++rightGroup) {
      if (leftGroup->size() != rightGroup->size())
        return false;
      auto leftValue = leftGroup->cbegin();
      auto rightValue = rightGroup->cbegin();
      for (; leftValue != leftGroup->cend(); ++leftValue, ++rightValue) {
        if (!sameDwgFieldVariant(*leftValue, *rightValue))
          return false;
      }
    }
    return true;
  }

  static bool
  sameDwgFieldExtData(const std::vector<std::shared_ptr<DRW_Variant>> &left,
                      const std::vector<DRW_Variant *> &right) {
    if (left.size() != right.size())
      return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
      if (static_cast<bool>(left[index]) != (right[index] != nullptr) ||
          (left[index] != nullptr &&
           !sameDwgFieldVariant(*left[index], *right[index]))) {
        return false;
      }
    }
    return true;
  }

  static bool sameDwgFieldRecord(const FieldRecord &left,
                                 const DRW_Field &right) {
    if (left.handle != right.handle ||
        left.parentHandle != right.parentHandle ||
        left.evaluatorId != right.m_evaluatorId ||
        left.fieldCode != right.m_fieldCode ||
        left.formatString != right.m_formatString ||
        left.evaluationOptionFlags != right.m_evaluationOptionFlags ||
        left.filingOptionFlags != right.m_filingOptionFlags ||
        left.fieldStateFlags != right.m_fieldStateFlags ||
        left.evaluationStatusFlags != right.m_evaluationStatusFlags ||
        left.evaluationErrorCode != right.m_evaluationErrorCode ||
        left.evaluationErrorMessage != right.m_evaluationErrorMessage ||
        !sameDwgFieldCadValue(left.value, right.m_value) ||
        left.valueString != right.m_valueString ||
        left.valueStringLength != right.m_valueStringLength ||
        left.childHandles != right.m_childHandles ||
        left.objectHandles != right.m_objectHandles ||
        !sameDwgFieldAppData(left.appData, right.appData) ||
        !sameDwgFieldExtData(left.extData, right.extData) ||
        left.reactorHandles != right.reactorHandles ||
        left.xDictHandle != right.xDictHandle ||
        left.numReactors != right.reactorCount() ||
        left.xDictFlag != right.extensionDictionaryFlag() ||
        left.hasDsData != right.hasDataStorageBinaryData() ||
        !left.typedPayloadComplete ||
        left.childValues.size() != right.m_childValues.size()) {
      return false;
    }
    for (std::size_t index = 0; index < left.childValues.size(); ++index) {
      if (left.childValues[index].key != right.m_childValues[index].m_key ||
          !sameDwgFieldCadValue(left.childValues[index].value,
                                right.m_childValues[index].m_value)) {
        return false;
      }
    }
    return true;
  }

  static bool sameDwgFieldListRecord(const FieldListRecord &left,
                                     const DRW_FieldList &right) {
    return left.handle == right.handle &&
           left.parentHandle == right.parentHandle &&
           left.unknown == right.m_unknown &&
           left.fieldHandles == right.m_fieldHandles &&
           sameDwgFieldAppData(left.appData, right.appData) &&
           sameDwgFieldExtData(left.extData, right.extData) &&
           left.reactorHandles == right.reactorHandles &&
           left.xDictHandle == right.xDictHandle &&
           left.numReactors == right.reactorCount() &&
           left.xDictFlag == right.extensionDictionaryFlag() &&
           left.hasDsData == right.hasDataStorageBinaryData();
  }

public:
  //! Exact typed FIELD comparison used to validate a frozen export payload.
  static bool matchesDwgFieldRecord(const FieldRecord &record,
                                    const DRW_Field &field) {
    return sameDwgFieldRecord(record, field);
  }

  //! Exact typed FIELDLIST comparison used to validate a frozen export payload.
  static bool matchesDwgFieldListRecord(const FieldListRecord &record,
                                        const DRW_FieldList &fieldList) {
    return sameDwgFieldListRecord(record, fieldList);
  }

  DwgFieldSourceAuthorization
  authorizeDwgFieldSource(const FieldRecord &record) const {
    const auto publicationMatches =
        [&record](const DRW_DwgFramePublication &value) {
          return value.m_handle == record.handle;
        };
    const auto receiptMatches =
        [&record](const DRW_DwgFieldPayloadReceipt &value) {
          return value.m_fieldHandle == record.handle;
        };
    const auto coverageMatches =
        [](const DRW_DwgFrameCoverageEntry &coverage,
           const DRW_DwgFramePublication &publication) {
          return coverage.m_handle == publication.m_handle &&
                 coverage.m_sourceOffset == publication.m_sourceOffset &&
                 coverage.m_sourceMapOrdinal ==
                     publication.m_sourceMapOrdinal &&
                 coverage.m_sourceOffsetSpace ==
                     publication.m_sourceOffsetSpace &&
                 coverage.m_disposition == DRW_DwgFrameDisposition::Published &&
                 coverage.m_publicationCount == 1u;
        };
    const auto hasExactCoverage =
        [&coverageMatches, this](const DRW_DwgFramePublication &publication) {
          return std::count_if(m_dwgFrameCoverageReport.m_entries.cbegin(),
                               m_dwgFrameCoverageReport.m_entries.cend(),
                               [&coverageMatches, &publication](
                                   const DRW_DwgFrameCoverageEntry &coverage) {
                                 return coverageMatches(coverage, publication);
                               }) == 1u;
        };

    std::vector<const DRW_DwgFramePublication *> publications;
    for (const DRW_DwgFramePublication &publication : m_dwgFramePublications) {
      if (publicationMatches(publication))
        publications.push_back(&publication);
    }
    std::vector<const DRW_DwgFieldPayloadReceipt *> receipts;
    for (const DRW_DwgFieldPayloadReceipt &receipt :
         m_dwgFieldPayloadReceipts) {
      if (receiptMatches(receipt))
        receipts.push_back(&receipt);
    }
    if (publications.empty()) {
      return {receipts.empty()
                  ? DwgFieldSourceAuthorizationStatus::NotDwgSource
                  : DwgFieldSourceAuthorizationStatus::OrphanPayload};
    }
    if (publications.size() != 1u) {
      return {DwgFieldSourceAuthorizationStatus::DuplicateSourceFrame};
    }
    if (!m_dwgFramePublicationCoverageComplete) {
      return {DwgFieldSourceAuthorizationStatus::FrameCoverageIncomplete};
    }
    const DRW_DwgFramePublication &publication = *publications.front();
    if (!isDwgFieldPublication(publication) ||
        publication.m_version < DRW::AC1015 ||
        !publication.m_hasSourceLocation ||
        !publication.m_classStreamOrdinal.has_value()) {
      return {DwgFieldSourceAuthorizationStatus::InvalidSourceFrame};
    }
    const std::size_t sameHandleCoverage = std::count_if(
        m_dwgFrameCoverageReport.m_entries.cbegin(),
        m_dwgFrameCoverageReport.m_entries.cend(),
        [&publication](const DRW_DwgFrameCoverageEntry &coverage) {
          return coverage.m_handle == publication.m_handle;
        });
    if (sameHandleCoverage == 0u) {
      return {DwgFieldSourceAuthorizationStatus::MissingSourceCoverage};
    }
    if (sameHandleCoverage != 1u || !hasExactCoverage(publication)) {
      return {DwgFieldSourceAuthorizationStatus::MismatchedSourceCoverage};
    }
    if (receipts.empty()) {
      return {DwgFieldSourceAuthorizationStatus::MissingPayload};
    }
    if (receipts.size() != 1u) {
      return {DwgFieldSourceAuthorizationStatus::DuplicatePayload};
    }
    const DRW_DwgFieldPayloadReceipt &receipt = *receipts.front();
    if (!receipt.m_complete || !receipt.m_hasSourceLocation ||
        !receipt.m_field.hasCompleteDwgPayload()) {
      return {DwgFieldSourceAuthorizationStatus::IncompletePayload};
    }
    if (receipt.m_version < DRW::AC1015 ||
        !receipt.m_classStreamOrdinal.has_value() ||
        !receipt.m_field.isDwgPayloadValid(receipt.m_version)) {
      return {DwgFieldSourceAuthorizationStatus::InvalidPayload};
    }
    if (receipt.m_version != publication.m_version ||
        receipt.m_sourceOffset != publication.m_sourceOffset ||
        receipt.m_sourceMapOrdinal != publication.m_sourceMapOrdinal ||
        receipt.m_sourceOffsetSpace != publication.m_sourceOffsetSpace ||
        receipt.m_encodedType != publication.m_encodedType ||
        receipt.m_resolvedType != publication.m_resolvedType ||
        receipt.m_recordName != publication.m_recordName ||
        receipt.m_className != publication.m_className ||
        receipt.m_classStreamOrdinal != publication.m_classStreamOrdinal ||
        receipt.m_field.handle != record.handle ||
        !sameDwgFieldRecord(record, receipt.m_field)) {
      return {DwgFieldSourceAuthorizationStatus::MismatchedPayload};
    }
    return {DwgFieldSourceAuthorizationStatus::Authorized};
  }

  DwgDictionarySourceAuthorization
  authorizeDwgDictionarySource(const DictionaryRecord &record) const {
    const auto publicationMatches =
        [&record](const DRW_DwgFramePublication &value) {
          return value.m_handle == record.handle;
        };
    const auto membershipMatches =
        [&record](const DRW_DwgDictionaryMembership &value) {
          return value.m_dictionaryHandle == record.handle;
        };
    const auto coverageMatches =
        [](const DRW_DwgFrameCoverageEntry &coverage,
           const DRW_DwgFramePublication &publication) {
          return coverage.m_handle == publication.m_handle &&
                 coverage.m_sourceOffset == publication.m_sourceOffset &&
                 coverage.m_sourceMapOrdinal ==
                     publication.m_sourceMapOrdinal &&
                 coverage.m_sourceOffsetSpace ==
                     publication.m_sourceOffsetSpace &&
                 coverage.m_disposition == DRW_DwgFrameDisposition::Published &&
                 coverage.m_publicationCount == 1u;
        };
    const auto hasExactCoverage =
        [&coverageMatches, this](const DRW_DwgFramePublication &publication) {
          return std::count_if(m_dwgFrameCoverageReport.m_entries.cbegin(),
                               m_dwgFrameCoverageReport.m_entries.cend(),
                               [&coverageMatches, &publication](
                                   const DRW_DwgFrameCoverageEntry &coverage) {
                                 return coverageMatches(coverage, publication);
                               }) == 1u;
        };

    std::vector<const DRW_DwgFramePublication *> publications;
    for (const DRW_DwgFramePublication &publication : m_dwgFramePublications) {
      if (publicationMatches(publication))
        publications.push_back(&publication);
    }
    std::vector<const DRW_DwgDictionaryMembership *> memberships;
    for (const DRW_DwgDictionaryMembership &membership :
         m_dwgDictionaryMemberships) {
      if (membershipMatches(membership))
        memberships.push_back(&membership);
    }
    if (publications.empty()) {
      return {memberships.empty()
                  ? DwgDictionarySourceAuthorizationStatus::NotDwgSource
                  : DwgDictionarySourceAuthorizationStatus::OrphanMembership};
    }
    if (!m_dwgFramePublicationCoverageComplete) {
      return {DwgDictionarySourceAuthorizationStatus::FrameCoverageIncomplete};
    }
    if (publications.size() != 1u) {
      return {DwgDictionarySourceAuthorizationStatus::DuplicateSourceFrame};
    }
    const DRW_DwgFramePublication &publication = *publications.front();
    if (!isDwgDictionaryPublication(publication) ||
        !publication.m_hasSourceLocation) {
      return {DwgDictionarySourceAuthorizationStatus::InvalidSourceFrame};
    }
    const std::size_t sameHandleCoverage = std::count_if(
        m_dwgFrameCoverageReport.m_entries.cbegin(),
        m_dwgFrameCoverageReport.m_entries.cend(),
        [&publication](const DRW_DwgFrameCoverageEntry &coverage) {
          return coverage.m_handle == publication.m_handle;
        });
    if (sameHandleCoverage == 0u) {
      return {DwgDictionarySourceAuthorizationStatus::MissingSourceCoverage};
    }
    if (sameHandleCoverage != 1u || !hasExactCoverage(publication)) {
      return {DwgDictionarySourceAuthorizationStatus::MismatchedSourceCoverage};
    }
    if (memberships.empty()) {
      return {DwgDictionarySourceAuthorizationStatus::MissingMembership};
    }
    if (memberships.size() != 1u) {
      return {DwgDictionarySourceAuthorizationStatus::DuplicateMembership};
    }
    const DRW_DwgDictionaryMembership &membership = *memberships.front();
    if (!membership.m_complete || !membership.m_hasSourceLocation) {
      return {DwgDictionarySourceAuthorizationStatus::IncompleteMembership};
    }
    if (membership.m_entries.size() > DRW_Dictionary::kMaxEntries) {
      return {DwgDictionarySourceAuthorizationStatus::InvalidMembership};
    }
    if (membership.m_version != publication.m_version ||
        membership.m_sourceOffset != publication.m_sourceOffset ||
        membership.m_sourceMapOrdinal != publication.m_sourceMapOrdinal ||
        membership.m_sourceOffsetSpace != publication.m_sourceOffsetSpace ||
        membership.m_entries.size() != record.entries.size()) {
      return {DwgDictionarySourceAuthorizationStatus::MismatchedMembership};
    }
    std::set<std::string> names;
    std::set<std::uint32_t> handles;
    for (std::size_t ordinal = 0; ordinal < membership.m_entries.size();
         ++ordinal) {
      const DRW_DwgDictionaryMembership::Entry &entry =
          membership.m_entries[ordinal];
      if (entry.m_name.empty() || entry.m_handle == DRW::NoHandle ||
          !names.insert(entry.m_name).second ||
          !handles.insert(entry.m_handle).second) {
        return {DwgDictionarySourceAuthorizationStatus::InvalidMembership};
      }
      if (entry.m_name != record.entries[ordinal].name ||
          entry.m_handle != record.entries[ordinal].handle) {
        return {DwgDictionarySourceAuthorizationStatus::MismatchedMembership};
      }
    }
    return {DwgDictionarySourceAuthorizationStatus::Authorized};
  }
  DwgDictionaryWithDefaultSourceAuthorization
  authorizeDwgDictionaryWithDefaultSource(
      const DictionaryWithDefaultRecord &record) const {
    const auto publicationMatches =
        [&record](const DRW_DwgFramePublication &value) {
          return value.m_handle == record.handle;
        };
    const auto membershipMatches =
        [&record](const DRW_DwgDictionaryWithDefaultMembership &value) {
          return value.m_dictionaryHandle == record.handle;
        };
    const auto coverageMatches =
        [](const DRW_DwgFrameCoverageEntry &coverage,
           const DRW_DwgFramePublication &publication) {
          return coverage.m_handle == publication.m_handle &&
                 coverage.m_sourceOffset == publication.m_sourceOffset &&
                 coverage.m_sourceMapOrdinal ==
                     publication.m_sourceMapOrdinal &&
                 coverage.m_sourceOffsetSpace ==
                     publication.m_sourceOffsetSpace &&
                 coverage.m_disposition == DRW_DwgFrameDisposition::Published &&
                 coverage.m_publicationCount == 1u;
        };
    const auto hasExactCoverage =
        [&coverageMatches, this](const DRW_DwgFramePublication &publication) {
          return std::count_if(m_dwgFrameCoverageReport.m_entries.cbegin(),
                               m_dwgFrameCoverageReport.m_entries.cend(),
                               [&coverageMatches, &publication](
                                   const DRW_DwgFrameCoverageEntry &coverage) {
                                 return coverageMatches(coverage, publication);
                               }) == 1u;
        };

    std::vector<const DRW_DwgFramePublication *> publications;
    for (const DRW_DwgFramePublication &publication : m_dwgFramePublications) {
      if (publicationMatches(publication))
        publications.push_back(&publication);
    }
    std::vector<const DRW_DwgDictionaryWithDefaultMembership *> memberships;
    for (const DRW_DwgDictionaryWithDefaultMembership &membership :
         m_dwgDictionaryWithDefaultMemberships) {
      if (membershipMatches(membership))
        memberships.push_back(&membership);
    }
    if (publications.empty()) {
      return {
          memberships.empty()
              ? DwgDictionaryWithDefaultSourceAuthorizationStatus::NotDwgSource
              : DwgDictionaryWithDefaultSourceAuthorizationStatus::
                    OrphanMembership};
    }
    if (!m_dwgFramePublicationCoverageComplete) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  FrameCoverageIncomplete};
    }
    if (publications.size() != 1u) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  DuplicateSourceFrame};
    }
    const DRW_DwgFramePublication &publication = *publications.front();
    if (!isDwgDictionaryWithDefaultPublication(publication) ||
        publication.m_version < DRW::AC1015 ||
        !publication.m_hasSourceLocation ||
        !publication.m_classStreamOrdinal.has_value()) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  InvalidSourceFrame};
    }
    const std::size_t sameHandleCoverage = std::count_if(
        m_dwgFrameCoverageReport.m_entries.cbegin(),
        m_dwgFrameCoverageReport.m_entries.cend(),
        [&publication](const DRW_DwgFrameCoverageEntry &coverage) {
          return coverage.m_handle == publication.m_handle;
        });
    if (sameHandleCoverage == 0u) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  MissingSourceCoverage};
    }
    if (sameHandleCoverage != 1u || !hasExactCoverage(publication)) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  MismatchedSourceCoverage};
    }
    if (memberships.empty()) {
      return {
          DwgDictionaryWithDefaultSourceAuthorizationStatus::MissingMembership};
    }
    if (memberships.size() != 1u) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  DuplicateMembership};
    }
    const DRW_DwgDictionaryWithDefaultMembership &membership =
        *memberships.front();
    if (!membership.m_complete || !membership.m_hasSourceLocation) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  IncompleteMembership};
    }
    if (membership.m_entries.size() > DRW_Dictionary::kMaxEntries ||
        membership.m_version < DRW::AC1015 ||
        !membership.m_classStreamOrdinal.has_value() ||
        membership.m_hardOwner < 0 || membership.m_hardOwner > 1 ||
        membership.m_defaultEntryHandle == DRW::NoHandle) {
      return {
          DwgDictionaryWithDefaultSourceAuthorizationStatus::InvalidMembership};
    }
    if (membership.m_version != publication.m_version ||
        membership.m_sourceOffset != publication.m_sourceOffset ||
        membership.m_sourceMapOrdinal != publication.m_sourceMapOrdinal ||
        membership.m_sourceOffsetSpace != publication.m_sourceOffsetSpace ||
        membership.m_encodedType != publication.m_encodedType ||
        membership.m_resolvedType != publication.m_resolvedType ||
        membership.m_recordName != publication.m_recordName ||
        membership.m_className != publication.m_className ||
        membership.m_classStreamOrdinal != publication.m_classStreamOrdinal ||
        membership.m_cloning != record.cloning ||
        membership.m_hardOwner != record.hardOwner ||
        membership.m_defaultEntryHandle != record.defaultEntryHandle ||
        membership.m_entries.size() != record.entries.size()) {
      return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                  MismatchedMembership};
    }
    std::set<std::string> names;
    std::set<std::uint32_t> handles;
    for (std::size_t ordinal = 0; ordinal < membership.m_entries.size();
         ++ordinal) {
      const DRW_DwgDictionaryWithDefaultMembership::Entry &entry =
          membership.m_entries[ordinal];
      if (entry.m_name.empty() || entry.m_handle == DRW::NoHandle ||
          !names.insert(entry.m_name).second ||
          !handles.insert(entry.m_handle).second) {
        return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                    InvalidMembership};
      }
      if (entry.m_name != record.entries[ordinal].name ||
          entry.m_handle != record.entries[ordinal].handle) {
        return {DwgDictionaryWithDefaultSourceAuthorizationStatus::
                    MismatchedMembership};
      }
    }
    return {DwgDictionaryWithDefaultSourceAuthorizationStatus::Authorized};
  }
  const std::vector<RawDwgSectionRecord> &rawDwgSections() const {
    return m_rawDwgSections;
  }
  const std::vector<DataStorageRecord> &dataStorages() const {
    return m_dataStorages;
  }
  bool hasReplayableDataStorage(DRW::Version version) const {
    if (version <= DRW::AC1024)
      return false;
    for (const DataStorageRecord &storage : m_dataStorages) {
      if (storage.parseFailed || !storage.structurallyValid ||
          !storage.replayAllowed || storage.version != version)
        continue;
      for (const RawDwgSectionRecord &raw : m_rawDwgSections) {
        if (raw.name == storage.name && raw.version == version &&
            raw.replayState == ReplayState::ReplayAllowed &&
            !raw.data.empty()) {
          return true;
        }
      }
    }
    return false;
  }
  bool hasReplayableDataStorage(DRW::Version version,
                                std::uint64_t handle) const {
    if (version <= DRW::AC1024 || handle == 0)
      return false;
    for (const DataStorageRecord &storage : m_dataStorages) {
      if (storage.parseFailed || !storage.structurallyValid ||
          !storage.replayAllowed || storage.version != version ||
          storage.full.findRecordByHandle(handle) == nullptr)
        continue;
      for (const RawDwgSectionRecord &raw : m_rawDwgSections) {
        if (raw.name == storage.name && raw.version == version &&
            raw.replayState == ReplayState::ReplayAllowed &&
            !raw.data.empty()) {
          return true;
        }
      }
    }
    return false;
  }
  bool hasReplayableDataStorage(DRW::Version version,
                                const std::string &sectionName,
                                std::uint64_t handle) const {
    if (version <= DRW::AC1024 || sectionName.empty() || handle == 0)
      return false;
    for (const DataStorageRecord &storage : m_dataStorages) {
      if (storage.parseFailed || !storage.structurallyValid ||
          !storage.replayAllowed || storage.version != version ||
          storage.name != sectionName ||
          storage.full.findRecordByHandle(handle) == nullptr)
        continue;
      for (const RawDwgSectionRecord &raw : m_rawDwgSections) {
        if (raw.name == sectionName && raw.version == version &&
            raw.replayState == ReplayState::ReplayAllowed &&
            !raw.data.empty()) {
          return true;
        }
      }
    }
    return false;
  }
  const std::vector<SurfaceGeometryRecord> &surfaceGeometry() const {
    return m_surfaceGeometry;
  }
  const std::vector<DRW_RawDxfObject> &rawDxfObjects() const {
    return m_rawDxfObjects;
  }
  const std::vector<DRW_RawDxfObject> &rawDxfEntities() const {
    return m_rawDxfEntities;
  }
  const std::vector<DRW_RawDxfSection> &rawDxfSections() const {
    return m_rawDxfSections;
  }
  const std::vector<DRW_Class> &dxfClasses() const { return m_dxfClasses; }
  const std::map<std::uint32_t, DRW_LType> &lineTypes() const {
    return m_lineTypes;
  }
  const std::map<std::uint32_t, DRW_Textstyle> &textStyles() const {
    return m_textStyles;
  }
  const DRW_LType *findLineTypeTableEntryByName(const std::string &name) const {
    for (const auto &entry : m_lineTypeTableEntries) {
      if (tableNameEquals(entry.first, name))
        return &entry.second;
    }
    return nullptr;
  }
  const DRW_Textstyle *
  findTextStyleTableEntryByName(const std::string &name) const {
    for (const auto &entry : m_textStyleTableEntries) {
      if (tableNameEquals(entry.first, name))
        return &entry.second;
    }
    return nullptr;
  }
  const std::map<std::string, DRW_LType> &lineTypeTableEntries() const {
    return m_lineTypeTableEntries;
  }
  const std::map<std::string, DRW_Textstyle> &textStyleTableEntries() const {
    return m_textStyleTableEntries;
  }
  std::string lineTypeNameForHandle(std::uint32_t handle) const {
    const auto it = m_lineTypeNames.find(handle);
    return it == m_lineTypeNames.end() ? std::string{} : it->second;
  }
  std::string textStyleNameForHandle(std::uint32_t handle) const {
    const auto it = m_textStyleNames.find(handle);
    return it == m_textStyleNames.end() ? std::string{} : it->second;
  }
  const DRW_Layer *findLayerTableEntryByName(const std::string &name) const {
    const auto it = m_layerTableEntries.find(name);
    return it == m_layerTableEntries.end() ? nullptr : &it->second;
  }
  const DRW_Layer *findLayerTableEntryByIdentity(
      const std::shared_ptr<const void> &identity) const {
    const auto it = m_layerTableIdentities.find(identity);
    return it == m_layerTableIdentities.end() ? nullptr : findLayerTableEntryByName(it->second);
  }
  const DRW_Dimstyle *
  findDimStyleTableEntryByName(const std::string &name) const {
    for (const auto &entry : m_dimStyleTableEntries) {
      if (tableNameEquals(entry.first, name))
        return &entry.second;
    }
    return nullptr;
  }
  const DRW_AppId *findAppIdTableEntryByName(const std::string &name) const {
    for (const auto &entry : m_appIdTableEntries) {
      if (tableNameEquals(entry.first, name))
        return &entry.second;
    }
    return nullptr;
  }
  const std::map<std::string, DRW_AppId> &appIdTableEntries() const {
    return m_appIdTableEntries;
  }
  const std::vector<DRW_CsacDocumentOptions> &csacDocumentOptions() const {
    return m_csacDocumentOptions;
  }
  const std::vector<DRW_ContextDataManager> &contextDataManagers() const {
    return m_contextDataManagers;
  }
  const std::vector<DRW_ProxyEntity> &proxyEntities() const {
    return m_proxyEntities;
  }
  const std::vector<DRW_VbaProject> &vbaProjects() const {
    return m_vbaProjects;
  }
  const std::vector<DRW_PlotSettings> &plotSettings() const {
    return m_plotSettings;
  }
  const std::vector<DRW_ProxyObject> &proxyObjects() const {
    return m_proxyObjects;
  }

  // Source DWG version of the document this metadata was read from. Used to
  // gate raw-replay (both emit + CLASSES registration) on source==target.
  void setSourceDwgVersion(DRW::Version v) { m_sourceDwgVersion = v; }
  DRW::Version sourceDwgVersion() const { return m_sourceDwgVersion; }
  // Mark records delivered by a file reader, DWG or DXF. Records added later
  // through the generic metadata API must not inherit imported-carrier
  // identity.
  void markVportsImported() {
    for (VportRecord &record : m_vports)
      record.imported = true;
  }
  const std::vector<ViewRecord> &views() const { return m_views; }
  const std::vector<UcsRecord> &ucsRecords() const { return m_ucsRecords; }
  const std::vector<VportRecord> &vports() const { return m_vports; }
  const std::vector<ViewportEntityHeaderRecord> &viewportEntityHeaders() const {
    return m_viewportEntityHeaders;
  }
  const std::vector<VxControlRecord> &vxControls() const {
    return m_vxControls;
  }
  const std::vector<VxTableRecordRecord> &vxTableRecords() const {
    return m_vxTableRecords;
  }
  const std::vector<DocumentMappingRecord> &documentMappings() const {
    return m_documentMappings;
  }
  const std::vector<VisualStyleRecord> &visualStyles() const {
    return m_visualStyles;
  }
  const std::vector<LightRecord> &lights() const { return m_lights; }
  const std::vector<CameraRecord> &cameras() const { return m_cameras; }
  const std::vector<LightListRecord> &lightLists() const {
    return m_lightLists;
  }
  const std::vector<DataLinkRecord> &dataLinks() const { return m_dataLinks; }
  const std::vector<GeoMapImageRecord> &geoMapImages() const {
    return m_geoMapImages;
  }
  const std::vector<LayerFilterRecord> &layerFilters() const {
    return m_layerFilters;
  }
  const std::vector<GeoPositionMarkerRecord> &geoPositionMarkers() const {
    return m_geoPositionMarkers;
  }
  const std::vector<SectionObjectRecord> &sectionObjects() const {
    return m_sectionObjects;
  }
  const std::vector<TvDevicePropertiesRecord> &tvDeviceProperties() const {
    return m_tvDeviceProperties;
  }
  const std::vector<SunRecord> &suns() const { return m_suns; }
  const std::vector<BackgroundRecord> &backgrounds() const {
    return m_backgrounds;
  }
  const std::vector<MaterialRecord> &materials() const { return m_materials; }
  const std::vector<RenderSettingsRecord> &renderSettings() const {
    return m_renderSettings;
  }
  const std::vector<SunStudyRecord> &sunStudies() const { return m_sunStudies; }
  const std::vector<MotionPathRecord> &motionPaths() const {
    return m_motionPaths;
  }
  const std::vector<CurvePathRecord> &curvePaths() const {
    return m_curvePaths;
  }
  const std::vector<PointPathRecord> &pointPaths() const {
    return m_pointPaths;
  }
  const std::vector<ObjectPtrRecord> &objectPtrs() const {
    return m_objectPtrs;
  }
  const std::vector<PartialViewingIndexRecord> &partialViewingIndexes() const {
    return m_partialViewingIndexes;
  }
  const std::vector<DbColorRecord> &dbColors() const { return m_dbColors; }
  const std::vector<DimensionAssociationRecord> &dimensionAssociations() const {
    return m_dimensionAssociations;
  }
  const std::vector<EvaluationGraphRecord> &evaluationGraphs() const {
    return m_evaluationGraphs;
  }
  const std::vector<BlockRepresentationRecord> &
  blockRepresentationData() const {
    return m_blockRepresentationData;
  }
  const std::vector<SectionRecord> &sections() const { return m_sections; }
  const std::vector<ModelerGeometryRecord> &modelerGeometry() const {
    return m_modelerGeometry;
  }
  const std::vector<MeshRecord> &meshes() const { return m_meshes; }
  const std::vector<MeshSidecarRecord> &meshSidecars() const {
    return m_meshSidecars;
  }
  const std::vector<TableRecord> &tables() const { return m_tables; }
  const std::vector<TableFallbackEntityRecord> &tableFallbackEntities() const {
    return m_tableFallbackEntities;
  }
  const std::vector<CellStyleMapRecord> &cellStyleMaps() const {
    return m_cellStyleMaps;
  }
  const std::vector<AssociativeRecord> &associativeObjects() const {
    return m_associativeObjects;
  }
  const std::vector<AssociativeEdgeRecord> &associativeEdges() const {
    return m_associativeEdges;
  }
  const std::vector<AcShRecord> &acshObjects() const { return m_acshObjects; }
  const std::vector<MLeaderRecord> &mleaders() const { return m_mleaders; }
  const std::vector<MLeaderStyleRecord> &mleaderStyles() const {
    return m_mleaderStyles;
  }
  const std::vector<DetailViewStyleRecord> &detailViewStyles() const {
    return m_detailViewStyles;
  }
  const std::vector<SectionViewStyleRecord> &sectionViewStyles() const {
    return m_sectionViewStyles;
  }
  const std::vector<BreakDataRecord> &breakData() const { return m_breakData; }
  const std::vector<BreakPointRefRecord> &breakPointRefs() const {
    return m_breakPointRefs;
  }
  const std::vector<GroupRecord> &groups() const { return m_groups; }
  const std::vector<ImageDefinitionReactorRecord> &
  imageDefinitionReactors() const {
    return m_imageDefinitionReactors;
  }
  const std::vector<RasterImageRecord> &rasterImages() const {
    return m_rasterImages;
  }
  const std::vector<ImageDefinitionRecord> &imageDefinitions() const {
    return m_imageDefinitions;
  }
  const std::vector<UnderlayRecord> &underlays() const { return m_underlays; }
  const std::vector<UnderlayDefinitionRecord> &underlayDefinitions() const {
    return m_underlayDefinitions;
  }
  const std::vector<PointCloudDefinitionRecord> &pointCloudDefinitions() const {
    return m_pointCloudDefinitions;
  }
  const std::vector<NavisworksModelDefinitionRecord> &
  navisworksModelDefinitions() const {
    return m_navisworksModelDefinitions;
  }
  const std::vector<NavisworksModelRecord> &navisworksModels() const {
    return m_navisworksModels;
  }
  const std::vector<PointCloudColorMapRecord> &pointCloudColorMaps() const {
    return m_pointCloudColorMaps;
  }
  const std::vector<RasterVariablesRecord> &rasterVariables() const {
    return m_rasterVariables;
  }
  const std::vector<ShapeRecord> &shapes() const { return m_shapes; }
  void noteOleAmbiguousBlockScope() noexcept { m_oleAmbiguousBlockScope = true; }
  bool oleAmbiguousBlockScope() const noexcept { return m_oleAmbiguousBlockScope; }

  const std::vector<Ole2FrameRecord> &ole2Frames() const {
    return m_ole2Frames;
  }
  const std::vector<OleFrameRecord> &oleFrames() const { return m_oleFrames; }
  const std::vector<SpatialFilterRecord> &spatialFilters() const {
    return m_spatialFilters;
  }
  const std::vector<GeoDataRecord> &geoData() const { return m_geoData; }
  const std::vector<TableGeometryRecord> &tableGeometry() const {
    return m_tableGeometry;
  }
  const std::vector<PlaceholderRecord> &placeholders() const {
    return m_placeholders;
  }
  const std::vector<DictionaryRecord> &dictionaries() const {
    return m_dictionaries;
  }
  const std::vector<XRecordRecord> &xrecords() const { return m_xrecords; }
  const std::vector<LayoutRecord> &layouts() const { return m_layouts; }
  /** Non-const overload — UI-facing mutation hook (PR 9
   *  RS_Graphic::setLayoutMargins).  Direct callers must bump the
   *  modified flag themselves; prefer the RS_Graphic setters. */
  std::vector<LayoutRecord> &layouts() { return m_layouts; }
  // PR 8d.2a — five small no-storage OBJECTS families.
  const std::vector<ScaleRecord> &scales() const { return m_scales; }
  const std::vector<ObjectContextDataRecord> &objectContextData() const {
    return m_objectContextData;
  }
  const std::vector<MLineStyleRecord> &mlineStyles() const {
    return m_mlineStyles;
  }
  const std::vector<WipeoutVariablesRecord> &wipeoutVariables() const {
    return m_wipeoutVariables;
  }
  const std::vector<IDBufferRecord> &idBuffers() const { return m_idBuffers; }
  const std::vector<IndexRecord> &indexes() const { return m_indexes; }
  const std::vector<LayerIndexRecord> &layerIndexes() const {
    return m_layerIndexes;
  }
  const std::vector<SpatialIndexRecord> &spatialIndexes() const {
    return m_spatialIndexes;
  }
  const std::vector<DictionaryVarRecord> &dictionaryVars() const {
    return m_dictionaryVars;
  }
  // PR 8d.2b — four larger no-storage OBJECTS families.
  const std::vector<DictionaryWithDefaultRecord> &
  dictionariesWithDefault() const {
    return m_dictionariesWithDefault;
  }
  const std::vector<SortEntsTableRecord> &sortEntsTables() const {
    return m_sortEntsTables;
  }
  const std::vector<FieldListRecord> &fieldLists() const {
    return m_fieldLists;
  }
  const std::vector<DataTableRecord> &dataTables() const {
    return m_dataTables;
  }
  const std::vector<DynamicBlockRecord> &dynamicBlockObjects() const {
    return m_dynamicBlockObjects;
  }
  const std::vector<FieldRecord> &fields() const { return m_fields; }

  RawObjectFamilyCounts rawObjectFamilyCounts() const {
    RawObjectFamilyCounts counts;
    for (const RawObjectRecord &record : m_rawObjects)
      incrementRawObjectFamilyCount(counts, record.family);
    return counts;
  }

  std::vector<const RawObjectRecord *>
  findRawObjectsByFamily(RawObjectFamily family) const {
    std::vector<const RawObjectRecord *> result;
    for (const RawObjectRecord &record : m_rawObjects) {
      if (record.family == family)
        result.push_back(&record);
    }
    return result;
  }

  const TableRecord *findTableByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const TableRecord &record : m_tables) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const TableRecord *findTableStyleByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const TableRecord &record : m_tables) {
      if (isTableStyleRecord(record) && record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const TableRecord *>
  findTableStylesReferencingHandle(std::uint32_t handle) const {
    std::vector<const TableRecord *> result;
    if (handle == 0)
      return result;
    for (const TableRecord &record : m_tables) {
      if (isTableStyleRecord(record) && tableRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const TableRecord *>
  findTablesUsingStyle(std::uint32_t styleHandle) const {
    std::vector<const TableRecord *> result;
    if (styleHandle == 0)
      return result;
    for (const TableRecord &record : m_tables) {
      if (!isTableStyleRecord(record) && record.tableStyleHandle == styleHandle)
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const TableRecord *>
  findTablesReferencingHandle(std::uint32_t handle) const {
    std::vector<const TableRecord *> result;
    if (handle == 0)
      return result;
    for (const TableRecord &record : m_tables) {
      if (!isTableStyleRecord(record) && tableRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const TableFallbackEntityRecord *>
  findTableFallbackEntities(std::uint32_t tableHandle) const {
    std::vector<const TableFallbackEntityRecord *> result;
    if (tableHandle == 0)
      return result;
    for (const TableFallbackEntityRecord &record : m_tableFallbackEntities) {
      if (record.tableHandle == tableHandle)
        result.push_back(&record);
    }
    return result;
  }
  const TableRecord *
  findTableByFallbackEntityId(unsigned long long entityId) const {
    if (entityId == 0)
      return nullptr;
    for (const TableFallbackEntityRecord &fallback : m_tableFallbackEntities) {
      if (fallback.entityId == entityId)
        return findTableByHandle(fallback.tableHandle);
    }
    return nullptr;
  }
  const CellStyleMapRecord *
  findCellStyleMapByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const CellStyleMapRecord &record : m_cellStyleMaps) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const CellStyleMapRecord *>
  findCellStylesById(int styleId) const {
    std::vector<const CellStyleMapRecord *> result;
    if (styleId == 0)
      return result;
    for (const CellStyleMapRecord &record : m_cellStyleMaps) {
      if (containsValue(record.m_styleIds, styleId))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const CellStyleMapRecord *>
  findCellStyleMapsReferencingHandle(std::uint32_t handle) const {
    std::vector<const CellStyleMapRecord *> result;
    if (handle == 0)
      return result;
    for (const CellStyleMapRecord &record : m_cellStyleMaps) {
      if (cellStyleMapReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const TableRecord *>
  findTableStylesReferencingCellStyle(int styleId) const {
    std::vector<const TableRecord *> result;
    if (styleId == 0)
      return result;
    for (const TableRecord &record : m_tables) {
      if (isTableStyleRecord(record) &&
          containsValue(record.m_tableStyleIds, styleId)) {
        result.push_back(&record);
      }
    }
    return result;
  }
  TableNativeWriterEligibility
  tableNativeWriterEligibility(std::uint32_t handle,
                               DRW::Version version) const {
    TableNativeWriterEligibility eligibility;
    eligibility.tableHandle = handle;
    eligibility.writerVersion = version;
    eligibility.storageMode = tableContentStorageModeForVersion(version);
    const TableRecord *record = findTableByHandle(handle);
    if (record == nullptr || isTableStyleRecord(*record)) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::NoSemanticTableContent);
      return eligibility;
    }
    populateTableNativeWriterEligibility(*record, version, eligibility);
    return eligibility;
  }
  std::vector<TableNativeWriterEligibility>
  tableNativeWriterEligibilityForAll(DRW::Version version) const {
    std::vector<TableNativeWriterEligibility> result;
    for (const TableRecord &record : m_tables) {
      if (isTableStyleRecord(record))
        continue;
      TableNativeWriterEligibility eligibility;
      eligibility.tableHandle = record.handle;
      populateTableNativeWriterEligibility(record, version, eligibility);
      result.push_back(std::move(eligibility));
    }
    return result;
  }
  TableNativeWriterBlockerCounts
  tableNativeWriterBlockerCounts(DRW::Version version) const {
    TableNativeWriterBlockerCounts counts;
    for (const TableNativeWriterEligibility &eligibility :
         tableNativeWriterEligibilityForAll(version)) {
      ++counts.tableCount;
      if (eligibility.eligibleTextOnly)
        ++counts.eligibleTextOnly;
      incrementTableStorageModeCount(counts, eligibility.storageMode);
      for (TableNativeWriterBlocker blocker : eligibility.blockers)
        incrementTableNativeWriterBlockerCount(counts, blocker);
    }
    return counts;
  }
  TableWriterBlockerCounts tableWriterBlockerCounts() const {
    TableWriterBlockerCounts counts;
    for (const TableRecord &record : m_tables) {
      if (isTableStyleRecord(record))
        continue;
      ++counts.tableCount;
      if (record.fallbackRendered)
        ++counts.fallbackRendered;
      if (!record.semanticParsed)
        ++counts.incompleteSemanticParse;
      if (record.tableStyleHandle != 0 && !record.styleResolved)
        ++counts.unresolvedStyle;
      if (record.fieldContentCount != 0)
        ++counts.fieldContent;
      if (record.blockContentCount != 0 || record.hasBlockContent)
        ++counts.blockContent;
      if (record.attributeCount != 0 || record.attributeHandleCount != 0)
        ++counts.attributeContent;
      if (record.overrideCellCount != 0)
        ++counts.overrideCells;
      if (record.geometryCellCount != 0)
        ++counts.geometryCells;
      if (record.m_unknownRangeCount != 0)
        ++counts.unknownRanges;
      if (record.m_incompleteRangeCount != 0)
        ++counts.incompleteRanges;
      if (record.m_overrideMaskCount != 0)
        ++counts.overrideMasks;
      if (record.m_breakRangeCount != 0)
        ++counts.breakRanges;
      if (record.m_tableGeometryTailRangeCount != 0)
        ++counts.tableGeometryTailRanges;
      if (record.fallbackInvalidated)
        ++counts.editedFallbackEntities;
      if (record.fallbackRendered &&
          findTableFallbackEntities(record.handle).empty()) {
        ++counts.missingFallbackAttachments;
      }
    }
    return counts;
  }
  MLeaderWriterBlockerCounts mleaderWriterBlockerCounts() const {
    MLeaderWriterBlockerCounts counts;
    for (const MLeaderRecord &record : m_mleaders) {
      ++counts.mleaderCount;
      if (record.styleHandle != 0 && !record.styleResolved)
        ++counts.unresolvedStyle;
      if (record.effectiveContentType == 2 && !record.hasTextContent)
        ++counts.missingTextContent;
      if (record.effectiveContentType == 1 || record.hasBlockContent)
        ++counts.blockContent;
      if (record.effectiveContentType == 3)
        ++counts.toleranceContent;
      if (record.overrideFlags != 0)
        ++counts.overrideFlags;
      if (record.rootCount == 0 || record.leaderLineCount == 0)
        ++counts.missingLeaderGeometry;
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    return counts;
  }
  ModelerPayloadCounts modelerPayloadCounts() const {
    ModelerPayloadCounts counts;
    for (const ModelerGeometryRecord &record : m_modelerGeometry) {
      ++counts.recordCount;
      if (record.payloadKind == ModelerPayloadKind::Sat)
        ++counts.sat;
      else if (record.payloadKind == ModelerPayloadKind::Sab)
        ++counts.sab;
      else
        ++counts.unknown;
      if (!record.rawByteSplitConsistent)
        ++counts.inconsistentSplit;
      if (record.markerSection == ModelerPayloadSection::Body)
        ++counts.markerInBody;
      else if (record.markerSection == ModelerPayloadSection::HandleStream)
        ++counts.markerInHandleStream;
      else if (record.markerSection == ModelerPayloadSection::DataStorage)
        ++counts.markerInDataStorage;
      for (const ModelerPayloadRangeRecord &range : record.payloadRanges) {
        ++counts.rangeCount;
        incrementModelerPayloadRangeKindCount(counts, range.kind);
        incrementModelerPayloadRangeConsistencyCount(counts, range.consistency);
      }
    }
    return counts;
  }
  MeshWriterBlockerCounts meshWriterBlockerCounts() const {
    MeshWriterBlockerCounts counts;
    counts.sidecarCount = m_meshSidecars.size();
    for (const MeshRecord &record : m_meshes) {
      ++counts.meshCount;
      if (record.rawRangeStatus == MeshRawRangeStatus::Complete)
        ++counts.completeRawRange;
      else if (record.rawRangeStatus == MeshRawRangeStatus::Missing)
        ++counts.missingRawRange;
      else if (record.rawRangeStatus == MeshRawRangeStatus::Incomplete)
        ++counts.incompleteRawRange;
      if (meshHasMalformedCounts(record))
        ++counts.malformedCountRelationships;
      if (record.parentHandle == 0 ||
          (record.isSubDMesh && record.recordName.empty())) {
        ++counts.missingOwnerOrClassHandle;
      }
      if (record.isSubDMesh || record.subdivisionLevel > 0)
        ++counts.unsupportedSubdivisionData;
      if ((record.edgeCount > 0 || record.creaseCount > 0 ||
           record.subdivisionLevel > 0) &&
          !record.hasCreaseData) {
        ++counts.missingCreaseData;
      }
      if (record.fallbackPreviewGenerated)
        ++counts.fallbackOnlyPreview;
      if (record.fallbackInvalidated)
        ++counts.editedFallback;
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    for (const MeshSidecarRecord &sidecar : m_meshSidecars) {
      if (sidecar.editedFallback)
        ++counts.editedFallback;
      if (sidecar.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      if (sidecar.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    return counts;
  }
  ExternalReferenceCounts externalReferenceCounts() const {
    ExternalReferenceCounts counts;
    counts.imageDefinitions = m_imageDefinitions.size();
    counts.underlayDefinitions = m_underlayDefinitions.size();
    counts.rasterVariables = m_rasterVariables.size();
    for (const RasterImageRecord &record : m_rasterImages) {
      if (record.isWipeout)
        ++counts.wipeouts;
      else
        ++counts.imageEntities;
      // WIPEOUT has IMAGE-derived geometry but no external raster asset.
      // A zero image-definition handle is therefore normal for it.
      if (!record.isWipeout && record.definitionHandle == 0)
        ++counts.missingDefinitionHandles;
      incrementClipBoundaryCounts(counts, record.clipStatus);
      if (record.invertedClip)
        ++counts.invertedClips;
      if (!record.frameVisible)
        ++counts.hiddenFrames;
    }
    for (const UnderlayRecord &record : m_underlays) {
      ++counts.underlays;
      if (record.definitionHandle == 0)
        ++counts.missingDefinitionHandles;
      incrementClipBoundaryCounts(counts, record.clipStatus);
      if (!record.frameVisible)
        ++counts.hiddenFrames;
    }
    for (const ImageDefinitionRecord &record : m_imageDefinitions) {
      incrementPathStatusCounts(counts, record.pathDiagnostic);
      if (findRasterImagesByDefinitionHandle(record.handle).empty())
        ++counts.definitionsWithoutEntities;
    }
    for (const UnderlayDefinitionRecord &record : m_underlayDefinitions) {
      incrementPathStatusCounts(counts, record.pathDiagnostic);
      if (findUnderlaysByDefinitionHandle(record.handle).empty())
        ++counts.definitionsWithoutEntities;
    }
    return counts;
  }
  ShapeOleWriterBlockerCounts shapeOleWriterBlockerCounts() const {
    ShapeOleWriterBlockerCounts counts;
    counts.shapeCount = m_shapes.size();
    counts.ole2FrameCount = m_ole2Frames.size();
    for (const ShapeRecord &record : m_shapes) {
      if (record.shapeFileHandle == 0)
        ++counts.missingStyleHandle;
      else if (const auto style = m_textStyles.find(record.shapeFileHandle);
               style == m_textStyles.end() || (style->second.flags & 1) == 0)
        ++counts.unresolvedShapeStyle;
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      else if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    for (const Ole2FrameRecord &record : m_ole2Frames) {
      if (!record.payloadPresent || record.declaredPayloadLength == 0)
        ++counts.missingOlePayload;
      if (record.payloadTruncated)
        ++counts.truncatedOlePayload;
      if (record.payloadTooLarge)
        ++counts.oversizedOlePayload;
      if (record.previewFrameInvalidated)
        ++counts.editedPreviewFrame;
      ++counts.unsupportedOlePayloadRegeneration;
      if (record.rawByteCount == 0)
        ++counts.missingRawRange;
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      else if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    return counts;
  }
  AssociativeShellCounts associativeShellCounts() const {
    AssociativeShellCounts counts;
    for (const AssociativeRecord &record : m_associativeObjects) {
      ++counts.recordCount;
      incrementAssociativeKindCount(counts, record.kind);
      if (record.valueParamCount != 0) {
        ++counts.valueParamRecords;
        if (record.valueParamsParsed)
          ++counts.parsedValueParamRecords;
      }
      if (record.kind == AssociativeKind::VertexActionParam ||
          record.kind == AssociativeKind::OsnapPointRefActionParam) {
        ++counts.actionParamRecords;
        if (record.actionParamPrefixParsed)
          ++counts.parsedActionParamPrefixes;
      }
      if (record.singleDependencyActionParamParsed)
        ++counts.singleDependencyActionParamPrefixes;
      if (record.compoundActionParamParsed)
        ++counts.compoundActionParamPrefixes;
    }
    return counts;
  }
  AssociativeEdgeCounts associativeEdgeCounts() const {
    AssociativeEdgeCounts counts;
    for (const AssociativeEdgeRecord &edge : m_associativeEdges) {
      ++counts.edgeCount;
      incrementAssociativeEdgeKindCount(counts, edge.edgeKind);
      incrementAssociativeEdgeConfidenceCount(counts, edge.confidence);
      if (edge.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
    }
    return counts;
  }
  AssociativePrefixCounts associativePrefixCounts() const {
    AssociativePrefixCounts counts;
    for (const AssociativeRecord &record : m_associativeObjects) {
      for (const AssociativePrefixStatusRecord &prefix :
           record.prefixStatuses) {
        incrementAssociativePrefixCounts(counts, prefix);
      }
    }
    for (const AcShRecord &record : m_acshObjects) {
      for (const AssociativePrefixStatusRecord &prefix :
           record.prefixStatuses) {
        incrementAssociativePrefixCounts(counts, prefix);
      }
    }
    return counts;
  }
  GraphReplayPolicyCounts graphReplayPolicyCounts() const {
    GraphReplayPolicyCounts counts;
    for (const RawObjectRecord &record : m_rawObjects) {
      const GraphReplayFamily family = graphReplayFamilyFromRawObject(record);
      const ReplayBlocker blocker = rawReplayBlocker(record);
      if (blocker == ReplayBlocker::None) {
        incrementGraphReplayFamilyCount(counts.preserved, family);
        continue;
      }
      incrementGraphReplayFamilyCount(counts.suppressed, family);
      incrementGraphReplayBlockerCounts(counts, blocker);
    }
    for (const AssociativeRecord &record : m_associativeObjects) {
      if (record.handle == 0 ||
          !hasRawGraphObjectForHandle(record.handle,
                                      GraphReplayFamily::AcDbAssoc)) {
        ++counts.semanticOnlyAssociative;
      }
    }
    for (const AcShRecord &record : m_acshObjects) {
      if (record.handle == 0 ||
          !hasRawGraphObjectForHandle(record.handle,
                                      GraphReplayFamily::AcShHistory)) {
        ++counts.semanticOnlyAcSh;
      }
    }
    const AssociativePrefixCounts prefixCounts = associativePrefixCounts();
    counts.parserPartial = prefixCounts.partial + prefixCounts.missing +
                           prefixCounts.unsupportedVersion +
                           prefixCounts.boundedCountOverflow;
    return counts;
  }
  std::vector<AdvancedEntityWriterReadiness>
  advancedEntityWriterLedger(DRW::Version version) const {
    std::vector<AdvancedEntityWriterReadiness> result;
    for (const RawObjectRecord &rawRecord : m_rawObjects) {
      AdvancedEntityWriterReadiness record =
          advancedEntityWriterReadinessFromRawObject(rawRecord, version);
      if (record.family != AdvancedEntityWriterFamily::Unknown ||
          rawRecord.isEntity) {
        result.push_back(std::move(record));
      }
    }
    for (const MLeaderRecord &mleader : m_mleaders)
      result.push_back(
          advancedEntityWriterReadinessFromMLeader(mleader, version));
    for (const MeshRecord &mesh : m_meshes)
      result.push_back(advancedEntityWriterReadinessFromMesh(mesh, version));
    for (const ShapeRecord &shape : m_shapes)
      result.push_back(advancedEntityWriterReadinessFromShape(shape, version));
    for (const Ole2FrameRecord &ole2Frame : m_ole2Frames)
      result.push_back(
          advancedEntityWriterReadinessFromOle2Frame(ole2Frame, version));
    for (const OleFrameRecord &oleFrame : m_oleFrames)
      result.push_back(
          advancedEntityWriterReadinessFromOleFrame(oleFrame, version));
    return result;
  }

  AdvancedEntityWriterBlockerCounts
  advancedEntityWriterBlockerCounts(DRW::Version version) const {
    AdvancedEntityWriterBlockerCounts counts;
    for (const AdvancedEntityWriterReadiness &record :
         advancedEntityWriterLedger(version)) {
      ++counts.recordCount;
      incrementAdvancedEntityWriterFamilyCount(counts, record.family);
      incrementAdvancedEntityWriterCoverageCount(counts, record.odaCoverage);
      if (record.nativeWriterAvailable)
        ++counts.nativeWriterAvailable;
      if (record.rawReplayAvailable)
        ++counts.rawReplayAvailable;
      if (record.fallbackAvailable)
        ++counts.fallbackAvailable;
      if (record.editedFallbackInvalidated)
        ++counts.editedFallbackInvalidated;
      if (record.missingRequiredMetadata)
        ++counts.missingRequiredMetadata;
      if (record.missingPayloadBytes)
        ++counts.missingPayloadBytes;
      if (record.unsupportedAdvancedContent)
        ++counts.unsupportedAdvancedContent;
    }
    return counts;
  }
  const TableCellRecord *findTableCell(std::uint32_t tableHandle, int row,
                                       int column) const {
    const TableRecord *table = findTableByHandle(tableHandle);
    if (table == nullptr || row < 0 || column < 0)
      return nullptr;
    for (const TableCellRecord &cell : table->cells) {
      if (cell.row == row && cell.column == column)
        return &cell;
    }
    return nullptr;
  }
  std::vector<const TableCellRecord *>
  findTableCellsReferencingHandle(std::uint32_t handle) const {
    std::vector<const TableCellRecord *> result;
    if (handle == 0)
      return result;
    for (const TableRecord &table : m_tables) {
      if (isTableStyleRecord(table))
        continue;
      for (const TableCellRecord &cell : table.cells) {
        if (tableCellReferences(cell, handle))
          result.push_back(&cell);
      }
    }
    return result;
  }

  const MLeaderRecord *findMLeaderByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const MLeaderRecord &record : m_mleaders) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const MLeaderStyleRecord *
  findMLeaderStyleByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const MLeaderStyleRecord &record : m_mleaderStyles) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const MLeaderRecord *>
  findMLeadersUsingStyle(std::uint32_t styleHandle) const {
    std::vector<const MLeaderRecord *> result;
    if (styleHandle == 0)
      return result;
    for (const MLeaderRecord &record : m_mleaders) {
      if (record.styleHandle == styleHandle)
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const MLeaderRecord *>
  findMLeadersReferencingHandle(std::uint32_t handle) const {
    std::vector<const MLeaderRecord *> result;
    if (handle == 0)
      return result;
    for (const MLeaderRecord &record : m_mleaders) {
      if (mleaderRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const MLeaderStyleRecord *>
  findMLeaderStylesReferencingHandle(std::uint32_t handle) const {
    std::vector<const MLeaderStyleRecord *> result;
    if (handle == 0)
      return result;
    for (const MLeaderStyleRecord &record : m_mleaderStyles) {
      if (mleaderStyleRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }

  const ModelerGeometryRecord *
  findModelerGeometryByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const ModelerGeometryRecord &record : m_modelerGeometry) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const ModelerGeometryRecord *>
  findModelerGeometryByHistoryHandle(std::uint32_t historyHandle) const {
    std::vector<const ModelerGeometryRecord *> result;
    if (historyHandle == 0)
      return result;
    for (const ModelerGeometryRecord &record : m_modelerGeometry) {
      if (record.historyHandle == historyHandle)
        result.push_back(&record);
    }
    return result;
  }

  const MeshRecord *findMeshByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const MeshRecord &record : m_meshes) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  std::vector<const MeshSidecarRecord *>
  findMeshSidecarsBySourceHandle(std::uint32_t sourceHandle) const {
    std::vector<const MeshSidecarRecord *> result;
    if (sourceHandle == 0)
      return result;
    for (const MeshSidecarRecord &record : m_meshSidecars) {
      if (record.sourceHandle == sourceHandle)
        result.push_back(&record);
    }
    return result;
  }

  const MeshSidecarRecord *
  findMeshSidecarByFallbackEntityId(unsigned long long fallbackEntityId) const {
    if (fallbackEntityId == 0)
      return nullptr;
    for (const MeshSidecarRecord &record : m_meshSidecars) {
      if (record.fallbackEntityId == fallbackEntityId)
        return &record;
    }
    return nullptr;
  }

  const RasterImageRecord *findRasterImageByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const RasterImageRecord &record : m_rasterImages) {
      if (record.handle == handle)
        return &record;
    }
    // Some DXF IMAGE records omit code 5.  The filter then uses the
    // definition handle as the RS image handle, so retain a deterministic
    // fallback for that otherwise valid source shape.
    for (const RasterImageRecord &record : m_rasterImages) {
      if (record.handle == 0 && record.definitionHandle == handle)
        return &record;
    }
    return nullptr;
  }

  const ImageDefinitionRecord *
  findImageDefinitionByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const ImageDefinitionRecord &record : m_imageDefinitions) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  const ImageDefinitionReactorRecord *
  findImageDefinitionReactorByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const ImageDefinitionReactorRecord &record :
         m_imageDefinitionReactors) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  std::vector<const RasterImageRecord *>
  findRasterImagesByDefinitionHandle(std::uint32_t definitionHandle) const {
    std::vector<const RasterImageRecord *> result;
    if (definitionHandle == 0)
      return result;
    for (const RasterImageRecord &record : m_rasterImages) {
      if (record.definitionHandle == definitionHandle)
        result.push_back(&record);
    }
    return result;
  }

  std::vector<const ImageDefinitionReactorRecord *>
  findImageDefinitionReactorsByDefinitionHandle(
      std::uint32_t definitionHandle) const {
    std::vector<const ImageDefinitionReactorRecord *> result;
    if (definitionHandle == 0)
      return result;
    for (const ImageDefinitionReactorRecord &record :
         m_imageDefinitionReactors) {
      if (record.parentHandle == definitionHandle)
        result.push_back(&record);
    }
    return result;
  }

  const UnderlayDefinitionRecord *
  findUnderlayDefinitionByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const UnderlayDefinitionRecord &record : m_underlayDefinitions) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  std::vector<const UnderlayRecord *>
  findUnderlaysByDefinitionHandle(std::uint32_t definitionHandle) const {
    std::vector<const UnderlayRecord *> result;
    if (definitionHandle == 0)
      return result;
    for (const UnderlayRecord &record : m_underlays) {
      if (record.definitionHandle == definitionHandle)
        result.push_back(&record);
    }
    return result;
  }

  std::vector<const ImageDefinitionRecord *>
  findImageDefinitionsByPath(const std::string &path) const {
    std::vector<const ImageDefinitionRecord *> result;
    if (path.empty())
      return result;
    for (const ImageDefinitionRecord &record : m_imageDefinitions) {
      if (record.path == path)
        result.push_back(&record);
    }
    return result;
  }

  std::vector<const UnderlayDefinitionRecord *>
  findUnderlayDefinitionsByPath(const std::string &path) const {
    std::vector<const UnderlayDefinitionRecord *> result;
    if (path.empty())
      return result;
    for (const UnderlayDefinitionRecord &record : m_underlayDefinitions) {
      if (record.path == path)
        result.push_back(&record);
    }
    return result;
  }

  const ShapeRecord *findShapeByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const ShapeRecord &record : m_shapes) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  std::vector<const ShapeRecord *>
  findShapesByShapeFileHandle(std::uint32_t shapeFileHandle) const {
    std::vector<const ShapeRecord *> result;
    if (shapeFileHandle == 0)
      return result;
    for (const ShapeRecord &record : m_shapes) {
      if (record.shapeFileHandle == shapeFileHandle)
        result.push_back(&record);
    }
    return result;
  }

  const Ole2FrameRecord *findOle2FrameByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const Ole2FrameRecord &record : m_ole2Frames) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }

  const AssociativeRecord *
  findAssociativeObjectByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const AssociativeRecord &record : m_associativeObjects) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const AssociativeRecord *>
  findAssociativeObjectsByKind(AssociativeKind kind) const {
    std::vector<const AssociativeRecord *> result;
    for (const AssociativeRecord &record : m_associativeObjects) {
      if (record.kind == kind)
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const AssociativeRecord *>
  findAssociativeObjectsReferencingHandle(std::uint32_t handle) const {
    std::vector<const AssociativeRecord *> result;
    if (handle == 0)
      return result;
    for (const AssociativeRecord &record : m_associativeObjects) {
      if (associativeRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const AssociativeEdgeRecord *>
  findAssociativeEdgesFrom(std::uint32_t handle) const {
    std::vector<const AssociativeEdgeRecord *> result;
    if (handle == 0)
      return result;
    for (const AssociativeEdgeRecord &edge : m_associativeEdges) {
      if (edge.sourceHandle == handle)
        result.push_back(&edge);
    }
    return result;
  }
  std::vector<const AssociativeEdgeRecord *>
  findAssociativeEdgesTo(std::uint32_t handle) const {
    std::vector<const AssociativeEdgeRecord *> result;
    if (handle == 0)
      return result;
    for (const AssociativeEdgeRecord &edge : m_associativeEdges) {
      if (edge.targetHandle == handle)
        result.push_back(&edge);
    }
    return result;
  }
  std::vector<const AssociativeRecord *>
  findAssociativeRecordsAffectedBy(std::uint32_t handle) const {
    std::vector<const AssociativeRecord *> result;
    for (std::uint32_t sourceHandle : findAssociativeClosureFrom(handle, 32u)) {
      if (const AssociativeRecord *record =
              findAssociativeObjectByHandle(sourceHandle)) {
        result.push_back(record);
      }
    }
    return result;
  }
  std::vector<std::uint32_t> findAssociativeClosureFrom(std::uint32_t handle,
                                                        size_t maxDepth) const {
    std::vector<std::uint32_t> result;
    if (handle == 0)
      return result;
    std::vector<std::uint32_t> visited;
    std::vector<std::pair<std::uint32_t, size_t>> queue;
    visited.push_back(handle);
    queue.push_back({handle, 0u});
    for (size_t index = 0; index < queue.size(); ++index) {
      const std::uint32_t targetHandle = queue[index].first;
      const size_t depth = queue[index].second;
      for (const AssociativeEdgeRecord &edge : m_associativeEdges) {
        if (edge.targetHandle != targetHandle ||
            containsHandle(visited, edge.sourceHandle)) {
          continue;
        }
        visited.push_back(edge.sourceHandle);
        result.push_back(edge.sourceHandle);
        if (depth < maxDepth)
          queue.push_back({edge.sourceHandle, depth + 1u});
      }
    }
    return result;
  }

  const AcShRecord *findAcShObjectByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const AcShRecord &record : m_acshObjects) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const AcShRecord *>
  findAcShObjectsByOwnerHandle(std::uint32_t ownerHandle) const {
    std::vector<const AcShRecord *> result;
    if (ownerHandle == 0)
      return result;
    for (const AcShRecord &record : m_acshObjects) {
      if (record.ownerHandle == ownerHandle)
        result.push_back(&record);
    }
    return result;
  }

  static const char *modelerPayloadKindName(ModelerPayloadKind kind) {
    switch (kind) {
    case ModelerPayloadKind::Sat:
      return "SAT";
    case ModelerPayloadKind::Sab:
      return "SAB";
    case ModelerPayloadKind::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *modelerPayloadSectionName(ModelerPayloadSection section) {
    switch (section) {
    case ModelerPayloadSection::Body:
      return "body";
    case ModelerPayloadSection::HandleStream:
      return "handle-stream";
    case ModelerPayloadSection::DataStorage:
      return "datastore";
    case ModelerPayloadSection::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *modelerPayloadRangeKindName(ModelerPayloadRangeKind kind) {
    switch (kind) {
    case ModelerPayloadRangeKind::Sat:
      return "SAT";
    case ModelerPayloadRangeKind::Sab:
      return "SAB";
    case ModelerPayloadRangeKind::History:
      return "history";
    case ModelerPayloadRangeKind::Wire:
      return "wire";
    case ModelerPayloadRangeKind::Silhouette:
      return "silhouette";
    case ModelerPayloadRangeKind::HandleStream:
      return "handle-stream";
    case ModelerPayloadRangeKind::UnknownTail:
    default:
      return "unknown-tail";
    }
  }

  static const char *modelerPayloadRangeConsistencyName(
      ModelerPayloadRangeConsistency consistency) {
    switch (consistency) {
    case ModelerPayloadRangeConsistency::Exact:
      return "exact";
    case ModelerPayloadRangeConsistency::Truncated:
      return "truncated";
    case ModelerPayloadRangeConsistency::Overrun:
      return "overrun";
    case ModelerPayloadRangeConsistency::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *
  modelerPayloadRangeConfidenceName(ModelerPayloadRangeConfidence confidence) {
    switch (confidence) {
    case ModelerPayloadRangeConfidence::Marker:
      return "marker";
    case ModelerPayloadRangeConfidence::DeclaredSize:
      return "declared-size";
    case ModelerPayloadRangeConfidence::Inferred:
      return "inferred";
    case ModelerPayloadRangeConfidence::Unknown:
    default:
      return "unknown";
    }
  }

  struct ModelerPayloadMarker {
    ModelerPayloadKind kind = ModelerPayloadKind::Unknown;
    size_t offset = 0;
    size_t length = 0;
    std::string text;
  };

  struct ModelerRawByteSplit {
    bool known = false;
    bool consistent = true;
    size_t bodyByteCount = 0;
    size_t handleByteCount = 0;
  };

  static ModelerRawByteSplit splitModelerRawBytes(std::uint32_t bodyBitSize,
                                                  size_t rawByteCount) {
    ModelerRawByteSplit split;
    if (bodyBitSize == 0) {
      split.bodyByteCount = rawByteCount;
      return split;
    }
    split.known = true;
    const size_t bodyByteCount = (static_cast<size_t>(bodyBitSize) + 7u) / 8u;
    if (bodyByteCount > rawByteCount) {
      split.consistent = false;
      split.bodyByteCount = rawByteCount;
      return split;
    }
    split.bodyByteCount = bodyByteCount;
    split.handleByteCount = rawByteCount - bodyByteCount;
    return split;
  }

  static ModelerPayloadMarker
  scanModelerPayloadMarker(const std::vector<std::uint8_t> &bytes) {
    const ModelerPayloadMarker sab = findModelerPayloadMarker(
        bytes, "ACIS BinaryFile", ModelerPayloadKind::Sab);
    if (sab.kind != ModelerPayloadKind::Unknown)
      return sab;
    const ModelerPayloadMarker satHistory = findModelerPayloadMarker(
        bytes, "Begin-of-ACIS-History", ModelerPayloadKind::Sat);
    if (satHistory.kind != ModelerPayloadKind::Unknown)
      return satHistory;
    return findModelerPayloadMarker(bytes, "ACIS", ModelerPayloadKind::Sat);
  }

  static ModelerPayloadKind
  classifyModelerPayload(const std::vector<std::uint8_t> &bytes) {
    return scanModelerPayloadMarker(bytes).kind;
  }

  static std::vector<ModelerPayloadRangeRecord>
  scanModelerPayloadRanges(const std::vector<std::uint8_t> &bytes,
                           std::uint32_t bodyBitSize,
                           bool hasWireframe = false) {
    std::vector<ModelerPayloadRangeRecord> ranges;
    if (bytes.empty())
      return ranges;

    const ModelerRawByteSplit split =
        splitModelerRawBytes(bodyBitSize, bytes.size());
    const size_t bodyByteCount =
        split.known ? split.bodyByteCount : bytes.size();
    const size_t declaredBodyByteCount =
        bodyBitSize == 0u ? bodyByteCount
                          : (static_cast<size_t>(bodyBitSize) + 7u) / 8u;
    const ModelerPayloadRangeConsistency bodyConsistency =
        split.known && !split.consistent
            ? ModelerPayloadRangeConsistency::Truncated
            : ModelerPayloadRangeConsistency::Exact;
    const ModelerPayloadMarker marker =
        scanModelerPayloadMarkerInRange(bytes, 0u, bodyByteCount);

    if (marker.kind == ModelerPayloadKind::Sab) {
      appendUnknownModelerRange(ranges, 0u, marker.offset,
                                declaredBodyByteCount, bodyConsistency);
      const std::vector<std::uint8_t> terminator = sabTerminatorBytes();
      const size_t terminatorOffset = findByteSequence(
          bytes, terminator, marker.offset + marker.length, bodyByteCount);
      size_t rangeEnd = bodyByteCount;
      ModelerPayloadRangeConsistency consistency = bodyConsistency;
      ModelerPayloadRangeConfidence confidence =
          ModelerPayloadRangeConfidence::Marker;
      if (terminatorOffset != npos()) {
        rangeEnd = terminatorOffset + terminator.size();
        consistency = ModelerPayloadRangeConsistency::Exact;
      } else if (bodyConsistency == ModelerPayloadRangeConsistency::Exact) {
        confidence = ModelerPayloadRangeConfidence::Inferred;
      }
      appendModelerRange(ranges, ModelerPayloadRangeKind::Sab,
                         ModelerPayloadSection::Body, marker.offset,
                         rangeEnd - marker.offset, declaredBodyByteCount,
                         consistency, confidence, marker.text);
      if (rangeEnd < bodyByteCount) {
        appendModelerRange(
            ranges, ModelerPayloadRangeKind::UnknownTail,
            ModelerPayloadSection::Body, rangeEnd, bodyByteCount - rangeEnd,
            declaredBodyByteCount, ModelerPayloadRangeConsistency::Exact,
            ModelerPayloadRangeConfidence::Inferred, std::string());
      }
    } else if (marker.kind == ModelerPayloadKind::Sat) {
      appendUnknownModelerRange(ranges, 0u, marker.offset,
                                declaredBodyByteCount, bodyConsistency);
      const ModelerPayloadRangeKind kind =
          marker.text == "Begin-of-ACIS-History"
              ? ModelerPayloadRangeKind::History
              : ModelerPayloadRangeKind::Sat;
      appendModelerRange(ranges, kind, ModelerPayloadSection::Body,
                         marker.offset, bodyByteCount - marker.offset,
                         declaredBodyByteCount, bodyConsistency,
                         ModelerPayloadRangeConfidence::Marker, marker.text);
    } else if (bodyByteCount != 0u) {
      appendModelerRange(ranges,
                         hasWireframe ? ModelerPayloadRangeKind::Wire
                                      : ModelerPayloadRangeKind::UnknownTail,
                         ModelerPayloadSection::Body, 0u, bodyByteCount,
                         declaredBodyByteCount, bodyConsistency,
                         hasWireframe ? ModelerPayloadRangeConfidence::Inferred
                                      : ModelerPayloadRangeConfidence::Unknown,
                         std::string());
    }

    if (split.known && split.handleByteCount != 0u) {
      appendModelerRange(
          ranges, ModelerPayloadRangeKind::HandleStream,
          ModelerPayloadSection::HandleStream, split.bodyByteCount,
          split.handleByteCount, split.handleByteCount,
          ModelerPayloadRangeConsistency::Exact,
          ModelerPayloadRangeConfidence::DeclaredSize, std::string());
    }
    return ranges;
  }

private:
  struct DwgSourceGraphEdgeKey {
    std::size_t sourceNode = 0;
    std::size_t targetNode = 0;
    DwgSourceGraphEdgeKind kind = DwgSourceGraphEdgeKind::Owner;
    DRW_DwgTypedReferenceField typedReferenceField =
        DRW_DwgTypedReferenceField::Unknown;
    std::uint32_t membershipOrdinal = 0;

    bool operator<(const DwgSourceGraphEdgeKey &other) const noexcept {
      if (sourceNode != other.sourceNode)
        return sourceNode < other.sourceNode;
      if (targetNode != other.targetNode)
        return targetNode < other.targetNode;
      if (kind != other.kind) {
        return static_cast<unsigned>(kind) < static_cast<unsigned>(other.kind);
      }
      if (typedReferenceField != other.typedReferenceField) {
        return static_cast<unsigned>(typedReferenceField) <
               static_cast<unsigned>(other.typedReferenceField);
      }
      return membershipOrdinal < other.membershipOrdinal;
    }
  };

  struct DwgSourceGraphTypedReferenceKey {
    std::uint32_t sourceHandle = DRW::NoHandle;
    DRW_DwgTypedReferenceField field = DRW_DwgTypedReferenceField::Unknown;

    bool
    operator<(const DwgSourceGraphTypedReferenceKey &other) const noexcept {
      if (sourceHandle != other.sourceHandle)
        return sourceHandle < other.sourceHandle;
      return static_cast<unsigned>(field) < static_cast<unsigned>(other.field);
    }
  };

  struct DwgSourceGraphInventory {
    std::map<std::uint32_t, std::size_t> coverageByHandle;
    std::map<std::uint64_t, std::size_t> coverageByOrdinal;
    std::map<std::uint32_t, std::size_t> receiptByHandle;
    std::map<std::uint32_t, std::size_t> dictionaryMembershipByHandle;
    std::map<std::uint32_t, std::size_t> groupMembershipByHandle;
    std::map<std::uint32_t, std::size_t> sortEntsMembershipByHandle;
    std::map<std::uint32_t, std::size_t> fieldListMembershipByHandle;
    std::map<DwgSourceGraphTypedReferenceKey, std::size_t>
        typedReferenceBySource;
    std::map<std::uint32_t, std::size_t> blockReachabilityByRecord;
    std::map<std::uint64_t, std::size_t> classByOrdinal;
    std::map<std::uint32_t, std::size_t> frameNodeByHandle;
    std::map<std::uint64_t, std::size_t> classNodeByOrdinal;
    std::map<DwgSourceGraphEdgeKey, bool> edgeKeys;
    std::vector<std::vector<std::size_t>> hierarchy;
    std::vector<std::size_t> hierarchyInbound;
  };

  static bool
  sameDwgSourceGraphSource(const DwgSourceGraphSource &lhs,
                           const DwgSourceGraphSource &rhs) noexcept {
    return lhs.handle == rhs.handle && lhs.offset == rhs.offset &&
           lhs.mapOrdinal == rhs.mapOrdinal &&
           lhs.offsetSpace == rhs.offsetSpace;
  }

  static bool isDwgDictionaryWithDefaultPublication(
      const DRW_DwgFramePublication &publication) {
    return publication.m_isCustomClass && !publication.m_isEntity &&
           publication.m_className == "AcDbDictionaryWithDefault";
  }

  static bool
  isDwgDictionaryPublication(const DRW_DwgFramePublication &publication) {
    return !publication.m_isCustomClass && !publication.m_isEntity &&
           publication.m_encodedType == DRW_Dictionary::kDwgFixedType &&
           publication.m_resolvedType == DRW_Dictionary::kDwgFixedType;
  }

  static bool
  isDwgSortEntsTablePublication(const DRW_DwgFramePublication &publication) {
    return publication.m_isCustomClass && !publication.m_isEntity &&
           (publication.m_recordName == "SORTENTSTABLE" ||
            publication.m_className == "AcDbSortentsTable");
  }

  static bool
  isDwgFieldListPublication(const DRW_DwgFramePublication &publication) {
    return publication.m_isCustomClass && !publication.m_isEntity &&
           publication.m_recordName == "FIELDLIST" &&
           publication.m_className == "AcDbFieldList";
  }

  static bool
  isDwgFieldPublication(const DRW_DwgFramePublication &publication) {
    return publication.m_isCustomClass && !publication.m_isEntity &&
           publication.m_recordName == "FIELD" &&
           publication.m_className == "AcDbField";
  }

  static bool isDwgFieldPublication(const DwgSourceGraphNode &node) {
    return node.isCustomClass && !node.isEntity && node.recordName == "FIELD" &&
           node.className == "AcDbField";
  }

  static bool isDwgModernBlockRecordPublication(
      const DRW_DwgFramePublication &publication) {
    return publication.m_version >= DRW::AC1018 &&
           publication.m_resolvedType == DRW::DwgBlockRecordObjectType &&
           !publication.m_isEntity;
  }

  static DwgSourceGraphResult refuseDwgSourceGraph(
      DwgSourceGraphRefusal reason,
      const std::optional<DwgSourceGraphSource> &source = std::nullopt,
      const std::optional<std::uint64_t> &classStreamOrdinal = std::nullopt) {
    DwgSourceGraphResult result;
    result.status = DwgSourceGraphStatus::Refused;
    result.refusal = reason;
    result.source = source;
    result.classStreamOrdinal = classStreamOrdinal;
    return result;
  }

  static DwgSourceGraphResult buildDwgSourceGraphInventory(
      const DRW_DwgFrameCoverageReport &frameReport,
      const DRW_DwgClassCoverageReport &classReport,
      const std::vector<DRW_DwgFramePublication> &publications,
      const std::vector<DRW_DwgDictionaryMembership> &dictionaryMemberships,
      const std::vector<DRW_DwgGroupMembership> &groupMemberships,
      const std::vector<DRW_DwgSortEntsMembership> &sortEntsMemberships,
      const std::vector<DRW_DwgFieldListMembership> &fieldListMemberships,
      const std::vector<DRW_DwgTypedReference> &typedReferences,
      const std::vector<DRW_DwgBlockReachability> &blockReachabilities,
      const std::vector<std::uint32_t> &publicationConflicts) {
    try {
      if (frameReport.m_status !=
              DRW_DwgFrameCoverageStatus::FinalizedComplete ||
          !frameReport.m_complete) {
        return refuseDwgSourceGraph(
            DwgSourceGraphRefusal::FrameCoverageIncomplete);
      }
      if (!publicationConflicts.empty()) {
        return refuseDwgSourceGraph(
            DwgSourceGraphRefusal::FramePublicationConflict,
            DwgSourceGraphSource{publicationConflicts.front(), 0, 0,
                                 DRW_DwgFrameOffsetSpace::Unknown});
      }

      const bool classesUnavailable =
          classReport.m_status == DRW_DwgClassCoverageStatus::NotAvailable;
      const bool classesComplete =
          classReport.m_status ==
              DRW_DwgClassCoverageStatus::FinalizedComplete &&
          classReport.m_complete;
      if (!classesUnavailable && !classesComplete) {
        return refuseDwgSourceGraph(
            DwgSourceGraphRefusal::ClassCoverageIncomplete);
      }

      DwgSourceGraphInventory inventory;

      for (std::size_t index = 0; index < frameReport.m_entries.size();
           ++index) {
        const DRW_DwgFrameCoverageEntry &entry = frameReport.m_entries[index];
        const DwgSourceGraphSource source{entry.m_handle, entry.m_sourceOffset,
                                          entry.m_sourceMapOrdinal,
                                          entry.m_sourceOffsetSpace};
        if (entry.m_handle == DRW::NoHandle) {
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::InvalidFrameHandle,
                                      source);
        }
        if (entry.m_disposition != DRW_DwgFrameDisposition::Published ||
            entry.m_publicationCount != 1) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::FrameCoverageIncomplete, source);
        }
        if (!inventory.coverageByHandle.emplace(entry.m_handle, index).second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateFrameHandle, source);
        }
        if (!inventory.coverageByOrdinal
                 .emplace(entry.m_sourceMapOrdinal, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateFrameOrdinal, source);
        }
      }

      for (std::size_t index = 0; index < publications.size(); ++index) {
        const DRW_DwgFramePublication &publication = publications[index];
        if (!publication.m_hasSourceLocation) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedFramePublication,
              DwgSourceGraphSource{publication.m_handle, 0, 0,
                                   publication.m_sourceOffsetSpace});
        }
        const DwgSourceGraphSource source{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (publication.m_commonHandleDataValidated !=
            drwDwgCommonLinkEvidenceValidated(
                publication.m_commonLinkEvidence)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InconsistentCommonLinkEvidence, source);
        }
        const auto coverage =
            inventory.coverageByHandle.find(publication.m_handle);
        if (coverage == inventory.coverageByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraFramePublication, source);
        }
        const DRW_DwgFrameCoverageEntry &entry =
            frameReport.m_entries[coverage->second];
        const DwgSourceGraphSource expected{
            entry.m_handle, entry.m_sourceOffset, entry.m_sourceMapOrdinal,
            entry.m_sourceOffsetSpace};
        if (!sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedFramePublication, source);
        }
        if (!inventory.receiptByHandle.emplace(publication.m_handle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraFramePublication, source);
        }
      }

      for (const DRW_DwgFrameCoverageEntry &entry : frameReport.m_entries) {
        if (inventory.receiptByHandle.find(entry.m_handle) ==
            inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingFramePublication,
              DwgSourceGraphSource{entry.m_handle, entry.m_sourceOffset,
                                   entry.m_sourceMapOrdinal,
                                   entry.m_sourceOffsetSpace});
        }
      }

      for (std::size_t index = 0; index < dictionaryMemberships.size();
           ++index) {
        const DRW_DwgDictionaryMembership &membership =
            dictionaryMemberships[index];
        const DwgSourceGraphSource source{
            membership.m_dictionaryHandle, membership.m_sourceOffset,
            membership.m_sourceMapOrdinal, membership.m_sourceOffsetSpace};
        if (!membership.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteDictionaryMembership, source);
        }
        if (membership.m_dictionaryHandle == DRW::NoHandle ||
            !membership.m_hasSourceLocation) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidDictionaryMembership, source);
        }
        const auto receipt =
            inventory.receiptByHandle.find(membership.m_dictionaryHandle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraDictionaryMembership, source);
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (publication.m_resolvedType != DRW_Dictionary::kDwgFixedType ||
            membership.m_version != publication.m_version ||
            !sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedDictionaryMembership, source);
        }
        if (!inventory.dictionaryMembershipByHandle
                 .emplace(membership.m_dictionaryHandle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraDictionaryMembership, source);
        }
        std::map<UTF8STRING, bool> names;
        std::map<std::uint32_t, bool> members;
        for (const DRW_DwgDictionaryMembership::Entry &item :
             membership.m_entries) {
          if (item.m_name.empty() || item.m_handle == DRW::NoHandle) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidDictionaryMembership, source);
          }
          if (!names.emplace(item.m_name, true).second) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::DuplicateDictionaryKey, source);
          }
          if (!members.emplace(item.m_handle, true).second) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::DuplicateDictionaryMember, source);
          }
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (publication.m_resolvedType != DRW_Dictionary::kDwgFixedType)
          continue;
        if (inventory.dictionaryMembershipByHandle.find(publication.m_handle) ==
            inventory.dictionaryMembershipByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingDictionaryMembership,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      for (std::size_t index = 0; index < groupMemberships.size(); ++index) {
        const DRW_DwgGroupMembership &membership = groupMemberships[index];
        const DwgSourceGraphSource source{
            membership.m_groupHandle, membership.m_sourceOffset,
            membership.m_sourceMapOrdinal, membership.m_sourceOffsetSpace};
        if (!membership.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteGroupMembership, source);
        }
        if (membership.m_groupHandle == DRW::NoHandle ||
            !membership.m_hasSourceLocation) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidGroupMembership, source);
        }
        const auto receipt =
            inventory.receiptByHandle.find(membership.m_groupHandle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraGroupMembership, source);
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (publication.m_resolvedType != DRW_Group::kDwgFixedType ||
            publication.m_isEntity ||
            membership.m_version != publication.m_version ||
            membership.m_entries.size() > DRW_Group::kMaxEntityHandles ||
            !sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedGroupMembership, source);
        }
        for (std::size_t entryIndex = 0;
             entryIndex < membership.m_entries.size(); ++entryIndex) {
          const DRW_DwgGroupMembership::Entry &entry =
              membership.m_entries[entryIndex];
          if (entry.m_handle == DRW::NoHandle ||
              entry.m_ordinal != static_cast<std::uint32_t>(entryIndex)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidGroupMembership, source);
          }
        }
        if (!inventory.groupMembershipByHandle
                 .emplace(membership.m_groupHandle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateGroupMembership, source);
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (publication.m_resolvedType != DRW_Group::kDwgFixedType)
          continue;
        if (inventory.groupMembershipByHandle.find(publication.m_handle) ==
            inventory.groupMembershipByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingGroupMembership,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      for (std::size_t index = 0; index < sortEntsMemberships.size(); ++index) {
        const DRW_DwgSortEntsMembership &membership =
            sortEntsMemberships[index];
        const DwgSourceGraphSource source{
            membership.m_tableHandle, membership.m_sourceOffset,
            membership.m_sourceMapOrdinal, membership.m_sourceOffsetSpace};
        if (!membership.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteSortEntsMembership, source);
        }
        if (membership.m_tableHandle == DRW::NoHandle ||
            membership.m_blockOwnerHandle == DRW::NoHandle ||
            !membership.m_hasSourceLocation ||
            !membership.m_classStreamOrdinal.has_value() ||
            membership.m_entries.size() > DRW_SortEntsTable::kMaxEntries) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidSortEntsMembership, source);
        }
        const auto receipt =
            inventory.receiptByHandle.find(membership.m_tableHandle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraSortEntsMembership, source);
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (!isDwgSortEntsTablePublication(publication) ||
            membership.m_version != publication.m_version ||
            membership.m_encodedType != publication.m_encodedType ||
            membership.m_resolvedType != publication.m_resolvedType ||
            membership.m_recordName != publication.m_recordName ||
            membership.m_className != publication.m_className ||
            !publication.m_classStreamOrdinal.has_value() ||
            membership.m_classStreamOrdinal !=
                publication.m_classStreamOrdinal ||
            !sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedSortEntsMembership, source);
        }
        for (std::size_t entryIndex = 0;
             entryIndex < membership.m_entries.size(); ++entryIndex) {
          const DRW_DwgSortEntsMembership::Entry &entry =
              membership.m_entries[entryIndex];
          if (entry.m_entityHandle == DRW::NoHandle ||
              entry.m_ordinal != static_cast<std::uint32_t>(entryIndex) ||
              entry.m_sortFallsBackToEntity !=
                  (entry.m_sortHandle == DRW::NoHandle)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidSortEntsMembership, source);
          }
        }
        if (!inventory.sortEntsMembershipByHandle
                 .emplace(membership.m_tableHandle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateSortEntsMembership, source);
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (!isDwgSortEntsTablePublication(publication))
          continue;
        if (inventory.sortEntsMembershipByHandle.find(publication.m_handle) ==
            inventory.sortEntsMembershipByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingSortEntsMembership,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      for (std::size_t index = 0; index < fieldListMemberships.size();
           ++index) {
        const DRW_DwgFieldListMembership &membership =
            fieldListMemberships[index];
        const DwgSourceGraphSource source{
            membership.m_listHandle, membership.m_sourceOffset,
            membership.m_sourceMapOrdinal, membership.m_sourceOffsetSpace};
        if (!membership.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteFieldListMembership, source);
        }
        if (membership.m_version < DRW::AC1015 ||
            membership.m_listHandle == DRW::NoHandle ||
            !membership.m_hasSourceLocation ||
            !membership.m_classStreamOrdinal.has_value() ||
            membership.m_entries.size() > DRW_Field::kMaxItems) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidFieldListMembership, source);
        }
        const auto receipt =
            inventory.receiptByHandle.find(membership.m_listHandle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraFieldListMembership, source);
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (!isDwgFieldListPublication(publication) ||
            membership.m_version != publication.m_version ||
            membership.m_encodedType != publication.m_encodedType ||
            membership.m_resolvedType != publication.m_resolvedType ||
            membership.m_recordName != publication.m_recordName ||
            membership.m_className != publication.m_className ||
            !publication.m_classStreamOrdinal.has_value() ||
            membership.m_classStreamOrdinal !=
                publication.m_classStreamOrdinal ||
            !sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedFieldListMembership, source);
        }
        for (std::size_t entryIndex = 0;
             entryIndex < membership.m_entries.size(); ++entryIndex) {
          const DRW_DwgFieldListMembership::Entry &entry =
              membership.m_entries[entryIndex];
          if (entry.m_ordinal != static_cast<std::uint32_t>(entryIndex)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidFieldListMembership, source);
          }
        }
        if (!inventory.fieldListMembershipByHandle
                 .emplace(membership.m_listHandle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateFieldListMembership, source);
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (!isDwgFieldListPublication(publication))
          continue;
        if (inventory.fieldListMembershipByHandle.find(publication.m_handle) ==
            inventory.fieldListMembershipByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingFieldListMembership,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      for (std::size_t index = 0; index < typedReferences.size(); ++index) {
        const DRW_DwgTypedReference &reference = typedReferences[index];
        const DwgSourceGraphSource source{
            reference.m_sourceHandle, reference.m_sourceOffset,
            reference.m_sourceMapOrdinal, reference.m_sourceOffsetSpace};
        if (!reference.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteTypedReference, source);
        }
        if (reference.m_sourceHandle == DRW::NoHandle ||
            !reference.m_hasSourceLocation ||
            reference.m_field == DRW_DwgTypedReferenceField::Unknown ||
            reference.m_referenceCode != DRW::DwgHardPointer) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidTypedReference, source);
        }
        const auto receipt =
            inventory.receiptByHandle.find(reference.m_sourceHandle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraTypedReference, source);
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        if (!isDwgDictionaryWithDefaultPublication(publication) ||
            reference.m_version != publication.m_version ||
            reference.m_encodedType != publication.m_encodedType ||
            reference.m_resolvedType != publication.m_resolvedType ||
            !reference.m_classStreamOrdinal.has_value() ||
            !publication.m_classStreamOrdinal.has_value() ||
            reference.m_classStreamOrdinal !=
                publication.m_classStreamOrdinal ||
            !sameDwgSourceGraphSource(source, expected)) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedTypedReference, source);
        }
        const DwgSourceGraphTypedReferenceKey key{reference.m_sourceHandle,
                                                  reference.m_field};
        if (!inventory.typedReferenceBySource.emplace(key, index).second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateTypedReference, source);
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (!isDwgDictionaryWithDefaultPublication(publication))
          continue;
        const DwgSourceGraphTypedReferenceKey key{
            publication.m_handle,
            DRW_DwgTypedReferenceField::DictionaryDefault};
        if (inventory.typedReferenceBySource.find(key) ==
            inventory.typedReferenceBySource.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingTypedReference,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      const auto reachabilitySource = [](const DRW_DwgSourceFrame &source) {
        return DwgSourceGraphSource{source.m_handle, source.m_sourceOffset,
                                    source.m_sourceMapOrdinal,
                                    source.m_sourceOffsetSpace};
      };
      const auto publicationForReachability =
          [&inventory, &publications,
           &reachabilitySource](const DRW_DwgSourceFrame &source)
          -> const DRW_DwgFramePublication * {
        if (!source.m_hasSourceLocation) {
          return nullptr;
        }
        const auto receipt = inventory.receiptByHandle.find(source.m_handle);
        if (receipt == inventory.receiptByHandle.cend()) {
          return nullptr;
        }
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];
        const DwgSourceGraphSource expected{
            publication.m_handle, publication.m_sourceOffset,
            publication.m_sourceMapOrdinal, publication.m_sourceOffsetSpace};
        return sameDwgSourceGraphSource(reachabilitySource(source), expected)
                   ? &publication
                   : nullptr;
      };
      for (std::size_t index = 0; index < blockReachabilities.size(); ++index) {
        const DRW_DwgBlockReachability &reachability =
            blockReachabilities[index];
        const DwgSourceGraphSource source =
            reachabilitySource(reachability.m_blockRecord);
        if (!reachability.m_complete) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::IncompleteBlockReachability, source);
        }
        if (reachability.m_version < DRW::AC1018 ||
            reachability.m_blockRecord.m_handle == DRW::NoHandle ||
            reachability.m_block.m_handle == DRW::NoHandle ||
            reachability.m_endBlock.m_handle == DRW::NoHandle) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidBlockReachability, source);
        }
        const DRW_DwgFramePublication *const record =
            publicationForReachability(reachability.m_blockRecord);
        const DRW_DwgFramePublication *const block =
            publicationForReachability(reachability.m_block);
        const DRW_DwgFramePublication *const endBlock =
            publicationForReachability(reachability.m_endBlock);
        if (record == nullptr || block == nullptr || endBlock == nullptr) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::ExtraBlockReachability, source);
        }
        if (!isDwgModernBlockRecordPublication(*record) ||
            record->m_version != reachability.m_version ||
            block->m_version != reachability.m_version ||
            block->m_resolvedType != DRW::DwgBlockEntityType ||
            !block->m_isEntity ||
            endBlock->m_version != reachability.m_version ||
            endBlock->m_resolvedType != DRW::DwgEndBlockEntityType ||
            !endBlock->m_isEntity ||
            reachability.m_blockRecord.m_handle ==
                reachability.m_block.m_handle ||
            reachability.m_blockRecord.m_handle ==
                reachability.m_endBlock.m_handle ||
            reachability.m_block.m_handle == reachability.m_endBlock.m_handle) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MismatchedBlockReachability, source);
        }
        std::map<std::uint32_t, bool> entities;
        for (const DRW_DwgSourceFrame &entity : reachability.m_entities) {
          const DRW_DwgFramePublication *const publication =
              publicationForReachability(entity);
          if (publication == nullptr || !publication->m_isEntity ||
              publication->m_version != reachability.m_version ||
              entity.m_handle == reachability.m_blockRecord.m_handle ||
              entity.m_handle == reachability.m_block.m_handle ||
              entity.m_handle == reachability.m_endBlock.m_handle ||
              !entities.emplace(entity.m_handle, true).second) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidBlockReachability, source);
          }
        }
        if (!inventory.blockReachabilityByRecord
                 .emplace(reachability.m_blockRecord.m_handle, index)
                 .second) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::DuplicateBlockReachability, source);
        }
      }

      for (const DRW_DwgFramePublication &publication : publications) {
        if (!isDwgModernBlockRecordPublication(publication))
          continue;
        if (inventory.blockReachabilityByRecord.find(publication.m_handle) ==
            inventory.blockReachabilityByRecord.cend()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::MissingBlockReachability,
              DwgSourceGraphSource{publication.m_handle,
                                   publication.m_sourceOffset,
                                   publication.m_sourceMapOrdinal,
                                   publication.m_sourceOffsetSpace});
        }
      }

      if (classesUnavailable && !classReport.m_entries.empty()) {
        return refuseDwgSourceGraph(
            DwgSourceGraphRefusal::ClassCoverageIncomplete);
      }
      if (classesComplete) {
        for (std::size_t index = 0; index < classReport.m_entries.size();
             ++index) {
          const DRW_DwgClassCoverageEntry &entry = classReport.m_entries[index];
          if (entry.m_state != DRW_DwgClassCoverageState::Published) {
            return refuseDwgSourceGraph(DwgSourceGraphRefusal::UnpublishedClass,
                                        std::nullopt, entry.m_streamOrdinal);
          }
          if (!inventory.classByOrdinal.emplace(entry.m_streamOrdinal, index)
                   .second) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidCustomClassOrdinal, std::nullopt,
                entry.m_streamOrdinal);
          }
        }
      }

      std::size_t edgeCapacity = 0;
      const auto addEdgeCapacity = [&edgeCapacity](std::size_t count) {
        if (count > std::numeric_limits<std::size_t>::max() - edgeCapacity) {
          return false;
        }
        edgeCapacity += count;
        return true;
      };
      for (const auto &coveragePair : inventory.coverageByOrdinal) {
        const DRW_DwgFrameCoverageEntry &entry =
            frameReport.m_entries[coveragePair.second];
        const DwgSourceGraphSource source{entry.m_handle, entry.m_sourceOffset,
                                          entry.m_sourceMapOrdinal,
                                          entry.m_sourceOffsetSpace};
        const auto receipt = inventory.receiptByHandle.find(entry.m_handle);
        const DRW_DwgFramePublication &publication =
            publications[receipt->second];

        if (publication.m_isCustomClass) {
          if (classesUnavailable) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::ClassCoverageIncomplete, source);
          }
          if (!publication.m_classStreamOrdinal.has_value()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingCustomClassOrdinal, source);
          }
          const auto classIt =
              inventory.classByOrdinal.find(*publication.m_classStreamOrdinal);
          if (classIt == inventory.classByOrdinal.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidCustomClassOrdinal, source,
                publication.m_classStreamOrdinal);
          }
          const DRW_DwgClassCoverageEntry &classEntry =
              classReport.m_entries[classIt->second];
          if (publication.m_encodedType < 0 ||
              static_cast<std::uint32_t>(publication.m_encodedType) !=
                  classEntry.m_classNumber ||
              publication.m_recordName != classEntry.m_recordName ||
              publication.m_className != classEntry.m_className ||
              publication.m_isEntity != (classEntry.m_entityFlag != 0)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::CustomClassMismatch, source,
                publication.m_classStreamOrdinal);
          }
          if (!addEdgeCapacity(1)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        } else if (publication.m_classStreamOrdinal.has_value()) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::CustomClassMismatch, source,
              publication.m_classStreamOrdinal);
        }

        const bool control =
            publication.m_carrier == DRW_DwgFramePublication::Carrier::Control;
        if (control != (publication.m_commonLinkEvidence ==
                        DRW_DwgCommonLinkEvidence::NotApplicable) ||
            (!control && !publication.m_controlHandles.empty())) {
          return refuseDwgSourceGraph(
              DwgSourceGraphRefusal::InvalidControlReceipt, source);
        }
        switch (publication.m_commonLinkEvidence) {
        case DRW_DwgCommonLinkEvidence::Validated:
          if (publication.m_numReactors < 0 ||
              static_cast<std::size_t>(publication.m_numReactors) !=
                  publication.m_reactorHandles.size()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::ReactorCountMismatch, source);
          }
          if ((publication.m_parentHandle != DRW::NoHandle &&
               !addEdgeCapacity(1u)) ||
              !addEdgeCapacity(publication.m_reactorHandles.size()) ||
              (publication.m_xDictHandle != DRW::NoHandle &&
               !addEdgeCapacity(1u))) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
          break;
        case DRW_DwgCommonLinkEvidence::ValidatedAbsent:
          if (publication.m_parentHandle != DRW::NoHandle ||
              !publication.m_reactorHandles.empty() ||
              publication.m_numReactors != 0 ||
              publication.m_xDictHandle != DRW::NoHandle) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidValidatedAbsentLinks, source);
          }
          break;
        case DRW_DwgCommonLinkEvidence::NotApplicable:
          if (publication.m_carrier !=
                  DRW_DwgFramePublication::Carrier::Control ||
              publication.m_parentHandle != DRW::NoHandle ||
              !publication.m_reactorHandles.empty() ||
              publication.m_numReactors != 0 ||
              publication.m_xDictHandle != DRW::NoHandle) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidControlReceipt, source);
          }
          if (!addEdgeCapacity(publication.m_controlHandles.size())) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
          break;
        case DRW_DwgCommonLinkEvidence::Unknown:
        default:
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::UnknownCommonLinks,
                                      source);
        }
        if (publication.m_resolvedType == DRW_Dictionary::kDwgFixedType) {
          const auto membership =
              inventory.dictionaryMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.dictionaryMembershipByHandle.cend() ||
              !addEdgeCapacity(
                  dictionaryMemberships[membership->second].m_entries.size())) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        }
        if (publication.m_resolvedType == DRW_Group::kDwgFixedType) {
          const auto membership =
              inventory.groupMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.groupMembershipByHandle.cend() ||
              !addEdgeCapacity(
                  groupMemberships[membership->second].m_entries.size())) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        }
        if (isDwgSortEntsTablePublication(publication)) {
          const auto membership =
              inventory.sortEntsMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.sortEntsMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingSortEntsMembership, source);
          }
          const DRW_DwgSortEntsMembership &value =
              sortEntsMemberships[membership->second];
          std::size_t referenceCount = 1u + value.m_entries.size();
          for (const DRW_DwgSortEntsMembership::Entry &entry :
               value.m_entries) {
            if (entry.m_sortHandle != DRW::NoHandle) {
              if (referenceCount == std::numeric_limits<std::size_t>::max()) {
                return refuseDwgSourceGraph(
                    DwgSourceGraphRefusal::AllocationFailure, source);
              }
              ++referenceCount;
            }
          }
          if (!addEdgeCapacity(referenceCount)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        }
        if (isDwgFieldListPublication(publication)) {
          const auto membership =
              inventory.fieldListMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.fieldListMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingFieldListMembership, source);
          }
          std::size_t referenceCount = 0;
          for (const DRW_DwgFieldListMembership::Entry &entry :
               fieldListMemberships[membership->second].m_entries) {
            if (entry.m_fieldHandle != DRW::NoHandle)
              ++referenceCount;
          }
          if (!addEdgeCapacity(referenceCount)) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        }
        if (isDwgDictionaryWithDefaultPublication(publication)) {
          const DwgSourceGraphTypedReferenceKey key{
              publication.m_handle,
              DRW_DwgTypedReferenceField::DictionaryDefault};
          const auto reference = inventory.typedReferenceBySource.find(key);
          if (reference == inventory.typedReferenceBySource.cend() ||
              (typedReferences[reference->second].m_targetHandle !=
                   DRW::NoHandle &&
               !addEdgeCapacity(1u))) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::AllocationFailure, source);
          }
        }
      }

      if (frameReport.m_entries.size() >
          std::numeric_limits<std::size_t>::max() -
              (classesComplete ? classReport.m_entries.size() : 0u)) {
        return refuseDwgSourceGraph(DwgSourceGraphRefusal::AllocationFailure);
      }
      DwgSourceGraphResult result;
      result.nodes.reserve(
          frameReport.m_entries.size() +
          (classesComplete ? classReport.m_entries.size() : 0u));
      result.edges.reserve(edgeCapacity);

      for (const auto &coveragePair : inventory.coverageByOrdinal) {
        const DRW_DwgFrameCoverageEntry &entry =
            frameReport.m_entries[coveragePair.second];
        const DRW_DwgFramePublication &publication =
            publications[inventory.receiptByHandle.find(entry.m_handle)
                             ->second];
        DwgSourceGraphNode node;
        node.kind = DwgSourceGraphNodeKind::Frame;
        node.source = {entry.m_handle, entry.m_sourceOffset,
                       entry.m_sourceMapOrdinal, entry.m_sourceOffsetSpace};
        node.encodedType = publication.m_encodedType;
        node.resolvedType = publication.m_resolvedType;
        node.isEntity = publication.m_isEntity;
        node.isCustomClass = publication.m_isCustomClass;
        node.commonLinkEvidence = publication.m_commonLinkEvidence;
        node.recordName = publication.m_recordName;
        node.className = publication.m_className;
        const std::size_t nodeIndex = result.nodes.size();
        result.nodes.push_back(std::move(node));
        inventory.frameNodeByHandle.emplace(entry.m_handle, nodeIndex);
      }
      if (classesComplete) {
        for (const auto &classPair : inventory.classByOrdinal) {
          const DRW_DwgClassCoverageEntry &entry =
              classReport.m_entries[classPair.second];
          DwgSourceGraphNode node;
          node.kind = DwgSourceGraphNodeKind::Class;
          node.classStreamOrdinal = entry.m_streamOrdinal;
          node.hasClassStreamOrdinal = true;
          node.classNumber = entry.m_classNumber;
          node.isEntity = entry.m_entityFlag != 0;
          node.recordName = entry.m_recordName;
          node.className = entry.m_className;
          const std::size_t nodeIndex = result.nodes.size();
          result.nodes.push_back(std::move(node));
          inventory.classNodeByOrdinal.emplace(entry.m_streamOrdinal,
                                               nodeIndex);
        }
      }

      inventory.hierarchy.resize(result.nodes.size());
      inventory.hierarchyInbound.assign(result.nodes.size(), 0u);
      const auto nodeForHandle =
          [&inventory](std::uint32_t handle) -> std::optional<std::size_t> {
        const auto it = inventory.frameNodeByHandle.find(handle);
        return it == inventory.frameNodeByHandle.cend()
                   ? std::nullopt
                   : std::optional<std::size_t>(it->second);
      };
      const auto addEdge =
          [&inventory, &result](std::size_t sourceNode, std::size_t targetNode,
                                DwgSourceGraphEdgeKind kind,
                                const DwgSourceGraphSource &source,
                                std::uint32_t membershipOrdinal =
                                    0) -> std::optional<DwgSourceGraphResult> {
        const bool hierarchy = kind == DwgSourceGraphEdgeKind::Owner ||
                               kind == DwgSourceGraphEdgeKind::ControlChild;
        if (hierarchy && sourceNode == targetNode) {
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::HierarchyCycle,
                                      source);
        }
        if (!inventory.edgeKeys
                 .emplace(
                     DwgSourceGraphEdgeKey{sourceNode, targetNode, kind,
                                           DRW_DwgTypedReferenceField::Unknown,
                                           membershipOrdinal},
                     true)
                 .second) {
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::DuplicateLink,
                                      source);
        }
        result.edges.push_back({sourceNode, targetNode, kind,
                                DRW_DwgTypedReferenceField::Unknown,
                                membershipOrdinal});
        if (hierarchy) {
          inventory.hierarchy[sourceNode].push_back(targetNode);
          ++inventory.hierarchyInbound[targetNode];
        }
        return std::nullopt;
      };

      for (const auto &coveragePair : inventory.coverageByOrdinal) {
        const DRW_DwgFrameCoverageEntry &entry =
            frameReport.m_entries[coveragePair.second];
        const DwgSourceGraphSource source{entry.m_handle, entry.m_sourceOffset,
                                          entry.m_sourceMapOrdinal,
                                          entry.m_sourceOffsetSpace};
        const DRW_DwgFramePublication &publication =
            publications[inventory.receiptByHandle.find(entry.m_handle)
                             ->second];
        const std::size_t subject =
            inventory.frameNodeByHandle.find(entry.m_handle)->second;
        const auto addHandleEdge =
            [&](std::uint32_t handle, DwgSourceGraphEdgeKind kind,
                bool targetIsSubject =
                    false) -> std::optional<DwgSourceGraphResult> {
          const auto endpoint = nodeForHandle(handle);
          if (!endpoint.has_value()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingLinkEndpoint, source);
          }
          return targetIsSubject ? addEdge(*endpoint, subject, kind, source)
                                 : addEdge(subject, *endpoint, kind, source);
        };

        switch (publication.m_commonLinkEvidence) {
        case DRW_DwgCommonLinkEvidence::Validated:
          if (publication.m_parentHandle != DRW::NoHandle) {
            if (const auto failure =
                    addHandleEdge(publication.m_parentHandle,
                                  DwgSourceGraphEdgeKind::Owner, true)) {
              return *failure;
            }
          }
          for (const std::uint32_t reactor : publication.m_reactorHandles) {
            if (const auto failure =
                    addHandleEdge(reactor, DwgSourceGraphEdgeKind::Reactor)) {
              return *failure;
            }
          }
          if (publication.m_xDictHandle != DRW::NoHandle) {
            if (const auto failure = addHandleEdge(
                    publication.m_xDictHandle,
                    DwgSourceGraphEdgeKind::ExtensionDictionary)) {
              return *failure;
            }
          }
          break;
        case DRW_DwgCommonLinkEvidence::NotApplicable:
          for (const std::uint32_t child : publication.m_controlHandles) {
            if (const auto failure = addHandleEdge(
                    child, DwgSourceGraphEdgeKind::ControlChild)) {
              return *failure;
            }
          }
          break;
        case DRW_DwgCommonLinkEvidence::ValidatedAbsent:
          break;
        case DRW_DwgCommonLinkEvidence::Unknown:
        default:
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::UnknownCommonLinks,
                                      source);
        }
        if (publication.m_resolvedType == DRW_Dictionary::kDwgFixedType) {
          const auto membership =
              inventory.dictionaryMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.dictionaryMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingDictionaryMembership, source);
          }
          for (const DRW_DwgDictionaryMembership::Entry &item :
               dictionaryMemberships[membership->second].m_entries) {
            if (const auto failure = addHandleEdge(
                    item.m_handle, DwgSourceGraphEdgeKind::DictionaryMember)) {
              return *failure;
            }
          }
        }
        if (publication.m_resolvedType == DRW_Group::kDwgFixedType) {
          const auto membership =
              inventory.groupMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.groupMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingGroupMembership, source);
          }
          for (const DRW_DwgGroupMembership::Entry &item :
               groupMemberships[membership->second].m_entries) {
            const auto endpoint = nodeForHandle(item.m_handle);
            if (!endpoint.has_value()) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::MissingLinkEndpoint, source);
            }
            if (!result.nodes[*endpoint].isEntity) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::InvalidGroupMembership, source);
            }
            if (const auto failure = addEdge(
                    subject, *endpoint, DwgSourceGraphEdgeKind::GroupMember,
                    source, item.m_ordinal)) {
              return *failure;
            }
          }
        }
        if (isDwgSortEntsTablePublication(publication)) {
          const auto membership =
              inventory.sortEntsMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.sortEntsMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingSortEntsMembership, source);
          }
          const DRW_DwgSortEntsMembership &value =
              sortEntsMemberships[membership->second];
          const auto owner = nodeForHandle(value.m_blockOwnerHandle);
          if (!owner.has_value()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingLinkEndpoint, source);
          }
          if (result.nodes[*owner].isEntity ||
              result.nodes[*owner].resolvedType !=
                  DRW::DwgBlockRecordObjectType) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::InvalidSortEntsMembership, source);
          }
          if (const auto failure =
                  addEdge(subject, *owner,
                          DwgSourceGraphEdgeKind::SortEntsBlockOwner, source)) {
            return *failure;
          }
          for (const DRW_DwgSortEntsMembership::Entry &entry :
               value.m_entries) {
            const auto entity = nodeForHandle(entry.m_entityHandle);
            if (!entity.has_value()) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::MissingLinkEndpoint, source);
            }
            if (!result.nodes[*entity].isEntity) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::InvalidSortEntsMembership, source);
            }
            if (const auto failure = addEdge(
                    subject, *entity, DwgSourceGraphEdgeKind::SortEntsEntity,
                    source, entry.m_ordinal)) {
              return *failure;
            }
            if (entry.m_sortHandle == DRW::NoHandle)
              continue;
            const auto sortKey = nodeForHandle(entry.m_sortHandle);
            if (!sortKey.has_value()) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::MissingLinkEndpoint, source);
            }
            if (const auto failure = addEdge(
                    subject, *sortKey, DwgSourceGraphEdgeKind::SortEntsSortKey,
                    source, entry.m_ordinal)) {
              return *failure;
            }
          }
        }
        if (isDwgFieldListPublication(publication)) {
          const auto membership =
              inventory.fieldListMembershipByHandle.find(publication.m_handle);
          if (membership == inventory.fieldListMembershipByHandle.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingFieldListMembership, source);
          }
          const DRW_DwgFieldListMembership &value =
              fieldListMemberships[membership->second];
          for (const DRW_DwgFieldListMembership::Entry &entry :
               value.m_entries) {
            if (entry.m_fieldHandle == DRW::NoHandle)
              continue;
            const auto field = nodeForHandle(entry.m_fieldHandle);
            if (!field.has_value()) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::MissingLinkEndpoint, source);
            }
            if (!isDwgFieldPublication(result.nodes[*field])) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::InvalidFieldListMembership, source);
            }
            if (const auto failure = addEdge(
                    subject, *field, DwgSourceGraphEdgeKind::FieldListMember,
                    source, entry.m_ordinal)) {
              return *failure;
            }
          }
        }
        if (isDwgDictionaryWithDefaultPublication(publication)) {
          const DwgSourceGraphTypedReferenceKey key{
              publication.m_handle,
              DRW_DwgTypedReferenceField::DictionaryDefault};
          const auto reference = inventory.typedReferenceBySource.find(key);
          if (reference == inventory.typedReferenceBySource.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingTypedReference, source);
          }
          const DRW_DwgTypedReference &value =
              typedReferences[reference->second];
          if (value.m_targetHandle != DRW::NoHandle) {
            const auto endpoint = nodeForHandle(value.m_targetHandle);
            if (!endpoint.has_value()) {
              return refuseDwgSourceGraph(
                  DwgSourceGraphRefusal::MissingLinkEndpoint, source);
            }
            if (!inventory.edgeKeys
                     .emplace(
                         DwgSourceGraphEdgeKey{
                             subject, *endpoint,
                             DwgSourceGraphEdgeKind::TypedReference,
                             value.m_field},
                         true)
                     .second) {
              return refuseDwgSourceGraph(DwgSourceGraphRefusal::DuplicateLink,
                                          source);
            }
            result.edges.push_back({subject, *endpoint,
                                    DwgSourceGraphEdgeKind::TypedReference,
                                    value.m_field});
          }
        }
        if (isDwgModernBlockRecordPublication(publication)) {
          const auto reachability =
              inventory.blockReachabilityByRecord.find(publication.m_handle);
          if (reachability == inventory.blockReachabilityByRecord.cend()) {
            return refuseDwgSourceGraph(
                DwgSourceGraphRefusal::MissingBlockReachability, source);
          }
          const DRW_DwgBlockReachability &value =
              blockReachabilities[reachability->second];
          const auto addReachabilityEdge =
              [&addHandleEdge](
                  std::uint32_t handle) -> std::optional<DwgSourceGraphResult> {
            return addHandleEdge(handle,
                                 DwgSourceGraphEdgeKind::BlockReachability);
          };
          if (const auto failure =
                  addReachabilityEdge(value.m_block.m_handle)) {
            return *failure;
          }
          if (const auto failure =
                  addReachabilityEdge(value.m_endBlock.m_handle)) {
            return *failure;
          }
          for (const DRW_DwgSourceFrame &entity : value.m_entities) {
            if (const auto failure = addReachabilityEdge(entity.m_handle)) {
              return *failure;
            }
          }
        }
        if (publication.m_isCustomClass) {
          const std::size_t classNode =
              inventory.classNodeByOrdinal
                  .find(*publication.m_classStreamOrdinal)
                  ->second;
          if (const auto failure =
                  addEdge(subject, classNode, DwgSourceGraphEdgeKind::ClassUse,
                          source)) {
            return *failure;
          }
        }
      }

      std::sort(
          result.edges.begin(), result.edges.end(),
          [](const DwgSourceGraphEdge &lhs, const DwgSourceGraphEdge &rhs) {
            if (lhs.sourceNode != rhs.sourceNode)
              return lhs.sourceNode < rhs.sourceNode;
            if (lhs.targetNode != rhs.targetNode)
              return lhs.targetNode < rhs.targetNode;
            if (lhs.kind != rhs.kind) {
              return static_cast<unsigned>(lhs.kind) <
                     static_cast<unsigned>(rhs.kind);
            }
            if (lhs.typedReferenceField != rhs.typedReferenceField) {
              return static_cast<unsigned>(lhs.typedReferenceField) <
                     static_cast<unsigned>(rhs.typedReferenceField);
            }
            return lhs.membershipOrdinal < rhs.membershipOrdinal;
          });

      std::vector<std::size_t> inbound = inventory.hierarchyInbound;
      std::vector<std::size_t> queue;
      queue.reserve(result.nodes.size());
      for (std::size_t index = 0; index < inbound.size(); ++index) {
        if (inbound[index] == 0u)
          queue.push_back(index);
      }
      std::size_t visited = 0;
      for (std::size_t index = 0; index < queue.size(); ++index) {
        const std::size_t node = queue[index];
        ++visited;
        for (const std::size_t child : inventory.hierarchy[node]) {
          if (--inbound[child] == 0u)
            queue.push_back(child);
        }
      }
      if (visited != result.nodes.size()) {
        for (std::size_t index = 0; index < inbound.size(); ++index) {
          if (inbound[index] == 0u ||
              result.nodes[index].kind != DwgSourceGraphNodeKind::Frame) {
            continue;
          }
          return refuseDwgSourceGraph(DwgSourceGraphRefusal::HierarchyCycle,
                                      result.nodes[index].source);
        }
        return refuseDwgSourceGraph(DwgSourceGraphRefusal::HierarchyCycle);
      }

      result.status = DwgSourceGraphStatus::Complete;
      result.refusal = DwgSourceGraphRefusal::None;
      return result;
    } catch (...) {
      return refuseDwgSourceGraph(DwgSourceGraphRefusal::AllocationFailure);
    }
  }

  static std::vector<std::shared_ptr<DRW_Variant>>
  copyTableEntryExtData(const std::vector<DRW_Variant *> &source) {
    std::vector<std::shared_ptr<DRW_Variant>> result;
    result.reserve(source.size());
    for (const DRW_Variant *value : source) {
      if (value != nullptr)
        result.push_back(std::make_shared<DRW_Variant>(*value));
    }
    return result;
  }

  static ModelerPayloadSection
  modelerPayloadSectionForMarker(const ModelerPayloadMarker &marker,
                                 const ModelerRawByteSplit &split,
                                 size_t rawByteCount) {
    if (marker.kind == ModelerPayloadKind::Unknown || marker.length == 0)
      return ModelerPayloadSection::Unknown;
    const size_t markerEnd = marker.offset + marker.length;
    if (markerEnd > rawByteCount || markerEnd < marker.offset)
      return ModelerPayloadSection::Unknown;
    if (!split.known)
      return ModelerPayloadSection::Body;
    if (markerEnd <= split.bodyByteCount)
      return ModelerPayloadSection::Body;
    if (marker.offset >= split.bodyByteCount)
      return ModelerPayloadSection::HandleStream;
    return ModelerPayloadSection::Unknown;
  }

  static ModelerPayloadMarker
  findModelerPayloadMarker(const std::vector<std::uint8_t> &bytes,
                           const char *marker, ModelerPayloadKind kind) {
    ModelerPayloadMarker result;
    if (marker == nullptr || marker[0] == '\0')
      return result;
    size_t markerSize = 0;
    while (marker[markerSize] != '\0')
      ++markerSize;
    if (bytes.size() < markerSize)
      return result;
    for (size_t offset = 0; offset + markerSize <= bytes.size(); ++offset) {
      bool matched = true;
      for (size_t index = 0; index < markerSize; ++index) {
        if (bytes[offset + index] != static_cast<std::uint8_t>(marker[index])) {
          matched = false;
          break;
        }
      }
      if (matched) {
        result.kind = kind;
        result.offset = offset;
        result.length = markerSize;
        result.text.assign(marker, markerSize);
        return result;
      }
    }
    return result;
  }

  static constexpr size_t npos() { return static_cast<size_t>(-1); }

  static ModelerPayloadMarker
  scanModelerPayloadMarkerInRange(const std::vector<std::uint8_t> &bytes,
                                  size_t start, size_t end) {
    const ModelerPayloadMarker sab = findModelerPayloadMarkerInRange(
        bytes, "ACIS BinaryFile", ModelerPayloadKind::Sab, start, end);
    if (sab.kind != ModelerPayloadKind::Unknown)
      return sab;
    const ModelerPayloadMarker satHistory = findModelerPayloadMarkerInRange(
        bytes, "Begin-of-ACIS-History", ModelerPayloadKind::Sat, start, end);
    if (satHistory.kind != ModelerPayloadKind::Unknown)
      return satHistory;
    return findModelerPayloadMarkerInRange(bytes, "ACIS",
                                           ModelerPayloadKind::Sat, start, end);
  }

  static ModelerPayloadMarker
  findModelerPayloadMarkerInRange(const std::vector<std::uint8_t> &bytes,
                                  const char *marker, ModelerPayloadKind kind,
                                  size_t start, size_t end) {
    ModelerPayloadMarker result;
    if (marker == nullptr || marker[0] == '\0' || start >= bytes.size())
      return result;
    end = std::min(end, bytes.size());
    if (start >= end)
      return result;
    size_t markerSize = 0;
    while (marker[markerSize] != '\0')
      ++markerSize;
    if (markerSize == 0 || end - start < markerSize)
      return result;
    for (size_t offset = start; offset + markerSize <= end; ++offset) {
      bool matched = true;
      for (size_t index = 0; index < markerSize; ++index) {
        if (bytes[offset + index] != static_cast<std::uint8_t>(marker[index])) {
          matched = false;
          break;
        }
      }
      if (matched) {
        result.kind = kind;
        result.offset = offset;
        result.length = markerSize;
        result.text.assign(marker, markerSize);
        return result;
      }
    }
    return result;
  }

  static std::vector<std::uint8_t> sabTerminatorBytes() {
    return {'E', 'n', 'd', 0x0Eu, 0x02u, 'o', 'f', 0x0Eu, 0x04u, 'A',
            'C', 'I', 'S', 0x0Du, 0x04u, 'd', 'a', 't',   'a'};
  }

  static size_t findByteSequence(const std::vector<std::uint8_t> &bytes,
                                 const std::vector<std::uint8_t> &marker,
                                 size_t start, size_t end) {
    if (marker.empty() || start >= bytes.size())
      return npos();
    end = std::min(end, bytes.size());
    if (start >= end || end - start < marker.size())
      return npos();
    for (size_t offset = start; offset + marker.size() <= end; ++offset) {
      bool matched = true;
      for (size_t index = 0; index < marker.size(); ++index) {
        if (bytes[offset + index] != marker[index]) {
          matched = false;
          break;
        }
      }
      if (matched)
        return offset;
    }
    return npos();
  }

  static void appendModelerRange(std::vector<ModelerPayloadRangeRecord> &ranges,
                                 ModelerPayloadRangeKind kind,
                                 ModelerPayloadSection section, size_t offset,
                                 size_t length, size_t declaredByteSize,
                                 ModelerPayloadRangeConsistency consistency,
                                 ModelerPayloadRangeConfidence confidence,
                                 const std::string &markerText) {
    if (length == 0u)
      return;
    ModelerPayloadRangeRecord range;
    range.kind = kind;
    range.section = section;
    range.offset = offset;
    range.length = length;
    range.declaredByteSize = declaredByteSize;
    range.consistency = consistency;
    range.confidence = confidence;
    range.markerText = markerText;
    ranges.push_back(std::move(range));
  }

  static void
  appendUnknownModelerRange(std::vector<ModelerPayloadRangeRecord> &ranges,
                            size_t offset, size_t length,
                            size_t declaredByteSize,
                            ModelerPayloadRangeConsistency consistency) {
    appendModelerRange(ranges, ModelerPayloadRangeKind::UnknownTail,
                       ModelerPayloadSection::Body, offset, length,
                       declaredByteSize, consistency,
                       ModelerPayloadRangeConfidence::Inferred, std::string());
  }

public:
  static bool tableNameEquals(const std::string &lhs, const std::string &rhs) {
    return lhs.size() == rhs.size() &&
           std::equal(lhs.cbegin(), lhs.cend(), rhs.cbegin(),
                      [](unsigned char left, unsigned char right) {
                        return std::toupper(left) == std::toupper(right);
                      });
  }

  const ViewRecord *findViewByName(const std::string &name) const {
    for (const ViewRecord &record : m_views) {
      if (record.name == name)
        return &record;
    }
    return nullptr;
  }
  const ViewRecord *findViewByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const ViewRecord &record : m_views) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const UcsRecord *findUcsByName(const std::string &name) const {
    for (const UcsRecord &record : m_ucsRecords) {
      if (record.name == name)
        return &record;
    }
    return nullptr;
  }
  const UcsRecord *findUcsByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const UcsRecord &record : m_ucsRecords) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const VportRecord *findVportByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const VportRecord &record : m_vports) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const DRW_Vport *findVportTableEntryByName(const std::string &name) const {
    for (const auto &entry : m_vportTableEntries) {
      if (tableNameEquals(entry.first, name))
        return &entry.second;
    }
    return nullptr;
  }
  const std::map<std::string, DRW_Vport> &vportTableEntries() const {
    return m_vportTableEntries;
  }
  const VisualStyleRecord *findVisualStyleByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const VisualStyleRecord &record : m_visualStyles) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const ViewRecord *>
  findViewsReferencingHandle(std::uint32_t handle) const {
    std::vector<const ViewRecord *> result;
    if (handle == 0)
      return result;
    for (const ViewRecord &record : m_views) {
      if (viewRecordReferences(record, handle))
        result.push_back(&record);
    }
    return result;
  }
  const DocumentMappingRecord *
  findDocumentMappingBySourceHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceHandle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const DocumentMappingRecord *>
  findDocumentMappingsByName(DocumentMappingSource sourceType,
                             const std::string &name) const {
    std::vector<const DocumentMappingRecord *> result;
    for (const DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceType == sourceType &&
          (record.documentItemName == name || record.sourceName == name)) {
        result.push_back(&record);
      }
    }
    return result;
  }
  std::vector<const DocumentMappingRecord *>
  findDocumentMappingsByOwner(std::uint32_t ownerHandle) const {
    std::vector<const DocumentMappingRecord *> result;
    if (ownerHandle == 0)
      return result;
    for (const DocumentMappingRecord &record : m_documentMappings) {
      if (record.ownerHandle == ownerHandle)
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const DocumentMappingRecord *>
  findDocumentMappingsByLayout(std::uint32_t layoutHandle) const {
    std::vector<const DocumentMappingRecord *> result;
    if (layoutHandle == 0)
      return result;
    for (const DocumentMappingRecord &record : m_documentMappings) {
      if (record.layoutHandle == layoutHandle)
        result.push_back(&record);
    }
    return result;
  }
  void mapViewToDocumentItem(std::uint32_t handle, const std::string &name,
                             int documentItemIndex) {
    mapDocumentItem(DocumentMappingSource::View, handle, name,
                    documentItemIndex);
  }
  void mapUcsToDocumentItem(std::uint32_t handle, const std::string &name,
                            int documentItemIndex) {
    mapDocumentItem(DocumentMappingSource::Ucs, handle, name,
                    documentItemIndex);
  }
  bool invalidateDocumentMappingByItem(DocumentMappingSource sourceType,
                                       const std::string &name) {
    bool invalidated = false;
    for (DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceType != sourceType)
        continue;
      if (record.documentItemName != name && record.sourceName != name)
        continue;
      if (record.replayState == ReplayState::ReplayAllowed) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidated = true;
      }
      invalidateByHandle(record.sourceHandle);
    }
    return invalidated;
  }
  DocumentMappingCounts documentMappingCounts() const {
    DocumentMappingCounts counts;
    for (const DocumentMappingRecord &record : m_documentMappings) {
      switch (record.sourceType) {
      case DocumentMappingSource::View:
        ++counts.viewMappings;
        break;
      case DocumentMappingSource::Ucs:
        ++counts.ucsMappings;
        break;
      case DocumentMappingSource::Vport:
        ++counts.vportMappings;
        break;
      }
      if (record.isMappedToDocumentItem())
        ++counts.mappedDocumentItems;
      counts.unresolvedReferences += record.unresolvedReferenceCount;
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
    }
    return counts;
  }
  std::vector<VisualMetadataSummaryRecord> visualMetadataSummaries() const {
    std::vector<VisualMetadataSummaryRecord> result;
    result.reserve(m_views.size() + m_vports.size() + m_visualStyles.size() +
                   m_lights.size() + m_suns.size());
    for (const ViewRecord &record : m_views)
      result.push_back(visualSummaryFromView(record));
    for (const VportRecord &record : m_vports)
      result.push_back(visualSummaryFromVport(record));
    for (const VisualStyleRecord &record : m_visualStyles)
      result.push_back(visualSummaryFromVisualStyle(record));
    for (const LightRecord &record : m_lights)
      result.push_back(visualSummaryFromLight(record));
    for (const SunRecord &record : m_suns)
      result.push_back(visualSummaryFromSun(record));
    return result;
  }
  VisualMetadataSummaryCounts visualMetadataSummaryCounts() const {
    VisualMetadataSummaryCounts counts;
    for (const VisualMetadataSummaryRecord &record :
         visualMetadataSummaries()) {
      incrementVisualMetadataSourceCount(counts, record.sourceType);
      incrementVisualMetadataSpecCoverageCount(counts, record.specCoverage);
      if (record.replayState == ReplayState::ReplayInvalidated)
        ++counts.invalidated;
      if (record.replayState == ReplayState::ReplayReplaced)
        ++counts.replaced;
      if (record.ownerHandle != 0)
        ++counts.ownerMapped;
      if (record.layoutHandle != 0)
        ++counts.layoutMapped;
      counts.unresolvedReferences += record.unresolvedReferenceCount;
    }
    return counts;
  }
  std::vector<const VisualMetadataSummaryRecord *> findVisualSummariesByOwner(
      const std::vector<VisualMetadataSummaryRecord> &summaries,
      std::uint32_t ownerHandle) const {
    std::vector<const VisualMetadataSummaryRecord *> result;
    if (ownerHandle == 0)
      return result;
    for (const VisualMetadataSummaryRecord &record : summaries) {
      if (record.ownerHandle == ownerHandle)
        result.push_back(&record);
    }
    return result;
  }
  std::vector<const VisualMetadataSummaryRecord *> findVisualSummariesByLayout(
      const std::vector<VisualMetadataSummaryRecord> &summaries,
      std::uint32_t layoutHandle) const {
    std::vector<const VisualMetadataSummaryRecord *> result;
    if (layoutHandle == 0)
      return result;
    for (const VisualMetadataSummaryRecord &record : summaries) {
      if (record.layoutHandle == layoutHandle)
        result.push_back(&record);
    }
    return result;
  }
  VisualMetadataWriterBlockerCounts
  visualMetadataWriterBlockerCounts(DRW::Version version) const {
    VisualMetadataWriterBlockerCounts counts;
    const std::vector<VisualMetadataSummaryRecord> summaries =
        visualMetadataSummaries();
    counts.recordCount = summaries.size();
    for (const VisualMetadataSummaryRecord &summary : summaries) {
      if (summary.ownerHandle == 0 && summary.layoutHandle == 0)
        ++counts.missingOwnerOrLayout;
      if (summary.sourceType == VisualMetadataSource::VisualStyle) {
        const VisualMetadataReplayEligibility eligibility =
            visualMetadataReplayEligibility(summary.handle, version);
        if (eligibility.unsupportedNativeWriter)
          ++counts.unsupportedVisualStyleWriter;
      }
    }
    for (const ViewRecord &record : m_views)
      accumulateVisualReferenceBlockers(counts, record);
    for (const VportRecord &record : m_vports)
      accumulateVisualReferenceBlockers(counts, record);
    for (const RawObjectRecord &record : m_rawObjects) {
      if (!isVisualMetadataRawObject(record))
        continue;
      ++counts.rawPayloads;
      const ReplayBlocker blocker = rawReplayBlocker(record);
      if (blocker == ReplayBlocker::None) {
        ++counts.replayableRawPayloads;
        continue;
      }
      ++counts.suppressedRawPayloads;
      if (blocker == ReplayBlocker::Invalidated)
        ++counts.invalidatedRawPayload;
      else if (blocker == ReplayBlocker::Replaced)
        ++counts.replacedNativeUnavailablePayload;
    }
    return counts;
  }
  VisualMetadataReplayEligibility
  visualMetadataReplayEligibility(std::uint32_t handle,
                                  DRW::Version version) const {
    VisualMetadataReplayEligibility eligibility;
    eligibility.handle = handle;
    for (const VisualMetadataSummaryRecord &summary :
         visualMetadataSummaries()) {
      if (summary.handle != handle)
        continue;
      eligibility.sourceType = summary.sourceType;
      eligibility.hasSemanticRecord = true;
      eligibility.replayState = summary.replayState;
      eligibility.nativeWriterAvailable =
          visualMetadataNativeWriterAvailable(summary.sourceType, version);
      eligibility.unsupportedNativeWriter =
          summary.sourceType == VisualMetadataSource::VisualStyle &&
          !eligibility.nativeWriterAvailable;
      break;
    }
    for (const RawObjectRecord &record : m_rawObjects) {
      if (record.handle != handle || !isVisualMetadataRawObject(record))
        continue;
      eligibility.hasRawPayload = true;
      eligibility.rawBlocker = rawReplayBlocker(record);
      eligibility.rawReplayable = eligibility.rawBlocker == ReplayBlocker::None;
      if (eligibility.rawReplayable)
        eligibility.unsupportedNativeWriter = false;
      break;
    }
    return eligibility;
  }
  const LightRecord *findLightByHandle(std::uint32_t handle) const {
    if (handle == 0)
      return nullptr;
    for (const LightRecord &record : m_lights) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  std::vector<const LightRecord *>
  findLightsByParentHandle(std::uint32_t parentHandle) const {
    std::vector<const LightRecord *> result;
    if (parentHandle == 0)
      return result;
    for (const LightRecord &record : m_lights) {
      if (record.parentHandle == parentHandle)
        result.push_back(&record);
    }
    return result;
  }
  const SunRecord *findSunByHandle(std::uint32_t handle) const {
    for (const SunRecord &record : m_suns) {
      if (record.handle == handle)
        return &record;
    }
    return nullptr;
  }
  const SunRecord *findSunForViewName(const std::string &name) const {
    const ViewRecord *view = findViewByName(name);
    return view == nullptr ? nullptr : findSunByHandle(view->sunHandle);
  }
  const SunRecord *findSunForViewHandle(std::uint32_t handle) const {
    const ViewRecord *view = findViewByHandle(handle);
    return view == nullptr ? nullptr : findSunByHandle(view->sunHandle);
  }

  static ReplayBlocker rawReplayBlocker(const RawObjectRecord &record) {
    if (record.replayState == ReplayState::ReplayInvalidated)
      return ReplayBlocker::Invalidated;
    if (record.replayState == ReplayState::ReplayReplaced)
      return ReplayBlocker::Replaced;
    const std::uint32_t blockOwnerHandle =
        record.blockOwnerHandle != DRW::NoHandle ? record.blockOwnerHandle
                                                 : record.parentHandle;
    const bool replayableCustomEntity =
        record.isEntity && record.isCustomClass &&
        blockOwnerHandle != DRW::NoHandle &&
        (!record.recordName.empty() || !record.className.empty());
    if (record.isEntity && !isReplayableFixedModelerRawEntity(record) &&
        !isReplayableFixedEntityShellRawEntity(record) &&
        !isReplayableSurfaceRawEntity(record) && !replayableCustomEntity)
      return ReplayBlocker::EntityReplayUnsupported;
    if (record.rawBytes.empty())
      return ReplayBlocker::MissingRawBytes;
    // Keep malformed carriers out of the replay-eligible set at the
    // metadata boundary.  This is especially important for AC1024+,
    // where bodyBitSize describes only the trailing handle stream.
    if (record.objectSize != 0 &&
        static_cast<std::uint64_t>(record.objectSize) !=
            static_cast<std::uint64_t>(record.rawBytes.size())) {
      return ReplayBlocker::WriterRejected;
    }
    if (record.version > DRW::AC1021) {
      if (record.rawBytes.size() >
              std::numeric_limits<std::uint64_t>::max() / 8u ||
          static_cast<std::uint64_t>(record.bodyBitSize) >
              static_cast<std::uint64_t>(record.rawBytes.size()) * 8u) {
        return ReplayBlocker::WriterRejected;
      }
    }
    if (record.isCustomClass && record.recordName.empty() &&
        record.className.empty())
      return ReplayBlocker::MissingClassMetadata;
    return ReplayBlocker::None;
  }

  static bool isReplayableFixedModelerRawEntity(const RawObjectRecord &record) {
    return record.isEntity && !record.isCustomClass &&
           (record.objectType ==
                34 // VIEWPORT (paper-space; no typed RS entity)
            || record.objectType == 37 || record.objectType == 38 ||
            record.objectType == 39);
  }

  static bool
  isReplayableFixedEntityShellRawEntity(const RawObjectRecord &record) {
    return record.isEntity && !record.isCustomClass &&
           DRW_UnsupportedObject::isFixedEntityShellType(record.objectType);
  }

  static bool isReplayableSurfaceRawEntity(const RawObjectRecord &record) {
    if (!record.isEntity || !record.isCustomClass)
      return false;
    return record.recordName == "PLANESURFACE" ||
           record.recordName == "EXTRUDEDSURFACE" ||
           record.recordName == "REVOLVEDSURFACE" ||
           record.recordName == "SWEPTSURFACE" ||
           record.recordName == "LOFTEDSURFACE" ||
           record.recordName == "NURBSURFACE";
  }

  static RawObjectFamily
  rawObjectFamilyFromNames(const std::string &recordName,
                           const std::string &className) {
    if (associativeKindFromRecordName(recordName) != AssociativeKind::Unknown ||
        containsSubstring(className, "Assoc") ||
        containsSubstring(className, "PersSubent")) {
      return RawObjectFamily::Associative;
    }
    if (recordName == "ACAD_EVALUATION_GRAPH" ||
        containsSubstring(className, "EvalGraph") ||
        containsSubstring(className, "EvalExpr")) {
      return RawObjectFamily::EvaluationGraph;
    }
    if (containsSubstring(recordName, "OBJECTCONTEXTDATA") ||
        containsSubstring(className, "ObjectContextData")) {
      return RawObjectFamily::ObjectContext;
    }
    const bool isBlockRecord = containsSubstring(recordName, "BLOCK") ||
                               containsSubstring(className, "Block");
    const bool isDynamicBlockPart =
        containsSubstring(recordName, "PARAMETER") ||
        containsSubstring(recordName, "ACTION") ||
        containsSubstring(recordName, "GRIP") ||
        containsSubstring(className, "Parameter") ||
        containsSubstring(className, "Action") ||
        containsSubstring(className, "Grip");
    if (isBlockRecord && isDynamicBlockPart)
      return RawObjectFamily::DynamicBlock;
    return RawObjectFamily::Unknown;
  }

  static GraphReplayFamily
  graphReplayFamilyFromNames(const std::string &recordName,
                             const std::string &className) {
    if (recordName == "DIMASSOC" || recordName == "ACDBDIMASSOC" ||
        containsSubstring(className, "DimAssoc")) {
      return GraphReplayFamily::DimensionAssociation;
    }
    if (recordName == "ACAD_EVALUATION_GRAPH" ||
        containsSubstring(className, "EvalGraph") ||
        containsSubstring(className, "EvalExpr")) {
      return GraphReplayFamily::EvaluationGraph;
    }
    if (containsSubstring(recordName, "ACSH") ||
        containsSubstring(className, "AcSh")) {
      return GraphReplayFamily::AcShHistory;
    }
    if (associativeKindFromRecordName(recordName) != AssociativeKind::Unknown ||
        containsSubstring(className, "Assoc") ||
        containsSubstring(className, "PersSubent")) {
      return GraphReplayFamily::AcDbAssoc;
    }
    if (containsSubstring(recordName, "OBJECTCONTEXTDATA") ||
        containsSubstring(className, "ObjectContextData")) {
      return GraphReplayFamily::ObjectContext;
    }
    const bool isBlockRecord = containsSubstring(recordName, "BLOCK") ||
                               containsSubstring(className, "Block");
    const bool isDynamicBlockPart =
        containsSubstring(recordName, "PARAMETER") ||
        containsSubstring(recordName, "ACTION") ||
        containsSubstring(recordName, "GRIP") ||
        containsSubstring(className, "Parameter") ||
        containsSubstring(className, "Action") ||
        containsSubstring(className, "Grip");
    if (isBlockRecord && isDynamicBlockPart)
      return GraphReplayFamily::DynamicBlock;
    return GraphReplayFamily::Unknown;
  }

  static GraphReplayFamily
  graphReplayFamilyFromRawObject(const RawObjectRecord &record) {
    GraphReplayFamily family =
        graphReplayFamilyFromNames(record.recordName, record.className);
    if (family != GraphReplayFamily::Unknown)
      return family;
    switch (record.family) {
    case RawObjectFamily::Associative:
      return GraphReplayFamily::AcDbAssoc;
    case RawObjectFamily::EvaluationGraph:
      return GraphReplayFamily::EvaluationGraph;
    case RawObjectFamily::DynamicBlock:
      return GraphReplayFamily::DynamicBlock;
    case RawObjectFamily::ObjectContext:
      return GraphReplayFamily::ObjectContext;
    case RawObjectFamily::Unknown:
    default:
      return GraphReplayFamily::Unknown;
    }
  }

  static const char *rawObjectFamilyName(RawObjectFamily family) {
    switch (family) {
    case RawObjectFamily::Associative:
      return "associative";
    case RawObjectFamily::EvaluationGraph:
      return "evaluation graph";
    case RawObjectFamily::DynamicBlock:
      return "dynamic block";
    case RawObjectFamily::ObjectContext:
      return "object context";
    case RawObjectFamily::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *graphReplayFamilyName(GraphReplayFamily family) {
    switch (family) {
    case GraphReplayFamily::DimensionAssociation:
      return "DIMASSOC";
    case GraphReplayFamily::EvaluationGraph:
      return "ACAD_EVALUATION_GRAPH";
    case GraphReplayFamily::AcDbAssoc:
      return "ACDBASSOC";
    case GraphReplayFamily::DynamicBlock:
      return "dynamic block";
    case GraphReplayFamily::ObjectContext:
      return "object context";
    case GraphReplayFamily::AcShHistory:
      return "ACSH";
    case GraphReplayFamily::Unknown:
    default:
      return "unknown";
    }
  }

  static AdvancedEntityWriterFamily
  advancedEntityWriterFamilyFromNames(const std::string &recordName,
                                      const std::string &className) {
    if (containsSubstring(recordName, "MESH") ||
        containsSubstring(className, "Mesh") ||
        containsSubstring(className, "SubDMesh")) {
      return AdvancedEntityWriterFamily::Mesh;
    }
    if (recordName == "SHAPE" || className == "AcDbShape")
      return AdvancedEntityWriterFamily::Shape;
    if (recordName == "OLE2FRAME" || containsSubstring(className, "Ole2Frame"))
      return AdvancedEntityWriterFamily::Ole2Frame;
    if (recordName == "OLEFRAME" || className == "AcDbOleFrame")
      return AdvancedEntityWriterFamily::OleFrame;
    if (recordName == "WIPEOUT" || className == "AcDbWipeout")
      return AdvancedEntityWriterFamily::Wipeout;
    if (recordName == "PDFUNDERLAY" || recordName == "DGNUNDERLAY" ||
        recordName == "DWFUNDERLAY" ||
        containsSubstring(className, "Underlay") ||
        className == "AcDbPdfReference" || className == "AcDbDgnReference" ||
        className == "AcDbDwfReference") {
      return AdvancedEntityWriterFamily::Underlay;
    }
    if (recordName == "IMAGE" || className == "AcDbRasterImage")
      return AdvancedEntityWriterFamily::RasterImage;
    if (recordName == "MULTILEADER" || recordName == "MLEADER" ||
        className == "AcDbMLeader") {
      return AdvancedEntityWriterFamily::MLeader;
    }
    if (recordName == "ARC_DIMENSION" || className == "AcDbArcDimension")
      return AdvancedEntityWriterFamily::ArcDimension;
    return AdvancedEntityWriterFamily::Unknown;
  }

  static const char *
  advancedEntityWriterFamilyName(AdvancedEntityWriterFamily family) {
    switch (family) {
    case AdvancedEntityWriterFamily::Mesh:
      return "MESH";
    case AdvancedEntityWriterFamily::Shape:
      return "SHAPE";
    case AdvancedEntityWriterFamily::Ole2Frame:
      return "OLE2FRAME";
    case AdvancedEntityWriterFamily::OleFrame:
      return "OLEFRAME";
    case AdvancedEntityWriterFamily::RasterImage:
      return "IMAGE";
    case AdvancedEntityWriterFamily::Wipeout:
      return "WIPEOUT";
    case AdvancedEntityWriterFamily::Underlay:
      return "UNDERLAY";
    case AdvancedEntityWriterFamily::MLeader:
      return "MLEADER";
    case AdvancedEntityWriterFamily::ArcDimension:
      return "ARC_DIMENSION";
    case AdvancedEntityWriterFamily::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *advancedEntityWriterOdaCoverageName(
      AdvancedEntityWriterOdaCoverage coverage) {
    switch (coverage) {
    case AdvancedEntityWriterOdaCoverage::Complete:
      return "complete";
    case AdvancedEntityWriterOdaCoverage::Partial:
      return "partial";
    case AdvancedEntityWriterOdaCoverage::Absent:
    default:
      return "absent";
    }
  }

  static AssociativeKind
  associativeKindFromRecordName(const std::string &recordName) {
    if (recordName == "ACDBASSOCNETWORK")
      return AssociativeKind::Network;
    if (recordName == "ACDBASSOCACTION")
      return AssociativeKind::Action;
    if (recordName == "ACDBASSOCDEPENDENCY")
      return AssociativeKind::Dependency;
    if (recordName == "ACDBASSOCGEOMDEPENDENCY")
      return AssociativeKind::GeometryDependency;
    if (recordName == "ACDBASSOCPERSSUBENTMANAGER" ||
        recordName == "ACDBPERSSUBENTMANAGER") {
      return AssociativeKind::PersistentSubentityManager;
    }
    if (recordName == "ACDBASSOCALIGNEDDIMACTIONBODY")
      return AssociativeKind::AlignedDimensionActionBody;
    if (recordName == "ACDBASSOCVERTEXACTIONPARAM")
      return AssociativeKind::VertexActionParam;
    if (recordName == "ACDBASSOCOSNAPPOINTREFACTIONPARAM")
      return AssociativeKind::OsnapPointRefActionParam;
    return AssociativeKind::Unknown;
  }

  static const char *associativeKindName(AssociativeKind kind) {
    switch (kind) {
    case AssociativeKind::Network:
      return "ACDBASSOCNETWORK";
    case AssociativeKind::Action:
      return "ACDBASSOCACTION";
    case AssociativeKind::Dependency:
      return "ACDBASSOCDEPENDENCY";
    case AssociativeKind::GeometryDependency:
      return "ACDBASSOCGEOMDEPENDENCY";
    case AssociativeKind::PersistentSubentityManager:
      return "ACDBASSOCPERSSUBENTMANAGER";
    case AssociativeKind::AlignedDimensionActionBody:
      return "ACDBASSOCALIGNEDDIMACTIONBODY";
    case AssociativeKind::VertexActionParam:
      return "ACDBASSOCVERTEXACTIONPARAM";
    case AssociativeKind::OsnapPointRefActionParam:
      return "ACDBASSOCOSNAPPOINTREFACTIONPARAM";
    case AssociativeKind::Unknown:
    default:
      return "unknown";
    }
  }

  static const char *associativePrefixKindName(AssociativePrefixKind kind) {
    switch (kind) {
    case AssociativePrefixKind::AcDbAssocAction:
      return "AcDbAssocAction";
    case AssociativePrefixKind::AcDbAssocActionParam:
      return "AcDbAssocActionParam";
    case AssociativePrefixKind::AcDbAssocDependency:
      return "AcDbAssocDependency";
    case AssociativePrefixKind::AcDbAssocGeomDependency:
      return "AcDbAssocGeomDependency";
    case AssociativePrefixKind::AcDbAssocNetwork:
      return "AcDbAssocNetwork";
    case AssociativePrefixKind::AcDbAssocActionBody:
      return "AcDbAssocActionBody";
    case AssociativePrefixKind::AcDbEvalExpr:
      return "AcDbEvalExpr";
    case AssociativePrefixKind::AcDbShHistoryNode:
      return "AcDbShHistoryNode";
    case AssociativePrefixKind::AcShActionBody:
      return "AcShActionBody";
    case AssociativePrefixKind::AcDbAssocValueDependency:
      return "AcDbAssocValueDependency";
    case AssociativePrefixKind::AcDbAssocDependencyBody:
      return "AcDbAssocDependencyBody";
    case AssociativePrefixKind::AcDbAssoc2dConstraintGroup:
      return "AcDbAssoc2dConstraintGroup";
    case AssociativePrefixKind::AcDbAssocVariable:
      return "AcDbAssocVariable";
    }
    return "unknown";
  }

  static const char *
  associativePrefixParseStatusName(AssociativePrefixParseStatus status) {
    switch (status) {
    case AssociativePrefixParseStatus::Complete:
      return "complete";
    case AssociativePrefixParseStatus::Partial:
      return "partial";
    case AssociativePrefixParseStatus::Missing:
      return "missing";
    case AssociativePrefixParseStatus::UnsupportedVersion:
      return "unsupported version";
    case AssociativePrefixParseStatus::BoundedCountOverflow:
      return "bounded count overflow";
    }
    return "unknown";
  }

  static const char *replayBlockerName(ReplayBlocker blocker) {
    switch (blocker) {
    case ReplayBlocker::None:
      return "none";
    case ReplayBlocker::Invalidated:
      return "invalidated";
    case ReplayBlocker::Replaced:
      return "replaced";
    case ReplayBlocker::EntityReplayUnsupported:
      return "entity replay unsupported";
    case ReplayBlocker::MissingRawBytes:
      return "missing raw bytes";
    case ReplayBlocker::MissingClassMetadata:
      return "missing class metadata";
    case ReplayBlocker::WriterRejected:
      return "writer rejected";
    case ReplayBlocker::SemanticOnly:
      return "semantic-only metadata";
    case ReplayBlocker::VersionMismatch:
      return "source/target version mismatch";
    }
    return "unknown";
  }

  static size_t rawObjectFamilyCount(const RawObjectFamilyCounts &counts,
                                     RawObjectFamily family) {
    switch (family) {
    case RawObjectFamily::Associative:
      return counts.associative;
    case RawObjectFamily::EvaluationGraph:
      return counts.evaluationGraph;
    case RawObjectFamily::DynamicBlock:
      return counts.dynamicBlock;
    case RawObjectFamily::ObjectContext:
      return counts.objectContext;
    case RawObjectFamily::Unknown:
    default:
      return counts.unknown;
    }
  }

  static size_t graphReplayFamilyCount(const GraphReplayFamilyCounts &counts,
                                       GraphReplayFamily family) {
    switch (family) {
    case GraphReplayFamily::DimensionAssociation:
      return counts.dimensionAssociation;
    case GraphReplayFamily::EvaluationGraph:
      return counts.evaluationGraph;
    case GraphReplayFamily::AcDbAssoc:
      return counts.acDbAssoc;
    case GraphReplayFamily::DynamicBlock:
      return counts.dynamicBlock;
    case GraphReplayFamily::ObjectContext:
      return counts.objectContext;
    case GraphReplayFamily::AcShHistory:
      return counts.acShHistory;
    case GraphReplayFamily::Unknown:
    default:
      return counts.unknown;
    }
  }

  static size_t advancedEntityWriterFamilyCount(
      const AdvancedEntityWriterBlockerCounts &counts,
      AdvancedEntityWriterFamily family) {
    switch (family) {
    case AdvancedEntityWriterFamily::Mesh:
      return counts.mesh;
    case AdvancedEntityWriterFamily::Shape:
      return counts.shape;
    case AdvancedEntityWriterFamily::Ole2Frame:
      return counts.ole2Frame;
    case AdvancedEntityWriterFamily::OleFrame:
      return counts.oleFrame;
    case AdvancedEntityWriterFamily::RasterImage:
      return counts.rasterImage;
    case AdvancedEntityWriterFamily::Wipeout:
      return counts.wipeout;
    case AdvancedEntityWriterFamily::Underlay:
      return counts.underlay;
    case AdvancedEntityWriterFamily::MLeader:
      return counts.mleader;
    case AdvancedEntityWriterFamily::ArcDimension:
      return counts.arcDimension;
    case AdvancedEntityWriterFamily::Unknown:
    default:
      return counts.unknown;
    }
  }

  static size_t associativeShellKindCount(const AssociativeShellCounts &counts,
                                          AssociativeKind kind) {
    switch (kind) {
    case AssociativeKind::Network:
      return counts.network;
    case AssociativeKind::Action:
      return counts.action;
    case AssociativeKind::Dependency:
      return counts.dependency;
    case AssociativeKind::GeometryDependency:
      return counts.geometryDependency;
    case AssociativeKind::PersistentSubentityManager:
      return counts.persistentSubentityManager;
    case AssociativeKind::AlignedDimensionActionBody:
      return counts.alignedDimensionActionBody;
    case AssociativeKind::VertexActionParam:
      return counts.vertexActionParam;
    case AssociativeKind::OsnapPointRefActionParam:
      return counts.osnapPointRefActionParam;
    case AssociativeKind::Unknown:
    default:
      return counts.unknown;
    }
  }

  bool hasBlockedRawReplay() const {
    for (const RawObjectRecord &record : m_rawObjects) {
      if (rawReplayBlocker(record) != ReplayBlocker::None)
        return true;
    }
    return false;
  }

  size_t semanticOnlyRecordCount() const {
    return m_lights.size() + m_cameras.size() + m_tvDeviceProperties.size() +
           m_viewportEntityHeaders.size() + m_vxControls.size() +
           m_vxTableRecords.size() + m_suns.size() + m_modelerGeometry.size() +
           m_backgrounds.size() + m_materials.size() + m_renderSettings.size() +
           m_sunStudies.size() + m_motionPaths.size() + m_curvePaths.size() +
           m_pointPaths.size() + m_dbColors.size() + m_objectPtrs.size() +
           m_partialViewingIndexes.size() + m_dimensionAssociations.size() +
           m_evaluationGraphs.size() + m_sections.size() +
           m_sectionObjects.size() + m_tables.size() + m_cellStyleMaps.size() +
           m_associativeObjects.size() + m_acshObjects.size() +
           m_mleaderStyles.size() + m_detailViewStyles.size() +
           m_sectionViewStyles.size() + m_breakData.size() +
           m_breakPointRefs.size() + m_groups.size() + m_rasterImages.size() +
           m_imageDefinitions.size() + m_underlays.size() +
           m_underlayDefinitions.size() + m_pointCloudDefinitions.size() +
           m_navisworksModelDefinitions.size() + m_navisworksModels.size() +
           m_pointCloudColorMaps.size() + m_rasterVariables.size() +
           m_shapes.size() + m_ole2Frames.size() + m_oleFrames.size() +
           m_imageDefinitionReactors.size() + m_spatialFilters.size() +
           m_geoData.size() + m_tableGeometry.size() + m_placeholders.size();
  }

  bool hasReplayableAdvancedObjects() const {
    return hasReplayable(m_rawObjects) || hasReplayable(m_lights) ||
           hasReplayable(m_cameras) || hasReplayable(m_tvDeviceProperties) ||
           hasReplayable(m_viewportEntityHeaders) ||
           hasReplayable(m_vxControls) || hasReplayable(m_vxTableRecords) ||
           hasReplayable(m_suns) || hasReplayable(m_backgrounds) ||
           hasReplayable(m_materials) || hasReplayable(m_renderSettings) ||
           hasReplayable(m_sunStudies) || hasReplayable(m_motionPaths) ||
           hasReplayable(m_curvePaths) || hasReplayable(m_pointPaths) ||
           hasReplayable(m_objectPtrs) ||
           hasReplayable(m_partialViewingIndexes) ||
           hasReplayable(m_dbColors) ||
           hasReplayable(m_dimensionAssociations) ||
           hasReplayable(m_evaluationGraphs) || hasReplayable(m_sections) ||
           hasReplayable(m_sectionObjects) ||
           hasReplayable(m_modelerGeometry) || hasReplayable(m_tables) ||
           hasReplayable(m_cellStyleMaps) ||
           hasReplayable(m_associativeObjects) ||
           hasReplayable(m_acshObjects) || hasReplayable(m_mleaders) ||
           hasReplayable(m_mleaderStyles) ||
           hasReplayable(m_detailViewStyles) ||
           hasReplayable(m_sectionViewStyles) || hasReplayable(m_breakData) ||
           hasReplayable(m_breakPointRefs) || hasReplayable(m_groups) ||
           hasReplayable(m_rasterImages) || hasReplayable(m_imageDefinitions) ||
           hasReplayable(m_underlays) || hasReplayable(m_underlayDefinitions) ||
           hasReplayable(m_pointCloudDefinitions) ||
           hasReplayable(m_navisworksModelDefinitions) ||
           hasReplayable(m_navisworksModels) ||
           hasReplayable(m_pointCloudColorMaps) ||
           hasReplayable(m_rasterVariables) || hasReplayable(m_shapes) ||
           hasReplayable(m_ole2Frames) || hasReplayable(m_oleFrames) ||
           hasReplayable(m_imageDefinitionReactors) ||
           hasReplayable(m_spatialFilters) || hasReplayable(m_geoData) ||
           hasReplayable(m_tableGeometry) || hasReplayable(m_placeholders);
  }

  void invalidateByHandle(std::uint32_t handle) {
    invalidateMatching([handle](std::uint32_t recordHandle, std::uint32_t) {
      return recordHandle == handle;
    });
  }

  void invalidateByOwner(std::uint32_t ownerHandle) {
    invalidateMatching(
        [ownerHandle](std::uint32_t, std::uint32_t parentHandle) {
          return parentHandle == ownerHandle;
        });
  }

  void invalidateAssociativeGraphForHandle(std::uint32_t dependentHandle) {
    if (dependentHandle == 0)
      return;
    const std::vector<std::uint32_t> affectedHandles =
        findAssociativeClosureFrom(dependentHandle, 32u);
    for (std::uint32_t affectedHandle : affectedHandles) {
      invalidateAssociativeSemanticRecord(affectedHandle);
      invalidateRawAssociativeObject(affectedHandle);
      for (AssociativeEdgeRecord &edge : m_associativeEdges) {
        if (edge.sourceHandle == affectedHandle &&
            edge.replayState == ReplayState::ReplayAllowed) {
          edge.replayState = ReplayState::ReplayInvalidated;
        }
      }
    }
  }

  void invalidateTableGraphForHandle(std::uint32_t dependentHandle) {
    if (dependentHandle == 0)
      return;
    for (TableRecord &record : m_tables) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (tableRecordReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateRawTableObject(record.handle);
      }
    }
    for (CellStyleMapRecord &record : m_cellStyleMaps) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (cellStyleMapReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateRawTableObject(record.handle);
      }
    }
  }

  bool invalidateTableForFallbackEntity(unsigned long long entityId) {
    if (entityId == 0)
      return false;
    bool invalidated = false;
    for (TableFallbackEntityRecord &fallback : m_tableFallbackEntities) {
      if (fallback.entityId != entityId)
        continue;
      fallback.replayState = ReplayState::ReplayInvalidated;
      for (TableRecord &table : m_tables) {
        if (table.handle != fallback.tableHandle)
          continue;
        table.replayState = ReplayState::ReplayInvalidated;
        table.fallbackInvalidated = true;
        invalidateRawTableObject(table.handle);
        invalidated = true;
      }
    }
    return invalidated;
  }

  void invalidateMLeaderGraphForHandle(std::uint32_t dependentHandle) {
    if (dependentHandle == 0)
      return;
    for (MLeaderRecord &record : m_mleaders) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (mleaderRecordReferences(record, dependentHandle))
        record.replayState = ReplayState::ReplayInvalidated;
    }
    for (MLeaderStyleRecord &record : m_mleaderStyles) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (mleaderStyleRecordReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateRawMLeaderStyle(record.handle);
      }
    }
  }

  void invalidateVxGraphForHandle(std::uint32_t dependentHandle) {
    if (dependentHandle == 0)
      return;
    for (VxControlRecord &record : m_vxControls) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (!vxControlRecordReferences(record, dependentHandle))
        continue;
      record.replayState = ReplayState::ReplayInvalidated;
      invalidateRawVxControlObject(record.handle);
    }
    for (VxTableRecordRecord &record : m_vxTableRecords) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (!vxTableRecordReferences(record, dependentHandle))
        continue;
      record.replayState = ReplayState::ReplayInvalidated;
      invalidateRawVxTableRecordObject(record.handle);
    }
  }

  void invalidateViewGraphForHandle(std::uint32_t dependentHandle) {
    if (dependentHandle == 0)
      return;
    for (ViewRecord &record : m_views) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (viewRecordReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateDocumentMappingForSource(DocumentMappingSource::View,
                                           record.handle);
        invalidateRawVisualMetadataObject(record.handle);
      }
    }
    for (VportRecord &record : m_vports) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (vportRecordReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateDocumentMappingForSource(DocumentMappingSource::Vport,
                                           record.handle);
        invalidateRawVisualMetadataObject(record.handle);
      }
    }
    for (ViewportEntityHeaderRecord &record : m_viewportEntityHeaders) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (viewportEntityHeaderRecordReferences(record, dependentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
        invalidateRawVisualMetadataObject(record.handle);
      }
    }
  }

  void markMLeaderReplayReplacedForHandle(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (MLeaderRecord &record : m_mleaders) {
      if (record.handle == handle)
        record.replayState = ReplayState::ReplayReplaced;
    }
  }

  void markRawReplayReplacedForHandle(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.handle == handle)
        record.replayState = ReplayState::ReplayReplaced;
    }
  }

  void invalidateAllReplayable() {
    invalidateContainer(m_rawObjects);
    invalidateContainer(m_views);
    invalidateContainer(m_lights);
    invalidateContainer(m_cameras);
    invalidateContainer(m_lightLists);
    invalidateContainer(m_geoPositionMarkers);
    invalidateContainer(m_sectionObjects);
    invalidateContainer(m_tvDeviceProperties);
    invalidateContainer(m_viewportEntityHeaders);
    invalidateContainer(m_vxControls);
    invalidateContainer(m_vxTableRecords);
    invalidateContainer(m_suns);
    invalidateContainer(m_backgrounds);
    invalidateContainer(m_materials);
    invalidateContainer(m_renderSettings);
    invalidateContainer(m_sunStudies);
    invalidateContainer(m_motionPaths);
    invalidateContainer(m_curvePaths);
    invalidateContainer(m_pointPaths);
    invalidateContainer(m_objectPtrs);
    invalidateContainer(m_partialViewingIndexes);
    invalidateContainer(m_dbColors);
    invalidateContainer(m_dimensionAssociations);
    invalidateContainer(m_evaluationGraphs);
    invalidateContainer(m_sections);
    invalidateContainer(m_modelerGeometry);
    invalidateContainer(m_tables);
    invalidateContainer(m_cellStyleMaps);
    invalidateContainer(m_associativeObjects);
    invalidateContainer(m_acshObjects);
    invalidateContainer(m_mleaders);
    invalidateContainer(m_mleaderStyles);
    invalidateContainer(m_detailViewStyles);
    invalidateContainer(m_sectionViewStyles);
    invalidateContainer(m_breakData);
    invalidateContainer(m_breakPointRefs);
    invalidateContainer(m_groups);
    invalidateContainer(m_rasterImages);
    invalidateContainer(m_imageDefinitions);
    invalidateContainer(m_underlays);
    invalidateContainer(m_underlayDefinitions);
    invalidateContainer(m_pointCloudDefinitions);
    invalidateContainer(m_navisworksModelDefinitions);
    invalidateContainer(m_navisworksModels);
    invalidateContainer(m_pointCloudColorMaps);
    invalidateContainer(m_rasterVariables);
    invalidateContainer(m_shapes);
    invalidateContainer(m_ole2Frames);
    invalidateContainer(m_oleFrames);
    invalidateContainer(m_imageDefinitionReactors);
    invalidateContainer(m_spatialFilters);
    invalidateContainer(m_geoData);
    invalidateContainer(m_tableGeometry);
    invalidateContainer(m_placeholders);
  }

private:
  static void populateTableContentSummary(TableRecord &record,
                                          const DRW_TableContent &content) {
    record.fieldHandleCount = content.m_fieldHandles.size();
    record.fieldHandles = content.m_fieldHandles;
    record.mergedRangeCount = content.m_mergedRanges.size();
    collectTableSubrecordRangeSummary(record, content.m_subrecordRanges);
    record.columnWidths.reserve(content.m_columns.size());
    for (const DRW_TableColumn &column : content.m_columns)
      record.columnWidths.push_back(column.m_width);
    record.mergedRanges.reserve(content.m_mergedRanges.size());
    for (const DRW_TableMergedRange &range : content.m_mergedRanges) {
      record.mergedRanges.push_back({range.m_topRow, range.m_leftColumn,
                                     range.m_bottomRow, range.m_rightColumn});
    }
    record.rowHeights.reserve(content.m_rows.size());
    for (const DRW_TableRow &row : content.m_rows) {
      record.rowHeights.push_back(row.m_height);
      const int rowIndex = static_cast<int>(record.rowHeights.size() - 1u);
      record.cellCount += row.m_cells.size();
      int columnIndex = 0;
      for (const DRW_TableCell &cell : row.m_cells) {
        TableCellRecord cellRecord;
        cellRecord.row = rowIndex;
        cellRecord.column = columnIndex;
        cellRecord.flags = cell.m_flags;
        cellRecord.type = cell.m_type;
        cellRecord.styleId = cell.m_styleId;
        cellRecord.overrideFlags = cell.m_overrideFlags;
        cellRecord.valueHandle = cell.m_valueHandle;
        cellRecord.textStyleHandle = cell.m_textStyleHandle;
        cellRecord.textStyleOverrideHandle = cell.m_textStyleOverrideHandle;
        cellRecord.blockHandle = cell.m_blockHandle;
        cellRecord.geometryHandle = cell.m_geometryHandle;
        cellRecord.isMerged = cell.m_isMerged;
        cellRecord.autoFit = cell.m_autoFit;
        cellRecord.contentCount = cell.m_contents.size();
        cellRecord.attributeCount = cell.m_attributes.size();
        record.contentCount += cell.m_contents.size();
        record.attributeCount += cell.m_attributes.size();
        if (cell.m_styleId != 0)
          record.cellStyleIds.push_back(cell.m_styleId);
        if (cell.m_textStyleHandle != 0)
          record.textStyleHandles.push_back(cell.m_textStyleHandle);
        if (cell.m_textStyleOverrideHandle != 0)
          record.textStyleHandles.push_back(cell.m_textStyleOverrideHandle);
        if (cell.m_valueHandle != 0) {
          ++record.valueHandleCount;
          record.valueHandles.push_back(cell.m_valueHandle);
        }
        if (cell.m_blockHandle != 0) {
          ++record.blockHandleCount;
          record.blockHandles.push_back(cell.m_blockHandle);
        }
        if (cell.m_blockHandle != 0)
          record.hasBlockContent = true;
        if (cell.m_overrideFlags != 0)
          ++record.overrideCellCount;
        if (cell.m_geometryFlags != 0 || cell.m_geometryHandle != 0) {
          ++record.geometryCellCount;
          if (cell.m_geometryHandle != 0)
            record.geometryHandles.push_back(cell.m_geometryHandle);
        }
        for (const DRW_TableCellAttribute &attribute : cell.m_attributes) {
          if (attribute.m_attdefHandle != 0) {
            record.attributeHandles.push_back(attribute.m_attdefHandle);
            cellRecord.attributeHandles.push_back(attribute.m_attdefHandle);
          }
          if (!attribute.m_text.empty()) {
            record.attributeTexts.push_back(attribute.m_text);
            cellRecord.attributeTexts.push_back(attribute.m_text);
          }
        }
        cellRecord.attributeHandleCount = cellRecord.attributeHandles.size();
        for (const DRW_TableCellContent &cellContent : cell.m_contents) {
          if (!cellContent.m_text.empty()) {
            ++record.textContentCount;
            ++cellRecord.textContentCount;
            record.hasTextContent = true;
            record.cellTexts.push_back(cellContent.m_text);
            cellRecord.texts.push_back(cellContent.m_text);
          }
          if (cellContent.m_type == 2) {
            ++record.fieldContentCount;
            ++cellRecord.fieldContentCount;
            if (cellContent.m_handle != 0) {
              record.fieldHandles.push_back(cellContent.m_handle);
              cellRecord.contentHandles.push_back(cellContent.m_handle);
            }
          }
          if (cellContent.m_type == 4) {
            ++record.blockContentCount;
            ++cellRecord.blockContentCount;
            record.hasBlockContent = true;
            if (cellContent.m_handle != 0) {
              record.blockHandles.push_back(cellContent.m_handle);
              cellRecord.contentHandles.push_back(cellContent.m_handle);
            }
          }
          if (cellContent.m_type != 0 && cellContent.m_type != 1 &&
              cellContent.m_type != 2 && cellContent.m_type != 4) {
            ++record.unknownContentCount;
            ++cellRecord.unknownContentCount;
          }
        }
        record.cells.push_back(std::move(cellRecord));
        ++columnIndex;
      }
    }
    record.fieldHandleCount = record.fieldHandles.size();
    record.blockHandleCount = record.blockHandles.size();
    record.attributeHandleCount = record.attributeHandles.size();
    record.textStyleHandleCount = record.textStyleHandles.size();
  }

  static bool isTableStyleRecord(const TableRecord &record) {
    return record.tableStyleHandle == 0 && record.recordName != "ACAD_TABLE" &&
           record.recordName != "TABLECONTENT" && record.semanticParsed &&
           record.styleResolved;
  }

  static void
  collectTableStyleBorderHandle(TableRecord &record,
                                const DRW_TableStyleBorder &border) {
    if (border.m_lineTypeHandle != 0)
      record.lineTypeHandles.push_back(border.m_lineTypeHandle);
  }

  static void
  collectTableStyleBorderSummary(TableRecord &record,
                                 const DRW_TableStyleBorder &border) {
    if (border.m_visible != 0)
      ++record.m_tableVisibleBorderCount;
    if (border.m_color != 0)
      record.m_tableColors.push_back(border.m_color);
  }

  static void
  collectTableStyleContentSummary(TableRecord &record,
                                  const DRW_TableStyleContentFormat &format) {
    ++record.m_tableContentFormatCount;
    if (format.m_textHeight > 0.0)
      record.m_tableTextHeights.push_back(format.m_textHeight);
    if (format.m_cellAlignment != 0)
      record.m_tableAlignments.push_back(format.m_cellAlignment);
    if (format.m_contentColor != 0)
      record.m_tableColors.push_back(format.m_contentColor);
  }

  static void
  collectTableStyleCellHandles(TableRecord &record,
                               const DRW_TableStyleCellStyle &cellStyle) {
    if (cellStyle.m_contentFormat.m_textStyleHandle != 0)
      record.textStyleHandles.push_back(
          cellStyle.m_contentFormat.m_textStyleHandle);
    for (const DRW_TableStyleBorder &border : cellStyle.m_borders)
      collectTableStyleBorderHandle(record, border);
  }

  static void
  collectTableStyleCellSummary(TableRecord &record,
                               const DRW_TableStyleCellStyle &cellStyle) {
    if (cellStyle.m_id != 0)
      record.m_tableStyleIds.push_back(cellStyle.m_id);
    if (!cellStyle.m_name.empty())
      record.m_tableStyleNames.push_back(cellStyle.m_name);
    if (cellStyle.m_backgroundColor != 0)
      record.m_tableColors.push_back(cellStyle.m_backgroundColor);
    if (cellStyle.m_verticalMargin != 0.0 ||
        cellStyle.m_horizontalMargin != 0.0 ||
        cellStyle.m_bottomMargin != 0.0 || cellStyle.m_rightMargin != 0.0 ||
        cellStyle.m_marginHorizontalSpacing != 0.0 ||
        cellStyle.m_marginVerticalSpacing != 0.0) {
      ++record.m_tableMarginStyleCount;
    }
    collectTableStyleContentSummary(record, cellStyle.m_contentFormat);
    for (const DRW_TableStyleBorder &border : cellStyle.m_borders)
      collectTableStyleBorderSummary(record, border);
  }

  static void
  collectTableStyleRowHandles(TableRecord &record,
                              const DRW_TableStyleRowStyle &rowStyle) {
    if (rowStyle.m_textStyleHandle != 0)
      record.textStyleHandles.push_back(rowStyle.m_textStyleHandle);
    for (const DRW_TableStyleBorder &border : rowStyle.m_borders)
      collectTableStyleBorderHandle(record, border);
  }

  static void
  collectTableStyleRowSummary(TableRecord &record,
                              const DRW_TableStyleRowStyle &rowStyle) {
    if (rowStyle.m_textHeight > 0.0)
      record.m_tableTextHeights.push_back(rowStyle.m_textHeight);
    if (rowStyle.m_textAlignment != 0)
      record.m_tableAlignments.push_back(rowStyle.m_textAlignment);
    if (rowStyle.m_textColor != 0)
      record.m_tableColors.push_back(rowStyle.m_textColor);
    if (rowStyle.m_fillColor != 0)
      record.m_tableColors.push_back(rowStyle.m_fillColor);
    for (const DRW_TableStyleBorder &border : rowStyle.m_borders)
      collectTableStyleBorderSummary(record, border);
  }

  static void
  collectCellStyleMapSummary(CellStyleMapRecord &record,
                             const DRW_TableStyleCellStyle &cellStyle) {
    if (cellStyle.m_id != 0)
      record.m_styleIds.push_back(cellStyle.m_id);
    if (cellStyle.m_styleClass != 0)
      record.m_styleClasses.push_back(cellStyle.m_styleClass);
    if (!cellStyle.m_name.empty())
      record.m_styleNames.push_back(cellStyle.m_name);
    if (cellStyle.m_contentFormat.m_textStyleHandle != 0)
      record.m_textStyleHandles.push_back(
          cellStyle.m_contentFormat.m_textStyleHandle);
    if (cellStyle.m_contentFormat.m_textHeight > 0.0)
      record.m_textHeights.push_back(cellStyle.m_contentFormat.m_textHeight);
    if (cellStyle.m_contentFormat.m_cellAlignment != 0)
      record.m_alignments.push_back(cellStyle.m_contentFormat.m_cellAlignment);
    if (cellStyle.m_contentFormat.m_contentColor != 0)
      record.m_colors.push_back(cellStyle.m_contentFormat.m_contentColor);
    if (cellStyle.m_backgroundColor != 0)
      record.m_colors.push_back(cellStyle.m_backgroundColor);
    if (cellStyle.m_verticalMargin != 0.0 ||
        cellStyle.m_horizontalMargin != 0.0 ||
        cellStyle.m_bottomMargin != 0.0 || cellStyle.m_rightMargin != 0.0 ||
        cellStyle.m_marginHorizontalSpacing != 0.0 ||
        cellStyle.m_marginVerticalSpacing != 0.0) {
      ++record.m_marginStyleCount;
    }
    ++record.m_contentFormatCount;
    record.m_borderCount += cellStyle.m_borders.size();
    for (const DRW_TableStyleBorder &border : cellStyle.m_borders) {
      if (border.m_lineTypeHandle != 0)
        record.m_lineTypeHandles.push_back(border.m_lineTypeHandle);
      if (border.m_visible != 0)
        ++record.m_visibleBorderCount;
      if (border.m_color != 0)
        record.m_colors.push_back(border.m_color);
    }
  }

  static void collectTableSubrecordRangeSummary(
      TableRecord &record, const std::vector<DRW_DwgSubrecordRange> &ranges) {
    for (const DRW_DwgSubrecordRange &range : ranges) {
      ++record.m_unknownRangeCount;
      if (!range.m_parseComplete)
        ++record.m_incompleteRangeCount;
      if (rangeNameContains(range, "override"))
        ++record.m_overrideMaskCount;
      if (rangeNameContains(range, "break"))
        ++record.m_breakRangeCount;
      if (rangeNameContains(range, "geometry"))
        ++record.m_tableGeometryTailRangeCount;
    }
  }

  static void collectCellStyleMapSubrecordRangeSummary(
      CellStyleMapRecord &record,
      const std::vector<DRW_DwgSubrecordRange> &ranges) {
    record.m_unknownRangeCount += ranges.size();
    for (const DRW_DwgSubrecordRange &range : ranges) {
      if (!range.m_parseComplete)
        ++record.m_incompleteRangeCount;
    }
  }

  void populateTableNativeWriterEligibility(
      const TableRecord &record, DRW::Version version,
      TableNativeWriterEligibility &eligibility) const {
    eligibility.tableHandle = record.handle;
    eligibility.recordName = record.recordName;
    eligibility.writerVersion = version;
    eligibility.storageMode = tableContentStorageModeForVersion(version);

    if (eligibility.storageMode == TableContentStorageMode::Unsupported ||
        eligibility.storageMode == TableContentStorageMode::LegacyDirectTable) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::UnsupportedTableVersion);
    }
    if (version == DRW::AC1021) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::AmbiguousTableContentStorage);
    }
    if (!record.semanticParsed || record.rowCount <= 0 ||
        record.columnCount <= 0 || record.cellCount == 0) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::NoSemanticTableContent);
    }
    if (tableHasNonPositiveDimensions(record)) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::NonPositiveDimension);
    }
    if (record.parentHandle == 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::MissingOwnerHandle);
    }
    if (record.fallbackRendered &&
        findTableFallbackEntities(record.handle).empty()) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::MissingFallbackAttachment);
    }
    if (record.fallbackInvalidated) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::EditedFallback);
    }
    if (record.tableStyleHandle != 0 && !record.styleResolved) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::UnresolvedTableStyle);
    }
    if (tableHasUnresolvedCellStyleMap(record)) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::UnresolvedCellStyleMap);
    }
    if (record.m_unknownRangeCount != 0) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::UnknownSubrecordRange);
    }
    if (record.m_incompleteRangeCount != 0) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::IncompleteSubrecordRange);
    }
    if (record.m_overrideMaskCount != 0 || record.overrideCellCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::OverrideMask);
    }
    if (record.m_breakRangeCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::BreakData);
    }
    if (record.m_tableGeometryTailRangeCount != 0 ||
        record.geometryCellCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::GeometryTail);
    }
    if (record.mergedRangeCount != 0 || tableHasMergedCell(record)) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::MergedCell);
    }
    if (record.fieldContentCount != 0 || record.fieldHandleCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::FieldContent);
    }
    if (record.blockContentCount != 0 || record.blockHandleCount != 0 ||
        record.hasBlockContent) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::BlockContent);
    }
    if (record.attributeCount != 0 || record.attributeHandleCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::AttributeContent);
    }
    if (record.unknownContentCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::UnknownCellContent);
    }
    if (record.valueHandleCount != 0) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::IncompleteValuePayload);
    }
    if (record.fallbackRendered) {
      addTableNativeWriterBlocker(
          eligibility,
          TableNativeWriterBlocker::AnonymousBlockPolicyUnresolved);
    }
    if (record.textStyleHandleCount != 0 ||
        record.m_fallbackUnresolvedTextStyleCount != 0) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::UnresolvedTextStyle);
    }
    if (record.lineTypeHandleCount != 0) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::UnresolvedLineType);
    }
    if (record.replayState == ReplayState::ReplayInvalidated) {
      addTableNativeWriterBlocker(
          eligibility, TableNativeWriterBlocker::RawReplayInvalidated);
    }
    if (record.replayState == ReplayState::ReplayReplaced) {
      addTableNativeWriterBlocker(eligibility,
                                  TableNativeWriterBlocker::RawReplayReplaced);
    }
    eligibility.eligibleTextOnly = eligibility.blockers.empty();
  }

  static TableContentStorageMode
  tableContentStorageModeForVersion(DRW::Version version) {
    if (version == DRW::UNKNOWNV)
      return TableContentStorageMode::Unsupported;
    if (version < DRW::AC1021)
      return TableContentStorageMode::LegacyDirectTable;
    if (version == DRW::AC1021)
      return TableContentStorageMode::SeparateTableContent;
    return TableContentStorageMode::EmbeddedTableContent;
  }

  static void
  addTableNativeWriterBlocker(TableNativeWriterEligibility &eligibility,
                              TableNativeWriterBlocker blocker) {
    if (!eligibility.hasBlocker(blocker))
      eligibility.blockers.push_back(blocker);
  }

  static bool tableHasNonPositiveDimensions(const TableRecord &record) {
    if (record.columnWidths.empty() || record.rowHeights.empty())
      return true;
    for (double width : record.columnWidths) {
      if (width <= 0.0)
        return true;
    }
    for (double height : record.rowHeights) {
      if (height <= 0.0)
        return true;
    }
    return false;
  }

  static bool tableHasMergedCell(const TableRecord &record) {
    for (const TableCellRecord &cell : record.cells) {
      if (cell.isMerged)
        return true;
    }
    return false;
  }

  bool tableHasUnresolvedCellStyleMap(const TableRecord &record) const {
    for (int styleId : record.cellStyleIds) {
      if (styleId >= 1 && styleId <= 4)
        continue;
      if (findCellStylesById(styleId).empty() &&
          findTableStylesReferencingCellStyle(styleId).empty()) {
        return true;
      }
    }
    return false;
  }

  static void
  incrementTableStorageModeCount(TableNativeWriterBlockerCounts &counts,
                                 TableContentStorageMode storageMode) {
    switch (storageMode) {
    case TableContentStorageMode::LegacyDirectTable:
      ++counts.legacyDirectLayout;
      break;
    case TableContentStorageMode::SeparateTableContent:
      ++counts.separateTableContentLayout;
      break;
    case TableContentStorageMode::EmbeddedTableContent:
      ++counts.embeddedTableContentLayout;
      break;
    case TableContentStorageMode::Unsupported:
      ++counts.unsupportedLayout;
      break;
    }
  }

  static void
  incrementTableNativeWriterBlockerCount(TableNativeWriterBlockerCounts &counts,
                                         TableNativeWriterBlocker blocker) {
    switch (blocker) {
    case TableNativeWriterBlocker::NoSemanticTableContent:
      ++counts.noSemanticTableContent;
      break;
    case TableNativeWriterBlocker::MissingFallbackAttachment:
      ++counts.missingFallbackAttachment;
      break;
    case TableNativeWriterBlocker::EditedFallback:
      ++counts.editedFallback;
      break;
    case TableNativeWriterBlocker::UnresolvedTableStyle:
      ++counts.unresolvedTableStyle;
      break;
    case TableNativeWriterBlocker::UnresolvedCellStyleMap:
      ++counts.unresolvedCellStyleMap;
      break;
    case TableNativeWriterBlocker::UnknownSubrecordRange:
      ++counts.unknownSubrecordRange;
      break;
    case TableNativeWriterBlocker::IncompleteSubrecordRange:
      ++counts.incompleteSubrecordRange;
      break;
    case TableNativeWriterBlocker::OverrideMask:
      ++counts.overrideMask;
      break;
    case TableNativeWriterBlocker::BreakData:
      ++counts.breakData;
      break;
    case TableNativeWriterBlocker::GeometryTail:
      ++counts.geometryTail;
      break;
    case TableNativeWriterBlocker::MergedCell:
      ++counts.mergedCell;
      break;
    case TableNativeWriterBlocker::FieldContent:
      ++counts.fieldContent;
      break;
    case TableNativeWriterBlocker::BlockContent:
      ++counts.blockContent;
      break;
    case TableNativeWriterBlocker::AttributeContent:
      ++counts.attributeContent;
      break;
    case TableNativeWriterBlocker::UnknownCellContent:
      ++counts.unknownCellContent;
      break;
    case TableNativeWriterBlocker::IncompleteValuePayload:
      ++counts.incompleteValuePayload;
      break;
    case TableNativeWriterBlocker::MissingOwnerHandle:
      ++counts.missingOwnerHandle;
      break;
    case TableNativeWriterBlocker::UnsupportedTableVersion:
      ++counts.unsupportedTableVersion;
      break;
    case TableNativeWriterBlocker::AmbiguousTableContentStorage:
      ++counts.ambiguousTableContentStorage;
      break;
    case TableNativeWriterBlocker::AnonymousBlockPolicyUnresolved:
      ++counts.anonymousBlockPolicyUnresolved;
      break;
    case TableNativeWriterBlocker::UnresolvedTextStyle:
      ++counts.unresolvedTextStyle;
      break;
    case TableNativeWriterBlocker::UnresolvedLineType:
      ++counts.unresolvedLineType;
      break;
    case TableNativeWriterBlocker::RawReplayInvalidated:
      ++counts.rawReplayInvalidated;
      break;
    case TableNativeWriterBlocker::RawReplayReplaced:
      ++counts.rawReplayReplaced;
      break;
    case TableNativeWriterBlocker::NonPositiveDimension:
      ++counts.nonPositiveDimension;
      break;
    }
  }

  static bool rangeNameContains(const DRW_DwgSubrecordRange &range,
                                const char *needle) {
    return range.m_name.find(needle) != UTF8STRING::npos;
  }

  void resolveTableStyle(TableRecord &record) const {
    for (const TableRecord &style : m_tables) {
      if (resolveTableStyle(record, style))
        return;
    }
  }

  static bool resolveTableStyle(TableRecord &record, const TableRecord &style) {
    if (record.tableStyleHandle == 0 || record.handle == style.handle ||
        !isTableStyleRecord(style) || record.tableStyleHandle != style.handle) {
      return false;
    }
    record.styleResolved = true;
    return true;
  }

  static bool tableCellReferences(const TableCellRecord &cell,
                                  std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (cell.valueHandle == handle || cell.textStyleHandle == handle ||
        cell.textStyleOverrideHandle == handle || cell.blockHandle == handle ||
        cell.geometryHandle == handle) {
      return true;
    }
    for (std::uint32_t contentHandle : cell.contentHandles) {
      if (contentHandle == handle)
        return true;
    }
    for (std::uint32_t attributeHandle : cell.attributeHandles) {
      if (attributeHandle == handle)
        return true;
    }
    return false;
  }

  static bool tableRecordReferences(const TableRecord &record,
                                    std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.tableStyleHandle == handle)
      return true;
    if (record.m_tableUnknownHandle == handle)
      return true;
    for (std::uint32_t valueHandle : record.valueHandles) {
      if (valueHandle == handle)
        return true;
    }
    for (std::uint32_t blockHandle : record.blockHandles) {
      if (blockHandle == handle)
        return true;
    }
    for (std::uint32_t fieldHandle : record.fieldHandles) {
      if (fieldHandle == handle)
        return true;
    }
    for (std::uint32_t attributeHandle : record.attributeHandles) {
      if (attributeHandle == handle)
        return true;
    }
    for (std::uint32_t textStyleHandle : record.textStyleHandles) {
      if (textStyleHandle == handle)
        return true;
    }
    for (std::uint32_t lineTypeHandle : record.lineTypeHandles) {
      if (lineTypeHandle == handle)
        return true;
    }
    for (std::uint32_t geometryHandle : record.geometryHandles) {
      if (geometryHandle == handle)
        return true;
    }
    for (const TableCellRecord &cell : record.cells) {
      if (tableCellReferences(cell, handle))
        return true;
    }
    return false;
  }

  static bool cellStyleMapReferences(const CellStyleMapRecord &record,
                                     std::uint32_t handle) {
    if (handle == 0)
      return false;
    return containsValue(record.m_textStyleHandles, handle) ||
           containsValue(record.m_lineTypeHandles, handle);
  }

  template <typename T>
  static bool containsValue(const std::vector<T> &values, const T &value) {
    return std::find(values.begin(), values.end(), value) != values.end();
  }

  static bool mleaderRecordReferences(const MLeaderRecord &record,
                                      std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.styleHandle == handle || record.leaderLineTypeHandle == handle ||
        record.arrowHeadHandle == handle || record.textStyleHandle == handle ||
        record.blockHandle == handle ||
        record.effectiveLeaderLineTypeHandle == handle ||
        record.effectiveArrowHeadHandle == handle ||
        record.effectiveTextStyleHandle == handle ||
        record.effectiveBlockHandle == handle) {
      return true;
    }
    for (std::uint32_t arrowHandle : record.arrowHeadOverrideHandles) {
      if (arrowHandle == handle)
        return true;
    }
    for (std::uint32_t attributeHandle :
         record.blockAttributeDefinitionHandles) {
      if (attributeHandle == handle)
        return true;
    }
    return false;
  }

private:
  VisualMetadataSummaryRecord
  visualSummaryFromView(const ViewRecord &record) const {
    VisualMetadataSummaryRecord summary;
    summary.sourceType = VisualMetadataSource::View;
    summary.specCoverage = VisualMetadataSpecCoverage::OdaCovered;
    summary.displayName = record.name;
    summary.handle = record.handle;
    summary.ownerHandle = record.parentHandle;
    summary.referencedSunHandle = record.sunHandle;
    summary.referencedVisualStyleHandle = record.visualStyleHandle;
    summary.referencedBackgroundHandle = record.backgroundHandle;
    summary.referencedLiveSectionHandle = record.liveSectionHandle;
    summary.unresolvedReferenceCount =
        visualSummaryUnresolvedReferenceCount(summary);
    summary.replayState = record.replayState;
    return summary;
  }

  VisualMetadataSummaryRecord
  visualSummaryFromVport(const VportRecord &record) const {
    VisualMetadataSummaryRecord summary;
    summary.sourceType = VisualMetadataSource::Vport;
    summary.specCoverage = VisualMetadataSpecCoverage::OdaCovered;
    summary.displayName = record.name;
    summary.handle = record.handle;
    summary.ownerHandle = record.parentHandle;
    summary.referencedSunHandle = record.sunHandle;
    summary.referencedVisualStyleHandle = record.visualStyleHandle;
    summary.referencedBackgroundHandle = record.backgroundHandle;
    summary.unresolvedReferenceCount =
        visualSummaryUnresolvedReferenceCount(summary);
    summary.replayState = record.replayState;
    return summary;
  }

  static VisualMetadataSummaryRecord
  visualSummaryFromVisualStyle(const VisualStyleRecord &record) {
    VisualMetadataSummaryRecord summary;
    summary.sourceType = VisualMetadataSource::VisualStyle;
    summary.specCoverage = record.bodyDecoded
                               ? VisualMetadataSpecCoverage::OdaCovered
                               : VisualMetadataSpecCoverage::RawOnly;
    summary.displayName =
        !record.name.empty() ? record.name : record.description;
    summary.handle = record.handle;
    summary.ownerHandle = record.parentHandle;
    summary.lightOrSunType = record.type;
    summary.replayState = record.replayState;
    return summary;
  }

  static VisualMetadataSummaryRecord
  visualSummaryFromLight(const LightRecord &record) {
    VisualMetadataSummaryRecord summary;
    summary.sourceType = VisualMetadataSource::Light;
    summary.specCoverage = VisualMetadataSpecCoverage::CrossReferenceSourced;
    summary.displayName = record.name;
    summary.handle = record.handle;
    summary.ownerHandle = record.parentHandle;
    summary.lightOrSunType = record.type;
    summary.lightOrSunEnabled = record.status;
    summary.intensity = record.intensity;
    summary.color = record.color;
    summary.replayState = record.replayState;
    return summary;
  }

  static VisualMetadataSummaryRecord
  visualSummaryFromSun(const SunRecord &record) {
    VisualMetadataSummaryRecord summary;
    summary.sourceType = VisualMetadataSource::Sun;
    summary.specCoverage = VisualMetadataSpecCoverage::CrossReferenceSourced;
    summary.displayName = "SUN";
    summary.handle = record.handle;
    summary.ownerHandle = record.parentHandle;
    summary.lightOrSunEnabled = record.isOn;
    summary.intensity = record.intensity;
    summary.color = record.color;
    summary.julianDay = record.julianDay;
    summary.milliseconds = record.milliseconds;
    summary.daylightSavings = record.isDaylightSavings;
    summary.replayState = record.replayState;
    return summary;
  }

  size_t visualSummaryUnresolvedReferenceCount(
      const VisualMetadataSummaryRecord &record) const {
    size_t count = 0;
    if (record.referencedSunHandle != 0 &&
        findSunByHandle(record.referencedSunHandle) == nullptr) {
      ++count;
    }
    if (record.referencedVisualStyleHandle != 0 &&
        findVisualStyleByHandle(record.referencedVisualStyleHandle) ==
            nullptr) {
      ++count;
    }
    if (record.referencedBackgroundHandle != 0)
      ++count;
    if (record.referencedLiveSectionHandle != 0)
      ++count;
    return count;
  }

  static void
  incrementVisualMetadataSourceCount(VisualMetadataSummaryCounts &counts,
                                     VisualMetadataSource source) {
    switch (source) {
    case VisualMetadataSource::View:
      ++counts.view;
      break;
    case VisualMetadataSource::Vport:
      ++counts.vport;
      break;
    case VisualMetadataSource::VisualStyle:
      ++counts.visualStyle;
      break;
    case VisualMetadataSource::Light:
      ++counts.light;
      break;
    case VisualMetadataSource::Sun:
      ++counts.sun;
      break;
    }
  }

  static void incrementVisualMetadataSpecCoverageCount(
      VisualMetadataSummaryCounts &counts,
      VisualMetadataSpecCoverage coverage) {
    switch (coverage) {
    case VisualMetadataSpecCoverage::OdaCovered:
      ++counts.odaCovered;
      break;
    case VisualMetadataSpecCoverage::CrossReferenceSourced:
      ++counts.crossReferenceSourced;
      break;
    case VisualMetadataSpecCoverage::RawOnly:
      ++counts.rawOnly;
      break;
    }
  }

  void
  accumulateVisualReferenceBlockers(VisualMetadataWriterBlockerCounts &counts,
                                    const ViewRecord &record) const {
    if (record.namedUcsHandle != 0 &&
        findUcsByHandle(record.namedUcsHandle) == nullptr) {
      ++counts.unresolvedUcs;
    }
    if (record.baseUcsHandle != 0 &&
        findUcsByHandle(record.baseUcsHandle) == nullptr) {
      ++counts.unresolvedBaseUcs;
    }
    if (record.visualStyleHandle != 0 &&
        findVisualStyleByHandle(record.visualStyleHandle) == nullptr) {
      ++counts.unresolvedVisualStyle;
    }
    if (record.sunHandle != 0 && findSunByHandle(record.sunHandle) == nullptr)
      ++counts.unresolvedSun;
    if (record.backgroundHandle != 0)
      ++counts.unresolvedBackground;
    if (record.liveSectionHandle != 0)
      ++counts.unresolvedLiveSection;
  }

  void
  accumulateVisualReferenceBlockers(VisualMetadataWriterBlockerCounts &counts,
                                    const VportRecord &record) const {
    if (record.namedUcsHandle != 0 &&
        findUcsByHandle(record.namedUcsHandle) == nullptr) {
      ++counts.unresolvedUcs;
    }
    if (record.baseUcsHandle != 0 &&
        findUcsByHandle(record.baseUcsHandle) == nullptr) {
      ++counts.unresolvedBaseUcs;
    }
    if (record.visualStyleHandle != 0 &&
        findVisualStyleByHandle(record.visualStyleHandle) == nullptr) {
      ++counts.unresolvedVisualStyle;
    }
    if (record.sunHandle != 0 && findSunByHandle(record.sunHandle) == nullptr)
      ++counts.unresolvedSun;
    if (record.backgroundHandle != 0)
      ++counts.unresolvedBackground;
  }

  static bool
  visualMetadataNativeWriterAvailable(VisualMetadataSource sourceType,
                                      DRW::Version version) {
    if (version == DRW::UNKNOWNV)
      return false;
    switch (sourceType) {
    case VisualMetadataSource::Light:
      return version >= DRW::AC1024;
    case VisualMetadataSource::Sun:
      return version >= DRW::AC1021;
    case VisualMetadataSource::View:
    case VisualMetadataSource::Vport:
      return false;
    case VisualMetadataSource::VisualStyle:
      return version >= DRW::AC1015;
    default:
      return false;
    }
  }

  DocumentMappingRecord documentMappingFromView(const ViewRecord &record,
                                                int documentItemIndex) const {
    DocumentMappingRecord mapping;
    mapping.sourceHandle = record.handle;
    mapping.handle = record.handle;
    mapping.sourceType = DocumentMappingSource::View;
    mapping.sourceName = record.name;
    mapping.documentItemName = record.name;
    mapping.documentItemIndex = documentItemIndex;
    mapping.ownerHandle = record.parentHandle;
    mapping.parentHandle = record.parentHandle;
    mapping.associatedUcsHandle = record.hasUcs ? record.namedUcsHandle : 0;
    mapping.baseUcsHandle = record.baseUcsHandle;
    mapping.namedUcsHandle = record.namedUcsHandle;
    mapping.backgroundHandle = record.backgroundHandle;
    mapping.visualStyleHandle = record.visualStyleHandle;
    mapping.sunHandle = record.sunHandle;
    mapping.liveSectionHandle = record.liveSectionHandle;
    mapping.unresolvedReferenceCount =
        documentMappingUnresolvedReferenceCount(mapping);
    mapping.replayState = record.replayState;
    return mapping;
  }

  DocumentMappingRecord documentMappingFromUcs(const UcsRecord &record,
                                               int documentItemIndex) const {
    DocumentMappingRecord mapping;
    mapping.sourceHandle = record.handle;
    mapping.handle = record.handle;
    mapping.sourceType = DocumentMappingSource::Ucs;
    mapping.sourceName = record.name;
    mapping.documentItemName = record.name;
    mapping.documentItemIndex = documentItemIndex;
    mapping.ownerHandle = record.parentHandle;
    mapping.parentHandle = record.parentHandle;
    mapping.unresolvedReferenceCount =
        documentMappingUnresolvedReferenceCount(mapping);
    mapping.replayState = record.replayState;
    return mapping;
  }

  DocumentMappingRecord documentMappingFromVport(const VportRecord &record,
                                                 int documentItemIndex) const {
    DocumentMappingRecord mapping;
    mapping.sourceHandle = record.handle;
    mapping.handle = record.handle;
    mapping.sourceType = DocumentMappingSource::Vport;
    mapping.sourceName = record.name;
    mapping.documentItemName = record.name;
    mapping.documentItemIndex = documentItemIndex;
    mapping.ownerHandle = record.parentHandle;
    mapping.parentHandle = record.parentHandle;
    mapping.baseUcsHandle = record.baseUcsHandle;
    mapping.namedUcsHandle = record.namedUcsHandle;
    mapping.backgroundHandle = record.backgroundHandle;
    mapping.visualStyleHandle = record.visualStyleHandle;
    mapping.sunHandle = record.sunHandle;
    mapping.unresolvedReferenceCount =
        documentMappingUnresolvedReferenceCount(mapping);
    mapping.replayState = record.replayState;
    return mapping;
  }

  void upsertDocumentMapping(DocumentMappingRecord mapping) {
    for (DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceHandle != 0 &&
          record.sourceHandle == mapping.sourceHandle) {
        if (mapping.documentItemIndex < 0) {
          mapping.documentItemIndex = record.documentItemIndex;
          if (mapping.documentItemName.empty())
            mapping.documentItemName = record.documentItemName;
        }
        record = std::move(mapping);
        return;
      }
    }
    m_documentMappings.push_back(std::move(mapping));
  }

  void mapDocumentItem(DocumentMappingSource sourceType, std::uint32_t handle,
                       const std::string &name, int documentItemIndex) {
    for (DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceType != sourceType)
        continue;
      if ((handle != 0 && record.sourceHandle == handle) ||
          (!name.empty() && record.sourceName == name)) {
        record.documentItemName = name;
        record.documentItemIndex = documentItemIndex;
        record.unresolvedReferenceCount =
            documentMappingUnresolvedReferenceCount(record);
        return;
      }
    }
    DocumentMappingRecord mapping;
    mapping.sourceHandle = handle;
    mapping.handle = handle;
    mapping.sourceType = sourceType;
    mapping.sourceName = name;
    mapping.documentItemName = name;
    mapping.documentItemIndex = documentItemIndex;
    mapping.unresolvedReferenceCount =
        documentMappingUnresolvedReferenceCount(mapping);
    m_documentMappings.push_back(std::move(mapping));
  }

  void refreshDocumentMappingUnresolvedReferenceCounts() {
    for (DocumentMappingRecord &record : m_documentMappings) {
      record.unresolvedReferenceCount =
          documentMappingUnresolvedReferenceCount(record);
    }
  }

  void invalidateDocumentMappingForSource(DocumentMappingSource sourceType,
                                          std::uint32_t handle) {
    if (handle == 0)
      return;
    for (DocumentMappingRecord &record : m_documentMappings) {
      if (record.sourceType == sourceType && record.sourceHandle == handle &&
          record.replayState == ReplayState::ReplayAllowed) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
  }

  size_t documentMappingUnresolvedReferenceCount(
      const DocumentMappingRecord &record) const {
    size_t count = 0;
    std::vector<std::uint32_t> unresolvedHandles;
    appendUnresolvedUcsReference(unresolvedHandles, record.associatedUcsHandle);
    appendUnresolvedUcsReference(unresolvedHandles, record.baseUcsHandle);
    appendUnresolvedUcsReference(unresolvedHandles, record.namedUcsHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles, record.plotViewHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles, record.backgroundHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles,
                                    record.visualStyleHandle);
    appendUnresolvedSunReference(unresolvedHandles, record.sunHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles,
                                    record.liveSectionHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles,
                                    record.viewportHeaderHandle);
    appendUnresolvedOpaqueReference(unresolvedHandles,
                                    record.layoutBlockRecordHandle);
    for (std::uint32_t handle : unresolvedHandles) {
      if (handle != 0 && !containsValue(unresolvedHandles, handle, count))
        ++count;
    }
    return count;
  }

  void
  appendUnresolvedUcsReference(std::vector<std::uint32_t> &unresolvedHandles,
                               std::uint32_t handle) const {
    if (handle != 0 && findUcsByHandle(handle) == nullptr)
      unresolvedHandles.push_back(handle);
  }

  void
  appendUnresolvedSunReference(std::vector<std::uint32_t> &unresolvedHandles,
                               std::uint32_t handle) const {
    if (handle != 0 && findSunByHandle(handle) == nullptr)
      unresolvedHandles.push_back(handle);
  }

  static void
  appendUnresolvedOpaqueReference(std::vector<std::uint32_t> &unresolvedHandles,
                                  std::uint32_t handle) {
    if (handle != 0)
      unresolvedHandles.push_back(handle);
  }

  static bool containsValue(const std::vector<std::uint32_t> &values,
                            std::uint32_t value, size_t limit) {
    for (size_t i = 0; i < limit && i < values.size(); ++i) {
      if (values[i] == value)
        return true;
    }
    return false;
  }

  static bool viewRecordReferences(const ViewRecord &record,
                                   std::uint32_t handle) {
    if (handle == 0)
      return false;
    return record.namedUcsHandle == handle || record.baseUcsHandle == handle ||
           record.backgroundHandle == handle ||
           record.visualStyleHandle == handle || record.sunHandle == handle ||
           record.liveSectionHandle == handle;
  }

  static bool vportRecordReferences(const VportRecord &record,
                                    std::uint32_t handle) {
    if (handle == 0)
      return false;
    return record.namedUcsHandle == handle || record.baseUcsHandle == handle ||
           record.backgroundHandle == handle ||
           record.visualStyleHandle == handle || record.sunHandle == handle;
  }

  static bool
  viewportEntityHeaderRecordReferences(const ViewportEntityHeaderRecord &record,
                                       std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.parentHandle == handle || record.xrefBlockHandle == handle ||
        record.viewportEntityHandle == handle ||
        record.previousViewportEntityHeaderHandle == handle ||
        record.xDictHandle == handle) {
      return true;
    }
    return std::find(record.reactorHandles.cbegin(),
                     record.reactorHandles.cend(),
                     handle) != record.reactorHandles.cend();
  }

  static bool vxControlRecordReferences(const VxControlRecord &record,
                                        std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.parentHandle == handle || record.xDictHandle == handle)
      return true;
    if (std::find(record.reactorHandles.cbegin(), record.reactorHandles.cend(),
                  handle) != record.reactorHandles.cend()) {
      return true;
    }
    return std::find(record.recordHandles.cbegin(), record.recordHandles.cend(),
                     handle) != record.recordHandles.cend();
  }

  static bool vxTableRecordReferences(const VxTableRecordRecord &record,
                                      std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.parentHandle == handle || record.xDictHandle == handle)
      return true;
    return std::find(record.reactorHandles.cbegin(),
                     record.reactorHandles.cend(),
                     handle) != record.reactorHandles.cend();
  }

  static bool mleaderStyleRecordReferences(const MLeaderStyleRecord &record,
                                           std::uint32_t handle) {
    if (handle == 0)
      return false;
    return record.leaderLineTypeHandle == handle ||
           record.arrowHeadBlockHandle == handle ||
           record.textStyleHandle == handle || record.blockHandle == handle;
  }

  template <typename Container>
  static bool hasReplayable(const Container &container) {
    for (const auto &record : container) {
      if (record.replayState == ReplayState::ReplayAllowed)
        return true;
    }
    return false;
  }

  template <typename Container>
  static void invalidateContainer(Container &container) {
    for (auto &record : container) {
      if (record.replayState == ReplayState::ReplayAllowed)
        record.replayState = ReplayState::ReplayInvalidated;
    }
  }

  static bool associativeRecordReferences(const AssociativeRecord &record,
                                          std::uint32_t handle) {
    if (handle == 0)
      return false;
    if (record.owningNetworkHandle == handle ||
        record.actionBodyHandle == handle ||
        record.dependencyHandle == handle ||
        record.readDependencyHandle == handle ||
        record.writeDependencyHandle == handle ||
        record.rNodeHandle == handle || record.dNodeHandle == handle) {
      return true;
    }
    for (const DRW_AssociativeHandleRef &ref : record.dependencyRefs) {
      if (ref.m_handle == handle)
        return true;
    }
    for (const DRW_AssociativeHandleRef &ref : record.actionRefs) {
      if (ref.m_handle == handle)
        return true;
    }
    for (std::uint32_t refHandle : record.ownedParamHandles) {
      if (refHandle == handle)
        return true;
    }
    for (std::uint32_t refHandle : record.ownedActionHandles) {
      if (refHandle == handle)
        return true;
    }
    for (std::uint32_t refHandle : record.persistentSubentityHandles) {
      if (refHandle == handle)
        return true;
    }
    return false;
  }

  static bool isAssociativeRawObject(const RawObjectRecord &record) {
    return record.family == RawObjectFamily::Associative ||
           associativeKindFromRecordName(record.recordName) !=
               AssociativeKind::Unknown ||
           containsSubstring(record.className, "Assoc") ||
           containsSubstring(record.className, "PersSubent") ||
           containsSubstring(record.recordName, "ACSH") ||
           containsSubstring(record.className, "AcSh");
  }

  void invalidateRawAssociativeObject(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (record.handle == handle && isAssociativeRawObject(record))
        record.replayState = ReplayState::ReplayInvalidated;
    }
  }

  static bool isMLeaderStyleRawObject(const RawObjectRecord &record) {
    return record.recordName == "MLEADERSTYLE" ||
           record.recordName == "ACDB_MLEADERSTYLE" ||
           record.className == "AcDbMLeaderStyle";
  }

  static bool isVisualMetadataRawObject(const RawObjectRecord &record) {
    return record.recordName == "VIEW" || record.recordName == "VPORT" ||
           record.recordName == "UCS" || record.recordName == "VISUALSTYLE" ||
           record.recordName == "SUN" || record.recordName == "LIGHT" ||
           record.recordName == "CAMERA" ||
           record.recordName == "TVDEVICEPROPERTIES" ||
           record.className == "AcDbViewTableRecord" ||
           record.className == "AcDbViewportTableRecord" ||
           record.className == "AcDbUCSTableRecord" ||
           record.className == "AcDbVisualStyle" ||
           record.className == "AcDbSun" || record.className == "AcDbLight" ||
           record.className == "AcDbCamera" ||
           record.className == "AcDbTvDeviceProperties" ||
           record.objectType == DRW_ViewportEntityHeader::kDwgType;
  }

  static bool isTableRawObject(const RawObjectRecord &record) {
    return record.recordName == "ACAD_TABLE" ||
           record.recordName == "TABLECONTENT" ||
           record.recordName == "TABLESTYLE" ||
           record.recordName == "CELLSTYLEMAP" ||
           record.className == "AcDbTable" ||
           record.className == "AcDbTableContent" ||
           record.className == "AcDbTableStyle" ||
           record.className == "AcDbCellStyleMap";
  }

  void invalidateRawTableObject(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (record.handle == handle && isTableRawObject(record))
        record.replayState = ReplayState::ReplayInvalidated;
    }
  }

  void invalidateRawVisualMetadataObject(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (record.handle == handle && isVisualMetadataRawObject(record))
        record.replayState = ReplayState::ReplayInvalidated;
    }
  }

  static bool isVxControlRawObject(const RawObjectRecord &record) {
    return record.objectType == DRW_VxControl::kDwgClassNum ||
           record.recordName == "VXCONTROL" ||
           record.recordName == "VX_CONTROL" ||
           record.className == "AcDbVxControl";
  }

  static bool isVxTableRecordRawObject(const RawObjectRecord &record) {
    return record.objectType == DRW_VxTableRecord::kDwgClassNum ||
           record.recordName == "VXTABLERECORD" ||
           record.recordName == "VX_TABLE_RECORD" ||
           record.className == "AcDbVxTableRecord";
  }

  void invalidateRawVxControlObject(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState == ReplayState::ReplayAllowed &&
          record.handle == handle && isVxControlRawObject(record)) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
  }

  void invalidateRawVxTableRecordObject(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState == ReplayState::ReplayAllowed &&
          record.handle == handle && isVxTableRecordRawObject(record)) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
  }

  void invalidateRawMLeaderStyle(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (RawObjectRecord &record : m_rawObjects) {
      if (record.replayState != ReplayState::ReplayAllowed)
        continue;
      if (record.handle == handle && isMLeaderStyleRawObject(record))
        record.replayState = ReplayState::ReplayInvalidated;
    }
  }

  void resolveMLeaderStyle(MLeaderRecord &record) const {
    for (const MLeaderStyleRecord &style : m_mleaderStyles) {
      if (resolveMLeaderStyle(record, style))
        return;
    }
  }

  // MLEADERSTYLE names are dictionary keys, not fields in the DWG object
  // body. Resolve them after either side arrives because OBJECTS traversal
  // order is not a name-resolution contract.
  void resolveDictionaryMLeaderStyleNames() {
    std::map<std::uint32_t, std::string> nameByHandle;
    for (const DictionaryRecord &dictionary : m_dictionaries) {
      for (const DictionaryEntryRecord &entry : dictionary.entries) {
        if (!entry.name.empty())
          nameByHandle.emplace(entry.handle, entry.name);
      }
    }
    if (nameByHandle.empty())
      return;

    for (MLeaderStyleRecord &style : m_mleaderStyles) {
      if (!style.name.empty())
        continue;
      const auto it = nameByHandle.find(style.handle);
      if (it != nameByHandle.end())
        style.name = it->second;
    }
  }

  static bool resolveMLeaderStyle(MLeaderRecord &record,
                                  const MLeaderStyleRecord &style) {
    if (style.handle == 0 || style.handle != record.styleHandle)
      return false;
    record.styleResolved = true;
    if (record.effectiveContentType == 0)
      record.effectiveContentType = style.contentType;
    if (record.effectiveLeaderType == 0)
      record.effectiveLeaderType = style.leaderType;
    if (record.effectiveLeaderLineTypeHandle == 0)
      record.effectiveLeaderLineTypeHandle = style.leaderLineTypeHandle;
    if (record.effectiveArrowHeadHandle == 0)
      record.effectiveArrowHeadHandle = style.arrowHeadBlockHandle;
    if (record.effectiveTextStyleHandle == 0)
      record.effectiveTextStyleHandle = style.textStyleHandle;
    if (record.effectiveBlockHandle == 0)
      record.effectiveBlockHandle = style.blockHandle;
    return true;
  }

  static bool containsSubstring(const std::string &value, const char *needle) {
    return needle != nullptr && needle[0] != '\0' &&
           value.find(needle) != std::string::npos;
  }

  static AssociativePrefixKind
  associativePrefixKindFromDrw(DRW_AssociativePrefixStatus::Kind kind) {
    switch (kind) {
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocAction:
      return AssociativePrefixKind::AcDbAssocAction;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocActionParam:
      return AssociativePrefixKind::AcDbAssocActionParam;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocDependency:
      return AssociativePrefixKind::AcDbAssocDependency;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocGeomDependency:
      return AssociativePrefixKind::AcDbAssocGeomDependency;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocNetwork:
      return AssociativePrefixKind::AcDbAssocNetwork;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocActionBody:
      return AssociativePrefixKind::AcDbAssocActionBody;
    case DRW_AssociativePrefixStatus::Kind::AcDbEvalExpr:
      return AssociativePrefixKind::AcDbEvalExpr;
    case DRW_AssociativePrefixStatus::Kind::AcDbShHistoryNode:
      return AssociativePrefixKind::AcDbShHistoryNode;
    case DRW_AssociativePrefixStatus::Kind::AcShActionBody:
      return AssociativePrefixKind::AcShActionBody;
#ifdef LIBDXFRW_HAS_EXTENDED_ASSOCIATIVE_PREFIX_KINDS
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocValueDependency:
      return AssociativePrefixKind::AcDbAssocValueDependency;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocDependencyBody:
      return AssociativePrefixKind::AcDbAssocDependencyBody;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssoc2dConstraintGroup:
      return AssociativePrefixKind::AcDbAssoc2dConstraintGroup;
    case DRW_AssociativePrefixStatus::Kind::AcDbAssocVariable:
      return AssociativePrefixKind::AcDbAssocVariable;
#endif
    }
    return AssociativePrefixKind::AcDbAssocAction;
  }

  static AssociativePrefixParseStatus associativePrefixStatusFromDrw(
      DRW_AssociativePrefixStatus::ParseStatus status) {
    switch (status) {
    case DRW_AssociativePrefixStatus::ParseStatus::Complete:
      return AssociativePrefixParseStatus::Complete;
    case DRW_AssociativePrefixStatus::ParseStatus::Partial:
      return AssociativePrefixParseStatus::Partial;
    case DRW_AssociativePrefixStatus::ParseStatus::Missing:
      return AssociativePrefixParseStatus::Missing;
    case DRW_AssociativePrefixStatus::ParseStatus::UnsupportedVersion:
      return AssociativePrefixParseStatus::UnsupportedVersion;
    case DRW_AssociativePrefixStatus::ParseStatus::BoundedCountOverflow:
      return AssociativePrefixParseStatus::BoundedCountOverflow;
    }
    return AssociativePrefixParseStatus::Missing;
  }

  static AssociativePrefixStatusRecord
  makeAssociativePrefixStatus(const DRW_AssociativePrefixStatus &source) {
    AssociativePrefixStatusRecord record;
    record.kind = associativePrefixKindFromDrw(source.m_kind);
    record.status = associativePrefixStatusFromDrw(source.m_status);
    record.startBit = source.m_startBit;
    record.bitSize = source.m_bitSize;
    record.classVersion = source.m_classVersion;
    record.decodedHandleCount = source.m_decodedHandleCount;
    record.decodedValueCount = source.m_decodedValueCount;
    record.decodedCountValue = source.m_decodedCountValue;
    record.sourceAssumption = source.m_sourceAssumption;
    return record;
  }

  static bool containsHandle(const std::vector<std::uint32_t> &handles,
                             std::uint32_t handle) {
    return std::find(handles.begin(), handles.end(), handle) != handles.end();
  }

  void appendAssociativeEdges(const AssociativeRecord &record) {
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::UnknownHandleReference,
                       record.owningNetworkHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::ActionBody, record.actionBodyHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    for (const DRW_AssociativeHandleRef &ref : record.dependencyRefs) {
      addAssociativeEdge(record.handle, record.recordName, record.kind,
                         AssociativeEdgeKind::DependsOn, ref.m_handle,
                         AssociativeEdgeConfidence::ExplicitHandle);
    }
    for (const DRW_AssociativeHandleRef &ref : record.actionRefs) {
      addAssociativeEdge(record.handle, record.recordName, record.kind,
                         AssociativeEdgeKind::OwnsAction, ref.m_handle,
                         AssociativeEdgeConfidence::ExplicitHandle);
    }
    for (std::uint32_t handle : record.ownedParamHandles) {
      addAssociativeEdge(record.handle, record.recordName, record.kind,
                         AssociativeEdgeKind::OwnsParameter, handle,
                         AssociativeEdgeConfidence::ExplicitHandle);
    }
    for (std::uint32_t handle : record.ownedActionHandles) {
      addAssociativeEdge(record.handle, record.recordName, record.kind,
                         AssociativeEdgeKind::OwnsAction, handle,
                         AssociativeEdgeConfidence::ExplicitHandle);
    }
    for (std::uint32_t handle : record.persistentSubentityHandles) {
      addAssociativeEdge(record.handle, record.recordName, record.kind,
                         AssociativeEdgeKind::UnknownHandleReference, handle,
                         AssociativeEdgeConfidence::ExplicitHandle);
    }
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::DependsOn, record.dependencyHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::ReadDependency,
                       record.readDependencyHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::WriteDependency,
                       record.writeDependencyHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::EvaluationExpression,
                       record.rNodeHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
    addAssociativeEdge(record.handle, record.recordName, record.kind,
                       AssociativeEdgeKind::EvaluationExpression,
                       record.dNodeHandle,
                       AssociativeEdgeConfidence::ExplicitHandle);
  }

  void appendAssociativeEdges(const AcShRecord &record) {
    addAssociativeEdge(record.handle, record.recordName,
                       AssociativeKind::Unknown,
                       AssociativeEdgeKind::HistoryNode, record.ownerHandle,
                       AssociativeEdgeConfidence::InferredFromClassLayout);
  }

  void addAssociativeEdge(std::uint32_t sourceHandle,
                          const std::string &sourceRecordName,
                          AssociativeKind sourceKind,
                          AssociativeEdgeKind edgeKind,
                          std::uint32_t targetHandle,
                          AssociativeEdgeConfidence confidence) {
    if (sourceHandle == 0 || targetHandle == 0)
      return;
    for (const AssociativeEdgeRecord &edge : m_associativeEdges) {
      if (edge.sourceHandle == sourceHandle &&
          edge.targetHandle == targetHandle && edge.edgeKind == edgeKind) {
        return;
      }
    }
    AssociativeEdgeRecord edge;
    edge.sourceHandle = sourceHandle;
    edge.targetHandle = targetHandle;
    edge.sourceRecordName = sourceRecordName;
    edge.sourceKind = sourceKind;
    edge.edgeKind = edgeKind;
    edge.confidence = confidence;
    m_associativeEdges.push_back(std::move(edge));
  }

  void invalidateAssociativeSemanticRecord(std::uint32_t handle) {
    if (handle == 0)
      return;
    for (AssociativeRecord &record : m_associativeObjects) {
      if (record.handle == handle &&
          record.replayState == ReplayState::ReplayAllowed) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
    for (AcShRecord &record : m_acshObjects) {
      if (record.handle == handle &&
          record.replayState == ReplayState::ReplayAllowed) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
  }

  static void incrementAssociativeEdgeKindCount(AssociativeEdgeCounts &counts,
                                                AssociativeEdgeKind kind) {
    switch (kind) {
    case AssociativeEdgeKind::OwnsAction:
      ++counts.ownsAction;
      return;
    case AssociativeEdgeKind::OwnsParameter:
      ++counts.ownsParameter;
      return;
    case AssociativeEdgeKind::DependsOn:
      ++counts.dependsOn;
      return;
    case AssociativeEdgeKind::ReadDependency:
      ++counts.readDependency;
      return;
    case AssociativeEdgeKind::WriteDependency:
      ++counts.writeDependency;
      return;
    case AssociativeEdgeKind::ActionBody:
      ++counts.actionBody;
      return;
    case AssociativeEdgeKind::EvaluationExpression:
      ++counts.evaluationExpression;
      return;
    case AssociativeEdgeKind::HistoryNode:
      ++counts.historyNode;
      return;
    case AssociativeEdgeKind::GeometryReference:
      ++counts.geometryReference;
      return;
    case AssociativeEdgeKind::UnknownHandleReference:
    default:
      ++counts.unknownHandleReference;
      return;
    }
  }

  static void incrementAssociativeEdgeConfidenceCount(
      AssociativeEdgeCounts &counts, AssociativeEdgeConfidence confidence) {
    switch (confidence) {
    case AssociativeEdgeConfidence::ExplicitHandle:
      ++counts.explicitHandle;
      return;
    case AssociativeEdgeConfidence::InferredFromClassLayout:
      ++counts.inferredFromClassLayout;
      return;
    case AssociativeEdgeConfidence::Unknown:
    default:
      return;
    }
  }

  static void incrementAssociativePrefixCounts(
      AssociativePrefixCounts &counts,
      const AssociativePrefixStatusRecord &prefix) {
    ++counts.prefixCount;
    counts.decodedHandleCount += prefix.decodedHandleCount;
    counts.decodedValueCount += prefix.decodedValueCount;
    switch (prefix.kind) {
    case AssociativePrefixKind::AcDbAssocAction:
      ++counts.assocAction;
      break;
    case AssociativePrefixKind::AcDbAssocActionParam:
      ++counts.assocActionParam;
      break;
    case AssociativePrefixKind::AcDbAssocDependency:
      ++counts.assocDependency;
      break;
    case AssociativePrefixKind::AcDbAssocGeomDependency:
      ++counts.assocGeomDependency;
      break;
    case AssociativePrefixKind::AcDbAssocNetwork:
      ++counts.assocNetwork;
      break;
    case AssociativePrefixKind::AcDbAssocActionBody:
      ++counts.assocActionBody;
      break;
    case AssociativePrefixKind::AcDbEvalExpr:
      ++counts.evalExpr;
      break;
    case AssociativePrefixKind::AcDbShHistoryNode:
      ++counts.shHistoryNode;
      break;
    case AssociativePrefixKind::AcShActionBody:
      ++counts.shActionBody;
      break;
    case AssociativePrefixKind::AcDbAssocValueDependency:
      ++counts.assocValueDependency;
      break;
    case AssociativePrefixKind::AcDbAssocDependencyBody:
      ++counts.assocDependencyBody;
      break;
    case AssociativePrefixKind::AcDbAssoc2dConstraintGroup:
      ++counts.assoc2dConstraintGroup;
      break;
    case AssociativePrefixKind::AcDbAssocVariable:
      ++counts.assocVariable;
      break;
    }
    switch (prefix.status) {
    case AssociativePrefixParseStatus::Complete:
      ++counts.complete;
      break;
    case AssociativePrefixParseStatus::Partial:
      ++counts.partial;
      break;
    case AssociativePrefixParseStatus::Missing:
      ++counts.missing;
      break;
    case AssociativePrefixParseStatus::UnsupportedVersion:
      ++counts.unsupportedVersion;
      break;
    case AssociativePrefixParseStatus::BoundedCountOverflow:
      ++counts.boundedCountOverflow;
      break;
    }
  }

  static void
  incrementModelerPayloadRangeKindCount(ModelerPayloadCounts &counts,
                                        ModelerPayloadRangeKind kind) {
    switch (kind) {
    case ModelerPayloadRangeKind::Sat:
      ++counts.satRanges;
      return;
    case ModelerPayloadRangeKind::Sab:
      ++counts.sabRanges;
      return;
    case ModelerPayloadRangeKind::History:
      ++counts.historyRanges;
      return;
    case ModelerPayloadRangeKind::Wire:
      ++counts.wireRanges;
      return;
    case ModelerPayloadRangeKind::Silhouette:
      ++counts.silhouetteRanges;
      return;
    case ModelerPayloadRangeKind::HandleStream:
      ++counts.handleStreamRanges;
      return;
    case ModelerPayloadRangeKind::UnknownTail:
    default:
      ++counts.unknownTailRanges;
      return;
    }
  }

  static void incrementModelerPayloadRangeConsistencyCount(
      ModelerPayloadCounts &counts,
      ModelerPayloadRangeConsistency consistency) {
    switch (consistency) {
    case ModelerPayloadRangeConsistency::Exact:
      ++counts.exactRanges;
      return;
    case ModelerPayloadRangeConsistency::Truncated:
      ++counts.truncatedRanges;
      return;
    case ModelerPayloadRangeConsistency::Overrun:
      ++counts.overrunRanges;
      return;
    case ModelerPayloadRangeConsistency::Unknown:
    default:
      return;
    }
  }

  static void incrementRawObjectFamilyCount(RawObjectFamilyCounts &counts,
                                            RawObjectFamily family) {
    switch (family) {
    case RawObjectFamily::Associative:
      ++counts.associative;
      return;
    case RawObjectFamily::EvaluationGraph:
      ++counts.evaluationGraph;
      return;
    case RawObjectFamily::DynamicBlock:
      ++counts.dynamicBlock;
      return;
    case RawObjectFamily::ObjectContext:
      ++counts.objectContext;
      return;
    case RawObjectFamily::Unknown:
    default:
      ++counts.unknown;
      return;
    }
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromRawObject(const RawObjectRecord &rawRecord,
                                             DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = advancedEntityWriterFamilyFromNames(rawRecord.recordName,
                                                        rawRecord.className);
    record.odaCoverage = advancedEntityWriterOdaCoverage(record.family);
    record.handle = rawRecord.handle;
    record.recordName = rawRecord.recordName;
    record.className = rawRecord.className;
    record.nativeWriterAvailable =
        advancedEntityNativeWriterAvailable(record.family, version);
    record.rawReplayAvailable =
        rawReplayBlocker(rawRecord) == ReplayBlocker::None;
    record.fallbackAvailable = advancedEntityFallbackAvailable(record.family);
    record.editedFallbackInvalidated =
        rawRecord.replayState == ReplayState::ReplayInvalidated ||
        rawRecord.replayState == ReplayState::ReplayReplaced ||
        rawRecord.isEntity;
    record.missingRequiredMetadata = rawRecord.isCustomClass &&
                                     rawRecord.recordName.empty() &&
                                     rawRecord.className.empty();
    record.missingPayloadBytes = rawRecord.rawBytes.empty();
    record.unsupportedAdvancedContent =
        record.family != AdvancedEntityWriterFamily::Unknown &&
        !record.nativeWriterAvailable && !record.rawReplayAvailable;
    return record;
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromMLeader(const MLeaderRecord &mleader,
                                           DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = AdvancedEntityWriterFamily::MLeader;
    record.odaCoverage = AdvancedEntityWriterOdaCoverage::Complete;
    record.handle = mleader.handle;
    record.recordName = "MULTILEADER";
    record.className = "AcDbMLeader";
    record.nativeWriterAvailable =
        advancedEntityNativeWriterAvailable(record.family, version);
    record.fallbackAvailable = true;
    record.editedFallbackInvalidated =
        mleader.replayState != ReplayState::ReplayAllowed;
    record.missingRequiredMetadata =
        (mleader.styleHandle != 0 && !mleader.styleResolved) ||
        (mleader.effectiveContentType == 2 && !mleader.hasTextContent) ||
        mleader.rootCount == 0 || mleader.leaderLineCount == 0;
    record.unsupportedAdvancedContent = mleader.effectiveContentType == 1 ||
                                        mleader.effectiveContentType == 3 ||
                                        mleader.hasBlockContent ||
                                        mleader.overrideFlags != 0;
    return record;
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromMesh(const MeshRecord &mesh,
                                        DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = AdvancedEntityWriterFamily::Mesh;
    record.odaCoverage = AdvancedEntityWriterOdaCoverage::Partial;
    record.handle = mesh.handle;
    record.recordName =
        mesh.recordName.empty() ? std::string("MESH") : mesh.recordName;
    record.className = mesh.isSubDMesh ? "AcDbSubDMesh" : "AcDbPolyline";
    record.nativeWriterAvailable =
        advancedEntityNativeWriterAvailable(record.family, version);
    record.fallbackAvailable = mesh.fallbackPreviewGenerated;
    record.editedFallbackInvalidated =
        mesh.fallbackInvalidated ||
        mesh.replayState != ReplayState::ReplayAllowed;
    record.missingRequiredMetadata =
        mesh.parentHandle == 0 || meshHasMalformedCounts(mesh);
    record.unsupportedAdvancedContent =
        mesh.isSubDMesh || mesh.subdivisionLevel > 0 || mesh.edgeCount > 0 ||
        mesh.creaseCount > 0 ||
        mesh.rawRangeStatus != MeshRawRangeStatus::Complete;
    return record;
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromShape(const ShapeRecord &shape,
                                         DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = AdvancedEntityWriterFamily::Shape;
    record.odaCoverage = AdvancedEntityWriterOdaCoverage::Complete;
    record.handle = shape.handle;
    record.recordName = "SHAPE";
    record.className = "AcDbShape";
    // Only parsed SHAPE records can use the typed writer. An unsupported raw
    // SHAPE carrier still has no native conversion contract.
    record.nativeWriterAvailable = version >= DRW::AC1015 && version <= DRW::AC1032;
    record.rawReplayAvailable = false;
    record.fallbackAvailable = false;
    record.editedFallbackInvalidated =
        shape.replayState != ReplayState::ReplayAllowed;
    record.missingRequiredMetadata =
        shape.shapeFileHandle == 0 || shape.shapeIndex == 0;
    record.missingPayloadBytes = false;
    record.unsupportedAdvancedContent = !record.nativeWriterAvailable;
    return record;
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromOle2Frame(const Ole2FrameRecord &ole2Frame,
                                             DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = AdvancedEntityWriterFamily::Ole2Frame;
    record.odaCoverage = AdvancedEntityWriterOdaCoverage::Complete;
    record.handle = ole2Frame.handle;
    record.recordName = "OLE2FRAME";
    record.className = "AcDbOle2Frame";
    record.nativeWriterAvailable =
        advancedEntityNativeWriterAvailable(record.family, version);
    record.rawReplayAvailable = false;
    record.fallbackAvailable = ole2Frame.previewFrameAvailable;
    record.editedFallbackInvalidated =
        ole2Frame.previewFrameInvalidated ||
        ole2Frame.replayState != ReplayState::ReplayAllowed;
    record.missingRequiredMetadata = !ole2Frame.payloadPresent ||
                                     ole2Frame.payloadTruncated ||
                                     ole2Frame.payloadTooLarge;
    record.missingPayloadBytes = ole2Frame.rawByteCount == 0;
    record.unsupportedAdvancedContent = !record.nativeWriterAvailable;
    return record;
  }

  static AdvancedEntityWriterReadiness
  advancedEntityWriterReadinessFromOleFrame(const OleFrameRecord &oleFrame,
                                            DRW::Version version) {
    AdvancedEntityWriterReadiness record;
    record.family = AdvancedEntityWriterFamily::OleFrame;
    record.odaCoverage = AdvancedEntityWriterOdaCoverage::Complete;
    record.handle = oleFrame.handle;
    record.recordName = "OLEFRAME";
    record.className = "AcDbOleFrame";
    record.nativeWriterAvailable =
        advancedEntityNativeWriterAvailable(record.family, version);
    record.rawReplayAvailable = false;
    record.fallbackAvailable = false;
    record.editedFallbackInvalidated =
        oleFrame.replayState != ReplayState::ReplayAllowed;
    record.missingRequiredMetadata = !oleFrame.payloadPresent ||
                                     oleFrame.payloadTruncated ||
                                     oleFrame.payloadTooLarge;
    record.missingPayloadBytes = oleFrame.rawByteCount == 0;
    record.unsupportedAdvancedContent = !record.nativeWriterAvailable;
    return record;
  }

  static bool
  advancedEntityNativeWriterAvailable(AdvancedEntityWriterFamily family,
                                      DRW::Version version) {
    if (version == DRW::UNKNOWNV)
      return false;
    switch (family) {
    case AdvancedEntityWriterFamily::MLeader:
      return version >= DRW::AC1024;
    default:
      return false;
    }
  }

  static bool
  advancedEntityFallbackAvailable(AdvancedEntityWriterFamily family) {
    switch (family) {
    case AdvancedEntityWriterFamily::Mesh:
    case AdvancedEntityWriterFamily::RasterImage:
    case AdvancedEntityWriterFamily::Wipeout:
    case AdvancedEntityWriterFamily::Underlay:
    case AdvancedEntityWriterFamily::MLeader:
      return true;
    default:
      return false;
    }
  }

  static AdvancedEntityWriterOdaCoverage
  advancedEntityWriterOdaCoverage(AdvancedEntityWriterFamily family) {
    switch (family) {
    case AdvancedEntityWriterFamily::Shape:
    case AdvancedEntityWriterFamily::Ole2Frame:
    case AdvancedEntityWriterFamily::OleFrame:
    case AdvancedEntityWriterFamily::RasterImage:
    case AdvancedEntityWriterFamily::Wipeout:
    case AdvancedEntityWriterFamily::MLeader:
      return AdvancedEntityWriterOdaCoverage::Complete;
    case AdvancedEntityWriterFamily::Mesh:
    case AdvancedEntityWriterFamily::Underlay:
    case AdvancedEntityWriterFamily::ArcDimension:
      return AdvancedEntityWriterOdaCoverage::Partial;
    case AdvancedEntityWriterFamily::Unknown:
    default:
      return AdvancedEntityWriterOdaCoverage::Absent;
    }
  }

  static void incrementAdvancedEntityWriterFamilyCount(
      AdvancedEntityWriterBlockerCounts &counts,
      AdvancedEntityWriterFamily family) {
    switch (family) {
    case AdvancedEntityWriterFamily::Mesh:
      ++counts.mesh;
      return;
    case AdvancedEntityWriterFamily::Shape:
      ++counts.shape;
      return;
    case AdvancedEntityWriterFamily::Ole2Frame:
      ++counts.ole2Frame;
      return;
    case AdvancedEntityWriterFamily::OleFrame:
      ++counts.oleFrame;
      return;
    case AdvancedEntityWriterFamily::RasterImage:
      ++counts.rasterImage;
      return;
    case AdvancedEntityWriterFamily::Wipeout:
      ++counts.wipeout;
      return;
    case AdvancedEntityWriterFamily::Underlay:
      ++counts.underlay;
      return;
    case AdvancedEntityWriterFamily::MLeader:
      ++counts.mleader;
      return;
    case AdvancedEntityWriterFamily::ArcDimension:
      ++counts.arcDimension;
      return;
    case AdvancedEntityWriterFamily::Unknown:
    default:
      ++counts.unknown;
      return;
    }
  }

  static void incrementAdvancedEntityWriterCoverageCount(
      AdvancedEntityWriterBlockerCounts &counts,
      AdvancedEntityWriterOdaCoverage coverage) {
    switch (coverage) {
    case AdvancedEntityWriterOdaCoverage::Complete:
      ++counts.odaComplete;
      return;
    case AdvancedEntityWriterOdaCoverage::Partial:
      ++counts.odaPartial;
      return;
    case AdvancedEntityWriterOdaCoverage::Absent:
    default:
      ++counts.odaAbsent;
      return;
    }
  }

  static void incrementGraphReplayFamilyCount(GraphReplayFamilyCounts &counts,
                                              GraphReplayFamily family) {
    switch (family) {
    case GraphReplayFamily::DimensionAssociation:
      ++counts.dimensionAssociation;
      return;
    case GraphReplayFamily::EvaluationGraph:
      ++counts.evaluationGraph;
      return;
    case GraphReplayFamily::AcDbAssoc:
      ++counts.acDbAssoc;
      return;
    case GraphReplayFamily::DynamicBlock:
      ++counts.dynamicBlock;
      return;
    case GraphReplayFamily::ObjectContext:
      ++counts.objectContext;
      return;
    case GraphReplayFamily::AcShHistory:
      ++counts.acShHistory;
      return;
    case GraphReplayFamily::Unknown:
    default:
      ++counts.unknown;
      return;
    }
  }

  static void incrementGraphReplayBlockerCounts(GraphReplayPolicyCounts &counts,
                                                ReplayBlocker blocker) {
    switch (blocker) {
    case ReplayBlocker::Invalidated:
      ++counts.invalidated;
      ++counts.cyclePathInvalidated;
      return;
    case ReplayBlocker::Replaced:
      ++counts.replaced;
      ++counts.nativeReplacement;
      return;
    case ReplayBlocker::EntityReplayUnsupported:
      ++counts.entityReplayUnsupported;
      ++counts.editedEntity;
      return;
    case ReplayBlocker::MissingRawBytes:
      ++counts.missingRawBytes;
      ++counts.missingTarget;
      return;
    case ReplayBlocker::MissingClassMetadata:
      ++counts.missingClassMetadata;
      ++counts.unsupportedEvaluator;
      return;
    case ReplayBlocker::WriterRejected:
    case ReplayBlocker::SemanticOnly:
    case ReplayBlocker::None:
    default:
      return;
    }
  }

  bool hasRawGraphObjectForHandle(std::uint32_t handle,
                                  GraphReplayFamily family) const {
    if (handle == 0)
      return false;
    for (const RawObjectRecord &record : m_rawObjects) {
      if (record.handle == handle &&
          graphReplayFamilyFromRawObject(record) == family) {
        return true;
      }
    }
    return false;
  }

  static MeshRawRangeStatus meshRawRangeStatus(int vertexCount, int faceCount,
                                               size_t preservedVertexCount) {
    if (preservedVertexCount == 0)
      return MeshRawRangeStatus::Missing;
    if (vertexCount <= 0 || faceCount <= 0)
      return MeshRawRangeStatus::Incomplete;
    const size_t expectedVertexCount =
        static_cast<size_t>(vertexCount) * static_cast<size_t>(faceCount);
    return preservedVertexCount == expectedVertexCount
               ? MeshRawRangeStatus::Complete
               : MeshRawRangeStatus::Incomplete;
  }

  static bool meshHasMalformedCounts(const MeshRecord &record) {
    if (record.vertexCount <= 0 || record.faceCount <= 0)
      return true;
    const size_t expectedVertexCount = static_cast<size_t>(record.vertexCount) *
                                       static_cast<size_t>(record.faceCount);
    return record.preservedVertexCount != 0 &&
           record.preservedVertexCount != expectedVertexCount;
  }

  static std::uint32_t parseHexHandle(const std::string &text) {
    if (text.empty())
      return 0;
    try {
      return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
    } catch (...) {
      return 0;
    }
  }

  static ExternalReferencePathDiagnostic
  externalReferencePathDiagnostic(const std::string &path) {
    ExternalReferencePathDiagnostic diagnostic;
    diagnostic.path = path;
    if (path.empty()) {
      diagnostic.status = ExternalReferencePathStatus::Empty;
      return diagnostic;
    }
    const size_t schemePos = path.find("://");
    if (schemePos != std::string::npos) {
      const std::string scheme = path.substr(0, schemePos);
      if (scheme == "http" || scheme == "https" || scheme == "file")
        diagnostic.status = ExternalReferencePathStatus::External;
      else
        diagnostic.status = ExternalReferencePathStatus::UnsupportedScheme;
      return diagnostic;
    }
    if (!isAbsolutePath(path)) {
      diagnostic.status = ExternalReferencePathStatus::Relative;
      return diagnostic;
    }
    std::ifstream file(path);
    diagnostic.status = file.good()
                            ? ExternalReferencePathStatus::AbsolutePresent
                            : ExternalReferencePathStatus::AbsoluteMissing;
    return diagnostic;
  }

  static bool isAbsolutePath(const std::string &path) {
    if (path.empty())
      return false;
    if (path.front() == '/' || path.front() == '\\')
      return true;
    return path.size() > 2 &&
           ((path[0] >= 'A' && path[0] <= 'Z') ||
            (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':';
  }

  static ClipBoundaryStatus clipBoundaryStatus(int clip, size_t vertexCount,
                                               bool isWipeout) {
    if (clip == 0 && !isWipeout)
      return ClipBoundaryStatus::NoBoundary;
    if (vertexCount == 0)
      return isWipeout ? ClipBoundaryStatus::Malformed
                       : ClipBoundaryStatus::NoBoundary;
    if (vertexCount == 2)
      return ClipBoundaryStatus::Rectangular;
    if (vertexCount >= 3)
      return ClipBoundaryStatus::Polygonal;
    return ClipBoundaryStatus::Malformed;
  }

  static ClipBoundaryStatus underlayClipBoundaryStatus(size_t vertexCount) {
    if (vertexCount == 0)
      return ClipBoundaryStatus::NoBoundary;
    if (vertexCount == 2)
      return ClipBoundaryStatus::Rectangular;
    if (vertexCount >= 3)
      return ClipBoundaryStatus::Polygonal;
    return ClipBoundaryStatus::Malformed;
  }

  static void incrementClipBoundaryCounts(ExternalReferenceCounts &counts,
                                          ClipBoundaryStatus status) {
    switch (status) {
    case ClipBoundaryStatus::NoBoundary:
      ++counts.noBoundaryClips;
      return;
    case ClipBoundaryStatus::Rectangular:
      ++counts.rectangularClips;
      return;
    case ClipBoundaryStatus::Polygonal:
      ++counts.polygonalClips;
      return;
    case ClipBoundaryStatus::Malformed:
      ++counts.malformedClips;
      return;
    case ClipBoundaryStatus::Unknown:
    default:
      return;
    }
  }

  static void
  incrementPathStatusCounts(ExternalReferenceCounts &counts,
                            const ExternalReferencePathDiagnostic &diagnostic) {
    switch (diagnostic.status) {
    case ExternalReferencePathStatus::Empty:
      ++counts.emptyPaths;
      break;
    case ExternalReferencePathStatus::Relative:
      ++counts.relativePaths;
      break;
    case ExternalReferencePathStatus::AbsoluteMissing:
      ++counts.absoluteMissingPaths;
      break;
    case ExternalReferencePathStatus::External:
      ++counts.externalPaths;
      break;
    case ExternalReferencePathStatus::UnsupportedScheme:
      ++counts.unsupportedSchemes;
      break;
    case ExternalReferencePathStatus::CaseMismatchCandidate:
      ++counts.caseMismatchCandidates;
      break;
    case ExternalReferencePathStatus::AbsolutePresent:
    case ExternalReferencePathStatus::Unknown:
    default:
      break;
    }
    if (diagnostic.caseMismatchCandidate)
      ++counts.caseMismatchCandidates;
  }

  template <typename Predicate> void invalidateMatching(Predicate predicate) {
    invalidateMatching(m_rawObjects, predicate);
    invalidateMatching(m_views, predicate);
    invalidateMatching(m_ucsRecords, predicate);
    invalidateMatching(m_vports, predicate);
    invalidateMatching(m_documentMappings, predicate);
    invalidateMatching(m_visualStyles, predicate);
    invalidateMatching(m_lights, predicate);
    invalidateMatching(m_cameras, predicate);
    invalidateMatching(m_lightLists, predicate);
    invalidateMatching(m_geoPositionMarkers, predicate);
    invalidateMatching(m_sectionObjects, predicate);
    invalidateMatching(m_tvDeviceProperties, predicate);
    invalidateMatching(m_viewportEntityHeaders, predicate);
    invalidateMatching(m_vxControls, predicate);
    invalidateMatching(m_vxTableRecords, predicate);
    invalidateMatching(m_suns, predicate);
    invalidateMatching(m_backgrounds, predicate);
    invalidateMatching(m_materials, predicate);
    invalidateMatching(m_renderSettings, predicate);
    invalidateMatching(m_sunStudies, predicate);
    invalidateMatching(m_motionPaths, predicate);
    invalidateMatching(m_curvePaths, predicate);
    invalidateMatching(m_pointPaths, predicate);
    invalidateMatching(m_objectPtrs, predicate);
    invalidateMatching(m_partialViewingIndexes, predicate);
    invalidateMatching(m_dbColors, predicate);
    invalidateMatching(m_dimensionAssociations, predicate);
    invalidateMatching(m_evaluationGraphs, predicate);
    invalidateMatching(m_sections, predicate);
    invalidateMatching(m_modelerGeometry, predicate);
    invalidateMatching(m_meshes, predicate);
    invalidateMatching(m_tables, predicate);
    invalidateMatching(m_associativeObjects, predicate);
    invalidateMatching(m_acshObjects, predicate);
    invalidateMatching(m_mleaders, predicate);
    invalidateMatching(m_mleaderStyles, predicate);
    invalidateMatching(m_detailViewStyles, predicate);
    invalidateMatching(m_sectionViewStyles, predicate);
    invalidateMatching(m_breakData, predicate);
    invalidateMatching(m_breakPointRefs, predicate);
    invalidateMatching(m_groups, predicate);
    invalidateMatching(m_rasterImages, predicate);
    invalidateMatching(m_imageDefinitions, predicate);
    invalidateMatching(m_underlays, predicate);
    invalidateMatching(m_underlayDefinitions, predicate);
    invalidateMatching(m_pointCloudDefinitions, predicate);
    invalidateMatching(m_navisworksModelDefinitions, predicate);
    invalidateMatching(m_navisworksModels, predicate);
    invalidateMatching(m_pointCloudColorMaps, predicate);
    invalidateMatching(m_rasterVariables, predicate);
    invalidateMatching(m_shapes, predicate);
    invalidateMatching(m_ole2Frames, predicate);
    invalidateMatching(m_oleFrames, predicate);
    invalidateMatching(m_imageDefinitionReactors, predicate);
    invalidateMatching(m_spatialFilters, predicate);
    invalidateMatching(m_geoData, predicate);
    invalidateMatching(m_tableGeometry, predicate);
    invalidateMatching(m_placeholders, predicate);
    invalidateMatching(m_objectContextData, predicate);
  }

  template <typename Container, typename Predicate>
  static void invalidateMatching(Container &container, Predicate predicate) {
    for (auto &record : container) {
      if (record.replayState == ReplayState::ReplayAllowed &&
          predicate(record.handle, record.parentHandle)) {
        record.replayState = ReplayState::ReplayInvalidated;
      }
    }
  }

  static void incrementAssociativeKindCount(AssociativeShellCounts &counts,
                                            AssociativeKind kind) {
    switch (kind) {
    case AssociativeKind::Network:
      ++counts.network;
      break;
    case AssociativeKind::Action:
      ++counts.action;
      break;
    case AssociativeKind::Dependency:
      ++counts.dependency;
      break;
    case AssociativeKind::GeometryDependency:
      ++counts.geometryDependency;
      break;
    case AssociativeKind::PersistentSubentityManager:
      ++counts.persistentSubentityManager;
      break;
    case AssociativeKind::AlignedDimensionActionBody:
      ++counts.alignedDimensionActionBody;
      break;
    case AssociativeKind::VertexActionParam:
      ++counts.vertexActionParam;
      break;
    case AssociativeKind::OsnapPointRefActionParam:
      ++counts.osnapPointRefActionParam;
      break;
    case AssociativeKind::Unknown:
    default:
      ++counts.unknown;
      break;
    }
  }

  static bool sameDwgFrameIdentity(const DRW_DwgFramePublication &lhs,
                                   const DRW_DwgFramePublication &rhs) {
    return lhs.m_version == rhs.m_version && lhs.m_handle == rhs.m_handle &&
           lhs.m_sourceOffset == rhs.m_sourceOffset &&
           lhs.m_sourceMapOrdinal == rhs.m_sourceMapOrdinal &&
           lhs.m_sourceOffsetSpace == rhs.m_sourceOffsetSpace &&
           lhs.m_hasSourceLocation == rhs.m_hasSourceLocation &&
           lhs.m_encodedType == rhs.m_encodedType &&
           lhs.m_resolvedType == rhs.m_resolvedType &&
           lhs.m_isEntity == rhs.m_isEntity &&
           lhs.m_isCustomClass == rhs.m_isCustomClass &&
           lhs.m_recordName == rhs.m_recordName &&
           lhs.m_className == rhs.m_className &&
           lhs.m_classStreamOrdinal == rhs.m_classStreamOrdinal &&
           lhs.m_commonHandleDataValidated == rhs.m_commonHandleDataValidated &&
           lhs.m_commonLinkEvidence == rhs.m_commonLinkEvidence &&
           lhs.m_parentHandle == rhs.m_parentHandle &&
           lhs.m_reactorHandles == rhs.m_reactorHandles &&
           lhs.m_xDictHandle == rhs.m_xDictHandle &&
           lhs.m_numReactors == rhs.m_numReactors &&
           lhs.m_xDictFlag == rhs.m_xDictFlag &&
           lhs.m_controlHandles == rhs.m_controlHandles;
  }

  static bool canMergeDwgFrameCarriers(DRW_DwgFramePublication::Carrier lhs,
                                       DRW_DwgFramePublication::Carrier rhs) {
    using Carrier = DRW_DwgFramePublication::Carrier;
    if (lhs == Carrier::Control || rhs == Carrier::Control)
      return lhs == Carrier::Control && rhs == Carrier::Control;
    return true;
  }

  static DRW_DwgFramePublication::Carrier
  mergedDwgFrameCarrier(DRW_DwgFramePublication::Carrier lhs,
                        DRW_DwgFramePublication::Carrier rhs) {
    return lhs == rhs ? lhs : DRW_DwgFramePublication::Carrier::TypedAndRaw;
  }

  DRW::Version m_sourceDwgVersion = DRW::UNKNOWNV;
  std::vector<RawObjectRecord> m_rawObjects;
  std::map<std::uint32_t, DwgLayerSourceRecord> m_dwgLayerSources;
  bool m_dwgLayerSourceCaptureFailed = false;
  std::optional<DwgHeaderMaterialSourceRecord> m_dwgHeaderMaterialSource;
  bool m_dwgHeaderMaterialSourceFailed = false;
  friend class RS_FilterDXFRW;
  friend class LC_DwgReadEvidenceTestAccess;
  void setDwgReadEvidence(const DwgReadEvidence &receipt) noexcept {
    if (m_dwgReadEvidenceSet) {
      m_dwgReadEvidence = {};
      return;
    }
    m_dwgReadEvidence = receipt;
    m_dwgReadEvidenceSet = true;
  }
  DwgReadEvidence m_dwgReadEvidence;
  bool m_dwgReadEvidenceSet = false;
  void noteDwgPhysicalSourceReceipt(const DwgPhysicalSourceReceipt &receipt) noexcept {
    if (m_dwgPhysicalSourceRejected || m_dwgPhysicalSourceReceipt || receipt.schema != 1u ||
        receipt.kind != 1u || receipt.version != static_cast<std::uint16_t>(DRW::AC1024) ||
        !receipt.handle || !receipt.relatedHandle || receipt.handle == receipt.relatedHandle ||
        receipt.offsetSpace != static_cast<std::uint8_t>(DRW_DwgFrameOffsetSpace::DecodedBuffer) ||
        receipt.relatedOffset <= receipt.offset) {
      m_dwgPhysicalSourceReceipt.reset();
      m_dwgPhysicalSourceRejected = true;
      return;
    }
    m_dwgPhysicalSourceReceipt = receipt;
  }
  void invalidateDwgPhysicalSourceReceipt() noexcept {
    m_dwgPhysicalSourceReceipt.reset();
    m_dwgPhysicalSourceRejected = true;
  }
  std::optional<DwgPhysicalSourceReceipt> m_dwgPhysicalSourceReceipt;
  bool m_dwgPhysicalSourceRejected = false;
  std::map<std::uint32_t, RawObjectRecord> m_plotRawSources;
  std::map<std::uint32_t, DRW_PlotSettings> m_plotTypedSources;
  std::vector<DRW_DwgFramePublication> m_dwgFramePublications;
  void noteDwgMaterialDelivery(std::set<std::uint32_t> &handles, std::uint32_t handle,
                               std::size_t limit) noexcept {
    if (m_dwgMaterialDeliveryFailed) return;
    if (!handle || handle == DRW::NoHandle || handles.size() >= limit) {
      m_dwgMaterialDeliveryFailed = true;
      return;
    }
    try {
      if (!handles.insert(handle).second) m_dwgMaterialDeliveryFailed = true;
    } catch (...) { m_dwgMaterialDeliveryFailed = true; }
  }
  std::set<std::uint32_t> m_dwgMaterialFrameDeliveries;
  std::set<std::uint32_t> m_dwgMaterialRawDeliveries;
  std::map<std::uint32_t, DwgMaterialTypedDelivery> m_dwgMaterialTypedDeliveries;
  std::optional<DwgPlanarLineSource> m_dwgPlanarLineSource;
  bool m_dwgPlanarLineSourceFailed = false;
#ifdef LIBDXFRW_HAS_DWG_AC1024_PLANAR_SOURCE
  std::vector<DwgPlanarFrame> m_dwgPlanarFrames;
  bool m_dwgPlanarFramesComplete = false;
  bool m_dwgPlanarFramesEnded = false;
  bool m_dwgPlanarFramesFailed = false;
#endif
  bool m_dwgMaterialDeliveryFailed = false;
  std::set<std::uint32_t> m_dwgLtypeDeliveryHandles;
  bool m_dwgLtypeDeliveryFailed = false;
  bool m_dwgLtypeControlSeen = false;
  bool m_dwgLtypeControlDeliveryFailed = false;
  std::vector<DRW_DwgDictionaryMembership> m_dwgDictionaryMemberships;
  std::vector<DRW_DwgDictionaryWithDefaultMembership>
      m_dwgDictionaryWithDefaultMemberships;
  std::vector<DRW_DwgGroupMembership> m_dwgGroupMemberships;
  std::vector<DRW_DwgSortEntsMembership> m_dwgSortEntsMemberships;
  std::vector<DRW_DwgFieldListMembership> m_dwgFieldListMemberships;
  std::vector<DRW_DwgFieldPayloadReceipt> m_dwgFieldPayloadReceipts;
  std::vector<DRW_DwgTypedReference> m_dwgTypedReferences;
  std::vector<DRW_DwgBlockReachability> m_dwgBlockReachabilities;
  bool m_dwgFramePublicationCoverageComplete = false;
  std::vector<std::uint32_t> m_dwgFramePublicationConflicts;
  DRW_DwgFrameCoverageReport m_dwgFrameCoverageReport;
  DRW_DwgClassCoverageReport m_dwgClassCoverageReport;
  std::vector<RawDwgSectionRecord> m_rawDwgSections;
  std::vector<DRW_Class> m_dxfClasses;
  std::map<std::uint32_t, std::string> m_lineTypeNames;
  std::map<std::uint32_t, std::string> m_textStyleNames;
  std::map<std::uint32_t, DRW_LType> m_lineTypes;
  std::map<std::uint32_t, DRW_Textstyle> m_textStyles;
  std::map<std::string, DRW_LType> m_lineTypeTableEntries;
  std::map<std::string, DRW_Textstyle> m_textStyleTableEntries;
  std::map<std::string, DRW_Layer> m_layerTableEntries;
  std::map<std::shared_ptr<const void>, std::string,
           std::owner_less<std::shared_ptr<const void>>> m_layerTableIdentities;
  std::map<std::uint32_t, std::string> m_spaceBlockRecords;
  std::map<std::string, DRW_Dimstyle> m_dimStyleTableEntries;
  std::map<std::string, DRW_AppId> m_appIdTableEntries;
  std::vector<DRW_RawDxfObject> m_rawDxfObjects;
  std::optional<DRW_RawDxfObject> m_dxfRootDictionarySource;
  std::optional<DRW_RawDxfObject> m_dxfFixedGroupDictionarySource;
  std::optional<DRW_RawDxfObject> m_dxfMaterialDictionarySource;
  bool m_dxfMaterialDictionarySourceConflict = false;
  std::map<std::uint32_t, DRW_RawDxfObject> m_dxfMaterialLayerSources;
  bool m_dxfMaterialLayerSourceConflict = false;
  std::optional<std::uint32_t> m_dxfMaterialHeaderSource;
  std::optional<std::vector<DxfMaterialEntityReference>> m_dxfMaterialEntitySources;
  bool m_dxfMaterialEntitySourcesConflict = false;
  bool m_dxfMaterialEntitySourcesComplete = false;
  bool m_dxfMaterialPhysicalRequested = false;
  bool m_dxfMaterialAutomaticReplayCandidate = false;
  DxfMaterialTrueColorFallbacks m_dxfMaterialTrueColorFallbacks;
  std::size_t m_dxfMaterialPhysicalEntities = 0, m_dxfMaterialPhysicalBlocks = 0, m_dxfMaterialExpectedBlocks = 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> m_dxfMaterialPhysicalReferences;
  using DxfMaterialSimpleDelivery = std::tuple<std::uint32_t, bool, DxfMaterialSimpleKind>;
  std::vector<DxfMaterialSimpleDelivery> m_dxfMaterialPhysicalSimple, m_dxfMaterialDeliveredSimple;
  std::size_t m_dxfMaterialInventoryEntities = 0, m_dxfMaterialInventoryBlocks = 0;
  bool m_dxfMaterialInventoryVerified = false;
  std::vector<std::pair<std::size_t, std::size_t>> m_dxfMaterialPhysicalRecords;
  DRW::Version m_dxfMaterialHeaderSourceVersion = DRW::UNKNOWNV;
  bool m_dxfMaterialHeaderSourceCaptured = false;
  bool m_dxfMaterialHeaderSourceConflict = false;
#ifdef LIBDXFRW_HAS_DXF_HEADER_MATERIAL_SOURCE_HANDLER
  std::optional<DRW_DxfHeaderMaterialSource> m_dxfMaterialHeaderPhysicalSource;
#endif
  std::map<std::uint32_t, DRW_RawDxfObject> m_dxfImageDefSources;
  std::map<std::uint32_t, DRW_RawDxfObject> m_dxfImageSources;
  std::size_t m_dxfRasterSourceBytes = 0;
  bool m_dxfRasterSourceConflict = false;
  bool m_dxfDictionarySourceConflict = false;
  std::vector<DRW_RawDxfObject> m_rawDxfEntities;
  std::vector<DRW_RawDxfSection> m_rawDxfSections;
  std::vector<ViewRecord> m_views;
  std::vector<UcsRecord> m_ucsRecords;
  std::vector<VportRecord> m_vports;
  std::map<std::string, DRW_Vport> m_vportTableEntries;
  std::vector<DocumentMappingRecord> m_documentMappings;
  std::vector<VisualStyleRecord> m_visualStyles;
  std::vector<LightRecord> m_lights;
  std::vector<CameraRecord> m_cameras;
  std::vector<LightListRecord> m_lightLists;
  std::vector<DataLinkRecord> m_dataLinks;
  std::vector<GeoMapImageRecord> m_geoMapImages;
  std::vector<LayerFilterRecord> m_layerFilters;
  std::vector<GeoPositionMarkerRecord> m_geoPositionMarkers;
  std::vector<SectionObjectRecord> m_sectionObjects;
  std::vector<TvDevicePropertiesRecord> m_tvDeviceProperties;
  std::vector<ViewportEntityHeaderRecord> m_viewportEntityHeaders;
  std::vector<VxControlRecord> m_vxControls;
  std::vector<VxTableRecordRecord> m_vxTableRecords;
  std::vector<SunRecord> m_suns;
  std::vector<BackgroundRecord> m_backgrounds;
  std::vector<MaterialRecord> m_materials;
  std::map<std::uint32_t, std::set<std::uint32_t>> m_sourceHatchBoundaries;
  std::map<std::uint32_t, std::uint32_t> m_dxfEntitySourceOwners;
  bool m_dxfEntitySourceOwnersAvailable = true;
  std::set<std::uint32_t> m_unidentifiedHatchBoundaries;
  std::vector<RenderSettingsRecord> m_renderSettings;
  std::vector<SunStudyRecord> m_sunStudies;
  std::vector<MotionPathRecord> m_motionPaths;
  std::vector<CurvePathRecord> m_curvePaths;
  std::vector<PointPathRecord> m_pointPaths;
  std::vector<ObjectPtrRecord> m_objectPtrs;
  std::vector<PartialViewingIndexRecord> m_partialViewingIndexes;
  std::vector<DbColorRecord> m_dbColors;
  std::vector<DimensionAssociationRecord> m_dimensionAssociations;
  std::vector<EvaluationGraphRecord> m_evaluationGraphs;
  std::vector<BlockRepresentationRecord> m_blockRepresentationData;
  std::vector<SectionRecord> m_sections;
  std::vector<ModelerGeometryRecord> m_modelerGeometry;
  std::vector<SurfaceGeometryRecord> m_surfaceGeometry;
  std::vector<MeshRecord> m_meshes;
  std::vector<MeshSidecarRecord> m_meshSidecars;
  std::vector<TableRecord> m_tables;
  std::vector<TableFallbackEntityRecord> m_tableFallbackEntities;
  std::vector<CellStyleMapRecord> m_cellStyleMaps;
  std::vector<AssociativeRecord> m_associativeObjects;
  std::vector<AssociativeEdgeRecord> m_associativeEdges;
  std::vector<AcShRecord> m_acshObjects;
  std::vector<MLeaderRecord> m_mleaders;
  std::vector<MLeaderStyleRecord> m_mleaderStyles;
  std::vector<DetailViewStyleRecord> m_detailViewStyles;
  std::vector<SectionViewStyleRecord> m_sectionViewStyles;
  std::vector<BreakDataRecord> m_breakData;
  std::vector<BreakPointRefRecord> m_breakPointRefs;
  std::vector<GroupRecord> m_groups;
  std::vector<RasterImageRecord> m_rasterImages;
  std::vector<ImageDefinitionRecord> m_imageDefinitions;
  std::vector<UnderlayRecord> m_underlays;
  std::vector<UnderlayDefinitionRecord> m_underlayDefinitions;
  std::vector<PointCloudDefinitionRecord> m_pointCloudDefinitions;
  std::vector<NavisworksModelDefinitionRecord> m_navisworksModelDefinitions;
  std::vector<NavisworksModelRecord> m_navisworksModels;
  std::vector<PointCloudColorMapRecord> m_pointCloudColorMaps;
  std::vector<RasterVariablesRecord> m_rasterVariables;
  std::vector<ShapeRecord> m_shapes;
  bool m_oleAmbiguousBlockScope = false;
  std::vector<Ole2FrameRecord> m_ole2Frames;
  std::vector<OleFrameRecord> m_oleFrames;
  std::vector<ImageDefinitionReactorRecord> m_imageDefinitionReactors;
  std::vector<SpatialFilterRecord> m_spatialFilters;
  std::vector<GeoDataRecord> m_geoData;
  std::vector<TableGeometryRecord> m_tableGeometry;
  std::vector<PlaceholderRecord> m_placeholders;
  std::vector<DictionaryRecord> m_dictionaries;
  std::vector<XRecordRecord> m_xrecords;
  std::vector<LayoutRecord> m_layouts;
  // PR 8d.2a — five small no-storage OBJECTS families.
  std::vector<ScaleRecord> m_scales;
  std::vector<ObjectContextDataRecord> m_objectContextData;
  std::vector<MLineStyleRecord> m_mlineStyles;
  std::vector<WipeoutVariablesRecord> m_wipeoutVariables;
  std::vector<IDBufferRecord> m_idBuffers;
  std::vector<IndexRecord> m_indexes;
  std::vector<LayerIndexRecord> m_layerIndexes;
  std::vector<SpatialIndexRecord> m_spatialIndexes;
  std::vector<DictionaryVarRecord> m_dictionaryVars;
  // PR 8d.2b — four larger no-storage OBJECTS families.
  std::vector<DictionaryWithDefaultRecord> m_dictionariesWithDefault;
  std::vector<SortEntsTableRecord> m_sortEntsTables;
  std::vector<FieldListRecord> m_fieldLists;
  std::vector<DataTableRecord> m_dataTables;
  std::vector<DynamicBlockRecord> m_dynamicBlockObjects;
  std::vector<FieldRecord> m_fields;
  std::vector<DataStorageRecord> m_dataStorages;
  std::vector<DRW_CsacDocumentOptions> m_csacDocumentOptions;
  std::vector<DRW_ContextDataManager> m_contextDataManagers;
  std::vector<DRW_ProxyEntity> m_proxyEntities;
  std::vector<DRW_VbaProject> m_vbaProjects;
  std::vector<DRW_PlotSettings> m_plotSettings;
  std::vector<DRW_ProxyObject> m_proxyObjects;
  std::vector<FamilyExposureRecord> m_familyExposures;
  std::map<std::string, int> m_familyExposureCounts;
};

#endif
