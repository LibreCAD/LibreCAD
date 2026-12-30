/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2025 LibreCAD.org
 * Copyright (C) 2025 sand1024
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#include "lc_copyutils.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QHash>
#include <QSet>

#include "lc_linemath.h"
#include "lc_insertexpansionvalidation.h"
#include "lc_offsetcurvetransform.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_clipboard.h"
#include "rs_debug.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_modification.h"
#include "rs_point.h"
#include "rs_spline.h"
#include "rs_units.h"

namespace { struct DefinitionCachePlans; }

namespace LC_CopyUtils {
    bool doCopyEntity(RS_Entity* e, const RS_Vector& ref, RS_Graphic* clipboardGraphic,
                      bool& tablesContaminated, std::vector<RS_Graphic*>& acceptedGraphics,
                      std::unordered_set<RS_Graphic*>& acceptedGraphicSet,
                      std::vector<QString>& acceptedCacheNames);
    struct CopyBlockBudget {
        std::size_t remaining = std::size_t{4} << 20;
        unsigned depth = 0;
        DefinitionCachePlans* definitionCaches = nullptr;
    };
    bool doCopyInsert(const RS_Insert* insert, RS_Graphic* graphic, unsigned provenance,
                      CopyBlockBudget& budget);

    RS_PasteData::RS_PasteData(const RS_Vector& insertionPoint, const double factor, const double angle) : insertionPoint{insertionPoint},
        factor{factor}, angle{angle} {
    }
}

namespace {
// A block clone recursively copies every child of live top-level entities,
// including deleted descendants inside a live container.  Its later INSERT
// refresh must not visit borrowed children from the source tree.
bool canCopyInsertBlocks(const RS_Insert& insert, std::unordered_set<RS_Graphic*>* graphics = nullptr,
                         std::vector<RS_Graphic*>* orderedGraphics = nullptr,
                         std::size_t* sharedRemaining = nullptr,
                         std::vector<const RS_Insert*>* definitionCaches = nullptr,
                         bool refreshInitial = true) {
    constexpr std::size_t limit = std::size_t{1} << 20;
    std::vector<const RS_Block*> blocks;
    std::unordered_set<const RS_Block*> seenBlocks;
    std::unordered_set<const RS_Entity*> seenEntities;
    std::unordered_map<const RS_Block*, std::vector<const RS_Block*>> edges;
    std::unordered_map<const RS_Block*, std::vector<const RS_Block*>> expansionEdges;
    std::vector<const RS_Block*> refreshRoots;
    const auto* initial = insert.getBlockForInsert();
    if (!initial) return false;
    if (refreshInitial && insert.isUpdateEnabled()) refreshRoots.push_back(initial);
    const auto rememberGraphic = [&](RS_Graphic* graphic) {
        if (graphics && graphic && graphics->insert(graphic).second && orderedGraphics)
            orderedGraphics->push_back(graphic);
    };
    rememberGraphic(insert.getGraphic());
    blocks.push_back(initial);
    std::size_t visits = 0;
    while (!blocks.empty()) {
        const RS_Block* block = blocks.back();
        blocks.pop_back();
        if (!seenBlocks.insert(block).second) continue;
        if (sharedRemaining && *sharedRemaining == 0) return false;
        if (sharedRemaining) --*sharedRemaining;
        rememberGraphic(block->getGraphic());
        if (block->count() > limit - visits ||
            blocks.size() > limit - visits - block->count()) return false;
        struct PendingEntity { const RS_Entity* entity; bool inCache; };
        std::vector<PendingEntity> pending;
        for (const RS_Entity* child : *block) {
            if (!child || child->getFlag(RS2::FlagDeleted)) continue;
            if (!LC_OffsetCurveTransform::canCloneOwnedHatches(*child)) return false;
            pending.push_back({child, false});
        }
        while (!pending.empty()) {
            const auto item = pending.back();
            const RS_Entity* entity = item.entity;
            pending.pop_back();
            if (++visits > limit || !seenEntities.insert(entity).second) return false;
            // Transfer visits each definition entity in both the source and
            // its clone. Reserve both visits before any destination mutation.
            if (sharedRemaining && *sharedRemaining < 2) return false;
            if (sharedRemaining) *sharedRemaining -= 2;
            if (const auto* nested = dynamic_cast<const RS_Insert*>(entity)) {
                // A definition-owned disabled cache survives updateInserts();
                // stage it for destination-owned remapping before publishing.
                if (!item.inCache && !nested->isUpdateEnabled() && nested->count() != 0) {
                    if (typeid(*nested) != typeid(RS_Insert) || !definitionCaches) return false;
                    definitionCaches->push_back(nested);
                }
                const auto* nestedBlock = nested->getBlockForInsert();
                if (!nestedBlock) return false;
                if (blocks.size() >= limit - visits ||
                    pending.size() > limit - visits - blocks.size() - 1) return false;
                edges[block].push_back(nestedBlock);
                if (!item.inCache) {
                    // Expansion follows definition INSERTs even when disabled;
                    // an enabled definition child is also refreshed on its own.
                    expansionEdges[block].push_back(nestedBlock);
                    if (nested->isUpdateEnabled()) refreshRoots.push_back(nestedBlock);
                }
                blocks.push_back(nestedBlock);
            }
            if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                if (!container->isOwner() || container->size() > limit - visits ||
                    blocks.size() > limit - visits - container->size() ||
                    pending.size() > limit - visits - container->size() - blocks.size()) return false;
                for (const RS_Entity* child : *container)
                    if (child) pending.push_back({child, item.inCache || entity->rtti() == RS2::EntityInsert});
            }
        }
    }
    // Only definition INSERTs are expanded. References found solely inside a
    // retained cache must still be transferred, but they do not make the
    // surrounding block's expansion graph cyclic. An enabled selected INSERT
    // and every enabled INSERT in a transferred definition can be refreshed;
    // refuse before publication if either would reach a definition cycle.
    struct Frame { const RS_Block* block; std::size_t next; };
    std::unordered_map<const RS_Block*, unsigned> state;
    std::unordered_map<const RS_Block*, std::size_t> expansionHeight;
    std::vector<Frame> stack;
    for (const auto* root : refreshRoots) {
        if (state[root] == 2) continue;
        state[root] = 1;
        expansionHeight[root] = 1;
        stack.push_back({root, 0});
        while (!stack.empty()) {
            auto& frame = stack.back();
            auto& children = expansionEdges[frame.block];
            if (frame.next == children.size()) {
                state[frame.block] = 2;
                stack.pop_back();
                continue;
            }
            const auto* child = children[frame.next];
            if (state[child] == 1) return false;
            if (state[child] == 0) {
                if (stack.size() >= RS_InsertExpansionBudget::DefaultMaxNestingDepth) return false;
                state[child] = 1;
                expansionHeight[child] = 1;
                stack.push_back({child, 0});
            } else {
                expansionHeight[frame.block] = std::max(expansionHeight[frame.block],
                                                        expansionHeight[child] + 1);
                if (expansionHeight[frame.block] > RS_InsertExpansionBudget::DefaultMaxNestingDepth) return false;
                ++frame.next;
            }
        }
    }

    // Transfer can revisit a definition via a finite cache. It publishes a
    // block before visiting its dependencies, so a back edge terminates at the
    // already-present block. A graph of at most the depth limit cannot exceed
    // that limit: every recursive visit before a repeated block is distinct.
    // For larger graphs retain the precise acyclic depth check and refuse
    // cycles conservatively before publication.
    if (seenBlocks.size() > RS_InsertExpansionBudget::DefaultMaxNestingDepth) {
        state.clear();
        std::unordered_map<const RS_Block*, std::size_t> height;
        for (const auto* root : seenBlocks) {
            if (state[root] == 2) continue;
            state[root] = 1;
            height[root] = 1;
            stack.push_back({root, 0});
            while (!stack.empty()) {
                auto& frame = stack.back();
                auto& children = edges[frame.block];
                if (frame.next == children.size()) {
                    state[frame.block] = 2;
                    stack.pop_back();
                    continue;
                }
                const RS_Block* child = children[frame.next];
                if (state[child] == 1) return false;
                if (state[child] == 0) {
                    if (stack.size() >= RS_InsertExpansionBudget::DefaultMaxNestingDepth) return false;
                    state[child] = 1;
                    height[child] = 1;
                    stack.push_back({child, 0});
                } else {
                    height[frame.block] = std::max(height[frame.block], height[child] + 1);
                    if (height[frame.block] > RS_InsertExpansionBudget::DefaultMaxNestingDepth) return false;
                    ++frame.next;
                }
            }
        }
    }
    return true;
}

// A disabled INSERT deliberately keeps its cached geometry. Stage that cache
// independently: refreshing it would discard stale but visible geometry, while
// translating only the INSERT's source data would leave its display unmoved.
using LayerOwners = std::unordered_map<const RS_Layer*, RS_Graphic*>;

struct DisabledCachePlan {
    std::shared_ptr<const LayerOwners> layerOwners;
    RS_Layer* originalLayer = nullptr;
    std::vector<std::unique_ptr<RS_Entity>> children;
    std::vector<const RS_Insert*> dependencies;
    std::vector<QString> lineTypeNames;
    QSet<QString> seenLineTypes;
};

struct DefinitionCachePlans {
    std::unordered_map<const RS_Insert*, DisabledCachePlan> plans;
    std::vector<const RS_Insert*> order;
};

// Discover block definitions used only by an INSERT's retained cache before
// collecting layer owners or publishing any table records. Shared budgets
// cover all cache roots and their referenced definition graphs.
bool discoverCachedInsertDependencies(const RS_Insert& source,
        std::unordered_set<RS_Graphic*>& graphics, std::vector<RS_Graphic*>* orderedGraphics,
        std::size_t& graphRemaining, DisabledCachePlan& plan,
        std::vector<const RS_Insert*>* definitionCaches = nullptr) {
    struct Node { const RS_Entity* entity; unsigned depth; };
    constexpr std::size_t limit = std::size_t{1} << 20;
    constexpr unsigned maxDepth = RS_InsertExpansionBudget::DefaultMaxNestingDepth;
    if (!source.isOwner() || source.size() > limit) return false;
    std::vector<Node> pending;
    for (const auto* child : source) pending.push_back({child, 1});
    std::unordered_set<const RS_Entity*> seen;
    while (!pending.empty()) {
        const Node node = pending.back();
        pending.pop_back();
        if (!node.entity || node.depth > maxDepth || seen.size() >= limit ||
            !seen.insert(node.entity).second) return false;
        if (const auto* nested = dynamic_cast<const RS_Insert*>(node.entity)) {
            if (typeid(*nested) != typeid(RS_Insert) || !nested->isOwner() ||
                !canCopyInsertBlocks(*nested, &graphics, orderedGraphics, &graphRemaining, definitionCaches, false)) return false;
            plan.dependencies.push_back(nested);
        }
        if (const auto* container = dynamic_cast<const RS_EntityContainer*>(node.entity)) {
            if (!container->isOwner() || container->size() > limit - seen.size() ||
                pending.size() > limit - seen.size() - container->size()) return false;
            for (const auto* child : *container) pending.push_back({child, node.depth + 1});
        }
    }
    return true;
}

bool inspectDisabledCache(const RS_Entity& root,
                          const LayerOwners& owners,
                          std::size_t& remaining, DisabledCachePlan* captureNames = nullptr) {
    std::vector<const RS_Entity*> pending{&root};
    std::unordered_set<const RS_Entity*> seen;
    while (!pending.empty()) {
        const auto* entity = pending.back();
        pending.pop_back();
        if (!entity || !seen.insert(entity).second || remaining == 0) return false;
        --remaining;
        // Transparent groups, INSERTs and primitive leaves have a checked
        // cache transform here. Other entities may regenerate derived data or
        // require additional metadata handling.
        switch (entity->rtti()) {
        case RS2::EntityContainer:
            if (typeid(*entity) != typeid(RS_EntityContainer)) return false;
            break;
        case RS2::EntityInsert:
            if (typeid(*entity) != typeid(RS_Insert)) return false;
            break;
        case RS2::EntityLine:
            if (typeid(*entity) != typeid(RS_Line)) return false;
            break;
        case RS2::EntityPoint:
            if (typeid(*entity) != typeid(RS_Point)) return false;
            break;
        case RS2::EntityCircle:
            if (typeid(*entity) != typeid(RS_Circle)) return false;
            break;
        case RS2::EntityArc:
            if (typeid(*entity) != typeid(RS_Arc)) return false;
            break;
        case RS2::EntityEllipse:
            if (typeid(*entity) != typeid(RS_Ellipse)) return false;
            break;
        case RS2::EntitySpline: {
            // A spline's displayed lines can be stale independently of its
            // source net. Admit only exact, owning ordinary splines whose
            // display contains the line primitives we can stage faithfully.
            const auto* spline = dynamic_cast<const RS_Spline*>(entity);
            if (!spline || typeid(*spline) != typeid(RS_Spline) || !spline->isOwner()) return false;
            for (const auto* child : *spline)
                if (!child || typeid(*child) != typeid(RS_Line)) return false;
            break;
        }
        default:
            return false;
        }
        if (const auto* layer = entity->getLayer(false); layer && owners.count(layer) == 0) return false;
        if (captureNames) {
            const auto remember = [&](const QString& name) {
                if (!name.trimmed().isEmpty() && !captureNames->seenLineTypes.contains(name)) {
                    captureNames->seenLineTypes.insert(name);
                    captureNames->lineTypeNames.push_back(name);
                }
            };
            const auto pen = entity->getPen(false);
            if (pen.getLineTypeFoldId() != 0) remember(pen.getLineTypeName());
        }
        if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
            if (!container->isOwner() || pending.size() > remaining ||
                container->size() > remaining - pending.size()) return false;
            for (const auto* child : *container) pending.push_back(child);
        }
    }
    return true;
}

// Clone only one level at a time, so a deeply nested cache does not repeatedly
// clone every descendant. INSERT source data and its old cache are transformed
// separately: refreshing an enabled nested INSERT would discard stale display.
std::unique_ptr<RS_Entity> stageCachedNode(const RS_Entity& source,
        const LC_OffsetCurveTransform::Steps& steps, unsigned depth) {
    if (depth > RS_InsertExpansionBudget::DefaultMaxNestingDepth) return {};
    if (typeid(source) == typeid(RS_Spline)) {
        const auto& original = static_cast<const RS_Spline&>(source);
        // Existing spline transforms correctly transport its source net and
        // fit binding, but regenerate display. Keep the original cached lines
        // instead, transformed independently by exactly the same steps.
        auto prepared = LC_OffsetCurveTransform::prepare(original, steps);
        auto* staged = dynamic_cast<RS_Spline*>(prepared.entity.get());
        if (!prepared || prepared.keptPlain || !staged || !staged->isOwner()) return {};
        staged->reparent(nullptr);
        const bool autoBorders = staged->getAutoUpdateBorders();
        staged->setAutoUpdateBorders(false);
        staged->clear();
        for (const auto* child : original) {
            if (!child || typeid(*child) != typeid(RS_Line)) return {};
            auto result = stageCachedNode(*child, steps, depth + 1);
            if (!result) return {};
            result->setParent(staged);
            staged->addEntity(result.get());
            result.release();
        }
        staged->setAutoUpdateBorders(autoBorders);
        staged->RS_EntityContainer::calculateBorders();
        return std::move(prepared.entity);
    }
    if (const auto* insert = dynamic_cast<const RS_Insert*>(&source)) {
        auto shell = insert->cloneWithoutCache();
        shell->reparent(nullptr);
        shell->setUpdateEnabled(false);
        auto prepared = LC_OffsetCurveTransform::prepare(*shell, steps);
        if (!prepared || prepared.keptPlain) return {};
        auto* staged = dynamic_cast<RS_Insert*>(prepared.entity.get());
        if (!staged) return {};
        staged->reparent(nullptr);
        staged->setUpdateEnabled(false);
        std::vector<std::unique_ptr<RS_Entity>> children;
        children.reserve(insert->size());
        for (const auto* child : *insert) {
            if (!child) return {};
            auto result = stageCachedNode(*child, steps, depth + 1);
            if (!result) return {};
            result->setParent(nullptr);
            children.push_back(std::move(result));
        }
        if (!staged->replaceDetachedDisabledCache(std::move(children))) return {};
        staged->setUpdateEnabled(insert->isUpdateEnabled());
        return std::move(prepared.entity);
    }
    if (typeid(source) == typeid(RS_EntityContainer)) {
        const auto& original = static_cast<const RS_EntityContainer&>(source);
        auto group = std::make_unique<RS_EntityContainer>(original, false);
        group->reparent(nullptr);
        const bool autoBorders = group->getAutoUpdateBorders();
        group->setAutoUpdateBorders(false);
        for (const auto* child : original) {
            if (!child) return {};
            auto result = stageCachedNode(*child, steps, depth + 1);
            if (!result) return {};
            result->setParent(group.get());
            group->addEntity(result.get());
            result.release();
        }
        group->setAutoUpdateBorders(autoBorders);
        group->calculateBorders();
        return group;
    }
    auto prepared = LC_OffsetCurveTransform::prepare(source, steps);
    if (!prepared || prepared.keptPlain) return {};
    prepared.entity->setParent(nullptr);
    return std::move(prepared.entity);
}

std::shared_ptr<const LayerOwners> collectLayerOwners(const std::unordered_set<RS_Graphic*>& graphics) {
    constexpr std::size_t limit = std::size_t{1} << 20;
    auto owners = std::make_shared<LayerOwners>();
    std::size_t layers = 0;
    for (auto* graphic : graphics) {
        if (!graphic || graphic->countLayers() > limit - layers) return {};
        layers += graphic->countLayers();
        for (unsigned i = 0; i < graphic->countLayers(); ++i)
            if (auto* layer = graphic->layerAt(i)) owners->emplace(layer, graphic);
    }
    return owners;
}

bool prepareDisabledCache(const RS_Insert& source, const LC_OffsetCurveTransform::Steps& steps,
                          const std::shared_ptr<const LayerOwners>& owners,
                          DisabledCachePlan& plan, std::size_t* sharedRemaining = nullptr, bool checkRootLayer = false) {
    constexpr std::size_t limit = std::size_t{1} << 20;
    if (!owners || !source.isOwner() || source.size() > limit) return false;
    plan.layerOwners = owners;
    plan.originalLayer = source.getLayer(false);
    if (checkRootLayer && plan.originalLayer && !owners->count(plan.originalLayer)) return false;
    plan.children.reserve(source.size());
    std::size_t localRemaining = limit;
    auto& remaining = sharedRemaining ? *sharedRemaining : localRemaining;
    for (const auto* child : source) {
        if (!child || !inspectDisabledCache(*child, *owners, remaining, &plan)) return false;
        auto prepared = stageCachedNode(*child, steps, 1);
        // Copy must not silently discard editable native-offset metadata.
        if (!prepared || !inspectDisabledCache(*prepared, *owners, remaining)) return false;
        prepared->setParent(nullptr);
        plan.children.push_back(std::move(prepared));
    }
    return true;
}

// Build all definition-owned cache replacements before destination tables change.
// Shared cache and graph budgets prevent many roots from multiplying the work.
bool prepareDefinitionCaches(std::vector<const RS_Insert*>& roots,
        std::unordered_set<RS_Graphic*>& graphics, std::vector<RS_Graphic*>* orderedGraphics,
        std::size_t& graphRemaining, DefinitionCachePlans& plans,
        std::shared_ptr<const LayerOwners>& owners) {
    std::size_t cacheRemaining = std::size_t{1} << 20;
    std::vector<const RS_Insert*> ordered;
    for (std::size_t index = 0; index < roots.size(); ++index) {
        const auto* root = roots[index];
        if (plans.plans.find(root) != plans.plans.end()) continue;
        auto& plan = plans.plans[root];
        ordered.push_back(root);
        plans.order.push_back(root);
        // Dependencies may introduce further definition-owned caches. Append
        // them to the same bounded queue and reach a fixed point before copy.
        if (!discoverCachedInsertDependencies(*root, graphics, orderedGraphics, graphRemaining, plan, &roots)) return false;
    }
    // Collect all graphics first: a cache layer may belong to a graphic reached
    // by a later definition's explicit block source.
    if (ordered.empty()) return true;
    owners = collectLayerOwners(graphics);
    if (!owners) return false;
    for (const auto* root : ordered) {
        auto& plan = plans.plans.at(root);
        if (!prepareDisabledCache(*root, {}, owners, plan, &cacheRemaining, true)) return false;
    }
    return true;
}

bool remapDisabledLayer(RS_Entity& entity, const LayerOwners& owners, RS_Graphic& destination) {
    if (auto* layer = entity.getLayer(false)) {
        const auto owner = owners.find(layer);
        if (owner == owners.end() || !owner->second->getLayerList()->contains(layer)) return false;
        auto* replacement = destination.findLayer(layer->getName());
        if (!replacement) {
            replacement = layer->clone();
            destination.addLayer(replacement);
        }
        entity.setLayer(replacement);
    }
    return true;
}

// Preflight the definitions that will actually win by name in the destination.
// Source-only graph checks cannot see a cycle introduced by an existing block
// that is reused instead of the source's same-named block.
bool canPublishInsertTo(const RS_Insert& selected, RS_Graphic& destination,
                        const DisabledCachePlan& selectedCache,
                        const DefinitionCachePlans& definitionCaches,
                        bool refreshExisting, const RS_InsertData& selectedData) {
  try {
    constexpr std::size_t limit = std::size_t{4} << 20;
    constexpr auto depthLimit = RS_InsertExpansionBudget::DefaultMaxNestingDepth;
    std::size_t remaining = limit;
    const auto charge = [&]() {
        if (remaining == 0) return false;
        --remaining;
        return true;
    };
    const auto key = [](const QString& name) { return name.normalized(QString::NormalizationForm_C); };
    QHash<QString, const RS_Block*> destinationBlocks;
    if (destination.countBlocks() > remaining) return false;
    for (unsigned i = 0; i < destination.countBlocks(); ++i) {
        if (!charge()) return false;
        const auto* block = destination.blockAt(i);
        if (!block || block->isDeleted()) continue;
        const auto name = key(block->getName());
        if (!destinationBlocks.contains(name)) destinationBlocks.insert(name, block);
    }

    // Follow the same definition/retained-cache dependency order as transfer.
    // The first copied source definition of a name wins unless destination
    // already owns that name. No destination tables are changed here.
    struct Task { const RS_Insert* insert; unsigned depth; };
    std::vector<Task> pending;
    for (auto it = selectedCache.dependencies.rbegin(); it != selectedCache.dependencies.rend(); ++it)
        pending.push_back({*it, 0});
    pending.push_back({&selected, 0});
    QHash<QString, const RS_Block*> planned;
    std::vector<const RS_Block*> plannedOrder;
    enum class Walk { Transfer, Expansion, Refresh };
    const auto collectInserts = [&](const RS_EntityContainer& root, Walk mode, auto&& callback) {
        std::vector<const RS_Entity*> entities;
        std::unordered_set<const RS_Entity*> seen;
        if (root.size() > remaining) return false;
        for (const auto* entity : root)
            if (entity && (mode == Walk::Refresh || !entity->isDeleted())) entities.push_back(entity);
        while (!entities.empty()) {
            const auto* entity = entities.back();
            entities.pop_back();
            if (!charge() || !seen.insert(entity).second) return false;
            if (entity->rtti() == RS2::EntityInsert) {
                // updateInserts() clears deleted INSERTs without expanding them.
                if (mode != Walk::Refresh || !entity->isDeleted())
                    if (!callback(*static_cast<const RS_Insert*>(entity))) return false;
            } else if (mode == Walk::Transfer || entity->rtti() != RS2::EntityHatch) {
                if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                    if (container->size() > remaining || entities.size() > remaining - container->size())
                        return false;
                    // updateInserts() descends through deleted containers, while
                    // expansion skips deleted children. Transfer also visits
                    // deleted descendants of live containers.
                    for (const auto* child : *container)
                        if (child && (mode != Walk::Expansion || !child->isDeleted())) entities.push_back(child);
                }
            }
        }
        return true;
    };
    while (!pending.empty()) {
        if (!charge()) return false;
        const auto task = pending.back();
        pending.pop_back();
        const auto* block = task.insert ? task.insert->getBlockForInsert() : nullptr;
        if (!block) return false;
        const auto name = key(block->getName());
        if (destinationBlocks.contains(name) || planned.contains(name)) continue;
        if (task.depth >= depthLimit) return false;
        planned.insert(name, block);
        plannedOrder.push_back(block);
        std::vector<const RS_Insert*> dependencies;
        if (!collectInserts(*block, Walk::Transfer, [&](const RS_Insert& nested) {
                dependencies.push_back(&nested);
                const auto found = definitionCaches.plans.find(&nested);
                if (found != definitionCaches.plans.end())
                    dependencies.insert(dependencies.end(), found->second.dependencies.begin(),
                                        found->second.dependencies.end());
                return dependencies.size() <= remaining;
            })) return false;
        if (dependencies.size() > remaining || pending.size() > remaining - dependencies.size()) return false;
        for (auto it = dependencies.rbegin(); it != dependencies.rend(); ++it)
            pending.push_back({*it, task.depth + 1});
    }

    struct Node { const RS_Block* block; bool planned; };
    const auto resolveName = [&](const QString& name) -> Node {
        const auto normalized = key(name);
        const auto existing = destinationBlocks.constFind(normalized);
        if (existing != destinationBlocks.cend()) return {*existing, false};
        const auto copied = planned.constFind(normalized);
        if (copied != planned.cend()) return {*copied, true};
        return {nullptr, false};
    };
    const auto resolve = [&](const RS_Insert& insert, bool inPlannedBlock) -> Node {
        const auto* explicitSource = insert.getData().blockSource;
        if (inPlannedBlock || explicitSource == destination.getBlockList() ||
            (!explicitSource && insert.getGraphic() == &destination))
            return resolveName(insert.getName());
        return {insert.getBlockForInsert(), false};
    };

    struct Vertex {
        Node node;
        std::vector<std::size_t> children;
        std::vector<std::size_t> parents;
        bool missing = false;
        bool reachesPlanned = false;
    };
    std::vector<Vertex> vertices;
    std::unordered_map<const RS_Block*, std::size_t> existingIds, plannedIds;
    std::vector<std::size_t> work;
    const auto addNode = [&](Node node) -> std::size_t {
        auto& ids = node.planned ? plannedIds : existingIds;
        const auto found = ids.find(node.block);
        if (found != ids.end()) return found->second;
        const auto id = vertices.size();
        ids.emplace(node.block, id);
        vertices.push_back({node, {}, {}, false, false});
        work.push_back(id);
        return id;
    };
    struct Root { std::size_t id; bool strict; RS_InsertData data; };
    std::vector<Root> roots;
    const auto addRoot = [&](Node node, bool strict, const RS_InsertData& data) {
        if (!node.block) return !strict;
        if (!charge()) return false;
        roots.push_back({addNode(node), strict, data});
        return true;
    };
    if (selected.isUpdateEnabled() && !addRoot(resolveName(selected.getName()), true, selectedData)) return false;
    // Newly copied block definitions refresh their enabled INSERTs even when
    // the selected root itself retains a disabled cache.
    for (const auto* block : plannedOrder) {
        if (!collectInserts(*block, Walk::Refresh, [&](const RS_Insert& nested) {
                return !nested.isUpdateEnabled() || addRoot(resolve(nested, true), true, nested.getData());
            })) return false;
    }
    // Paste's final updateInserts() also refreshes existing document entities.
    // Unrelated pre-existing missing/cyclic graphs must not block the paste;
    // validate them only when they can reach one of the planned definitions.
    if (refreshExisting && !collectInserts(destination, Walk::Refresh, [&](const RS_Insert& existing) {
            return !existing.isUpdateEnabled() || addRoot(resolve(existing, false), false, existing.getData());
        })) return false;

    while (!work.empty()) {
        const auto id = work.back();
        work.pop_back();
        const auto node = vertices[id].node;
        if (!node.block || !charge()) return false;
        if (!collectInserts(*node.block, Walk::Expansion, [&](const RS_Insert& nested) {
                const auto child = resolve(nested, node.planned);
                if (!child.block) {
                    vertices[id].missing = true;
                    return true;
                }
                if (!charge()) return false;
                const auto childId = addNode(child);
                vertices[id].children.push_back(childId);
                vertices[childId].parents.push_back(id);
                return true;
            })) return false;
    }
    std::vector<std::size_t> propagation;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (vertices[i].node.planned) {
            vertices[i].reachesPlanned = true;
            propagation.push_back(i);
        }
    }
    while (!propagation.empty()) {
        const auto id = propagation.back();
        propagation.pop_back();
        for (const auto parent : vertices[id].parents) {
            if (!charge()) return false;
            if (!vertices[parent].reachesPlanned) {
                vertices[parent].reachesPlanned = true;
                propagation.push_back(parent);
            }
        }
    }
    struct Frame { std::size_t id; std::size_t next; };
    std::vector<unsigned char> state(vertices.size(), 0);
    std::vector<std::size_t> height(vertices.size(), 1);
    std::vector<Frame> stack;
    for (const auto& root : roots) {
        if (!root.strict && !vertices[root.id].reachesPlanned) continue;
        if (state[root.id] == 2) continue;
        state[root.id] = 1;
        stack.push_back({root.id, 0});
        while (!stack.empty()) {
            if (!charge()) return false;
            auto& frame = stack.back();
            const auto& vertex = vertices[frame.id];
            if (vertex.missing) return false;
            if (frame.next == vertex.children.size()) {
                state[frame.id] = 2;
                stack.pop_back();
                continue;
            }
            const auto child = vertex.children[frame.next];
            if (state[child] == 1) return false;
            if (state[child] == 0) {
                if (stack.size() >= depthLimit) return false;
                state[child] = 1;
                stack.push_back({child, 0});
            } else {
                height[frame.id] = std::max(height[frame.id], height[child] + 1);
                if (height[frame.id] > depthLimit) return false;
                ++frame.next;
            }
        }
    }
    // Check the transforms against the blocks that will actually win in the
    // destination. A valid source expansion can overflow when a same-named
    // destination block has a different base point, or when nested transforms
    // compose. Mirror the expansion's cell and leaf checks before publishing
    // any definitions, tables or entities.
    struct ExpansionWork {
        Node node;
        RS_InsertData data;
        LC_InsertTransform transform;
        int column = 0;
        int row = 0;
        std::size_t index = 0;
        bool cell = true;
    };
    const RS_InsertExpansionBudget budget;
    for (const auto& root : roots) {
        if (!root.strict && !vertices[root.id].reachesPlanned) continue;
        std::vector<ExpansionWork> expansion{{vertices[root.id].node, root.data, {}}};
        std::size_t instances = 0, leaves = 0;
        while (!expansion.empty()) {
            if (!charge()) return false;
            auto item = std::move(expansion.back());
            expansion.pop_back();
            if (item.cell) {
                if (item.data.cols <= 0 || item.data.rows <= 0 ||
                    static_cast<std::size_t>(item.data.cols) > budget.maxArrayInstances /
                        static_cast<std::size_t>(item.data.rows) ||
                    instances++ >= budget.maxArrayInstances) return false;
                LC_InsertTransform child, composed;
                if (LC_InsertTransform::fromInsert(item.data, item.node.block->getBasePoint(),
                        item.column, item.row, child) != LC_InsertTransformStatus::Ok ||
                    !LC_InsertTransform::compose(item.transform, child, composed)) return false;
                int nextColumn = item.column, nextRow = item.row + 1;
                if (nextRow >= item.data.rows) { nextRow = 0; ++nextColumn; }
                if (nextColumn < item.data.cols) {
                    auto next = item;
                    next.column = nextColumn;
                    next.row = nextRow;
                    expansion.push_back(std::move(next));
                }
                item.cell = false;
                item.transform = composed;
                expansion.push_back(std::move(item));
            } else if (item.index < item.node.block->count()) {
                const auto* entity = item.node.block->entityAt(static_cast<int>(item.index));
                auto next = item;
                ++next.index;
                expansion.push_back(std::move(next));
                if (!entity || entity->isDeleted()) continue;
                if (entity->rtti() == RS2::EntityInsert) {
                    const auto& nested = static_cast<const RS_Insert&>(*entity);
                    const auto child = resolve(nested, item.node.planned);
                    if (!child.block) return false;
                    expansion.push_back({child, nested.getData(), item.transform});
                } else {
                    LC_InsertTransformParts parts;
                    if (leaves++ >= budget.maxDerivedEntities ||
                        item.transform.decomposeForExpansion(parts) != LC_InsertTransformDecompositionStatus::Ok ||
                        !lcInsertPrimitiveTransformFinite(*entity, item.transform, parts))
                        return false;
                }
            }
        }
    }
    return true;
  } catch (const std::bad_alloc&) {
    return false;
  } catch (const std::length_error&) {
    return false;
  }
}

bool remapDisabledCache(DisabledCachePlan& plan, RS_Graphic& destination) {
    std::vector<RS_Entity*> pending;
    for (const auto& child : plan.children) pending.push_back(child.get());
    while (!pending.empty()) {
        auto* entity = pending.back();
        pending.pop_back();
        if (auto* insert = dynamic_cast<RS_Insert*>(entity))
            insert->rebindExplicitBlockSource(*destination.getBlockList());
        if (!remapDisabledLayer(*entity, *plan.layerOwners, destination)) return false;
        if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child : *container) pending.push_back(child);
    }
    return true;
}


}

/**
 * @brief getPasteScale - find scaling factor for pasting
 * @param userFactor user provided factor
 * @param source - source graphic. If source is nullptr, the graphic on the clipboard is used instead
 * @param destination the target graphic
 * @return
 */
RS_Vector LC_CopyUtils::getInterGraphicsScaleFactor(const double userFactor, const RS_Graphic* source, const RS_Graphic* destination) {
    Q_ASSERT(source != nullptr && destination != nullptr);

    // adjust scaling factor for units conversion in case of clipboard paste
    double factor = LC_LineMath::isMeaningful(userFactor) ? userFactor : 1.0;

    // graphics from the clipboard need to be scaled. From the part lib not:
    const RS2::Unit sourceUnit = source->getUnit();
    const RS2::Unit destinationUnit = destination->getUnit();
    if (sourceUnit != destinationUnit) {
        factor = RS_Units::convert(factor, sourceUnit, destinationUnit);
    }
    // scale factor as vector
    return {factor, factor};
}

void LC_CopyUtils::copyLineTypesForExport(const RS_Graphic& source, RS_Graphic& target) {
    // Paste keeps the destination's built-ins. A new export drawing needs the
    // source's definitions, even when an imported record replaced a built-in.
    for (unsigned i = 0; i < source.countLineTypes(); ++i) {
        const auto* entry = source.lineTypeAt(i);
        auto* copy = new LC_LineType(entry->name);
        copy->description = entry->description;
        copy->pattern = entry->pattern;
        target.addLineType(copy);
    }
}

/**
 * Copies all selected entities from the given container to the clipboard.
 * Layers and blocks that are needed are also copied if the container is
 * or is part of an RS_Graphic.
 *
 * @param ref Reference point. The entities will be moved by -ref.
 * @param entities
 * @param graphic
 */
QList<RS_Entity*> LC_CopyUtils::copy(const RS_Vector& ref, QList<RS_Entity*>& entities, const RS_Graphic* graphic) {
    Q_ASSERT(!entities.empty());
    QList<RS_Entity*> copied;

    const auto clipboard = RS_Clipboard::instance();
    clipboard->clear();

    RS_Graphic* clipboardGraphic = clipboard->getGraphic();
    if (clipboardGraphic == nullptr) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "LC_CopyUtils::copy: clipboard has no graphic");
        return copied;
    }
    if (graphic != nullptr) {
        clipboardGraphic->setUnit(graphic->getUnit());
    }
    else {
        clipboardGraphic->setUnit(RS2::None); // fixme - sand - why? For block we may use parent graphic....
    }

    RS_Vector refPoint;
    if (ref.valid) {
        refPoint = ref;
    }
    else {
        // no ref-point set, determine center of selection
        const RS_BoundData bound = RS_Modification::getBoundingRect(entities);
        refPoint = bound.getCenter();
    }

    clipboard->setSourceId(graphic != nullptr ? graphic->getId() : 0);
    clipboard->startCopy();
    bool tablesContaminated = false;
    std::vector<RS_Graphic*> acceptedGraphics;
    std::unordered_set<RS_Graphic*> acceptedGraphicSet;
    std::vector<QString> acceptedCacheNames;
    for (const auto e : std::as_const(entities)) {
        if (e != nullptr && doCopyEntity(e, refPoint, clipboardGraphic, tablesContaminated,
                                         acceptedGraphics, acceptedGraphicSet, acceptedCacheNames)) copied.append(e);
    }
    clipboard->endCopy();
    QSet<QString> seenCacheNames;
    std::vector<QString> uniqueCacheNames;
    for (const auto& name : acceptedCacheNames)
        if (!seenCacheNames.contains(name)) {
            seenCacheNames.insert(name);
            uniqueCacheNames.push_back(name);
        }
    if (graphic != nullptr) {
        // the line types the copy names come along, as its layers and blocks did
        clipboardGraphic->importReferencedLineTypes(*graphic);
        for (const auto& name : uniqueCacheNames)
            if (const auto* definition = graphic->findLineType(name))
                clipboardGraphic->adoptLineType(*definition);
    }
    if (!acceptedGraphics.empty()) {
        // External sources share the same names; traverse the clipboard once.
        auto referencedNames = clipboardGraphic->referencedLineTypeNames();
        QSet<QString> seenNames;
        for (const auto& name : referencedNames) seenNames.insert(name);
        for (const auto& name : uniqueCacheNames)
            if (!seenNames.contains(name)) {
                seenNames.insert(name);
                referencedNames.push_back(name);
            }
        for (const auto* source : acceptedGraphics) {
            if (source == graphic) continue;
            for (const auto& name : referencedNames)
                if (const auto* definition = source->findLineType(name))
                    clipboardGraphic->adoptLineType(*definition);
        }
    }
    return copied;
}

/**
 * Copies the given entity from the given container to the clipboard.
 * Layers and blocks that are needed are also copied if the container is
 * or is part of an RS_Graphic.
 *
 * @param e The entity.
 * @param ref Reference point. The entities will be moved by -ref.
 * @param clipboardGraphic
 */
bool LC_CopyUtils::doCopyEntity(RS_Entity* e, const RS_Vector& ref, RS_Graphic* clipboardGraphic,
                                bool& tablesContaminated, std::vector<RS_Graphic*>& acceptedGraphics,
                                std::unordered_set<RS_Graphic*>& acceptedGraphicSet,
                                std::vector<QString>& acceptedCacheNames) {
    if (!e->isSelected() || tablesContaminated) {
        // fixme - redundant check...
        return false;
    }

    // Hatch cloning rebuilds its loops immediately. Reject borrowed hatch
    // subtrees before cloning so that rebuild cannot edit source geometry.
    if (!LC_OffsetCurveTransform::canCloneOwnedHatches(*e)) {
        RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::copy: hatch clone refused");
        return false;
    }

    const bool isInsert = e->rtti() == RS2::EntityInsert;
    RS_Insert* insert = nullptr;
    std::unique_ptr<RS_Insert> refreshed;
    DisabledCachePlan disabledCache;
    DefinitionCachePlans definitionCaches;
    std::shared_ptr<const LayerOwners> layerOwners;
    bool hasDisabledCache = false;
    std::vector<RS_Graphic*> insertGraphics;
    // Refresh a disposable clone, not the live INSERT: an unsupported block
    // expansion must not erase its existing children or selection on copy.
    if (isInsert) {
        insert = static_cast<RS_Insert*>(e);
        std::unordered_set<RS_Graphic*> graphics;
        std::size_t graphRemaining = CopyBlockBudget{}.remaining;
        std::vector<const RS_Insert*> definitionCacheRoots;
        if (!canCopyInsertBlocks(*insert, &graphics, &insertGraphics, &graphRemaining, &definitionCacheRoots)) return false;
        hasDisabledCache = !insert->isUpdateEnabled() && insert->count() != 0;
        if (hasDisabledCache && !discoverCachedInsertDependencies(*insert, graphics,
                &insertGraphics, graphRemaining, disabledCache, &definitionCacheRoots)) return false;
        if (!prepareDefinitionCaches(definitionCacheRoots, graphics, &insertGraphics, graphRemaining, definitionCaches, layerOwners)) return false;
        if (hasDisabledCache && !layerOwners) layerOwners = collectLayerOwners(graphics);
        if (hasDisabledCache && !prepareDisabledCache(*insert,
                {LC_OffsetCurveTransform::Step::move(-ref)}, layerOwners, disabledCache)) return false;
        if (hasDisabledCache) refreshed = insert->cloneWithoutCache();
        else refreshed.reset(static_cast<RS_Insert*>(insert->clone()));
        if (!refreshed || !refreshed->tryRefresh()) return false;
    }

    // add entity to clipboard. An insert keeps its whole transform (angle, scale, mirror, array):
    // its children are its derived expansion, which RS_Insert::move() and the paste's transform
    // edit the insert's data for, and update() rebuilds from that data and the block, so nothing
    // is applied twice (issues #1616 and #2957).
    std::unique_ptr<RS_Entity> staged;
    const RS_Entity& source = refreshed ? static_cast<const RS_Entity&>(*refreshed) : *e;
    if (LC_OffsetCurveTransform::needsStaging(source)) {
        auto prepared = LC_OffsetCurveTransform::prepare(source, {LC_OffsetCurveTransform::Step::move(-ref)});
        if (!prepared) {
            RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::copy: native/INSERT transform refused");
            return false;
        }
        staged = std::move(prepared.entity);
    } else {
        staged.reset(source.clone());
        if (!staged || !LC_OffsetCurveTransform::moveStagedEntity(*staged, -ref)) {
            RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::copy: move transform refused");
            return false;
        }
    }
    RS_Entity* clone = staged.get();

    if (isInsert) {
        if (!canPublishInsertTo(*insert, *clipboardGraphic, disabledCache, definitionCaches,
                                false, static_cast<const RS_Insert*>(clone)->getData())) return false;
        const bool autoBorders = clipboardGraphic->getAutoUpdateBorders();
        std::unordered_set<const RS_Block*> priorBlocks;
        for (unsigned i = 0; i < clipboardGraphic->countBlocks(); ++i)
            priorBlocks.insert(clipboardGraphic->blockAt(i));
        std::unordered_set<const RS_Layer*> priorLayers;
        for (unsigned i = 0; i < clipboardGraphic->countLayers(); ++i)
            priorLayers.insert(clipboardGraphic->layerAt(i));
        bool ready = false;
        try {
            CopyBlockBudget budget;
            budget.definitionCaches = &definitionCaches;
            bool dependenciesReady = doCopyInsert(insert, clipboardGraphic, 0, budget);
            for (const auto* nested : disabledCache.dependencies) {
                if (!dependenciesReady) break;
                dependenciesReady = doCopyInsert(nested, clipboardGraphic, 0, budget);
            }
            if (dependenciesReady) {
                clone->reparent(clipboardGraphic);
                static_cast<RS_Insert*>(clone)->rebindExplicitBlockSource(*clipboardGraphic->getBlockList());
                doCopyEntityLayer(clone, clipboardGraphic, e->getGraphic());
                bool cacheReady = true;
                if (hasDisabledCache) {
                    cacheReady = remapDisabledCache(disabledCache, *clipboardGraphic);
                    if (cacheReady) {
                        auto* copiedInsert = static_cast<RS_Insert*>(clone);
                        copiedInsert->reparent(nullptr);
                        cacheReady = copiedInsert->replaceDetachedDisabledCache(std::move(disabledCache.children));
                        copiedInsert->reparent(clipboardGraphic);
                        if (cacheReady) copiedInsert->calculateBorders();
                    }
                }
                ready = cacheReady && static_cast<RS_Insert*>(clone)->tryRefresh();
                if (ready) {
                    // Keep border callbacks disabled until ownership transfers.
                    clipboardGraphic->setAutoUpdateBorders(false);
                    clipboardGraphic->addEntity(clone);
                    staged.release();
                }
            }
        } catch (...) {
            clipboardGraphic->setAutoUpdateBorders(autoBorders);
            staged.reset();
            throw;
        }
        clipboardGraphic->setAutoUpdateBorders(autoBorders);
        if (!ready) {
            // Table additions may already have been observed. Retain them on
            // refusal rather than invalidate pointers held by listeners. Do
            // not accept later entities that could reuse these table records.
            for (unsigned i = 0; i < clipboardGraphic->countBlocks(); ++i) {
                const auto* block = clipboardGraphic->blockAt(i);
                if (block && priorBlocks.count(block) == 0)
                    tablesContaminated = true;
            }
            for (unsigned i = 0; i < clipboardGraphic->countLayers(); ++i) {
                const auto* layer = clipboardGraphic->layerAt(i);
                if (layer && priorLayers.count(layer) == 0) tablesContaminated = true;
            }
            staged.reset();
            return false;
        }
        // This is postcommit: observer failures must not roll back an entity
        // already owned by the clipboard.
        if (autoBorders) clipboardGraphic->calculateBorders();
        // Prefer the selected drawing, then external graphics in the bounded
        // preflight's deterministic traversal order (which can differ from
        // the recursive block-transfer order).
        for (auto* graphic : insertGraphics)
            if (acceptedGraphicSet.insert(graphic).second) acceptedGraphics.push_back(graphic);
        if (hasDisabledCache)
            acceptedCacheNames.insert(acceptedCacheNames.end(), disabledCache.lineTypeNames.begin(),
                                      disabledCache.lineTypeNames.end());
        for (const auto* root : definitionCaches.order) {
            const auto& names = definitionCaches.plans.at(root).lineTypeNames;
            acceptedCacheNames.insert(acceptedCacheNames.end(), names.begin(), names.end());
        }
        return true;
    }

    clipboardGraphic->addEntity(clone);
    staged.release();
    clone->reparent(clipboardGraphic);

    // e, not clone: once reparented, the clone's own getGraphic() answers
    // with clipboardGraphic, which is the destination doCopyEntityLayer
    // needs to check against, not the source the copied layer pointers
    // still name.
    doCopyEntityLayer(clone, clipboardGraphic, e->getGraphic());
    return true;
}

void LC_CopyUtils::doCopyEntityLayer(RS_Entity* entity, RS_Graphic* graphic, RS_Graphic* source) {
    // layer could be null if copy is performed in font file, where block is open. LibreCAD#2110
    RS_Layer* layer = entity->getLayer(false);
    if (layer != nullptr) {
        // entity's layer pointer was copied verbatim from the source entity
        // it was cloned from (RS_Entity's copy constructor copies m_layer
        // as-is). RS_Graphic::removeLayer() does not sweep the expansion
        // children of a nested INSERT, so that pointer can already be
        // dangling here (delete a layer, then copy an insert of a block
        // that inserts another block drawing on it). Confirm it is still a
        // live layer of its own source graphic before dereferencing it.
        const RS_LayerList* sourceLayers = source != nullptr ? source->getLayerList() : nullptr;
        if (sourceLayers == nullptr || !sourceLayers->contains(layer)) {
            layer = nullptr;
            entity->setLayer(nullptr); // and the copy must not take it into the other drawing
        }
    }
    if (layer != nullptr) {
        RS_Layer* ownLayer = graphic->findLayer(layer->getName());
        if (ownLayer == nullptr) {
            ownLayer = layer->clone();
            graphic->addLayer(ownLayer);
        }
        entity->setLayer(ownLayer);
    }
    // An INSERT's own children are its cached, derived expansion. They are
    // not translated here: whoever puts the insert into the destination
    // graphic rebuilds them with update(), from the destination's own copy
    // of the block and on its layers (an undo section does for an entity it
    // adds, doCopyBlock() for the inserts of a block).
    if (entity->isContainer() && entity->rtti() != RS2::EntityInsert
        && static_cast<RS_EntityContainer*>(entity)->isOwner()) {
        for (RS_Entity* child : *static_cast<RS_EntityContainer*>(entity)) {
            if (child != nullptr) {
                doCopyEntityLayer(child, graphic, source);
            }
        }
    }
}

// Enumerate only definitions stored in owned containers. An INSERT's cached
// expansion is derived data, not another source of block dependencies.
template <typename Container, typename Callback>
bool visitOwnedDefinitionInserts(Container& root, LC_CopyUtils::CopyBlockBudget& budget, Callback callback) {
    constexpr std::size_t limit = std::size_t{1} << 20;
    if (root.size() > limit) return false;
    using Entity = std::conditional_t<std::is_const_v<Container>, const RS_Entity, RS_Entity>;
    std::vector<Entity*> pending;
    std::unordered_set<const RS_Entity*> seen;
    for (auto* child : root) {
        if (child && !child->getFlag(RS2::FlagDeleted)) pending.push_back(child);
    }
    while (!pending.empty()) {
        auto* entity = pending.back();
        pending.pop_back();
        if (!seen.insert(entity).second) continue;
        if (seen.size() > limit || budget.remaining == 0) return false;
        --budget.remaining;
        if (entity->rtti() == RS2::EntityInsert) {
            if (!callback(static_cast<std::conditional_t<std::is_const_v<Container>, const RS_Insert*, RS_Insert*>>(entity))) return false;
        } else if (auto* container = dynamic_cast<std::conditional_t<std::is_const_v<Container>, const RS_EntityContainer*, RS_EntityContainer*>>(entity)) {
            if (container->isOwner()) {
                if (container->size() > limit - seen.size() ||
                    pending.size() > limit - seen.size() - container->size()) return false;
                for (auto* child : *container) if (child) pending.push_back(child);
            }
        }
    }
    return true;
}

namespace {
bool copyBlockWithBudget(const RS_Block* block, RS_Graphic* graphic, const unsigned provenance,
                         LC_CopyUtils::CopyBlockBudget& budget) {
    if (graphic->findBlock(block->getName()) != nullptr) {
        return true; // the graphic's own definition wins
    }
    if (budget.remaining == 0 || budget.depth >= RS_InsertExpansionBudget::DefaultMaxNestingDepth)
        return false;
    --budget.remaining;
    ++budget.depth;
    struct DepthGuard { unsigned& depth; ~DepthGuard() { --depth; } } depthGuard{budget.depth};
    RS_Graphic* source = block->getGraphic();
    auto* blockClone = static_cast<RS_Block*>(block->clone());
    blockClone->reparent(graphic); // not the source's: that graphic may close first
    blockClone->clearDwgProvenance(provenance);
    graphic->addBlock(blockClone);
    for (RS_Entity* e : *blockClone) {
        LC_CopyUtils::doCopyEntityLayer(e, graphic, source);
    }
    // Discover definitions from the original tree before rebinding the clone.
    // Block cloning preserves owned definition order, including nested groups.
    std::vector<const RS_Insert*> originals;
    if (!visitOwnedDefinitionInserts(*block, budget, [&](const RS_Insert* nested) {
        originals.push_back(nested);
        if (!LC_CopyUtils::doCopyInsert(nested, graphic, provenance, budget)) return false;
        if (!budget.definitionCaches) return true;
        const auto found = budget.definitionCaches->plans.find(nested);
        if (found == budget.definitionCaches->plans.end()) return true;
        for (const auto* dependency : found->second.dependencies)
            if (!LC_CopyUtils::doCopyInsert(dependency, graphic, provenance, budget)) return false;
        return true;
    })) return false;
    std::size_t next = 0;
    if (!visitOwnedDefinitionInserts(*blockClone, budget, [&](RS_Insert* nested) {
        if (next >= originals.size()) return false;
        const auto* original = originals[next++];
        nested->rebindExplicitBlockSource(*graphic->getBlockList());
        if (!budget.definitionCaches) return true;
        const auto found = budget.definitionCaches->plans.find(original);
        if (found == budget.definitionCaches->plans.end()) return true;
        auto& plan = found->second;
        nested->setLayer(plan.originalLayer);
        if (!remapDisabledLayer(*nested, *plan.layerOwners, *graphic) ||
            !remapDisabledCache(plan, *graphic)) return false;
        auto* parent = nested->getParent();
        nested->reparent(nullptr);
        const bool installed = nested->replaceDetachedDisabledCache(std::move(plan.children));
        nested->reparent(parent);
        if (installed) nested->calculateBorders();
        return installed;
    }) || next != originals.size()) return false;
    // The inserts in the copy came with their expansions, built from the
    // source's blocks and on its layers, and nothing rebuilds those of a
    // block definition later: do it now that the blocks they insert are here.
    blockClone->updateInserts();
    return true;
}
} // namespace

void LC_CopyUtils::doCopyBlock(const RS_Block* block, RS_Graphic* graphic, const unsigned provenance) {
    // Legacy library/plugin transfer API retains its existing semantics. The
    // clipboard paths use the separately bounded, status-bearing transfer.
    if (graphic->findBlock(block->getName()) != nullptr) return;
    RS_Graphic* source = block->getGraphic();
    auto* blockClone = static_cast<RS_Block*>(block->clone());
    blockClone->reparent(graphic);
    blockClone->clearDwgProvenance(provenance);
    graphic->addBlock(blockClone);
    for (RS_Entity* e : *blockClone) doCopyEntityLayer(e, graphic, source);
    for (const RS_Entity* e : *block) {
        if (e && e->rtti() == RS2::EntityInsert && !e->getFlag(RS2::FlagDeleted)) {
            if (const auto* nested = static_cast<const RS_Insert*>(e)->getBlockForInsert())
                doCopyBlock(nested, graphic, provenance);
        }
    }
    blockClone->updateInserts();
}

bool LC_CopyUtils::doCopyInsert(const RS_Insert* insert, RS_Graphic* graphic, const unsigned provenance,
                                CopyBlockBudget& budget) {
    const RS_Block* block = insert->getBlockForInsert();
    if (block == nullptr) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "LC_CopyUtils::doCopyInsert: could not find block '%s'",
                        insert->getName().toLatin1().data());
        return false;
    }
    return copyBlockWithBudget(block, graphic, provenance, budget);
}

/**
 * Pastes all entities from the clipboard into the graphic, with the blocks
 * they insert and the layers they are on: a block or layer the graphic already
 * has of the same name is used as it is, missing ones are copied. The pasted
 * entities are new to the drawing, and keep the handles of the drawing's
 * tables only if they were copied from this drawing.
 *
 * @param data Paste data.
 * @param graphic
 * @param ctx
 */
void LC_CopyUtils::paste(const RS_PasteData& data, RS_Graphic* graphic, LC_DocumentModificationBatch& ctx) {
    const RS_Clipboard* clipboard = RS_CLIPBOARD;
    RS_Graphic* src = clipboard->getGraphic();
    Q_ASSERT(src != nullptr);

    const unsigned foreignTables = clipboard->getSourceId() == graphic->getId() ? 0 : RS_Entity::TableRefs;
    bool added = false;
    const RS_Vector scaleV = getInterGraphicsScaleFactor(data.factor, src, graphic);
    const RS_Vector zero(0, 0);
    // here we iterate over direct children only, to ensure that containers (like polyline) are not exploded.
    for (const RS_Entity* e : *src) {
        if (e == nullptr || e->isDeleted()) {
            continue;
        }
        if (!LC_OffsetCurveTransform::canCloneOwnedHatches(*e)) {
            RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: hatch clone refused");
            continue;
        }
        using Step = LC_OffsetCurveTransform::Step;
        const LC_OffsetCurveTransform::Steps steps{
            Step::scale(zero, scaleV), Step::rotate(zero, data.angle), Step::move(data.insertionPoint)};
        DisabledCachePlan disabledCache;
        DefinitionCachePlans definitionCaches;
        std::shared_ptr<const LayerOwners> layerOwners;
        bool hasDisabledCache = false;
        std::unique_ptr<RS_Insert> disabledShell;
        if (e->rtti() == RS2::EntityInsert) {
            const auto& insert = static_cast<const RS_Insert&>(*e);
            std::unordered_set<RS_Graphic*> graphics;
            std::size_t graphRemaining = CopyBlockBudget{}.remaining;
            std::vector<const RS_Insert*> definitionCacheRoots;
            if (!canCopyInsertBlocks(insert, &graphics, nullptr, &graphRemaining, &definitionCacheRoots)) continue;
            hasDisabledCache = !insert.isUpdateEnabled() && insert.count() != 0;
            if (hasDisabledCache && !discoverCachedInsertDependencies(insert, graphics,
                    nullptr, graphRemaining, disabledCache, &definitionCacheRoots)) continue;
            if (!prepareDefinitionCaches(definitionCacheRoots, graphics, nullptr, graphRemaining, definitionCaches, layerOwners)) continue;
            if (hasDisabledCache && !layerOwners) layerOwners = collectLayerOwners(graphics);
            if (hasDisabledCache && !prepareDisabledCache(insert, steps, layerOwners, disabledCache)) continue;
            if (hasDisabledCache) disabledShell = insert.cloneWithoutCache();
        }
        // **Symmetric**: scale/rot **around center** → move
        std::unique_ptr<RS_Entity> clone;
        const RS_Entity& source = disabledShell ? static_cast<const RS_Entity&>(*disabledShell) : *e;
        if (LC_OffsetCurveTransform::needsStaging(source)) {
            auto prepared = LC_OffsetCurveTransform::prepare(source, steps);
            if (!prepared) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: native/INSERT transform refused");
                continue;
            }
            clone = std::move(prepared.entity);
        } else {
            clone.reset(source.clone());
            if (!clone || !LC_OffsetCurveTransform::scaleStagedEntity(*clone, zero, scaleV)) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: scale transform refused");
                continue;
            }
            if (!LC_OffsetCurveTransform::rotateStagedEntity(*clone, zero, data.angle)) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: rotation transform refused");
                continue;
            }
            if (!LC_OffsetCurveTransform::moveStagedEntity(*clone, data.insertionPoint)) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: move transform refused");
                continue;
            }
        }
        if (e->rtti() == RS2::EntityInsert &&
            !canPublishInsertTo(static_cast<const RS_Insert&>(*e), *graphic, disabledCache,
                                definitionCaches, true,
                                static_cast<const RS_Insert&>(*clone).getData())) continue;
        if (!added && foreignTables != 0) {
            // Merge before copying a successful clone's layers and blocks; a
            // fully refused paste must not change the destination's tables.
            graphic->mergeLineTypes(*src);
        }
        if (e->rtti() == RS2::EntityInsert) {
            CopyBlockBudget budget;
            budget.definitionCaches = &definitionCaches;
            if (!doCopyInsert(static_cast<const RS_Insert*>(e), graphic, RS_Entity::Identity | foreignTables, budget)) break;
            bool dependenciesReady = true;
            for (const auto* nested : disabledCache.dependencies) {
                if (!doCopyInsert(nested, graphic, RS_Entity::Identity | foreignTables, budget)) {
                    dependenciesReady = false;
                    break;
                }
            }
            if (!dependenciesReady) break;
            clone->reparent(graphic);
            static_cast<RS_Insert*>(clone.get())->rebindExplicitBlockSource(*graphic->getBlockList());
            if (hasDisabledCache) {
                if (!remapDisabledCache(disabledCache, *graphic)) break;
                auto* pastedInsert = static_cast<RS_Insert*>(clone.get());
                pastedInsert->reparent(nullptr);
                if (!pastedInsert->replaceDetachedDisabledCache(std::move(disabledCache.children))) break;
                pastedInsert->reparent(graphic);
                pastedInsert->calculateBorders();
                for (const auto& name : disabledCache.lineTypeNames)
                    if (const auto* definition = src->findLineType(name))
                        graphic->adoptLineType(*definition);
            }
        }
        doCopyEntityLayer(clone.get(), graphic, src);
        // A pasted entity never replaces what it was copied from, so it never
        // keeps that entity's identity, even when the caller's undo section
        // also deletes entities of its own in the same batch (Paste to
        // Points, which pastes and removes the points it lands on in one
        // section) and would otherwise let the paste take over a freed
        // handle that names something else entirely.
        clone->clearDwgProvenance(RS_Entity::Identity | foreignTables);
        ctx += clone.get();
        clone.release();
        added = true;
    }
    if (added) graphic->updateInserts();
}
