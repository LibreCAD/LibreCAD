/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "lc_offsetcurve_properties_fixture.h"

namespace {
LC_OffsetCurvePropertyQueue::DefinitionEdit distanceDefinition(double distance) {
    return [distance](const LC_OffsetCurve& curve) -> std::optional<LC_EllipseOffsetDefinition> {
        auto definition = curve.definition();
        definition.distance = distance;
        return definition;
    };
}
}

TEST_CASE("R03 native sheet refuses a peer changed by the actual pending cancellation signal",
          "[gui][properties][offsetcurve][r03-final-closure]") {
    const bool mutate = GENERATE(true, false);
    CAPTURE(mutate);
    Fixture f;
    auto* first = addArc(f.graphic);
    auto* cancelled = addArc(f.graphic, {4, 0});
    f.show({first, cancelled});
    Snapshot beforeFirst(*first), beforeCancelled(*cancelled);
    auto* queue = f.queue();
    queue->apply(queue->epoch(), {first, cancelled},
        [](LC_OffsetCurve& candidate, const LC_OffsetRunLimits& limits) {
            return candidate.setDistance(.5, limits); // Genuine producer + actual C once per target.
        });
    REQUIRE(queue->lastAttempts().size() == 2);
    for (const auto& attempt : queue->lastAttempts()) {
        REQUIRE(attempt.editInvoked); ranOnce(attempt.result);
    }
    REQUIRE(queue->pendingCount() == 2);
    REQUIRE(first->getUserDefVar("R03_SHEET_FINAL_METADATA").isEmpty());
    cancelled->setUserDefVar("R03_SHEET_CANCEL_TRIGGER", "earlier refusal");
    unsigned fired = 0;
    std::size_t pendingAtMutation = 0;
    const auto connection = QObject::connect(queue, &LC_OffsetCurvePropertyQueue::pendingCancelled,
        queue, [&] {
            if (++fired != 1) return;
            pendingAtMutation = queue->pendingCount();
            if (mutate) first->setUserDefVar("R03_SHEET_FINAL_METADATA", "external final change");
        }, Qt::DirectConnection);
    f.graphic.setModified(false);
    waitForCommit(); // Actual queue timer, observed matches, signal and prepared publication.
    QObject::disconnect(connection);
    REQUIRE(fired >= 1);
    REQUIRE(pendingAtMutation == 1);
    CHECK(queue->pendingCount() == 0);
    beforeFirst.check(*first); beforeCancelled.check(*cancelled);
    CHECK_FALSE(cancelled->isDeleted());
    CHECK(cancelled->getUserDefVar("R03_SHEET_CANCEL_TRIGGER") == "earlier refusal");
    if (mutate) {
        CHECK_FALSE(first->isDeleted());
        CHECK(first->getUserDefVar("R03_SHEET_FINAL_METADATA") == "external final change");
        const auto current = live(f.graphic);
        REQUIRE(current.size() == 2);
        CHECK(std::find(current.begin(), current.end(), first) != current.end());
        CHECK(f.graphic.countUndoCycles() == 0); CHECK_FALSE(f.graphic.isModified());
        bool undo = true, redo = true; f.graphic.collectUndoState(undo, redo);
        CHECK_FALSE(undo); CHECK_FALSE(redo);
    } else {
        CHECK(first->isDeleted());
        const auto current = live(f.graphic);
        REQUIRE(current.size() == 2);
        auto* replacement = current[0] == cancelled ? current[1] : current[0];
        CHECK(replacement->definition().distance == .5);
        CHECK(f.graphic.countUndoCycles() == 1);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(first->isDeleted());
        REQUIRE(f.graphic.redo()); CHECK(first->isDeleted());
    }
}

TEST_CASE("R03 queue cancel inside successful source getters retains executing snapshots and retires old work",
          "[gui][properties][offsetcurve][r03-final-closure][r03-queue-reentry]") {
    class CancelReadLine final : public RS_Line {
    public:
        explicit CancelReadLine(LC_OffsetCurve& root)
            : RS_Line(&root, root.getStartpoint(), root.getEndpoint()) {}
        RS_Vector getStartpoint() const override {
            const auto point = RS_Line::getStartpoint();
            if (onRead) {
                auto callback = std::move(onRead);
                callback();
                ++returned;
            }
            return point; // The real getter succeeds with exactly the same stored coordinates.
        }
        mutable std::function<void()> onRead;
        mutable unsigned returned = 0;
    };
    const unsigned route = GENERATE(0u, 1u, 2u); // value, repeated apply, actual timed commit.
    const bool cancel = GENERATE(true, false);
    CAPTURE(route, cancel);
    Fixture f;
    auto* source = addArc(f.graphic);
    auto* line = new CancelReadLine(*source);
    source->clear(); source->addEntity(line);
    REQUIRE(source->hasEditableDefinition());
    f.graphic.select(QList<RS_Entity*>{source});
    Snapshot before(*source);
    const auto raw = line->getData();
    // A real production queue without painted property rows prevents unrelated
    // GUI getters from consuming the armed callback before the chosen route.
    LC_OffsetCurvePropertyQueue queue(nullptr, &f.context);
    queue.setContext(&f.graphic, &f.view);
    queue.apply(queue.epoch(), {source},
        [](LC_OffsetCurve& candidate, const LC_OffsetRunLimits& limits) {
            return candidate.setDistance(.5, limits);
        });
    REQUIRE(queue.lastAttempts().size() == 1);
    REQUIRE(queue.lastAttempts().front().editInvoked);
    ranOnce(queue.lastAttempts().front().result);
    REQUIRE(queue.pendingCount() == 1);
    const auto epoch = queue.epoch();
    unsigned fired = 0, secondEdits = 0;
    std::size_t pendingAtCallback = 0;
    line->onRead = [&] {
        ++fired;
        pendingAtCallback = queue.pendingCount();
        if (cancel) queue.cancel(); // Actual map destruction from inside SourceSnapshot::matches.
    };
    f.graphic.setModified(false);
    if (route == 0) {
        const auto* value = queue.value(epoch, source);
        if (cancel) CHECK(value == nullptr);
        else { REQUIRE(value); CHECK(value != source); CHECK(value->definition().distance == .5); }
    } else if (route == 1) {
        queue.apply(epoch, {source}, [&](LC_OffsetCurve& candidate, const LC_OffsetRunLimits& limits) {
            ++secondEdits;
            return candidate.setDistance(.75, limits);
        });
        CHECK(secondEdits == (cancel ? 0u : 1u));
    }
    waitForCommit(); // For route 2 this is the first possible observed read after arming.
    REQUIRE(fired == 1);
    REQUIRE(line->returned == 1);
    REQUIRE(pendingAtCallback == 1);
    CHECK(line->getData().startpoint == raw.startpoint);
    CHECK(line->getData().endpoint == raw.endpoint);
    before.check(*source);
    CHECK(queue.pendingCount() == 0);
    if (cancel) {
        CHECK(queue.epoch() != epoch);
        CHECK_FALSE(source->isDeleted());
        const auto current = live(f.graphic);
        REQUIRE(current.size() == 1); CHECK(current.front() == source);
        CHECK(f.graphic.countUndoCycles() == 0); CHECK_FALSE(f.graphic.isModified());
        bool undo = true, redo = true; f.graphic.collectUndoState(undo, redo);
        CHECK_FALSE(undo); CHECK_FALSE(redo);
    } else {
        CHECK(source->isDeleted());
        const auto current = live(f.graphic);
        REQUIRE(current.size() == 1); CHECK(current.front() != source);
        CHECK(current.front()->definition().distance == (route == 1 ? .75 : .5));
        CHECK(f.graphic.countUndoCycles() == 1);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted());
        CHECK_FALSE(f.graphic.undo());
        REQUIRE(f.graphic.redo()); CHECK(source->isDeleted());
    }
}

TEST_CASE("Native asynchronous property preparation keeps the Qt heartbeat live before one atomic commit",
          "[gui][properties][offsetcurve][async-properties][heartbeat]") {
    Fixture f;
    auto* first = addArc(f.graphic);
    auto* second = addArc(f.graphic, {4, 0});
    const Snapshot beforeFirst(*first), beforeSecond(*second);
    f.show({first, second});
    auto* queue = f.queue();
    QTimer heartbeat;
    std::vector<bool> transitions;
    unsigned beats = 0, workerBeats = 0;
    bool mutatedWhileBusy = false;
    QObject::connect(queue, &LC_OffsetCurvePropertyQueue::preparationChanged, &heartbeat,
        [&](bool busy) { transitions.push_back(busy); });
    QObject::connect(&heartbeat, &QTimer::timeout, &heartbeat, [&] {
        if (!queue->isPreparing()) return;
        ++beats;
        for (const auto& attempt : queue->lastAttempts())
            if (attempt.workerReservation) { ++workerBeats; break; }
        mutatedWhileBusy |= first->isDeleted() || second->isDeleted() ||
            first->definition().distance != .25 || second->definition().distance != .25 ||
            queue->pendingCount() != 0 || f.graphic.countUndoCycles() != 0;
    });
    heartbeat.start(1);
    auto* distance = static_cast<LC_PropertyDouble*>(f.property("distance"));
    REQUIRE(distance->setValue(.5, PropertyChangeReasonEdit));
    REQUIRE(queue->isPreparing());
    CHECK_FALSE(distance->isEditableByUser());
    CHECK_FALSE(f.property("linewidth")->isEditableByUser());
    CHECK(queue->pendingCount() == 0);
    waitForPreparation(queue);
    heartbeat.stop();
    CHECK(beats > 0);
    CHECK(workerBeats > 0);
    CHECK_FALSE(mutatedWhileBusy);
    REQUIRE(transitions.size() == 2);
    CHECK(transitions.front());
    CHECK_FALSE(transitions.back());
    REQUIRE(queue->lastAttempts().size() == 2);
    for (const auto& attempt : queue->lastAttempts()) {
        CHECK(attempt.editInvoked);
        CHECK(attempt.contextRefusal.isEmpty());
        REQUIRE(attempt.workerReservation);
        CHECK(attempt.exactWorkerWorkKnown);
        ranOnce(attempt.result);
    }
    REQUIRE(queue->pendingCount() == 2);
    CHECK(f.graphic.countUndoCycles() == 0);
    beforeFirst.check(*first); beforeSecond.check(*second);
    CHECK(f.property("distance")->isEditableByUser());
    CHECK(f.property("linewidth")->isEditableByUser());
    waitForCommit(queue);
    REQUIRE(live(f.graphic).size() == 2);
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == .5);
    CHECK(f.graphic.countUndoCycles() == 1);
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
    CHECK_FALSE(f.graphic.undo());
    REQUIRE(f.graphic.redo());
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == .5);
}

TEST_CASE("Native busy preparation refuses further geometry and attribute admission without mutation",
          "[gui][properties][offsetcurve][async-properties]") {
    Fixture f;
    auto* source = addArc(f.graphic);
    const Snapshot before(*source);
    f.show({source});
    auto* queue = f.queue();
    auto* distance = static_cast<LC_PropertyDouble*>(f.property("distance"));
    auto* side = static_cast<LC_PropertyBool*>(f.property("towardCentre"));
    auto* width = static_cast<LC_PropertyLineWidth*>(f.property("linewidth"));
    REQUIRE(distance->setValue(.5, PropertyChangeReasonEdit));
    waitForWorker(queue);
    const auto epoch = queue->epoch();
    unsigned geometryEdits = 0, attributeEdits = 0;
    queue->applyDefinition(epoch, {source}, [&](const LC_OffsetCurve& curve)
        -> std::optional<LC_EllipseOffsetDefinition> {
        ++geometryEdits;
        return curve.definition();
    });
    queue->apply(epoch, {source}, [&](LC_OffsetCurve&, const LC_OffsetRunLimits&) {
        ++attributeEdits;
        return LC_OffsetCurveEditResult{};
    });
    CHECK_FALSE(distance->setValue(.75, PropertyChangeReasonEdit));
    CHECK_FALSE(side->setValue(true, PropertyChangeReasonEdit));
    CHECK_FALSE(width->setValue(RS2::Width07, PropertyChangeReasonEdit));
    CHECK_FALSE(distance->isEditableByUser());
    CHECK_FALSE(side->isEditableByUser());
    CHECK_FALSE(width->isEditableByUser());
    CHECK(geometryEdits == 0);
    CHECK(attributeEdits == 0);
    CHECK(queue->epoch() == epoch);
    REQUIRE(queue->lastAttempts().size() == 1);
    CHECK(queue->pendingCount() == 0);
    CHECK(f.graphic.countUndoCycles() == 0);
    before.check(*source);
    waitForPreparation(queue);
    ranOnce(queue->lastAttempts().front().result);
    const auto* candidate = queue->value(queue->epoch(), source);
    REQUIRE(candidate);
    CHECK(candidate->definition().distance == .5);
    CHECK_FALSE(candidate->definition().towardCentre);
    CHECK(candidate->getPen(false) == before.pen);
    REQUIRE(width->setValue(RS2::Width07, PropertyChangeReasonEdit));
    REQUIRE(queue->lastAttempts().size() == 1);
    CHECK(queue->lastAttempts().front().result.engineRuns == 0);
    CHECK_FALSE(queue->lastAttempts().front().workerReservation);
    waitForCommit(queue);
    REQUIRE(live(f.graphic).size() == 1);
    CHECK(live(f.graphic).front()->definition().distance == .5);
    CHECK_FALSE(live(f.graphic).front()->definition().towardCentre);
    CHECK(live(f.graphic).front()->getPen(false).getWidth() == RS2::Width07);
    CHECK(f.graphic.countUndoCycles() == 1);
}

TEST_CASE("Native asynchronous peer refusal preserves each earlier accepted candidate in one undo batch",
          "[gui][properties][offsetcurve][async-properties]") {
    Fixture f;
    auto* changed = addArc(f.graphic);
    auto* refused = addArc(f.graphic, {4, 0});
    const Snapshot beforeChanged(*changed), beforeRefused(*refused);
    const bool refusedFirst = GENERATE(false, true);
    f.show(refusedFirst ? QList<RS_Entity*>{refused, changed} : QList<RS_Entity*>{changed, refused});
    f.editNumber("distance", "0.5");
    REQUIRE(f.queue()->pendingCount() == 2);
    auto* width = static_cast<LC_PropertyLineWidth*>(f.property("linewidth"));
    REQUIRE(width->setValue(RS2::Width07, PropertyChangeReasonEdit));
    auto* queue = f.queue();
    queue->applyDefinition(queue->epoch(), refusedFirst ? QList<RS_Entity*>{refused, changed} :
        QList<RS_Entity*>{changed, refused}, [](const LC_OffsetCurve& curve)
        -> std::optional<LC_EllipseOffsetDefinition> {
        auto definition = curve.definition();
        definition.distance = definition.basis.center.x == 0 ? .75 : -1;
        return definition;
    });
    REQUIRE(queue->isPreparing());
    CHECK(queue->pendingCount() == 2);
    CHECK(f.graphic.countUndoCycles() == 0);
    waitForPreparation(queue);
    REQUIRE(queue->lastAttempts().size() == 2);
    for (const auto& attempt : queue->lastAttempts()) {
        CHECK(attempt.editInvoked);
        if (attempt.original == refused) {
            CHECK(attempt.result.refusal == LC_OffsetCurveRefusal::InvalidInput);
            CHECK(attempt.result.engineRuns == 0);
            CHECK_FALSE(attempt.result.engineStatus);
            CHECK_FALSE(attempt.result.checkReason);
            CHECK_FALSE(attempt.workerReservation);
            CHECK_FALSE(attempt.exactWorkerWorkKnown);
        } else {
            ranOnce(attempt.result);
            REQUIRE(attempt.workerReservation);
            CHECK(attempt.exactWorkerWorkKnown);
        }
    }
    REQUIRE(queue->pendingCount() == 2);
    const auto* changedCandidate = queue->value(queue->epoch(), changed);
    const auto* refusedCandidate = queue->value(queue->epoch(), refused);
    REQUIRE(changedCandidate);
    REQUIRE(refusedCandidate);
    CHECK(changedCandidate->definition().distance == .75);
    CHECK(refusedCandidate->definition().distance == .5);
    beforeChanged.check(*changed); beforeRefused.check(*refused);
    CHECK(f.graphic.countUndoCycles() == 0);
    waitForCommit(queue);
    REQUIRE(live(f.graphic).size() == 2);
    for (auto* curve : live(f.graphic)) {
        CHECK(curve->definition().distance == (curve->definition().basis.center.x == 0 ? .75 : .5));
        CHECK(curve->getPen(false).getWidth() == RS2::Width07);
    }
    CHECK(f.graphic.countUndoCycles() == 1);
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(changed->isDeleted()); CHECK_FALSE(refused->isDeleted());
    CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("Native async cancellation retains real receipts and recovers after selection view document or undo changes",
          "[gui][properties][offsetcurve][async-properties][lifetime]") {
    const unsigned change = GENERATE(0u, 1u, 2u, 3u, 4u, 5u, 6u);
    CAPTURE(change);
    Fixture f;
    if (change == 6) f.graphic.setAnglesBase(M_PI);
    auto* first = addArc(f.graphic);
    auto* second = addArc(f.graphic, {4, 0});
    f.show({first, second});
    f.editNumber("distance", "0.4");
    waitForCommit(f.queue());
    REQUIRE(live(f.graphic).size() == 2);
    first = live(f.graphic)[0]; second = live(f.graphic)[1];
    const Snapshot beforeFirst(*first), beforeSecond(*second);
    Graphic otherDocument;
    otherDocument.initForNewDocument();
    lc::test::TestGraphicView otherView;
    otherView.setDocument(change == 3 ? &otherDocument : &f.graphic);
    const bool oldCounterClockwise = f.view.getViewPort()->areAnglesCounterClockwise();
    auto* queue = f.queue();
    queue->applyDefinition(queue->epoch(), {first, second}, distanceDefinition(.5));
    waitForWorker(queue, 1);
    REQUIRE(queue->lastAttempts().size() == 2);
    ranOnce(queue->lastAttempts()[0].result);
    REQUIRE(queue->lastAttempts()[0].exactWorkerWorkKnown);
    CHECK(queue->pendingCount() == 0);
    const auto firstResult = queue->lastAttempts()[0].result;
    const auto undoEpoch = f.graphic.undoStateEpoch();
    if (change == 0) { f.graphic.unselect(second); f.sheet->refill(); }
    if (change == 1) f.view.getViewPort()->createUCS({2, 3}, .4);
    if (change == 2 || change == 3) {
        f.context.setDocumentAndView(change == 3 ? &otherDocument : &f.graphic, &otherView);
        f.sheet->setGraphicView(&otherView);
    }
    if (change == 4) REQUIRE(f.graphic.undo());
    if (change == 5) f.sheet->setGraphicView(nullptr);
    if (change == 6) {
        auto* viewport = f.view.getViewPort();
        const double zeroAngle = viewport->toWorldAngle(viewport->toAbsUCSAngle(0));
        const double nonzeroAngle = viewport->toWorldAngle(viewport->toAbsUCSAngle(.25));
        CHECK(viewport->getAnglesBaseAngle() == M_PI);
        f.graphic.setAnglesCounterClockwise(!oldCounterClockwise);
        CHECK(viewport->areAnglesCounterClockwise() != oldCounterClockwise);
        CHECK(viewport->toWorldAngle(viewport->toAbsUCSAngle(0)) == zeroAngle);
        CHECK(viewport->toWorldAngle(viewport->toAbsUCSAngle(.25)) != nonzeroAngle);
    }
    waitForPreparation(queue);
    REQUIRE(queue->lastAttempts().size() == 2);
    const auto completed = queue->lastAttempts()[0];
    CHECK_FALSE(completed.contextRefusal.isEmpty());
    ranOnce(completed.result);
    CHECK(completed.result.engineRuns == firstResult.engineRuns);
    CHECK(completed.result.checkWork.cacheSpans == firstResult.checkWork.cacheSpans);
    CHECK(completed.exactWorkerWorkKnown);
    REQUIRE(completed.workerReservation);
    const auto interrupted = queue->lastAttempts()[1];
    CHECK_FALSE(interrupted.contextRefusal.isEmpty());
    REQUIRE(interrupted.workerReservation);
    if (!interrupted.exactWorkerWorkKnown) {
        CHECK_FALSE(interrupted.result);
        CHECK_FALSE(interrupted.result.changed);
        CHECK(interrupted.result.engineRuns == 0);
        CHECK_FALSE(interrupted.result.engineStatus);
        CHECK_FALSE(interrupted.result.checkReason);
    }
    CHECK(queue->pendingCount() == 0);
    beforeFirst.check(*first, change != 4); beforeSecond.check(*second, change != 4);
    if (change == 4) {
        CHECK(f.graphic.undoStateEpoch() != undoEpoch);
        CHECK(f.graphic.countUndoCycles() == 0);
    } else {
        CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
        CHECK(f.graphic.countUndoCycles() == 1);
    }
    waitForCommit(queue);
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == (change == 4 ? .25 : .4));
    if (change == 4) REQUIRE(f.graphic.redo());
    if (change == 6) f.graphic.setAnglesCounterClockwise(oldCounterClockwise);
    f.context.setDocumentAndView(&f.graphic, &f.view);
    f.show({first, second});
    f.editNumber("distance", "0.75");
    waitForCommit(queue);
    REQUIRE(live(f.graphic).size() == 2);
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == .75);
    CHECK(f.graphic.countUndoCycles() == 2);
    REQUIRE(f.graphic.undo());
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == .4);
}

TEST_CASE("Native Escape shortcut and rejection API discard active and prior pending edits then recover",
          "[gui][properties][offsetcurve][async-properties][escape]") {
    const bool shortcutRoute = GENERATE(false, true);
    Fixture f;
    auto* first = addArc(f.graphic);
    auto* second = addArc(f.graphic, {4, 0});
    const Snapshot beforeFirst(*first), beforeSecond(*second);
    f.show({first, second});
    auto* queue = f.queue();
    QShortcut* escape = nullptr;
    for (auto* shortcut : f.sheet->findChildren<QShortcut*>())
        if (shortcut->key() == QKeySequence(Qt::Key_Escape)) {
            REQUIRE(escape == nullptr);
            escape = shortcut;
        }
    REQUIRE(escape);
    CHECK(escape->context() == Qt::WidgetWithChildrenShortcut);
    CHECK_FALSE(escape->isEnabled());
    f.editNumber("distance", "0.5");
    REQUIRE(queue->pendingCount() == 2);
    CHECK_FALSE(escape->isEnabled());
    queue->applyDefinition(queue->epoch(), {first, second}, distanceDefinition(.75));
    waitForWorker(queue, 1);
    REQUIRE(queue->lastAttempts()[0].exactWorkerWorkKnown);
    const auto receipt = queue->lastAttempts()[0].result;
    const auto reservation = queue->lastAttempts()[1].workerReservation;
    REQUIRE(reservation);
    REQUIRE(escape->isEnabled());
    CHECK(queue->pendingCount() == 2);
    CHECK(f.graphic.countUndoCycles() == 0);
    unsigned cancelled = 0, idle = 0;
    QObject receiver;
    QObject::connect(queue, &LC_OffsetCurvePropertyQueue::pendingCancelled, &receiver,
        [&] { ++cancelled; }, Qt::DirectConnection);
    QObject::connect(queue, &LC_OffsetCurvePropertyQueue::preparationChanged, &receiver,
        [&](bool busy) { if (!busy) ++idle; }, Qt::DirectConnection);
    if (shortcutRoute) {
        // Deliver Qt's registered Escape shortcut event through the real widget wiring.
        QShortcutEvent event(escape->key(), escape->id());
        QApplication::sendEvent(escape, &event);
    } else queue->rejectPreparation();
    REQUIRE_FALSE(queue->isPreparing());
    CHECK_FALSE(escape->isEnabled());
    CHECK(cancelled == 1);
    CHECK(idle == 1);
    CHECK(queue->pendingCount() == 0);
    REQUIRE(queue->lastAttempts().size() == 2);
    ranOnce(queue->lastAttempts()[0].result);
    CHECK(queue->lastAttempts()[0].result.checkWork.cacheSpans == receipt.checkWork.cacheSpans);
    CHECK(queue->lastAttempts()[0].exactWorkerWorkKnown);
    CHECK_FALSE(queue->lastAttempts()[0].contextRefusal.isEmpty());
    const auto interrupted = queue->lastAttempts()[1];
    REQUIRE(interrupted.workerReservation);
    CHECK(interrupted.workerReservation->maxSamples == reservation->maxSamples);
    CHECK_FALSE(interrupted.exactWorkerWorkKnown);
    CHECK_FALSE(interrupted.result);
    CHECK_FALSE(interrupted.result.changed);
    CHECK(interrupted.result.engineRuns == 0);
    CHECK_FALSE(interrupted.result.engineStatus);
    CHECK_FALSE(interrupted.result.checkReason);
    CHECK_FALSE(interrupted.contextRefusal.isEmpty());
    waitForCommit(queue); // Includes the existing queued cancellation refill.
    CHECK(queue->pendingCount() == 0);
    CHECK(f.graphic.countUndoCycles() == 0);
    beforeFirst.check(*first); beforeSecond.check(*second);
    CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
    f.editNumber("distance", "0.6");
    REQUIRE(queue->lastAttempts().size() == 2);
    for (const auto& attempt : queue->lastAttempts()) ranOnce(attempt.result);
    waitForCommit(queue);
    CHECK(f.graphic.countUndoCycles() == 1);
    for (auto* curve : live(f.graphic)) CHECK(curve->definition().distance == .6);
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
    CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("Native worker candidates reject undo changes after preparation before delayed publication",
          "[gui][properties][offsetcurve][async-properties][undo-seal]") {
    const unsigned change = GENERATE(0u, 1u, 2u);
    CAPTURE(change);
    Fixture f;
    auto* history = addArc(f.graphic, {4, 0});
    f.show({history});
    f.editNumber("distance", "0.4");
    waitForCommit(f.queue());
    if (change == 2) REQUIRE(f.graphic.undo());
    auto* source = addArc(f.graphic);
    const Snapshot before(*source);
    for (auto* previous : live(f.graphic))
        if (previous != source) f.graphic.unselect(previous);
    f.show({source});
    f.editNumber("distance", "0.5");
    REQUIRE_FALSE(f.queue()->isPreparing());
    REQUIRE(f.queue()->pendingCount() == 1);
    REQUIRE(f.queue()->lastAttempts().size() == 1);
    ranOnce(f.queue()->lastAttempts().front().result);
    const auto epoch = f.graphic.undoStateEpoch();
    if (change == 0) { f.graphic.startUndoCycle(); f.graphic.endUndoCycle(); }
    if (change == 1) REQUIRE(f.graphic.undo());
    if (change == 2) REQUIRE(f.graphic.redo());
    REQUIRE(f.graphic.undoStateEpoch() != epoch);
    const auto undoCycles = f.graphic.countUndoCycles();
    before.check(*source);
    CHECK_FALSE(source->isDeleted());
    waitForCommit(f.queue());
    CHECK(f.queue()->pendingCount() == 0);
    CHECK(f.graphic.countUndoCycles() == undoCycles);
    CHECK_FALSE(source->isDeleted());
    before.check(*source);
    for (auto* previous : live(f.graphic))
        if (previous != source) f.graphic.unselect(previous);
    f.show({source});
    f.editNumber("distance", "0.75");
    waitForCommit(f.queue());
    CHECK(f.graphic.countUndoCycles() == undoCycles + 1);
    CHECK(source->isDeleted());
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(source->isDeleted());
    // Undo rebuilds the display tessellation, not the native spline or definition.
    CHECK(RS_Spline::geometryFingerprint(source->getData()) == before.fingerprint);
    CHECK(source->getId() == before.id);
    CHECK(source->getLayer() == before.layer);
    CHECK(source->getPen(false) == before.pen);
    CHECK(source->isDefined() == before.defined);
    CHECK(source->isConsistent() == before.consistent);
    const auto restored = source->definition();
    CHECK(restored.distance == before.definition.distance);
    CHECK(restored.towardCentre == before.definition.towardCentre);
    CHECK(restored.cacheReversed == before.definition.cacheReversed);
    CHECK(restored.relTolerance == before.definition.relTolerance);
    CHECK(restored.basis.center == before.definition.basis.center);
    CHECK(restored.basis.majorP == before.definition.basis.majorP);
    CHECK(restored.basis.ratio == before.definition.basis.ratio);
    CHECK(restored.basis.angle1 == before.definition.basis.angle1);
    CHECK(restored.basis.angle2 == before.definition.basis.angle2);
    CHECK(restored.basis.reversed == before.definition.basis.reversed);
}

TEST_CASE("Native worker completion endpoint getters can reject or destroy the sheet without losing actual receipts",
          "[gui][properties][offsetcurve][async-properties][completion-reentry][lifetime]") {
    class CompletionReadLine final : public RS_Line {
    public:
        explicit CompletionReadLine(LC_OffsetCurve& root)
            : RS_Line(&root, root.getStartpoint(), root.getEndpoint()) {}
        RS_Vector getEndpoint() const override {
            const auto point = RS_Line::getEndpoint();
            if (onRead) {
                auto callback = std::move(onRead);
                callback();
                ++returned;
            }
            return point;
        }
        mutable std::function<void()> onRead;
        mutable unsigned returned = 0;
    };
    const bool destroySheet = GENERATE(false, true);
    const bool priorAttribute = GENERATE(false, true);
    CAPTURE(destroySheet, priorAttribute);
    Fixture f;
    auto* source = addArc(f.graphic);
    auto* line = new CompletionReadLine(*source);
    source->clear(); source->addEntity(line);
    REQUIRE(source->hasEditableDefinition());
    const Snapshot before(*source);
    const auto raw = line->getData();
    f.show({source});
    // Keep painted getters from consuming the hook before completion's currentRow seal.
    f.sheet->setUpdatesEnabled(false);
    const QPointer<LC_PropertySheetWidget> sheet(f.sheet.get());
    const QPointer<LC_OffsetCurvePropertyQueue> queue(f.queue());
    if (priorAttribute) {
        auto* width = static_cast<LC_PropertyLineWidth*>(f.property("linewidth"));
        REQUIRE(width->setValue(RS2::Width07, PropertyChangeReasonEdit));
        REQUIRE(queue->pendingCount() == 1);
        const auto* candidate = queue->value(queue->epoch(), source);
        REQUIRE(candidate);
        CHECK(candidate->getPen(false).getWidth() == RS2::Width07);
        CHECK_FALSE(source->getPen(false).getWidth() == RS2::Width07);
        CHECK(queue->lastAttempts().front().result.engineRuns == 0);
    }
    const auto flags = source->getFlags();
    const auto undoEpoch = f.graphic.undoStateEpoch();
    f.graphic.setModified(false);
    queue->applyDefinition(queue->epoch(), {source}, distanceDefinition(.5));
    waitForWorker(queue.data());
    REQUIRE(queue->lastAttempts().size() == 1);
    CHECK_FALSE(queue->lastAttempts().front().exactWorkerWorkKnown);
    CHECK(queue->lastAttempts().front().result.engineRuns == 0);
    unsigned fired = 0;
    bool busyAtRead = false, queueAliveAtRead = false, detachedReceipts = false;
    std::size_t pendingAtRead = 0;
    std::vector<LC_OffsetCurvePropertyQueue::Attempt> captured, cancelled;
    // RS_Line::clone() produces a base line, so only this original child is armed.
    line->onRead = [&] {
        ++fired;
        queueAliveAtRead = !queue.isNull();
        if (!queue) return;
        captured = queue->lastAttempts();
        const auto* executingReceipts = &queue->lastAttempts();
        busyAtRead = queue->isPreparing();
        pendingAtRead = queue->pendingCount();
        if (destroySheet) f.sheet.reset();
        else queue->rejectPreparation();
        if (queue) {
            detachedReceipts = &queue->lastAttempts() != executingReceipts;
            cancelled = queue->lastAttempts();
        }
    };
    waitUntil([&] { return fired != 0; });
    REQUIRE(fired == 1);
    REQUIRE(line->returned == 1);
    CHECK(queueAliveAtRead);
    CHECK(busyAtRead);
    CHECK(pendingAtRead == (priorAttribute ? 1 : 0));
    REQUIRE(captured.size() == 1);
    const auto receipt = captured.front();
    CHECK(receipt.original == source);
    CHECK(receipt.editInvoked);
    CHECK(receipt.contextRefusal.isEmpty());
    REQUIRE(receipt.workerReservation);
    CHECK(receipt.exactWorkerWorkKnown);
    ranOnce(receipt.result);
    if (destroySheet) {
        CHECK(sheet.isNull());
        CHECK(queue.isNull());
        CHECK(cancelled.empty());
    } else {
        REQUIRE(sheet);
        REQUIRE(queue);
        CHECK(detachedReceipts);
        CHECK_FALSE(queue->isPreparing());
        CHECK(queue->pendingCount() == 0);
        REQUIRE(cancelled.size() == 1);
        const auto after = cancelled.front();
        CHECK_FALSE(after.contextRefusal.isEmpty());
        CHECK(after.editInvoked == receipt.editInvoked);
        CHECK(after.exactWorkerWorkKnown == receipt.exactWorkerWorkKnown);
        REQUIRE(after.workerReservation);
        CHECK(after.workerReservation->maxSamples == receipt.workerReservation->maxSamples);
        CHECK(after.result.engineRuns == receipt.result.engineRuns);
        CHECK(after.result.engineStatus == receipt.result.engineStatus);
        CHECK(after.result.checkReason == receipt.result.checkReason);
        CHECK(after.result.checkWork.cacheSpans == receipt.result.checkWork.cacheSpans);
        CHECK(after.result.checkWork.vertices == receipt.result.checkWork.vertices);
        CHECK(after.result.checkWork.distancePairs == receipt.result.checkWork.distancePairs);
        CHECK(after.result.checkWork.deepest == receipt.result.checkWork.deepest);
        CHECK(after.result.checkWork.orderingComparisons == receipt.result.checkWork.orderingComparisons);
        ranOnce(after.result);
    }
    const auto unchanged = [&] {
        before.check(*source);
        CHECK(line->getData().startpoint == raw.startpoint);
        CHECK(line->getData().endpoint == raw.endpoint);
        CHECK(source->getFlags() == flags);
        CHECK_FALSE(source->isDeleted());
        CHECK_FALSE(f.graphic.isModified());
        CHECK(f.graphic.undoStateEpoch() == undoEpoch);
        CHECK(f.graphic.countUndoCycles() == 0);
        bool undo = true, redo = true;
        f.graphic.collectUndoState(undo, redo);
        CHECK_FALSE(undo); CHECK_FALSE(redo);
    };
    unchanged();
    waitForCommit(queue.data()); // Bounded late window, including any queued cancellation refill.
    CHECK(fired == 1);
    CHECK(line->returned == 1);
    unchanged();
    if (destroySheet) {
        CHECK(sheet.isNull());
        CHECK(queue.isNull());
    } else {
        REQUIRE(queue);
        CHECK_FALSE(queue->isPreparing());
        CHECK(queue->pendingCount() == 0);
        REQUIRE(queue->lastAttempts().size() == 1);
        ranOnce(queue->lastAttempts().front().result);
        CHECK(queue->lastAttempts().front().exactWorkerWorkKnown);
        f.sheet->setUpdatesEnabled(true);
        f.show({source});
        f.editNumber("distance", "0.75");
        REQUIRE(queue->pendingCount() == 1);
        ranOnce(queue->lastAttempts().front().result);
        waitForCommit(queue.data());
        REQUIRE(live(f.graphic).size() == 1);
        CHECK(live(f.graphic).front()->definition().distance == .75);
        CHECK(live(f.graphic).front()->getPen(false) == before.pen);
        CHECK(f.graphic.countUndoCycles() == 1);
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(source->isDeleted());
        // The regenerated display need not retain the original single hooked child.
        CHECK(RS_Spline::geometryFingerprint(source->getData()) == before.fingerprint);
        CHECK(source->getId() == before.id);
        CHECK(source->getLayer() == before.layer);
        CHECK(source->getPen(false) == before.pen);
        CHECK(source->isDefined() == before.defined);
        CHECK(source->isConsistent() == before.consistent);
        const auto restored = source->definition();
        CHECK(restored.distance == before.definition.distance);
        CHECK(restored.towardCentre == before.definition.towardCentre);
        CHECK(restored.cacheReversed == before.definition.cacheReversed);
        CHECK(restored.relTolerance == before.definition.relTolerance);
        CHECK(restored.basis.center == before.definition.basis.center);
        CHECK(restored.basis.majorP == before.definition.basis.majorP);
        CHECK(restored.basis.ratio == before.definition.basis.ratio);
        CHECK(restored.basis.angle1 == before.definition.basis.angle1);
        CHECK(restored.basis.angle2 == before.definition.basis.angle2);
        CHECK(restored.basis.reversed == before.definition.basis.reversed);
        CHECK_FALSE(f.graphic.undo());
    }
}

TEST_CASE("Native batch quotas charge the received display expansion at the exact four-source limit",
          "[gui][properties][offsetcurve][async-properties][output-accounting]") {
    Fixture f;
    QList<RS_Entity*> targets;
    for (unsigned i = 0; i < 5; ++i) targets.append(addArc(f.graphic, {double(i) * 4, 0}));
    f.show(targets);
    auto limits = LC_OffsetCurveUI::sheetLimits();
    limits.outputBudget.maxDeepEntities = 32;
    f.queue()->setRunLimits(limits);
    f.queue()->applyDefinition(f.queue()->epoch(), targets, distanceDefinition(.5));
    waitForPreparation(f.queue());
    const auto& attempts = f.queue()->lastAttempts();
    REQUIRE(attempts.size() == 5);
    std::size_t actualDeep = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        CAPTURE(i);
        ranOnce(attempts[i].result);
        REQUIRE(attempts[i].workerReservation);
        CHECK(attempts[i].exactWorkerWorkKnown);
        CHECK(attempts[i].contextRefusal.isEmpty());
        const auto* candidate = f.queue()->value(f.queue()->epoch(), targets[qsizetype(i)]);
        REQUIRE(candidate);
        const auto cost = measureOffsetOutput({candidate}, 32);
        REQUIRE(cost.status == LC_OffsetTreeStatus::Ok);
        CHECK(cost.deepEntities == 32);
        actualDeep += cost.deepEntities;
    }
    CHECK(actualDeep == 4 * limits.outputBudget.maxDeepEntities);
    CHECK_FALSE(attempts[4].workerReservation);
    CHECK_FALSE(attempts[4].contextRefusal.isEmpty());
    CHECK(attempts[4].result.engineRuns == 0);
    CHECK_FALSE(attempts[4].result.engineStatus); CHECK_FALSE(attempts[4].result.checkReason);
    CHECK(f.queue()->pendingCount() == 4); CHECK(f.graphic.countUndoCycles() == 0);
    waitForCommit(f.queue());
    CHECK(f.graphic.countUndoCycles() == 1);
    for (qsizetype i = 0; i < targets.size(); ++i) CHECK(targets[i]->isDeleted() == (i < 4));
    REQUIRE(f.graphic.undo());
    for (auto* target : targets) CHECK_FALSE(target->isDeleted());
}

TEST_CASE("Native async candidates refuse a target layer deleted while their worker prepares",
          "[gui][properties][offsetcurve][async-properties][removed-target-layer][lifetime]") {
    Fixture f;
    auto* source = addArc(f.graphic);
    auto* originalLayer = f.graphic.findLayer("0");
    REQUIRE(originalLayer);
    REQUIRE(source->getLayer(false) == originalLayer);
    const Snapshot before(*source);
    const QString targetName = QStringLiteral("ASYNC_REMOVED_TARGET_LAYER");
    auto* targetLayer = new RS_Layer(targetName);
    f.graphic.addLayer(targetLayer);
    REQUIRE(f.graphic.findLayer(targetName) == targetLayer);
    f.show({source});
    const auto flags = source->getFlags();
    const auto undoEpoch = f.graphic.undoStateEpoch();
    const QPointer<LC_OffsetCurvePropertyQueue> queue(f.queue());
    auto* layer = dynamic_cast<LC_PropertyLayer*>(f.property("layer"));
    REQUIRE(layer);
    REQUIRE(layer->setValue(targetLayer, PropertyChangeReasonEdit));
    REQUIRE(queue->pendingCount() == 1);
    REQUIRE(queue->lastAttempts().size() == 1);
    REQUIRE(queue->lastAttempts().front().result);
    CHECK(queue->lastAttempts().front().result.changed);
    CHECK(queue->lastAttempts().front().result.engineRuns == 0);
    CHECK_FALSE(queue->lastAttempts().front().workerReservation);
    {
        const auto* candidate = queue->value(queue->epoch(), source);
        REQUIRE(candidate);
        CHECK(candidate->getLayer(false) == targetLayer);
        CHECK(candidate->definition().distance == .25);
    }
    CHECK(source->getLayer(false) == originalLayer);
    auto* distance = static_cast<LC_PropertyDouble*>(f.property("distance"));
    REQUIRE(distance->setValue(.5, PropertyChangeReasonEdit));
    REQUIRE(queue->isPreparing());
    waitForWorker(queue.data());
    before.check(*source);
    CHECK(f.graphic.countUndoCycles() == 0);
    f.context.messages.clear();
    f.graphic.removeLayer(targetLayer); // Public API removes and deletes the real target.
    targetLayer = nullptr;
    CHECK(f.graphic.findLayer(targetName) == nullptr);
    CHECK(source->getLayer(false) == originalLayer);
    CHECK(source->getFlags() == flags);
    REQUIRE(queue->isPreparing());
    CHECK(queue->value(queue->epoch(), source) == nullptr);
    f.sheet->refill();
    REQUIRE(queue->isPreparing());
    {
        auto* props = f.properties();
        auto* root = props->getPropertyContainer();
        REQUIRE(root);
        for (auto* child : root->childProperties()) child->expand();
        auto* refilledLayer = dynamic_cast<LC_PropertyLayer*>(f.property("layer"));
        REQUIRE(refilledLayer);
        CHECK(refilledLayer->value() == nullptr);
        CHECK_FALSE(refilledLayer->isEditableByUser());
        props->viewport()->repaint();
    }
    REQUIRE(queue->isPreparing());
    CHECK(queue->pendingCount() == 1);
    CHECK(queue->value(queue->epoch(), source) == nullptr);
    CHECK(f.graphic.undoStateEpoch() == undoEpoch);
    before.check(*source);
    waitForPreparation(queue.data());
    REQUIRE(queue);
    REQUIRE(queue->lastAttempts().size() == 1);
    const auto receipt = queue->lastAttempts().front();
    CHECK(receipt.original == source);
    REQUIRE(receipt.workerReservation);
    CHECK(receipt.exactWorkerWorkKnown);
    CHECK_FALSE(receipt.contextRefusal.isEmpty());
    ranOnce(receipt.result);
    REQUIRE(queue->pendingCount() == 1);
    CHECK(f.graphic.countUndoCycles() == 0);
    before.check(*source);
    waitForCommit(queue.data());
    CHECK(queue->pendingCount() == 0);
    CHECK(f.context.messages.join(" ").contains("target layer was removed", Qt::CaseInsensitive));
    REQUIRE(live(f.graphic).size() == 1);
    CHECK(live(f.graphic).front() == source);
    CHECK_FALSE(source->isDeleted());
    CHECK(source->getLayer(false) == originalLayer);
    CHECK(source->getFlags() == flags);
    {
        auto* restoredLayer = dynamic_cast<LC_PropertyLayer*>(f.property("layer"));
        REQUIRE(restoredLayer);
        CHECK(restoredLayer->value() == originalLayer);
        f.properties()->viewport()->repaint();
    }
    before.check(*source);
    CHECK(f.graphic.undoStateEpoch() == undoEpoch);
    CHECK(f.graphic.countUndoCycles() == 0);
    bool undo = true, redo = true;
    f.graphic.collectUndoState(undo, redo);
    CHECK_FALSE(undo); CHECK_FALSE(redo);
}
