/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include "lc_action_modify_offset.h"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include <QElapsedTimer>
#include <QScopedValueRollback>
#include <QTimer>

#include "lc_curveoffset.h"
#include "lc_ellipseoffsetgeometry.h"
#include "lc_graphicviewport.h"
#include "lc_offsetbatchpreparation.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_offsetcurvepublication.h"
#include "../../../lib/offset_worker/lc_offsetworkerclient.h"
#include "rs_document.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_modification.h"
#include "rs_preview.h"

namespace {
    bool sameValue(double a, double b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
    bool sameValue(const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameValue(a.x, b.x) && sameValue(a.y, b.y) && sameValue(a.z, b.z);
    }
    bool sameOptions(const RS_OffsetData& a, const RS_OffsetData& b) {
        return a.number == b.number && a.useCurrentAttributes == b.useCurrentAttributes &&
            a.useCurrentLayer == b.useCurrentLayer && a.keepOriginals == b.keepOriginals &&
            a.multipleCopies == b.multipleCopies && a.asOffsetCurve == b.asOffsetCurve &&
            a.mode == b.mode && a.fillRule == b.fillRule && a.join == b.join &&
            sameValue(a.distance, b.distance) && sameValue(a.coord, b.coord) && sameValue(a.sideFallback, b.sideFallback);
    }
    // Resolve full ellipse reference picks on the frozen source exactly as
    // batch preparation does. Never infer a side on a tie.
    bool sameEllipsePick(const RS_OffsetData& a, const RS_OffsetData& b, const QList<RS_Entity*>& sources) {
        if (a.mode != LC_OffsetMode::Curve || sources.size() != 1) return false;
        const auto* ellipse = dynamic_cast<const RS_Ellipse*>(sources.front());
        if (!ellipse || ellipse->isEllipticArc() || !LC_EllipseOffsetGeometry::isFinite2D(a.coord) ||
            !LC_EllipseOffsetGeometry::isFinite2D(b.coord) ||
            (b.sideFallback.valid && !LC_EllipseOffsetGeometry::isFinite2D(b.sideFallback))) return false;
        if (sameValue(a.coord, b.coord)) return true;
        if (a.sideFallback.valid || b.sideFallback.valid || !sameValue(a.distance, b.distance)) return false;
        const auto options = LC_CurveOffset::makeOffsetOptions(*ellipse, std::abs(a.distance));
        const auto first = LC_CurveOffset::resolveSide(*ellipse, a.coord, options);
        const auto next = LC_CurveOffset::resolveSide(*ellipse, b.coord, options);
        return first.status == LC_CurveOffsetStatus::Ok && next.status == LC_CurveOffsetStatus::Ok &&
            first.side == next.side;
    }
    bool sameActivePen(const RS_Pen& a, const RS_Pen& b) {
        return a == b && a.getFlags() == b.getFlags() && a.getLineTypeId() == b.getLineTypeId() &&
            sameValue(a.getScreenWidth(), b.getScreenWidth()) && sameValue(a.getAlpha(), b.getAlpha()) &&
            sameValue(a.dashOffset(), b.dashOffset()) && a.getColor().colorName() == b.getColor().colorName();
    }
}

struct LC_ActionModifyOffset::Work {
    qint64 serial = 0;
    RS_Document* document = nullptr;
    std::uint64_t undoEpoch = 0;
    bool preview = false, fixed = false, keepSelected = false;
    int status = 0;
    RS_OffsetData options;
    RS_Pen activePen;
    RS_Layer* activeLayer = nullptr;
    LC_OffsetSelectionSnapshot selection;
    QList<RS_Entity*> actionSources;
    std::array<RS_Vector, 3> world, screen;
    RS_Vector zero, markedZero;
    double angle = 0;
    bool counterClockwise = true;
    QElapsedTimer elapsed;
    std::shared_ptr<LC_OffsetCreationSources> inputs;
    std::unique_ptr<LC_OffsetBatchPreparation> preparation;
    LC_DocumentModificationBatch batch;

    bool expired() const {
        using Limits = LC_OffsetWorkerClient::Deadlines;
        return elapsed.elapsed() >= (preview ? Limits::preview : Limits::commit);
    }
};

bool LC_ActionModifyOffset::isCommitting() const {
    return m_work && !m_work->preview;
}

void LC_ActionModifyOffset::initWorker() {
    m_worker = std::make_unique<LC_OffsetWorkerClient>();
    m_guardTimer = std::make_unique<QTimer>(); m_guardTimer->setInterval(25);
    connect(m_guardTimer.get(), &QTimer::timeout, this, [this] {
        const auto work = m_work; if (!work) return;
        try {
            if (work->expired()) cancelPreparation(tr("Offset preparation timed out; the drawing was not changed."));
            else if (!currentWork(work)) cancelPreparation(tr("Offset inputs changed; the drawing was not changed."));
        } catch (...) { cancelPreparation(tr("Offset preparation could not retain its bounded input snapshot.")); }
    });
}

bool LC_ActionModifyOffset::currentWork(const std::shared_ptr<Work>& work) const {
    if (m_work != work || work->serial != m_serial || !currentContext() || m_document != work->document ||
        m_document->undoStateEpoch() != work->undoEpoch || getStatus() != work->status ||
        m_selectedEntities != work->actionSources || m_distanceIsFixed != work->fixed ||
        !sameOptions(*m_offsetData, work->options) || isKeepModifiedEntitiesSelected() != work->keepSelected ||
        m_graphic->getActiveLayer() != work->activeLayer || !sameActivePen(m_graphic->getActivePen(), work->activePen) ||
        work->expired()) return false;
    if (!work->selection.matches(*m_document)) return false;
    const std::array<RS_Vector, 3> world{m_viewport->toWorld({0, 0}), m_viewport->toWorld({1, 0}), m_viewport->toWorld({0, 1})};
    for (std::size_t i = 0; i < world.size(); ++i) if (!sameValue(world[i], work->world[i])) return false;
    const std::array<RS_Vector, 3> screen{m_viewport->toWorldFromUi(0, 0), m_viewport->toWorldFromUi(1, 0), m_viewport->toWorldFromUi(0, 1)};
    for (std::size_t i = 0; i < screen.size(); ++i) if (!sameValue(screen[i], work->screen[i])) return false;
    if (!sameValue(m_viewport->getRelativeZero(), work->zero) || !sameValue(m_viewport->getMarkedRelativeZero(), work->markedZero)) return false;
    return m_viewport->toWorldAngle(m_viewport->toAbsUCSAngle(0)) == work->angle &&
        m_viewport->areAnglesCounterClockwise() == work->counterClockwise && work->inputs->matches(*m_document);
}

void LC_ActionModifyOffset::cancelPreparation(const QString& reason) {
    const auto work = std::exchange(m_work, {});
    if (m_serial < std::numeric_limits<qint64>::max()) ++m_serial;
    if (m_guardTimer) m_guardTimer->stop();
    if (m_worker) m_worker->cancel();
    if (!work) return;
    m_pendingOutcome.reset();
    if (!reason.isEmpty() && currentContext()) {
        const QPointer<LC_ActionModifyOffset> alive(this);
        deletePreview(); m_preview->clear();
        if (!work->preview) commandMessage(reason);
        if (alive && currentContext()) redrawDrawing();
    }
}

void LC_ActionModifyOffset::beginPreparation(bool preview) {
    const QPointer<LC_ActionModifyOffset> alive(this);
    try {
        if (preview && m_work && m_work->preview && m_guardTimer->isActive() &&
            sameEllipsePick(m_work->options, *m_offsetData, m_work->inputs->sources())) {
            // Follow the cursor only in the guard. The requested geometry stays frozen.
            QScopedValueRollback pick(m_work->options.coord, m_offsetData->coord);
            if (currentWork(m_work)) { pick.commit(); return; }
        }
        cancelPreparation();
        QElapsedTimer elapsed; elapsed.start();
        if (!currentContext() || m_serial == std::numeric_limits<qint64>::max() ||
            m_document->undoStateEpoch() > std::uint64_t(std::numeric_limits<qint64>::max())) return;
        if (!refreshPreviewSources()) throw std::runtime_error("Offset sources exceed owned snapshot admission");
        auto work = std::make_shared<Work>(); work->serial = ++m_serial; work->elapsed = elapsed;
        work->document = m_document; work->undoEpoch = m_document->undoStateEpoch(); work->preview = preview;
        work->options = *m_offsetData; work->fixed = m_distanceIsFixed; work->status = getStatus();
        work->keepSelected = isKeepModifiedEntitiesSelected(); work->actionSources = m_selectedEntities;
        work->activeLayer = m_graphic->getActiveLayer(); work->activePen = m_graphic->getActivePen();
        if (!work->selection.capture(*m_document)) throw std::length_error("Offset selected inventory exceeded");
        work->world = {m_viewport->toWorld({0, 0}), m_viewport->toWorld({1, 0}), m_viewport->toWorld({0, 1})};
        work->screen = {m_viewport->toWorldFromUi(0, 0), m_viewport->toWorldFromUi(1, 0), m_viewport->toWorldFromUi(0, 1)};
        work->zero = m_viewport->getRelativeZero(); work->markedZero = m_viewport->getMarkedRelativeZero();
        work->angle = m_viewport->toWorldAngle(m_viewport->toAbsUCSAngle(0));
        work->counterClockwise = m_viewport->areAnglesCounterClockwise(); work->inputs = m_sourceInputs;
        work->preparation = std::make_unique<LC_OffsetBatchPreparation>(work->options, work->inputs->sources(),
            preview, preview ? LC_OffsetBatchLimits::preview() : LC_OffsetBatchLimits{});
        m_work = work; m_guardTimer->start();
        QTimer::singleShot(0, this, [alive, work] { if (alive) alive->advance(work); });
    } catch (...) {
        if (!alive) return;
        cancelPreparation();
        if (currentContext() && !preview) commandMessage(tr("Offset could not prepare its bounded input snapshot; the drawing was not changed."));
    }
}

void LC_ActionModifyOffset::advance(const std::shared_ptr<Work>& work) {
    if (m_work != work) return;
    const QPointer<LC_ActionModifyOffset> alive(this);
    try {
        if (work->expired()) { cancelPreparation(tr("Offset preparation timed out; the drawing was not changed.")); return; }
        if (!currentWork(work)) { cancelPreparation(tr("Offset inputs changed; the drawing was not changed.")); return; }
        auto* cache = work->options.mode == LC_OffsetMode::Curve ? m_previewCache.get() : nullptr;
        if (work->preparation->advance(work->batch, cache)) { completePreparation(work); return; }
        if (m_requestId == std::numeric_limits<qint64>::max()) throw std::length_error("Offset request identity exhausted");
        auto request = work->preparation->request({++m_requestId, work->serial, work->serial, qint64(work->undoEpoch)}, cache);
        if (!request) throw std::runtime_error("Offset source transport admission refused");
        const bool submitted = m_worker->submit(*request, work->preview ? LC_OffsetWorkerClient::Mode::Preview : LC_OffsetWorkerClient::Mode::Commit,
            [alive, work](LC_OffsetWorkerClient::Outcome outcome) {
                if (!alive || alive->m_work != work) return;
                try {
                    if (!alive->currentWork(work)) { alive->cancelPreparation(tr("Offset inputs changed; the drawing was not changed.")); return; }
                    if (outcome.status != LC_OffsetWorkerClient::Status::Completed || !outcome.completed || !outcome.reaped ||
                        !work->preparation->accept(*outcome.completed)) {
                        alive->cancelPreparation(tr("Offset worker preparation failed; the drawing was not changed.")); return;
                    }
                    QTimer::singleShot(0, alive.data(), [alive, work] { if (alive) alive->advance(work); });
                } catch (...) { if (alive && alive->m_work == work) alive->cancelPreparation(tr("Offset worker preparation was refused; the drawing was not changed.")); }
            });
        if (!submitted) cancelPreparation(tr("Offset worker admission failed; the drawing was not changed."));
    } catch (...) { if (alive && m_work == work) cancelPreparation(tr("Offset preparation was refused; the drawing was not changed.")); }
}

void LC_ActionModifyOffset::completePreparation(const std::shared_ptr<Work>& work) {
    if (!currentWork(work)) { cancelPreparation(tr("Offset inputs changed; the drawing was not changed.")); return; }
    auto& batch = work->batch;
    auto report = std::make_unique<LC_OffsetBatchOutcome>(work->preparation->outcome());
    for (auto& source : report->sources) source.source = work->inputs->original(source.source);
    if (!work->inputs->localize(batch.entitiesToAdd, work->activeLayer, batch.setActiveLayer))
        throw std::runtime_error("Offset private layer rebinding failed");
    for (auto* entity : std::as_const(batch.entitiesToAdd)) entity->setParent(m_document);
    if (batch.setActivePen) for (auto* entity : std::as_const(batch.entitiesToAdd)) entity->setPen(work->activePen);
    m_workerReport = std::make_unique<LC_OffsetBatchOutcome>(*report);
    const QPointer<LC_ActionModifyOffset> alive(this);
    if (work->preview) {
        if (!currentWork(work)) { cancelPreparation(); return; }
        m_guardTimer->stop(); // A hover reentering publication needs a fresh preparation.
        deletePreview(); m_preview->clear();
        if (publishPreview(batch.entitiesToAdd, work)) work->preparation->release();
        if (!alive || m_work != work) return;
        showPreviewStatus(*report);
        if (!alive || m_work != work) return;
        drawPreview();
        if (!alive || m_work != work) return;
        if (!currentWork(work)) { cancelPreparation(tr("Offset preview inputs changed.")); return; }
        m_work.reset();
        if (currentContext()) redrawDrawing();
        return;
    }
    if (!report->anySourceSucceeded()) {
        m_work.reset(); m_guardTimer->stop(); m_pendingOutcome = std::move(report); doTriggerCompletion(false); return;
    }
    QList<RS_Entity*> removed, deselected;
    for (auto* source : std::as_const(batch.entitiesToDelete)) removed.append(work->inputs->original(source));
    for (const auto& source : report->sources) if (source.succeeded()) deselected.append(const_cast<RS_Entity*>(source.source));
    // Match existing copy provenance policy before the no-callback model seal.
    std::unordered_set<quint32> freed;
    std::unordered_set<unsigned long long> freedLineages;
    for (const auto* source : std::as_const(removed)) {
        if (source->sourceHandle()) freed.insert(source->sourceHandle());
        if (source->ownerLineage()) freedLineages.insert(source->lineage());
    }
    std::map<unsigned long long, int> copies;
    std::map<std::pair<unsigned long long, int>, unsigned long long> lineages;
    const auto copiedLineage = [&](unsigned long long source, int number) {
        auto& made = lineages[{source, number}];
        if (!made) made = RS_Entity::newLineage();
        return made;
    };
    for (auto* entity : std::as_const(batch.entitiesToAdd)) {
        if (!entity->sourceHandle() || !freed.erase(entity->sourceHandle())) entity->clearDwgProvenance(RS_Entity::Identity);
        if (entity->ownerLineage()) {
            const auto original = entity->lineage(); const auto number = ++copies[original];
            if (!freedLineages.erase(original)) {
                entity->setLineage(copiedLineage(original, number));
                entity->setOwnerLineage(copiedLineage(entity->ownerLineage(), number));
            }
        }
    }
    auto publication = LC_OffsetCurvePublication::prepareCreation(*m_document, *m_viewport, removed,
        batch.entitiesToAdd, work->keepSelected ? batch.entitiesToAdd : QList<RS_Entity*>{}, deselected, work->inputs->roots());
    m_pendingOutcome = std::move(report);
    if (!publication || !currentWork(work) || !publication->commit()) {
        cancelPreparation(tr("Offset inputs changed before publication; the drawing was not changed.")); return;
    }
    work->preparation->release(); // No callback/allocation between commit and ownership transfer.
    m_work.reset(); m_guardTimer->stop(); publication->notify();
    if (!alive || !currentContext()) return;
    m_viewport->notifyChanged();
    if (alive && currentContext()) doTriggerCompletion(true);
}
