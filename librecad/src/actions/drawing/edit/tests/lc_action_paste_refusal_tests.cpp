/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <memory>

#include "lc_action_edit_copy_cut.h"
#include "lc_action_edit_paste_to_points.h"
#include "lc_action_edit_paste_transform.h"
#include "lc_actiontestsupport.h"
#include "lc_copyutils.h"
#include "lc_offsetcurve.h"
#include "rs_line.h"
#include "rs_point.h"
#include "rs_spline.h"

namespace {
struct Drawing {
    const bool qtReady{lc::test::application() != nullptr};
    RS_Graphic graphic;
    lc::test::TestGraphicView view;
    LC_ActionContext context;
    Drawing() {
        graphic.initForNewDocument();
        graphic.onLoadingCompleted();
        view.setDocument(&graphic);
        context.setDocumentAndView(&graphic, &view);
    }
    QList<RS_Entity*> live(RS2::EntityType type = RS2::EntityUnknown) const {
        QList<RS_Entity*> result;
        for (auto* entity : graphic)
            if (entity && !entity->isDeleted() &&
                (type == RS2::EntityUnknown || entity->rtti() == type)) result.append(entity);
        return result;
    }
    void copy(QList<RS_Entity*> entities) {
        graphic.select(entities, true);
        LC_CopyUtils::copy({0, 0}, entities, &graphic);
        graphic.select(entities, false);
    }
};

struct Pending {
    LC_DocumentModificationBatch batch;
    ~Pending() { qDeleteAll(batch.entitiesToAdd); }
};

class PastePointsProbe final : public LC_ActionPasteToPoints {
public:
    explicit PastePointsProbe(LC_ActionContext* context) : LC_ActionPasteToPoints(context) {}
    bool run(const QList<RS_Entity*>& points, double factor, LC_DocumentModificationBatch& batch) {
        m_selectedEntities = points;
        setScaleFactor(factor);
        setRemovePointAfterPaste(true);
        return doTriggerModifications(batch);
    }
};

class PasteTransformProbe final : public LC_ActionEditPasteTransform {
public:
    explicit PasteTransformProbe(LC_ActionContext* context) : LC_ActionEditPasteTransform(context) {}
    bool run(double factor, LC_DocumentModificationBatch& batch) {
        *m_referencePoint = {0, 0};
        setFactor(factor);
        setArrayCreated(false);
        return doTriggerModifications(batch);
    }
};

class PasteProbe final : public RS_ActionEditCopyPaste {
public:
    explicit PasteProbe(LC_ActionContext* context) : RS_ActionEditCopyPaste(context, RS2::ActionEditPaste) {
        m_invokedWithControl = true;
    }
    bool run(const RS_Vector& at, LC_DocumentModificationBatch& batch) {
        *m_referencePoint = at;
        return doTriggerModifications(batch);
    }
};

RS_Spline* makeSpline(Drawing& drawing, double tolerance) {
    RS_SplineData data{1, false};
    data.controlPoints = {{0, 0}, {2, 0}};
    data.weights = {1, 1}; data.knotslist = {0, 0, 1, 1};
    data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
    data.fitTolerance = tolerance;
    auto* spline = new RS_Spline(&drawing.graphic, data);
    drawing.graphic.addEntity(spline);
    return spline;
}
}

TEST_CASE("Paste actions report an entirely refused spline without removing targets",
          "[paste-action][spline][scale-refusal]") {
    for (const bool overflow : {false, true}) {
        INFO("overflow=" << overflow);
        Drawing source;
        auto* spline = makeSpline(source, overflow ? std::numeric_limits<double>::max()
                                                   : std::numeric_limits<double>::denorm_min());
        source.copy({spline});
        Drawing destination;
        auto* first = new RS_Point(&destination.graphic, RS_Vector{10, 10});
        auto* second = new RS_Point(&destination.graphic, RS_Vector{20, 20});
        destination.graphic.addEntity(first); destination.graphic.addEntity(second);
        const double factor = overflow ? 2.0 : .25;
        PastePointsProbe points(&destination.context);
        Pending pending;
        CHECK_FALSE(points.run({first, second}, factor, pending.batch));
        CHECK(pending.batch.entitiesToAdd.isEmpty());
        CHECK(pending.batch.entitiesToDelete.isEmpty());
        CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
        PasteTransformProbe transform(&destination.context);
        Pending transformPending;
        CHECK_FALSE(transform.run(factor, transformPending.batch));
        CHECK(transformPending.batch.entitiesToAdd.isEmpty());
        CHECK(transformPending.batch.entitiesToDelete.isEmpty());
    }
}

TEST_CASE("Paste to points removes only targets with staged results and supports undo",
          "[paste-action][spline][scale-refusal]") {
    for (const bool partial : {false, true}) {
        INFO("partial=" << partial);
        Drawing source;
        auto* spline = makeSpline(source, partial ? std::numeric_limits<double>::max() : .125);
        QList<RS_Entity*> copied{spline};
        if (partial) {
            auto* line = new RS_Line(&source.graphic, RS_Vector{0, 0}, RS_Vector{1, 0});
            source.graphic.addEntity(line);
            copied.append(line);
        }
        source.copy(copied);
        Drawing destination;
        auto* first = new RS_Point(&destination.graphic, RS_Vector{10, 10});
        auto* second = new RS_Point(&destination.graphic, RS_Vector{20, 20});
        destination.graphic.addEntity(first); destination.graphic.addEntity(second);
        PastePointsProbe action(&destination.context);
        REQUIRE(destination.graphic.undoableModify(destination.view.getViewPort(),
            [&](LC_DocumentModificationBatch& batch) { return action.run({first, second}, 2.0, batch); }));
        CHECK(first->isDeleted()); CHECK(second->isDeleted());
        CHECK(destination.live(partial ? RS2::EntityLine : RS2::EntitySpline).size() == 2);
        REQUIRE(destination.graphic.undo());
        CHECK_FALSE(first->isDeleted()); CHECK_FALSE(second->isDeleted());
        CHECK(destination.live().size() == 2);
        REQUIRE(destination.graphic.redo());
        CHECK(first->isDeleted()); CHECK(second->isDeleted());
        CHECK(destination.live(partial ? RS2::EntityLine : RS2::EntitySpline).size() == 2);
    }
}

TEST_CASE("Paste transform reports successful staged entities",
          "[paste-action][spline][scale-refusal]") {
    Drawing source;
    auto* spline = makeSpline(source, .125);
    source.copy({spline});
    Drawing destination;
    PasteTransformProbe action(&destination.context);
    REQUIRE(destination.graphic.undoableModify(destination.view.getViewPort(),
        [&](LC_DocumentModificationBatch& batch) { return action.run(2.0, batch); }));
    REQUIRE(destination.live(RS2::EntitySpline).size() == 1);
    REQUIRE(destination.graphic.undo());
    CHECK(destination.live().empty());
    REQUIRE(destination.graphic.redo());
    CHECK(destination.live(RS2::EntitySpline).size() == 1);
}

TEST_CASE("Paste to points retains a refused target beside a successful one",
          "[paste-action][spline][scale-refusal]") {
    Drawing source;
    LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1, 0, .1, false};
    definition.distance = .25;
    definition.relTolerance = .01;
    RS_Line carrier{&source.graphic, RS_Vector{1.25, 0},
                    RS_Vector{1.25 * std::cos(.1), 1.25 * std::sin(.1)}};
    LC_OffsetCheckResult checked;
    auto native = LC_OffsetCurve::adopt(carrier, definition, .01, &checked);
    REQUIRE(checked); REQUIRE(native);
    auto* curve = native.release();
    curve->setLayer(source.graphic.getActiveLayer());
    source.graphic.addEntity(curve);
    source.copy({curve});

    Drawing destination;
    auto* accepted = new RS_Point(&destination.graphic, RS_Vector{10, 10});
    auto* refused = new RS_Point(&destination.graphic,
                                 RS_Vector{std::numeric_limits<double>::quiet_NaN(), 0});
    destination.graphic.addEntity(accepted); destination.graphic.addEntity(refused);
    PastePointsProbe action(&destination.context);
    REQUIRE(destination.graphic.undoableModify(destination.view.getViewPort(),
        [&](LC_DocumentModificationBatch& batch) { return action.run({accepted, refused}, 1.0, batch); }));
    CHECK(accepted->isDeleted());
    CHECK_FALSE(refused->isDeleted());
    CHECK(destination.live().size() == 2);
    REQUIRE(destination.graphic.undo());
    CHECK_FALSE(accepted->isDeleted()); CHECK_FALSE(refused->isDeleted());
    CHECK(destination.live().size() == 2);
    REQUIRE(destination.graphic.redo());
    CHECK(accepted->isDeleted()); CHECK_FALSE(refused->isDeleted());
    CHECK(destination.live().size() == 2);
}

TEST_CASE("Ordinary paste reports refusal and successful staging",
          "[paste-action][spline][scale-refusal]") {
    Drawing source;
    LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1, 0, .1, false};
    definition.distance = .25;
    definition.relTolerance = .01;
    RS_Line carrier{&source.graphic, RS_Vector{1.25, 0},
                    RS_Vector{1.25 * std::cos(.1), 1.25 * std::sin(.1)}};
    LC_OffsetCheckResult checked;
    auto native = LC_OffsetCurve::adopt(carrier, definition, .01, &checked);
    REQUIRE(checked); REQUIRE(native);
    auto* curve = native.release();
    curve->setLayer(source.graphic.getActiveLayer());
    source.graphic.addEntity(curve);
    source.copy({curve});

    Drawing destination;
    PasteProbe action(&destination.context);
    Pending refused;
    CHECK_FALSE(action.run({std::numeric_limits<double>::quiet_NaN(), 0}, refused.batch));
    CHECK(refused.batch.entitiesToAdd.isEmpty());
    CHECK(refused.batch.entitiesToDelete.isEmpty());
    REQUIRE(destination.graphic.undoableModify(destination.view.getViewPort(),
        [&](LC_DocumentModificationBatch& batch) { return action.run({10, 10}, batch); }));
    CHECK(destination.live().size() == 1);
    REQUIRE(destination.graphic.undo());
    CHECK(destination.live().empty());
    REQUIRE(destination.graphic.redo());
    CHECK(destination.live().size() == 1);
}
