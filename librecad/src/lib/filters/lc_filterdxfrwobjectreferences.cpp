/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// DWG OBJECTS handle remapping and reference receipts.

#include "lc_filterdxfrwdwgobjectrecords.h"
#include "lc_filterdxfrwdwgobjectwriter.h"

using namespace LC_FilterDxfrwDetail;

// P3 #2: structural-collision remap built by fileExport — rewrite the
// handle (and typed references to it) of preserved objects that
// collide with the writer's fixed structural handles.
std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapHandle(std::uint32_t h) {
  return filter.resolveDwgWriteHandle(h);
}

bool RS_FilterDXFRW::DwgObjectWriter::recordOptionalDrop(
    std::uint32_t targetSourceHandle, DwgWriteReferenceStatus targetStatus,
    const char *referenceName, std::uint32_t referenceOrdinal,
    const char *reason, DwgWriteSourceKind targetKind) {
  if (referenceContext.producerOutputHandle == 0 || targetSourceHandle == 0 ||
      filter.m_dwgW == nullptr || referenceName == nullptr ||
      reason == nullptr) {
    filter.m_writeFailed = true;
    return false;
  }
  if (!filter.recordDwgWriteOptionalDrop(
          referenceContext.producerKind, referenceContext.producerSourceHandle,
          referenceContext.producerOutputHandle, referenceName,
          referenceOrdinal, targetKind, targetSourceHandle, targetStatus,
          filter.m_dwgW->getVersion(), "DWG OBJECTS", reason)) {
    filter.m_writeFailed = true;
    return false;
  }
  return true;
}

bool RS_FilterDXFRW::DwgObjectWriter::recordRetainedReference(
    std::uint32_t targetSourceHandle, std::uint32_t targetOutputHandle,
    DwgWriteSourceKind targetKind, const char *referenceName,
    std::uint32_t referenceOrdinal, std::uint8_t wireHandleCode,
    bool required) {
  if (referenceContext.producerOutputHandle == 0 ||
      (targetSourceHandle == 0 &&
       targetKind != DwgWriteSourceKind::FixedStructural) ||
      targetOutputHandle == 0 || filter.m_dwgW == nullptr ||
      referenceName == nullptr) {
    filter.m_writeFailed = true;
    return false;
  }
  const DwgWriteReferenceReceipt receipt{
      referenceContext.producerKind,
      referenceContext.producerSourceHandle,
      referenceContext.producerOutputHandle,
      referenceName,
      referenceOrdinal,
      targetKind,
      targetKind == DwgWriteSourceKind::FixedStructural ? 0
                                                        : targetSourceHandle,
      targetOutputHandle,
      required,
      wireHandleCode};
  if (!filter.recordDwgWriteReferenceReceipt(receipt)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: rejected DWG reference receipt "
                    "producer=0x%X target=0x%X kind=%d name=%s ordinal=%u",
                    referenceContext.producerSourceHandle, targetSourceHandle,
                    static_cast<int>(targetKind), referenceName,
                    referenceOrdinal);
    filter.m_writeFailed = true;
    return false;
  }
  return true;
}

bool RS_FilterDXFRW::DwgObjectWriter::isLiveDwgWriteReference(
    DwgWriteReferenceStatus status) {
  return status == DwgWriteReferenceStatus::Resolved ||
         status == DwgWriteReferenceStatus::LegacySpaceAlias ||
         status == DwgWriteReferenceStatus::Reserved ||
         status == DwgWriteReferenceStatus::Selected ||
         status == DwgWriteReferenceStatus::Committed;
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeOptionalCommonHandle(
    std::uint32_t &handle, const char *kind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (handle == 0)
    return;
  const std::uint32_t sourceHandle = handle;
  std::uint32_t outputHandle = 0;
  DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteCommonHandle(handle, &outputHandle, &targetKind);
  if (isLiveDwgWriteReference(status)) {
    if (!recordRetainedReference(sourceHandle, outputHandle, targetKind, kind,
                                 referenceOrdinal, wireHandleCode, false)) {
      handle = 0;
      return;
    }
    handle = outputHandle;
    return;
  }
  const char *reason =
      status == DwgWriteReferenceStatus::Ambiguous    ? "ambiguous target"
      : status == DwgWriteReferenceStatus::Suppressed ? "suppressed target"
                                                      : "missing target";
  if (!recordOptionalDrop(handle, status, kind, referenceOrdinal, reason,
                          targetKind)) {
    handle = 0;
    return;
  }
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: dropping unresolved DWG %s target 0x%X",
                  kind, handle);
  handle = 0;
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeOptionalEntityHandle(
    std::uint32_t &handle, const char *kind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (handle == 0)
    return;
  const std::uint32_t sourceHandle = handle;
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteEntityHandle(sourceHandle, &outputHandle);
  if (isLiveDwgWriteReference(status)) {
    if (!recordRetainedReference(sourceHandle, outputHandle,
                                 DwgWriteSourceKind::Entity, kind,
                                 referenceOrdinal, wireHandleCode, false)) {
      handle = 0;
      return;
    }
    handle = outputHandle;
    return;
  }
  const char *reason =
      status == DwgWriteReferenceStatus::Ambiguous    ? "ambiguous target"
      : status == DwgWriteReferenceStatus::Suppressed ? "suppressed target"
                                                      : "missing target";
  if (!recordOptionalDrop(sourceHandle, status, kind, referenceOrdinal, reason,
                          DwgWriteSourceKind::Entity)) {
    handle = 0;
    return;
  }
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: dropping unresolved DWG %s target 0x%X",
                  kind, sourceHandle);
  handle = 0;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::resolveRequiredEntityHandle(
    std::uint32_t sourceHandle, const char *referenceKind) {
  if (sourceHandle == 0) {
    filter.m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: zero required DWG %s target",
                    referenceKind == nullptr ? "entity" : referenceKind);
    return std::uint32_t{0};
  }
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteEntityHandle(sourceHandle, &outputHandle);
  if (status != DwgWriteReferenceStatus::Committed || outputHandle == 0) {
    filter.m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: unresolved required DWG %s target "
                    "0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  return outputHandle;
}

// Raw custom entities are written through the opaque-carrier identity
// path, but they remain valid SORTENTSTABLE entity targets. Resolve that
// identity only after the raw frame has committed; a missing or
// uncommitted entity still fails the required-reference contract.
auto RS_FilterDXFRW::DwgObjectWriter::resolveRequiredEntityReference(
    std::uint32_t sourceHandle, const char *referenceKind)
    -> std::optional<std::pair<std::uint32_t, DwgWriteSourceKind>> {
  if (sourceHandle == 0) {
    filter.m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: zero required DWG %s target",
                    referenceKind == nullptr ? "entity" : referenceKind);
    return std::nullopt;
  }

  std::uint32_t outputHandle = 0;
  if (filter.resolveDwgWriteEntityHandle(sourceHandle, &outputHandle) ==
          DwgWriteReferenceStatus::Committed &&
      outputHandle != 0) {
    return std::make_pair(outputHandle, DwgWriteSourceKind::Entity);
  }

  const auto rawIt =
      std::find_if(metadata.rawObjects().cbegin(), metadata.rawObjects().cend(),
                   [sourceHandle](const auto &raw) {
                     return raw.isEntity && raw.handle == sourceHandle;
                   });
  const DwgWriteIdentityLookup rawIdentityStatus =
      filter.lookupDwgWriteIdentity(DwgWriteSourceKind::RawCarrier,
                                    sourceHandle, &outputHandle);
  if (rawIt != metadata.rawObjects().cend() &&
      rawIdentityStatus == DwgWriteIdentityLookup::Committed &&
      outputHandle != 0) {
    return std::make_pair(outputHandle, DwgWriteSourceKind::RawCarrier);
  }

  filter.m_writeFailed = true;
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: unresolved required DWG %s target 0x%X",
                  referenceKind, sourceHandle);
  return std::nullopt;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapRequiredEntityHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal, std::uint8_t wireHandleCode) {
  const std::uint32_t outputHandle =
      resolveRequiredEntityHandle(sourceHandle, referenceKind);
  if (outputHandle == 0 ||
      !recordRetainedReference(sourceHandle, outputHandle,
                               DwgWriteSourceKind::Entity, referenceKind,
                               referenceOrdinal, wireHandleCode, true))
    return std::uint32_t{0};
  return outputHandle;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapRequiredObjectHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal, std::uint8_t wireHandleCode) {
  if (sourceHandle == 0)
    return std::uint32_t{0};
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteObjectHandle(sourceHandle, &outputHandle);
  if ((status != DwgWriteReferenceStatus::Resolved &&
       status != DwgWriteReferenceStatus::Selected &&
       status != DwgWriteReferenceStatus::Committed) ||
      outputHandle == 0) {
    filter.m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: unresolved required DWG %s target "
                    "0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  if (!recordRetainedReference(sourceHandle, outputHandle,
                               DwgWriteSourceKind::Object, referenceKind,
                               referenceOrdinal, wireHandleCode, true))
    return std::uint32_t{0};
  return outputHandle;
}

bool RS_FilterDXFRW::DwgObjectWriter::remapRequiredEntityList(
    std::vector<std::uint32_t> &handles, const char *referenceKind) {
  std::vector<std::uint32_t> remapped;
  remapped.reserve(handles.size());
  for (std::size_t ordinal = 0; ordinal < handles.size(); ++ordinal) {
    const std::uint32_t sourceHandle = handles[ordinal];
    if (sourceHandle == 0)
      return false;
    const std::uint32_t outputHandle = remapRequiredEntityHandle(
        sourceHandle, referenceKind, static_cast<std::uint32_t>(ordinal),
        DRW::DwgHardPointer);
    if (outputHandle == 0)
      return false;
    remapped.push_back(outputHandle);
  }
  handles = std::move(remapped);
  return true;
}

std::uint32_t
RS_FilterDXFRW::DwgObjectWriter::remapEntityHandle(std::uint32_t sourceHandle,
                                                   const char *referenceKind) {
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteEntityHandle(sourceHandle, &outputHandle);
  if (status != DwgWriteReferenceStatus::Committed) {
    const bool ambiguous = status == DwgWriteReferenceStatus::Ambiguous;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    ambiguous
                        ? "RS_FilterDXFRW: dropping ambiguous DWG %s target "
                          "0x%X"
                        : "RS_FilterDXFRW: dropping dangling DWG %s target "
                          "0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  return outputHandle;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapSectionObjectHandle(
    std::uint32_t sourceHandle, const char *referenceKind) {
  if (sourceHandle == 0)
    return std::uint32_t{0};

  const auto &sectionObjects =
      filter.m_graphic->dwgAdvancedMetadata().sectionObjects();
  const auto sectionIt = std::find_if(
      sectionObjects.cbegin(), sectionObjects.cend(),
      [sourceHandle](const auto &record) {
        return record.handle == sourceHandle &&
               record.replayState ==
                   LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed;
      });
  if (sectionIt != sectionObjects.cend())
    return remapHandle(sourceHandle);

  return remapEntityHandle(sourceHandle, referenceKind);
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapBlockOwnerHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal, std::uint8_t wireHandleCode,
    bool recordReceipt) {
  if (sourceHandle == DRW::NoHandle)
    return std::uint32_t{0};
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteBlockOwner(sourceHandle, &outputHandle);
  if (status == DwgWriteReferenceStatus::LegacySpaceAlias ||
      status == DwgWriteReferenceStatus::Selected ||
      status == DwgWriteReferenceStatus::Committed) {
    const DwgWriteSourceKind targetKind =
        status == DwgWriteReferenceStatus::LegacySpaceAlias
            ? DwgWriteSourceKind::FixedStructural
            : DwgWriteSourceKind::Block;
    const std::uint32_t targetSourceHandle =
        status == DwgWriteReferenceStatus::LegacySpaceAlias ? 0 : sourceHandle;
    if (recordReceipt && referenceContext.producerOutputHandle != 0 &&
        !recordRetainedReference(targetSourceHandle, outputHandle, targetKind,
                                 referenceKind, referenceOrdinal,
                                 wireHandleCode, false))
      return std::uint32_t{0};
    return outputHandle;
  }
  const char *reason = nullptr;
  if (status == DwgWriteReferenceStatus::Ambiguous)
    reason = "ambiguous target";
  else if (status == DwgWriteReferenceStatus::Suppressed)
    reason = "suppressed target";
  else if (status == DwgWriteReferenceStatus::Missing)
    reason = "missing target";
  if (reason != nullptr && referenceContext.producerOutputHandle != 0 &&
      !recordOptionalDrop(sourceHandle, status, referenceKind, referenceOrdinal,
                          reason, DwgWriteSourceKind::Block))
    return std::uint32_t{0};
  if (status == DwgWriteReferenceStatus::Ambiguous) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping ambiguous DWG %s 0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: dropping dangling DWG %s 0x%X",
                  referenceKind, sourceHandle);
  return std::uint32_t{0};
}

std::uint32_t
RS_FilterDXFRW::DwgObjectWriter::remapRequiredSortBlockOwnerHandle(
    std::uint32_t sourceHandle) {
  if (sourceHandle == 0) {
    filter.m_writeFailed = true;
    return std::uint32_t{0};
  }
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteBlockOwner(sourceHandle, &outputHandle);
  if ((status != DwgWriteReferenceStatus::LegacySpaceAlias &&
       status != DwgWriteReferenceStatus::Selected &&
       status != DwgWriteReferenceStatus::Committed) ||
      outputHandle == 0) {
    filter.m_writeFailed = true;
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: unresolved required DWG "
                    "SORTENTSTABLE block owner 0x%X",
                    sourceHandle);
    return std::uint32_t{0};
  }
  const DwgWriteSourceKind targetKind =
      status == DwgWriteReferenceStatus::LegacySpaceAlias
          ? DwgWriteSourceKind::FixedStructural
          : DwgWriteSourceKind::Block;
  const std::uint32_t targetSourceHandle =
      status == DwgWriteReferenceStatus::LegacySpaceAlias ? 0 : sourceHandle;
  if (!recordRetainedReference(targetSourceHandle, outputHandle, targetKind,
                               "SORTENTSTABLE block owner", 0,
                               DRW::DwgSoftPointer, true))
    return std::uint32_t{0};
  return outputHandle;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapObjectOwnerHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal, std::uint8_t wireHandleCode) {
  if (sourceHandle == DRW::NoHandle)
    return std::uint32_t{0};
  // A source handle can collide with a fixed block record while also
  // identifying a preserved dictionary. For OBJECTS owners, the
  // dictionary identity is authoritative; block-owned entities use
  // remapBlockOwnerHandle separately.
  const auto &dictionaries =
      filter.m_graphic->dwgAdvancedMetadata().dictionaries();
  const bool isRemappedDictionary =
      filter.hasDwgWriteHandleRemap(sourceHandle) &&
      std::any_of(dictionaries.cbegin(), dictionaries.cend(),
                  [sourceHandle](const auto &record) {
                    return record.handle == sourceHandle &&
                           record.handle !=
                               DRW::DwgNamedObjectsDictionaryHandle &&
                           record.handle != DRW::DwgAcadGroupDictionaryHandle;
                  });
  if (isRemappedDictionary) {
    const std::uint32_t outputHandle = remapHandle(sourceHandle);
    if (referenceContext.producerOutputHandle != 0 &&
        !recordRetainedReference(sourceHandle, outputHandle,
                                 DwgWriteSourceKind::Object, referenceKind,
                                 referenceOrdinal, wireHandleCode, false))
      return std::uint32_t{0};
    return outputHandle;
  }
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteOwnerHandle(sourceHandle, &outputHandle);
  if (status == DwgWriteReferenceStatus::Resolved ||
      status == DwgWriteReferenceStatus::LegacySpaceAlias ||
      status == DwgWriteReferenceStatus::Selected ||
      status == DwgWriteReferenceStatus::Committed) {
    DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
    std::uint32_t blockOutputHandle = 0;
    const DwgWriteReferenceStatus blockStatus =
        filter.resolveDwgWriteBlockOwner(sourceHandle, &blockOutputHandle);
    const DwgWriteIdentityLookup rawIdentityStatus =
        filter.lookupDwgWriteIdentity(DwgWriteSourceKind::RawCarrier,
                                      sourceHandle);
    if (status == DwgWriteReferenceStatus::LegacySpaceAlias) {
      targetKind = DwgWriteSourceKind::FixedStructural;
      sourceHandle = 0;
    } else if (blockStatus == DwgWriteReferenceStatus::Reserved ||
               blockStatus == DwgWriteReferenceStatus::Selected ||
               blockStatus == DwgWriteReferenceStatus::Committed) {
      targetKind = DwgWriteSourceKind::Block;
    } else if (rawIdentityStatus == DwgWriteIdentityLookup::Reserved ||
               rawIdentityStatus == DwgWriteIdentityLookup::Selected ||
               rawIdentityStatus == DwgWriteIdentityLookup::Committed) {
      targetKind = DwgWriteSourceKind::RawCarrier;
    }
    if (referenceContext.producerOutputHandle != 0 &&
        !recordRetainedReference(sourceHandle, outputHandle, targetKind,
                                 referenceKind, referenceOrdinal,
                                 wireHandleCode, false))
      return std::uint32_t{0};
    return outputHandle;
  }
  const char *reason = nullptr;
  if (status == DwgWriteReferenceStatus::Ambiguous)
    reason = "ambiguous target";
  else if (status == DwgWriteReferenceStatus::Suppressed)
    reason = "suppressed target";
  else if (status == DwgWriteReferenceStatus::Missing)
    reason = "missing target";
  if (reason != nullptr && referenceContext.producerOutputHandle != 0 &&
      !recordOptionalDrop(sourceHandle, status, referenceKind, referenceOrdinal,
                          reason, DwgWriteSourceKind::Object))
    return std::uint32_t{0};
  if (status == DwgWriteReferenceStatus::Ambiguous) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping ambiguous DWG %s 0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW: dropping dangling DWG %s 0x%X",
                  referenceKind, sourceHandle);
  return std::uint32_t{0};
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapNamedTableHandle(
    std::uint32_t sourceHandle,
    const std::map<std::uint32_t, std::uint32_t> &remap,
    const char *referenceKind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (sourceHandle == DRW::NoHandle)
    return std::uint32_t{0};
  std::uint32_t outputHandle = 0;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteTableRecordHandle(sourceHandle, remap,
                                              &outputHandle);
  if (!isLiveDwgWriteReference(status) || outputHandle == 0) {
    if (status == DwgWriteReferenceStatus::Missing ||
        status == DwgWriteReferenceStatus::Ambiguous ||
        status == DwgWriteReferenceStatus::Suppressed) {
      if (!recordOptionalDrop(sourceHandle, status, referenceKind,
                              referenceOrdinal,
                              status == DwgWriteReferenceStatus::Suppressed
                                  ? "suppressed target"
                              : status == DwgWriteReferenceStatus::Ambiguous
                                  ? "ambiguous target"
                                  : "missing target",
                              DwgWriteSourceKind::TableRecord))
        return std::uint32_t{0};
    }
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping dangling DWG %s target "
                    "0x%X",
                    referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  // Plot settings may be emitted without a source-backed OBJECT
  // identity. In that case there is no producer receipt to
  // attach; source-backed metadata objects always have context.
  if (referenceContext.producerOutputHandle != 0 &&
      !recordRetainedReference(sourceHandle, outputHandle,
                               DwgWriteSourceKind::TableRecord, referenceKind,
                               referenceOrdinal, wireHandleCode, false))
    return std::uint32_t{0};
  return outputHandle;
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapViewHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal) {
  return remapNamedTableHandle(sourceHandle, filter.m_dwgWriteViewHandleRemap,
                               referenceKind, referenceOrdinal,
                               DRW::DwgHardPointer);
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapUcsHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal) {
  return remapNamedTableHandle(sourceHandle, filter.m_dwgWriteUcsHandleRemap,
                               referenceKind, referenceOrdinal,
                               DRW::DwgHardPointer);
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapVportHandle(
    std::uint32_t sourceHandle, const char *referenceKind,
    std::uint32_t referenceOrdinal) {
  return remapNamedTableHandle(sourceHandle, filter.m_dwgWriteVportHandleRemap,
                               referenceKind, referenceOrdinal,
                               DRW::DwgSoftPointer);
}

std::uint32_t RS_FilterDXFRW::DwgObjectWriter::remapTableHandle(
    std::uint32_t sourceHandle, const std::string &sourceName,
    const std::map<std::string, std::uint32_t> &outputHandles,
    const char *referenceKind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (sourceHandle == DRW::NoHandle)
    return std::uint32_t{0};
  if (sourceName.empty()) {
    (void)recordOptionalDrop(sourceHandle, DwgWriteReferenceStatus::Missing,
                             referenceKind, referenceOrdinal,
                             "missing source name",
                             DwgWriteSourceKind::TableRecord);
    RS_DEBUG->print(
        RS_Debug::D_WARNING,
        "RS_FilterDXFRW: dropping DWG %s 0x%X without a source name",
        referenceKind, sourceHandle);
    return std::uint32_t{0};
  }
  const auto it = outputHandles.find(normalizeDwgTableName(sourceName));
  if (it == outputHandles.end()) {
    (void)recordOptionalDrop(sourceHandle, DwgWriteReferenceStatus::Missing,
                             referenceKind, referenceOrdinal, "missing target",
                             DwgWriteSourceKind::TableRecord);
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping unresolved DWG %s '%s'",
                    referenceKind, sourceName.c_str());
    return std::uint32_t{0};
  }
  if (referenceContext.producerOutputHandle != 0 &&
      !recordRetainedReference(sourceHandle, it->second,
                               DwgWriteSourceKind::TableRecord, referenceKind,
                               referenceOrdinal, wireHandleCode, false))
    return std::uint32_t{0};
  return it->second;
}

void RS_FilterDXFRW::DwgObjectWriter::remapEntryHandle(DRW_TableEntry &e) {
  const std::uint32_t sourceHandle = e.handle;
  e.handle = remapHandle(e.handle);
  referenceContext.producerKind = DwgWriteSourceKind::Object;
  referenceContext.producerSourceHandle = sourceHandle;
  referenceContext.producerOutputHandle = e.handle;
}

void RS_FilterDXFRW::DwgObjectWriter::remapEntry(DRW_TableEntry &e) {
  remapEntryHandle(e);
  if (e.parentHandle != 0)
    e.parentHandle = remapObjectOwnerHandle(e.parentHandle);
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeDictionaryOwner(
    std::uint32_t &parentHandle, const char *kind) {
  if (parentHandle == 0)
    return; // The root named-object dictionary intentionally has no owner.
  const std::uint32_t sourceHandle = parentHandle;
  if (!filter.hasDwgWriteKnownHandle(sourceHandle)) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: reparenting dangling DWG %s owner "
                    "0x%X to root 0x%X",
                    kind, sourceHandle, DRW::DwgNamedObjectsDictionaryHandle);
    parentHandle = DRW::DwgNamedObjectsDictionaryHandle;
    return;
  }
  parentHandle = remapHandle(sourceHandle);
}

bool RS_FilterDXFRW::DwgObjectWriter::sanitizeDictionaryEntries(
    DRW_Dictionary &dictionary) {
  std::vector<DRW_Dictionary::Entry> remapped;
  remapped.reserve(dictionary.m_entries.size());
  for (std::size_t ordinal = 0; ordinal < dictionary.m_entries.size();
       ++ordinal) {
    const DRW_Dictionary::Entry &entry = dictionary.m_entries[ordinal];
    if (entry.m_name.empty() || entry.m_handle == 0) {
      filter.m_writeFailed = true;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: invalid required DWG dictionary "
                      "entry at index %d",
                      static_cast<int>(ordinal));
      return false;
    }
    std::uint32_t outputHandle = 0;
    const DwgWriteReferenceStatus status =
        filter.resolveDwgWriteObjectHandle(entry.m_handle, &outputHandle);
    if (!isLiveDwgWriteReference(status) || outputHandle == 0) {
      // A declared raw source object that is unavailable in the target
      // version is different from a genuinely dangling member. Do
      // not silently sever that ownership edge.
      if (metadata.hasRawObjectForHandle(entry.m_handle)) {
        filter.m_writeFailed = true;
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: unresolved DWG DICTIONARY "
                        "entry target 0x%X",
                        entry.m_handle);
        return false;
      }
      if (status != DwgWriteReferenceStatus::Missing &&
          status != DwgWriteReferenceStatus::Suppressed &&
          status != DwgWriteReferenceStatus::Ambiguous) {
        filter.m_writeFailed = true;
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "RS_FilterDXFRW: unresolved DWG DICTIONARY "
                        "entry target 0x%X",
                        entry.m_handle);
        return false;
      }
      if (!recordOptionalDrop(entry.m_handle, status, "DICTIONARY entry",
                              static_cast<std::uint32_t>(ordinal),
                              status == DwgWriteReferenceStatus::Ambiguous
                                  ? "ambiguous target"
                              : status == DwgWriteReferenceStatus::Suppressed
                                  ? "suppressed target"
                                  : "missing target"))
        return false;
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "RS_FilterDXFRW: dropping dangling DWG DICTIONARY entry "
                      "target 0x%X",
                      entry.m_handle);
      continue;
    }
    if (!recordRetainedReference(entry.m_handle, outputHandle,
                                 DwgWriteSourceKind::Object, "DICTIONARY entry",
                                 static_cast<std::uint32_t>(ordinal),
                                 dictionary.dwgItemHandleCode(), true))
      return false;
    remapped.push_back({entry.m_name, outputHandle});
  }
  dictionary.m_entries = std::move(remapped);
  return true;
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeObjectHandle(
    std::uint32_t &handle, const char *kind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (handle == 0)
    return;
  const std::uint32_t sourceHandle = handle;
  std::uint32_t outputHandle = 0;
  DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
  const DwgWriteReferenceStatus status =
      filter.resolveDwgWriteCommonHandle(handle, &outputHandle, &targetKind);
  if (status == DwgWriteReferenceStatus::Ambiguous) {
    if (!recordOptionalDrop(handle, status, kind, referenceOrdinal,
                            "ambiguous target", targetKind)) {
      handle = 0;
      return;
    }
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping ambiguous DWG %s target 0x%X",
                    kind, handle);
    handle = 0;
    return;
  }
  if (status == DwgWriteReferenceStatus::Missing ||
      status == DwgWriteReferenceStatus::Suppressed) {
    if (!recordOptionalDrop(handle, status, kind, referenceOrdinal,
                            status == DwgWriteReferenceStatus::Suppressed
                                ? "suppressed target"
                                : "missing target",
                            targetKind)) {
      handle = 0;
      return;
    }
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXFRW: dropping dangling DWG %s target 0x%X",
                    kind, handle);
    handle = 0;
    return;
  }
  if (!recordRetainedReference(sourceHandle, outputHandle, targetKind, kind,
                               referenceOrdinal, wireHandleCode, false)) {
    handle = 0;
    return;
  }
  handle = outputHandle != 0 ? outputHandle : remapHandle(handle);
}

bool RS_FilterDXFRW::DwgObjectWriter::sanitizeCommonObjectReferences(
    DRW_TableEntry &entry, const char *kind) {
  for (std::size_t index = 0; index < entry.reactorHandles.size(); ++index) {
    sanitizeObjectHandle(entry.reactorHandles[index], kind,
                         static_cast<std::uint32_t>(index),
                         DRW::DwgSoftPointer);
  }
  entry.reactorHandles.erase(
      std::remove(entry.reactorHandles.begin(), entry.reactorHandles.end(), 0),
      entry.reactorHandles.end());
  sanitizeObjectHandle(entry.xDictHandle, kind,
                       std::numeric_limits<std::uint32_t>::max(),
                       DRW::DwgHardOwnership);
  const std::uint8_t xDictFlag =
      entry.xDictHandle != 0 ? entry.extensionDictionaryFlag() : 0;
  if (entry.reactorHandles.size() >
      static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return false;
  }
  entry.setDwgCommonObjectState(
      static_cast<std::int32_t>(entry.reactorHandles.size()), xDictFlag,
      entry.hasDataStorageBinaryData());
  return true;
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeIndexedObjectHandle(
    std::uint32_t &handle, const char *kind, std::uint32_t referenceOrdinal,
    std::uint8_t wireHandleCode) {
  if (handle == 0)
    return;
  if (filter.hasDwgWriteKnownHandle(handle)) {
    sanitizeObjectHandle(handle, kind, referenceOrdinal, wireHandleCode);
    return;
  }
  sanitizeOptionalEntityHandle(handle, kind, referenceOrdinal, wireHandleCode);
}

void RS_FilterDXFRW::DwgObjectWriter::sanitizeIndexedObjectList(
    std::vector<std::uint32_t> &handles, const char *kind,
    std::uint8_t wireHandleCode) {
  std::vector<std::uint32_t> kept;
  kept.reserve(handles.size());
  for (std::size_t ordinal = 0; ordinal < handles.size(); ++ordinal) {
    std::uint32_t handle = handles[ordinal];
    sanitizeIndexedObjectHandle(
        handle, kind, static_cast<std::uint32_t>(ordinal), wireHandleCode);
    if (handle != 0)
      kept.push_back(handle);
  }
  handles = std::move(kept);
}

bool RS_FilterDXFRW::DwgObjectWriter::remapRequiredFieldChildren(
    std::vector<std::uint32_t> &handles) {
  const DRW_Field::DwgReferencePolicy policy = DRW_Field::dwgReferencePolicy(
      filter.m_dwgW->getVersion(), DRW_Field::DwgReferenceKind::ChildField);
  if (!policy.hasHandleStreamSlot) {
    filter.m_writeFailed = true;
    return false;
  }
  std::vector<std::uint32_t> remapped;
  remapped.reserve(handles.size());
  for (std::size_t ordinal = 0; ordinal < handles.size(); ++ordinal) {
    const std::uint32_t sourceHandle = handles[ordinal];
    std::uint32_t outputHandle = 0;
    if (sourceHandle == DRW::NoHandle ||
        nativeFieldHandles.count(sourceHandle) == 0 ||
        !isLiveDwgWriteReference(
            filter.resolveDwgWriteObjectHandle(sourceHandle, &outputHandle)) ||
        outputHandle == 0 ||
        !recordRetainedReference(sourceHandle, outputHandle,
                                 DwgWriteSourceKind::Object, "FIELD child",
                                 static_cast<std::uint32_t>(ordinal),
                                 policy.wireHandleCode, true)) {
      filter.m_writeFailed = true;
      return false;
    }
    remapped.push_back(outputHandle);
  }
  handles = std::move(remapped);
  return true;
}

bool RS_FilterDXFRW::DwgObjectWriter::remapRequiredFieldObjects(
    std::vector<std::uint32_t> &handles) {
  const DRW_Field::DwgReferencePolicy policy = DRW_Field::dwgReferencePolicy(
      filter.m_dwgW->getVersion(), DRW_Field::DwgReferenceKind::Object);
  if (!policy.hasHandleStreamSlot) {
    filter.m_writeFailed = true;
    return false;
  }
  std::vector<std::uint32_t> remapped;
  remapped.reserve(handles.size());
  for (std::size_t ordinal = 0; ordinal < handles.size(); ++ordinal) {
    const std::uint32_t sourceHandle = handles[ordinal];
    std::uint32_t outputHandle = 0;
    DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
    if (sourceHandle == DRW::NoHandle ||
        !isLiveDwgWriteReference(filter.resolveDwgWriteCommonHandle(
            sourceHandle, &outputHandle, &targetKind)) ||
        outputHandle == 0 ||
        !recordRetainedReference(
            sourceHandle, outputHandle, targetKind, "FIELD object",
            static_cast<std::uint32_t>(ordinal), policy.wireHandleCode, true)) {
      filter.m_writeFailed = true;
      return false;
    }
    remapped.push_back(outputHandle);
  }
  handles = std::move(remapped);
  return true;
}

bool RS_FilterDXFRW::DwgObjectWriter::remapRequiredFieldCadValue(
    DRW_CadValue &value, const char *kind, std::uint32_t ordinal) {
  const DRW_Field::DwgReferencePolicy policy = DRW_Field::dwgReferencePolicy(
      filter.m_dwgW->getVersion(),
      DRW_Field::DwgReferenceKind::CadValueObjectId, &value);
  if (!policy.hasHandleStreamSlot)
    return true;
  const std::uint32_t sourceHandle = value.m_handle;
  std::uint32_t outputHandle = 0;
  DwgWriteSourceKind targetKind = DwgWriteSourceKind::Object;
  if (sourceHandle == DRW::NoHandle ||
      !isLiveDwgWriteReference(filter.resolveDwgWriteCommonHandle(
          sourceHandle, &outputHandle, &targetKind)) ||
      outputHandle == 0 ||
      !recordRetainedReference(sourceHandle, outputHandle, targetKind, kind,
                               ordinal, policy.wireHandleCode, true)) {
    filter.m_writeFailed = true;
    return false;
  }
  value.m_handle = outputHandle;
  return true;
}
