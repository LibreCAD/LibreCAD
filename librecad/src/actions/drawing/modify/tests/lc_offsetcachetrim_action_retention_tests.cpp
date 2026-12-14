/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trim actions' retained picks and natives across document, view and undo changes, and high-origin caches.

#include "lc_offsetcachetrim_action_fixture.h"

TEST_CASE("T plain cache target availability never enables one sided ordinary only Trim Two publication",
          "[lc-offsetcurve][trim-action][ordinary-spline]") {
    Drawing<true> f; auto* unrelatedNative = addNative(f.graphic, 10);
    RS_SplineData data{1, false}; data.controlPoints = {{-3, .3}, {3, .3}}; data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
    auto* spline = new RS_Spline(&f.graphic, data); f.graphic.addEntity(spline);
    auto* ordinaryLine = line(f.graphic, {0, -2}, {0, 2});
    f.action->click({-2, .3}); f.action->hover({0, 1}); f.action->click({0, 1});
    CHECK_FALSE(spline->isDeleted()); CHECK_FALSE(ordinaryLine->isDeleted()); CHECK_FALSE(unrelatedNative->isDeleted());
    CHECK_FALSE(canUndo(f.graphic)); CHECK(f.graphic.count() == 3);
}

TEST_CASE("T trim forgets a destroyed document even while Context and view retain its address",
          "[lc-offsetcurve][trim-action][correctness][lifetime]") {
    Drawing<false> f;
    auto document = std::make_unique<RS_Graphic>(); document->initForNewDocument();
    const auto restore = qScopeGuard([&] {
        f.view.setDocument(&f.graphic); f.context.setDocumentAndView(&f.graphic, &f.view);
    });
    f.action.reset(); f.view.setDocument(document.get()); f.context.setDocumentAndView(document.get(), &f.view);
    f.action = std::make_unique<CacheTrim<false>>(&f.context);
    auto* source = addNative(*document); line(*document);
    f.action->click({2, 0}); REQUIRE(f.action->retainedLimit() == source);
    f.action->guardedHover({0, .3});
    auto* const identity = document.get(); document.reset();
    CHECK(f.view.getDocument() == identity); CHECK(f.context.getDocument() == identity);
    f.view.redrawMethod = RS2::RedrawNone;
    f.action->stalePublicEvents(); f.action->trigger(); f.action->cancel();
    CHECK(f.action->isFinished()); CHECK(f.action->retainedLimit() == nullptr);
    CHECK(f.action->m_preview->isEmpty()); CHECK(f.action->m_preview->getParent() == nullptr);
    CHECK(f.view.redrawMethod == RS2::RedrawNone);
    f.action.reset(); // The preview/base action destructor must not visit the dead document.
}

TEST_CASE("T trim forgets a destroyed captured view before hover trigger cancel and destruction",
          "[lc-offsetcurve][trim-action][correctness][lifetime]") {
    Drawing<false> f; f.action.reset();
    auto view = std::make_unique<lc::test::TestGraphicView>(); view->setDocument(&f.graphic);
    QPointer<RS_GraphicView> probe = view.get(); f.context.setDocumentAndView(&f.graphic, view.get());
    const auto restore = qScopeGuard([&] { f.context.setDocumentAndView(&f.graphic, &f.view); });
    f.action = std::make_unique<CacheTrim<false>>(&f.context);
    auto* source = addNative(f.graphic); auto* target = line(f.graphic);
    f.action->click({2, 0}); REQUIRE(f.action->retainedLimit() == source);
    f.action->guardedHover({0, .3}); view.reset(); REQUIRE(probe.isNull());
    f.action->stalePublicEvents(); f.action->trigger(); f.action->cancel();
    CHECK(f.action->isFinished()); CHECK(f.action->m_preview->isEmpty());
    CHECK_FALSE(source->isDeleted()); CHECK_FALSE(target->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    f.action.reset();
}

TEST_CASE("T trim rejects a closing or switched captured view without drawing through it",
          "[lc-offsetcurve][trim-action][correctness][lifetime]") {
    for (bool closing : {false, true}) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* target = line(f.graphic);
        f.action->click({2, 0});
        REQUIRE(f.action->retainedLimit() == source);
        // Draw real Trim preparation before invalidating the captured context.
        f.action->hover({0, .3});
        REQUIRE_FALSE(f.action->m_preview->isEmpty());
        auto* oldPreviewStore = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::ActionPreviewEntity);
        auto* oldHighlightStore = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayEffects);
        REQUIRE_FALSE(oldPreviewStore->isEmpty()); REQUIRE_FALSE(oldHighlightStore->isEmpty());
        REQUIRE(oldPreviewStore->findEntityIndex(f.action->m_preview.get()) >= 0);
        lc::test::TestGraphicView other; other.setDocument(&f.graphic);
        Messages otherContext; otherContext.setDocumentAndView(&f.graphic, &other);
        auto otherAction = std::make_unique<CacheTrim<false>>(&otherContext);
        otherAction->click({2, 0}); otherAction->hover({0, .3});
        REQUIRE_FALSE(otherAction->m_preview->isEmpty());
        auto* newPreviewStore = other.getViewPort()->getOverlayEntitiesContainer(RS2::ActionPreviewEntity);
        auto* newHighlightStore = other.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayEffects);
        REQUIRE_FALSE(newPreviewStore->isEmpty()); REQUIRE_FALSE(newHighlightStore->isEmpty());
        REQUIRE(newPreviewStore->findEntityIndex(otherAction->m_preview.get()) >= 0);
        const std::vector<RS_Entity*> newPreviewEntries(newPreviewStore->begin(), newPreviewStore->end());
        const std::vector<RS_Entity*> newHighlightEntries(newHighlightStore->begin(), newHighlightStore->end());
        const auto newPreviewCount = otherAction->m_preview->count();
        const auto members = live(f.graphic);
        const auto sourceStamp = RS_Spline::geometryFingerprint(source->getData());
        const auto targetStart = target->getStartpoint(), targetEnd = target->getEndpoint();
        std::ostringstream undoBefore; undoBefore << static_cast<const RS_Undo&>(f.graphic);
        const auto restore = qScopeGuard([&] { f.context.setDocumentAndView(&f.graphic, &f.view); });
        if (closing) f.view.beginClose(); else f.context.setDocumentAndView(&f.graphic, &other);
        f.view.redrawMethod = other.redrawMethod = RS2::RedrawNone;
        f.action->stalePublicEvents(); f.action->trigger(); f.action->cancel();
        CHECK(f.action->isFinished()); CHECK(f.action->m_preview->isEmpty());
        CHECK(f.action->m_preview->getParent() == nullptr);
        CHECK(oldPreviewStore->isEmpty()); CHECK(oldHighlightStore->isEmpty());
        CHECK(std::vector<RS_Entity*>(newPreviewStore->begin(), newPreviewStore->end()) == newPreviewEntries);
        CHECK(std::vector<RS_Entity*>(newHighlightStore->begin(), newHighlightStore->end()) == newHighlightEntries);
        CHECK(otherAction->m_preview->count() == newPreviewCount);
        CHECK_FALSE(otherAction->isFinished());
        // Destruction of the abandoned action must not clear the second view either.
        f.action.reset();
        CHECK(oldPreviewStore->isEmpty()); CHECK(oldHighlightStore->isEmpty());
        CHECK(std::vector<RS_Entity*>(newPreviewStore->begin(), newPreviewStore->end()) == newPreviewEntries);
        CHECK(std::vector<RS_Entity*>(newHighlightStore->begin(), newHighlightStore->end()) == newHighlightEntries);
        CHECK(otherAction->m_preview->count() == newPreviewCount);
        CHECK(f.view.redrawMethod == RS2::RedrawNone); CHECK(other.redrawMethod == RS2::RedrawNone);
        CHECK_FALSE(source->isDeleted()); CHECK_FALSE(target->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        CHECK(live(f.graphic) == members); CHECK(f.graphic.count() == members.size());
        CHECK(RS_Spline::geometryFingerprint(source->getData()) == sourceStamp); CHECK(source->hasEditableDefinition());
        CHECK(target->getStartpoint() == targetStart); CHECK(target->getEndpoint() == targetEnd);
        std::ostringstream undoAfter; undoAfter << static_cast<const RS_Undo&>(f.graphic);
        CHECK(undoAfter.str() == undoBefore.str());
    }
}

TEST_CASE("T trim discards freed saved native owner and child Context picks before base initialization",
          "[lc-offsetcurve][trim-action][correctness][context-init]") {
    for (bool child : {false, true}) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic);
        REQUIRE(source->size() > 0);
        f.context.saveContextMenuActionContext(child ? source->entityAt(0) : source, {2, 0}, true);
        REQUIRE(f.graphic.removeEntity(source));
        f.action->init(0);
        CHECK(f.context.getContextMenuActionContextEntity() == nullptr);
        CHECK_FALSE(f.context.getContextMenuActionClickPosition().valid);
        CHECK(f.action->m_preview->isEmpty()); CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
}

TEST_CASE("T trim maps a live saved native child through its direct owning container",
          "[lc-offsetcurve][trim-action][correctness][context-init]") {
    Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic);
    REQUIRE(source->size() > 0);
    f.context.saveContextMenuActionContext(source->entityAt(0), {2, 0}, false);
    f.action->init(0); f.action->click({-2.8, .3});
    CHECK(source->isDeleted()); CHECK_FALSE(limit->isDeleted());
    REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("T trim cancels retained picks after an actual undo epoch change",
          "[lc-offsetcurve][trim-action][correctness][epoch]") {
    Drawing<false> f; auto* source = addNative(f.graphic); auto* target = line(f.graphic);
    auto* history = line(f.graphic, {10, 10}, {11, 10});
    { LC_UndoSection section(&f.graphic, f.view.getViewPort()); section.addUndoable(history); }
    f.action->click({2, 0}); const auto epoch = f.graphic.undoStateEpoch();
    REQUIRE(f.graphic.undo()); REQUIRE(f.graphic.undoStateEpoch() != epoch);
    std::ostringstream before; before << static_cast<const RS_Undo&>(f.graphic);
    f.action->click({0, .3}); // One actual attempted target pick is refused before any new limit pick.
    CHECK(f.action->retainedLimit() == nullptr); CHECK(f.action->m_preview->isEmpty());
    CHECK_FALSE(source->isDeleted()); CHECK_FALSE(target->isDeleted());
    std::ostringstream after; after << static_cast<const RS_Undo&>(f.graphic); CHECK(after.str() == before.str());
}

TEST_CASE("T ordinary one sided Trim preserves owned polyline line and arc limits",
          "[lc-offsetcurve][trim-action][correctness][nested-limit]") {
    for (bool arc : {false, true}) {
        Drawing<false> f; auto* limit = polylineLimit(f.graphic, arc);
        auto* target = line(f.graphic, {0, -3}, {0, 3});
        auto* edge = limit->entityAt(0); const auto start = edge->getStartpoint(), end = edge->getEndpoint();
        f.action->click(arc ? RS_Vector{2, 0} : RS_Vector{-2.8, .3});
        REQUIRE(f.action->retainedLimit()); CHECK(f.action->retainedLimit() != edge);
        CHECK(f.action->retainedLimit()->getParent() == nullptr);
        f.action->guardedHover({0, -1}); f.action->click({0, -1});
        REQUIRE(target->isDeleted()); CHECK_FALSE(limit->isDeleted());
        CHECK(edge->getStartpoint() == start); CHECK(edge->getEndpoint() == end);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(target->isDeleted()); CHECK_FALSE(f.graphic.undo());
    }
}

TEST_CASE("T native one sided Trim uses an owned polyline edge copy after its real owner is freed",
          "[lc-offsetcurve][trim-action][correctness][nested-limit]") {
    for (bool removeOwner : {false, true}) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = polylineLimit(f.graphic, false);
        auto* edge = limit->entityAt(0); f.action->click({-2.8, .3});
        REQUIRE(f.action->retainedLimit()); REQUIRE(f.action->retainedLimit() != edge);
        CHECK(f.action->retainedLimit()->getParent() == nullptr);
        if (removeOwner) REQUIRE(f.graphic.removeEntity(limit));
        f.action->guardedHover({2, 0}); f.action->click({2, 0});
        REQUIRE(source->isDeleted()); if (!removeOwner) CHECK_FALSE(limit->isDeleted());
        REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(f.graphic.undo());
    }
}

TEST_CASE("T nested native limits are not converted into detached admissible native clones",
          "[lc-offsetcurve][trim-action][correctness][nested-limit]") {
    Drawing<false> f; auto* source = addNative(f.graphic); auto* target = line(f.graphic);
    RS_EntityContainer borrowed(nullptr, false); source->setParent(&borrowed);
    f.action->click({2, 0}); f.action->click({0, .3});
    CHECK_FALSE(source->isDeleted()); CHECK_FALSE(target->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    source->setParent(&f.graphic);
}

TEST_CASE("T one sided native limit closure is revalidated after an actual late target getter",
          "[lc-offsetcurve][trim-action][correctness][late-limit]") {
    for (unsigned defect = 0; defect < 3; ++defect) {
        CAPTURE(defect);
        Drawing<false> f; auto* limit = addNative(f.graphic);
        auto target = std::make_unique<LateLimitLine>(&f.graphic); auto* actual = target.get();
        f.graphic.addEntity(target.release());
        auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{10, 0}, RS_Vector{11, 0});
        auto* old = line(f.graphic, {10, 1}, {11, 1});
        LC_DocumentModificationBatch batch; batch.entitiesToAdd.append(prefix.get()); batch.entitiesToDelete.append(old);
        const auto additions = batch.entitiesToAdd, deletions = batch.entitiesToDelete;
        bool called = false, removed = false;
        actual->startReads = 0;
        actual->finalRead = [&] {
            called = true;
            if (defect == 0) removed = f.graphic.removeEntity(limit);
            else if (defect == 1) limit->getData().controlPoints[1].x += .01;
            else {
                limit->delUserDefVar("trim-foreign");
                limit->setUserDefVar("trim-foreign", "late changed value");
                REQUIRE(limit->getUserDefVar("trim-foreign") == "late changed value");
            }
        };
        const auto result = RS_Modification::trimStoredCache(f.graphic, *actual, {0, .3}, *limit, {2, 0}, false, batch);
        REQUIRE(called); CHECK(actual->startReads == 3); if (defect == 0) CHECK(removed);
        CHECK_FALSE(result.result); REQUIRE(result.cacheRefusal);
        CHECK(result.trimmed1 == nullptr); CHECK(result.trimmed2 == nullptr);
        CHECK(*result.cacheRefusal == LC_OffsetCacheTrim::Refusal::UnsupportedCutter);
        CHECK(batch.entitiesToAdd == additions); CHECK(batch.entitiesToDelete == deletions);
        CHECK_FALSE(actual->isDeleted()); CHECK_FALSE(old->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
}

TEST_CASE("T unchanged locked native limits remain read only admissible with full snapshots",
          "[lc-offsetcurve][trim-action][correctness][late-limit]") {
    Drawing<false> f; auto* limit = addNative(f.graphic); auto* target = line(f.graphic);
    auto* layer = new RS_Layer("ReadOnlyNativeLimit"); f.graphic.addLayer(layer); limit->setLayer(layer); layer->lock(true);
    const auto stamp = RS_Spline::geometryFingerprint(limit->getData());
    LC_DocumentModificationBatch batch;
    const auto cleanup = qScopeGuard([&] { for (auto* output : std::as_const(batch.entitiesToAdd)) delete output; });
    const auto result = RS_Modification::trimStoredCache(f.graphic, *target, {0, .3}, *limit, {2, 0}, false, batch);
    REQUIRE(result.result); REQUIRE(batch.entitiesToAdd.size() > 0);
    CHECK(batch.entitiesToDelete == QList<RS_Entity*>{target});
    CHECK_FALSE(limit->isDeleted()); CHECK(limit->hasEditableDefinition());
    CHECK(RS_Spline::geometryFingerprint(limit->getData()) == stamp);
    CHECK_FALSE(target->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("T Trim Two all native input closure accepts an unchanged final getter in both pick orders",
          "[lc-offsetcurve][trim-action][correctness][all-native-closure]") {
    for (bool nativeFirst : {false, true}) {
        const auto finalRead = finalNativeLineStartRead(nativeFirst);
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* line = new AllNativeClosureLine(&f.graphic); f.graphic.addEntity(line);
        auto snapshot = LC_OffsetCurveEditSnapshot::capture(*native); REQUIRE(snapshot);
        auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{10, 0}, RS_Vector{11, 0});
        auto* old = ::line(f.graphic, {10, 1}, {11, 1});
        LC_DocumentModificationBatch batch; batch.entitiesToAdd.append(prefix.get()); batch.entitiesToDelete.append(old);
        const auto cleanup = qScopeGuard([&] {
            for (qsizetype i = 1; i < batch.entitiesToAdd.size(); ++i) delete batch.entitiesToAdd.at(i);
        });
        bool called = false; line->callbackAt = finalRead; line->onFinalRead = [&] { called = true; };
        const auto result = trimNativeLinePair(f, *native, *line, nativeFirst, batch);
        REQUIRE(called); REQUIRE(line->startReads == finalRead); REQUIRE(result.result);
        REQUIRE(result.trimmed1); REQUIRE(result.trimmed2); CHECK(result.nativeDemotions == 1);
        REQUIRE(batch.entitiesToAdd.size() > 1); CHECK(std::as_const(batch.entitiesToAdd).front() == prefix.get());
        REQUIRE(batch.entitiesToDelete.size() == 3); CHECK(std::as_const(batch.entitiesToDelete).front() == old);
        CHECK(batch.entitiesToDelete.at(1) == (nativeFirst ? static_cast<RS_Entity*>(native) : line));
        CHECK(batch.entitiesToDelete.at(2) == (nativeFirst ? static_cast<RS_Entity*>(line) : native));
        CHECK(batch.entitiesToAdd.contains(result.trimmed1)); CHECK(batch.entitiesToAdd.contains(result.trimmed2));
        for (qsizetype i = 1; i < batch.entitiesToAdd.size(); ++i)
            CHECK(batch.entitiesToAdd.at(i)->rtti() != RS2::EntityOffsetCurve);
        REQUIRE(snapshot->matches(*native)); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(line->isDeleted());
        CHECK(line->RS_Line::getStartpoint() == (RS_Vector{-3, .3}));
        CHECK(line->RS_Line::getEndpoint() == (RS_Vector{3, .3})); CHECK_FALSE(canUndo(f.graphic));
    }
}

TEST_CASE("T Trim Two revalidates every native after a later ordinary endpoint getter in both pick orders",
          "[lc-offsetcurve][trim-action][correctness][all-native-closure]") {
    for (bool nativeFirst : {false, true}) {
        const auto finalRead = finalNativeLineStartRead(nativeFirst);
        for (unsigned defect = 0; defect < 4; ++defect) {
            CAPTURE(nativeFirst, defect, finalRead);
            Drawing<true> f; auto* native = addNative(f.graphic);
            auto* layer = new RS_Layer("AllNativeClosure"); f.graphic.addLayer(layer); native->setLayer(layer);
            auto* line = new AllNativeClosureLine(&f.graphic); f.graphic.addEntity(line);
            line->setUserDefVar("ordinary-target", "preserved");
            const auto lineId = line->getId(), lineage = line->lineage();
            const auto pen = line->getPen(false); auto* lineLayer = line->getLayer(false);
            RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {native, line}, true);
            auto* history = ::line(f.graphic, {12, 12}, {13, 12});
            { LC_UndoSection section(&f.graphic, f.view.getViewPort()); section.addUndoable(history); }
            REQUIRE(f.graphic.undo()); // Keep a genuine redo state across refusal.
            auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{10, 0}, RS_Vector{11, 0});
            auto* old = ::line(f.graphic, {10, 1}, {11, 1});
            LC_DocumentModificationBatch batch; batch.entitiesToAdd.append(prefix.get()); batch.entitiesToDelete.append(old);
            const auto additions = batch.entitiesToAdd, deletions = batch.entitiesToDelete;
            std::vector<RS_Entity*> expectedMembers(f.graphic.begin(), f.graphic.end());
            std::ostringstream before; before << static_cast<const RS_Undo&>(f.graphic);
            const auto epoch = f.graphic.undoStateEpoch();
            bool called = false, removed = false;
            std::unique_ptr<LC_OffsetCurveEditSnapshot> expectedNative;
            line->callbackAt = finalRead;
            line->onFinalRead = [&] {
                called = true;
                if (defect == 0) {
                    removed = f.graphic.removeEntity(native);
                    expectedMembers.erase(std::remove(expectedMembers.begin(), expectedMembers.end(), native), expectedMembers.end());
                } else {
                    if (defect == 1) native->getData().controlPoints[1].x += .01;
                    else if (defect == 2) {
                        native->delUserDefVar("trim-foreign");
                        native->setUserDefVar("trim-foreign", "late Trim Two mutation");
                        REQUIRE(native->getUserDefVar("trim-foreign") == "late Trim Two mutation");
                    }
                    else layer->lock(true);
                    expectedNative = LC_OffsetCurveEditSnapshot::capture(*native);
                }
            };
            const auto result = trimNativeLinePair(f, *native, *line, nativeFirst, batch);
            REQUIRE(called); CHECK(line->startReads == finalRead);
            CHECK_FALSE(result.result); REQUIRE(result.cacheRefusal);
            CHECK(*result.cacheRefusal == LC_OffsetCacheTrim::Refusal::UnsupportedLayout);
            CHECK(result.trimmed1 == nullptr); CHECK(result.trimmed2 == nullptr); CHECK(result.nativeDemotions == 0);
            CHECK(batch.entitiesToAdd == additions); CHECK(batch.entitiesToDelete == deletions);
            CHECK(std::vector<RS_Entity*>(f.graphic.begin(), f.graphic.end()) == expectedMembers);
            if (defect == 0) { CHECK(removed); CHECK(f.graphic.findEntityIndex(native) < 0); }
            else {
                REQUIRE(f.graphic.findEntityIndex(native) >= 0); REQUIRE(expectedNative);
                REQUIRE(expectedNative->matches(*native)); CHECK_FALSE(native->isDeleted()); CHECK(native->isSelected());
            }
            CHECK(line->getId() == lineId); CHECK(line->lineage() == lineage);
            CHECK(line->RS_Line::getStartpoint() == (RS_Vector{-3, .3}));
            CHECK(line->RS_Line::getEndpoint() == (RS_Vector{3, .3}));
            CHECK(line->getPen(false) == pen); CHECK(line->getLayer(false) == lineLayer);
            CHECK(line->getUserDefVar("ordinary-target") == "preserved");
            CHECK_FALSE(line->isDeleted()); CHECK(line->isSelected()); CHECK_FALSE(old->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == epoch);
            std::ostringstream after; after << static_cast<const RS_Undo&>(f.graphic); CHECK(after.str() == before.str());
        }
    }
}

TEST_CASE("T actual public mouse Trim admits only its own undo cycle and retries an empty refusal in both modes",
          "[gui][lc-offsetcurve][trim-action][correctness][own-undo-epoch]") {
    ownTrimUndoCycleRetry<false>(); ownTrimUndoCycleRetry<true>();
}

TEST_CASE("T Trim completion does not adopt an external undo from the actual end cycle notification",
          "[lc-offsetcurve][trim-action][correctness][completion-boundary]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* target = line(f.graphic);
    const auto sourceGeometry = trimGeometry(*native);
    f.action->click({2, 0}); REQUIRE(f.action->retainedLimit() == native);
    const auto admitted = f.graphic.undoStateEpoch();
    TrimCompletionObserver observer; bool undone = false;
    observer.completed = [&] { undone = f.graphic.undo(); };
    f.graphic.setModificationListener(&observer, true);
    const auto detach = qScopeGuard([&] { f.graphic.setModificationListener(&observer, false); });
    f.action->click({0, .3});
    REQUIRE(observer.calls == 1); REQUIRE(undone);
    REQUIRE(f.graphic.undoStateEpoch() == admitted + 2);
    CHECK_FALSE(target->isDeleted()); CHECK_FALSE(native->isDeleted());
    CHECK(trimGeometry(*native) == sourceGeometry); CHECK(native->hasEditableDefinition());
    CHECK(f.action->retainedLimit() == nullptr);
    CHECK(f.action->getStatus() == CacheTrim<false>::ChooseLimitEntity);
    CHECK(f.action->m_preview->isEmpty());
    REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("stored source"));
    bool undoAvailable = false, redoAvailable = false; f.graphic.collectUndoState(undoAvailable, redoAvailable);
    CHECK_FALSE(undoAvailable); CHECK(redoAvailable);
    REQUIRE(f.graphic.redo()); CHECK(target->isDeleted()); CHECK_FALSE(native->isDeleted());
    CHECK(observer.calls == 1);
}

TEST_CASE("T Trim completion abandons detached closing destroyed and switched views at the end cycle boundary",
          "[lc-offsetcurve][trim-action][correctness][completion-boundary]") {
    for (unsigned teardown = 0; teardown < 4; ++teardown) {
        CAPTURE(teardown);
        Drawing<true> f; f.action.reset();
        auto view = std::make_unique<lc::test::TestGraphicView>(); view->setDocument(&f.graphic);
        QPointer<RS_GraphicView> probe = view.get();
        lc::test::TestGraphicView other; other.setDocument(&f.graphic);
        f.context.setDocumentAndView(&f.graphic, view.get());
        const auto restore = qScopeGuard([&] { f.context.setDocumentAndView(&f.graphic, &f.view); });
        f.action = std::make_unique<CacheTrim<true>>(&f.context);
        auto* native = addNative(f.graphic); auto* target = line(f.graphic);
        f.action->click({2, 0});
        TrimCompletionObserver observer;
        observer.completed = [&] {
            if (teardown == 0) f.context.setDocumentAndView(nullptr, nullptr);
            else if (teardown == 1) view->beginClose();
            else if (teardown == 2) view.reset();
            else f.context.setDocumentAndView(&f.graphic, &other);
            if (view) view->redrawMethod = RS2::RedrawNone;
            f.view.redrawMethod = other.redrawMethod = RS2::RedrawNone;
        };
        f.graphic.setModificationListener(&observer, true);
        const auto detach = qScopeGuard([&] { f.graphic.setModificationListener(&observer, false); });
        f.action->click({0, .3});
        REQUIRE(observer.calls == 1); CHECK(f.action->isFinished());
        CHECK(f.action->retainedLimit() == nullptr); CHECK(f.action->m_preview->isEmpty());
        CHECK(f.action->m_preview->getParent() == nullptr);
        CHECK(f.context.messages.isEmpty()); // No success notice through the obsolete context.
        CHECK(native->isDeleted()); CHECK(target->isDeleted()); // The already committed batch remains intact.
        if (teardown == 2) CHECK(probe.isNull());
        else CHECK(view->redrawMethod == RS2::RedrawNone);
        CHECK(f.view.redrawMethod == RS2::RedrawNone); CHECK(other.redrawMethod == RS2::RedrawNone);
        f.action.reset(); // Base teardown must also avoid the invalidated view.
        if (view) CHECK(view->redrawMethod == RS2::RedrawNone);
        CHECK(other.redrawMethod == RS2::RedrawNone);
    }
}

TEST_CASE("R03 Trim Two seals both natives after final peer mutation or late cancellation",
          "[lc-offsetcurve][trim-action][r03-final-closure]") {
    class FourthReadLine final : public RS_Line {
    public:
        FourthReadLine(LC_OffsetCurve& root, const RS_LineData& data) : RS_Line(&root, data) {}
        RS_Vector getStartpoint() const override {
            const auto point = RS_Line::getStartpoint();
            if (armed && ++reads == 4 && onFourth) {
                auto callback = std::move(onFourth);
                callback();
            }
            return point;
        }
        bool armed = false;
        mutable unsigned reads = 0;
        mutable std::function<void()> onFourth;
    };
    for (bool reverse : {false, true}) for (unsigned mode : {0u, 1u, 2u}) {
        CAPTURE(reverse, mode); // New metadata, cancellation, unchanged positive control.
        Drawing<true> f;
        auto* left = addNative(f.graphic);
        auto* right = addNative(f.graphic, 1);
        auto* first = reverse ? right : left;
        auto* later = reverse ? left : right;
        const RS_Vector firstPick = reverse ? RS_Vector{3, 0} : RS_Vector{-2, 0};
        const RS_Vector laterPick = reverse ? RS_Vector{-2, 0} : RS_Vector{3, 0};
        const auto* old = dynamic_cast<const RS_Line*>(later->entityAt(0));
        REQUIRE(old);
        const auto data = old->getData();
        auto* observed = new FourthReadLine(*later, data);
        observed->setPen(old->getPen(false)); observed->setLayer(old->getLayer(false));
        REQUIRE(later->removeEntity(const_cast<RS_Line*>(old)));
        later->insertEntity(0, observed);
        REQUIRE(first->hasEditableDefinition()); REQUIRE(later->hasEditableDefinition());
        const auto firstGeometry = RS_Spline::geometryFingerprint(first->getData());
        const auto laterGeometry = RS_Spline::geometryFingerprint(later->getData());
        REQUIRE(first->getUserDefVar("R03_TRIM_FINAL_METADATA").isEmpty());
        auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{10, 0}, RS_Vector{11, 0});
        auto* oldPrefix = line(f.graphic, {10, 1}, {11, 1});
        LC_DocumentModificationBatch batch;
        batch.entitiesToAdd.append(prefix.get()); batch.entitiesToDelete.append(oldPrefix);
        const auto addPrefix = batch.entitiesToAdd, deletePrefix = batch.entitiesToDelete;
        const auto cleanup = qScopeGuard([&] {
            while (batch.entitiesToAdd.size() > 1) delete batch.entitiesToAdd.takeLast();
        });
        LC_StoredCacheTrimOptions options;
        auto cancelled = std::make_shared<std::atomic_bool>(false);
        options.cancellation.requested = cancelled;
        unsigned fired = 0, readAtMutation = 0;
        observed->onFourth = [&] {
            ++fired; readAtMutation = observed->reads;
            if (mode == 0) first->setUserDefVar("R03_TRIM_FINAL_METADATA", "external final change");
            if (mode == 1) cancelled->store(true, std::memory_order_relaxed);
        };
        observed->armed = true;
        f.graphic.setModified(false);
        const auto result = RS_Modification::trimStoredCache(f.graphic, *first, firstPick,
            *later, laterPick, true, batch, options);
        REQUIRE(fired == 1); REQUIRE(readAtMutation == 4);
        CHECK(observed->getData().startpoint == data.startpoint);
        CHECK(observed->getData().endpoint == data.endpoint);
        CHECK(RS_Spline::geometryFingerprint(first->getData()) == firstGeometry);
        CHECK(RS_Spline::geometryFingerprint(later->getData()) == laterGeometry);
        CHECK_FALSE(first->isDeleted()); CHECK_FALSE(later->isDeleted());
        CHECK_FALSE(oldPrefix->isDeleted()); CHECK_FALSE(f.graphic.isModified());
        CHECK_FALSE(canUndo(f.graphic));
        if (mode < 2) {
            CHECK_FALSE(result.result); REQUIRE(result.cacheRefusal);
            CHECK(result.trimmed1 == nullptr); CHECK(result.trimmed2 == nullptr);
            CHECK(batch.entitiesToAdd == addPrefix); CHECK(batch.entitiesToDelete == deletePrefix);
            if (mode == 0) {
                CHECK(*result.cacheRefusal == LC_OffsetCacheTrim::Refusal::UnsupportedLayout);
                CHECK(first->getUserDefVar("R03_TRIM_FINAL_METADATA") == "external final change");
            } else CHECK(*result.cacheRefusal == LC_OffsetCacheTrim::Refusal::Cancelled);
        } else {
            REQUIRE(result.result); CHECK_FALSE(result.cacheRefusal);
            REQUIRE(result.trimmed1); REQUIRE(result.trimmed2);
            CHECK(result.nativeDemotions == 2);
            REQUIRE(batch.entitiesToAdd.size() == 3); REQUIRE(batch.entitiesToDelete.size() == 3);
            CHECK(batch.entitiesToAdd.front() == prefix.get()); CHECK(batch.entitiesToDelete.front() == oldPrefix);
            plain(*result.trimmed1, *first); plain(*result.trimmed2, *later);
        }
    }
}

TEST_CASE("T Trim Two trims worker-created high-origin typed source families",
          "[gui][lc-offsetcurve][trim-action][typed-source][spline][fit-points][polyline][high-origin][trim-two]") {
    const bool pinRow = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_HIGH_ORIGIN_TYPED_ROW");
    bool validRow = false;
    const int requestedRow = qEnvironmentVariableIntValue("LC_OFFSET_TRIM_HIGH_ORIGIN_TYPED_ROW", &validRow);
    REQUIRE_FALSE((pinRow && (!validRow || requestedRow < 0 || requestedRow >= 88)));
    REQUIRE(lc::test::ensureSettings());
    for (const double frame : {1e12, 1e13})
    for (const unsigned sourceFamily : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u})
    for (const bool towardCentre : {false, true})
    for (const bool splineFirst : {false, true}) {
        const bool largestFrame = frame == 1e13;
        const unsigned row = highOriginTypedRow(largestFrame, sourceFamily, towardCentre, splineFirst);
        if (pinRow && row != static_cast<unsigned>(requestedRow)) continue;
        CAPTURE(frame, sourceFamily, towardCentre, splineFirst, row);
        const RS_Vector center{frame, -2 * frame};
        const double scale = largestFrame ? 1e6 : 1e5;
        const double distance = scale * .025;
        Drawing<true> f;
        const double zoom = largestFrame ? 5e-5 : .001;
        f.view.getViewPort()->setSize(640, 480);
        f.view.getViewPort()->setOffsetAndFactor(
            qRound(320.0 - center.x * zoom),
            qRound(240.0 - center.y * zoom), zoom);

        RS_Ellipse seed(nullptr,
            RS_EllipseData{{0, 0}, {2 * scale, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, distance, towardCentre);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);

        RS_Entity* source = nullptr;
        const auto sourceKind = sourceFamily == 0 || sourceFamily == 3 || sourceFamily == 8
            ? LC_OffsetSourceGeometry::Kind::Spline
            : sourceFamily == 1 || sourceFamily == 4 || sourceFamily == 5 ||
                      sourceFamily == 6 || sourceFamily == 7 || sourceFamily == 9 ||
                      sourceFamily == 10
                ? LC_OffsetSourceGeometry::Kind::SplinePoints
                : LC_OffsetSourceGeometry::Kind::Polyline;
        if (sourceFamily == 9 || sourceFamily == 10) {
            LC_SplinePointsData sourceData;
            sourceData.useControlPoints = true;
            sourceData.closed = sourceFamily == 10;
            sourceData.controlPoints = sourceFamily == 10
                ? std::vector<RS_Vector>{
                    center + RS_Vector{-4 * scale, 0}, center + RS_Vector{-2 * scale, 3 * scale},
                    center + RS_Vector{2 * scale, 3 * scale}, center + RS_Vector{4 * scale, 0},
                    center + RS_Vector{2 * scale, -3 * scale}, center + RS_Vector{-2 * scale, -3 * scale}}
                : std::vector<RS_Vector>{
                    center + RS_Vector{-4 * scale, 0}, center + RS_Vector{-2 * scale, 3 * scale},
                    center + RS_Vector{2 * scale, 3 * scale}, center + RS_Vector{4 * scale, 0}};
            source = new LC_SplinePoints(&f.graphic, sourceData);
        } else if (sourceFamily == 1 || sourceFamily == 4 || sourceFamily == 5 ||
            sourceFamily == 6 || sourceFamily == 7) {
            const bool closed = sourceFamily == 4 || sourceFamily == 5 ||
                                sourceFamily == 6 || sourceFamily == 7;
            LC_SplinePointsData sourceData{closed, false};
            if (sourceFamily == 4 || sourceFamily == 6) {
                sourceData.splinePoints = {
                    center + RS_Vector{-4 * scale, 0}, center + RS_Vector{-2 * scale, 3 * scale},
                    center + RS_Vector{2 * scale, 3 * scale}, center + RS_Vector{4 * scale, 0},
                    center + RS_Vector{2 * scale, -3 * scale}, center + RS_Vector{-2 * scale, -3 * scale}};
            } else if (sourceFamily == 5 || sourceFamily == 7) {
                sourceData.splinePoints = {
                    center + RS_Vector{-4 * scale, 0}, center + RS_Vector{-3 * scale, 2.5 * scale},
                    center + RS_Vector{-1 * scale, 3.5 * scale}, center + RS_Vector{2 * scale, 3 * scale},
                    center + RS_Vector{4 * scale, 1 * scale}, center + RS_Vector{3 * scale, -2 * scale},
                    center + RS_Vector{0, -3.5 * scale}, center + RS_Vector{-2 * scale, -2.5 * scale}};
            } else {
                sourceData.splinePoints = {
                    center, center + RS_Vector{.8 * scale, 1.2 * scale},
                    center + RS_Vector{2.2 * scale, .6 * scale}, center + RS_Vector{3 * scale, 0}};
            }
            if (sourceFamily == 6 || sourceFamily == 7) {
                for (auto& fitPoint : sourceData.splinePoints) {
                    fitPoint -= center;
                    fitPoint.rotate(.37);
                    fitPoint += center;
                }
            }
            sourceData.fitTolerance = 1e-3;
            source = new LC_SplinePoints(&f.graphic, sourceData);
        } else if (sourceFamily == 0 || sourceFamily == 3 || sourceFamily == 8) {
            const bool quadratic = sourceFamily == 8;
            RS_SplineData sourceData{quadratic ? 2 : 3, false};
            sourceData.controlPoints = quadratic
                ? std::vector<RS_Vector>{
                    center, center + RS_Vector{1.5 * scale, 2 * scale},
                    center + RS_Vector{3 * scale, 0}}
                : std::vector<RS_Vector>{
                    center, center + RS_Vector{.8 * scale, 1.2 * scale},
                    center + RS_Vector{2.2 * scale, .6 * scale},
                    center + RS_Vector{3 * scale, 0}};
            sourceData.knotslist = quadratic
                ? std::vector<double>{0, 0, 0, 1, 1, 1}
                : std::vector<double>{0, 0, 0, 0, 1, 1, 1, 1};
            sourceData.weights = sourceFamily == 3
                ? std::vector<double>{1, .7, 1.5, 1}
                : std::vector<double>(sourceData.controlPoints.size(), 1.0);
            source = new RS_Spline(&f.graphic, sourceData);
        } else {
            auto* polyline = new RS_Polyline(&f.graphic);
            polyline->addVertex(center);
            polyline->addVertex(center + RS_Vector{scale, 0});
            polyline->addVertex(center + RS_Vector{2 * scale, 0});
            polyline->endPolyline();
            source = polyline;
        }
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);
        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(sourceKind);
        update.use(source);
        lc::test::awaitUpdate(update);
        INFO(f.context.messages.join('\n').toStdString());
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());

        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == sourceKind);
        const double signedDistance = towardCentre ? -distance : distance;
        CHECK(native->sourceDefinition()->signedDistance == signedDistance);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const double parameter = first + (last - first) * .31;
        const double step = (last - first) * 1e-3;
        const RS_Vector intersection = native->getPointAt(parameter);
        RS_Vector tangent = native->getPointAt(parameter + step) -
                            native->getPointAt(parameter - step);
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        RS_Vector cutterDirection{-tangent.y, tangent.x};
        cutterDirection = cutterDirection / cutterDirection.magnitude() *
            (sourceFamily == 4 || sourceFamily == 5 || sourceFamily == 6 || sourceFamily == 7 || sourceFamily == 10
                 ? 8.0 * scale : scale);
        const RS_Vector cutterStart = intersection - cutterDirection;
        const RS_Vector cutterEnd = intersection + cutterDirection;
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{cutterStart, cutterEnd});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(first + (last - first) * .1);
        const RS_Vector cutterPick = intersection + cutterDirection * .65;
        const auto prepared = LC_OffsetCacheTrim::prepare(
            native->getData(), *cutter, {nativePick});
        CAPTURE(prepared.refusal, prepared.rootCount, prepared.fragments.size());
        REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
        REQUIRE(prepared.rootCount >= 1);

        const auto geometryBefore = RS_Spline::geometryFingerprint(native->getData());
        f.action->click(splineFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto undoEpoch = f.graphic.undoStateEpoch();
        const bool traceEnabled = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS");
        PreviewStateSampler previewSampler(LC_ActionModifyTrimTestAccess::worker(*f.action), traceEnabled);
        f.action->hover(splineFirst ? cutterPick : nativePick);
        previewSampler.sample();
        f.action->waitForTrim();
        previewSampler.stop();
        if (traceEnabled)
            qInfo().noquote() << "Trim high-origin preview row=" << row << "elapsed=" << previewSampler.elapsed()
                              << "ms; trace:" << previewSampler.describe();
        INFO("preview diagnostic: " << LC_ActionModifyTrimTestAccess::previewDiagnostic(*f.action).toStdString());
        INFO("preview elapsed=" << previewSampler.elapsed() << "ms; state trace: "
             << previewSampler.describe().toStdString());
        REQUIRE_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == undoEpoch);
        f.action->click(splineFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());

        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{
            RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
            RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        for (std::size_t lane = 0; lane < formats.size(); ++lane) {
            const auto format = formats[lane];
            const bool dwg = format == RS2::FormatDWG ||
                             format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("high-origin-typed-trim-%1-%2-%3-%4-%5")
                    .arg(sourceFamily).arg(largestFrame ? "1e13" : "1e12")
                    .arg(towardCentre ? 1 : 0).arg(splineFirst ? 1 : 0).arg(lane) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader,
                    {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QByteArray output = reader.readAllStandardOutput();
                REQUIRE_FALSE(output.isEmpty());
                QJsonParseError parseError;
                const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
                REQUIRE(parseError.error == QJsonParseError::NoError);
                REQUIRE(document.isObject());
                const QJsonArray entities = document.object().value("OBJECTS").toArray();
                REQUIRE_FALSE(entities.isEmpty());
                bool hasExpectedSourceEntity = false;
                for (const QJsonValue& value : entities) {
                    const QString entity = value.toObject().value("entity").toString();
                    hasExpectedSourceEntity |= sourceFamily == 2
                        ? entity == QLatin1String("LWPOLYLINE") ||
                              entity == QLatin1String("POLYLINE")
                        : entity == QLatin1String("SPLINE");
                }
                CHECK(hasExpectedSourceEntity);
            }
#endif
            const QByteArray odaOutput = qgetenv("LC_OFFSET_ODA_OUTPUT_DIR");
            if (dwg && !odaOutput.isEmpty()) {
                const std::filesystem::path odaDirectory(odaOutput.constData());
                std::filesystem::create_directories(odaDirectory);
                std::filesystem::copy_file(
                    file, odaDirectory / file.filename(),
                    std::filesystem::copy_options::overwrite_existing);
            }
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            const auto expected = live(f.graphic);
            const auto actual = live(reopened);
            REQUIRE(actual.size() == expected.size());
            INFO("expected rtti list: " << expected.front()->rtti() << ","
                 << expected.back()->rtti() << "; reopened rtti list: "
                 << actual.front()->rtti() << "," << actual.back()->rtti());
            CHECK(std::none_of(actual.begin(), actual.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> matched(actual.size(), false);
            for (const auto* expectedEntity : expected) {
                bool found = false;
                for (std::size_t i = 0; i < actual.size(); ++i) {
                    if (matched[i]) continue;
                    if (!sameTrimGeometry(*expectedEntity, *actual[i])) continue;
                    matched[i] = true;
                    found = true;
                    break;
                }
                CAPTURE(format, expectedEntity->rtti());
                CHECK(found);
            }
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == sourceKind);
        if (sourceFamily == 9 || sourceFamily == 10) {
            const auto& restored = std::get<LC_SplinePointsData>(
                native->sourceDefinition()->source.value);
            CHECK(restored.useControlPoints);
            CHECK(restored.controlPoints.size() == (sourceFamily == 10 ? 6 : 4));
            CHECK(restored.closed == (sourceFamily == 10));
        } else if (sourceFamily == 1 || sourceFamily == 4 || sourceFamily == 5 ||
            sourceFamily == 6 || sourceFamily == 7) {
            const auto& restored = std::get<LC_SplinePointsData>(
                native->sourceDefinition()->source.value);
            const std::size_t expectedPointCount = sourceFamily == 4 || sourceFamily == 6 ? 6
                : sourceFamily == 5 || sourceFamily == 7 ? 8 : 4;
            CHECK(restored.splinePoints.size() == expectedPointCount);
            CHECK(restored.closed == (sourceFamily == 4 || sourceFamily == 5 ||
                                      sourceFamily == 6 || sourceFamily == 7));
            CHECK(restored.fitTolerance == 1e-3);
        } else if (sourceFamily == 0 || sourceFamily == 8) {
            CHECK(RS_Spline::geometryFingerprint(native->getData()) == geometryBefore);
        } else if (sourceFamily == 2) {
            const auto& restored = std::get<LC_OffsetPolylineData>(
                native->sourceDefinition()->source.value);
            CHECK(restored.segments.size() == 2);
        } else {
            const auto& restored = std::get<RS_SplineData>(
                native->sourceDefinition()->source.value);
            const std::vector<double> expectedWeights{1, .7, 1.5, 1};
            CHECK(restored.weights == expectedWeights);
        }
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
    }
}

TEST_CASE("T Update from Source preserves ordinary branches for a high-origin polyline corner",
          "[gui][lc-offsetcurve][source-update][typed-source][polyline][high-origin][branches]") {
    REQUIRE(lc::test::ensureSettings());
    const RS_Vector center{1e12, -2e12};
    constexpr double scale = 1e5;
    constexpr double distance = 2500.0;
    for (const bool towardCentre : {false, true})
    for (const bool nativeFirst : {false, true}) {
    CAPTURE(towardCentre, nativeFirst);
    Drawing<true> f;
    RS_Ellipse seed(nullptr,
        RS_EllipseData{{0, 0}, {2 * scale, 0}, 1, 0, .1, false});
    auto initial = LC_OffsetCurve::create(seed, distance, towardCentre);
    REQUIRE(initial);
    auto* previous = initial.entity.release();
    f.graphic.addEntity(previous);

    auto* source = new RS_Polyline(&f.graphic);
    source->addVertex(center);
    source->addVertex(center + RS_Vector{scale, 0});
    source->addVertex(center + RS_Vector{scale, scale});
    source->endPolyline();
    f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity*>{previous}, true);

    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline);
    update.use(source);
    lc::test::awaitUpdate(update);
    INFO(f.context.messages.join('\n').toStdString());
    REQUIRE(update.lastReport().updated == 1);
    REQUIRE(previous->isDeleted());
    CHECK_FALSE(source->isDeleted());

    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(f.graphic)) {
        if (entity->rtti() != RS2::EntityOffsetCurve) continue;
        REQUIRE(native == nullptr);
        native = dynamic_cast<LC_OffsetCurve*>(entity);
    }
    REQUIRE(native);
    REQUIRE(native->hasGeneralizedSourceDefinition());
    REQUIRE(native->sourceDefinition());
    CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Polyline);
    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() >= 3);
    const double start = breaks[0];
    const double end = breaks[1];
    REQUIRE(end > start);
    const double parameter = start + (end - start) * .5;
    const double step = (end - start) * 1e-3;
    const RS_Vector intersection = native->getPointAt(parameter);
    RS_Vector tangent = native->getPointAt(parameter + step) -
                        native->getPointAt(parameter - step);
    REQUIRE(tangent.magnitude() > RS_TOLERANCE);
    tangent /= tangent.magnitude();
    RS_Vector cutterDirection{-tangent.y, tangent.x};
    cutterDirection = cutterDirection / cutterDirection.magnitude() * (distance * 4);
    auto* cutter = new RS_Line(&f.graphic,
        RS_LineData{intersection - cutterDirection, intersection + cutterDirection});
    f.graphic.addEntity(cutter);
    const RS_Vector nativePick = native->getPointAt(start + (end - start) * .1);
    const RS_Vector cutterPick = intersection + cutterDirection * .5;
    const auto prepared = LC_OffsetCacheTrim::prepare(native->getData(), *cutter, {nativePick});
    CAPTURE(prepared.refusal, prepared.rootCount, prepared.fragments.size());
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(prepared.rootCount >= 1);

    f.action->click(nativeFirst ? nativePick : cutterPick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    const auto undoEpoch = f.graphic.undoStateEpoch();
    f.action->hover(nativeFirst ? cutterPick : nativePick);
    f.action->waitForTrim();
    REQUIRE_FALSE(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == undoEpoch);
    f.action->click(nativeFirst ? cutterPick : nativePick);
    REQUIRE(native->isDeleted());
    REQUIRE(cutter->isDeleted());
    CHECK_FALSE(source->isDeleted());

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{
        RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
        RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
    for (std::size_t lane = 0; lane < formats.size(); ++lane) {
        const auto format = formats[lane];
        const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
        const auto file = std::filesystem::path(directory.filePath(
            QStringLiteral("high-origin-polyline-corner-trim-%1-%2-%3")
                .arg(towardCentre ? 1 : 0).arg(nativeFirst ? 1 : 0).arg(lane) +
            (dwg ? ".dwg" : ".dxf")).toStdString());
        REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
        const QByteArray odaOutput = qgetenv("LC_OFFSET_ODA_OUTPUT_DIR");
        if (dwg && !odaOutput.isEmpty()) {
            const std::filesystem::path odaDirectory(odaOutput.constData());
            std::filesystem::create_directories(odaDirectory);
            std::filesystem::copy_file(
                file, odaDirectory / file.filename(),
                std::filesystem::copy_options::overwrite_existing);
        }
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, file, format));
        const auto expected = live(f.graphic);
        const auto actual = live(reopened);
        REQUIRE(actual.size() == expected.size());
        CHECK(std::none_of(actual.begin(), actual.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityOffsetCurve;
        }));
        std::vector<bool> matched(actual.size(), false);
        for (const auto* expectedEntity : expected) {
            bool found = false;
            for (std::size_t i = 0; i < actual.size(); ++i) {
                if (matched[i] || !sameTrimGeometry(*expectedEntity, *actual[i])) continue;
                matched[i] = true;
                found = true;
                break;
            }
            CAPTURE(format, expectedEntity->rtti());
            CHECK(found);
        }
    }
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());
    }
}

TEST_CASE("T Trim trims a high-origin closed polyline cache on both offset sides",
          "[gui][lc-offsetcurve][trim-action][typed-source][polyline][closed][high-origin]") {
    REQUIRE(lc::test::ensureSettings());
    const RS_Vector center{1e12, -2e12};
    constexpr double radius = 1e5;
    constexpr double distance = 2500.0;
    for (const bool towardCentre : {false, true}) {
        CAPTURE(towardCentre);
        Drawing<false> f;
        constexpr double zoom = .001;
        f.view.getViewPort()->setSize(640, 480);
        f.view.getViewPort()->setOffsetAndFactor(
            qRound(320.0 - center.x * zoom),
            qRound(240.0 - center.y * zoom), zoom);
        RS_Ellipse seed(nullptr,
            RS_EllipseData{{0, 0}, {2 * radius, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, distance, towardCentre);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);

        auto* source = new RS_Polyline(&f.graphic);
        source->addVertex(center + RS_Vector{-radius, -radius});
        source->addVertex(center + RS_Vector{radius, -radius});
        source->addVertex(center + RS_Vector{radius, radius});
        source->addVertex(center + RS_Vector{-radius, radius});
        source->setClosed(true);
        source->endPolyline();
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline);
        update.use(source);
        lc::test::awaitUpdate(update);
        INFO(f.context.messages.join('\n').toStdString());
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());

        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double first = breaks.front();
        const double last = breaks.back();
        REQUIRE(last > first);
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{center + RS_Vector{0, -2 * radius},
                        center + RS_Vector{0, 2 * radius}});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(first + (last - first) * .1);
        const RS_Vector cutterPick = center + RS_Vector{0, radius};
        const auto prepared = LC_OffsetCacheTrim::prepare(native->getData(), *cutter, {nativePick});
        CAPTURE(prepared.refusal, prepared.rootCount, prepared.fragments.size());
        REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::None);
        REQUIRE(prepared.rootCount >= 2);
        CHECK_FALSE(source->isDeleted());
        CHECK_FALSE(prepared.fragments.empty());

        RS_SplineData lineCache;
        lineCache.degree = 1;
        lineCache.controlPoints = {cutter->getStartpoint(), cutter->getEndpoint()};
        lineCache.knotslist = {0, 0, 1, 1};
        lineCache.weights = {1, 1};
        const auto reversePrepared = LC_OffsetCacheTrim::prepare(lineCache, *native, {cutterPick});
        CAPTURE(reversePrepared.refusal, reversePrepared.work.failureStage,
                reversePrepared.work.rootRecords, reversePrepared.work.intersectionFailureDepth);
        REQUIRE(reversePrepared.refusal == LC_OffsetCacheTrim::Refusal::None);
        CHECK(reversePrepared.rootCount >= 2);
        CHECK_FALSE(reversePrepared.fragments.empty());

        f.action->click(cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<false>::ChooseTrimEntity);
        const auto undoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(nativePick);
        f.action->waitForTrim();
        REQUIRE_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == undoEpoch);
        f.action->click(nativePick);
        REQUIRE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());

        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{
            RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
            RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
        const auto expectedGeometry = live(f.graphic);
        for (std::size_t lane = 0; lane < formats.size(); ++lane) {
            const auto format = formats[lane];
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("closed-high-origin-trim-%1-%2")
                    .arg(towardCentre ? 1 : 0).arg(lane) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
            const QByteArray odaOutput = qgetenv("LC_OFFSET_ODA_OUTPUT_DIR");
            if (dwg && !odaOutput.isEmpty()) {
                const std::filesystem::path odaDirectory(odaOutput.constData());
                std::filesystem::create_directories(odaDirectory);
                std::filesystem::copy_file(
                    file, odaDirectory / file.filename(),
                    std::filesystem::copy_options::overwrite_existing);
            }
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            const auto reopenedGeometry = live(reopened);
            CHECK(std::none_of(reopenedGeometry.begin(), reopenedGeometry.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            CAPTURE(towardCentre, format);
            CHECK(sameTrimGeometrySet(expectedGeometry, reopenedGeometry));
        }
    }
}

TEST_CASE("T Trim Two trims a high-origin closed polyline cache across its cutter seam",
          "[gui][lc-offsetcurve][trim-action][typed-source][polyline][closed][high-origin][trim-two]"
          "[offset-trim-profile-closed-seam]") {
    REQUIRE(lc::test::ensureSettings());
    const double baseRadius = 1e5;
    constexpr double distance = 2500.0;
    const bool isolateFailure = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_SEAM_REPRO");
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_SEAM_PROFILE");
    bool profileValid = true;
    const int requestedProfile = pinProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CLOSED_SEAM_PROFILE", &profileValid)
        : 0;
    REQUIRE(profileValid);
    REQUIRE_FALSE((pinProfile && isolateFailure));
    using Profile = std::tuple<double, double, bool, int, double, double>;
    const std::array<Profile, 38> profileRows{{
        {0.0, 1.0, false, 0, 1.0, 1.0}, {.37, 1.0, false, 0, 1.0, 1.0},
        {0.0, .7, false, 0, 1.0, 1.0}, {.37, .7, false, 0, 1.0, 1.0},
        {0.0, 1.0, true, 0, 1.0, 1.0}, {.37, .7, true, 0, 1.0, 10.0},
        {0.0, 1.0, false, 1, 1.0, 1.0},
        {0.0, 1.0, false, 2, 1.0, 1.0}, {0.0, 1.0, false, 3, 1.0, 1.0},
        {0.0, 1.0, false, 4, 1.0, 1.0}, {.37, 1.0, false, 4, 1.0, 10.0},
        {0.0, 1.0, false, 5, 1.0, 1.0},
        {.37, .7, false, 1, 1.7, 1.0}, {.37, .7, false, 3, .6, 1.0},
        {.37, .7, false, 5, 1.7, 1.0},
        {.37, .7, false, 1, 1.0, .001},
        {.37, .7, false, 1, 1.0, 10.0},
        {.9, .7, false, 2, .6, 10.0},
        {.37, .7, false, 3, 1.0, 10.0},
        {.37, 1.0, false, 7, 1.0, 10.0},
        {.37, 1.0, false, 0, 1.0, 10.0},
        {0.0, 1.0, false, 5, 1.7, 10.0},
        {0.0, 1.0, false, 6, 1.0, 1.0},
        {.37, 1.0, false, 6, 1.0, 10.0},
        {0.0, 1.0, false, 7, 1.0, 1.0},
        {.37, 1.0, false, 7, 1.0, 1.0},
        {.9, .7, false, 7, 1.0, 1.0},
        {.37, 1.0, false, 7, 1.0, 10.0},
        {.37, 1.0, false, 7, .6, 1.0},
        {.37, 1.0, false, 7, 1.7, 1.0},
        {.37, 1.0, false, 8, 1.0, 1.0},
        {.37, 1.0, false, 8, 1.0, 10.0},
        {.9, .7, false, 8, 1.0, 1.0},
        {.9, .7, false, 8, .6, 1.0},
        {.9, .7, false, 8, 1.7, 1.0},
        {.9, .7, false, 8, 1.7, 10.0},
        {.37, 1.0, false, 8, .6, 1.0},
        {.37, 1.0, false, 8, 1.7, 1.0}}};
    const int profileIndex = pinProfile ? requestedProfile : GENERATE(range(0, 38));
    REQUIRE(profileIndex >= 0);
    REQUIRE(profileIndex < static_cast<int>(profileRows.size()));
    const auto& profiles = profileRows.at(static_cast<std::size_t>(profileIndex));
    CAPTURE(profileIndex);
    const double rotation = std::get<0>(profiles);
    const double verticalRatio = std::get<1>(profiles);
    const bool bulged = std::get<2>(profiles);
    const int topology = std::get<3>(profiles);
    const double scale = std::get<4>(profiles);
    const double originScale = std::get<5>(profiles);
    if (isolateFailure && !(rotation == .37 && verticalRatio == .7 && !bulged &&
                            topology == 1 && scale == 1.7 && originScale == 1.0)) return;
    const double radius = baseRadius * scale;
    const RS_Vector center{1e12 * originScale, -2e12 * originScale};
    const double cosine = std::cos(rotation), sine = std::sin(rotation);
    const auto world = [&](double x, double y) {
        return center + RS_Vector{cosine * x - sine * y, sine * x + cosine * y};
    };
    CAPTURE(rotation, verticalRatio, bulged, topology, scale, originScale);
    for (const bool towardCentre : {false, true}) {
        if (isolateFailure && towardCentre) continue;
        for (const bool nativeFirst : {false, true}) {
            if (isolateFailure && nativeFirst) continue;
            CAPTURE(towardCentre, nativeFirst);
            Drawing<true> f;
            constexpr double zoom = .00005;
            f.view.getViewPort()->setSize(640, 480);
            f.view.getViewPort()->setOffsetAndFactor(
                qRound(320.0 - center.x * zoom),
                qRound(240.0 - center.y * zoom), zoom);
            RS_Ellipse seed(nullptr,
                RS_EllipseData{{0, 0}, {2 * radius, 0}, 1, 0, .1, false});
            auto initial = LC_OffsetCurve::create(seed, distance, towardCentre);
            REQUIRE(initial);
            auto* previous = initial.entity.release();
            f.graphic.addEntity(previous);

            auto* source = new RS_Polyline(&f.graphic);
            const double bulge = bulged ? std::tan(3.14159265358979323846 / 8.0) : 0.0;
            if (topology == 1 || topology == 4) {
                source->addVertex(world(-radius, -radius * verticalRatio));
                source->addVertex(world(radius, -radius * verticalRatio));
                source->addVertex(world(radius, 0));
                source->addVertex(world(0, 0));
                source->addVertex(world(0, radius * verticalRatio));
                source->addVertex(world(-radius, radius * verticalRatio));
            } else if (topology == 2) {
                source->addVertex(world(radius, -radius * verticalRatio));
                source->addVertex(world(-radius, -radius * verticalRatio));
                source->addVertex(world(-radius, 0));
                source->addVertex(world(0, 0));
                source->addVertex(world(0, radius * verticalRatio));
                source->addVertex(world(radius, radius * verticalRatio));
            } else if (topology == 3) {
                source->addVertex(world(-radius, -radius * verticalRatio));
                source->addVertex(world(radius, -radius * verticalRatio));
                source->addVertex(world(radius, .25 * radius * verticalRatio));
                source->addVertex(world(.3 * radius, .25 * radius * verticalRatio));
                source->addVertex(world(.3 * radius, radius * verticalRatio));
                source->addVertex(world(-radius, radius * verticalRatio));
            } else if (topology == 5) {
                source->addVertex(world(-radius, -radius * verticalRatio));
                source->addVertex(world(radius, -radius * verticalRatio));
                source->addVertex(world(radius, radius * verticalRatio));
                source->addVertex(world(radius / 3, radius * verticalRatio));
                source->addVertex(world(radius / 3, -radius / 3 * verticalRatio));
                source->addVertex(world(-radius / 3, -radius / 3 * verticalRatio));
                source->addVertex(world(-radius / 3, radius * verticalRatio));
                source->addVertex(world(-radius, radius * verticalRatio));
            } else if (topology == 6) {
                source->addVertex(world(-radius, -radius * verticalRatio));
                source->addVertex(world(radius, -radius * verticalRatio));
                source->addVertex(world(radius, radius * verticalRatio));
                source->addVertex(world(.6 * radius, radius * verticalRatio));
                source->addVertex(world(.6 * radius, -.25 * radius * verticalRatio));
                source->addVertex(world(.3 * radius, -.25 * radius * verticalRatio));
                source->addVertex(world(.3 * radius, radius * verticalRatio));
                source->addVertex(world(-.3 * radius, radius * verticalRatio));
                source->addVertex(world(-.3 * radius, -.25 * radius * verticalRatio));
                source->addVertex(world(-.6 * radius, -.25 * radius * verticalRatio));
                source->addVertex(world(-.6 * radius, radius * verticalRatio));
                source->addVertex(world(-radius, radius * verticalRatio));
            } else if (topology == 7 || topology == 8) {
                const double mirror = topology == 8 ? -1.0 : 1.0;
                source->addVertex(world(mirror * -radius, -radius * verticalRatio));
                source->addVertex(world(mirror * radius, -radius * verticalRatio));
                source->addVertex(world(mirror * radius, radius * verticalRatio));
                source->addVertex(world(mirror * .7 * radius, radius * verticalRatio));
                source->addVertex(world(mirror * .7 * radius, -.5 * radius * verticalRatio));
                source->addVertex(world(mirror * .2 * radius, -.5 * radius * verticalRatio));
                source->addVertex(world(mirror * .2 * radius, radius * verticalRatio));
                source->addVertex(world(mirror * -.2 * radius, radius * verticalRatio));
                source->addVertex(world(mirror * -.2 * radius, -.5 * radius * verticalRatio));
                source->addVertex(world(mirror * -.7 * radius, -.5 * radius * verticalRatio));
                source->addVertex(world(mirror * -.7 * radius, radius * verticalRatio));
                source->addVertex(world(mirror * -radius, radius * verticalRatio));
            } else {
                source->addVertex(world(-radius, -radius * verticalRatio), bulge);
                source->addVertex(world(radius, -radius * verticalRatio), bulge);
                source->addVertex(world(radius, radius * verticalRatio), bulge);
                source->addVertex(world(-radius, radius * verticalRatio), bulge);
            }
            source->setClosed(true);
            source->endPolyline();
            f.graphic.addEntity(source);
            f.graphic.select(QList<RS_Entity*>{previous}, true);

            UpdateSourceProbe update(&f.context);
            update.init(0);
            update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline);
            update.use(source);
            lc::test::awaitUpdate(update);
            REQUIRE(update.lastReport().updated == 1);
            REQUIRE(previous->isDeleted());

            LC_OffsetCurve* native = nullptr;
            for (auto* entity : live(f.graphic)) {
                if (entity->rtti() != RS2::EntityOffsetCurve) continue;
                REQUIRE(native == nullptr);
                native = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            REQUIRE(native);
            const auto breaks = native->getBreakParameters();
            REQUIRE(breaks.size() >= 2);
            const RS_Vector nativePick = native->getPointAt(
                breaks.front() + (breaks.back() - breaks.front()) * .1);
            const bool horizontalCutter = topology >= 4;
            const double cutterX = topology == 1 ? -.5 * radius : topology == 2 ? .5 * radius :
                                   topology == 3 ? .65 * radius : 0;
            const double cutterY = topology == 4 ? .5 * radius * verticalRatio :
                                   topology == 7 || topology == 8
                                       ? -.25 * radius * verticalRatio : 0;
            auto* cutter = new RS_Line(&f.graphic, horizontalCutter
                ? RS_LineData{world(-2 * radius, cutterY), world(2 * radius, cutterY)}
                : RS_LineData{world(cutterX, -2 * radius), world(cutterX, 2 * radius)});
            f.graphic.addEntity(cutter);
            const RS_Vector cutterPick = horizontalCutter
                ? world(topology == 5 ? -.65 * radius : topology == 6 ? -.8 * radius :
                        topology == 7 ? -.85 * radius : topology == 8 ? .85 * radius :
                        -.5 * radius, cutterY)
                : world(cutterX, radius);
            RS_SplineData cutterCache;
            cutterCache.degree = 1;
            cutterCache.controlPoints = {cutter->getStartpoint(), cutter->getEndpoint()};
            cutterCache.knotslist = {0, 0, 1, 1};
            cutterCache.weights = {1, 1};
            const auto nativeFirstPrepared = LC_OffsetCacheTrim::prepare(
                native->getData(), *cutter, {nativePick});
            const auto lineFirstPrepared = LC_OffsetCacheTrim::prepare(
                cutterCache, *native, {cutterPick});
            CAPTURE(nativeFirstPrepared.refusal, nativeFirstPrepared.work.failureStage,
                    nativeFirstPrepared.rootCount, lineFirstPrepared.refusal,
                    lineFirstPrepared.work.failureStage, lineFirstPrepared.rootCount);
            REQUIRE(nativeFirstPrepared.refusal == LC_OffsetCacheTrim::Refusal::None);
            CHECK(nativeFirstPrepared.rootCount >= 2);
            if (topology == 5) { CHECK(nativeFirstPrepared.rootCount == 4); }
            if (topology == 6 || topology == 7 || topology == 8) {
                const bool nativeTargetHasSixRoots = towardCentre == (topology == 8);
                CHECK(nativeFirstPrepared.rootCount == (nativeTargetHasSixRoots ? 6 : 2));
            }
            REQUIRE(lineFirstPrepared.refusal == LC_OffsetCacheTrim::Refusal::None);
            CHECK(lineFirstPrepared.rootCount >= 2);
            if (topology == 5) { CHECK(lineFirstPrepared.rootCount == 4); }
            if (topology == 6 || topology == 7 || topology == 8) {
                CHECK(lineFirstPrepared.rootCount == 6);
            }

            const auto firstPick = nativeFirst ? nativePick : cutterPick;
            const auto secondPick = nativeFirst ? cutterPick : nativePick;
            f.action->click(firstPick);
            REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
            const auto undoEpoch = f.graphic.undoStateEpoch();
            f.action->hover(secondPick);
            const auto preview = trimPreview(*f.action->m_preview);
            REQUIRE_FALSE(preview.empty());
            CHECK_FALSE(native->isDeleted());
            CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == undoEpoch);

            f.action->click(secondPick);
            REQUIRE(native->isDeleted());
            REQUIRE(cutter->isDeleted());
            CHECK_FALSE(source->isDeleted());
            const auto output = live(f.graphic);
            CHECK(std::none_of(output.begin(), output.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<std::string> committedPreviewEntities;
            for (const auto* entity : output) {
                if (entity != source && (entity->rtti() == RS2::EntitySpline ||
                    entity->rtti() == RS2::EntityArc || entity->rtti() == RS2::EntityEllipse)) {
                    committedPreviewEntities.push_back(trimGeometry(*entity));
                }
            }
            CHECK(committedPreviewEntities == preview);
            REQUIRE(f.graphic.undo());
            CHECK_FALSE(native->isDeleted());
            CHECK_FALSE(cutter->isDeleted());
            CHECK_FALSE(source->isDeleted());
            REQUIRE(f.graphic.redo());
            CHECK(native->isDeleted());
            CHECK(cutter->isDeleted());
            CHECK_FALSE(source->isDeleted());

            QTemporaryDir directory;
            REQUIRE(directory.isValid());
            const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14,
                RS2::FormatDXFRW2000, RS2::FormatDWG, RS2::FormatDXFRW2018,
                RS2::FormatDWG2018}};
            const auto expectedGeometry = live(f.graphic);
            for (std::size_t lane = 0; lane < formats.size(); ++lane) {
                const auto format = formats[lane];
                const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
                const std::filesystem::path file(directory.filePath(
                    QStringLiteral("closed-high-origin-trim-two-%1-%2-%3-%4-%5-%6-%7-%8-%9")
                        .arg(towardCentre ? 1 : 0).arg(nativeFirst ? 1 : 0)
                        .arg(qRound(rotation * 100)).arg(qRound(verticalRatio * 100))
                        .arg(bulged ? 1 : 0).arg(topology).arg(qRound(scale * 100))
                        .arg(qRound(originScale * 1000)).arg(lane) +
                    (dwg ? ".dwg" : ".dxf")).toStdString());
                REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
                const QByteArray odaOutput = qgetenv("LC_OFFSET_ODA_OUTPUT_DIR");
                if (dwg && !odaOutput.isEmpty()) {
                    const std::filesystem::path odaDirectory(odaOutput.constData());
                    std::filesystem::create_directories(odaDirectory);
                    std::filesystem::copy_file(file, odaDirectory / file.filename(),
                        std::filesystem::copy_options::overwrite_existing);
                }
                RS_Graphic reopened;
                REQUIRE(lc::test::importDrawing(reopened, file, format));
                const auto reopenedGeometry = live(reopened);
                CHECK(sameTrimGeometrySet(expectedGeometry, reopenedGeometry));
            }
        }
    }
}
