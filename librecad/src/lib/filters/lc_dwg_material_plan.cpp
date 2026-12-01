// SPDX-License-Identifier: GPL-2.0-or-later
#include "lc_dwg_material_plan.h"

#include <algorithm>
#include <set>

#ifdef LIBRECAD_HAS_DWG_DEFAULT_MATERIAL_PLAN
namespace lc_dwg_material_plan {
// Prepare bounded immutable references once per operation. This is not source
// authorization: physical graph, reachability and staged output are separate.
std::shared_ptr<const DxfDwgMaterialPlan> prepareDwgMaterialCandidate(
    const LC_DwgAdvancedMetadata &metadata, DRW::Version version,
    std::uint32_t root, std::uint32_t group,
    const std::map<std::uint32_t, std::string> &rootEntryName) {
  if (version != DRW::AC1024 || metadata.sourceDwgVersion() != version ||
      root != 0xCu || group != 0xDu || metadata.materials().size() != 3u) return {};
  auto plan = std::make_shared<DxfDwgMaterialPlan>();
  plan->root = root; plan->group = group;
  const auto &header = metadata.dwgHeaderMaterialSource();
  if (metadata.dwgHeaderMaterialSourceFailed() || !header || !header->target) return {};
  plan->headerMaterial = header->target;
  for (const auto &entry : rootEntryName) {
    if (entry.second == "ACAD_MATERIAL") {
      if (plan->dictionary) return {};
      plan->dictionary = entry.first;
    } else if (entry.second == "ACAD_PLOTSTYLENAME") {
      if (plan->plot) return {};
      plan->plot = entry.first;
    }
  }
  if (!plan->dictionary || !plan->plot) return {};
  for (const auto &record : metadata.dictionariesWithDefault()) {
    if (record.handle != plan->plot) continue;
    if (plan->placeholder || !record.defaultEntryHandle || record.parentHandle != root) return {};
    plan->placeholder = record.defaultEntryHandle;
  }
  if (!plan->placeholder) return {};
  std::set<std::uint32_t> handles{root, group};
  if (!handles.insert(plan->dictionary).second || !handles.insert(plan->plot).second ||
      !handles.insert(plan->placeholder).second) return {};
  std::set<std::string> names;
  for (const auto &record : metadata.materials()) {
    const auto &snapshot = record.dwgMaterialSnapshot;
    if (!snapshot || record.replayState != LC_DwgAdvancedMetadata::ReplayState::ReplayAllowed ||
        !record.handle || record.parentHandle != plan->dictionary || record.handle != snapshot->handle ||
        record.parentHandle != snapshot->parentHandle || record.name != snapshot->m_name ||
        (record.name != "Global" && record.name != "ByLayer" && record.name != "ByBlock") ||
        !names.insert(record.name).second || !handles.insert(record.handle).second ||
        !record.rawDataValid || record.rawDataVersion != version ||
        !snapshot->hasCompleteDwgSemanticFields() || !snapshot->hasDwgRawData() ||
        snapshot->dwgRawDataVersion() != version || snapshot->dwgRawData().size() > 4096u ||
        record.rawData != snapshot->dwgRawData() || record.rawDataBitSize != snapshot->dwgRawDataBitSize())
      return {};
    plan->materials.push_back(snapshot);
  }
  return plan->materials.size() == 3u ? plan : std::shared_ptr<const DxfDwgMaterialPlan>{};
}

// Validate the selected DWG-origin graph against the completed OBJECTS stage.
// Input identities remain source handles; only dictionary output expectations
// use mapped identities. The caller still owns whole-file publication policy.
bool inspectDwgDefaultMaterialOutput(
    dxfRW &writer, const dxfRW::DxfObjectsWriteView &view,
    const LC_DwgAdvancedMetadata &metadata, const DxfDwgMaterialPlan &plan) {
  try {
    std::vector<const DRW_Material *> expected;
    for (const auto &material : plan.materials) {
      if (!material) return false;
      expected.push_back(material.get());
    }
    if (!writer.inspectDxfDefaultMaterialRecords(view, expected)) return false;
    const auto dictionary = std::find_if(metadata.dictionaries().begin(), metadata.dictionaries().end(),
        [&](const auto &record) { return record.handle == plan.dictionary; });
    const auto plot = std::find_if(metadata.dictionariesWithDefault().begin(), metadata.dictionariesWithDefault().end(),
        [&](const auto &record) { return record.handle == plan.plot; });
    const auto placeholder = std::find_if(metadata.placeholders().begin(), metadata.placeholders().end(),
        [&](const auto &record) { return record.handle == plan.placeholder; });
    if (dictionary == metadata.dictionaries().end() || plot == metadata.dictionariesWithDefault().end() ||
        placeholder == metadata.placeholders().end() || plot->entries.size() != 1u ||
        plot->entries.front().name != "Normal" || plot->entries.front().handle != plan.placeholder ||
        plot->defaultEntryHandle != plan.placeholder) return false;
    const auto hex = [&writer](std::uint32_t h) { return writer.toHexStrHandle(h); };
    const auto addCommon = [&](DRW_RawDxfObject &object, const auto &record) {
      object.handle = record.handle; object.parentHandle = record.parentHandle; object.m_version = view.version;
      object.groups.emplace_back(5, hex(record.handle));
      if (!record.reactorHandles.empty()) {
        object.groups.emplace_back(102, "{ACAD_REACTORS");
        for (const auto handle : record.reactorHandles) object.groups.emplace_back(330, hex(handle));
        object.groups.emplace_back(102, "}");
      }
      object.groups.emplace_back(330, hex(record.parentHandle));
    };
    DRW_RawDxfObject plotRaw, placeholderRaw;
    plotRaw.name = "ACDBDICTIONARYWDFLT"; addCommon(plotRaw, *plot);
    plotRaw.groups.emplace_back(100, "AcDbDictionary");
    plotRaw.groups.emplace_back(281, plot->cloning);
    plotRaw.groups.emplace_back(3, "Normal");
    plotRaw.groups.emplace_back(350, hex(plan.placeholder));
    plotRaw.groups.emplace_back(100, "AcDbDictionaryWithDefault");
    plotRaw.groups.emplace_back(340, hex(plan.placeholder));
    placeholderRaw.name = "ACDBPLACEHOLDER"; addCommon(placeholderRaw, *placeholder);
    const std::vector<const DRW_RawDxfObject *> companions{&plotRaw, &placeholderRaw};
    if (!writer.inspectDxfRawObjectRecords(view, companions)) return false;
    std::vector<dxfRW::DxfDictionaryOutputExpectation> children;
    for (const auto &entry : dictionary->entries)
      children.push_back({entry.name, writer.remapHandle(entry.handle), 350});
    const std::vector<dxfRW::DxfDictionaryOutputExpectation> rootEntries{
        {"ACAD_GROUP", 0xDu, 350}, {"ACAD_PLOTSTYLENAME", writer.remapHandle(plan.plot), 350},
        {"ACAD_MATERIAL", writer.remapHandle(plan.dictionary), 350}};
    return writer.inspectDxfDictionaryOutput(view, 0xCu, 0u, 0, 1, rootEntries) &&
        writer.inspectDxfDictionaryOutput(view, 0xDu, 0xCu, 0, 1, {}) &&
        writer.inspectDxfDictionaryOutput(view, writer.remapHandle(plan.dictionary),
            0xCu, dictionary->hardOwner, dictionary->cloning, children);
  } catch (...) { return false; }
}
} // namespace lc_dwg_material_plan
#endif
