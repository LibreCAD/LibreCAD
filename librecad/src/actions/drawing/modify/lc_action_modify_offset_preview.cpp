/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include "lc_action_modify_offset.h"

#include <algorithm>
#include <utility>

#include <QScopeGuard>

#include "lc_curveoffset.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "rs_document.h"
#include "rs_modification.h"
#include "rs_settings.h"

void LC_ActionModifyOffset::clearPreviewSources() {
    m_previewCache->clear();
    m_previewSources.clear();
    m_sourceInputs.reset();
}

bool LC_ActionModifyOffset::refreshPreviewSources() {
    // The same selected objects can change geometry or pen between mouse moves.
    if (m_sourceInputs && m_previewSources == m_selectedEntities && m_sourceInputs->matches(*m_document))
        return true;

    clearPreviewSources();
    m_previewSources = m_selectedEntities;
    m_sourceInputs = LC_OffsetCreationSources::capture(*m_document, m_previewSources);
    return bool(m_sourceInputs);
}

std::size_t LC_ActionModifyOffset::maxPreviewDetail() {
    const int configured = LC_GET_ONE_INT("Appearance", "MaxPreview", 100);
    return configured > 0 ? static_cast<std::size_t>(configured) : 0;
}

void LC_ActionModifyOffset::previewBounds(const QList<RS_Entity*>& entities) {
    RS_Vector lo{false}, hi{false};
    for (const auto* entity : entities) {
        if (!entity->hasValidBorders()) continue;
        lo = lo.valid ? RS_Vector::minimum(lo, entity->getMin()) : entity->getMin();
        hi = hi.valid ? RS_Vector::maximum(hi, entity->getMax()) : entity->getMax();
    }
    if (lo.valid && hi.valid) {
        previewRefLine({lo.x, lo.y}, {hi.x, lo.y});
        previewRefLine({hi.x, lo.y}, {hi.x, hi.y});
        previewRefLine({hi.x, hi.y}, {lo.x, hi.y});
        previewRefLine({lo.x, hi.y}, {lo.x, lo.y});
    }
}

void LC_ActionModifyOffset::showPreviewStatus(const LC_OffsetBatchOutcome& outcome) {
    if (!isInfoCursorForModificationEnabled()) return;
    for (const auto& source : outcome.sources) {
        if (!source.complete()) {
            appendInfoCursorZoneMessage(source.succeeded() ? stopReason(source) : failureReason(source, true), 2, false);
            break;
        }
    }
}

void LC_ActionModifyOffset::previewOffset() {
    if (selectionNeedsWorker()) { beginPreparation(true); return; }
    cancelPreparation();

    // Direct calculation still uses the live selection. Only the curve engine
    // caches results, and only while a complete source snapshot matches.
    LC_OffsetPreviewCache* cache = nullptr;
    if (std::any_of(m_selectedEntities.cbegin(), m_selectedEntities.cend(),
                    [](const auto* e) { return e && LC_CurveOffset::isSupportedSource(*e); })) {
        try {
            if (refreshPreviewSources()) cache = m_previewCache.get();
        } catch (...) {
            // An optional cache must not prevent ordinary synchronous preview.
            clearPreviewSources();
        }
    } else if (m_sourceInputs) {
        clearPreviewSources();
    }

    LC_DocumentModificationBatch batch;
    const auto outcome = RS_Modification::offsetWithOutcome(
        *m_offsetData, m_selectedEntities, true, LC_OffsetBatchLimits::preview(), batch, cache);
    auto cleanup = qScopeGuard([&] { qDeleteAll(batch.entitiesToAdd); });
    showPreviewStatus(outcome);
    if (batch.entitiesToAdd.isEmpty()) return;

    if (static_cast<std::size_t>(batch.entitiesToAdd.size()) <= maxPreviewDetail()) {
        if (batch.setActivePen) {
            const auto pen = m_document->getActivePen();
            for (auto* entity : std::as_const(batch.entitiesToAdd)) entity->setPen(pen);
        }
        cleanup.dismiss(); // The preview adopts the detailed entities.
        previewEntitiesToAdd(batch);
    } else {
        for (auto* entity : std::as_const(batch.entitiesToAdd)) entity->calculateBorders();
        previewBounds(batch.entitiesToAdd);
    }
}
