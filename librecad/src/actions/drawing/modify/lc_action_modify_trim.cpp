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

#include "lc_action_modify_trim.h"

#include "lc_actioninfomessagebuilder.h"
#include "lc_actioncontext.h"
#include <QDebug>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QTimer>
#include <vector>
#include "lc_graphicviewport.h"
#include "lc_highlight.h"
#include "lc_selectedset.h"
#include "lc_visual_snap_manager.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "lc_offsetcurvepublication.h"
#include "../../../lib/offset_worker/lc_offsetworkerclient.h"
#include "rs_preview.h"
#include "rs_arc.h"
#include "rs_atomicentity.h"
#include "rs_debug.h"
#include "rs_document.h"
#include "rs_ellipse.h"
#include "rs_graphicview.h"
#include "rs_information.h"
#include "rs_modification.h"

namespace {
    bool sameTrimValue(double a, double b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
    bool sameTrimValue(const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && sameTrimValue(a.x, b.x) && sameTrimValue(a.y, b.y) && sameTrimValue(a.z, b.z);
    }
    bool sameTrimOptions(const LC_StoredCacheTrimOptions& a, const LC_StoredCacheTrimOptions& b) {
        const auto& x = a.kernel; const auto& y = b.kernel;
        return std::tie(x.maxSpansPerCurve, x.maxInputSpans, x.maxInputRecords, x.maxBoxPairs, x.maxLeaves,
            x.maxGeneratedItems, x.maxOrderingComparisons, x.maxRoots, x.maxDepth, x.maxLeafDepth, x.maxFragments,
            x.maxOutputSpans, x.maxOutputControls, x.maxOutputKnots, a.maxOutputEntities, a.maxDisplayEntities,
            a.cancellation.requested) ==
            std::tie(y.maxSpansPerCurve, y.maxInputSpans, y.maxInputRecords, y.maxBoxPairs, y.maxLeaves,
            y.maxGeneratedItems, y.maxOrderingComparisons, y.maxRoots, y.maxDepth, y.maxLeafDepth, y.maxFragments,
            y.maxOutputSpans, y.maxOutputControls, y.maxOutputKnots, b.maxOutputEntities, b.maxDisplayEntities,
            b.cancellation.requested);
    }
    bool isTrimTarget(const RS_Entity* entity, bool allowCacheSpline = false) {
        return entity != nullptr && (entity->rtti() == RS2::EntityOffsetCurve || entity->isAtomic() ||
            (allowCacheSpline && entity->rtti() == RS2::EntitySpline)) &&
            (entity->getParent() == nullptr || entity->getParent()->rtti() != RS2::EntityOffsetCurve);
    }

    RS_Entity* nativeLimitOwner(RS_Entity* entity) {
        if (entity != nullptr && entity->getParent() != nullptr &&
            entity->getParent()->rtti() == RS2::EntityOffsetCurve) {
            auto* owner = entity->getParent();
            if (!owner->isOwner() || owner->size() > kDefaultOffsetDeepEntitiesPerSource ||
                std::find(owner->begin(), owner->end(), entity) == owner->end()) return nullptr;
            return owner;
        }
        return entity;
    }
}

struct LC_ActionModifyTrim::NativeTrimWork {
    RS_Document* document = nullptr;
    RS_Entity *target = nullptr, *limit = nullptr;
    RS_Entity *savedTarget = nullptr, *savedLimit = nullptr;
    RS_Vector targetPick, limitPick, zero, markedZero;
    RS_Vector savedTargetPick, savedLimitPick;
    std::array<RS_Vector, 3> world, screen;
    double angle = 0;
    bool counterClockwise = true, detached = false, nested = false, preview = false, showRefs = false;
    qint64 deadline = LC_OffsetWorkerClient::Deadlines::commit;
    int status = 0;
    std::uint64_t epoch = 0;
    QList<RS_Entity*> selection;
    LC_StoredCacheTrimOptions options;
    QElapsedTimer elapsed;
    std::shared_ptr<LC_OffsetCreationSources> inputs;
    std::unique_ptr<RS_Entity> nestedOperand;
    std::unique_ptr<LC_OffsetTrimWorker::Prepared> prepared;
};

struct LC_ActionModifyTrim::TrimActionData {
    RS_Vector limitCoord;
    RS_Vector trimCoord;
    // the limit, when it is generated by another entity, see setLimitEntity()
    std::unique_ptr<RS_Entity> limitCopy;
    unsigned long long limitId = 0;
    unsigned long long trimId = 0;
    std::size_t demoted = 0;
    std::uint64_t undoEpoch = 0;
    qint64 previewDeadlineForTest = 0;
    QString previewDiagnosticForTest;
    std::optional<std::uint64_t> triggerAdmissionEpoch;
    std::unique_ptr<LC_OffsetTrimWorker> worker;
    std::unique_ptr<QTimer> guard;
    std::shared_ptr<NativeTrimWork> work;
};

/**
 * @param actionContext
 * @param both Trim both entities.
 */
LC_ActionModifyTrim::LC_ActionModifyTrim(LC_ActionContext* actionContext, const bool both)
    : LC_UndoableDocumentModificationAction(both ? "ActionModifyTrim2" : "ActionModifyTrim", actionContext, both ? RS2::ActionModifyTrim2 : RS2::ActionModifyTrim),
      m_actionData(std::make_unique<TrimActionData>()), m_both{both} {
    m_actionData->worker = std::make_unique<LC_OffsetTrimWorker>();
    m_actionData->guard = std::make_unique<QTimer>();
    m_actionData->guard->setInterval(25);
    connect(m_actionData->guard.get(), &QTimer::timeout, this, [this] {
        const auto work = m_actionData->work;
        if (!work) return;
        const QPointer<LC_ActionModifyTrim> alive(this);
        try {
            const bool timedOut = work->elapsed.elapsed() >= work->deadline;
            const bool current = !timedOut && currentNativeTrim(work);
            if (alive && !current) {
                if (work->preview) {
                    if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
                        m_actionData->previewDiagnosticForTest = timedOut
                            ? QStringLiteral("timed out while pending")
                            : QStringLiteral("invalidated while pending");
                    cancelNativePreview(work);
                }
                else if (m_actionData->work == work) {
                    cancelNativeTrim();
                    if (currentTrimContext()) commandMessage(timedOut ? tr("Trim worker timed out; nothing changed") :
                    tr("Trim inputs changed; nothing changed"));
                }
            }
        } catch (...) { if (alive && m_actionData->work == work) { if (work->preview) cancelNativePreview(work); else cancelNativeTrim(); } }
    });
    m_liveTrimView = m_graphicView;
    if (m_document) m_document->getSelection()->addListener(this);
    if (m_liveTrimView) connect(m_liveTrimView.data(), &QObject::destroyed, this, [this] {
        abandonTrimContext(false);
    });
}

LC_ActionModifyTrim::~LC_ActionModifyTrim() {
    cancelNativeTrim();
    if (!currentTrimContext()) abandonTrimContext(true);
    if (m_liveTrimView) disconnect(m_liveTrimView.data(), nullptr, this, nullptr);
}

void LC_ActionModifyTrim::selectedSetDestroyed() {
    // The tracked registration is already removed; do not read the dying document.
    abandonTrimContext(true);
}

bool LC_ActionModifyTrim::currentTrimContext() const {
    return m_actionContext && m_document && m_liveTrimView && !m_liveTrimView->isClosing() &&
        m_liveTrimView.data() == m_graphicView && m_actionContext->getDocument() == m_document &&
        m_actionContext->getGraphicView() == m_liveTrimView.data() &&
        m_liveTrimView->getViewPort() == m_viewport && m_liveTrimView->getDocument() == m_document &&
        m_document->isOwner();
}

void LC_ActionModifyTrim::abandonTrimContext(const bool viewportMayBeAlive) {
    cancelNativeTrim();
    // Existing overlay containers only: no lazy allocation or redraw through a stale context.
    auto* viewport = viewportMayBeAlive && m_liveTrimView && m_liveTrimView.data() == m_graphicView &&
        m_liveTrimView->getViewPort() == m_viewport ? m_viewport : nullptr;
    if (viewport) {
        viewport->clearOverlayEntitiesContainer(RS2::ActionPreviewEntity);
        viewport->clearOverlayEntitiesContainer(RS2::OverlayEffects);
        for (const auto overlay : {RS2::ActionPreviewEntity, RS2::OverlayEffects, RS2::Snapper, RS2::InfoCursor})
            viewport->clearOverlayDrawablesContainer(overlay);
    }
    m_trimEntity = m_limitEntity = nullptr;
    m_actionData->trimId = m_actionData->limitId = 0;
    m_actionData->limitCopy.reset(); m_actionData->demoted = 0;
    if (m_preview) { m_preview->setParent(nullptr); m_preview->clear(); }
    for (auto* entity : *m_highlight) { entity->setParent(nullptr); entity->clearSelectionFlag(); }
    m_highlight->clear(); m_hasPreview = false;
    m_visualSnapManager->detachFromView();
    m_document = nullptr; m_graphic = nullptr; m_keyEntity = nullptr;
    m_graphicView = nullptr; m_viewport = nullptr; m_formatter = nullptr; m_infoCursorOverlayPrefs = nullptr;
    m_finished = true;
    setFinished();
}

RS_Entity* LC_ActionModifyTrim::mappedTrimPick(const RS_Entity* address, const bool allowNestedLimit) const {
    if (!address || !currentTrimContext()) return nullptr;
    constexpr std::size_t cap = std::size_t{1} << 20;
    const int direct = m_document->findEntityIndex(address);
    if (direct >= 0) {
        auto* entity = m_document->entityAt(direct);
        if (!entity || entity->getParent() != m_document || entity->isDeleted()) return nullptr;
        if (entity->rtti() == RS2::EntityOffsetCurve) {
            const auto* native = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!native || !native->isOwner()) return nullptr;
        }
        return entity;
    }
    // Compare saved child addresses only while walking live, owned containers.
    // The immediate owning container, not a child's arbitrary parent pointer,
    // establishes the mapping. Native children may only map to a direct owner.
    std::vector<RS_EntityContainer*> pending;
    std::size_t work = 0;
    for (auto* root : *m_document) {
        if (++work > cap) return nullptr;
        if (!root || root->getParent() != m_document || root->isDeleted()) continue;
        auto* container = dynamic_cast<RS_EntityContainer*>(root);
        if (!container || !container->isOwner() || container->size() > cap) continue;
        if (container->rtti() == RS2::EntityOffsetCurve) {
            if (!dynamic_cast<LC_OffsetCurve*>(container)) continue;
            for (auto* child : *container) {
                if (++work > cap) return nullptr;
                if (child == address) return child && child->getParent() == container && !child->isDeleted() ? root : nullptr;
            }
        } else if (allowNestedLimit) pending.push_back(container);
    }
    while (!pending.empty()) {
        auto* container = pending.back(); pending.pop_back();
        for (auto* child : *container) {
            if (++work > cap) return nullptr;
            if (!child || child->getParent() != container || child->isDeleted()) continue;
            // A native nested in an INSERT/group is never an explicit native limit.
            if (child->rtti() == RS2::EntityOffsetCurve) continue;
            if (child == address) return child;
            auto* nested = dynamic_cast<RS_EntityContainer*>(child);
            if (nested && nested->isOwner() && nested->size() <= cap) pending.push_back(nested);
        }
    }
    return nullptr;
}

void LC_ActionModifyTrim::mouseMoveEvent(QMouseEvent* event) {
    if (hasPendingNativeTrim()) {
        if (!m_actionData->work->preview) return;
        cancelNativeTrim();
    }
    if (!validateCapturedTrimInputs()) return;
    RS_PreviewActionInterface::mouseMoveEvent(event);
}

void LC_ActionModifyTrim::mousePressEvent(QMouseEvent* event) {
    if (hasPendingNativeTrim()) {
        if (!m_actionData->work->preview) return;
        cancelNativeTrim();
    }
    if (!validateCapturedTrimInputs()) return;
    RS_ActionInterface::mousePressEvent(event);
}

void LC_ActionModifyTrim::mouseReleaseEvent(QMouseEvent* event) {
    if (hasPendingNativeTrim() && !m_actionData->work->preview && event->button() != Qt::RightButton) return;
    if (hasPendingNativeTrim()) cancelNativeTrim();
    if (!validateCapturedTrimInputs()) return;
    RS_ActionInterface::mouseReleaseEvent(event);
}

void LC_ActionModifyTrim::init(const int status) {
    cancelNativeTrim();
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    if (mayInitWithContextEntity(status)) {
        const auto* saved = m_actionContext->getContextMenuActionContextEntity();
        if (saved && !mappedTrimPick(saved, false))
            m_actionContext->saveContextMenuActionContext(nullptr, RS_Vector(false), false);
    }
    if (status == ChooseLimitEntity) {
        m_trimEntity = m_limitEntity = nullptr;
        m_actionData->trimId = m_actionData->limitId = 0;
        m_actionData->limitCopy.reset();
    }
    m_snapMode.clear();
    m_snapMode.restriction = RS2::RestrictNothing;
    RS_PreviewActionInterface::init(status);
}

void LC_ActionModifyTrim::doInitWithContextEntity(RS_Entity* contextEntity, const RS_Vector& clickPos) {
    contextEntity = mappedTrimPick(contextEntity, false);
    if (isTrimTarget(contextEntity, hasNativeTrimPartner(contextEntity))) {
        m_trimEntity = contextEntity;
        m_actionData->trimId = contextEntity->getId();
        m_actionData->trimCoord = clickPos;
        m_actionData->undoEpoch = m_document->undoStateEpoch();
    }
}

void LC_ActionModifyTrim::finish() {
    cancelNativeTrim();
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    RS_PreviewActionInterface::finish();
}

void LC_ActionModifyTrim::suspend() {
    cancelNativeTrim();
    if (currentTrimContext()) RS_PreviewActionInterface::suspend();
}

void LC_ActionModifyTrim::keyPressEvent(QKeyEvent* event) {
    if (hasPendingNativeTrim() && event->key() == Qt::Key_Escape) {
        const auto work = m_actionData->work;
        if (work->preview) cancelNativePreview(work); else cancelNativeTrim();
        event->accept(); return;
    }
    if (currentTrimContext()) RS_PreviewActionInterface::keyPressEvent(event);
    else event->accept();
}

/**
 * The entity a click picks as the limit, or as the first entity of Trim Two; nullptr if there is none.
 */
RS_Entity* LC_ActionModifyTrim::catchLimitEntity(const LC_MouseEvent* e) const {
    if (m_both) {
        // Trim Two replaces this entity by a trimmed copy in the drawing, as it does the second one, so
        // like the second one it must be an atomic entity of the drawing itself: not a segment of a
        // polyline, nor a line of a spline, a block reference or a dimension
        RS_Entity* entity = nativeLimitOwner(catchEntityByEvent(e, RS2::ResolveNone));
        return isTrimTarget(entity, hasNativeTrimPartner(entity)) ? entity : nullptr;
    }
    RS_Entity* entity = catchEntityByEvent(e, RS2::ResolveAllButTextImage);
    // the lines a spline is drawn with only approximate it: the curve is the limit, not the line clicked
    if (entity != nullptr && entity->getParent() != nullptr && entity->getParent()->rtti() == RS2::EntitySpline) {
        entity = entity->getParent();
    }
    return nativeLimitOwner(entity);
}

/**
 * The owners of entities that are not editable (see RS_Information::isEditable()) rebuild them, and so free
 * them, whenever they are updated, as all block references are when a layer is shown or hidden or an edit is
 * redone. A limit the action keeps between clicks is therefore a copy of such an entity, apart from the drawing.
 */
void LC_ActionModifyTrim::setLimitEntity(RS_Entity* entity) {
    entity = mappedTrimPick(entity, !m_both);
    if (entity && entity->rtti() == RS2::EntityOffsetCurve && entity->getParent() != m_document) entity = nullptr;
    if (m_both && !isTrimTarget(entity, hasNativeTrimPartner(entity))) entity = nullptr;
    if (entity == m_limitEntity) {
        return;
    }
    std::unique_ptr<RS_Entity> preparedCopy;
    if (entity != nullptr && (!RS_Information::isEditable(entity) || entity->getParent() != m_document)) {
        // One-sided ordinary subentities remain usable even if their owner is
        // subsequently rebuilt or deleted. Never retain a borrowed child address.
        std::unique_ptr<RS_Entity> copy(entity->clone());
        if (!copy) { m_limitEntity = nullptr; m_actionData->limitId = 0; m_actionData->limitCopy.reset(); return; }
        copy->setPen(entity->getPen(true));
        copy->setLayer(nullptr);
        copy->setParent(nullptr);
        entity = copy.get();
        preparedCopy = std::move(copy);
    }
    m_limitEntity = entity;
    m_actionData->limitId = entity ? entity->getId() : 0;
    m_actionData->limitCopy.swap(preparedCopy);
    if (entity) m_actionData->undoEpoch = m_document->undoStateEpoch();
}

bool LC_ActionModifyTrim::capturedTrimInputsLive() const {
    if (!currentTrimContext()) return false;
    if ((m_trimEntity || m_limitEntity) && m_actionData->undoEpoch != m_document->undoStateEpoch()) return false;
    const auto live = [&](const RS_Entity* address, unsigned long long id) {
        if (!address) return true;
        // Only the action's private limit copy may be outside the document.
        // All other retained addresses are compared before their first getter.
        if (address == m_actionData->limitCopy.get()) return address->getId() == id;
        if (m_document->findEntityIndex(address) < 0) return false;
        return address->getId() == id && address->getParent() == m_document && !address->isDeleted();
    };
    return live(m_trimEntity, m_actionData->trimId) && live(m_limitEntity, m_actionData->limitId);
}

bool LC_ActionModifyTrim::validateCapturedTrimInputs() {
    if (!currentTrimContext()) { abandonTrimContext(true); return false; }
    if (capturedTrimInputsLive()) return true;
    m_trimEntity = nullptr; m_limitEntity = nullptr;
    m_actionData->trimId = m_actionData->limitId = 0;
    m_actionData->limitCopy.reset(); m_actionData->demoted = 0;
    // Private preview ownership is released even when the view changed.
    m_preview->clear();
    if (currentTrimContext()) {
        deletePreviewAndHighlights();
        setStatus(ChooseLimitEntity);
    }
    commandMessage(tr("Trim refused: a stored source is no longer live in this editable document; nothing changed"));
    return false;
}

bool LC_ActionModifyTrim::hasPendingNativeTrim() const noexcept { return bool(m_actionData->work); }
LC_OffsetTrimWorker* LC_ActionModifyTrim::nativeTrimWorkerForTest() const noexcept { return m_actionData->worker.get(); }
QString LC_ActionModifyTrim::nativeTrimPreviewDiagnosticForTest() const {
    return m_actionData->previewDiagnosticForTest;
}
void LC_ActionModifyTrim::setNativeTrimPreviewDeadlineForTest(const qint64 deadline) noexcept {
    m_actionData->previewDeadlineForTest = deadline > 0
        ? std::clamp<qint64>(deadline, LC_OffsetWorkerClient::Deadlines::preview,
            LC_OffsetWorkerClient::Deadlines::commit)
        : 0;
}

void LC_ActionModifyTrim::cancelNativeTrim() {
    m_actionData->work.reset();
    if (m_actionData->guard) m_actionData->guard->stop();
    if (m_actionData->worker) m_actionData->worker->cancel();
}

void LC_ActionModifyTrim::cancelNativePreview(const std::shared_ptr<NativeTrimWork>& work) {
    if (m_actionData->work != work) return;
    if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS") &&
        m_actionData->previewDiagnosticForTest.isEmpty())
        m_actionData->previewDiagnosticForTest = QStringLiteral("cancelled without a classified outcome");
    const QPointer<LC_ActionModifyTrim> alive(this);
    cancelNativeTrim();
    if (currentTrimContext()) deletePreviewAndHighlights();
    if (alive && !m_actionData->work && m_preview) { m_preview->clear(); m_hasPreview = false; }
    if (alive && !m_actionData->work && currentTrimContext()) m_graphicView->redraw(RS2::RedrawOverlay);
}

bool LC_ActionModifyTrim::currentNativeTrim(const std::shared_ptr<NativeTrimWork>& work) const {
    if (m_actionData->work != work || !currentTrimContext() || m_document != work->document ||
        !capturedTrimInputsLive() || m_document->undoStateEpoch() != work->epoch ||
        work->elapsed.elapsed() >= work->deadline ||
        m_trimEntity != work->savedTarget || m_limitEntity != work->savedLimit || getStatus() != work->status ||
        (work->preview && m_showRefEntitiesOnPreview != work->showRefs) ||
        !sameTrimValue(m_actionData->trimCoord, work->savedTargetPick) ||
        !sameTrimValue(m_actionData->limitCoord, work->savedLimitPick)) return false;
    const QPointer<const LC_ActionModifyTrim> alive(this);
    const auto options = storedCacheTrimOptions();
    if (!alive || m_actionData->work != work || !sameTrimOptions(options, work->options) ||
        (options.cancellation.requested && options.cancellation.requested->load(std::memory_order_relaxed))) return false;
    auto selection = m_document->getSelection()->begin();
    for (auto* entity : work->selection) {
        if (selection == m_document->getSelection()->end() || *selection != entity) return false;
        ++selection;
    }
    if (selection != m_document->getSelection()->end()) return false;
    const std::array<RS_Vector, 3> world{m_viewport->toWorld({0, 0}), m_viewport->toWorld({1, 0}), m_viewport->toWorld({0, 1})};
    const std::array<RS_Vector, 3> screen{m_viewport->toWorldFromUi(0, 0), m_viewport->toWorldFromUi(1, 0), m_viewport->toWorldFromUi(0, 1)};
    for (std::size_t i = 0; i < world.size(); ++i)
        if (!sameTrimValue(world[i], work->world[i]) || !sameTrimValue(screen[i], work->screen[i])) return false;
    if (!sameTrimValue(m_viewport->getRelativeZero(), work->zero) ||
        !sameTrimValue(m_viewport->getMarkedRelativeZero(), work->markedZero) ||
        !sameTrimValue(m_viewport->toWorldAngle(m_viewport->toAbsUCSAngle(0)), work->angle) ||
        m_viewport->areAnglesCounterClockwise() != work->counterClockwise) return false;
    if (work->detached) {
        if (m_actionData->limitCopy.get() != work->limit) return false;
        return work->inputs->matchesDetached(*m_document, m_actionData->limitCopy.get());
    }
    if (work->nested) {
        if (mappedTrimPick(work->limit, true) != work->limit) return false;
        return work->inputs->matchesNested(*m_document, work->limit);
    }
    return work->inputs->matches(*m_document);
}

void LC_ActionModifyTrim::beginNativeTrim() {
    beginNativeTrimWork(m_trimEntity, m_limitEntity, m_actionData->trimCoord, m_actionData->limitCoord, false);
}

void LC_ActionModifyTrim::beginNativeTrimWork(RS_Entity* target, RS_Entity* limit,
    const RS_Vector& targetPick, const RS_Vector& limitPick, const bool preview) {
    const QPointer<LC_ActionModifyTrim> alive(this);
    if (preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
        m_actionData->previewDiagnosticForTest = QStringLiteral("admission started");
    std::shared_ptr<NativeTrimWork> initiated;
    try {
        QElapsedTimer elapsed; elapsed.start();
        if (!validateCapturedTrimInputs() || !target || !limit || target == limit ||
            m_document->undoStateEpoch() >= std::uint64_t(std::numeric_limits<qint64>::max())) return;
        target = mappedTrimPick(target, false);
        const bool detached = limit == m_actionData->limitCopy.get();
        if (!detached) limit = mappedTrimPick(limit, preview && !m_both);
        if (!target || !limit || target == limit) return;
        const bool nested = !detached && limit->getParent() != m_document;
        if (nested && (!preview || m_both)) return;
        auto work = std::make_shared<NativeTrimWork>();
        initiated = work;
        work->elapsed = elapsed;
        work->document = m_document; work->target = target; work->limit = limit;
        work->targetPick = targetPick; work->limitPick = limitPick;
        work->savedTarget = m_trimEntity; work->savedLimit = m_limitEntity;
        work->savedTargetPick = m_actionData->trimCoord; work->savedLimitPick = m_actionData->limitCoord;
        work->status = getStatus(); work->epoch = m_document->undoStateEpoch();
        work->detached = detached; work->nested = nested; work->preview = preview;
        work->deadline = preview && m_actionData->previewDeadlineForTest > 0
            ? m_actionData->previewDeadlineForTest
            : preview ? LC_OffsetWorkerClient::Deadlines::preview : LC_OffsetWorkerClient::Deadlines::commit;
        work->showRefs = m_showRefEntitiesOnPreview;
        for (auto* selected : *m_document->getSelection()) {
            if (work->selection.size() == 4096) throw std::length_error("Trim selection exceeded");
            work->selection.append(selected);
        }
        work->world = {m_viewport->toWorld({0, 0}), m_viewport->toWorld({1, 0}), m_viewport->toWorld({0, 1})};
        work->screen = {m_viewport->toWorldFromUi(0, 0), m_viewport->toWorldFromUi(1, 0), m_viewport->toWorldFromUi(0, 1)};
        work->zero = m_viewport->getRelativeZero(); work->markedZero = m_viewport->getMarkedRelativeZero();
        work->angle = m_viewport->toWorldAngle(m_viewport->toAbsUCSAngle(0));
        work->counterClockwise = m_viewport->areAnglesCounterClockwise();
        if (work->detached) work->inputs = LC_OffsetCreationSources::captureDetachedLimit(*m_document, *work->target, *work->limit);
        else if (work->nested) work->inputs = LC_OffsetCreationSources::captureNestedLimit(*m_document, *work->target, *work->limit);
        else work->inputs = LC_OffsetCreationSources::capture(*m_document, {work->target, work->limit});
        if (!work->inputs || work->inputs->sources().size() != 2 || work->inputs->originals().size() != 2 ||
            work->inputs->originals()[0] != work->target || work->inputs->originals()[1] != work->limit)
            throw std::runtime_error("Trim input snapshot refused");
        work->options = storedCacheTrimOptions();
        if (!alive || m_actionData->work || !currentTrimContext() || m_trimEntity != work->savedTarget ||
            m_limitEntity != work->savedLimit || getStatus() != work->status) return;
        if (!capturedTrimInputsLive() || m_document->undoStateEpoch() != work->epoch ||
            mappedTrimPick(work->target, false) != work->target ||
            (work->detached ? m_actionData->limitCopy.get() != work->limit :
             mappedTrimPick(work->limit, work->nested) != work->limit))
            throw std::runtime_error("Trim input changed after capture");
        m_actionData->work = work;
        if (!currentNativeTrim(work)) throw std::runtime_error("Trim input changed");
        if (work->nested) work->nestedOperand = work->inputs->cloneWorkerSource(1);
        auto targetCopy = work->inputs->cloneWorkerSource(0), limitCopy = work->inputs->cloneWorkerSource(1);
        if (!targetCopy || !limitCopy || (work->nested && !work->nestedOperand)) {
            throw std::runtime_error("Trim worker source clone refused");
        }
        const bool started = m_actionData->worker->start(std::move(targetCopy), work->targetPick,
            std::move(limitCopy), work->limitPick, m_both, work->options.kernel, qint64(work->epoch), qint64(work->epoch),
            preview ? LC_OffsetWorkerClient::Mode::Preview : LC_OffsetWorkerClient::Mode::Commit, [alive, work](LC_OffsetTrimWorker::Outcome result) {
                if (!alive || alive->m_actionData->work != work) return;
                if (result.status != LC_OffsetTrimWorker::Status::Completed || !result.prepared) {
                    if (work->preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
                        alive->m_actionData->previewDiagnosticForTest =
                            QStringLiteral("worker failed status=%1 client=%2 requests=%3/%4 elapsed=%5ms: %6")
                                .arg(int(result.status))
                                .arg(result.clientStatus ? int(*result.clientStatus) : -1)
                                .arg(result.outcomesReceived).arg(result.requestsSubmitted)
                                .arg(result.elapsedMilliseconds)
                                .arg(QString::fromUtf8(result.diagnostics.left(512)));
                    qWarning() << "Trim worker failed; status=" << int(result.status)
                               << "clientStatus=" << (result.clientStatus ? int(*result.clientStatus) : -1)
                               << "outcomesReceived=" << result.outcomesReceived
                               << "requestsSubmitted=" << result.requestsSubmitted
                               << "elapsedMs=" << result.elapsedMilliseconds
                               << "preview=" << work->preview
                               << "diagnostics=" << result.diagnostics.left(512);
                    if (work->preview) { alive->cancelNativePreview(work); return; }
                    alive->cancelNativeTrim();
                    if (!work->preview && alive->currentTrimContext()) alive->commandMessage(result.status == LC_OffsetTrimWorker::Status::TimedOut ?
                        tr("Trim worker timed out; nothing changed") : tr("Offset cache trim worker failed; nothing changed"));
                    return;
                }
                if (work->preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
                    alive->m_actionData->previewDiagnosticForTest = QStringLiteral("worker completed");
                work->prepared = std::move(result.prepared);
                try { if (work->preview) alive->completeNativePreview(work); else alive->completeNativeTrim(work); }
                catch (...) {
                    if (alive && alive->m_actionData->work == work) {
                        if (work->preview) {
                            if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
                                alive->m_actionData->previewDiagnosticForTest =
                                    QStringLiteral("completion threw; result publication aborted");
                            alive->cancelNativePreview(work);
                        }
                        else { alive->cancelNativeTrim(); if (alive->currentTrimContext()) alive->commandMessage(tr("Offset cache trim preparation failed; nothing changed")); }
                    }
                }
            });
        if (!started) {
            throw std::runtime_error("Trim worker admission refused");
        }
        if (preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest = QStringLiteral("worker admitted");
        m_actionData->guard->start();
    } catch (const std::exception& error) {
        if (preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest =
                QStringLiteral("admission failed: %1").arg(QString::fromUtf8(error.what()));
        if (!alive) return;
        if (initiated && m_actionData->work == initiated) {
            if (preview) cancelNativePreview(initiated); else cancelNativeTrim();
        }
        if (!alive) return;
        if (!preview && currentTrimContext()) commandMessage(tr("Offset cache trim preparation failed; nothing changed"));
    } catch (...) {
        if (preview && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest = QStringLiteral("admission failed: unknown exception");
        if (!alive) return;
        if (initiated && m_actionData->work == initiated) {
            if (preview) cancelNativePreview(initiated); else cancelNativeTrim();
        }
        if (alive && !preview && currentTrimContext())
            commandMessage(tr("Offset cache trim preparation failed; nothing changed"));
    }
}

void LC_ActionModifyTrim::completeNativePreview(const std::shared_ptr<NativeTrimWork>& work) {
    const QPointer<LC_ActionModifyTrim> alive(this);
    if (!currentNativeTrim(work)) {
        if (alive && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest =
                work->elapsed.elapsed() >= work->deadline
                    ? QStringLiteral("timed out before completion")
                    : QStringLiteral("invalidated before completion");
        if (alive) cancelNativePreview(work);
        return;
    }
    const auto receipt = work->prepared->completions(work->epoch);
    if (!receipt) throw std::runtime_error("Trim preview completion missing");
    LC_DocumentModificationBatch batch;
    auto* limit = work->nested ? work->nestedOperand.get() : work->limit;
    const auto result = RS_Modification::trimStoredCachePrepared(*m_document, *work->target, work->targetPick,
        *limit, work->limitPick, m_both, batch, *receipt, work->options);
    if (batch.entitiesToAdd.size() > qsizetype(work->options.admittedOutputEntities())) {
        qDeleteAll(batch.entitiesToAdd);
        batch.entitiesToAdd.clear();
        throw std::runtime_error("Trim preview output exceeded");
    }
    std::vector<std::unique_ptr<RS_Entity>> owners;
    try { owners.reserve(std::size_t(batch.entitiesToAdd.size())); }
    catch (...) { qDeleteAll(batch.entitiesToAdd); batch.entitiesToAdd.clear(); throw; }
    for (auto* entity : std::as_const(batch.entitiesToAdd)) owners.emplace_back(entity);
    if (!alive) return;
    if (!result.result) {
        if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest =
                QStringLiteral("geometry refused=%1 stage=%2 roots=%3 pairs=%4 leaves=%5")
                    .arg(int(result.cacheRefusal.value_or(LC_OffsetCacheTrim::Refusal::InvalidInput)))
                    .arg(int(result.cacheWork.failureStage)).arg(result.cacheWork.rootRecords)
                    .arg(result.cacheWork.intersections.totalBoxPairs)
                    .arg(result.cacheWork.intersections.generatedLeaves);
        if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            qWarning() << "Trim preview refused; refusal="
                       << int(result.cacheRefusal.value_or(LC_OffsetCacheTrim::Refusal::InvalidInput))
                       << "stage=" << int(result.cacheWork.failureStage)
                       << "roots=" << result.cacheWork.rootRecords
                       << "pairs=" << result.cacheWork.intersections.totalBoxPairs
                       << "leaves=" << result.cacheWork.intersections.generatedLeaves
                       << "items=" << result.cacheWork.intersections.generatedItems
                       << "comparisons=" << result.cacheWork.intersections.orderingComparisons;
        if (alive) cancelNativePreview(work);
        return;
    }
    if (!currentNativeTrim(work)) {
        if (alive && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
            m_actionData->previewDiagnosticForTest =
                work->elapsed.elapsed() >= work->deadline
                    ? QStringLiteral("timed out after geometry completion")
                    : QStringLiteral("invalidated after geometry completion");
        if (alive) cancelNativePreview(work);
        return;
    }
    if (owners.empty() && qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
        qWarning() << "Trim preview produced no fragments; roots=" << result.cacheWork.rootRecords
                   << "pairs=" << result.cacheWork.intersections.totalBoxPairs;
    deletePreviewAndHighlights();
    if (!alive || !currentNativeTrim(work)) { if (alive) cancelNativePreview(work); return; }
    m_preview->clear();
    for (auto& entity : owners) if (entity) { m_preview->addEntity(entity.get()); entity.release(); }
    if (m_showRefEntitiesOnPreview) {
        if (result.intersection1.valid) previewRefPoint(result.intersection1);
        if (result.intersection2.valid) previewRefPoint(result.intersection2);
    }
    if (!alive || m_actionData->work != work) return;
    highlightHover(work->target);
    if (!alive || m_actionData->work != work) return;
    if (!currentNativeTrim(work)) {
        if (alive) cancelNativePreview(work);
        return;
    }
    m_actionData->guard->stop();
    drawPreviewAndHighlights();
    if (!alive || m_actionData->work != work) return;
    if (!currentNativeTrim(work)) {
        if (alive) cancelNativePreview(work);
        return;
    }
    m_actionData->work.reset();
    if (qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS"))
        m_actionData->previewDiagnosticForTest =
            QStringLiteral("completed preview entities=%1").arg(m_preview->count());
}

void LC_ActionModifyTrim::completeNativeTrim(const std::shared_ptr<NativeTrimWork>& work) {
    const QPointer<LC_ActionModifyTrim> alive(this);
    if (!currentNativeTrim(work)) {
        if (alive && m_actionData->work == work) { cancelNativeTrim(); if (currentTrimContext()) commandMessage(tr("Trim inputs changed; nothing changed")); }
        return;
    }
    const auto receipt = work->prepared->completions(work->epoch);
    if (!receipt) throw std::runtime_error("Trim completion missing");
    LC_DocumentModificationBatch batch;
    const auto result = RS_Modification::trimStoredCachePrepared(*m_document, *work->target, work->targetPick,
        *work->limit, work->limitPick, m_both, batch, *receipt, work->options);
    if (batch.entitiesToAdd.size() > qsizetype(work->options.admittedOutputEntities())) {
        qDeleteAll(batch.entitiesToAdd);
        batch.entitiesToAdd.clear();
        throw std::runtime_error("Trim output exceeded");
    }
    std::vector<std::unique_ptr<RS_Entity>> owners;
    try { owners.reserve(std::size_t(batch.entitiesToAdd.size())); }
    catch (...) { qDeleteAll(batch.entitiesToAdd); batch.entitiesToAdd.clear(); throw; }
    for (auto* entity : std::as_const(batch.entitiesToAdd)) owners.emplace_back(entity);
    if (!alive) return;
    if (m_actionData->work != work) return;
    if (!result.result) {
        QString reason;
        using Refusal = LC_OffsetCacheTrim::Refusal;
        switch (result.cacheRefusal.value_or(Refusal::InvalidInput)) {
        case Refusal::NoUsableRoots: reason = tr("no usable intersections"); break;
        case Refusal::AmbiguousPick: reason = tr("ambiguous picked interval"); break;
        case Refusal::AmbiguousRoots: case Refusal::TangencyOrOverlap: reason = tr("uncertain, tangent or overlapping intersections"); break;
        case Refusal::LimitExceeded: reason = tr("work or output limit reached"); break;
        case Refusal::Cancelled: reason = tr("cancelled"); break;
        case Refusal::UnsupportedLayout: reason = tr("target is locked, hidden, stale or unsupported"); break;
        case Refusal::UnsupportedCutter: reason = tr("unsupported limiting geometry"); break;
        case Refusal::AllocationFailure: reason = tr("not enough memory"); break;
        default: reason = tr("invalid or unresolved geometry"); break;
        }
        cancelNativeTrim();
        if (currentTrimContext()) commandMessage(tr("Offset cache trim refused: %1; nothing changed").arg(reason));
        return;
    }
    if (!currentNativeTrim(work)) { if (alive && m_actionData->work == work) cancelNativeTrim(); return; }
    std::set<quint32> handles;
    std::set<unsigned long long> lineages;
    for (auto* entity : std::as_const(batch.entitiesToDelete)) {
        if (entity->sourceHandle()) handles.insert(entity->sourceHandle());
        if (entity->rtti() == RS2::EntityInsert || entity->ownerLineage()) lineages.insert(entity->lineage());
    }
    std::map<unsigned long long, int> copies;
    std::map<std::pair<unsigned long long, int>, unsigned long long> copiedLineages;
    const auto copied = [&](unsigned long long original, int number) {
        auto& value = copiedLineages[{original, number}]; if (!value) value = RS_Entity::newLineage(); return value;
    };
    for (auto* entity : std::as_const(batch.entitiesToAdd)) {
        if (!entity->sourceHandle() || !handles.erase(entity->sourceHandle())) entity->clearDwgProvenance(RS_Entity::Identity);
        if (entity->rtti() == RS2::EntityInsert || entity->ownerLineage()) {
            const auto original = entity->lineage(); const auto number = ++copies[original];
            if (!lineages.erase(original)) {
                entity->setLineage(copied(original, number));
                if (entity->ownerLineage()) entity->setOwnerLineage(copied(entity->ownerLineage(), number));
            }
        }
    }
    auto publication = LC_OffsetCurvePublication::prepareCreation(*m_document, *m_viewport, batch.entitiesToDelete,
        batch.entitiesToAdd, {}, batch.entitiesToDelete, work->inputs->roots());
    if (!publication || !alive || !currentNativeTrim(work) || !publication->commit()) {
        if (alive && m_actionData->work == work) { cancelNativeTrim(); if (currentTrimContext()) commandMessage(tr("Trim inputs changed before publication; nothing changed")); }
        return;
    }
    for (auto& owner : owners) owner.release();
    m_actionData->demoted = result.nativeDemotions;
    m_actionData->undoEpoch = work->epoch + 1;
    m_actionData->guard->stop(); m_actionData->work.reset();
    publication->notify();
    if (!alive) return;
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    m_viewport->notifyChanged();
    if (!alive || !currentTrimContext()) return;
    doTriggerCompletion(true);
    if (alive && currentTrimContext()) { drawSnapper(); m_graphicView->redraw(); }
}

void LC_ActionModifyTrim::trigger() {
    // Check before the base opens an undo section or dereferences retained picks.
    if (m_actionData->triggerAdmissionEpoch) return;
    if (!validateCapturedTrimInputs()) return;
    if (hasPendingNativeTrim()) return;
    if (m_trimEntity && m_limitEntity &&
        (m_trimEntity->rtti() == RS2::EntityOffsetCurve || m_limitEntity->rtti() == RS2::EntityOffsetCurve)) {
        const QPointer<LC_ActionModifyTrim> alive(this);
        deletePreview(); deleteInfoCursor(); deleteHighlights(); deleteSnapper();
        if (alive && currentTrimContext()) beginNativeTrim();
        return;
    }
    if (m_trimEntity && m_limitEntity &&
        (m_trimEntity->rtti() == RS2::EntitySpline || (m_both && m_limitEntity->rtti() == RS2::EntitySpline)) &&
        m_trimEntity->rtti() != RS2::EntityOffsetCurve && m_limitEntity->rtti() != RS2::EntityOffsetCurve) {
        commandMessage(tr("Trim refused: normalized spline replacement requires an offset curve partner; nothing changed"));
        return;
    }
    const auto admitted = m_document->undoStateEpoch();
    if (admitted == std::numeric_limits<std::uint64_t>::max()) {
        commandMessage(tr("Trim refused: undo history epoch limit reached; nothing changed"));
        return;
    }
    m_actionData->triggerAdmissionEpoch = admitted;
    const auto clearAdmission = qScopeGuard([this] { m_actionData->triggerAdmissionEpoch.reset(); });
    // Keep the inherited undo transaction, but do not use the preview base's
    // unconditional post-doTrigger drawing after an end-cycle listener runs.
    deletePreview(); deleteInfoCursor(); deleteHighlights(); deleteSnapper();
    if (!validateCapturedTrimInputs()) return;
    if (doCheckMayTrigger()) doTrigger();
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    drawSnapper();
    m_graphicView->redraw();
}

bool LC_ActionModifyTrim::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    if (m_actionData->triggerAdmissionEpoch) {
        if (!currentTrimContext()) { abandonTrimContext(true); return false; }
        const auto admitted = *m_actionData->triggerAdmissionEpoch;
        // LC_UndoSection opens exactly one cycle between public trigger and
        // this callback. Only that single increment belongs to this attempt.
        if (m_actionData->undoEpoch != admitted || m_document->undoStateEpoch() != admitted + 1) {
            commandMessage(tr("Trim refused: undo history changed during the attempt; nothing changed"));
            return false;
        }
        m_actionData->undoEpoch = admitted + 1;
    }
    if (!validateCapturedTrimInputs()) return false;
    m_actionData->demoted = 0;
    const bool nativePair = (m_trimEntity && m_trimEntity->rtti() == RS2::EntityOffsetCurve) ||
        (m_limitEntity && m_limitEntity->rtti() == RS2::EntityOffsetCurve);
    if (isTrimTarget(m_trimEntity, nativePair) && m_limitEntity != nullptr && (!m_both || isTrimTarget(m_limitEntity, nativePair))) {
        if (m_trimEntity->rtti() == RS2::EntityOffsetCurve || m_limitEntity->rtti() == RS2::EntityOffsetCurve) {
            const auto result = RS_Modification::trimStoredCache(*m_document, *m_trimEntity, m_actionData->trimCoord,
                *m_limitEntity, m_actionData->limitCoord, m_both, ctx, storedCacheTrimOptions());
            if (!result.result) {
                QString reason;
                using Refusal = LC_OffsetCacheTrim::Refusal;
                switch (result.cacheRefusal.value_or(Refusal::InvalidInput)) {
                case Refusal::NoUsableRoots: reason = tr("no usable intersections"); break;
                case Refusal::AmbiguousPick: reason = tr("ambiguous picked interval"); break;
                case Refusal::AmbiguousRoots: case Refusal::TangencyOrOverlap: reason = tr("uncertain, tangent or overlapping intersections"); break;
                case Refusal::LimitExceeded: reason = tr("work or output limit reached"); break;
                case Refusal::Cancelled: reason = tr("cancelled"); break;
                case Refusal::UnsupportedLayout: reason = tr("target is locked, hidden, stale or unsupported"); break;
                case Refusal::UnsupportedCutter: reason = tr("unsupported limiting geometry"); break;
                case Refusal::AllocationFailure: reason = tr("not enough memory"); break;
                default: reason = tr("invalid or unresolved geometry"); break;
                }
                commandMessage(tr("Offset cache trim refused: %1; nothing changed").arg(reason));
            } else m_actionData->demoted = result.nativeDemotions;
            return result.result;
        }
        auto* atomic = dynamic_cast<RS_AtomicEntity*>(m_trimEntity);
        if (!atomic) return false;
        const LC_TrimResult trimResult = RS_Modification::trim(m_actionData->trimCoord, atomic, m_actionData->limitCoord,
                                                               m_limitEntity, m_both, ctx);

        if (trimResult.trimmed1 != nullptr) {
            // trim() may swap its inputs; the batch records the actual replacement source.
            const RS_Entity* trimmedSource = ctx.entitiesToDelete.first();
            trimResult.trimmed1->setPen(trimmedSource->getPen(false));
            trimResult.trimmed1->setLayer(trimmedSource->getLayer(false));

            if (m_both) {
                if (trimResult.trimmed2 != nullptr) {
                    trimResult.trimmed2->setPen(m_limitEntity->getPen(false));
                    trimResult.trimmed2->setLayer(m_limitEntity->getLayer(false));
                }
            }
            ctx.dontSetActiveLayerAndPen();
            return trimResult.result;
        }
        return false;
    }
    return false;
}

void LC_ActionModifyTrim::doTriggerCompletion(const bool success) {
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    // endUndoCycle notifies observers before returning here. An observer may
    // have performed an external undo/redo: never restamp it as our own epoch.
    if (m_actionData->undoEpoch != m_document->undoStateEpoch()) {
        validateCapturedTrimInputs();
        return;
    }
    if (success) {
        if (m_actionData->demoted) commandMessage(tr("Trim converted %1 offset curve(s) to ordinary splines").arg(qulonglong(m_actionData->demoted)));
        m_trimEntity = nullptr;
        m_actionData->trimId = 0;
        if (m_both) {
            setLimitEntity(nullptr);
            setStatus(ChooseLimitEntity);
        }
        else {
            setStatus(ChooseTrimEntity);
        }
    }
}

void LC_ActionModifyTrim::previewTrim(RS_Entity* entityToTrimCandidate, RS_Entity* limitingEntity, const RS_Vector& trimCoordinates,
                                      const RS_Vector& limitCoordinates, bool& trimInvalid) {
    entityToTrimCandidate = nativeLimitOwner(entityToTrimCandidate);
    limitingEntity = nativeLimitOwner(limitingEntity);
    if (entityToTrimCandidate && limitingEntity && entityToTrimCandidate != limitingEntity &&
        (entityToTrimCandidate->rtti() == RS2::EntityOffsetCurve || limitingEntity->rtti() == RS2::EntityOffsetCurve)) {
        const QPointer<LC_ActionModifyTrim> alive(this);
        beginNativeTrimWork(entityToTrimCandidate, limitingEntity, trimCoordinates, limitCoordinates, true);
        if (alive) trimInvalid = !hasPendingNativeTrim();
        return;
    }
    if (limitingEntity != nullptr && entityToTrimCandidate != limitingEntity) {
        if (isTrimTarget(entityToTrimCandidate) && (!m_both || isTrimTarget(limitingEntity))) {
            auto* atomicTrimCandidate = dynamic_cast<RS_AtomicEntity*>(entityToTrimCandidate);

            LC_DocumentModificationBatch ctx;
            const LC_TrimResult trimResult = RS_Modification::trim(trimCoordinates, atomicTrimCandidate, limitCoordinates, limitingEntity,
                                                                   m_both, ctx);
            // trim() hands back new entities, and the batch it filled in is a local that frees
            // nothing, so what the preview does not take is released below
            bool previewOwnsTrimmed1 = false;
            bool previewOwnsTrimmed2 = false;
            if (trimResult.result) {
                trimInvalid = false;
                const RS_Entity* trimmedSource = ctx.entitiesToDelete.first();
                highlightHover(trimmedSource);
                if (m_showRefEntitiesOnPreview) {
                    previewRefPoint(trimResult.intersection1);
                    previewOwnsTrimmed1 = previewRefTrimmedEntity(trimResult.trimmed1, trimmedSource);
                    if (trimResult.intersection2.valid) {
                        previewRefPoint(trimResult.intersection2);
                    }
                    if (m_both) {
                        if (trimResult.trimmed2 != nullptr) {
                            previewOwnsTrimmed2 = previewRefTrimmedEntity(trimResult.trimmed2, limitingEntity);
                        }
                    }
                    if (isInfoCursorForModificationEnabled()) {
                        const auto msg = rtti() == RS2::ActionModifyTrim2 ? tr("Trim Two") : tr("Trim");
                        auto builder = msgStart().string(msg).vector(tr("Intersection:"), trimResult.intersection1);
                        if (trimResult.intersection2.valid) {
                            builder.vector(tr("Intersection 2:"), trimResult.intersection2);
                        }
                        builder.toInfoCursorZone2(false);
                    }
                }
            }
            if (!previewOwnsTrimmed1) {
                delete trimResult.trimmed1;
            }
            if (!previewOwnsTrimmed2) {
                delete trimResult.trimmed2;
            }
        }
    }
}

void LC_ActionModifyTrim::onMouseMoveEvent(const int status, const LC_MouseEvent* e) {
    if (hasPendingNativeTrim()) {
        if (!m_actionData->work->preview) return;
        cancelNativeTrim();
    }
    if (!validateCapturedTrimInputs()) return;
    const QPointer<LC_ActionModifyTrim> alive(this);
    const RS_Vector mouse = e->graphPoint;
    bool trimInvalid = true;
    switch (status) {
        case ChooseLimitEntity: {
            RS_Entity* se = catchLimitEntity(e);
            if (se != nullptr) {
                prepareEntityDescription(se, RS2::EntityDescriptionLevel::DescriptionCatched);
            }
            if (m_trimEntity != nullptr && se != nullptr) {
                previewTrim(m_trimEntity, se, m_actionData->trimCoord, mouse, trimInvalid);
                if (!alive) return;
                if (trimInvalid) {
                    highlightSelected(m_trimEntity);
                }
            }
            else if (se != nullptr) {
                highlightHover(se);
            }

            break;
        }
        case ChooseTrimEntity: {
            RS_Entity* entityToTrimCandidate = catchAndDescribe(e, RS2::ResolveNone);
            previewTrim(entityToTrimCandidate, m_limitEntity, mouse, m_actionData->limitCoord, trimInvalid);
            if (!alive) return;
            if (trimInvalid) {
                highlightSelected(m_limitEntity);
            }
            break;
        }
        default:
            break;
    }
}

void LC_ActionModifyTrim::onMouseLeftButtonRelease(const int status, const LC_MouseEvent* e) {
    if (hasPendingNativeTrim()) {
        if (!m_actionData->work->preview) return;
        cancelNativeTrim();
    }
    if (!validateCapturedTrimInputs()) return;
    const RS_Vector mouse = e->graphPoint;
    switch (status) {
        case ChooseLimitEntity: {
            RS_Entity* se = catchLimitEntity(e);
            if (se != nullptr) {
                setLimitEntity(se);
                m_actionData->limitCoord = mouse;
                if (m_trimEntity != nullptr) {
                    trigger();
                }
                else {
                    setStatus(ChooseTrimEntity);
                }
            }
            break;
        }
        case ChooseTrimEntity: {
            RS_Entity* se = nativeLimitOwner(catchEntityByEvent(e, RS2::ResolveNone));
            if (isTrimTarget(se, m_limitEntity && m_limitEntity->rtti() == RS2::EntityOffsetCurve) && se != m_limitEntity) {
                m_actionData->trimCoord = mouse;
                m_trimEntity = se;
                m_actionData->trimId = se->getId();
                trigger();
            }
            break;
        }
        default:
            break;
    }
}

void LC_ActionModifyTrim::onMouseRightButtonRelease(const int status, [[maybe_unused]] const LC_MouseEvent* e) {
    cancelNativeTrim();
    if (!currentTrimContext()) { abandonTrimContext(true); return; }
    deletePreview();
    initPrevious(status);
}

void LC_ActionModifyTrim::updateActionPrompt() {
    switch (getStatus()) {
        case ChooseLimitEntity:
            if (m_both) {
                updatePromptTRCancel(tr("Select first trim entity"));
            }
            else {
                updatePromptTRBack(tr("Select limiting entity"));
            }
            break;
        case ChooseTrimEntity:
            if (m_both) {
                updatePromptTRCancel(tr("Select second trim entity"));
            }
            else {
                updatePromptTRBack(tr("Select entity to trim"));
            }
            break;
        default:
            updatePrompt();
            break;
    }
}

RS2::CursorType LC_ActionModifyTrim::doGetMouseCursor([[maybe_unused]] int status) {
    return RS2::SelectCursor;
}

LC_StoredCacheTrimOptions LC_ActionModifyTrim::storedCacheTrimOptions() const { return {}; }

bool LC_ActionModifyTrim::hasNativeTrimPartner(const RS_Entity* const pick) const {
    // Enable a pending plain-cache first pick only in a native-capable drawing.
    // Final dispatch still REQUIRES a native operand; ordinary-only Trim retains
    // its existing atomic contract, including rejecting spline display children.
    // Only a spline pick depends on the answer, so no other pick pays for a pass over the drawing.
    if (!pick || pick->rtti() != RS2::EntitySpline || !currentTrimContext()) return false;
    for (const auto* entity : *m_document) if (entity && entity->getParent() == m_document &&
        entity->rtti() == RS2::EntityOffsetCurve && !entity->isDeleted() && entity->isVisible()) return true;
    return false;
}

/**
 * @return whether the preview took the trimmed entity; if not, it is the caller's to release
 */
bool LC_ActionModifyTrim::previewRefTrimmedEntity(RS_Entity* trimmed, const RS_Entity* original) const {
    const int rtti = trimmed->rtti();
    switch (rtti) {
        case RS2::EntityLine: {
            RS_Vector start = original->getStartpoint();
            const RS_Vector startTrimmed = trimmed->getStartpoint();
            RS_Vector end = original->getEndpoint();
            const RS_Vector endTrimmed = trimmed->getEndpoint();
            const bool sameStart = start == startTrimmed;
            const bool sameEnd = end == endTrimmed;

            if (!sameStart) {
                end = startTrimmed;
            }
            if (!sameEnd) {
                start = endTrimmed;
            }
            previewRefLine(start, end);
            break;
        }
        case RS2::EntityArc: {
            auto* arc = static_cast<RS_Arc*>(trimmed);
            if (arc == nullptr) {
                break;
            }
            RS_ArcData data = arc->getData();
            data.reversed = !data.reversed;
            previewRefArc(data);
            break;
        }
        case RS2::EntityCircle: {
            // that's really strange case - not trimmed circle???
            //            auto* circle = dynamic_cast<RS_Circle*>(trimmed);
            //            previewRefCircle(circle->getCenter(), circle->getRadius());
            break;
        }
        case RS2::EntityEllipse: {
            const auto* ellipse = static_cast<RS_Ellipse*>(trimmed);
            if (ellipse == nullptr) {
                break;
            }
            auto data = ellipse->getData();
            data.reversed = !data.reversed;
            previewRefEllipse(data);
            break;
        }
        case RS2::EntityParabola:{
          // Parabola has no reversed-direction toggle; just preview the
          // resulting (already-trimmed) entity.
          previewEntity(trimmed);
          return true;
        }
        default: {
            previewEntity(trimmed);
            RS_DEBUG->print("RS_ActionModifyTrim::unhandled trimmed entity type");
            return true;
        }
    }
    return false;
}
