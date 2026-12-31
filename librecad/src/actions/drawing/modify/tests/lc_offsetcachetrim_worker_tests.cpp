/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The asynchronous Trim worker: request building, preparation and consumption.

#include "lc_offsetcachetrim_action_fixture.h"

TEST_CASE("Prepared trim consumption matches synchronous output attributes and every work counter",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    LC_StoredCacheTrimOptions options;
    const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
    const auto request = cacheTrimJob(f.graphic, *native, *cutter, {2, 0}, *limits);
    const auto completion = joinedTrimWorker(request);
    WorkerTrimBatch expected, actual;
    const auto synchronous = RS_Modification::trimStoredCache(f.graphic, *native, {2, 0}, *cutter, {0, .3}, false,
        expected.value, options);
    REQUIRE(synchronous.result);
    LC_StoredCacheTrimCompletions received{request, *completion};
    received.publicationUndoEpoch = f.graphic.undoStateEpoch();
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *cutter, {0, .3}, false,
        actual.value, received, options);
    REQUIRE(result.result); sameTrimWork(result.cacheWork, synchronous.cacheWork);
    CHECK(result.nativeDemotions == synchronous.nativeDemotions);
    CHECK(result.intersection1 == synchronous.intersection1); CHECK(result.intersection2 == synchronous.intersection2);
    sameTrimOutputs(actual.value, expected.value);
    for (const auto* output : actual.value.entitiesToAdd) plain(*output, *native);
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Stored trim request builder matches original inputs and binds the second job to joined work",
          "[lc-offsetcurve][trim-action][trim-worker-request]") {
    Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    LC_StoredCacheTrimOptions options;
    const trimWorkerRequest::Token token{1, 3, 17, qint64(f.graphic.undoStateEpoch())};
    for (bool nativeFirst : {false, true}) {
        RS_Entity& a = nativeFirst ? static_cast<RS_Entity&>(*native) : *ordinary;
        RS_Entity& b = nativeFirst ? static_cast<RS_Entity&>(*ordinary) : *native;
        const RS_Vector ap = nativeFirst ? RS_Vector{2, 0} : RS_Vector{0, .3};
        const RS_Vector bp = nativeFirst ? RS_Vector{0, .3} : RS_Vector{2, 0};
        auto first = RS_Modification::storedCacheTrimRequest(a, ap, b, bp, true, token, options.kernel);
        REQUIRE(first); REQUIRE(std::holds_alternative<trimWorkerRequest::TrimCache>(first->operation));
        auto completion = joinedTrimWorker(*first);
        auto nextToken = token; ++nextToken.requestId;
        auto second = RS_Modification::storedCacheTrimRequest(a, ap, b, bp, true, nextToken,
            options.kernel, first.get(), completion.get());
        REQUIRE(second);
        auto remaining = RS_Modification::storedCacheTrimRemainingLimits(options.kernel, completion.get()); REQUIRE(remaining);
        auto expected = cacheTrimJob(f.graphic, b, a, bp, *remaining, 2);
        CHECK(trimWorkerRequest::encode(*second) == trimWorkerRequest::encode(expected));
        auto changed = *first; std::get<trimWorkerRequest::TrimCache>(changed.operation).pick.worldPoint.x += 1;
        CHECK_FALSE(RS_Modification::storedCacheTrimRequest(a, ap, b, bp, true, nextToken,
            options.kernel, &changed, completion.get()));
        CHECK_FALSE(RS_Modification::storedCacheTrimRequest(a, ap, b, bp, false, nextToken,
            options.kernel, first.get(), completion.get()));
        CHECK_FALSE(RS_Modification::storedCacheTrimRequest(a, ap, b, bp, true, token,
            options.kernel, first.get(), completion.get()));
        CHECK_FALSE(RS_Modification::storedCacheTrimRequest(a, ap, b, bp, true, nextToken,
            options.kernel, first.get(), nullptr));
    }
}

TEST_CASE("Stored trim preparation owns complete joined sequences without exposing a prefix",
          "[lc-offsetcurve][trim-action][trim-worker-preparation]") {
    Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    LC_StoredCacheTrimOptions options;
    const trimWorkerRequest::Token token{1, 3, 17, qint64(f.graphic.undoStateEpoch())};
    LC_StoredCacheTrimPreparation preparation(*native, {2, 0}, *ordinary, {0, .3}, true, options.kernel);
    CHECK_FALSE(preparation.ready()); CHECK_FALSE(preparation.completions(f.graphic.undoStateEpoch()));
    auto firstRequest = preparation.request(token); REQUIRE(firstRequest);
    CHECK_FALSE(preparation.request(token));
    auto wrongRequest = *firstRequest; ++wrongRequest.token.requestId;
    auto wrong = joinedTrimWorker(wrongRequest);
    CHECK_FALSE(preparation.accept(std::move(wrong))); CHECK_FALSE(preparation.ready());
    auto first = joinedTrimWorker(*firstRequest); REQUIRE(preparation.accept(std::move(first)));
    CHECK_FALSE(preparation.ready()); CHECK_FALSE(preparation.completions(f.graphic.undoStateEpoch()));
    auto nextToken = token; ++nextToken.requestId;
    auto secondRequest = preparation.request(nextToken); REQUIRE(secondRequest);
    auto second = joinedTrimWorker(*secondRequest); REQUIRE(preparation.accept(std::move(second)));
    REQUIRE(preparation.ready()); CHECK_FALSE(preparation.request(nextToken));
    auto received = preparation.completions(f.graphic.undoStateEpoch()); REQUIRE(received);
    WorkerTrimBatch expected, actual;
    const auto sync = RS_Modification::trimStoredCache(f.graphic, *native, {2, 0}, *ordinary, {0, .3}, true,
        expected.value, options);
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *ordinary, {0, .3}, true,
        actual.value, *received, options);
    REQUIRE(sync.result); REQUIRE(result.result); sameTrimWork(result.cacheWork, sync.cacheWork);
    sameTrimOutputs(actual.value, expected.value);
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Stored trim preparation completes a conic pair with one matched job",
          "[lc-offsetcurve][trim-action][trim-worker-preparation]") {
    Drawing<true> f; auto* native = addNative(f.graphic);
    auto* circle = new RS_Circle(&f.graphic, RS_CircleData{{1, 0}, 2}); f.graphic.addEntity(circle);
    LC_StoredCacheTrimOptions options;
    LC_StoredCacheTrimPreparation preparation(*native, {2, 0}, *circle, {-1, 0}, true, options.kernel);
    auto request = preparation.request({1, 3, 17, qint64(f.graphic.undoStateEpoch())}); REQUIRE(request);
    REQUIRE(std::holds_alternative<trimWorkerRequest::TrimConic>(request->operation));
    auto completion = joinedTrimWorker(*request); REQUIRE(preparation.accept(std::move(completion)));
    REQUIRE(preparation.ready()); auto received = preparation.completions(f.graphic.undoStateEpoch()); REQUIRE(received);
    CHECK(received->secondRequest == nullptr); CHECK(received->second == nullptr);
    WorkerTrimBatch actual;
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *circle, {-1, 0}, true,
        actual.value, *received, options);
    CHECK(result.result); CHECK(result.nativeDemotions == 1); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Stored trim preparation completes one-sided cache trim with one matched job",
          "[lc-offsetcurve][trim-action][trim-worker-preparation]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    LC_StoredCacheTrimOptions options;
    LC_StoredCacheTrimPreparation preparation(*native, {2, 0}, *cutter, {0, .3}, false, options.kernel);
    auto request = preparation.request({1, 3, 17, qint64(f.graphic.undoStateEpoch())}); REQUIRE(request);
    REQUIRE(std::holds_alternative<trimWorkerRequest::TrimCache>(request->operation));
    auto completion = joinedTrimWorker(*request); REQUIRE(preparation.accept(std::move(completion)));
    REQUIRE(preparation.ready()); auto received = preparation.completions(f.graphic.undoStateEpoch()); REQUIRE(received);
    CHECK(received->secondRequest == nullptr); CHECK(received->second == nullptr);
    WorkerTrimBatch actual;
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *cutter, {0, .3}, false,
        actual.value, *received, options);
    CHECK(result.result); CHECK(result.nativeDemotions == 1); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Stored trim preparation retains a first-job refusal without starting a second job",
          "[lc-offsetcurve][trim-action][trim-worker-preparation]") {
    Drawing<true> f; auto* native = addNative(f.graphic);
    auto* distant = new RS_Line(&f.graphic, RS_Vector{-3, 100}, RS_Vector{3, 100}); f.graphic.addEntity(distant);
    LC_StoredCacheTrimOptions options;
    LC_StoredCacheTrimPreparation preparation(*native, {2, 0}, *distant, {0, 100}, true, options.kernel);
    auto request = preparation.request({1, 3, 17, qint64(f.graphic.undoStateEpoch())}); REQUIRE(request);
    auto completion = joinedTrimWorker(*request); REQUIRE(preparation.accept(std::move(completion)));
    REQUIRE(preparation.ready()); CHECK_FALSE(preparation.request({2, 3, 17, qint64(f.graphic.undoStateEpoch())}));
    auto received = preparation.completions(f.graphic.undoStateEpoch()); REQUIRE(received);
    WorkerTrimBatch actual;
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *distant, {0, 100}, true,
        actual.value, *received, options);
    CHECK_FALSE(result.result); CHECK(result.cacheRefusal == LC_OffsetCacheTrim::Refusal::NoUsableRoots);
    CHECK(actual.value.entitiesToAdd.empty()); CHECK(actual.value.entitiesToDelete.empty()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Async trim worker owns detached inputs and returns only a complete joined sequence",
          "[lc-offsetcurve][trim-action][trim-worker-async]") {
    Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    const auto copy = [](RS_Entity* source) { std::unique_ptr<RS_Entity> value(source->clone()); value->setParent(nullptr); return value; };
    LC_OffsetTrimWorker worker; std::optional<LC_OffsetTrimWorker::Outcome> outcome;
    int ticks = 0; QTimer heartbeat; QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start(0);
    LC_StoredCacheTrimOptions options;
    REQUIRE(worker.start(copy(native), {2, 0}, copy(ordinary), {0, .3}, true, options.kernel, 17,
        qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { outcome.emplace(std::move(value)); }));
    CHECK(f.graphic.count() == 2); CHECK_FALSE(canUndo(f.graphic));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome && elapsed.elapsed() < 35000) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(outcome.has_value());
    heartbeat.stop(); CHECK(ticks > 0); REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::Completed);
    REQUIRE(outcome->clientStatus); CHECK(*outcome->clientStatus == LC_OffsetWorkerClient::Status::Completed);
    REQUIRE(outcome->prepared); CHECK(outcome->prepared->target().getParent() == nullptr);
    CHECK(outcome->prepared->target().getLayer(false) == nullptr);
    auto received = outcome->prepared->completions(f.graphic.undoStateEpoch()); REQUIRE(received);
    REQUIRE(received->second); WorkerTrimBatch actual, expected;
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *ordinary, {0, .3}, true,
        actual.value, *received, options);
    const auto sync = RS_Modification::trimStoredCache(f.graphic, *native, {2, 0}, *ordinary, {0, .3}, true,
        expected.value, options);
    REQUIRE(result.result); REQUIRE(sync.result); sameTrimOutputs(actual.value, expected.value);
    sameTrimWork(result.cacheWork, sync.cacheWork); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Native Trim action commits asynchronously with a responsive event loop",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit]") {
    Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    f.action->click({2, 0});
    int ticks = 0; QTimer heartbeat; QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start(0);
    f.action->clickAsync({0, .3}); REQUIRE(f.action->pending());
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    f.action->waitForTrim(); heartbeat.stop(); CHECK(ticks > 0);
    REQUIRE(native->isDeleted()); REQUIRE(ordinary->isDeleted());
    REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
    CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo()); CHECK(native->isDeleted()); CHECK(ordinary->isDeleted());
}

TEST_CASE("Native Trim catches unknown option exceptions without mutation and recovers",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit][exception]") {
    {
        Drawing<true> f;
        auto* native = addNative(f.graphic);
        auto* ordinary = line(f.graphic);
        const auto nativeBefore = trimGeometry(*native);
        const auto ordinaryBefore = trimGeometry(*ordinary);
        const auto undoEpoch = f.graphic.undoStateEpoch();

        f.action->click({2, 0});
        f.action->onOptionsRead = [] { throw 17; };
        f.action->click({0, .3});

        CHECK_FALSE(f.action->pending());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(ordinary->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*ordinary) == ordinaryBefore);
        CHECK(f.graphic.undoStateEpoch() == undoEpoch);
        REQUIRE(f.context.messages.size() == 1);
        CHECK(f.context.messages.front().contains(
            "Offset cache trim preparation failed"));
    }
    {
        Drawing<false> f;
        auto* native = addNative(f.graphic);
        auto* limit = line(f.graphic);
        const auto nativeBefore = trimGeometry(*native);
        const auto limitBefore = trimGeometry(*limit);
        const auto undoEpoch = f.graphic.undoStateEpoch();

        f.action->click({-2.8, .3});
        f.action->onOptionsRead = [] { throw 17; };
        f.action->hover({2, 0});

        CHECK_FALSE(f.action->pending());
        CHECK(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(limit->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*limit) == limitBefore);
        CHECK(f.graphic.undoStateEpoch() == undoEpoch);
        CHECK(f.context.messages.empty());

        f.action->onOptionsRead = {};
        f.action->hover({2, 0});
        CHECK_FALSE(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(limit->isDeleted());
    }
}

TEST_CASE("Native Trim preview supersedes an earlier hover and matches the final commit",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
    f.action->click({-2.8, .3});
    int ticks = 0; QTimer heartbeat; QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; }); heartbeat.start(0);
    f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending());
    f.action->hoverAsync({-2, 0}); REQUIRE(f.action->pending());
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    f.action->waitForTrim(); heartbeat.stop(); CHECK(ticks > 0);
    const auto preview = trimPreview(*f.action->m_preview); REQUIRE_FALSE(preview.empty());
    WorkerTrimBatch expected;
    const auto synchronous = RS_Modification::trimStoredCache(f.graphic, *native, {-2, 0}, *limit, {-2.8, .3}, false, expected.value);
    REQUIRE(synchronous.result);
    std::vector<std::string> expectedGeometry;
    for (auto* entity : std::as_const(expected.value.entitiesToAdd)) expectedGeometry.push_back(trimGeometry(*entity));
    CHECK(preview == expectedGeometry);
    f.action->click({-2, 0}); REQUIRE(native->isDeleted());
    std::vector<std::string> committed;
    for (auto* entity : live(f.graphic)) if (entity != limit) committed.push_back(trimGeometry(*entity));
    CHECK(committed == preview); REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted());
}

TEST_CASE("Native context-target preview seals a nested limit and cancels on replacement",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][nested][asan]") {
    for (unsigned removal = 0; removal < 6; ++removal) {
        CAPTURE(removal);
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = polylineLimit(f.graphic, false);
        limit->setLayer(f.graphic.getActiveLayer());
        f.action->contextTarget(native, {2, 0});
        f.action->hoverAsync({-2.8, .3}); REQUIRE(f.action->pending());
        if (removal) {
            if (removal == 1) REQUIRE(limit->removeEntity(limit->entityAt(0)));
            else if (removal == 2) REQUIRE(f.graphic.removeEntity(limit));
            else if (removal == 3) limit->entityAt(0)->move({0, .1});
            else if (removal == 4) limit->setVisible(false);
            else f.graphic.getActiveLayer()->freeze(true);
            f.action->waitForTrim(); CHECK(f.action->m_preview->isEmpty());
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        } else {
            f.action->waitForTrim(); const auto preview = trimPreview(*f.action->m_preview); REQUIRE_FALSE(preview.empty());
            f.action->click({-2.8, .3}); REQUIRE(native->isDeleted());
            std::vector<std::string> committed;
            for (auto* entity : live(f.graphic)) if (entity != limit) committed.push_back(trimGeometry(*entity));
            CHECK(committed == preview); REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted());
        }
    }
}

TEST_CASE("Native Trim preview cancels on Escape and suppresses late delivery on destruction",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][lifetime][asan]") {
    SECTION("Escape and retry") {
        Drawing<false> f; auto* native = addNative(f.graphic); line(f.graphic);
        f.action->click({-2.8, .3}); f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending());
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier); f.action->keyPressEvent(&escape);
        CHECK_FALSE(f.action->pending()); CHECK(f.action->m_preview->isEmpty()); CHECK_FALSE(canUndo(f.graphic));
        f.action->hover({2, 0}); CHECK_FALSE(trimPreview(*f.action->m_preview).empty()); CHECK_FALSE(native->isDeleted());
    }
    SECTION("action") {
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
        f.action->click({-2.8, .3}); f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending());
        f.action.reset();
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 150) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
    SECTION("document") {
        Drawing<false> f; f.action.reset();
        auto document = std::make_unique<RS_Graphic>(); document->initForNewDocument();
        f.view.setDocument(document.get()); f.context.setDocumentAndView(document.get(), &f.view);
        f.action = std::make_unique<CacheTrim<false>>(&f.context);
        addNative(*document); line(*document);
        f.action->click({-2.8, .3}); f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending());
        document.reset(); CHECK(f.action->isFinished()); CHECK_FALSE(f.action->pending());
        f.action.reset(); f.view.setDocument(&f.graphic); f.context.setDocumentAndView(&f.graphic, &f.view);
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 150) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    }
}

TEST_CASE("Native Trim public mouse move tolerates action destruction during preview admission",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][lifetime][asan]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
    f.view.getViewPort()->setSize(640, 480); f.view.getViewPort()->setOffsetAndFactor(192, 240, 64);
    f.action->init(0); f.action->click({-2.8, .3});
    f.action->onOptionsRead = [&] { f.action.reset(); };
    const QPointF pos(f.view.getViewPort()->toGuiX(2), f.view.getViewPort()->toGuiY(0));
    QMouseEvent event(QEvent::MouseMove, pos, pos, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    auto* action = f.action.get(); action->mouseMoveEvent(&event);
    CHECK_FALSE(f.action); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Native Trim preview rechecks sources after option callbacks",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][stale][asan]") {
    SECTION("hovered target removed") {
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
        f.action->click({-2.8, .3});
        f.action->onOptionsRead = [&] { REQUIRE(f.graphic.removeEntity(native)); };
        f.action->hoverAsync({2, 0});
        CHECK_FALSE(f.action->pending()); CHECK(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
    SECTION("nested limit removed") {
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = polylineLimit(f.graphic, false);
        f.action->contextTarget(native, {2, 0});
        f.action->onOptionsRead = [&] { REQUIRE(limit->removeEntity(limit->entityAt(0))); };
        f.action->hoverAsync({-2.8, .3});
        CHECK_FALSE(f.action->pending()); CHECK(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
    SECTION("source changed without undo") {
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
        f.action->click({-2.8, .3});
        f.action->onOptionsRead = [&] { limit->move({0, .1}); };
        f.action->hoverAsync({2, 0});
        CHECK_FALSE(f.action->pending()); CHECK(trimPreview(*f.action->m_preview).empty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
}

TEST_CASE("Native Trim commit rejects source changes from option callbacks before publication",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit][stale]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* target = line(f.graphic);
    f.action->click({2, 0});
    f.action->onOptionsRead = [&] { target->move({0, .1}); };
    f.action->clickAsync({0, .3});
    CHECK_FALSE(f.action->pending()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(target->isDeleted());
    CHECK_FALSE(canUndo(f.graphic)); REQUIRE(f.context.messages.size() == 1);
    CHECK(f.context.messages.front().contains("nothing changed"));
}

TEST_CASE("Native Trim preview clears a refused worker result and recovers",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][refusal]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
    f.action->click({-2.8, .3}); f.action->options.kernel.maxBoxPairs = 0;
    f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending()); f.action->waitForTrim();
    CHECK(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    CHECK(f.context.messages.isEmpty());
    f.action->options = {}; f.action->hover({2, 0});
    CHECK_FALSE(trimPreview(*f.action->m_preview).empty()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Native Trim preview discards undrawn private content on cancellation",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][stale]") {
    Drawing<false> f; addNative(f.graphic); auto* limit = line(f.graphic);
    f.action->click({-2.8, .3});
    f.action->m_preview->addEntity(new RS_Line(nullptr, {10, 10}, {11, 10}));
    f.action->guardedHoverAsync({2, 0}); REQUIRE(f.action->pending());
    limit->move({0, .1}); f.action->waitForTrim();
    CHECK(f.action->m_preview->isEmpty()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Native Trim preview cancels after action and document changes",
          "[gui][lc-offsetcurve][trim-action][trim-worker-preview][stale]") {
    for (unsigned change = 0; change < 5; ++change) {
        CAPTURE(change);
        Drawing<false> f; auto* native = addNative(f.graphic); auto* limit = line(f.graphic);
        f.action->click({-2.8, .3}); f.action->hoverAsync({2, 0}); REQUIRE(f.action->pending());
        if (change == 0) {
            const auto before = limit->getStartpoint(); limit->move({0, .1});
            REQUIRE(limit->getStartpoint() != before);
        }
        else if (change == 1) RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {native}, true);
        else if (change == 2) f.view.getViewPort()->setOffsetAndFactor(100, 100, 3);
        else if (change == 3) f.action->options.maxOutputEntities = 1;
        else f.action->togglePreviewRefs();
        f.action->waitForTrim(); CHECK(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        CHECK(f.context.messages.isEmpty());
    }
}

TEST_CASE("Native Trim action refuses changed inputs while a worker is pending",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit][stale]") {
    for (unsigned change = 0; change < 6; ++change) {
        CAPTURE(change);
        Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
        native->setLayer(f.graphic.getActiveLayer()); ordinary->setLayer(f.graphic.getActiveLayer());
        f.action->click({2, 0}); f.action->clickAsync({0, .3}); REQUIRE(f.action->pending());
        const auto epoch = f.graphic.undoStateEpoch();
        if (change == 0) ordinary->move({0, .1});
        else if (change == 1) RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {ordinary}, true);
        else if (change == 2) f.view.getViewPort()->setOffsetAndFactor(100, 100, 3);
        else if (change == 3) f.action->options.maxOutputEntities = 1;
        else if (change == 4) f.graphic.getActiveLayer()->lock(true);
        else *native->getDrwExtData()[1]->content.s = "changed";
        f.action->waitForTrim();
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        CHECK(f.graphic.undoStateEpoch() == epoch);
        REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("nothing changed"));
    }
}

TEST_CASE("Native Trim action cancels a pending worker and can retry",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit][cancel]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
    f.action->click({2, 0}); f.action->clickAsync({0, .3}); REQUIRE(f.action->pending());
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier); f.action->keyPressEvent(&escape);
    CHECK_FALSE(f.action->pending()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
    CHECK_FALSE(canUndo(f.graphic));
    f.action->click({0, .3}); REQUIRE(ordinary->isDeleted()); CHECK_FALSE(native->isDeleted());
    REQUIRE(f.graphic.undo()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("Native Trim action reaps a killed real helper and retries",
          "[gui][lc-offsetcurve][trim-action][trim-worker-action-fault]") {
    trimActionWorkerFailure(false, false); trimActionWorkerFailure(true, false);
}

TEST_CASE("Trim profile preview limits cover the shared deadline and each worker request",
          "[lc-offsetcurve][trim-worker-two-stage-diagnostics][trim-profile-deadline]") {
    using Limits = LC_OffsetWorkerClient::Deadlines;
    const std::pair<qint64, qint64> cases[] = {
        {-1, Limits::preview}, {0, Limits::preview}, {1, Limits::preview},
        {5000, 5000}, {60000, Limits::commit}
    };
    for (const auto& [requested, expected] : cases) {
        CAPTURE(requested);
        Drawing<true> f;
        LC_ActionModifyTrimTestAccess::applyProfilePreviewTimeout(*f.action, requested);
        const auto [shared, client] = LC_OffsetTrimWorkerTestAccess::previewDeadlines(
            LC_ActionModifyTrimTestAccess::worker(*f.action));
        CHECK(shared == expected);
        CHECK(client == expected);
    }
}

#ifdef Q_OS_UNIX
TEST_CASE("Native Trim action reaps a stopped helper after its deadline and retries",
          "[gui][lc-offsetcurve][trim-action][trim-worker-action-fault][timeout]") {
    trimActionWorkerFailure(false, true); trimActionWorkerFailure(true, true);
}

TEST_CASE("Trim Two preview cancels and recovers when the second worker times out",
          "[gui][lc-offsetcurve][trim-worker-two-stage-timeout]") {
    Drawing<true> f;
    auto* native = addNative(f.graphic);
    auto* ordinary = line(f.graphic);
    f.action->click({2, 0});
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    const auto epoch = f.graphic.undoStateEpoch();
    const auto fingerprint = RS_Spline::geometryFingerprint(native->getData());
    auto& worker = LC_ActionModifyTrimTestAccess::worker(*f.action);
    unsigned started = 0;
    pid_t secondChild = 0;
    bool stopped = false;
    LC_OffsetTrimWorkerTestAccess::onStarted(worker, [&](QProcess&) {
        ++started;
        LC_OffsetTrimWorkerTestAccess::onStarted(worker, [&](QProcess& process) {
            ++started;
            secondChild = static_cast<pid_t>(process.processId());
            stopped = secondChild > 0 && ::kill(secondChild, SIGSTOP) == 0;
        });
    });
    f.action->hoverAsync({0, .3});
    f.action->waitForTrim();
    REQUIRE(started == 2);
    REQUIRE(stopped);
    CHECK(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(ordinary->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == epoch);
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == fingerprint);
    CHECK(f.context.messages.isEmpty());
    QElapsedTimer reap; reap.start();
    while (worker.busy() && reap.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE_FALSE(worker.busy());
    errno = 0;
    CHECK(::kill(secondChild, 0) == -1);
    CHECK(errno == ESRCH);
    CHECK(f.action->m_preview->isEmpty());

    LC_OffsetTrimWorkerTestAccess::previewDeadline(worker, LC_OffsetWorkerClient::Deadlines::commit);
    LC_ActionModifyTrimTestAccess::previewDeadline(*f.action, LC_OffsetWorkerClient::Deadlines::commit);
    f.action->hover({0, .3});
    CHECK_FALSE(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(ordinary->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == epoch);
}

TEST_CASE("Trim worker reports request progress on second-stage timeouts",
          "[lc-offsetcurve][trim-worker-two-stage-diagnostics]") {
    const bool clientTimeout = GENERATE(false, true);
    CAPTURE(clientTimeout);
    Drawing<true> f;
    auto* native = addNative(f.graphic);
    auto* cutter = line(f.graphic);
    const auto copy = [](RS_Entity* source) {
        std::unique_ptr<RS_Entity> value(source->clone());
        value->setParent(nullptr);
        return value;
    };
    LC_OffsetTrimWorker worker;
    LC_OffsetTrimWorkerTestAccess::previewDeadline(worker, clientTimeout ? 10000 : 5000);
    LC_OffsetTrimWorkerTestAccess::clientPreviewDeadline(worker, clientTimeout ? 3000 : 10000);
    unsigned started = 0;
    pid_t secondChild = 0;
    bool stopped = false;
    LC_OffsetTrimWorkerTestAccess::onStarted(worker, [&](QProcess&) {
        ++started;
        LC_OffsetTrimWorkerTestAccess::onStarted(worker, [&](QProcess& process) {
            ++started;
            secondChild = static_cast<pid_t>(process.processId());
            stopped = secondChild > 0 && ::kill(secondChild, SIGSTOP) == 0;
        });
    });
    LC_StoredCacheTrimOptions options;
    std::optional<LC_OffsetTrimWorker::Outcome> outcome;
    REQUIRE(worker.start(copy(native), {2, 0}, copy(cutter), {0, .3}, true,
        options.kernel, 17, qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Preview,
        [&](LC_OffsetTrimWorker::Outcome value) { outcome.emplace(std::move(value)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome && elapsed.elapsed() < 15000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE(outcome.has_value());
    INFO("status=" << int(outcome->status)
         << " client=" << (outcome->clientStatus ? int(*outcome->clientStatus) : -1)
         << " submitted=" << outcome->requestsSubmitted
         << " outcomes=" << outcome->outcomesReceived
         << " elapsed=" << outcome->elapsedMilliseconds
         << " diagnostics=" << outcome->diagnostics.toStdString());
    REQUIRE(started == 2);
    REQUIRE(stopped);
    CHECK(outcome->status == LC_OffsetTrimWorker::Status::TimedOut);
    CHECK(outcome->requestsSubmitted == 2);
    CHECK(outcome->outcomesReceived == (clientTimeout ? 2u : 1u));
    REQUIRE(outcome->clientStatus);
    CHECK(*outcome->clientStatus == (clientTimeout ? LC_OffsetWorkerClient::Status::TimedOut
                                                   : LC_OffsetWorkerClient::Status::Completed));
    CHECK(outcome->elapsedMilliseconds >= (clientTimeout ? 3000 : 5000));
    CHECK_FALSE(outcome->prepared);
    while (worker.busy() && elapsed.elapsed() < 20000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE_FALSE(worker.busy());
    errno = 0;
    CHECK(::kill(secondChild, 0) == -1);
    CHECK(errno == ESRCH);
    outcome.reset();
    REQUIRE(worker.start(copy(native), {2, 0}, copy(cutter), {0, .3}, true,
        options.kernel, 18, qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { outcome.emplace(std::move(value)); }));
    elapsed.restart();
    while (!outcome && elapsed.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QThread::msleep(1);
    }
    REQUIRE(outcome.has_value());
    CHECK(outcome->status == LC_OffsetTrimWorker::Status::Completed);
    CHECK(outcome->requestsSubmitted == 2);
    CHECK(outcome->outcomesReceived == 2);
    CHECK(outcome->prepared);
}

#endif
TEST_CASE("Native Trim action suppresses late delivery after action or document destruction",
          "[gui][lc-offsetcurve][trim-action][trim-worker-commit][lifetime][asan]") {
    SECTION("action") {
        Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
        f.action->click({2, 0}); f.action->clickAsync({0, .3}); REQUIRE(f.action->pending());
        f.action.reset();
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 150) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
    SECTION("document") {
        Drawing<true> f; f.action.reset();
        auto document = std::make_unique<RS_Graphic>(); document->initForNewDocument();
        f.view.setDocument(document.get()); f.context.setDocumentAndView(document.get(), &f.view);
        f.action = std::make_unique<CacheTrim<true>>(&f.context);
        addNative(*document); line(*document);
        f.action->click({2, 0}); f.action->clickAsync({0, .3}); REQUIRE(f.action->pending());
        document.reset(); CHECK(f.action->isFinished()); CHECK_FALSE(f.action->pending());
        f.action.reset(); f.view.setDocument(&f.graphic); f.context.setDocumentAndView(&f.graphic, &f.view);
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 150) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    }
}

TEST_CASE("Async trim worker consumes sealed detached limit snapshots",
          "[lc-offsetcurve][trim-action][trim-worker-async][trim-sources]") {
    Drawing<false> f; auto* native = addNative(f.graphic);
    auto limit = std::make_unique<RS_Line>(nullptr, RS_Vector{-3, .3}, RS_Vector{3, .3});
    auto inputs = LC_OffsetCreationSources::captureDetachedLimit(f.graphic, *native, *limit); REQUIRE(inputs);
    LC_OffsetTrimWorker worker; LC_StoredCacheTrimOptions options;
    std::optional<LC_OffsetTrimWorker::Outcome> outcome;
    REQUIRE(worker.start(inputs->cloneWorkerSource(0), {2, 0}, inputs->cloneWorkerSource(1), {0, .3},
        false, options.kernel, 17, qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { outcome.emplace(std::move(value)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome && elapsed.elapsed() < 35000) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(outcome.has_value());
    REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::Completed); REQUIRE(outcome->prepared);
    CHECK(outcome->requestsSubmitted == 1);
    CHECK(outcome->outcomesReceived == 1);
    REQUIRE(inputs->matchesDetached(f.graphic, limit.get()));
    auto receipt = outcome->prepared->completions(f.graphic.undoStateEpoch()); REQUIRE(receipt);
    WorkerTrimBatch actual, expected;
    const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *limit, {0, .3},
        false, actual.value, *receipt, options);
    const auto synchronous = RS_Modification::trimStoredCache(f.graphic, *native, {2, 0}, *limit, {0, .3},
        false, expected.value, options);
    REQUIRE(result.result); REQUIRE(synchronous.result); sameTrimOutputs(actual.value, expected.value);
    sameTrimWork(result.cacheWork, synchronous.cacheWork); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Async trim worker cancels without delivery and recovers after a shared deadline",
          "[lc-offsetcurve][trim-action][trim-worker-async][timeout]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    const auto copy = [](RS_Entity* source) { std::unique_ptr<RS_Entity> value(source->clone()); value->setParent(nullptr); return value; };
    LC_OffsetTrimWorker worker; LC_StoredCacheTrimOptions options;
    std::optional<LC_OffsetTrimWorker::Outcome> outcome; int deliveries = 0;
    const auto start = [&] { return worker.start(copy(native), {2, 0}, copy(cutter), {0, .3}, false, options.kernel,
        17, qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { ++deliveries; outcome.emplace(std::move(value)); }); };
    const auto wait = [&](const std::function<bool()>& ready) {
        QElapsedTimer elapsed; elapsed.start();
        while (!ready() && elapsed.elapsed() < 35000) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        REQUIRE(ready());
    };
    REQUIRE(start()); wait([&] { return LC_OffsetTrimWorkerTestAccess::processRunning(worker) || bool(outcome); });
    REQUIRE(LC_OffsetTrimWorkerTestAccess::processRunning(worker));
    worker.cancel(); wait([&] { return !worker.busy(); }); CHECK(deliveries == 0);
    LC_OffsetTrimWorkerTestAccess::deadline(worker, 500); REQUIRE(start());
    wait([&] { return LC_OffsetTrimWorkerTestAccess::processRunning(worker) || bool(outcome); });
    REQUIRE(LC_OffsetTrimWorkerTestAccess::processRunning(worker)); QThread::msleep(600);
    wait([&] { return bool(outcome); }); REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::TimedOut);
    CHECK_FALSE(outcome->prepared); CHECK(deliveries == 1); outcome.reset();
    LC_OffsetTrimWorkerTestAccess::deadline(worker, LC_OffsetWorkerClient::Deadlines::commit);
    REQUIRE(start()); wait([&] { return bool(outcome); }); REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::Completed);
    REQUIRE(outcome->prepared); CHECK(deliveries == 2); CHECK(f.graphic.count() == 2); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Async trim worker survives source-document death and suppresses delivery after owner death",
          "[lc-offsetcurve][trim-action][trim-worker-async][lifetime][asan]") {
    REQUIRE(lc::test::application());
    auto graphic = std::make_unique<RS_Graphic>(); graphic->initForNewDocument();
    auto* native = addNative(*graphic); auto* cutter = line(*graphic);
    const auto copy = [](RS_Entity* source) { std::unique_ptr<RS_Entity> value(source->clone()); value->setParent(nullptr); return value; };
    auto worker = std::make_unique<LC_OffsetTrimWorker>(); LC_StoredCacheTrimOptions options;
    std::optional<LC_OffsetTrimWorker::Outcome> outcome; int deliveries = 0;
    REQUIRE(worker->start(copy(native), {2, 0}, copy(cutter), {0, .3}, false, options.kernel,
        17, qint64(graphic->undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { ++deliveries; outcome.emplace(std::move(value)); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!LC_OffsetTrimWorkerTestAccess::clientBusy(*worker) && elapsed.elapsed() < 35000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1);
    }
    REQUIRE(LC_OffsetTrimWorkerTestAccess::clientBusy(*worker));
    SECTION("document dies") {
        graphic.reset();
        while (!outcome && elapsed.elapsed() < 35000) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        REQUIRE(outcome.has_value());
        REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::Completed); REQUIRE(outcome->prepared);
        CHECK(outcome->prepared->target().getParent() == nullptr);
        CHECK(outcome->prepared->target().getLayer(false) == nullptr); CHECK(deliveries == 1);
    }
    SECTION("worker dies") {
        worker.reset();
        QElapsedTimer settle; settle.start();
        while (settle.elapsed() < 100) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
        CHECK(deliveries == 0); CHECK_FALSE(outcome); CHECK(graphic->count() == 2); CHECK_FALSE(canUndo(*graphic));
    }
}

TEST_CASE("Async trim worker can be destroyed by its completion callback",
          "[lc-offsetcurve][trim-action][trim-worker-async][lifetime][asan]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    const auto copy = [](RS_Entity* source) { std::unique_ptr<RS_Entity> value(source->clone()); value->setParent(nullptr); return value; };
    auto worker = std::make_unique<LC_OffsetTrimWorker>(); LC_StoredCacheTrimOptions options;
    std::optional<LC_OffsetTrimWorker::Outcome> outcome;
    REQUIRE(worker->start(copy(native), {2, 0}, copy(cutter), {0, .3}, false, options.kernel,
        17, qint64(f.graphic.undoStateEpoch()), LC_OffsetWorkerClient::Mode::Commit,
        [&](LC_OffsetTrimWorker::Outcome value) { outcome.emplace(std::move(value)); worker.reset(); }));
    QElapsedTimer elapsed; elapsed.start();
    while (!outcome && elapsed.elapsed() < 35000) { QCoreApplication::processEvents(QEventLoop::AllEvents); QThread::msleep(1); }
    REQUIRE(outcome.has_value());
    CHECK_FALSE(worker); REQUIRE(outcome->status == LC_OffsetTrimWorker::Status::Completed);
    REQUIRE(outcome->prepared); CHECK(outcome->prepared->ready()); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("Prepared nonconic Trim Two uses two original operands and the exact shared remaining limits",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* native = addNative(f.graphic); auto* ordinary = line(f.graphic);
        RS_Entity& a = nativeFirst ? static_cast<RS_Entity&>(*native) : *ordinary;
        RS_Entity& b = nativeFirst ? static_cast<RS_Entity&>(*ordinary) : *native;
        const RS_Vector ap = nativeFirst ? RS_Vector{2, 0} : RS_Vector{0, .3};
        const RS_Vector bp = nativeFirst ? RS_Vector{0, .3} : RS_Vector{2, 0};
        LC_StoredCacheTrimOptions options;
        const auto initial = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(initial);
        const auto firstRequest = cacheTrimJob(f.graphic, a, b, ap, *initial);
        const auto first = joinedTrimWorker(firstRequest);
        const auto remaining = RS_Modification::storedCacheTrimRemainingLimits(options.kernel, first.get()); REQUIRE(remaining);
        CHECK(remaining->maxBoxPairs < initial->maxBoxPairs);
        CHECK(remaining->maxInputRecords < initial->maxInputRecords);
        const auto secondRequest = cacheTrimJob(f.graphic, b, a, bp, *remaining, 2);
        const auto second = joinedTrimWorker(secondRequest);
        WorkerTrimBatch expected, actual;
        const auto sync = RS_Modification::trimStoredCache(f.graphic, a, ap, b, bp, true, expected.value, options);
        REQUIRE(sync.result);
        LC_StoredCacheTrimCompletions received{firstRequest, *first, &secondRequest, second.get(),
            f.graphic.undoStateEpoch()};
        const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, a, ap, b, bp, true, actual.value, received, options);
        REQUIRE(result.result); sameTrimWork(result.cacheWork, sync.cacheWork);
        sameTrimOutputs(actual.value, expected.value); CHECK(result.nativeDemotions == 1);

        // A missing second result or a second query with fresh full caps cannot
        // be replaced by a parent-side numeric retry or a first-side publication.
        for (bool missing : {false, true}) {
            auto wrongRequest = cacheTrimJob(f.graphic, b, a, bp, *initial, 2);
            std::unique_ptr<LC_OffsetWorkerCompletion> wrong;
            if (!missing) wrong = joinedTrimWorker(wrongRequest);
            LC_StoredCacheTrimCompletions rejected{firstRequest, *first,
                missing ? nullptr : &wrongRequest, wrong.get(), f.graphic.undoStateEpoch()};
            WorkerTrimBatch refused;
            const auto no = RS_Modification::trimStoredCachePrepared(f.graphic, a, ap, b, bp, true, refused.value, rejected, options);
            CHECK_FALSE(no.result); CHECK(no.cacheRefusal == LC_OffsetCacheTrim::Refusal::InvalidInput);
            CHECK(no.trimmed1 == nullptr); CHECK(no.trimmed2 == nullptr);
            CHECK(refused.value.entitiesToAdd.empty()); CHECK(refused.value.entitiesToDelete.empty());
            sameTrimWork(no.cacheWork, std::get<LC_OffsetCacheTrim::Result>(first->reply().result).work);
        }
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
    }
}

TEST_CASE("Prepared conic Trim Two consumes one paired op3 result in either operand order",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* circle = new RS_Circle(&f.graphic, RS_CircleData{{1, 0}, 2}); f.graphic.addEntity(circle);
        LC_StoredCacheTrimOptions options;
        const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
        trimWorkerRequest::Request request;
        request.token = {1, 3, 17, qint64(f.graphic.undoStateEpoch())};
        request.operation = trimWorkerRequest::TrimConic{native->getData(), circle->getData(), {{-1, 0}},
            LC_OffsetCacheTrim::Pick{{2, 0}}, *limits};
        const auto completion = joinedTrimWorker(request);
        CHECK_FALSE(RS_Modification::storedCacheTrimRemainingLimits(options.kernel, completion.get()));
        WorkerTrimBatch expected, actual;
        RS_Entity& a = nativeFirst ? static_cast<RS_Entity&>(*native) : *circle;
        RS_Entity& b = nativeFirst ? static_cast<RS_Entity&>(*circle) : *native;
        const RS_Vector ap = nativeFirst ? RS_Vector{2, 0} : RS_Vector{-1, 0};
        const RS_Vector bp = nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0};
        const auto sync = RS_Modification::trimStoredCache(f.graphic, a, ap, b, bp, true, expected.value, options);
        REQUIRE(sync.result);
        LC_StoredCacheTrimCompletions received{request, *completion};
        received.publicationUndoEpoch = f.graphic.undoStateEpoch();
        const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, a, ap, b, bp, true, actual.value, received, options);
        REQUIRE(result.result); sameTrimWork(result.cacheWork, sync.cacheWork); sameTrimOutputs(actual.value, expected.value);
        REQUIRE(result.trimmed1); REQUIRE(result.trimmed2); CHECK(result.nativeDemotions == 1);
    }
}

TEST_CASE("Prepared trim consumes all conic operand modes without changing the paired query shape",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    for (unsigned kind = 0; kind < 4; ++kind) for (unsigned mode = 0; mode < 4; ++mode) {
        CAPTURE(kind, mode);
        Drawing<true> f; auto* native = addNative(f.graphic);
        std::unique_ptr<RS_Entity> value;
        if (kind == 0) value = std::make_unique<RS_Circle>(nullptr, RS_CircleData{{1, 0}, 2});
        if (kind == 1) value = std::make_unique<RS_Arc>(nullptr, RS_ArcData{{1, 0}, 2, .5, 5.8, false});
        if (kind >= 2) value = std::make_unique<RS_Ellipse>(nullptr,
            RS_EllipseData{{1, 0}, {2, 0}, .75, kind == 2 ? 0. : .5, kind == 2 ? 0. : 5.8, false});
        auto* conic = value.release(); f.graphic.addEntity(conic);
        conic->setUserDefVar("ordinary-trim", "retained");
        const bool both = mode >= 2, nativeFirst = mode == 0 || mode == 2;
        RS_Entity& a = nativeFirst ? static_cast<RS_Entity&>(*native) : *conic;
        RS_Entity& b = nativeFirst ? *conic : static_cast<RS_Entity&>(*native);
        const RS_Vector ap = nativeFirst ? RS_Vector{2, 0} : RS_Vector{-1, 0};
        const RS_Vector bp = nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0};
        LC_StoredCacheTrimOptions options;
        const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
        auto request = cacheTrimJob(f.graphic, *native, *conic, {2, 0}, *limits);
        if (mode != 0) request.operation = trimWorkerRequest::TrimConic{native->getData(),
            workerTrimCutter(*conic), {{-1, 0}}, both ? std::optional<LC_OffsetCacheTrim::Pick>{{{2, 0}}} : std::nullopt,
            *limits};
        const auto built = RS_Modification::storedCacheTrimRequest(a, ap, b, bp, both, request.token, options.kernel);
        REQUIRE(built); CHECK(trimWorkerRequest::encode(*built) == trimWorkerRequest::encode(request));
        const auto completion = joinedTrimWorker(request);
        WorkerTrimBatch expected, actual;
        const auto sync = RS_Modification::trimStoredCache(f.graphic, a, ap, b, bp, both, expected.value, options);
        REQUIRE(sync.result);
        LC_StoredCacheTrimCompletions received{request, *completion, nullptr, nullptr, f.graphic.undoStateEpoch()};
        const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, a, ap, b, bp, both,
            actual.value, received, options);
        REQUIRE(result.result); sameTrimWork(result.cacheWork, sync.cacheWork);
        sameTrimOutputs(actual.value, expected.value);
        CHECK(result.nativeDemotions == sync.nativeDemotions);
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(conic->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        for (const auto* output : actual.value.entitiesToAdd) {
            CHECK_FALSE(dynamic_cast<const LC_OffsetCurve*>(output));
            CHECK(output->getUserDefVar("ordinary-trim") ==
                (output->rtti() == RS2::EntitySpline ? QString{} : QStringLiteral("retained")));
        }
    }
}

TEST_CASE("Prepared trim consumes original ordinary spline and double native operands in either order",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    for (bool secondNative : {false, true}) for (bool nativeFirst : {false, true}) for (bool both : {false, true}) {
        CAPTURE(secondNative, nativeFirst, both);
        Drawing<true> f; auto* native = addNative(f.graphic);
        RS_Entity* other;
        if (secondNative) other = addNative(f.graphic, 1);
        else {
            RS_SplineData data{1, false}; data.controlPoints = {{-3, .3}, {3, .3}};
            data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
            other = new RS_Spline(&f.graphic, data); f.graphic.addEntity(other);
        }
        RS_Entity& a = nativeFirst ? static_cast<RS_Entity&>(*native) : *other;
        RS_Entity& b = nativeFirst ? *other : static_cast<RS_Entity&>(*native);
        const RS_Vector np = secondNative ? RS_Vector{-2, 0} : RS_Vector{2, 0};
        const RS_Vector op = secondNative ? RS_Vector{3, 0} : RS_Vector{0, .3};
        const RS_Vector ap = nativeFirst ? np : op, bp = nativeFirst ? op : np;
        LC_StoredCacheTrimOptions options;
        const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
        const auto firstRequest = cacheTrimJob(f.graphic, a, b, ap, *limits);
        const auto first = joinedTrimWorker(firstRequest);
        std::optional<trimWorkerRequest::Request> secondRequest;
        std::unique_ptr<LC_OffsetWorkerCompletion> second;
        if (both) {
            const auto remaining = RS_Modification::storedCacheTrimRemainingLimits(options.kernel, first.get());
            REQUIRE(remaining); secondRequest = cacheTrimJob(f.graphic, b, a, bp, *remaining, 2);
            second = joinedTrimWorker(*secondRequest);
        }
        WorkerTrimBatch expected, actual;
        const auto sync = RS_Modification::trimStoredCache(f.graphic, a, ap, b, bp, both, expected.value, options);
        REQUIRE(sync.result);
        LC_StoredCacheTrimCompletions received{firstRequest, *first,
            secondRequest ? &*secondRequest : nullptr, second.get(), f.graphic.undoStateEpoch()};
        const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, a, ap, b, bp, both,
            actual.value, received, options);
        REQUIRE(result.result); sameTrimWork(result.cacheWork, sync.cacheWork); sameTrimOutputs(actual.value, expected.value);
        CHECK(result.nativeDemotions == sync.nativeDemotions);
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(other->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
}

TEST_CASE("Prepared trim refuses mismatched retained requests live inputs picks limits and publication epoch",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    Drawing<false> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    LC_StoredCacheTrimOptions options;
    const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
    const auto request = cacheTrimJob(f.graphic, *native, *cutter, {2, 0}, *limits);
    const auto completion = joinedTrimWorker(request);
    for (unsigned defect = 0; defect < 7; ++defect) {
        CAPTURE(defect);
        auto retained = request; auto currentOptions = options; RS_Vector pick{2, 0};
        if (defect == 0) ++retained.token.requestId;
        if (defect == 1) std::get<trimWorkerRequest::TrimCache>(retained.operation).cache.weights[0] = 2;
        if (defect == 2) pick.x = 1.9;
        if (defect == 3) --currentOptions.kernel.maxBoxPairs;
        if (defect == 4) { cutter->setStartpoint({-4, .3}); cutter->setEndpoint({4, .3}); }
        if (defect == 6) std::get<trimWorkerRequest::TrimCache>(retained.operation).cache.controlPoints[0].z = -0.0;
        LC_StoredCacheTrimCompletions received{retained, *completion};
        received.publicationUndoEpoch = f.graphic.undoStateEpoch() + (defect == 5 ? 1 : 0);
        auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{8, 0}, RS_Vector{9, 0});
        LC_DocumentModificationBatch batch; batch.add(prefix.get()); batch.remove(cutter);
        const auto adds = batch.entitiesToAdd, removes = batch.entitiesToDelete;
        const auto no = RS_Modification::trimStoredCachePrepared(f.graphic, *native, pick, *cutter, {0, .3}, false,
            batch, received, currentOptions);
        CHECK_FALSE(no.result); CHECK(no.cacheRefusal == LC_OffsetCacheTrim::Refusal::InvalidInput);
        CHECK(no.trimmed1 == nullptr); CHECK(no.trimmed2 == nullptr); CHECK(no.nativeDemotions == 0);
        CHECK(batch.entitiesToAdd == adds); CHECK(batch.entitiesToDelete == removes);
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
        cutter->setStartpoint({-3, .3}); cutter->setEndpoint({3, .3});
    }
}

TEST_CASE("Prepared trim retains entered refusal work and never submits a missing second query",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    Drawing<true> f; auto* native = addNative(f.graphic); auto* cutter = line(f.graphic);
    LC_StoredCacheTrimOptions options; options.kernel.maxBoxPairs = 0;
    const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
    const auto request = cacheTrimJob(f.graphic, *native, *cutter, {2, 0}, *limits);
    const auto completion = joinedTrimWorker(request);
    const auto& prepared = std::get<LC_OffsetCacheTrim::Result>(completion->reply().result);
    REQUIRE(prepared.refusal == LC_OffsetCacheTrim::Refusal::LimitExceeded);
    CHECK_FALSE(RS_Modification::storedCacheTrimRemainingLimits(options.kernel, completion.get()));
    LC_StoredCacheTrimCompletions received{request, *completion};
    received.publicationUndoEpoch = f.graphic.undoStateEpoch();
    WorkerTrimBatch pending;
    const auto no = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *cutter, {0, .3}, true,
        pending.value, received, options);
    CHECK_FALSE(no.result); CHECK(no.cacheRefusal == prepared.refusal);
    sameTrimWork(no.cacheWork, prepared.work);
    CHECK(pending.value.entitiesToAdd.empty()); CHECK(pending.value.entitiesToDelete.empty());
}

TEST_CASE("Prepared trim preserves final native seals and late cancellation after a real ordinary getter",
          "[lc-offsetcurve][trim-action][trim-worker-consumption]") {
    for (unsigned mode = 0; mode < 3; ++mode) {
        CAPTURE(mode);
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* ordinary = new AllNativeClosureLine(&f.graphic); f.graphic.addEntity(ordinary);
        LC_StoredCacheTrimOptions options;
        auto cancelled = std::make_shared<std::atomic_bool>(false); options.cancellation.requested = cancelled;
        const auto limits = RS_Modification::storedCacheTrimRemainingLimits(options.kernel); REQUIRE(limits);
        const auto firstRequest = cacheTrimJob(f.graphic, *native, *ordinary, {2, 0}, *limits);
        const auto first = joinedTrimWorker(firstRequest);
        const auto remaining = RS_Modification::storedCacheTrimRemainingLimits(options.kernel, first.get()); REQUIRE(remaining);
        const auto secondRequest = cacheTrimJob(f.graphic, *ordinary, *native, {0, .3}, *remaining, 2);
        const auto second = joinedTrimWorker(secondRequest);
        LC_StoredCacheTrimCompletions received{firstRequest, *first, &secondRequest, second.get(),
            f.graphic.undoStateEpoch()};
        std::size_t lastRead;
        {
            WorkerTrimBatch probe; ordinary->startReads = 0;
            const auto positive = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *ordinary, {0, .3},
                true, probe.value, received, options);
            REQUIRE(positive.result); lastRead = ordinary->startReads; REQUIRE(lastRead > 0);
        }
        unsigned fired = 0; ordinary->startReads = 0; ordinary->callbackAt = lastRead;
        ordinary->onFinalRead = [&] {
            ++fired;
            if (mode == 1) {
                native->delUserDefVar("trim-foreign");
                native->setUserDefVar("trim-foreign", "late prepared mutation");
            }
            if (mode == 2) cancelled->store(true, std::memory_order_relaxed);
        };
        WorkerTrimBatch pending;
        const auto result = RS_Modification::trimStoredCachePrepared(f.graphic, *native, {2, 0}, *ordinary, {0, .3},
            true, pending.value, received, options);
        REQUIRE(fired == 1); CHECK(ordinary->startReads == lastRead);
        if (mode == 1) REQUIRE(native->getUserDefVar("trim-foreign") == "late prepared mutation");
        CHECK(result.result == (mode == 0));
        if (mode != 0) {
            CHECK(result.trimmed1 == nullptr); CHECK(result.trimmed2 == nullptr);
            CHECK(pending.value.entitiesToAdd.empty()); CHECK(pending.value.entitiesToDelete.empty());
            CHECK(result.cacheRefusal == (mode == 2 ? LC_OffsetCacheTrim::Refusal::Cancelled :
                LC_OffsetCacheTrim::Refusal::UnsupportedLayout));
        }
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ordinary->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    }
}
