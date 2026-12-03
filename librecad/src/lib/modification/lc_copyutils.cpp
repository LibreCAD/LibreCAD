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

#include "lc_linemath.h"
#include "lc_offsetcurvetransform.h"
#include "rs_block.h"
#include "rs_clipboard.h"
#include "rs_debug.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_modification.h"
#include "rs_units.h"

namespace LC_CopyUtils {
    bool doCopyEntity(RS_Entity* e, const RS_Vector& ref, RS_Graphic* clipboardGraphic);
    void doCopyInsert(const RS_Insert* insert, RS_Graphic* graphic, unsigned provenance);

    RS_PasteData::RS_PasteData(const RS_Vector& insertionPoint, const double factor, const double angle) : insertionPoint{insertionPoint},
        factor{factor}, angle{angle} {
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
    for (const auto e : std::as_const(entities)) {
        if (e != nullptr && doCopyEntity(e, refPoint, clipboardGraphic)) copied.append(e);
    }
    clipboard->endCopy();
    if (graphic != nullptr) {
        // the line types the copy names come along, as its layers and blocks did
        clipboardGraphic->importReferencedLineTypes(*graphic);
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
bool LC_CopyUtils::doCopyEntity(RS_Entity* e, const RS_Vector& ref, RS_Graphic* clipboardGraphic) {
    if (!e->isSelected()) {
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
    // Ensure the insert is updated before copying to populate the container with transformed entities
    if (isInsert) {
        // fixme - what about dimensions??
        insert = static_cast<RS_Insert*>(e);
        insert->update();
    }

    // add entity to clipboard. An insert keeps its whole transform (angle, scale, mirror, array):
    // its children are its derived expansion, which RS_Insert::move() and the paste's transform
    // edit the insert's data for, and update() rebuilds from that data and the block, so nothing
    // is applied twice (issues #1616 and #2957).
    std::unique_ptr<RS_Entity> staged;
    if (LC_OffsetCurveTransform::needsStaging(*e)) {
        auto prepared = LC_OffsetCurveTransform::prepare(*e, {LC_OffsetCurveTransform::Step::move(-ref)});
        if (!prepared) {
            RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::copy: native/INSERT transform refused");
            return false;
        }
        staged = std::move(prepared.entity);
    } else {
        staged.reset(e->clone());
        staged->move(-ref);
    }
    RS_Entity* clone = staged.get();

    clipboardGraphic->addEntity(clone);
    staged.release();
    clone->reparent(clipboardGraphic);

    // e, not clone: once reparented, the clone's own getGraphic() answers
    // with clipboardGraphic, which is the destination doCopyEntityLayer
    // needs to check against, not the source the copied layer pointers
    // still name.
    doCopyEntityLayer(clone, clipboardGraphic, e->getGraphic());
    if (isInsert) {
        doCopyInsert(insert, clipboardGraphic, 0);
        // The clone's children are still the source's, on its layers: rebuild
        // them from the clipboard's own block. The paste preview draws them.
        clone->update();
    }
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

void LC_CopyUtils::doCopyBlock(const RS_Block* block, RS_Graphic* graphic, const unsigned provenance) {
    if (graphic->findBlock(block->getName()) != nullptr) {
        return; // the graphic's own definition wins
    }
    RS_Graphic* source = block->getGraphic();
    auto* blockClone = static_cast<RS_Block*>(block->clone());
    blockClone->reparent(graphic); // not the source's: that graphic may close first
    blockClone->clearDwgProvenance(provenance);
    graphic->addBlock(blockClone);
    for (RS_Entity* e : *blockClone) {
        doCopyEntityLayer(e, graphic, source);
    }
    for (const RS_Entity* e : *block) {
        // The block editor edits `block` as its own document, so a deleted
        // insert stays in its entity list as undo history (see
        // RS_Block::clone()); skip it, or its own block gets copied in too.
        if (e != nullptr && e->rtti() == RS2::EntityInsert && !e->getFlag(RS2::FlagDeleted)) {
            doCopyInsert(static_cast<const RS_Insert*>(e), graphic, provenance);
        }
    }
    // The inserts in the copy came with their expansions, built from the
    // source's blocks and on its layers, and nothing rebuilds those of a
    // block definition later: do it now that the blocks they insert are here.
    blockClone->updateInserts();
}

void LC_CopyUtils::doCopyInsert(const RS_Insert* insert, RS_Graphic* graphic, const unsigned provenance) {
    const RS_Block* block = insert->getBlockForInsert();
    if (block == nullptr) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "LC_CopyUtils::doCopyInsert: could not find block '%s'",
                        insert->getName().toLatin1().data());
    }
    else {
        doCopyBlock(block, graphic, provenance);
    }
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
        // **Symmetric**: scale/rot **around center** → move
        std::unique_ptr<RS_Entity> clone;
        if (LC_OffsetCurveTransform::needsStaging(*e)) {
            using Step = LC_OffsetCurveTransform::Step;
            auto prepared = LC_OffsetCurveTransform::prepare(*e,
                {Step::scale(zero, scaleV), Step::rotate(zero, data.angle), Step::move(data.insertionPoint)});
            if (!prepared) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: native/INSERT transform refused");
                continue;
            }
            clone = std::move(prepared.entity);
        } else {
            clone.reset(e->clone());
            if (!clone || !LC_OffsetCurveTransform::scaleStagedEntity(*clone, zero, scaleV)) {
                RS_DEBUG->print(RS_Debug::D_WARNING, "LC_CopyUtils::paste: scale transform refused");
                continue;
            }
            clone->rotate(zero, data.angle);
            clone->move(data.insertionPoint);
        }
        if (!added && foreignTables != 0) {
            // Merge before copying a successful clone's layers and blocks; a
            // fully refused paste must not change the destination's tables.
            graphic->mergeLineTypes(*src);
        }
        if (e->rtti() == RS2::EntityInsert) {
            doCopyInsert(static_cast<const RS_Insert*>(e), graphic, RS_Entity::Identity | foreignTables);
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
