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

#include "lc_action_modify_offset.h"

#include <cmath>
#include <algorithm>
#include <vector>
#include <unordered_set>
#include <utility>

#include <QStringList>
#include <QKeyEvent>
#include <QTimer>

#include "lc_curveoffset.h"
#include "lc_offset_options_filler.h"
#include "lc_offset_options_widget.h"
#include "lc_offsetcurveui.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_offsetcurvefinalinput.h"
#include "../../../lib/offset_worker/lc_offsetworkerclient.h"
#include "lc_actioncontext.h"
#include "lc_graphicviewport.h"
#include "rs_document.h"
#include "rs_graphicview.h"
#include "rs_preview.h"
#include "rs_polyline.h"
#include "rs_modification.h"

namespace {
    void promoteNativeSources(QList<RS_Entity*>& sources) {
        QList<RS_Entity*> promoted;
        std::unordered_set<const RS_Entity*> natives;
        for (auto* entity : sources) {
            if (entity != nullptr && entity->getParent() != nullptr &&
                entity->getParent()->rtti() == RS2::EntityOffsetCurve) entity = entity->getParent();
            if (entity != nullptr && entity->rtti() == RS2::EntityOffsetCurve && !natives.insert(entity).second) continue;
            promoted.append(entity);
        }
        sources.swap(promoted);
    }
}

LC_ActionModifyOffset::LC_ActionModifyOffset(LC_ActionContext *actionContext)
    :LC_ActionModifyBase("ActionModifyOffset", actionContext,RS2::ActionModifyOffset,
                         {RS2::EntityArc, RS2::EntityCircle, RS2::EntityEllipse, RS2::EntityLine, RS2::EntityPolyline,
                          RS2::EntitySpline, RS2::EntityOffsetCurve, RS2::EntitySplinePoints,
                          RS2::EntityParabola, RS2::EntityHyperbola})
    , m_offsetData(new RS_OffsetData())
    , m_previewCache(std::make_unique<LC_OffsetPreviewCache>()){

    m_offsetData->distance = 0.;
    m_offsetData->number = 1;
    m_offsetData->useCurrentAttributes = true;
    m_offsetData->useCurrentLayer = true;
    m_liveView = m_graphicView;
    if (m_document) m_document->getSelection()->addListener(this);
    if (m_graphic && m_graphic != m_document) m_graphic->getSelection()->addListener(this);
    // QWidget::~QWidget emits destroyed() before QPointers clear, when the
    // view's viewport is already gone: do not let detaching touch it.
    connect(m_graphicView, &QObject::destroyed, this, [this] { m_liveView = nullptr; detachContext(); });
    initWorker();
}

LC_ActionModifyOffset::~LC_ActionModifyOffset() { cancelPreparation(); m_worker.reset(); }

bool LC_ActionModifyOffset::isPreparing() const noexcept { return bool(m_work); }

bool LC_ActionModifyOffset::currentContext() const {
    return m_actionContext && m_document && m_graphic && m_liveView && !m_liveView->isClosing() &&
        m_liveView.data() == m_graphicView && m_liveView->getDocument() == m_document &&
        m_liveView->getViewPort() == m_viewport && m_actionContext->getDocument() == m_document &&
        m_actionContext->getGraphicView() == m_liveView.data() && m_document->isOwner() &&
        (dynamic_cast<const RS_Graphic*>(m_document) || dynamic_cast<const RS_Block*>(m_document)) &&
        LC_OffsetCurveFinalInput::available(*m_document, true, !dynamic_cast<const RS_Block*>(m_document));
}

void LC_ActionModifyOffset::selectedSetDestroyed() { detachContext(); }

void LC_ActionModifyOffset::detachContext() {
    cancelPreparation(); clearPreviewSources();
    detachDocument(m_liveView.data());
    m_liveView = nullptr;
    m_selectedEntities.clear(); m_selectionComplete = false; m_finished = true; setFinished();
}

void LC_ActionModifyOffset::init(int status) {
    cancelPreparation();
    if (currentContext()) LC_ActionModifyBase::init(status);
}

void LC_ActionModifyOffset::suspend() {
    cancelPreparation();
    if (currentContext()) LC_ActionModifyBase::suspend();
}

void LC_ActionModifyOffset::keyPressEvent(QKeyEvent* event) {
    if (isPreparing() && event->key() == Qt::Key_Escape) { finish(); event->accept(); return; }
    if (currentContext()) LC_ActionModifyBase::keyPressEvent(event);
    else event->accept();
}

bool LC_ActionModifyOffset::selectionNeedsWorker() const {
    // Batch preparation determines which selected children form a run.
    if (m_offsetData->mode == LC_OffsetMode::Area) return true;
    if (m_sourceInputs && m_previewSources == m_selectedEntities && m_sourceInputs->needsWorker()) return true;
    std::unordered_set<const RS_Entity*> missing(m_selectedEntities.begin(), m_selectedEntities.end());
    for (auto* entity : *m_document) {
        if (missing.erase(entity) && (dynamic_cast<const RS_Polyline*>(entity) ||
            dynamic_cast<const RS_Ellipse*>(entity) || dynamic_cast<const LC_OffsetCurve*>(entity) ||
            (m_offsetData->asOffsetCurve && LC_CurveOffset::isSupportedSource(*entity))))
            return true;
        if (missing.empty()) return false;
    }
    for (auto* entity : *m_document) {
        const auto* container = dynamic_cast<const RS_EntityContainer*>(entity);
        if (!container || (!dynamic_cast<const RS_Polyline*>(entity) && !dynamic_cast<const LC_OffsetCurve*>(entity))) continue;
        for (const auto* child : *container) if (missing.erase(child)) return true;
        if (missing.empty()) return false;
    }
    return true; // Unknown/stale retained addresses must refuse owned admission, never reach synchronous dereferences.
}

void LC_ActionModifyOffset::trigger() {
    if (!currentContext() || isCommitting()) return;
    if (!selectionNeedsWorker()) {
        cancelPreparation();
        LC_ActionModifyBase::trigger(); return;
    }
    const QPointer<LC_ActionModifyOffset> alive(this);
    deletePreview(); deleteInfoCursor(); deleteHighlights(); deleteSnapper();
    if (alive && currentContext()) beginPreparation(false);
}

bool LC_ActionModifyOffset::isEditableOffsetCurve() const {
    return m_offsetData->asOffsetCurve;
}

void LC_ActionModifyOffset::setEditableOffsetCurve(bool enabled) {
    m_editablePreference = enabled;
    m_offsetData->asOffsetCurve = enabled && offsetMode() == LC_OffsetMode::Curve;
}

LC_OffsetMode LC_ActionModifyOffset::offsetMode() const {
    return m_offsetData->mode;
}

void LC_ActionModifyOffset::setFillRule(LC_CurveFillRule rule) {
    m_areaFillRule = rule;
    setOffsetMode(offsetMode());
}

void LC_ActionModifyOffset::setOffsetJoin(LC_OffsetJoin join) {
    m_polylineJoin = join;
    setOffsetMode(offsetMode());
}

void LC_ActionModifyOffset::setOffsetMode(LC_OffsetMode mode) {
    const bool area = mode == LC_OffsetMode::Area;
    const auto fill = area ? m_areaFillRule : LC_CurveFillRule::NonZero;
    const auto join = area ? LC_OffsetJoin::Miter : m_polylineJoin;
    if (mode == offsetMode() && fill == m_offsetData->fillRule && join == m_offsetData->join) return;
    m_offsetData->mode = mode;
    m_offsetData->fillRule = fill;
    m_offsetData->join = join;
    m_offsetData->asOffsetCurve = !area && m_editablePreference;
    clearPreviewSources();
    refreshOffsetPreview();
}

void LC_ActionModifyOffset::refreshOffsetPreview() {
    m_workerReport.reset();
    if (isCommitting()) {
        cancelPreparation(tr("Offset inputs changed; the drawing was not changed."));
        return;
    }
    // Replay only an existing hover, never an initial panel population.
    const bool refresh = m_selectionComplete &&
        (getStatus() != SetPosition || m_offsetData->sideFallback.valid) &&
        (isPreparing() || (m_hasPreview && m_offsetData->coord.valid));
    cancelPreparation();
    if (refresh && currentContext()) {
        const QPointer<LC_ActionModifyOffset> alive(this);
        const auto serial = m_serial;
        deletePreview();
        // Refresh the snap text too. Otherwise the old refusal stays beside the new contour.
        if (isInfoCursorForModificationEnabled()) drawInfoCursor();
        if (!alive || serial != m_serial || !currentContext()) return;
        previewOffset();
        if (alive && currentContext()) drawPreview();
    }
}

void LC_ActionModifyOffset::doSaveOptions() {
    save("Distance", getDistance());
    save("DistanceFixed",isFixedDistance());

    save("UseCurrentLayer", isUseCurrentLayer());
    save("UseCurrentAttributes", isUseCurrentAttributes());
    save("KeepOriginals", isKeepOriginals());
    save("MultipleCopies", isUseMultipleCopies());
    save("Copies", getCopiesNumber());
    save("EditableOffsetCurve", m_editablePreference);
    save("OffsetMode", offsetMode() == LC_OffsetMode::Area ? QStringLiteral("Area") : QStringLiteral("Curve"));
    save("FillRule", fillRule() == LC_CurveFillRule::EvenOdd ? QStringLiteral("EvenOdd") : QStringLiteral("NonZero"));
    save("OffsetJoin", offsetJoin() == LC_OffsetJoin::Round ? QStringLiteral("Round") : QStringLiteral("Miter"));
}

void LC_ActionModifyOffset::doLoadOptions() {
    applyDistance(loadDouble("Distance", 10.0), loadBool("DistanceFixed", false));

    const bool curLayer = loadBool("UseCurrentLayer", true);
    setUseCurrentLayer(curLayer);
    const bool curAtts = loadBool("UseCurrentAttributes", true);
    setUseCurrentAttributes(curAtts);

    // as AutoCAD's "Erase source=No": an offset adds to the drawing
    const bool keepOriginals = loadBool("KeepOriginals", true);
    setKeepOriginals(keepOriginals);

    applyCopies(std::clamp(loadInt("Copies", 1), 1, RS_OffsetData::kMaximumOffsetCopies),
                loadBool("MultipleCopies", false));
    // The interactive default belongs to the saved-options lifecycle, not construction.
    setEditableOffsetCurve(loadBool("EditableOffsetCurve", true));
    m_areaFillRule = load("FillRule", "NonZero") == "EvenOdd" ? LC_CurveFillRule::EvenOdd : LC_CurveFillRule::NonZero;
    m_polylineJoin = load("OffsetJoin", "Miter") == "Round" ? LC_OffsetJoin::Round : LC_OffsetJoin::Miter;
    setOffsetMode(load("OffsetMode", "Curve") == "Area" ? LC_OffsetMode::Area : LC_OffsetMode::Curve);
}

bool LC_ActionModifyOffset::isInVisualSnapStatus(const int status) {
    return (status == SetReferencePoint) || (status == SetPosition);
}

bool LC_ActionModifyOffset::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    promoteNativeSources(m_selectedEntities);
    // the sources may be replaced: what the preview kept for them is dropped
    clearPreviewSources();
    m_pendingOutcome = std::make_unique<LC_OffsetBatchOutcome>(RS_Modification::offsetWithOutcome(
        *m_offsetData, m_selectedEntities, false, LC_OffsetBatchLimits{}, ctx));
    return m_pendingOutcome->anySourceSucceeded();
}

QString LC_ActionModifyOffset::failureReason(const LC_OffsetSourceOutcome& source, const bool preview) {
    switch (source.status) {
        case LC_OffsetSourceStatus::Succeeded:
            return {};
        case LC_OffsetSourceStatus::NotVisibleOrLocked:
            return tr("hidden or locked");
        case LC_OffsetSourceStatus::TargetLayerUnavailable:
            return tr("the current layer is missing, frozen or locked");
        case LC_OffsetSourceStatus::Vanished:
            return tr("nothing is left at this distance");
        case LC_OffsetSourceStatus::LimitExceeded:
            return preview ? tr("too complex to preview; a click offsets it in full") : tr("the offset is too complex");
        case LC_OffsetSourceStatus::InvalidSource:
            return tr("it cannot be offset");
        case LC_OffsetSourceStatus::OffsetFailed:
            break;
    }
    return offsetFailureReason(source);
}

QString LC_ActionModifyOffset::stopReason(const LC_OffsetSourceOutcome& source) {
    if (source.stoppedBy == LC_OffsetSourceStatus::OffsetFailed) {
        return offsetFailureReason(source);
    }
    return tr("nothing is left at this distance");
}

QString LC_ActionModifyOffset::offsetFailureReason(const LC_OffsetSourceOutcome& source) {
    switch (source.detail) {
        case LC_OffsetFailureDetail::None:
            break;
        case LC_OffsetFailureDetail::ZeroLength:
            return tr("it has no length");
        case LC_OffsetFailureDetail::Unbounded:
            return tr("it is unbounded");
        case LC_OffsetFailureDetail::EllipticSegments:
            return tr("it has elliptic segments");
        case LC_OffsetFailureDetail::RequiresClosedOutline:
            return tr("Area requires a closed polyline of lines and circular arcs, a circle, a full ellipse or a closed spline");
        case LC_OffsetFailureDetail::SourceRetraces:
            return tr("it runs over itself");
        case LC_OffsetFailureDetail::InvalidDistance:
            return tr("the distance is not valid");
        case LC_OffsetFailureDetail::AmbiguousSide:
            return tr("the point does not show which side to offset to");
    }
    switch (source.engineStatus) {
        case LC_CurveOffsetStatus::InvalidSource:
            return tr("it cannot be offset");
        case LC_CurveOffsetStatus::UnsupportedNonPlanar:
            return tr("it does not lie in the drawing plane");
        case LC_CurveOffsetStatus::AmbiguousSide:
            // on the entity, or as near to sides that disagree
            return tr("the point does not show which side to offset to");
        case LC_CurveOffsetStatus::UndefinedTangent:
            return tr("the curve does not move, or has a point where its direction cannot be found");
        case LC_CurveOffsetStatus::DiscontinuousNormal:
            return tr("the curve has a gap or a corner the offset cannot join");
        case LC_CurveOffsetStatus::SingularOffset:
        case LC_CurveOffsetStatus::AmbiguousRegularity:
            return tr("the distance meets the curve's radius of curvature where that cannot be resolved");
        case LC_CurveOffsetStatus::AmbiguousTopology:
            return tr("the offset touches itself where it cannot be trimmed reliably");
        case LC_CurveOffsetStatus::FitFailed:
        case LC_CurveOffsetStatus::ToleranceNotMet:
            return tr("the offset cannot be fitted within the tolerance");
        case LC_CurveOffsetStatus::InvalidDistance:
            return tr("the distance is not valid");
        default:
            // InvalidRequest among them: a programming error, not the user's
            return tr("the offset could not be made");
    }
}

QString LC_ActionModifyOffset::keptPlainReason(
    const LC_OffsetSourceOutcome& source, const LC_OffsetPlainOutcome& plain) {
    switch (plain.reason) {
    case LC_OffsetPlainReason::NotTopLevel:
        return {}; // no native-request notices for nested, detached or staged-only sources
    case LC_OffsetPlainReason::SeveralPieces:
        return tr("the offset has several pieces");
    case LC_OffsetPlainReason::OutputBudget:
        return tr("the editable cache would exceed the output budget");
    case LC_OffsetPlainReason::ZeroSum:
        return tr("the accumulated offset is exactly zero");
    case LC_OffsetPlainReason::UndefinedDefinition:
        return tr("the native definition is undefined or inconsistent");
    case LC_OffsetPlainReason::CheckFailed:
    case LC_OffsetPlainReason::NotCacheRepresentable: {
        LC_OffsetCurveEditResult result;
        result.refusal = plain.reason == LC_OffsetPlainReason::CheckFailed
            ? LC_OffsetCurveRefusal::CheckFailed : LC_OffsetCurveRefusal::NotCacheRepresentable;
        result.checkReason = plain.checkReason;
        return LC_OffsetCurveUI::refusalText(result);
    }
    case LC_OffsetPlainReason::RebaseRefused:
        break;
    }
    for (const auto& attempt : source.rebases) {
        if (attempt.copy != plain.copy) continue;
        if (attempt.nativeRefusal && *attempt.nativeRefusal != LC_OffsetCurveRefusal::None) {
            LC_OffsetCurveEditResult result;
            result.refusal = *attempt.nativeRefusal;
            result.engineStatus = attempt.engineStatus;
            result.checkReason = attempt.checkReason;
            return tr("native rebasing was refused: %1").arg(LC_OffsetCurveUI::refusalText(result));
        }
        if (attempt.proposalRefusal) {
            using Refusal = LC_OffsetCurveAgain::Refusal;
            switch (*attempt.proposalRefusal) {
            case Refusal::None:
                return tr("the remaining work allowance did not admit native rebasing");
            case Refusal::InvalidDefinition:
                return tr("the native source definition is invalid");
            case Refusal::NonCanonicalBasis:
                return tr("the native source basis is not canonical");
            case Refusal::InvalidIncrement:
                return tr("the offset increment is invalid");
            case Refusal::UnresolvedSide:
                return tr("the cache side could not be resolved");
            case Refusal::InvalidCurrentProfile:
                return tr("the retained native profile is invalid");
            case Refusal::ZeroSum:
                return tr("the accumulated offset is exactly zero");
            case Refusal::NonFiniteCombination:
                return tr("the accumulated distance is not finite");
            case Refusal::InexactCombination:
                return tr("the accumulated distance cannot be represented exactly");
            case Refusal::FirstNotProvedUntrimmed:
                return tr("the first inward profile is not proved untrimmed");
            case Refusal::FinalNotProvedUntrimmed:
                return tr("the final arc profile is not proved untrimmed");
            }
        }
        break;
    }
    return tr("the native retained-set composition was not certified");
}

QString LC_ActionModifyOffset::keptPlainMessage(const LC_OffsetBatchOutcome& outcome) {
    // Four fixed-vocabulary reason buckets plus one counted remainder: no
    // per-source output, source names, pointer dereferences or unbounded text.
    struct Bucket { QString reason; qulonglong count = 0; };
    constexpr std::size_t maximumReasons = 4;
    std::vector<Bucket> buckets;
    buckets.reserve(maximumReasons);
    qulonglong copies = 0, sources = 0, otherCopies = 0;
    for (const auto& source : outcome.sources) {
        if (!source.succeeded()) continue; // attempted/rolled-back output is not a committed plain copy
        bool countedSource = false;
        for (const auto& plain : source.keptPlain) {
            const QString reason = keptPlainReason(source, plain);
            if (reason.isEmpty()) continue;
            ++copies;
            if (!countedSource) { ++sources; countedSource = true; }
            auto bucket = std::find_if(buckets.begin(), buckets.end(),
                [&](const Bucket& item) { return item.reason == reason; });
            if (bucket != buckets.end()) ++bucket->count;
            else if (buckets.size() < maximumReasons) buckets.push_back({reason, 1});
            else ++otherCopies;
        }
    }
    if (!copies) return {};
    QStringList reasons;
    for (const auto& bucket : buckets)
        reasons.append(tr("%1: %2").arg(bucket.count).arg(bucket.reason));
    if (otherCopies) reasons.append(tr("%1 further copies had other plain fallback reasons").arg(otherCopies));
    return tr("Offset copies kept plain: %1 (sources: %2). %3")
        .arg(copies).arg(sources).arg(reasons.join(QStringLiteral("; ")));
}

void LC_ActionModifyOffset::doTriggerSelectionUpdate(const bool keepSelected, const LC_DocumentModificationBatch& ctx) {
    // Only sources that were offset change selection; a failed source stays
    // selected. A removed source is known by identity only and never touched.
    // One bulk call each way: without additive selection, select() clears
    // whatever it was not given.
    if (!ctx.success || m_pendingOutcome == nullptr) {
        return;
    }
    std::unordered_set<const RS_Entity*> offsetSources;
    std::unordered_set<const RS_Entity*> removedSources;
    QList<RS_Entity*> toSelect;
    for (const LC_OffsetSourceOutcome& source : std::as_const(m_pendingOutcome->sources)) {
        if (source.succeeded()) {
            offsetSources.insert(source.source);
            toSelect.append(source.createdEntities);
            if (source.sourceRemoved) {
                removedSources.insert(source.source);
            }
        }
    }
    QList<RS_Entity*> toUnselect;
    for (RS_Entity* selected : std::as_const(m_selectedEntities)) {
        if (offsetSources.count(selected) == 0) {
            toSelect.append(selected); // not offset: stays selected
        }
        else if (removedSources.count(selected) == 0) {
            toUnselect.append(selected); // offset, and still in the drawing
        }
    }
    if (!toUnselect.isEmpty()) {
        unselect(toUnselect);
    }
    if (keepSelected) {
        select(toSelect);
    }
}

void LC_ActionModifyOffset::doTriggerCompletion(const bool success) {
    const QPointer<LC_ActionModifyOffset> alive(this);
    int failed = 0;
    int total = 0;
    QStringList reasons;
    // sources that got fewer copies than asked for, and the copies of the last
    // of them: since nothing was left, or since a copy could not be made
    int shortOfCopies = 0;
    int made = 0;
    int requested = 0;
    int stoppedByFailure = 0;
    int stoppedMade = 0;
    int stoppedRequested = 0;
    QStringList stopReasons;
    QStringList areaNotices;
    QString plainNotice;
    if (m_pendingOutcome != nullptr) {
        for (const LC_OffsetSourceOutcome& source : std::as_const(m_pendingOutcome->sources)) {
            ++total;
            // Only the owner row has roots. A run's other selected segments
            // share its copy counts, and one copy can contain several contours.
            if (success && m_offsetData->mode == LC_OffsetMode::Area && source.succeeded() &&
                !source.createdEntities.isEmpty() &&
                std::any_of(source.copyOutputCounts.begin(), source.copyOutputCounts.end(),
                            [](std::size_t count) { return count > 1; })) {
                areaNotices.append(tr("Area created %1 contours").arg(source.createdEntities.size()));
            }
            if (!source.succeeded()) {
                ++failed;
                const QString reason = failureReason(source, false);
                if (!reasons.contains(reason)) {
                    reasons.append(reason);
                }
            }
            else if (!source.complete()) {
                if (source.stoppedBy == LC_OffsetSourceStatus::OffsetFailed) {
                    ++stoppedByFailure;
                    stoppedMade = source.copiesMade;
                    stoppedRequested = source.copiesRequested;
                    const QString reason = stopReason(source);
                    if (!stopReasons.contains(reason)) {
                        stopReasons.append(reason);
                    }
                }
                else {
                    ++shortOfCopies;
                    made = source.copiesMade;
                    requested = source.copiesRequested;
                }
            }
        }
    }
    if (m_pendingOutcome != nullptr) plainNotice = keptPlainMessage(*m_pendingOutcome);
    m_pendingOutcome.reset();
    if (failed > 0) {
        commandMessage(tr("%1 of %2 selected entities could not be offset: %3")
                           .arg(failed)
                           .arg(total)
                           .arg(reasons.join(QStringLiteral("; "))));
        if (!alive || !currentContext()) return;
    }
    if (shortOfCopies == 1) {
        commandMessage(tr("Only %1 of %2 copies fit, since nothing is left at a larger distance; the original was kept")
                           .arg(made)
                           .arg(requested));
        if (!alive || !currentContext()) return;
    }
    else if (shortOfCopies > 1) {
        commandMessage(tr("%1 selected entities got fewer than %2 copies, since nothing is left at a larger distance; "
                          "their originals were kept")
                           .arg(shortOfCopies)
                           .arg(requested));
        if (!alive || !currentContext()) return;
    }
    if (stoppedByFailure == 1) {
        commandMessage(tr("Only %1 of %2 copies were made: %3; the original was kept")
                           .arg(stoppedMade)
                           .arg(stoppedRequested)
                           .arg(stopReasons.join(QStringLiteral("; "))));
        if (!alive || !currentContext()) return;
    }
    else if (stoppedByFailure > 1) {
        commandMessage(tr("%1 selected entities got fewer than %2 copies: %3; their originals were kept")
                           .arg(stoppedByFailure)
                           .arg(stoppedRequested)
                           .arg(stopReasons.join(QStringLiteral("; "))));
        if (!alive || !currentContext()) return;
    }
    for (const auto& notice : std::as_const(areaNotices)) {
        commandMessage(notice);
        if (!alive || !currentContext()) return;
    }
    if (!plainNotice.isEmpty()) commandMessage(plainNotice);
    if (!alive || !currentContext()) return;
    if (success) {
        finish();
        return;
    }
    // Nothing was offset: keep the selection and the current step, so another
    // side or distance can be tried.
    deletePreview();
    updateActionPrompt();
    redrawDrawing();
}

void LC_ActionModifyOffset::finish() {
    cancelPreparation();
    m_pendingOutcome.reset();
    clearPreviewSources();
    if (currentContext()) LC_ActionModifyBase::finish();
    else { m_finished = true; setFinished(); }
}

void LC_ActionModifyOffset::updateSecondPoint(const RS_Vector& point) {
    m_offsetData->coord = m_referencePoint;
    m_offsetData->sideFallback = point;
    if (!m_distanceIsFixed) m_offsetData->distance = (point - m_referencePoint).magnitude();
}

void LC_ActionModifyOffset::onMouseMoveEventSelected(const int status, const LC_MouseEvent* e) {
    if (!currentContext() || isCommitting()) return;
    if (status == SetReferencePoint) {
        m_offsetData->coord = getRelZeroAwarePoint(e, e->snapPoint);
        m_offsetData->sideFallback = RS_Vector(false);
    } else if (status == SetPosition) {
        updateSecondPoint(e->snapPoint);
    } else {
        return;
    }
    previewOffset();
}

bool LC_ActionModifyOffset::doUpdateDistanceByInteractiveInput(const QString& tag, const double distance) {
    if (tag == "distance") {
        setDistance(distance);
        return true;
    }
    return false;
}

bool LC_ActionModifyOffset::doProcessCommand(const int status, const QString& command) {
    bool accept = false;
    switch (status) {
        // a typed distance fixes it, as clicking the field in the options widget
        // would: it stops the second click of the reference-point flow (or the
        // mouse's own distance from the reference point) from overriding it
        case SetReferencePoint:
        case SetPosition: {
            bool ok = false;
            const double distance = RS_Math::eval(command, &ok);
            const QPointer<LC_ActionModifyOffset> alive(this);
            if (ok && distance > RS_TOLERANCE) {
                accept = true;
                applyDistance(distance, true);
            }
            else {
                commandMessage(tr("Not a valid expression"));
            }
            if (alive) updateOptions();
            break;
        }
        default:
            break;
    }
    return accept;
}

void LC_ActionModifyOffset::onMouseLeftButtonReleaseSelected(const int status, const LC_MouseEvent* e) {
    if (!currentContext() || isCommitting()) return;
    switch (status){
        case SetReferencePoint:{
            m_referencePoint = getRelZeroAwarePoint(e, e->snapPoint);
            m_offsetData->coord = m_referencePoint;
            m_offsetData->sideFallback = RS_Vector(false);
            if (m_distanceIsFixed) {
                trigger();
            } else {
                // Retire the first hover before a policy change can replay it as a second point.
                cancelPreparation();
                deletePreview();
                addSnappedPointToVisualSnap(m_referencePoint);
                moveRelativeZero(m_referencePoint);
                setStatus(SetPosition);
            }
            break;
        }
        case SetPosition:{
            // The release can snap somewhere different from the last hover, or arrive without one.
            updateSecondPoint(e->snapPoint);
            trigger();
            break;
        }
        default:
            break;
    }
}

LC_ActionOptionsWidget* LC_ActionModifyOffset::createOptionsWidget() {
    return new LC_OffsetOptionsWidget();
}

LC_ActionOptionsPropertiesFiller* LC_ActionModifyOffset::createOptionsFiller() {
    return new LC_OffsetOptionsFiller();
}

void LC_ActionModifyOffset::setUseMultipleCopies(bool enabled) {
    applyCopies(m_offsetData->number, enabled);
}

void LC_ActionModifyOffset::setCopiesNumber(int number) {
    applyCopies(number, m_offsetData->multipleCopies);
}

void LC_ActionModifyOffset::applyCopies(int number, bool multiple) {
    if (m_offsetData->number == number && m_offsetData->multipleCopies == multiple) return;
    m_offsetData->number = number;
    m_offsetData->multipleCopies = multiple;
    refreshOffsetPreview();
}

double LC_ActionModifyOffset::getDistance() const {
    return m_offsetData->distance;
}

void LC_ActionModifyOffset::setDistance(double distance) {
    applyDistance(distance, m_distanceIsFixed);
}

void LC_ActionModifyOffset::setDistanceFixed(bool fixed) {
    applyDistance(getDistance(), fixed);
}

void LC_ActionModifyOffset::applyDistance(double distance, bool fixed) {
    if (getDistance() == distance && m_distanceIsFixed == fixed) return;
    const bool restart = m_distanceIsFixed && !fixed && getStatus() == SetPosition;
    m_offsetData->distance = distance;
    m_distanceIsFixed = fixed;
    const QPointer<LC_ActionModifyOffset> alive(this);
    if (restart) {
        // Returning to the first pick makes the last hover the new candidate reference.
        m_offsetData->coord = std::exchange(m_offsetData->sideFallback, RS_Vector(false));
        setStatus(SetReferencePoint);
        if (!alive) return;
    }
    refreshOffsetPreview();
    // setStatus already updates the prompt. Redrawing can finish or destroy the action.
    if (alive && !restart && m_selectionComplete && !isFinished() && currentContext()) updateActionPrompt();
}

bool LC_ActionModifyOffset::isAllowTriggerOnEmptySelection() {
    return false;
}

void LC_ActionModifyOffset::onMouseRightButtonReleaseSelected(const int status, [[maybe_unused]] const LC_MouseEvent* event) {
    cancelPreparation();
    if (!currentContext()) return;
    deletePreview();
    if (status == SetReferencePoint){
        if (m_selectionComplete) {
            m_selectionComplete = false;
        }
        else{
            initPrevious(status);
        }
    }
    else{
        initPrevious(status);
    }
}

void LC_ActionModifyOffset::updateActionPromptForSelected(const int status) {
    switch (status) {
        case SetReferencePoint:
            if (m_distanceIsFixed){
                updatePromptTRBack(tr("Specify direction of offset, or enter distance <%1>").arg(getDistance()));
            }
            else {
                updatePromptTRBack(
                    tr("Specify reference point for direction of offset, or enter distance <%1>").arg(getDistance()));
            }
            break;
        case SetPosition:
            updatePromptTRBack(tr("Specify direction of offset, or enter distance <%1>").arg(getDistance()));
            break;
        default:
            updatePrompt();
            break;
    }
}

void LC_ActionModifyOffset::updateActionPromptForSelection() {
    updatePromptTRCancel(tr("Select entities to offset") + getSelectionCompletionHintMsg(),
                         MOD_SHIFT_AND_CTRL(tr("Select contour"), tr("Offset immediately after selection")));
}

LC_ModifyOperationFlags* LC_ActionModifyOffset::getModifyOperationFlags() {
    return m_offsetData.get();
}
