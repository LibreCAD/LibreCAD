/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trim actions on native offset caches: publication, refusals, previews, undo and polyline roots.

#include "lc_offsetcachetrim_action_fixture.h"

TEST_CASE("Trim preview diagnostic trace is bounded and deduplicates states",
          "[lc-offsetcurve][trim-diagnostic]") {
    PreviewStateTrace trace;
    trace.record(0, false, false, -1);
    trace.record(1, false, false, -1);
    trace.record(2, true, true, int(QProcess::Starting));
    CHECK(trace.describe() == QStringLiteral(
        "0ms worker=0 client=0 process=-1; 2ms worker=1 client=1 process=1"));
    for (int i = 0; i < 40; ++i)
        trace.record(i + 3, true, bool(i % 2), int(QProcess::Running));
    CHECK(trace.describe().endsWith(QStringLiteral("; truncated")));
    CHECK(trace.describe().count(QStringLiteral("ms worker=")) == 32);
}

TEST_CASE("High-origin typed Trim profile rows cover every tuple once",
          "[lc-offsetcurve][trim-diagnostic][high-origin-profile]") {
    std::array<bool, 88> seen{};
    for (const bool largestFrame : {false, true})
    for (unsigned family = 0; family < 11; ++family)
    for (const bool towardCentre : {false, true})
    for (const bool splineFirst : {false, true}) {
        const auto row = highOriginTypedRow(largestFrame, family, towardCentre, splineFirst);
        REQUIRE(row < seen.size());
        CHECK_FALSE(seen[row]);
        seen[row] = true;
    }
    CHECK(std::all_of(seen.begin(), seen.end(), [](bool value) { return value; }));
}

TEST_CASE("T actions trim a native owner rather than its generated chord with one undo", "[lc-offsetcurve][trim-action]") {
    Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic);
    auto* layer = new RS_Layer("TrimOwner"); f.graphic.addLayer(layer); source->setLayer(layer);
    source->setPen(RS_Pen{RS_Color{20, 80, 120}, RS2::Width07, RS2::DashLine});
    const auto stamp = RS_Spline::geometryFingerprint(source->getData());
    f.action->click({-2.8, .3}); REQUIRE(f.action->getStatus() == CacheTrim<false>::ChooseTrimEntity);
    f.action->hover({2, 0}); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
    REQUIRE(f.action->m_preview->count() > 0);
    std::vector<std::uint64_t> preview;
    for (const auto* e : *f.action->m_preview) if (const auto* spline = dynamic_cast<const RS_Spline*>(e)) preview.push_back(RS_Spline::geometryFingerprint(spline->getData()));
    f.action->click({2, 0}); REQUIRE(source->isDeleted()); CHECK_FALSE(limit->isDeleted());
    const auto entities = live(f.graphic); REQUIRE(entities.size() == 2);
    auto* fragment = entities[0] == limit ? entities[1] : entities[0]; plain(*fragment, *source);
    REQUIRE(preview.size() == 1); CHECK(preview.front() == RS_Spline::geometryFingerprint(static_cast<RS_Spline*>(fragment)->getData()));
    REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("ordinary splines"));
    REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK(fragment->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(source->getData()) == stamp); CHECK(source->hasEditableDefinition());
    CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo()); CHECK(source->isDeleted()); CHECK_FALSE(fragment->isDeleted());
}

TEST_CASE("T actions use a native as an unchanged certified limit", "[lc-offsetcurve][trim-action]") {
    Drawing<false> f; auto* limit = addNative(f.graphic); auto* target = line(f.graphic);
    const auto stamp = RS_Spline::geometryFingerprint(limit->getData());
    f.action->click({2, 0}); f.action->click({0, .3});
    REQUIRE(target->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK(limit->hasEditableDefinition());
    CHECK(RS_Spline::geometryFingerprint(limit->getData()) == stamp);
    const auto entities = live(f.graphic); REQUIRE(entities.size() == 3);
    for (const auto* e : entities) if (e != limit) CHECK(e->rtti() == RS2::EntityLine);
    CHECK(f.context.messages.isEmpty());
}

TEST_CASE("T actions prepare mixed Trim Two in both mouse pick orders", "[lc-offsetcurve][trim-action]") {
    for (bool firstNative : {false, true}) {
        Drawing<true> f; auto* source = addNative(f.graphic); auto* ordinary = line(f.graphic);
        f.action->click(firstNative ? RS_Vector{2, 0} : RS_Vector{0, .3});
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        f.action->click(firstNative ? RS_Vector{0, .3} : RS_Vector{2, 0});
        REQUIRE(source->isDeleted()); REQUIRE(ordinary->isDeleted());
        const auto entities = live(f.graphic); REQUIRE(entities.size() == 3);
        CHECK(std::count_if(entities.begin(), entities.end(), [](const auto* e) { return e->rtti() == RS2::EntitySpline; }) == 1);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
        for (const auto* e : entities) CHECK(e->isDeleted());
        CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo());
    }
}

TEST_CASE("T actions stage two native sources before either is replaced", "[lc-offsetcurve][trim-action]") {
    Drawing<true> f; auto* a = addNative(f.graphic); auto* b = addNative(f.graphic, 1);
    f.action->click({-2, 0}); f.action->click({3, 0});
    REQUIRE(a->isDeleted()); REQUIRE(b->isDeleted()); const auto entities = live(f.graphic); REQUIRE(entities.size() == 2);
    for (const auto* e : entities) CHECK(e->rtti() == RS2::EntitySpline);
    REQUIRE(f.graphic.undo()); CHECK_FALSE(a->isDeleted()); CHECK_FALSE(b->isDeleted()); CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("Stored cache Trim output admission has one bounded caller-lowerable limit",
          "[lc-offsetcurve][trim-action][trim-output-limit]") {
    LC_StoredCacheTrimOptions options;
    CHECK(options.admittedOutputEntities() == 16);
    options.maxOutputEntities = 16;
    CHECK(options.admittedOutputEntities() == 16);
    options.maxOutputEntities = 17;
    CHECK(options.admittedOutputEntities() == 16);
    options.maxOutputEntities = 4;
    CHECK(options.admittedOutputEntities() == 4);
    options.maxOutputEntities = 0;
    CHECK(options.admittedOutputEntities() == 0);
}

TEST_CASE("T actions preserve both sources and selection on cancellation or exhausted second-side budget", "[lc-offsetcurve][trim-action]") {
    for (bool cancel : {false, true}) {
        Drawing<true> f; auto* a = addNative(f.graphic); auto* b = line(f.graphic);
        RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {a, b}, true);
        const auto before = f.graphic.count();
        if (cancel) f.action->options.cancellation.requested = std::make_shared<std::atomic_bool>(true);
        else f.action->options.maxOutputEntities = 1;
        f.action->click({2, 0}); f.action->click({0, .3});
        CHECK_FALSE(a->isDeleted()); CHECK_FALSE(b->isDeleted()); CHECK(a->isSelected()); CHECK(b->isSelected());
        CHECK(f.graphic.count() == before); CHECK_FALSE(canUndo(f.graphic));
        REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("nothing changed"));
    }
}

TEST_CASE("T actions refuse locked hidden stale and foreign-owned native replacements", "[lc-offsetcurve][trim-action]") {
    for (int defect = 0; defect < 4; ++defect) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic);
        LC_DocumentModificationBatch batch;
        if (defect == 0) { auto* layer = new RS_Layer("Locked"); layer->lock(true); f.graphic.addLayer(layer); source->setLayer(layer); }
        if (defect == 1) source->setVisible(false);
        if (defect == 2) source->getData().controlPoints[1].x += .01;
        RS_EntityContainer foreign{nullptr, false}; if (defect == 3) source->setParent(&foreign);
        const auto result = RS_Modification::trimStoredCache(f.graphic, *source, {2, 0}, *limit, {0, .3}, false, batch);
        CHECK_FALSE(result.result); CHECK(batch.entitiesToAdd.empty()); CHECK(batch.entitiesToDelete.empty());
        CHECK_FALSE(source->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        if (defect == 3) source->setParent(&f.graphic);
    }
}

TEST_CASE("T actions refuse a root pick and a display cap before publication", "[lc-offsetcurve][trim-action]") {
    for (bool cap : {false, true}) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic, {0, -3}, {0, 3});
        if (cap) f.action->options.maxDisplayEntities = 0;
        f.action->contextTarget(source, cap ? RS_Vector{2, 0} : RS_Vector{0, 2});
        f.action->click({0, -2.8});
        CHECK_FALSE(source->isDeleted()); CHECK_FALSE(limit->isDeleted());
        CHECK_FALSE(canUndo(f.graphic)); REQUIRE(f.context.messages.size() == 1);
        CHECK(f.context.messages.front().contains("nothing changed"));
    }
}

TEST_CASE("T actions resolve an open native child and retain two ordinary fragments", "[lc-offsetcurve][trim-action]") {
    Drawing<false> f;
    const RS_Vector a{2, 0}, b{2 * std::cos(.01), 2 * std::sin(.01)};
    RS_SplineData data{1, false}; data.controlPoints = {a, b}; data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
    RS_Spline cache{&f.graphic, data}; LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1, 0, .01, false}; definition.distance = 1; definition.relTolerance = .01;
    LC_OffsetCheckResult check; auto native = LC_OffsetCurve::adopt(cache, definition, .02, &check);
    REQUIRE(check); REQUIRE(native); auto* source = native.release(); f.graphic.addEntity(source);
    const double low = b.y / 4, high = 3 * b.y / 4;
    RS_SplineData u{1, false}; u.controlPoints = {{1, low}, {3, low}, {3, high}, {1, high}};
    u.weights.assign(4, 1); u.knotslist = {0, 0, 1, 2, 3, 3};
    auto* limit = new RS_Spline(&f.graphic, u); f.graphic.addEntity(limit);
    REQUIRE(source->size() > 0); f.action->contextTarget(source->entityAt(0), (a + b) * .5);
    f.action->click({3, b.y * .5}); REQUIRE(source->isDeleted()); CHECK_FALSE(limit->isDeleted());
    const auto entities = live(f.graphic); REQUIRE(entities.size() == 3);
    std::vector<RS_Spline*> fragments;
    for (auto* e : entities) if (e != limit) { REQUIRE(e->rtti() == RS2::EntitySpline); fragments.push_back(static_cast<RS_Spline*>(e)); }
    REQUIRE(fragments.size() == 2); CHECK(fragments[0]->getData().controlPoints.front() == a);
    CHECK(fragments[1]->getData().controlPoints.back() == b);
    CHECK(std::abs(fragments[0]->getData().controlPoints.back().y - low) < 1e-11);
    CHECK(std::abs(fragments[1]->getData().controlPoints.front().y - high) < 1e-11);
    REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(f.graphic.undo());
}

TEST_CASE("T actions reject a freed retained native limit before hover or commit getters",
          "[lc-offsetcurve][trim-action][retained-owner][review-fix]") {
    for (bool hover : {false, true}) { removedLimit<false>(hover); removedLimit<true>(hover); }
}

TEST_CASE("T actions reject a freed context native target before picking a limit",
          "[lc-offsetcurve][trim-action][retained-owner][review-fix]") {
    for (bool hover : {false, true}) {
        Drawing<false> f; auto* source = addNative(f.graphic); auto* limit = line(f.graphic);
        f.action->contextTarget(source, {2, 0}); REQUIRE(f.graphic.removeEntity(source));
        const auto count = f.graphic.count();
        if (hover) f.action->hover({-2.8, .3}); else f.action->click({-2.8, .3});
        CHECK_FALSE(limit->isDeleted()); CHECK(f.graphic.count() == count); CHECK_FALSE(canUndo(f.graphic));
        CHECK(f.action->m_preview->isEmpty()); REQUIRE(f.context.messages.size() == 1);
        CHECK(f.context.messages.front().contains("stored source"));
    }
}

// Mandatory section 11.3 positive gates. Authored only: no build or execution
// is implied by completing the typed staging path; refusal/skip is not success.
TEST_CASE("T actions must replace ordinary conics with a native in both Trim Two pick orders",
          "[lc-offsetcurve][trim-action][mandatory-conic]") {
    for (unsigned kind = 0; kind < 4; ++kind) for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* source = addNative(f.graphic);
        std::unique_ptr<RS_Entity> ordinary;
        if (kind == 0) ordinary = std::make_unique<RS_Circle>(nullptr, RS_CircleData{{1, 0}, 2});
        if (kind == 1) ordinary = std::make_unique<RS_Arc>(nullptr, RS_ArcData{{1, 0}, 2, .5, 5.8, false});
        if (kind >= 2) ordinary = std::make_unique<RS_Ellipse>(nullptr,
            RS_EllipseData{{1, 0}, {2, 0}, .75, kind == 2 ? 0. : .5, kind == 2 ? 0. : 5.8, false});
        auto* conic = ordinary.release(); conic->setLayer(f.graphic.getActiveLayer()); f.graphic.addEntity(conic);
        conic->setUserDefVar("ordinary-trim", "retained");
        conic->setOwnerLineage(267); conic->setSourceHandle(301); conic->setXDictHandle(302); conic->setReactorHandles({303});
        conic->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("CONIC_FOREIGN")),
            std::make_shared<DRW_Variant>(1000, std::string("retain exactly"))});
        const auto conicTags = conic->getDrwExtData();
        const RS_Vector nativePick{2, 0}, conicPick{-1, 0};
        f.action->click(nativeFirst ? nativePick : conicPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        f.action->hover(nativeFirst ? conicPick : nativePick);
        REQUIRE_FALSE(f.action->m_preview->isEmpty());
        const auto preview = trimPreview(*f.action->m_preview);
        CHECK_FALSE(source->isDeleted()); CHECK_FALSE(conic->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        f.action->click(nativeFirst ? conicPick : nativePick);
        REQUIRE(source->isDeleted()); REQUIRE(conic->isDeleted());
        const auto outputs = live(f.graphic); REQUIRE(outputs.size() >= 2); REQUIRE(outputs.size() <= 4);
        std::vector<std::string> committed; for (const auto* e : outputs) committed.push_back(trimGeometry(*e));
        CHECK(committed == preview);
        std::size_t natives = 0, conics = 0;
        for (const auto* output : outputs) {
            REQUIRE(output->getParent() == &f.graphic); CHECK(output->isVisible());
            CHECK(dynamic_cast<const LC_OffsetCurve*>(output) == nullptr);
            if (output->rtti() == RS2::EntitySpline) { ++natives; plain(*output, *source); }
            else {
                ++conics; CHECK(output->rtti() == (kind < 2 ? RS2::EntityArc : RS2::EntityEllipse));
                CHECK(output->getUserDefVar("ordinary-trim") == "retained");
                CHECK(output->getPen(false) == conic->getPen(false)); CHECK(output->getLayer(false) == conic->getLayer(false));
                REQUIRE(output->getLength() > 0); CHECK(output->getLength() < conic->getLength());
                CHECK(output->ownerLineage() == 0); CHECK(output->sourceHandle() == 0);
                CHECK(output->xDictHandle() == 0); CHECK(output->reactorHandles().empty()); CHECK(output->lineage() != conic->lineage());
                CHECK(output->getDrwExtData() == conicTags);
                const auto parsed = LC_OffsetCurveXData::parseAndStrip(output->getDrwExtData());
                REQUIRE(parsed.remaining); CHECK(parsed.knownCandidates == 0);
            }
        }
        CHECK(natives == 1); CHECK(conics >= 1); REQUIRE(f.graphic.undo());
        CHECK(conic->getDrwExtData() == conicTags); CHECK(conic->ownerLineage() == 267);
        CHECK(conic->sourceHandle() == 301); CHECK(conic->xDictHandle() == 302); CHECK(conic->reactorHandles() == std::vector<quint32>{303});
        CHECK_FALSE(source->isDeleted()); CHECK_FALSE(conic->isDeleted()); CHECK(source->hasEditableDefinition());
        for (const auto* output : outputs) CHECK(output->isDeleted());
        CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo());
        CHECK(source->isDeleted()); CHECK(conic->isDeleted());
        for (const auto* output : outputs) CHECK_FALSE(output->isDeleted());
    }
}

TEST_CASE("T actions must retain a native limit while replacing an ordinary circle target",
          "[lc-offsetcurve][trim-action][mandatory-conic]") {
    Drawing<false> f; auto* limit = addNative(f.graphic);
    auto* circle = new RS_Circle(&f.graphic, RS_CircleData{{1, 0}, 2}); f.graphic.addEntity(circle);
    const auto fingerprint = RS_Spline::geometryFingerprint(limit->getData());
    const auto definition = limit->definition();
    f.action->click({2, 0}); f.action->click({-1, 0});
    REQUIRE(circle->isDeleted()); CHECK_FALSE(limit->isDeleted()); CHECK(limit->hasEditableDefinition());
    CHECK(RS_Spline::geometryFingerprint(limit->getData()) == fingerprint);
    CHECK(limit->definition().distance == definition.distance); CHECK(limit->unknownOwnedFlags() == 0x10);
    const auto outputs = live(f.graphic); REQUIRE(outputs.size() >= 2);
    for (const auto* output : outputs) if (output != limit) REQUIRE(output->rtti() == RS2::EntityArc);
    CHECK(f.context.messages.isEmpty()); REQUIRE(f.graphic.undo()); CHECK_FALSE(circle->isDeleted());
    CHECK_FALSE(limit->isDeleted()); CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo()); CHECK(circle->isDeleted());
}

TEST_CASE("Native Trim action publishes each admitted open and closed producer component",
          "[gui][lc-offsetcurve][trim-action][producer-components][trim-worker-preview]") {
    for (bool reverse : {false, true}) for (std::size_t component : {0u, 1u}) {
        CAPTURE(reverse, component);
        Drawing<false> f;
        auto natives = addTrimmedProducerNatives(f.graphic, reverse);
        auto* native = natives[component];
        auto* peer = natives[1u - component];
        const auto original = trimGeometry(*native);

        double minX = native->getData().controlPoints.front().x;
        double maxX = minX;
        double minY = native->getData().controlPoints.front().y;
        double maxY = minY;
        for (const auto& point : native->getData().controlPoints) {
            minX = std::min(minX, point.x); maxX = std::max(maxX, point.x);
            minY = std::min(minY, point.y); maxY = std::max(maxY, point.y);
        }
        REQUIRE(minX < maxX); REQUIRE(minY < maxY);
        const double cutX = minX + (maxX - minX) * (95.0 / 256.0);
        const double margin = std::max(1.0, maxY - minY);
        auto* cutter = line(f.graphic, {cutX, minY - margin}, {cutX, maxY + margin});
        const RS_Vector cutPick{cutX, (minY + maxY) / 2};
        const RS_Vector trimPick = pickBetweenVerticalContacts(*native, cutX);

        f.action->contextTarget(native, trimPick);
        f.action->hoverAsync(cutPick);
        REQUIRE(f.action->pending());
        f.action->waitForTrim();
        const auto preview = trimPreview(*f.action->m_preview);
        REQUIRE_FALSE(preview.empty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(peer->isDeleted());
        CHECK(trimGeometry(*native) == original); CHECK(peer->hasEditableDefinition());

        f.action->click(cutPick);
        REQUIRE(native->isDeleted()); CHECK_FALSE(peer->isDeleted());
        std::vector<std::string> committed;
        for (const auto* entity : live(f.graphic)) {
            if (entity == peer || entity == cutter) continue;
            CHECK(dynamic_cast<const LC_OffsetCurve*>(entity) == nullptr);
            committed.push_back(trimGeometry(*entity));
        }
        CHECK(committed == preview);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(peer->isDeleted());
        CHECK(trimGeometry(*native) == original); CHECK_FALSE(f.graphic.undo());
        REQUIRE(f.graphic.redo()); CHECK(native->isDeleted()); CHECK_FALSE(peer->isDeleted());
    }
}

TEST_CASE("T actions trim normalized ordinary spline targets with a native in both pick orders",
          "[lc-offsetcurve][trim-action][ordinary-spline]") {
    for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* source = addNative(f.graphic);
        RS_SplineData data{1, false}; data.controlPoints = {{-3, .3}, {3, .3}};
        data.knotslist = {0, 0, 1, 1}; data.weights = {1, 1};
        auto* ordinary = new RS_Spline(&f.graphic, data); REQUIRE(ordinary->validate());
        ordinary->setUserDefVar("ordinary-trim", "spline"); f.graphic.addEntity(ordinary);
        f.action->click(nativeFirst ? RS_Vector{2, 0} : RS_Vector{0, .3});
        f.action->hover(nativeFirst ? RS_Vector{0, .3} : RS_Vector{2, 0});
        const auto preview = trimPreview(*f.action->m_preview); REQUIRE(preview.size() == 3);
        f.action->click(nativeFirst ? RS_Vector{0, .3} : RS_Vector{2, 0});
        REQUIRE(source->isDeleted()); REQUIRE(ordinary->isDeleted()); const auto outputs = live(f.graphic); REQUIRE(outputs.size() == 3);
        std::vector<std::string> committed; unsigned ordinaryPieces = 0;
        for (const auto* e : outputs) {
            REQUIRE(e->rtti() == RS2::EntitySpline); CHECK(dynamic_cast<const LC_OffsetCurve*>(e) == nullptr);
            committed.push_back(trimGeometry(*e));
            if (e->getUserDefVar("ordinary-trim") == "spline") ++ordinaryPieces;
        }
        CHECK(ordinaryPieces == 2); CHECK(committed == preview);
        REQUIRE(f.graphic.undo()); CHECK_FALSE(source->isDeleted()); CHECK_FALSE(ordinary->isDeleted());
        CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo());
        CHECK(source->isDeleted()); CHECK(ordinary->isDeleted());
    }
}

TEST_CASE("T conic staging refusals preserve both sources selection redo metadata and an existing batch prefix",
          "[lc-offsetcurve][trim-action][conic-atomic-refusal]") {
    for (bool nativeFirst : {false, true}) for (unsigned defect = 0; defect < 6; ++defect) {
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* circle = new RS_Circle(&f.graphic, RS_CircleData{{1, 0}, 2}); f.graphic.addEntity(circle);
        circle->setUserDefVar("ordinary-trim", "keep"); circle->setSourceHandle(201); circle->setXDictHandle(202); circle->setReactorHandles({203});
        circle->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("CONIC_FOREIGN")),
            std::make_shared<DRW_Variant>(1000, std::string("untouched"))});
        RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {native, circle}, true);
        auto* marker = line(f.graphic, {-5, -5}, {-4, -5});
        REQUIRE(f.graphic.undoableModify(f.view.getViewPort(), [&](LC_DocumentModificationBatch& b) { b.remove(marker); return true; }));
        REQUIRE(f.graphic.undo());
        const auto nativeShape = trimGeometry(*native), circleShape = trimGeometry(*circle);
        const auto nativeTags = native->getDrwExtData(), circleTags = circle->getDrwExtData();
        std::ostringstream before; before << static_cast<const RS_Undo&>(f.graphic);
        LC_StoredCacheTrimOptions options;
        if (defect == 0) options.maxOutputEntities = 1;
        if (defect == 1) options.maxDisplayEntities = 0;
        if (defect == 2) options.kernel.maxOutputSpans = 0;
        if (defect == 3) options.cancellation.requested = std::make_shared<std::atomic_bool>(true);
        if (defect == 4) options.kernel.maxRoots = 1;
        auto* locked = new RS_Layer("ConicReplacementLocked"); f.graphic.addLayer(locked);
        if (defect == 5) { circle->setLayer(locked); locked->lock(true); }
        const auto* circleLayer = circle->getLayer(false); const auto circlePen = circle->getPen(false);
        const auto* nativeLayer = native->getLayer(false); const auto nativePen = native->getPen(false);
        auto prefix = std::make_unique<RS_Line>(nullptr, RS_Vector{-8, -8}, RS_Vector{-7, -7});
        LC_DocumentModificationBatch batch; batch.add(prefix.get()); batch.remove(marker);
        const auto addBefore = batch.entitiesToAdd, deleteBefore = batch.entitiesToDelete;
        const auto result = RS_Modification::trimStoredCache(f.graphic,
            nativeFirst ? static_cast<RS_Entity&>(*native) : static_cast<RS_Entity&>(*circle),
            nativeFirst ? RS_Vector{2, 0} : RS_Vector{-1, 0},
            nativeFirst ? static_cast<RS_Entity&>(*circle) : static_cast<RS_Entity&>(*native),
            nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0}, true, batch, options);
        CHECK_FALSE(result.result); CHECK(batch.entitiesToAdd == addBefore); CHECK(batch.entitiesToDelete == deleteBefore);
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(circle->isDeleted()); CHECK(native->isSelected()); CHECK(circle->getFlag(RS2::FlagSelected));
        CHECK(trimGeometry(*native) == nativeShape); CHECK(trimGeometry(*circle) == circleShape);
        CHECK(native->getDrwExtData() == nativeTags); CHECK(circle->getDrwExtData() == circleTags);
        CHECK(circle->getLayer(false) == circleLayer); CHECK(circle->getPen(false) == circlePen);
        CHECK(native->getLayer(false) == nativeLayer); CHECK(native->getPen(false) == nativePen);
        CHECK(native->unknownOwnedFlags() == 0x10); CHECK(circle->getUserDefVar("ordinary-trim") == "keep");
        CHECK(circle->sourceHandle() == 201); CHECK(circle->xDictHandle() == 202); CHECK(circle->reactorHandles() == std::vector<quint32>{203});
        std::ostringstream after; after << static_cast<const RS_Undo&>(f.graphic); CHECK(after.str() == before.str());
        if (defect == 5) locked->lock(false);
        REQUIRE(f.graphic.redo()); CHECK(marker->isDeleted());
    }
}

TEST_CASE("T conic Trim Two action refuses before publishing either side in both pick orders",
          "[lc-offsetcurve][trim-action][conic-atomic-refusal]") {
    for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* circle = new RS_Circle(&f.graphic, RS_CircleData{{1, 0}, 2}); f.graphic.addEntity(circle);
        RS_Selection::selectEntitiesList(&f.graphic, f.view.getViewPort(), {native, circle}, true);
        f.action->options.maxOutputEntities = 1;
        f.action->click(nativeFirst ? RS_Vector{2, 0} : RS_Vector{-1, 0});
        f.action->hover(nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0}); CHECK(f.action->m_preview->isEmpty());
        f.action->click(nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0});
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(circle->isDeleted()); CHECK(native->isSelected()); CHECK(circle->isSelected());
        CHECK_FALSE(canUndo(f.graphic)); REQUIRE(f.context.messages.size() == 1); CHECK(f.context.messages.front().contains("nothing changed"));
    }
}

TEST_CASE("T conic Trim Two real mouse events share preview commit and exact one step history",
          "[gui][lc-offsetcurve][trim-action][conic-events]") {
    for (bool nativeFirst : {false, true}) {
        Drawing<true> f; auto* native = addNative(f.graphic);
        auto* ellipse = new RS_Ellipse(&f.graphic, {{1, 0}, {2, 0}, .75}); f.graphic.addEntity(ellipse);
        f.view.getViewPort()->setSize(640, 480); f.view.getViewPort()->setOffsetAndFactor(192, 240, 64);
        f.action->init(0);
        const auto nativeBefore = trimGeometry(*native), ellipseBefore = trimGeometry(*ellipse);
        const auto send = [&](QEvent::Type type, RS_Vector point) {
            const QPointF pos(f.view.getViewPort()->toGuiX(point.x), f.view.getViewPort()->toGuiY(point.y));
            QMouseEvent event(type, pos, pos, type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            if (type == QEvent::MouseButtonPress) f.action->mousePressEvent(&event);
            else if (type == QEvent::MouseButtonRelease) { f.action->mouseReleaseEvent(&event); f.action->waitForTrim(); }
            else { f.action->mouseMoveEvent(&event); f.action->waitForTrim(); }
        };
        const RS_Vector first = nativeFirst ? RS_Vector{2, 0} : RS_Vector{-1, 0};
        const RS_Vector second = nativeFirst ? RS_Vector{-1, 0} : RS_Vector{2, 0};
        send(QEvent::MouseButtonPress, first); send(QEvent::MouseButtonRelease, first);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        send(QEvent::MouseMove, second); const auto preview = trimPreview(*f.action->m_preview); REQUIRE_FALSE(preview.empty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ellipse->isDeleted()); CHECK_FALSE(canUndo(f.graphic));
        send(QEvent::MouseButtonPress, second); send(QEvent::MouseButtonRelease, second);
        REQUIRE(native->isDeleted()); REQUIRE(ellipse->isDeleted()); const auto outputs = live(f.graphic);
        std::vector<std::string> committed; for (const auto* output : outputs) committed.push_back(trimGeometry(*output));
        CHECK(committed == preview); REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(ellipse->isDeleted()); CHECK(native->hasEditableDefinition());
        CHECK(trimGeometry(*native) == nativeBefore); CHECK(trimGeometry(*ellipse) == ellipseBefore);
        CHECK_FALSE(f.graphic.undo()); REQUIRE(f.graphic.redo());
        for (const auto* output : outputs) CHECK_FALSE(output->isDeleted());
    }
}

TEST_CASE("T native pairing explicitly refuses disabled through points spline trimming without a no op clone",
          "[lc-offsetcurve][trim-action][ordinary-spline]") {
    Drawing<true> f; auto* native = addNative(f.graphic);
    LC_SplinePointsData data; data.useControlPoints = true; data.controlPoints = {{-3, .3}, {0, 1}, {3, .3}};
    auto* points = new LC_SplinePoints(&f.graphic, data); f.graphic.addEntity(points);
    const auto* controls = points->getData().controlPoints.data();
    LC_DocumentModificationBatch batch;
    const auto result = RS_Modification::trimStoredCache(f.graphic, *native, {2, 0}, *points, {0, 1}, true, batch);
    CHECK_FALSE(result.result); REQUIRE(result.cacheRefusal); CHECK(*result.cacheRefusal == LC_OffsetCacheTrim::Refusal::UnsupportedLayout);
    CHECK(batch.entitiesToAdd.empty()); CHECK(batch.entitiesToDelete.empty());
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(points->isDeleted()); CHECK(native->hasEditableDefinition());
    CHECK(points->getData().controlPoints.data() == controls); CHECK_FALSE(canUndo(f.graphic));
}

TEST_CASE("T native Trim action previews commits and undoes a worker-created typed hyperbola offset",
          "[gui][lc-offsetcurve][trim-action][typed-source][hyperbola]") {
    Drawing<false> f;
    auto* previous = addNative(f.graphic);
    LC_HyperbolaData hyperbolaData{{0, 0}, {3, 0}, 1.0, -1.5, 1.5, false};
    auto* hyperbola = new LC_Hyperbola(&f.graphic, hyperbolaData);
    f.graphic.addEntity(hyperbola);
    f.graphic.select(QList<RS_Entity*>{previous}, true);

    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
    update.use(hyperbola);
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
    REQUIRE(native->hasGeneralizedSourceDefinition());
    REQUIRE(native->sourceDefinition());
    CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
    const auto original = trimGeometry(*native);

    double first = 0, last = 0;
    REQUIRE(native->getParameterDomain(first, last));
    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() >= 2);
    const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
    const RS_Vector limitPick = native->getPointAt(breaks.front() + (breaks[1] - breaks.front()) * .9);
    const RS_Vector point = native->getPointAt(parameter);
    const double step = std::max(1e-7, (last - first) * 1e-5);
    const RS_Vector before = native->getPointAt(parameter - step);
    const RS_Vector after = native->getPointAt(parameter + step);
    RS_Vector normal{-(after.y - before.y), after.x - before.x};
    REQUIRE(normal.magnitude() > RS_TOLERANCE);
    normal /= normal.magnitude();
    auto* cutter = line(f.graphic, point - normal * 20.0, point + normal * 20.0);

    const RS_Vector trimPick = point + normal * 10.0;
    f.action->contextTarget(native, limitPick);
    const auto previewUndoEpoch = f.graphic.undoStateEpoch();
    f.action->hoverAsync(trimPick);
    REQUIRE(f.action->pending());
    f.action->waitForTrim();
    const auto preview = trimPreview(*f.action->m_preview);
    REQUIRE_FALSE(preview.empty());
    CHECK_FALSE(native->isDeleted());
    CHECK(trimGeometry(*native) == original);
    CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
    f.action->click(trimPick);
    REQUIRE(native->isDeleted());
    const auto outputs = live(f.graphic);
    std::vector<RS_Entity*> fragments;
    std::vector<std::string> committed;
    for (auto* output : outputs) {
        if (output == cutter || output == hyperbola) continue;
        REQUIRE(output->rtti() != RS2::EntityOffsetCurve);
        fragments.push_back(output);
        committed.push_back(trimGeometry(*output));
    }
    REQUIRE_FALSE(fragments.empty());
    CHECK(committed == preview);

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
    const auto expectedFileGeometry = live(f.graphic);
    for (std::size_t i = 0; i < formats.size(); ++i) {
        const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
        const auto file = std::filesystem::path(directory.filePath(
            QStringLiteral("typed-hyperbola-trim-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
        REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
        std::vector<const RS_Entity*> reopenedGeometry;
        for (auto* entity : live(reopened)) {
            CHECK(entity->rtti() != RS2::EntityOffsetCurve);
            reopenedGeometry.push_back(entity);
        }
        CAPTURE(formats[i]);
        CHECK(sameTrimGeometrySet(expectedFileGeometry, reopenedGeometry));
    }

    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK_FALSE(hyperbola->isDeleted());
    REQUIRE(native->hasGeneralizedSourceDefinition());
    CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
    CHECK(trimGeometry(*native) == original);
    for (const auto* output : fragments) CHECK(output->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    for (const auto* output : fragments) CHECK_FALSE(output->isDeleted());
}

TEST_CASE("T Trim Two action trims a worker-created typed hyperbola against circular and elliptic cutters",
          "[gui][lc-offsetcurve][trim-action][typed-source][hyperbola][trim-two]") {
    constexpr double rotation = .37;
    for (const unsigned profile : {0u, 1u, 2u, 3u, 4u, 5u})
    for (const bool leftBranch : {false, true})
    for (const unsigned cutterKind : {0u, 1u})
    for (const bool hyperbolaFirst : {false, true}) {
        CAPTURE(profile, leftBranch, cutterKind, hyperbolaFirst);
        Drawing<true> f;
        auto* previous = addNative(f.graphic);
        const LC_HyperbolaData sourceData = profile == 0
            ? LC_HyperbolaData{{0, 0}, {3, 0}, 1.0, -1.5, 1.5, leftBranch}
            : profile == 1
                ? LC_HyperbolaData{{5, -4}, {3 * std::cos(rotation), 3 * std::sin(rotation)},
                                   .75, -.55, 1.15, leftBranch}
                : profile == 2
                    ? LC_HyperbolaData{{-2, 6}, {3.5 * std::cos(-.58), 3.5 * std::sin(-.58)},
                                       .6, -1.1, .9, leftBranch}
                    : profile == 3
                        ? LC_HyperbolaData{{9, -7}, {8 * std::cos(.23), 8 * std::sin(.23)},
                                           .4, -1.1, .9, leftBranch}
                        : profile == 4
                            ? LC_HyperbolaData{{0, 0}, {3, 0}, 1.0, 1.5, -1.5, leftBranch}
                            : LC_HyperbolaData{{12, -8}, {3 * std::cos(.31), 3 * std::sin(.31)},
                                               .7, 1.4, -.7, leftBranch};
        auto* hyperbola = new LC_Hyperbola(&f.graphic, sourceData);
        f.graphic.addEntity(hyperbola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
        update.use(hyperbola);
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
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::BoundedHyperbola);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
        const RS_Vector intersection = native->getPointAt(parameter);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        const RS_Vector before = native->getPointAt(parameter - step);
        const RS_Vector after = native->getPointAt(parameter + step);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        RS_Vector normal{-tangent.y, tangent.x};
        constexpr double circleRadius = 1.0;
        const RS_Vector circleCenter = intersection + tangent * circleRadius;
        RS_Entity* cutter = nullptr;
        RS_Vector cutterPick;
        if (cutterKind == 0) {
            cutter = new RS_Circle(&f.graphic, RS_CircleData{circleCenter, circleRadius});
            cutterPick = circleCenter + normal * circleRadius;
        } else {
            cutter = new RS_Ellipse(&f.graphic,
                RS_EllipseData{circleCenter, tangent * (1.1 * circleRadius), .95, 0, 0, false});
            cutterPick = circleCenter + normal * (1.045 * circleRadius);
        }
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(
            breaks.front() + (breaks[1] - breaks.front()) * .9);
        const auto nativeBefore = trimGeometry(*native);
        const auto cutterBefore = trimGeometry(*cutter);
        const auto directTrim = LC_OffsetCacheTrim::prepare(native->getData(), *cutter,
            {nativePick});
        REQUIRE(directTrim.refusal == LC_OffsetCacheTrim::Refusal::None);
        REQUIRE(directTrim.rootCount >= 2);
        const RS_Vector firstPick = hyperbolaFirst ? nativePick : cutterPick;
        const RS_Vector secondPick = hyperbolaFirst ? cutterPick : nativePick;
        f.action->click(firstPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(secondPick);
        const auto preview = trimPreview(*f.action->m_preview);
        REQUIRE_FALSE(preview.empty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(secondPick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<std::string> committed;
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == hyperbola) continue;
            fragments.push_back(entity);
            committed.push_back(trimGeometry(*entity));
        }
        CHECK(committed == preview);
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [&](const RS_Entity* entity) {
            return entity->rtti() == (cutterKind == 0 ? RS2::EntityArc : RS2::EntityEllipse);
        }));

        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Arc*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Arc*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return closeVector(x.center, y.center) && close(x.radius, y.radius) &&
                    close(x.angle1, y.angle1) && close(x.angle2, y.angle2) && x.reversed == y.reversed;
            }
            if (const auto* a = dynamic_cast<const RS_Ellipse*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Ellipse*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (!x.isArc || !y.isArc) return false;
                const bool sameEnds = closeVector(a->getStartpoint(), b->getStartpoint()) &&
                    closeVector(a->getEndpoint(), b->getEndpoint());
                const bool reversedEnds = closeVector(a->getStartpoint(), b->getEndpoint()) &&
                    closeVector(a->getEndpoint(), b->getStartpoint());
                return closeVector(x.center, y.center) && close(x.majorP.magnitude(), y.majorP.magnitude()) &&
                    close(x.ratio, y.ratio) && close(a->getLength(), b->getLength()) &&
                    closeVector(a->getMiddlePoint(), b->getMiddlePoint()) && (sameEnds || reversedEnds);
            }
            if (const auto* a = dynamic_cast<const LC_Hyperbola*>(&expected)) {
                const auto* b = dynamic_cast<const LC_Hyperbola*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                const double xAxisLength = x.majorP.magnitude();
                const double yAxisLength = y.majorP.magnitude();
                if (!closeVector(x.center, y.center) || !close(xAxisLength, yAxisLength) ||
                    !close(x.ratio, y.ratio) || xAxisLength == 0.0 || yAxisLength == 0.0)
                    return false;
                const double axisAlignment = std::abs(
                    (x.majorP.x * y.majorP.x + x.majorP.y * y.majorP.y) /
                    (xAxisLength * yAxisLength));
                if (!close(axisAlignment, 1.0)) return false;
                const RS_Vector aStart = a->getStartpoint();
                const RS_Vector aEnd = a->getEndpoint();
                const RS_Vector bStart = b->getStartpoint();
                const RS_Vector bEnd = b->getEndpoint();
                const bool matchingEnds =
                    (closeVector(aStart, bStart) && closeVector(aEnd, bEnd)) ||
                    (closeVector(aStart, bEnd) && closeVector(aEnd, bStart));
                return matchingEnds && closeVector(a->getMiddlePoint(), b->getMiddlePoint());
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-hyperbola-trim-two-%1-%2-%3")
                    .arg(profile).arg(leftBranch ? QStringLiteral("left") : QStringLiteral("right")).arg(i) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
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
                unsigned externalSplines = 0;
                unsigned externalArcs = 0;
                unsigned externalEllipses = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    externalSplines += entity == QLatin1String("SPLINE");
                    externalArcs += entity == QLatin1String("ARC");
                    externalEllipses += entity == QLatin1String("ELLIPSE");
                }
                CHECK(externalSplines > 0);
                const bool hasCutterFragments = cutterKind == 0 ? externalArcs > 0 : externalEllipses > 0;
                CHECK(hasCutterFragments);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            auto reopenedEntities = live(reopened);
            unsigned reopenedHyperbolas = 0;
            for (auto* entity : reopenedEntities) {
                CHECK(entity->rtti() != RS2::EntityOffsetCurve);
                if (entity->rtti() != RS2::EntityHyperbola) continue;
                ++reopenedHyperbolas;
                const auto* reopenedHyperbola = dynamic_cast<const LC_Hyperbola*>(entity);
                REQUIRE(reopenedHyperbola);
                CAPTURE(hyperbola->getData(), reopenedHyperbola->getData());
                CAPTURE(hyperbola->getStartpoint(), hyperbola->getEndpoint(), hyperbola->getMiddlePoint(),
                        reopenedHyperbola->getStartpoint(), reopenedHyperbola->getEndpoint(),
                        reopenedHyperbola->getMiddlePoint());
                CHECK(sameGeometry(*hyperbola, *reopenedHyperbola));
            }
            CAPTURE(formats[i]);
            CHECK(reopenedHyperbolas == 1);
            const auto expectedEntities = live(f.graphic);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(hyperbola->isDeleted());
        REQUIRE(native->hasGeneralizedSourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two commits certified exact- and post-cusp hyperbola caches atomically",
          "[gui][lc-offsetcurve][trim-action][typed-source][hyperbola][cusp][trim-two]") {
    Drawing<true> f;
    auto* previous = addNative(f.graphic);
    const double ratio = GENERATE(0.4, std::sqrt(1.0 / 3.5));
    const double translation = GENERATE(0.0, 1e8, 1e9, 2e9);
    const RS_Vector origin = translation == 0.0
                                 ? RS_Vector{-2, 6}
                                 : RS_Vector{translation, -translation};
    if (translation > 0.0) {
        const double zoom = translation > 1.5e9 ? 1.0 : (translation > 5e8 ? 2.0 : 4.0);
        f.view.getViewPort()->setOffsetAndFactor(qRound(200.0 - origin.x * zoom),
                                                  qRound(200.0 - origin.y * zoom), zoom);
    }
    auto* hyperbola = new LC_Hyperbola(&f.graphic,
        LC_HyperbolaData{origin, {3.5 * std::cos(-.58), 3.5 * std::sin(-.58)},
                         ratio, -1.1, .9, false});
    f.graphic.addEntity(hyperbola);
    CAPTURE(ratio, 3.5 * ratio * ratio, translation, origin);
    f.graphic.select(QList<RS_Entity*>{previous}, true);
    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::BoundedHyperbola);
    update.use(hyperbola);
    lc::test::awaitUpdate(update);
    REQUIRE(update.lastReport().updated == 1);
    REQUIRE(previous->isDeleted());

    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(f.graphic))
        if (entity->rtti() == RS2::EntityOffsetCurve)
            native = dynamic_cast<LC_OffsetCurve*>(entity);
    REQUIRE(native);
    const std::string nativeBefore = trimGeometry(*native);
    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() >= 2);
    const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
    const RS_Vector intersection = native->getPointAt(parameter);
    const double step = std::max(1e-7, (breaks[1] - breaks.front()) * 1e-5);
    RS_Vector tangent = native->getPointAt(parameter + step) - native->getPointAt(parameter - step);
    REQUIRE(tangent.magnitude() > RS_TOLERANCE);
    tangent /= tangent.magnitude();
    const RS_Vector normal{-tangent.y, tangent.x};
    const RS_Vector circleCenter = intersection + tangent;
    auto* circle = new RS_Circle(&f.graphic, RS_CircleData{circleCenter, 1.0});
    f.graphic.addEntity(circle);
    const std::string circleBefore = trimGeometry(*circle);

    const RS_Vector circlePick = circleCenter + normal;
    const RS_Vector nativePick = native->getPointAt(
        breaks.front() + (breaks[1] - breaks.front()) * .9);
    const auto direct = LC_OffsetCacheTrim::prepare(native->getData(), *circle,
        LC_OffsetCacheTrim::Pick{nativePick});
    CAPTURE(direct.rootCount, static_cast<int>(direct.refusal), direct.fragments.size(),
            direct.work.intersections.totalBoxPairs,
            direct.work.intersections.generatedLeaves);
    REQUIRE(direct.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(direct.rootCount == 2);
    REQUIRE(direct.fragments.size() == 2);
    const auto undoNativeBefore = trimGeometry(*native);
    const auto undoCircleBefore = trimGeometry(*circle);
    f.action->click(circlePick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    const auto previewUndoEpoch = f.graphic.undoStateEpoch();
    f.action->hover(nativePick);
    REQUIRE(f.action->m_preview);
    const auto preview = trimPreview(*f.action->m_preview);
    REQUIRE(preview.size() == 3);
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(circle->isDeleted());
    CHECK(trimGeometry(*native) == nativeBefore);
    CHECK(trimGeometry(*circle) == circleBefore);
    CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

    f.action->click(nativePick);
    CHECK(native->isDeleted());
    CHECK(circle->isDeleted());
    std::vector<RS_Entity*> fragments;
    std::vector<std::string> committed;
    for (auto* entity : live(f.graphic)) {
        if (entity == hyperbola) continue;
        fragments.push_back(entity);
        committed.push_back(trimGeometry(*entity));
    }
    std::sort(committed.begin(), committed.end());
    auto expected = preview;
    std::sort(expected.begin(), expected.end());
    CHECK(committed == expected);

    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(circle->isDeleted());
    CHECK(trimGeometry(*native) == undoNativeBefore);
    CHECK(trimGeometry(*circle) == undoCircleBefore);
    for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(circle->isDeleted());
    for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
}

TEST_CASE("T Trim Two action trims a worker-created typed parabola against circular and elliptic cutters",
          "[gui][lc-offsetcurve][trim-action][typed-source][parabola][trim-two][offset-trim-profile-parabola]") {
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_TYPED_PARABOLA_PROFILE");
    const int requestedProfile =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_TYPED_PARABOLA_PROFILE");
    REQUIRE_FALSE((pinProfile && (requestedProfile < 0 || requestedProfile > 151)));
    unsigned profile = 0;
    for (const bool highOrigin : {false, true})
    for (const bool nearCusp : {false, true})
    for (const unsigned shape : {0u, 1u, 2u})
    for (const double scale : {0.1, 1.0, 10.0, 1e6})
    for (const bool transformed : {false, true})
    for (const bool oppositeSide : {false, true})
    for (const unsigned cutterKind : {0u, 1u})
    for (const bool parabolaFirst : {false, true}) {
        if (nearCusp && (shape != 0 || scale != 1.0 || transformed)) continue;
        if (highOrigin && (nearCusp || scale != 1e6)) continue;
        if (!highOrigin && (scale == 1e6 || shape == 2)) continue;
        if (pinProfile && profile != static_cast<unsigned>(requestedProfile)) {
            ++profile;
            continue;
        }
        CAPTURE(profile, highOrigin, nearCusp, shape, scale, transformed, oppositeSide, cutterKind,
                parabolaFirst);
        ++profile;
        Drawing<true> f;
        const double seedRadius = highOrigin ? scale : 1.0;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {seedRadius, 0}, 1, 0, .1, false});
        const double offsetDistance = scale * (nearCusp ? .45 : .05);
        auto initial = LC_OffsetCurve::create(seed, offsetDistance, oppositeSide);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const double angle = transformed ? .37 : 0.0;
        const double cosine = std::cos(angle), sine = std::sin(angle);
        const RS_Vector origin = highOrigin ? RS_Vector{1e13, -2e13} : RS_Vector{};
        const RS_Vector localTranslation = transformed ? RS_Vector{2 * scale, -scale} : RS_Vector{};
        const RS_Vector translation = origin + localTranslation;
        if (highOrigin) {
            constexpr double zoom = 5e-5;
            f.view.getViewPort()->setSize(640, 480);
            f.view.getViewPort()->setOffsetAndFactor(
                qRound(320.0 - translation.x * zoom),
                qRound(240.0 - translation.y * zoom), zoom);
        }
        const auto mapPoint = [&](RS_Vector point) {
            point *= scale;
            return RS_Vector{cosine * point.x - sine * point.y,
                             sine * point.x + cosine * point.y} + translation;
        };
        const std::array<RS_Vector, 3> controlPoints = shape == 0
            ? std::array<RS_Vector, 3>{{{-1, 1}, {0, -1}, {1, 1}}}
            : shape == 1
                ? std::array<RS_Vector, 3>{{{-1, 0}, {0, 1}, {2, 0}}}
                : std::array<RS_Vector, 3>{{{-2, .5}, {0, -1.5}, {3, .5}}};
        const LC_ParabolaData sourceData{{mapPoint(controlPoints[0]), mapPoint(controlPoints[1]),
                                          mapPoint(controlPoints[2])}};
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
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
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(native->sourceDefinition()->signedDistance == (oppositeSide ? -offsetDistance : offsetDistance));

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
        const RS_Vector intersection = native->getPointAt(parameter);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        const RS_Vector before = native->getPointAt(parameter - step);
        const RS_Vector after = native->getPointAt(parameter + step);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        const double circleRadius = .1 * scale;
        const RS_Vector circleCenter = intersection + tangent * circleRadius;
        RS_Entity* cutter = nullptr;
        RS_Vector cutterPick;
        if (cutterKind == 0) {
            cutter = new RS_Circle(&f.graphic, RS_CircleData{circleCenter, circleRadius});
            cutterPick = circleCenter + normal * circleRadius;
        } else {
            cutter = new RS_Ellipse(&f.graphic,
                RS_EllipseData{circleCenter, tangent * (1.4 * circleRadius), .5, 0, 0, false});
            cutterPick = circleCenter + normal * (.7 * circleRadius);
        }
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(
            breaks.front() + (breaks[1] - breaks.front()) * .9);
        const auto nativeBefore = trimGeometry(*native);
        const auto cutterBefore = trimGeometry(*cutter);
        const RS_Vector initialVertex = parabola->getData().m_controlPoints[1];
        f.action->click(parabolaFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(parabolaFirst ? cutterPick : nativePick);
        const auto preview = trimPreview(*f.action->m_preview);
        REQUIRE_FALSE(preview.empty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(parabolaFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        std::vector<std::string> committed;
        for (auto* entity : live(f.graphic)) {
            if (entity == parabola) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
            committed.push_back(trimGeometry(*entity));
        }
        CHECK(committed == preview);
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [&](const RS_Entity* entity) {
            return entity->rtti() == (cutterKind == 0 ? RS2::EntityArc : RS2::EntityEllipse);
        }));

        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Arc*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Arc*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return closeVector(x.center, y.center) && close(x.radius, y.radius) &&
                    close(x.angle1, y.angle1) && close(x.angle2, y.angle2) && x.reversed == y.reversed;
            }
            if (const auto* a = dynamic_cast<const RS_Ellipse*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Ellipse*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.isArc || y.isArc) {
                    if (!x.isArc || !y.isArc) return false;
                    const bool sameEnds = closeVector(a->getStartpoint(), b->getStartpoint()) &&
                        closeVector(a->getEndpoint(), b->getEndpoint());
                    const bool reversedEnds = closeVector(a->getStartpoint(), b->getEndpoint()) &&
                        closeVector(a->getEndpoint(), b->getStartpoint());
                    return closeVector(x.center, y.center) && close(x.majorP.magnitude(), y.majorP.magnitude()) &&
                        close(x.ratio, y.ratio) && close(a->getLength(), b->getLength()) &&
                        closeVector(a->getMiddlePoint(), b->getMiddlePoint()) && (sameEnds || reversedEnds);
                }
                return closeVector(x.center, y.center) && closeVector(x.majorP, y.majorP) &&
                    close(x.ratio, y.ratio) && close(x.angle1, y.angle1) && close(x.angle2, y.angle2) &&
                    x.reversed == y.reversed;
            }
            if (const auto* a = dynamic_cast<const LC_Parabola*>(&expected)) {
                const auto* b = dynamic_cast<const LC_Parabola*>(&actual);
                if (!b) return false;
                for (std::size_t i = 0; i < a->getData().m_controlPoints.size(); ++i)
                    if (!closeVector(a->getData().m_controlPoints[i], b->getData().m_controlPoints[i])) return false;
                return true;
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-parabola-trim-two-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, arcs = 0, ellipses = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    arcs += entity == QLatin1String("ARC");
                    ellipses += entity == QLatin1String("ELLIPSE");
                }
                CHECK(splines > 0);
                const bool hasCutterFragments = cutterKind == 0 ? arcs > 0 : ellipses > 0;
                CHECK(hasCutterFragments);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::count_if(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }) == 0);
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
            unsigned reopenedParabolas = 0;
            for (const auto* entity : reopenedEntities) {
                if (entity->rtti() != RS2::EntityParabola) continue;
                ++reopenedParabolas;
                const auto* loadedParabola = dynamic_cast<const LC_Parabola*>(entity);
                REQUIRE(loadedParabola);
                for (std::size_t j = 0; j < sourceData.m_controlPoints.size(); ++j)
                    CHECK(closeVector(loadedParabola->getData().m_controlPoints[j], sourceData.m_controlPoints[j]));
            }
            CAPTURE(formats[i]);
            CHECK(reopenedParabolas == 1);
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(parabola->isDeleted());
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(trimGeometry(*native) == nativeBefore);
        CHECK(trimGeometry(*cutter) == cutterBefore);
        CHECK(parabola->getData().m_controlPoints[1] == initialVertex);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Update from Source preserves exact and multi-branch parabola cusp offsets",
          "[gui][lc-offsetcurve][source-update][typed-source][parabola][cusp]") {
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    for (const double distance : {0.5, 0.51}) {
        CAPTURE(distance);
        Drawing<false> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, distance, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const std::string previousGeometry = trimGeometry(*previous);

        const LC_ParabolaData sourceData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}};
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);
        const auto undoEpoch = f.graphic.undoStateEpoch();

        const LC_CurveOffsetGeometryResult direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, distance),
            LC_CurveOffset::makeDirectOptions(*parabola, distance, 1e-4),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        REQUIRE(direct.branches.size() == (distance == .5 ? 1u : 3u));

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        const auto& report = update.lastReport();
        REQUIRE(report.updated == 1);
        CHECK(report.refused == 0);
        CHECK(previous->isDeleted());
        LC_OffsetCurve* replacement = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(replacement == nullptr);
            replacement = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(replacement);
        CHECK(replacement != previous);
        REQUIRE(replacement->hasGeneralizedSourceDefinition());
        REQUIRE(replacement->sourceDefinition());
        CHECK(replacement->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(replacement->sourceDefinition()->signedDistance == distance);
        const auto& knots = replacement->getData().knotslist;
        std::size_t disconnectedBranchSeparators = 0;
        for (std::size_t i = 0; i < knots.size();) {
            std::size_t next = i + 1;
            while (next < knots.size() && knots[next] == knots[i]) ++next;
            if (i > 0 && next < knots.size() && next - i == replacement->getData().degree + 1)
                ++disconnectedBranchSeparators;
            i = next;
        }
        CHECK(disconnectedBranchSeparators == direct.branches.size() - 1);
        CHECK(live(f.graphic).size() == 2);
        CHECK(f.graphic.undoStateEpoch() > undoEpoch);

        const auto cacheFingerprint = RS_Spline::geometryFingerprint(replacement->getData());
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("parabola-cusp-cache-%1-%2").arg(distance).arg(i) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            LC_OffsetCurve* loaded = nullptr;
            for (auto* entity : live(reopened)) {
                if (entity->rtti() != RS2::EntityOffsetCurve) continue;
                REQUIRE(loaded == nullptr);
                loaded = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            CAPTURE(distance, formats[i]);
            REQUIRE(loaded);
            REQUIRE(loaded->hasGeneralizedSourceDefinition());
            REQUIRE(loaded->sourceDefinition());
            CHECK(loaded->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
            CHECK(loaded->sourceDefinition()->signedDistance == distance);
            CHECK(RS_Spline::geometryFingerprint(loaded->getData()) == cacheFingerprint);
        }

        REQUIRE(f.graphic.undo());
        CHECK_FALSE(previous->isDeleted());
        CHECK(trimGeometry(*previous) == previousGeometry);
        CHECK(replacement->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(previous->isDeleted());
        CHECK_FALSE(replacement->isDeleted());
    }
}

TEST_CASE("T Source update preserves parabola cusp topology under similarity transforms",
          "[gui][lc-offsetcurve][source-update][typed-source][parabola][cusp][transform]") {
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    std::size_t fileIndex = 0;
    for (const double scale : {0.1, 1.0, 10.0})
    for (const bool transformed : {false, true})
    for (const double ratio : {1.0, 1.02}) {
        CAPTURE(scale, transformed, ratio);
        const double distance = .5 * scale * ratio;
        const double angle = transformed ? .37 : 0.0;
        const double cosine = std::cos(angle), sine = std::sin(angle);
        const RS_Vector translation = transformed ? RS_Vector{2 * scale, -scale} : RS_Vector{};
        const auto mapPoint = [&](RS_Vector point) {
            point *= scale;
            return RS_Vector{cosine * point.x - sine * point.y,
                             sine * point.x + cosine * point.y} + translation;
        };
        const LC_ParabolaData sourceData{{mapPoint({-1, 1}), mapPoint({0, -1}), mapPoint({1, 1})}};
        Drawing<false> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, distance, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        const auto direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, distance),
            LC_CurveOffset::makeDirectOptions(*parabola, distance, 1e-4),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const std::size_t expectedBranches = ratio == 1.0 ? 1u : 3u;
        REQUIRE(direct.branches.size() == expectedBranches);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        CHECK(update.lastReport().refused == 0);
        CHECK(previous->isDeleted());
        LC_OffsetCurve* replacement = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(replacement == nullptr);
            replacement = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(replacement);
        REQUIRE(replacement->sourceDefinition());
        CHECK(replacement->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(replacement->sourceDefinition()->signedDistance == distance);
        std::size_t separators = 0;
        const auto& knots = replacement->getData().knotslist;
        for (std::size_t i = 0; i < knots.size();) {
            std::size_t next = i + 1;
            while (next < knots.size() && knots[next] == knots[i]) ++next;
            if (i > 0 && next < knots.size() && next - i == replacement->getData().degree + 1)
                ++separators;
            i = next;
        }
        CHECK(separators == expectedBranches - 1);
        const auto replacementGeometry = trimGeometry(*replacement);
        const auto cacheFingerprint = RS_Spline::geometryFingerprint(replacement->getData());
        for (const auto format : formats) {
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("parabola-cusp-similarity-%1").arg(fileIndex++) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            LC_OffsetCurve* loaded = nullptr;
            for (auto* entity : live(reopened)) {
                if (entity->rtti() != RS2::EntityOffsetCurve) continue;
                REQUIRE(loaded == nullptr);
                loaded = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            CAPTURE(scale, transformed, ratio, format);
            REQUIRE(loaded);
            REQUIRE(loaded->sourceDefinition());
            CHECK(loaded->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
            CHECK(loaded->sourceDefinition()->signedDistance == distance);
            CHECK(RS_Spline::geometryFingerprint(loaded->getData()) == cacheFingerprint);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(previous->isDeleted());
        CHECK(replacement->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(previous->isDeleted());
        CHECK_FALSE(replacement->isDeleted());
        CHECK(trimGeometry(*replacement) == replacementGeometry);
    }
}

TEST_CASE("T Source update preserves opposite-side cusp topology for an asymmetric parabola",
          "[gui][lc-offsetcurve][source-update][typed-source][parabola][cusp][asymmetric]") {
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    std::size_t fileIndex = 0;
    for (const double scale : {0.1, 1.0, 10.0})
    for (const bool transformed : {false, true})
    for (const double ratio : {1.0, 1.02}) {
        CAPTURE(scale, transformed, ratio);
        const double distance = -2.25 * scale * ratio;
        const double angle = transformed ? .37 : 0.0;
        const double cosine = std::cos(angle), sine = std::sin(angle);
        const RS_Vector translation = transformed ? RS_Vector{2 * scale, -scale} : RS_Vector{};
        const auto mapPoint = [&](RS_Vector point) {
            point *= scale;
            return RS_Vector{cosine * point.x - sine * point.y,
                             sine * point.x + cosine * point.y} + translation;
        };
        const LC_ParabolaData sourceData{{mapPoint({-1, 0}), mapPoint({0, 1}), mapPoint({2, 0})}};
        Drawing<false> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {10 * scale, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, std::abs(distance), true);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        auto* parabola = new LC_Parabola(&f.graphic, sourceData);
        f.graphic.addEntity(parabola);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        const auto direct = LC_CurveOffset::buildDirectBranches(*parabola,
            LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Right, std::abs(distance)),
            LC_CurveOffset::makeDirectOptions(*parabola, std::abs(distance), 1e-4),
            LC_CurveOffset::makeDirectSourceBudget());
        REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
        const std::size_t expectedBranches = 2u;
        REQUIRE(direct.branches.size() == expectedBranches);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Parabola);
        update.use(parabola);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        CHECK(update.lastReport().refused == 0);
        CHECK(previous->isDeleted());
        LC_OffsetCurve* replacement = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(replacement == nullptr);
            replacement = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(replacement);
        REQUIRE(replacement->sourceDefinition());
        CHECK(replacement->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
        CHECK(replacement->sourceDefinition()->signedDistance == distance);
        std::size_t separators = 0;
        const auto& knots = replacement->getData().knotslist;
        for (std::size_t i = 0; i < knots.size();) {
            std::size_t next = i + 1;
            while (next < knots.size() && knots[next] == knots[i]) ++next;
            if (i > 0 && next < knots.size() && next - i == replacement->getData().degree + 1)
                ++separators;
            i = next;
        }
        CHECK(separators == expectedBranches - 1);
        const auto replacementGeometry = trimGeometry(*replacement);
        const auto cacheFingerprint = RS_Spline::geometryFingerprint(replacement->getData());
        for (const auto format : formats) {
            const bool dwg = format == RS2::FormatDWG || format == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("asymmetric-parabola-cusp-%1").arg(fileIndex++) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, format));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                CHECK_FALSE(document.object().value("OBJECTS").toArray().isEmpty());
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, format));
            LC_OffsetCurve* loaded = nullptr;
            for (auto* entity : live(reopened)) {
                if (entity->rtti() != RS2::EntityOffsetCurve) continue;
                REQUIRE(loaded == nullptr);
                loaded = dynamic_cast<LC_OffsetCurve*>(entity);
            }
            CAPTURE(scale, transformed, ratio, format);
            REQUIRE(loaded);
            REQUIRE(loaded->sourceDefinition());
            CHECK(loaded->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
            CHECK(loaded->sourceDefinition()->signedDistance == distance);
            CHECK(RS_Spline::geometryFingerprint(loaded->getData()) == cacheFingerprint);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(previous->isDeleted());
        CHECK(replacement->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(previous->isDeleted());
        CHECK_FALSE(replacement->isDeleted());
        CHECK(trimGeometry(*replacement) == replacementGeometry);
    }
}

TEST_CASE("Sinusoidal Trim Two resolves multiple roots across operand roles",
          "[lc-offsetcurve][trim-action][polyline][multi-root][sinusoidal]") {
    Drawing<true> f;
    RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
    auto initial = LC_OffsetCurve::create(seed, .15, false);
    REQUIRE(initial);
    auto* previous = initial.entity.release(); f.graphic.addEntity(previous);
    auto* source = new RS_Polyline(&f.graphic);
    constexpr unsigned sampleSegments = 32;
    for (unsigned i = 0; i <= sampleSegments; ++i) {
        const double x = .8 * double(i);
        source->addVertex({x, .5 * std::sin(.3 * x)});
    }
    source->endPolyline(); f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity*>{previous}, true);
    UpdateSourceProbe update(&f.context);
    update.init(0); update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline); update.use(source);
    lc::test::awaitUpdate(update);
    REQUIRE(update.lastReport().updated == 1);
    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(f.graphic)) {
        if (entity->rtti() != RS2::EntityOffsetCurve) continue;
        native = dynamic_cast<LC_OffsetCurve*>(entity);
        REQUIRE(native);
    }
    REQUIRE(native);
    const auto spanCount = [](const RS_SplineData& data) {
        std::size_t count = 0;
        for (std::size_t i = 0; i < data.knotslist.size();) {
            const double knot = data.knotslist[i++];
            while (i < data.knotslist.size() && data.knotslist[i] == knot) ++i;
            ++count;
        }
        return count - 1;
    };
    const auto before = RS_Spline::geometryFingerprint(native->getData());
    const auto breaks = native->getBreakParameters(); REQUIRE(breaks.size() > sampleSegments);
    constexpr double lineY = -.3;
    auto* line = new RS_Line(&f.graphic, RS_LineData{{-16, lineY}, {42, lineY}});
    f.graphic.addEntity(line);
    const RS_Vector linePick{40, lineY};
    RS_SplineData lineCache{1, false};
    lineCache.controlPoints = {{-16, lineY}, {42, lineY}};
    lineCache.knotslist = {0, 0, 1, 1}; lineCache.weights = {1, 1};
    const auto byLine = LC_OffsetCacheTrim::prepare(lineCache, *native, {linePick});
    const auto afterSecond = RS_Spline::geometryFingerprint(native->getData());
    REQUIRE(byLine.roots.size() == 2);
    const auto& root = byLine.roots.front().isolation;
    const double nativeParameter = .5 * (root.parameterB.lo() + root.parameterB.hi()) + .001;
    const auto nativePick = native->getPointAt(nativeParameter);
    const auto byCurve = LC_OffsetCacheTrim::prepare(native->getData(), *line, {nativePick});
    const auto afterFirst = RS_Spline::geometryFingerprint(native->getData());
    CAPTURE(spanCount(native->getData()), native->getData().controlPoints.size(),
            native->getData().knotslist.size(), byCurve.work.inputSpans, byLine.work.inputSpans,
            byCurve.rootCount, byLine.rootCount, static_cast<int>(byCurve.refusal),
            static_cast<int>(byLine.refusal));
    CHECK(before == afterFirst);
    CHECK(before == afterSecond);
    CHECK(byCurve.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(byLine.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(byLine.rootCount == 2);
    CHECK(byCurve.rootCount > 0);
    const auto overlaps = [](const LC_Interval& a, const LC_Interval& b) {
        return a.isValid() && b.isValid() && a.lo() <= b.hi() && b.lo() <= a.hi();
    };
    CHECK(std::any_of(byCurve.roots.begin(), byCurve.roots.end(), [&](const auto& selectedRoot) {
        return std::any_of(byLine.roots.begin(), byLine.roots.end(), [&](const auto& fullRoot) {
            return overlaps(selectedRoot.worldX, fullRoot.worldX) &&
                   overlaps(selectedRoot.worldY, fullRoot.worldY);
        });
    }));
    LC_DocumentModificationBatch directBatch;
    const auto directEpoch = f.graphic.undoStateEpoch();
    const auto direct = RS_Modification::trimStoredCache(f.graphic, *native, nativePick,
        *line, linePick, true, directBatch);
    REQUIRE(direct.result);
    CHECK_FALSE(direct.cacheRefusal.has_value());
    CHECK(directBatch.entitiesToAdd.size() <= 16);
    CHECK(directBatch.entitiesToDelete.size() == 2);
    CHECK(f.graphic.undoStateEpoch() == directEpoch);
    CHECK_FALSE(native->isDeleted()); CHECK_FALSE(line->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
    qDeleteAll(directBatch.entitiesToAdd);
    for (const bool nativeFirst : {false, true}) {
        CAPTURE(nativeFirst);
        if (f.action->isFinished()) f.action = std::make_unique<CacheTrim<true>>(&f.context);
        const auto firstPick = nativeFirst ? nativePick : linePick;
        const auto secondPick = nativeFirst ? linePick : nativePick;
        f.action->click(firstPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto epoch = f.graphic.undoStateEpoch();
        f.action->hover(secondPick);
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(line->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == epoch);
        f.action->click(secondPick);
        REQUIRE(native->isDeleted()); REQUIRE(line->isDeleted());
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted()); CHECK_FALSE(line->isDeleted());
    }
}

TEST_CASE("Closed high-segment polyline Trim Two distinguishes connected and "
          "overlapping offsets",
          "[lc-offsetcurve][trim-action][polyline][closed][high-segment]") {
    const bool pinSegmentCount = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_HIGH_SEGMENTS");
    const bool pinSide = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_CLOSED_HIGH_SIDE");
    const int requestedSegmentCount =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CLOSED_HIGH_SEGMENTS");
    const int requestedSide = qEnvironmentVariableIntValue("LC_OFFSET_TRIM_CLOSED_HIGH_SIDE");
    REQUIRE_FALSE((pinSegmentCount && requestedSegmentCount != 256 && requestedSegmentCount != 512 &&
                   requestedSegmentCount != 1024 && requestedSegmentCount != 2048));
    REQUIRE_FALSE((pinSide && (requestedSide < 0 || requestedSide > 1)));
    const unsigned segmentCount = GENERATE(256u, 512u, 1024u, 2048u);
    const bool towardCentre = GENERATE(true, false);
    if (pinSegmentCount && segmentCount != static_cast<unsigned>(requestedSegmentCount)) return;
    if (pinSide && towardCentre != bool(requestedSide)) return;
    CAPTURE(segmentCount, towardCentre);
    Drawing<true> f;
    const qint64 requestedPreviewTimeout = qEnvironmentVariableIntValue("LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS");
    if (requestedPreviewTimeout > 0) {
      const qint64 previewDeadline = std::clamp<qint64>(requestedPreviewTimeout,
          LC_OffsetWorkerClient::Deadlines::preview, LC_OffsetWorkerClient::Deadlines::commit);
      LC_OffsetTrimWorkerTestAccess::previewDeadline(LC_ActionModifyTrimTestAccess::worker(*f.action),
          previewDeadline);
      LC_ActionModifyTrimTestAccess::previewDeadline(*f.action, previewDeadline);
    }
    RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
    auto initial = LC_OffsetCurve::create(seed, .15, towardCentre);
    REQUIRE(initial);
    auto *previous = initial.entity.release();
    f.graphic.addEntity(previous);

    constexpr double radius = 10.0;
    auto *source = new RS_Polyline(&f.graphic);
    for (unsigned i = 0; i < segmentCount; ++i) {
      const double angle =
          2.0 * std::acos(-1.0) * static_cast<double>(i) / segmentCount;
      source->addVertex({radius * std::cos(angle), radius * std::sin(angle)});
    }
    source->setClosed(true);
    source->endPolyline();
    f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity *>{previous}, true);

    const auto sourceUpdateEpoch = f.graphic.undoStateEpoch();
    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline);
    update.use(source);
    lc::test::awaitUpdate(update);
    if (segmentCount == 2048 && update.lastReport().updated == 0) {
      CHECK(update.lastReport().refused == 1);
      REQUIRE(update.lastReport().outcomes.size() == 1);
      CHECK_FALSE(update.lastReport().outcomes.front().refusal.isEmpty());
      CHECK_FALSE(previous->isDeleted());
      CHECK_FALSE(source->isDeleted());
      CHECK(f.graphic.undoStateEpoch() == sourceUpdateEpoch);
      return;
    }
    for (const auto& outcome : update.lastReport().outcomes) INFO(outcome.refusal.toStdString());
    REQUIRE(update.lastReport().updated == 1);

    LC_OffsetCurve *native = nullptr;
    for (auto *entity : live(f.graphic)) {
      if (entity->rtti() != RS2::EntityOffsetCurve)
        continue;
      REQUIRE(native == nullptr);
      native = dynamic_cast<LC_OffsetCurve *>(entity);
    }
    REQUIRE(native);
    REQUIRE(native->sourceDefinition());
    CHECK(native->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    const auto before = RS_Spline::geometryFingerprint(native->getData());
    const auto &nativeData = native->getData();
    REQUIRE_FALSE(nativeData.controlPoints.empty());
    const double cacheEndpointGap = std::hypot(
        nativeData.controlPoints.front().x - nativeData.controlPoints.back().x,
        nativeData.controlPoints.front().y - nativeData.controlPoints.back().y);
    CHECK_FALSE(nativeData.m_closedFlag);
    CHECK(cacheEndpointGap == 0.0);
    if (segmentCount >= 512) {
      CHECK(nativeData.controlPoints.size() > segmentCount);
      if (towardCentre) {
        const double pi = std::acos(-1.0);
        const double expectedRadius = radius + .15 / std::cos(pi / static_cast<double>(segmentCount));
        double maximumRadialError = 0.0;
        for (const RS_Vector& point : nativeData.controlPoints) {
          maximumRadialError = std::max(maximumRadialError,
              std::abs(point.magnitude() - expectedRadius));
        }
        CAPTURE(expectedRadius, maximumRadialError);
        CHECK(maximumRadialError < 3e-4);
      }
      else {
        double minimumSupportClearance = std::numeric_limits<double>::infinity();
        for (const RS_Vector& point : nativeData.controlPoints) {
          for (unsigned edge = 0; edge < segmentCount; ++edge) {
            const RS_Vector start = source->getVertex(static_cast<int>(edge));
            const RS_Vector end = source->getVertex(static_cast<int>((edge + 1) % segmentCount));
            const RS_Vector direction = end - start;
            const double length = direction.magnitude();
            const double signedSide =
                (direction.x * (point.y - start.y) - direction.y * (point.x - start.x)) / length;
            minimumSupportClearance = std::min(minimumSupportClearance, signedSide - .15);
          }
        }
        CAPTURE(minimumSupportClearance);
        CHECK(minimumSupportClearance >= -3e-4);
      }
    }

    const double lineY = segmentCount == 2048 ? 1.4142135623730951 : 1.337;
    auto *line =
        new RS_Line(&f.graphic, RS_LineData{{-15, lineY}, {15, lineY}});
    f.graphic.addEntity(line);
    const RS_Vector linePick{14, lineY};
    RS_SplineData lineCache{1, false};
    lineCache.controlPoints = {{-15, lineY}, {15, lineY}};
    lineCache.knotslist = {0, 0, 1, 1};
    lineCache.weights = {1, 1};

    const auto byLine =
        LC_OffsetCacheTrim::prepare(lineCache, *native, {linePick});
    REQUIRE(byLine.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(byLine.rootCount == 2);
    const auto &rightRoot = byLine.roots.back().isolation;
    double nativeFirst = 0.0, nativeLast = 0.0;
    REQUIRE(native->getParameterDomain(nativeFirst, nativeLast));
    REQUIRE(nativeLast > nativeFirst);
    const double rootParameter =
        .5 * (rightRoot.parameterB.lo() + rightRoot.parameterB.hi());
    const double nativeParameter = rootParameter + (nativeLast - rootParameter) * .5;
    const RS_Vector nativePick = native->getPointAt(nativeParameter);
    const auto byCurve =
        LC_OffsetCacheTrim::prepare(native->getData(), *line, {nativePick});
    CAPTURE(byCurve.rootCount, static_cast<int>(byCurve.refusal),
            byCurve.work.intersections.totalBoxPairs,
            byCurve.work.intersections.generatedLeaves, source->isClosed(),
            source->size(), native->getData().m_closedFlag,
            native->getData().controlPoints.size(),
            native->getData().knotslist.size(), cacheEndpointGap);
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
    REQUIRE(byCurve.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(byCurve.rootCount == 2);
    const auto overlaps = [](const LC_Interval &a, const LC_Interval &b) {
      return a.isValid() && b.isValid() && a.lo() <= b.hi() && b.lo() <= a.hi();
    };
    CHECK(std::any_of(
        byCurve.roots.begin(), byCurve.roots.end(),
        [&](const auto &selectedRoot) {
          return std::any_of(
              byLine.roots.begin(), byLine.roots.end(),
              [&](const auto &fullRoot) {
                return overlaps(selectedRoot.worldX, fullRoot.worldX) &&
                       overlaps(selectedRoot.worldY, fullRoot.worldY);
              });
        }));

    const auto epoch = f.graphic.undoStateEpoch();
    const auto entityCount = live(f.graphic).size();
    if (towardCentre) {
      f.action->click(linePick);
      REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
      CHECK(f.action->caughtAt(nativePick) == native);
      f.action->hover(nativePick);
    }
    else {
      f.action->contextTarget(native, nativePick);
      CHECK(f.action->caughtAt(linePick) == line);
      f.action->hover(linePick);
    }
    if (requestedPreviewTimeout > 0 && f.action->m_preview->isEmpty()) {
      CHECK_FALSE(native->isDeleted());
      CHECK_FALSE(line->isDeleted());
      CHECK(f.graphic.undoStateEpoch() == epoch);
      CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
      return;
    }
    CHECK_FALSE(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(line->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == epoch);
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
    f.action->click(towardCentre ? nativePick : linePick);
    REQUIRE(native->isDeleted());
    REQUIRE(line->isDeleted());
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
    const auto expected = live(f.graphic);
    for (std::size_t i = 0; i < formats.size(); ++i) {
      const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
      const auto file = std::filesystem::path(directory.filePath(
          QStringLiteral("closed-polyline-trim-two-%1-%2-%3")
              .arg(segmentCount).arg(towardCentre).arg(i) +
              (dwg ? ".dwg" : ".dxf")).toStdString());
      REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
      std::vector<const RS_Entity*> reopenedEntities;
      for (const auto* entity : live(reopened)) {
        CHECK(entity->rtti() != RS2::EntityOffsetCurve);
        reopenedEntities.push_back(entity);
      }
      CAPTURE(towardCentre, formats[i]);
      CHECK(sameTrimGeometrySet(expected, reopenedEntities));
    }
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(line->isDeleted());
    CHECK(live(f.graphic).size() == entityCount);
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
}

TEST_CASE("Dense sinusoidal cache maps component roots and enforces the Trim Two output cap",
          "[lc-offsetcurve][trim-action][polyline][multi-root][dense][output-limit]") {
    Drawing<true> f;
    RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
    auto initial = LC_OffsetCurve::create(seed, .15, false);
    REQUIRE(initial);
    auto* previous = initial.entity.release(); f.graphic.addEntity(previous);
    auto* source = new RS_Polyline(&f.graphic);
    constexpr unsigned sampleSegments = 256;
    for (unsigned i = 0; i <= sampleSegments; ++i) {
        const double x = .1 * double(i);
        source->addVertex({x, .5 * std::sin(.3 * x)});
    }
    source->endPolyline(); f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity*>{previous}, true);
    UpdateSourceProbe update(&f.context);
    update.init(0); update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline); update.use(source);
    lc::test::awaitUpdate(update);
    REQUIRE(update.lastReport().updated == 1);
    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(f.graphic)) {
        if (entity->rtti() != RS2::EntityOffsetCurve) continue;
        native = dynamic_cast<LC_OffsetCurve*>(entity);
        REQUIRE(native);
    }
    REQUIRE(native);
    const auto before = RS_Spline::geometryFingerprint(native->getData());
    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() > sampleSegments);
    const auto middleSpan = (breaks.size() - 2) / 2;
    const double parameter = breaks[middleSpan] + .43 *
        (breaks[middleSpan + 1] - breaks[middleSpan]);
    const double lineY = native->getPointAt(parameter).y;
    auto* line = new RS_Line(&f.graphic, RS_LineData{{-16, lineY}, {42, lineY}});
    f.graphic.addEntity(line);
    const RS_Vector linePick{40, lineY};
    RS_SplineData lineCache{1, false};
    lineCache.controlPoints = {{-16, lineY}, {42, lineY}};
    lineCache.knotslist = {0, 0, 1, 1}; lineCache.weights = {1, 1};
    const auto byLine = LC_OffsetCacheTrim::prepare(lineCache, *native, {linePick});
    REQUIRE(byLine.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(byLine.rootCount == 2);
    const RS_Vector nativePick = native->getPointAt(
        breaks[middleSpan + 20] + .5 * (breaks[middleSpan + 21] - breaks[middleSpan + 20]));
    const auto byCurve = LC_OffsetCacheTrim::prepare(native->getData(), *line, {nativePick});
    CHECK(byCurve.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(byCurve.rootCount == 1);
    CHECK(byCurve.fragments.size() > LC_StoredCacheTrimOptions::maxOutputEntitiesLimit);
    const auto& selectedRoot = byCurve.roots.front();
    CHECK(std::any_of(byLine.roots.begin(), byLine.roots.end(), [&](const auto& fullRoot) {
        return selectedRoot.worldX.lo() <= fullRoot.worldX.hi() &&
               fullRoot.worldX.lo() <= selectedRoot.worldX.hi() &&
               selectedRoot.worldY.lo() <= fullRoot.worldY.hi() &&
               fullRoot.worldY.lo() <= selectedRoot.worldY.hi();
    }));

    LC_DocumentModificationBatch batch;
    const auto epoch = f.graphic.undoStateEpoch();
    const auto refused = RS_Modification::trimStoredCache(f.graphic, *native, nativePick,
        *line, linePick, true, batch);
    CHECK_FALSE(refused.result);
    REQUIRE(refused.cacheRefusal == LC_OffsetCacheTrim::Refusal::LimitExceeded);
    CHECK(batch.entitiesToAdd.isEmpty());
    CHECK(batch.entitiesToDelete.isEmpty());
    CHECK(f.graphic.undoStateEpoch() == epoch);
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(line->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == before);
}

TEST_CASE("T Trim Two admits exactly sixteen outputs and refuses seventeen atomically",
          "[gui][lc-offsetcurve][trim-action][trim-output-limit][typed-source]") {
    for (const std::size_t farComponents : {1u, 2u}) for (const bool nativeFirst : {false, true}) {
        CAPTURE(farComponents, nativeFirst);
        Drawing<true> f;
        auto* native = addNative(f.graphic);

        RS_SplineData cutterData{1, false};
        std::vector<double> xValues;
        for (std::size_t i = 0; i < 14; ++i) xValues.push_back(-1.8 + 3.6 * double(i) / 13.0);
        for (std::size_t i = 0; i < farComponents; ++i) xValues.push_back(4.0 + double(i));
        cutterData.knotslist = {0, 0};
        for (std::size_t i = 0; i < xValues.size(); ++i) {
            const double x = xValues[i];
            cutterData.controlPoints.push_back({x, -3});
            cutterData.controlPoints.push_back({x, 3});
            cutterData.weights.push_back(1);
            cutterData.weights.push_back(1);
            const double nextKnot = double(i + 1);
            cutterData.knotslist.insert(cutterData.knotslist.end(), {nextKnot, nextKnot});
        }
        RS_Spline* cutter = new RS_Spline(&f.graphic, cutterData);
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick{2, 0};
        const RS_Vector cutterPick{-1.5, -2};
        f.action->click(nativeFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewEpoch = f.graphic.undoStateEpoch();
        f.action->hover(nativeFirst ? cutterPick : nativePick);
        const std::size_t expectedOutputs = farComponents == 1 ? 16 : 17;
        INFO("preview output count=" << f.action->m_preview->count());
        if (expectedOutputs == 16) {
            REQUIRE(f.action->m_preview->count() == 16);
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == previewEpoch);
            f.action->click(nativeFirst ? cutterPick : nativePick);
            CHECK(native->isDeleted()); CHECK(cutter->isDeleted());
            CHECK(live(f.graphic).size() == 16);
            REQUIRE(f.graphic.undo()); CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            REQUIRE(f.graphic.redo()); CHECK(native->isDeleted()); CHECK(cutter->isDeleted());
        } else {
            CHECK(f.action->m_preview->isEmpty());
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == previewEpoch);
            const auto count = f.graphic.count();
            f.action->click(nativeFirst ? cutterPick : nativePick);
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.count() == count);
            CHECK(f.graphic.undoStateEpoch() == previewEpoch);
            REQUIRE_FALSE(f.context.messages.isEmpty());
            CHECK(f.context.messages.back().contains("nothing changed"));
        }
    }
}
