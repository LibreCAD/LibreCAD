// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef LC_DWG_MATERIAL_PLAN_H
#define LC_DWG_MATERIAL_PLAN_H

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Include capability definitions in the same order as the filter so the
// metadata class is compiled with identical codec-dependent declarations.
#if defined(LIBRECAD_SYSTEM_LIBDXFRW) && __has_include("drw_dxf_capabilities.h")
#include "drw_dxf_capabilities.h"
#endif
#include "lc_dwgadvancedmetadata.h"
#include "libdxfrw.h"
#ifdef DWGSUPPORT
#include "libdwgr.h"
#endif

#if defined(LIBRECAD_SYSTEM_LIBDXFRW) && defined(LIBDXFRW_HAS_DWG_MATERIAL_SOURCE_STATE_INSPECTOR) && \
    defined(LIBDXFRW_HAS_DWG_AC1024_PLOTSTYLE_SOURCE_INSPECTOR) && defined(LIBDXFRW_HAS_DWG_AC1024_HEADER_MATERIAL_SOURCE) && \
    defined(LIBDXFRW_HAS_DWG_MATERIAL_ROOT_SOURCE_INSPECTOR) && defined(LIBDXFRW_HAS_DXF_STAGED_DEFAULT_MATERIAL_INSPECTOR) && \
    defined(LIBDXFRW_HAS_DXF_STAGED_RAW_OBJECT_INSPECTOR) && defined(LIBDXFRW_HAS_DXF_STAGED_LAYER_MATERIAL_INSPECTOR) && \
    defined(LIBDXFRW_HAS_DXF_STAGED_HEADER_MATERIAL_INSPECTOR) && defined(LIBDXFRW_HAS_DXF_STAGED_ROOT_ENTRY_INSPECTOR) && \
    defined(LIBDXFRW_HAS_DXF_STAGED_ENTITY_MATERIAL_INSPECTOR) && defined(LIBDXFRW_HAS_DXF_STAGED_DICTIONARY_INSPECTOR) && \
    defined(LIBDXFRW_HAS_DXF_DEFAULT_PLOT_PLACEHOLDER_HANDLE) && defined(LIBDXFRW_HAS_DXF_HEADER_MATERIAL_SOURCE_HANDLER) && \
    defined(LIBDXFRW_HAS_DXF_STAGED_LAYER_PLOT_STYLE_INSPECTOR)
#define LIBRECAD_HAS_DWG_DEFAULT_MATERIAL_PLAN 1
#endif

namespace lc_dwg_material_plan {
// These optional nonvirtual queries are false on older codecs. Source and
// emitted identities are distinct; both are checked against the finalized
// writer inventory before an operation can rely on the binding.
template<typename Writer>
auto sourceObjectIdentity(Writer &writer, std::uint32_t source,
                          std::uint32_t emitted, const char *kind,
                          std::uint32_t emittedOwner, int)
    -> decltype(writer.dxfWriteSourceObjectHasIdentity(source, emitted, kind,
                                                       "OBJECTS", emittedOwner), bool()) {
  return writer.dxfWriteSourceObjectHasIdentity(source, emitted, kind, "OBJECTS", emittedOwner);
}
template<typename Writer>
bool sourceObjectIdentity(Writer &, std::uint32_t, std::uint32_t,
                          const char *, std::uint32_t, long) { return false; }

template<typename Writer>
auto sourceEntityIdentity(Writer &writer, std::uint32_t source,
                          std::uint32_t emitted, std::uint32_t emittedOwner, int)
    -> decltype(writer.dxfWriteSourceEntityHasIdentity(source, emitted, "LINE",
                                                       "ENTITIES", emittedOwner), bool()) {
  return writer.dxfWriteSourceEntityHasIdentity(source, emitted, "LINE", "ENTITIES", emittedOwner);
}
template<typename Writer>
bool sourceEntityIdentity(Writer &, std::uint32_t, std::uint32_t,
                          std::uint32_t, long) { return false; }

template<typename Writer>
auto sourceIdentityQueriesAvailable(Writer &writer, int)
    -> decltype(writer.setDxfWriteRecordInventoryEnabled(true, 4096u),
                writer.dxfWriteSourceObjectHasIdentity(1u, 1u, "MATERIAL", "OBJECTS", 1u),
                writer.dxfWriteSourceEntityHasIdentity(1u, 1u, "LINE", "ENTITIES", 1u), bool()) {
  return true;
}
template<typename Writer>
bool sourceIdentityQueriesAvailable(Writer &, long) { return false; }

template<typename Writer>
auto enableSourceInventory(Writer &writer, int)
    -> decltype(writer.setDxfWriteRecordInventoryEnabled(true, 4096u), bool()) {
  writer.setDxfWriteRecordInventoryEnabled(true, 4096u);
  return true;
}
template<typename Writer>
bool enableSourceInventory(Writer &, long) { return false; }

template<typename Writer>
auto registerGeneratedDictionaries(Writer &writer, std::uint32_t root,
                                   std::uint32_t group, int)
    -> decltype(writer.setGeneratedDictionarySourceHandles(root, group), bool()) {
  return writer.setGeneratedDictionarySourceHandles(root, group);
}
template<typename Writer>
bool registerGeneratedDictionaries(Writer &, std::uint32_t, std::uint32_t, long) { return false; }

#ifdef LIBRECAD_HAS_DWG_DEFAULT_MATERIAL_PLAN
struct DxfDwgMaterialPlan {
  std::uint32_t root = 0, group = 0, dictionary = 0, plot = 0, placeholder = 0, headerMaterial = 0;
  std::vector<std::shared_ptr<const DRW_Material>> materials;
};

std::shared_ptr<const DxfDwgMaterialPlan> prepareDwgMaterialCandidate(
    const LC_DwgAdvancedMetadata &metadata, DRW::Version version,
    std::uint32_t root, std::uint32_t group,
    const std::map<std::uint32_t, std::string> &rootEntryName);

bool inspectDwgDefaultMaterialOutput(
    dxfRW &writer, const dxfRW::DxfObjectsWriteView &view,
    const LC_DwgAdvancedMetadata &metadata, const DxfDwgMaterialPlan &plan);
#endif
} // namespace lc_dwg_material_plan
#endif // LC_DWG_MATERIAL_PLAN_H
