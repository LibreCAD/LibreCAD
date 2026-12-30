/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include "rs_mtext.h"

#include <algorithm>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "rs_arc.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_circle.h"
#include "rs_fontchar.h"
#include "rs_insert.h"
#include "rs_line.h"
#include "rs_point.h"
#include "rs_polyline.h"

RS_MText::RS_MText(const RS_MText& other)
    : RS_EntityContainer(other), m_data(other.m_data), m_textStateError(other.m_textStateError),
      m_usedTextWidth(other.m_usedTextWidth), m_usedTextHeight(other.m_usedTextHeight),
      m_hasParagraphCommands(other.m_hasParagraphCommands) {
    if (other.isOwner()) {
        // Text lines own glyph INSERTs, but their logical parent is the MText
        // so inherited text properties resolve through it. Generic container
        // copying reparents every cloned child to its owning line. Restore the
        // original relationship only for independently cloned children; borrowed
        // children must never be reparented through a copy.
        for (std::size_t i = 0; i < other.count(); ++i) {
            const auto* originalLine = dynamic_cast<const LC_TextLine*>(other.entityAt(static_cast<int>(i)));
            auto* copiedLine = dynamic_cast<LC_TextLine*>(entityAt(static_cast<int>(i)));
            if (!originalLine || !copiedLine || originalLine == copiedLine ||
                !originalLine->isOwner() || originalLine->count() != copiedLine->count()) continue;
            for (std::size_t j = 0; j < originalLine->count(); ++j) {
                const auto* originalChild = originalLine->entityAt(static_cast<int>(j));
                auto* copiedChild = copiedLine->entityAt(static_cast<int>(j));
                if (originalChild && copiedChild && originalChild != copiedChild &&
                    originalChild->getParent() == &other)
                    copiedChild->setParent(this);
            }
        }
    }
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSources() const {
    RetainedGlyphBudget budget;
    return cloneWithOwnedGlyphSources(budget);
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSources(RetainedGlyphBudget& budget) const {
    // The source and its font lists must stay alive during this call. All
    // copying happens only after a bounded, owned-tree preflight; no source
    // or global font list is mutated.
    try {
        // A detached clone must not resurrect content hidden by an undone
        // ancestor. Bound the source-parent walk and reject cycles.
        std::unordered_set<const RS_Entity*> ancestors;
        for (const RS_Entity* ancestor=this; ancestor; ancestor=ancestor->getParent()) {
            if (ancestors.size()>=256 || !ancestors.insert(ancestor).second ||
                ancestor->getFlag(RS2::FlagDeleted)) return {};
        }
        constexpr std::size_t maxNodesPerTree = 65536;
        const std::size_t maxNodes = std::min(maxNodesPerTree, budget.nodes);
        constexpr unsigned maxDepth = 256;
        const std::size_t maxCopiedTextUnits = std::min(std::size_t{1048576}, budget.textUnits);
        const std::size_t maxPreviewBytes = std::min(std::size_t{8 * 1024 * 1024}, budget.previewBytes);
        // RS_BlockList::find normalizes every candidate name. Bound the total
        // input units examined, not merely the number of retained blocks.
        const std::size_t maxLookupWork = std::min(std::size_t{16 * 1024 * 1024}, budget.lookupWork);
        constexpr std::size_t maxBlockNameUnits = 4096;
        std::size_t textUnits = 0, previewBytes = 0, lookupWork = 0;
        const auto charge = [](std::size_t& used, std::size_t amount, std::size_t limit) {
            if (amount > limit - used) return false;
            used += amount;
            return true;
        };
        struct ListWork { std::size_t count = 0, nameUnits = 0; };
        const auto chargeLookup = [&](const ListWork& list, std::size_t queryUnits) {
            // Also count pointer comparisons and the normalized query. Checked
            // division avoids overflowing before the shared-work comparison.
            if (queryUnits == std::numeric_limits<std::size_t>::max()) return false;
            const auto perEntry = queryUnits + 1;
            if (list.count > (maxLookupWork - lookupWork) / perEntry) return false;
            return charge(lookupWork, list.count * perEntry, maxLookupWork) &&
                   charge(lookupWork, list.nameUnits, maxLookupWork) &&
                   charge(lookupWork, queryUnits, maxLookupWork);
        };
        struct Node {
            const RS_Entity* entity;
            unsigned depth;
            bool font;
            const RS_EntityContainer* owner = nullptr;
            const RS_EntityContainer* logicalTextParent = nullptr;
        };
        std::vector<Node> pending{{this, 0, false}};
        std::unordered_set<const RS_Entity*> seen;
        std::unordered_map<const RS_Block*, const RS_BlockList*> scheduledBlocks;
        std::unordered_map<const RS_BlockList*, std::shared_ptr<RS_BlockList>> lists;
        std::unordered_map<const RS_BlockList*, ListWork> sourceWork, frozenWork;
        std::unordered_map<const RS_Insert*, std::shared_ptr<RS_BlockList>> bindings;
        std::size_t visited = 0;
        while (!pending.empty()) {
            const Node node = pending.back(); pending.pop_back();
            const auto* entity = node.entity;
            if (!entity || node.depth > maxDepth || ++visited > maxNodes ||
                (node.owner && entity->getParent() != node.owner &&
                 (!node.logicalTextParent || entity->getParent() != node.logicalTextParent)) ||
                !seen.insert(entity).second || entity->getFlag(RS2::FlagDeleted) ||
                !entity->getDrwExtData().empty() || !entity->reactorHandles().empty() ||
                entity->materialHandle() || entity->plotStyleHandle() || entity->shadowHandle() ||
                entity->fullVisualStyleHandle() || entity->faceVisualStyleHandle() ||
                entity->edgeVisualStyleHandle() || entity->xDictHandle() || entity->sourceHandle() ||
                entity->ownerLineage() || entity->userDefVarCount() != 0) return {};
            if (entity->getLayer(false) != nullptr) return {};
            const auto& type = typeid(*entity);
            const bool text = type == typeid(RS_MText);
            const bool line = type == typeid(LC_TextLine);
            const bool insert = type == typeid(RS_Insert);
            const bool plain = type == typeid(RS_EntityContainer) || type == typeid(RS_Line) ||
                type == typeid(RS_Arc) || type == typeid(RS_Circle) || type == typeid(RS_Point) ||
                type == typeid(RS_Polyline) || type == typeid(RS_Block) || type == typeid(RS_FontChar);
            if ((!text && !line && !insert && !plain) || (node.font && (text || line || insert))) return {};
            if (type == typeid(RS_Block) || type == typeid(RS_FontChar)) {
                const auto* block = static_cast<const RS_Block*>(entity);
                if (block->getGraphicView() != nullptr ||
                    !charge(previewBytes, block->getPreviewData().size(), maxPreviewBytes) ||
                    !charge(textUnits, static_cast<std::size_t>(block->getName().size()), maxCopiedTextUnits)) return {};
            }
            if (text) {
                const auto* value = static_cast<const RS_MText*>(entity);
                if (!charge(textUnits, static_cast<std::size_t>(value->m_data.text.size()), maxCopiedTextUnits) ||
                    !charge(textUnits, static_cast<std::size_t>(value->m_data.style.size()), maxCopiedTextUnits) ||
                    !charge(textUnits, static_cast<std::size_t>(value->m_data.textState.source().size()), maxCopiedTextUnits)) return {};
            }
            if (insert) {
                const auto* glyph = static_cast<const RS_Insert*>(entity);
                const auto data = glyph->getData();
                if (!data.blockSource || data.name.size() > 4096 ||
                    !charge(textUnits, static_cast<std::size_t>(data.name.size()), maxCopiedTextUnits)) return {};
                auto [work, firstList] = sourceWork.try_emplace(data.blockSource);
                if (firstList) {
                    const int count = data.blockSource->count();
                    if (count < 0 || static_cast<std::size_t>(count) > maxNodesPerTree ||
                        !charge(lookupWork, static_cast<std::size_t>(count), maxLookupWork)) return {};
                    for (const auto* block : *data.blockSource) {
                        // find() follows each candidate's parent chain while
                        // checking deletion. Font letters are detached; refuse
                        // external parent chains we cannot bound or retain.
                        if (!block || block->getParent() != nullptr) return {};
                        const auto nameSize = static_cast<std::size_t>(block->getName().size());
                        if (nameSize > maxBlockNameUnits ||
                            !charge(work->second.nameUnits, nameSize, maxLookupWork)) return {};
                        ++work->second.count;
                    }
                }
                if (!chargeLookup(work->second, static_cast<std::size_t>(data.name.size()))) return {};
                auto* block = glyph->getBlockForInsert();
                if (!block || (typeid(*block) != typeid(RS_Block) && typeid(*block) != typeid(RS_FontChar))) return {};
                auto& frozen = lists[data.blockSource];
                if (!frozen) frozen = std::make_shared<RS_BlockList>(true);
                // Defer block cloning until every object has passed preflight.
                bindings.emplace(glyph, frozen);
                const auto [scheduled, first] = scheduledBlocks.emplace(block, data.blockSource);
                // One block referenced through several lists would otherwise
                // be charged once but copied once per list.
                if (!first && scheduled->second != data.blockSource) return {};
                if (first) pending.push_back({block, node.depth + 1, true});
            }
            if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                if (!container->isOwner() || container->size() > maxNodes - visited ||
                    pending.size() > maxNodes - visited - container->size()) return {};
                // Text-line children normally belong to the line but glyph
                // INSERTs are logically parented to the containing MText.
                // The MText copy constructor restores precisely this relation;
                // reject all other parents rather than silently reparenting.
                const RS_EntityContainer* logicalTextParent = nullptr;
                if (typeid(*container) == typeid(LC_TextLine) && node.owner &&
                    container->getParent() == node.owner && typeid(*node.owner) == typeid(RS_MText)) {
                    logicalTextParent = node.owner;
                }
                for (const auto* child : *container) {
                    if (!child) return {};
                    pending.push_back({child, node.depth + 1, node.font, container, logicalTextParent});
                }
            }
        }
        const auto restoreBlock = [](const RS_Entity& source, RS_Entity& copy) {
            const auto& type = typeid(source);
            if (type != typeid(RS_Block) && type != typeid(RS_FontChar)) return;
            const auto& oldBlock = static_cast<const RS_Block&>(source);
            auto& newBlock = static_cast<RS_Block&>(copy);
            auto* parent = newBlock.getParent();
            // RS_Block::clone constructs a new document and does not copy the
            // RS_Entity base. Restore persistent entity state and cached bounds
            // while retaining the copied tree's logical parent and fresh IDs.
            static_cast<RS_Entity&>(newBlock) = static_cast<const RS_Entity&>(oldBlock);
            newBlock.setParent(parent);
            newBlock.setActivePen(oldBlock.getActivePen());
            newBlock.setModified(oldBlock.isModified());
            newBlock.setAutoUpdateBorders(oldBlock.getAutoUpdateBorders());
        };
        const auto restoreFrozenBlocks = [&](const RS_Entity& source, RS_Entity& copy) {
            std::vector<std::pair<const RS_Entity*, RS_Entity*>> pendingPairs{{&source, &copy}};
            while (!pendingPairs.empty()) {
                const auto [oldEntity, newEntity] = pendingPairs.back(); pendingPairs.pop_back();
                if (!oldEntity || !newEntity ||
                    (typeid(*oldEntity) != typeid(*newEntity) &&
                     !(typeid(*oldEntity) == typeid(RS_FontChar) && typeid(*newEntity) == typeid(RS_Block)))) return false;
                restoreBlock(*oldEntity, *newEntity);
                const auto* oldChildren = dynamic_cast<const RS_EntityContainer*>(oldEntity);
                auto* newChildren = dynamic_cast<RS_EntityContainer*>(newEntity);
                if (oldChildren) {
                    if (!newChildren || oldChildren->count() != newChildren->count()) return false;
                    for (std::size_t i = 0; i < oldChildren->count(); ++i)
                        pendingPairs.emplace_back(oldChildren->entityAt(static_cast<int>(i)), newChildren->entityAt(static_cast<int>(i)));
                }
            }
            return true;
        };
        // Resolve each source block once. Budget the list's linear duplicate
        // check (including NFC normalization) before each insertion.
        for (const auto& [sourceBlock, sourceList] : scheduledBlocks) {
            const auto& frozen = lists.at(sourceList);
            auto& work = frozenWork[frozen.get()];
            const auto nameSize = static_cast<std::size_t>(sourceBlock->getName().size());
            if (!chargeLookup(work, nameSize) ||
                !charge(lookupWork, work.count, maxLookupWork)) return {};
            auto block = std::unique_ptr<RS_Entity>(sourceBlock->clone());
            auto* copied = dynamic_cast<RS_Block*>(block.get());
            if (!copied || typeid(*copied) != typeid(RS_Block)) return {};
            copied->setParent(nullptr);
            copied->setGraphicView(nullptr);
            if (!restoreFrozenBlocks(*sourceBlock, *copied)) return {};
            if (!frozen->add(copied, false)) { block.release(); return {}; }
            block.release();
            ++work.count;
            if (!charge(work.nameUnits, nameSize, maxLookupWork)) return {};
        }
        auto result = std::make_unique<RS_MText>(*this);
        result->setParent(nullptr);
        std::vector<std::pair<const RS_Entity*, RS_Entity*>> copies{{this, result.get()}};
        while (!copies.empty()) {
            const auto [original, copied] = copies.back(); copies.pop_back();
            if (!original || !copied || original == copied ||
                (typeid(*original) != typeid(*copied) &&
                 !(typeid(*original) == typeid(RS_FontChar) && typeid(*copied) == typeid(RS_Block)))) return {};
            restoreBlock(*original, *copied);
            if (const auto* glyph = dynamic_cast<const RS_Insert*>(original)) {
                auto found = bindings.find(glyph);
                if (found == bindings.end() ||
                    !chargeLookup(frozenWork.at(found->second.get()),
                                  static_cast<std::size_t>(glyph->getData().name.size())) ||
                    !static_cast<RS_Insert*>(copied)->bindOwnedBlockSource(found->second)) return {};
            }
            const auto* from = dynamic_cast<const RS_EntityContainer*>(original);
            auto* to = dynamic_cast<RS_EntityContainer*>(copied);
            if (from) {
                if (!to || from->count() != to->count()) return {};
                for (std::size_t i = 0; i < from->count(); ++i) copies.emplace_back(from->entityAt(static_cast<int>(i)), to->entityAt(static_cast<int>(i)));
            }
        }
        budget.nodes -= visited;
        budget.textUnits -= textUnits;
        budget.previewBytes -= previewBytes;
        budget.lookupWork -= lookupWork;
        return result;
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset) const {
    return cloneWithOwnedGlyphSourcesTranslated(offset, std::numeric_limits<double>::max());
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                         double maximumAdditionError) const {
    RetainedGlyphBudget budget;
    return cloneWithOwnedGlyphSourcesTranslated(offset, maximumAdditionError, budget);
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                         double maximumAdditionError,
                                                                         RetainedGlyphBudget& budget) const {
    if (!std::isfinite(maximumAdditionError) || maximumAdditionError < 0.) return {};
    // The twoSum residual used below assumes strict IEEE binary64 operations
    // with rounding to nearest. Refuse known reassociation/finite-only modes
    // and excess intermediate precision rather than weakening the bound.
#if defined(__FAST_MATH__) || defined(_M_FP_FAST) || \
    (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0) || \
    !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
    return {};
#endif
#if defined(FE_TONEAREST)
    if (!std::numeric_limits<double>::is_iec559 || std::numeric_limits<double>::radix != 2 ||
        std::numeric_limits<double>::digits != 53 || std::fegetround() != FE_TONEAREST) return {};
#else
    return {};
#endif
    if (!offset.valid || !std::isfinite(offset.x) || !std::isfinite(offset.y) ||
        !std::isfinite(offset.z) || offset.z != 0.) return {};
    try {
        auto remaining = budget;
        auto result = cloneWithOwnedGlyphSources(remaining);
        if (!result) return {};
        const bool identity = offset.x == 0. && offset.y == 0.;
        const auto rootLo = result->getMin(), rootHi = result->getMax();
        double localScale = 0.;
        if (rootLo.valid && rootHi.valid) {
            localScale = std::max(rootHi.x - rootLo.x, rootHi.y - rootLo.y);
            if (!std::isfinite(localScale) || localScale < 0.) return {};
        } else if (rootLo.valid || rootHi.valid) return {};
        // Tighten the root extent using actual retained primitives, so a
        // distant component or stale large bounds cannot mask drift in a small
        // glyph. Points and degenerate features require exact additions.
        std::vector<const RS_Entity*> features{result.get()};
        std::size_t featureCount = 0;
        while (!features.empty()) {
            const auto* entity = features.back(); features.pop_back();
            if (!entity || ++featureCount > 65536) return {};
            const auto& type = typeid(*entity);
            if (type == typeid(RS_Line)) {
                const auto& line = static_cast<const RS_Line&>(*entity);
                const auto start = line.getStartpoint(), end = line.getEndpoint();
                if (!start.valid || !end.valid) return {};
                const double dx = std::abs(end.x-start.x), dy = std::abs(end.y-start.y);
                if (!std::isfinite(dx) || !std::isfinite(dy)) return {};
                localScale = std::min(localScale, std::max(dx, dy));
            } else if (type == typeid(RS_Arc)) {
                const double radius = static_cast<const RS_Arc&>(*entity).getRadius();
                if (!std::isfinite(radius) || radius < 0.) return {};
                localScale = std::min(localScale, radius);
            } else if (type == typeid(RS_Circle)) {
                const double radius = static_cast<const RS_Circle&>(*entity).getRadius();
                if (!std::isfinite(radius) || radius < 0.) return {};
                localScale = std::min(localScale, radius);
            } else if (type == typeid(RS_Point)) {
                localScale = 0.;
            }
            if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                if (features.size() > 65536 - featureCount ||
                    container->size() > 65536 - featureCount - features.size()) return {};
                for (const auto* child : *container) features.push_back(child);
            }
        }
        // Bound every addition by the smallest local feature, never by the
        // world-space origin. twoSum exposes the exact rounding residual even
        // where long double has the same precision as double.
        const double errorBound = std::min(maximumAdditionError,
                                           256. * std::numeric_limits<double>::epsilon() * localScale);
        const auto addAdmitted = [&](double value, double displacement) {
            const double sum = value + displacement;
            if (!std::isfinite(sum)) return false;
            const double b = sum - value;
            if (!std::isfinite(b)) return false;
            const double remainder = (value - (sum - b)) + (displacement - b);
            return std::isfinite(remainder) && std::abs(remainder) <= errorBound;
        };
        const auto translatedBy = [&](const RS_Vector& point, double dx, double dy) {
            return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
                   std::isfinite(point.z) && addAdmitted(point.x, dx) && addAdmitted(point.y, dy);
        };
        const auto translated = [&](const RS_Vector& point) {
            return translatedBy(point, offset.x, offset.y);
        };
        const auto sameCoordinates = [](const RS_Vector& a, const RS_Vector& b) {
            return a.valid == b.valid && a.x == b.x && a.y == b.y && a.z == b.z;
        };
        const auto boundsAdmit = [&](const RS_Entity& entity) {
            const auto lo = entity.getMin(), hi = entity.getMax();
            if (!lo.valid && !hi.valid) return true;
            if (!translated(lo) || !translated(hi) || lo.x > hi.x || lo.y > hi.y) return false;
            return (lo.x == hi.x || lo.x + offset.x != hi.x + offset.x) &&
                   (lo.y == hi.y || lo.y + offset.y != hi.y + offset.y);
        };
        constexpr std::size_t maxNodes = 65536;
        constexpr unsigned maxDepth = 256;
        struct Work { RS_Entity* entity; unsigned depth; };
        std::vector<Work> pending{{result.get(), 0}};
        std::size_t count = 0;
        while (!pending.empty()) {
            const auto node = pending.back(); pending.pop_back();
            RS_Entity* entity = node.entity;
            if (!entity || node.depth > maxDepth || ++count > maxNodes || !boundsAdmit(*entity)) return {};
            const auto& type = typeid(*entity);
            if (type == typeid(RS_MText)) {
                auto& text = static_cast<RS_MText&>(*entity);
                if (!translated(text.m_data.insertionPoint) || !std::isfinite(text.m_data.angle) ||
                    !std::isfinite(text.m_data.width) || !std::isfinite(text.m_data.height) ||
                    !std::isfinite(text.m_data.lineSpacingFactor) ||
                    !std::isfinite(text.m_usedTextWidth) || !std::isfinite(text.m_usedTextHeight)) return {};
                if (!identity) text.m_data.insertionPoint += offset;
            } else if (type == typeid(LC_TextLine)) {
                auto& line = static_cast<LC_TextLine&>(*entity);
                const auto size = line.getTextSize();
                const auto corner = line.getLeftBottomCorner();
                const auto start = line.getBaselineStart(), end = line.getBaselineEnd();
                if ((size.valid && (!std::isfinite(size.x) || !std::isfinite(size.y) || !std::isfinite(size.z))) ||
                    (corner.valid && !translated(corner)) || (start.valid && !translated(start)) ||
                    (end.valid && !translated(end))) return {};
                // Unset line references occur in valid nested/empty text.
                // Preserve their invalid flags and stored coordinates exactly.
                if (!identity) {
                    if (corner.valid) line.setLeftBottomCorner(corner + offset);
                    if (start.valid) line.setBaselineStart(start + offset);
                    if (end.valid) line.setBaselineEnd(end + offset);
                }
            } else if (type == typeid(RS_Insert)) {
                auto& insert = static_cast<RS_Insert&>(*entity);
                const auto before = insert.getData();
                // INSERT stores insertion in its OCS; negative extrusion flips
                // the stored X translation, while cached children move in WCS.
                const double dx = before.extrusion.z < 0. ? -offset.x : offset.x;
                LC_InsertTransform sourceFrame;
                if (!translatedBy(before.insertionPoint, dx, offset.y) || before.cols <= 0 || before.rows <= 0 ||
                    !std::isfinite(before.angle) || before.angle < 0. || before.angle >= 2.*M_PI ||
                    LC_InsertTransform::fromInsert(before, RS_Vector{0.,0.}, 0, 0, sourceFrame) !=
                        LC_InsertTransformStatus::Ok) return {};
                if (!identity) {
                    const bool enabled = insert.isUpdateEnabled();
                    insert.setUpdateEnabled(false);
                    insert.move(offset);
                    const bool moved = insert.lastSourceEditSucceeded();
                    insert.setUpdateEnabled(enabled);
                    if (!moved) return {};
                }
            } else if (type == typeid(RS_Polyline)) {
                auto& polyline = static_cast<RS_Polyline&>(*entity);
                auto& data = polyline.getData();
                if (!translated(data.startpoint) || !translated(data.endpoint)) return {};
                if (!identity) { data.startpoint += offset; data.endpoint += offset; }
            } else if (type == typeid(RS_Line)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& line = static_cast<RS_Line&>(*entity);
                const auto start = line.getStartpoint(), end = line.getEndpoint();
                if (!translated(start) || !translated(end)) return {};
                // Translation keeps the retained cached length, including a
                // previously stale one. Represented geometry can differ by the
                // admitted endpoint rounding; do not regenerate cached state.
                const double dx = end.x-start.x, dy = end.y-start.y, dz = end.z-start.z;
                if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz) ||
                    !std::isfinite(line.getLength()) || line.getLength() < 0.) return {};
                if (!identity) line.move(offset);
            } else if (type == typeid(RS_Arc)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& arc = static_cast<RS_Arc&>(*entity);
                auto& data = arc.getData();
                if (!translated(data.center) || !std::isfinite(data.radius) || data.radius < 0. ||
                    !std::isfinite(data.angle1) || !std::isfinite(data.angle2) ||
                    !std::isfinite(data.startAngleDegrees) || !std::isfinite(data.otherAngleDegrees) ||
                    !std::isfinite(data.angularLength)) return {};
                if (!translated(arc.m_startPoint) || !translated(arc.m_endPoint) ||
                    !translated(arc.m_middlePoint) || !std::isfinite(arc.getLength())) return {};
                if (!identity) {
                    data.center += offset;
                    arc.m_startPoint += offset;
                    arc.m_endPoint += offset;
                    arc.m_middlePoint += offset;
                    arc.moveBorders(offset);
                }
            } else if (type == typeid(RS_Circle)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& circle = static_cast<RS_Circle&>(*entity);
                if (!translated(circle.getCenter()) || !std::isfinite(circle.getRadius()) || circle.getRadius() < 0.) return {};
                if (!identity) circle.move(offset);
            } else if (type == typeid(RS_Point)) {
                auto& point = static_cast<RS_Point&>(*entity);
                if (!translated(point.getPos()) || !sameCoordinates(point.getMin(), point.getPos()) ||
                    !sameCoordinates(point.getMax(), point.getPos())) return {};
                if (!identity) point.move(offset);
            } else if (type != typeid(RS_EntityContainer)) {
                return {};
            }
            // Containers are visited explicitly so an INSERT never regenerates
            // its stale children and nested MText is translated only once.
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity)) {
                if (!container->isOwner() || container->size() > maxNodes - count ||
                    pending.size() > maxNodes - count - container->size()) return {};
                if (!identity && entity->getMin().valid && entity->getMax().valid) entity->moveBorders(offset);
                for (auto* child : *container) pending.push_back({child, node.depth + 1});
            }
        }
        budget = remaining;
        return result;
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}
