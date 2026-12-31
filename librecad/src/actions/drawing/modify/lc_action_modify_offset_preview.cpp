/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include "lc_action_modify_offset.h"

#include <algorithm>
#include <exception>
#include <utility>
#include <vector>

#include <QScopeGuard>

#include "lc_actioninfomessagebuilder.h"
#include "lc_curveoffset.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_refline.h"
#include "lc_refpoint.h"
#include "rs_document.h"
#include "rs_preview.h"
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

bool LC_ActionModifyOffset::publishPreview(const QList<RS_Entity*>& roots, std::shared_ptr<Work> work) {
    const QPointer<LC_ActionModifyOffset> alive(this);
    const auto serial = m_serial;
    auto* preview = m_preview.get();
    const auto current = [&] {
        if (!alive || serial != m_serial) return false;
        if (work) return currentWork(work);
        return currentContext() && (!m_sourceInputs || m_sourceInputs->matches(*m_document));
    };
    std::vector<std::unique_ptr<RS_Entity>> guides;
    const auto line = [&](const RS_Vector& a, const RS_Vector& b) {
        guides.push_back(std::make_unique<LC_RefLine>(preview, a, b));
    };
    const bool detail = std::size_t(roots.size()) <= maxPreviewDetail();
    if (!detail) {
        RS_Vector lo{false}, hi{false};
        for (auto* entity : roots) {
            if (!work) entity->calculateBorders();
            if (!alive || serial != m_serial) return false;
            if (!entity->hasValidBorders()) continue;
            lo = lo.valid ? RS_Vector::minimum(lo, entity->getMin()) : entity->getMin();
            hi = hi.valid ? RS_Vector::maximum(hi, entity->getMax()) : entity->getMax();
        }
        if (lo.valid && hi.valid) {
            line({lo.x, lo.y}, {hi.x, lo.y});
            line({hi.x, lo.y}, {hi.x, hi.y});
            line({hi.x, hi.y}, {lo.x, hi.y});
            line({lo.x, hi.y}, {lo.x, lo.y});
        }
    }
    if (getStatus() == SetPosition && m_showRefEntitiesOnPreview) {
        const auto& a = m_offsetData->coord;
        const auto& b = m_offsetData->sideFallback;
        guides.push_back(std::make_unique<LC_RefPoint>(preview, a, m_refPointSize, m_refPointMode));
        guides.push_back(std::make_unique<LC_RefPoint>(preview, b, m_refPointSize, m_refPointMode));
        guides.back()->setHighlighted(true);
        line(a, b);
    }

    // The producer still owns the roots while a virtual call can fail or
    // start a newer hover. Bounds-only previews never take those roots.
    const QList<RS_Entity*> geometry = detail ? roots : QList<RS_Entity*>{};
    for (auto* entity : geometry) {
        entity->setLayer(nullptr);
        entity->clearSelectionFlag();
        if (!alive || serial != m_serial) return false;
        entity->reparent(preview);
        if (!alive || serial != m_serial) return false;
        entity->calculateBorders();
        if (!alive || serial != m_serial) return false;
    }
    return preview->appendPrepared(geometry, std::move(guides), current) && detail;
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

void LC_ActionModifyOffset::previewOffset() try {
    const QPointer<LC_ActionModifyOffset> alive(this);
    if (getStatus() == SetPosition && isInfoCursorForModificationEnabled())
        msg(tr("Offset")).linear(tr("Distance:"), m_offsetData->distance).toInfoCursorZone2(false);
    if (selectionNeedsWorker()) {
        beginPreparation(true);
        if (alive && m_work && getStatus() == SetPosition && m_showRefEntitiesOnPreview) (void)publishPreview({}, m_work);
        return;
    }
    cancelPreparation();
    const auto serial = m_serial;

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
    const auto options = *m_offsetData;
    const auto sources = m_selectedEntities;
    const auto outcome = RS_Modification::offsetWithOutcome(
        options, sources, true, LC_OffsetBatchLimits::preview(), batch, cache);
    auto cleanup = qScopeGuard([&] { qDeleteAll(batch.entitiesToAdd); });
    if (!alive || serial != m_serial || !currentContext()) return;
    showPreviewStatus(outcome);
    if (batch.setActivePen) {
        const auto pen = m_document->getActivePen();
        for (auto* entity : std::as_const(batch.entitiesToAdd)) entity->setPen(pen);
    }
    if (publishPreview(batch.entitiesToAdd)) cleanup.dismiss();
} catch (const std::exception&) {
    // A refused frame leaves the drawing untouched. The next hover can retry.
}
