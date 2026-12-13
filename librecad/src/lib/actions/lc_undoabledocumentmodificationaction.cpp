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

#include "lc_undoabledocumentmodificationaction.h"

#include "lc_graphicviewport.h"
#include "lc_highlight.h"
#include "lc_undosection.h"
#include "lc_visual_snap_manager.h"
#include "rs_graphicview.h"
#include "rs_graphic.h"
#include "rs_preview.h"

void LC_UndoableDocumentModificationAction::detachDocument(RS_GraphicView* liveView) {
    // The overlays borrow pointers. Only detach existing containers on the
    // original viewport, before retiring their owners.
    if (liveView && liveView == m_graphicView && m_viewport && liveView->getViewPort() == m_viewport) {
        m_viewport->clearOverlayEntitiesContainer(RS2::ActionPreviewEntity);
        m_viewport->clearOverlayEntitiesContainer(RS2::OverlayEffects);
        for (const auto overlay : {RS2::ActionPreviewEntity, RS2::OverlayEffects, RS2::Snapper, RS2::InfoCursor})
            m_viewport->clearOverlayDrawablesContainer(overlay);
    }
    m_document = nullptr; m_graphic = nullptr; m_keyEntity = nullptr;
    m_hasPreview = false;
    if (m_preview) { m_preview->setParent(nullptr); m_preview->clear(); }
    for (auto* entity : *m_highlight) { entity->setParent(nullptr); entity->clearSelectionFlag(); }
    m_highlight->clear();
    m_visualSnapManager->detachFromView();
    m_graphicView = nullptr; m_viewport = nullptr; m_formatter = nullptr; m_infoCursorOverlayPrefs = nullptr;
}

void LC_UndoableDocumentModificationAction::doTrigger() {
    const bool result = m_document->undoableModify(m_viewport, [this](LC_DocumentModificationBatch& ctx)->bool {
       const bool success = doTriggerModifications(ctx);
       ctx.success = success;
       return success;
    },
    [this](const LC_DocumentModificationBatch& ctx, [[maybe_unused]]RS_Document* doc)->void {
        doTriggerSelections(ctx);
    });
    doTriggerCompletion(result);
}

void LC_UndoableDocumentModificationAction::previewEntitiesToAdd(LC_DocumentModificationBatch &ctx) const {
    for (const auto e: std::as_const(ctx.entitiesToAdd)) {
        const RS2::EntityType rtti = e->rtti();
        if (rtti == RS2::EntityInsert || RS2::isDimensionalEntity(rtti)) {
            e->update();
        }
        else{
            e->calculateBorders();
        }
        m_preview->addEntity(e);
    }
}

bool LC_SingleEntityCreationAction::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    RS_Entity* e = doTriggerCreateEntity();
    if (e == nullptr) {
        return false;
    }
    ctx += e;
    return true;
}
