/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

#include "lc_action_draw_line_parallel.h"
#include "lc_action_draw_line_parallel_through.h"
#include "lc_action_modify_offset.h"
#include "lc_action_modify_revert_direction.h"
#include "lc_action_modify_scale.h"
#include "lc_action_spline_add_point.h"
#include "lc_action_spline_append_point.h"
#include "lc_action_spline_modify_explode.h"
#include "lc_action_spline_remove_between.h"
#include "lc_action_spline_remove_points.h"
#include "lc_actiontestsupport.h"
#include "lc_filtertestsupport.h"
#include "lc_cursoroverlayinfo.h"
#include "lc_parabola.h"
#include "lc_offsetcurve.h"
#include "rs_creation.h"
#include "rs_ellipse.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_modification.h"
#include "rs_polyline.h"
#include "rs_preview.h"
#include "rs_settings.h"
#include "rs_selection.h"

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
};

struct Pending {
    LC_DocumentModificationBatch batch;
    ~Pending() { qDeleteAll(batch.entitiesToAdd); }
};

struct Output {
    QList<RS_Entity*> entities;
    ~Output() { qDeleteAll(entities); }
};

LC_OffsetCurve* native(Drawing& drawing, bool whole = false, bool publish = true) {
    LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1, 0, whole ? 0 : .1, false};
    definition.distance = whole ? 1 : .25;
    definition.relTolerance = .01;
    std::unique_ptr<RS_Entity> carrier;
    if (!whole) {
        carrier = std::make_unique<RS_Line>(&drawing.graphic, RS_Vector{1.25, 0},
            RS_Vector{1.25 * std::cos(.1), 1.25 * std::sin(.1)});
    } else {
        RS_SplineData data{3, false};
        std::array<RS_Vector, 4> net{{{2, 0}, {2, 9. / 8}, {9. / 8, 2}, {0, 2}}};
        for (unsigned quadrant = 0; quadrant < 4; ++quadrant) {
            for (unsigned i = quadrant ? 1 : 0; i < 4; ++i) data.controlPoints.push_back(net[i]);
            for (auto& p : net) p = {-p.y, p.x};
        }
        for (unsigned i = 0; i <= 4; ++i)
            for (unsigned n = 0; n < (i == 0 || i == 4 ? 4u : 3u); ++n) data.knotslist.push_back(i);
        data.weights.assign(data.controlPoints.size(), 1);
        data.m_closedFlag = true;
        carrier = std::make_unique<RS_Spline>(&drawing.graphic, data);
    }
    LC_OffsetCheckResult checked;
    auto curve = LC_OffsetCurve::adopt(*carrier, definition, whole ? .02 : .01, &checked);
    CAPTURE(checked.reason);
    REQUIRE(checked);
    REQUIRE(curve);
    REQUIRE(curve->hasEditableDefinition());
    curve->setLayer(drawing.graphic.getActiveLayer());
    curve->setPen(RS_Pen{RS_Color{31, 47, 79}, RS2::Width11, RS2::DashLine});
    auto* result = curve.release();
    if (publish) drawing.graphic.addEntity(result);
    return result;
}

void point(const RS_Vector& a, const RS_Vector& b) {
    CHECK(a.valid == b.valid);
    CHECK(a.x == Catch::Approx(b.x).margin(1e-12));
    CHECK(a.y == Catch::Approx(b.y).margin(1e-12));
    CHECK(a.z == b.z);
}

void points(const std::vector<RS_Vector>& a, const std::vector<RS_Vector>& b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) { CAPTURE(i); point(a[i], b[i]); }
}

void exactPoint(const RS_Vector& a, const RS_Vector& b) {
    CHECK(a.valid == b.valid);
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    CHECK(a.z == b.z);
}

void cache(const RS_SplineData& a, const RS_SplineData& b) {
    CHECK(a.degree == b.degree);
    CHECK(a.type == b.type);
    CHECK(a.savedOpenType == b.savedOpenType);
    CHECK(a.knotslist == b.knotslist);
    CHECK(a.weights == b.weights);
    CHECK(a.savedOpenKnots == b.savedOpenKnots);
    CHECK(a.m_closedFlag == b.m_closedFlag);
    CHECK(a.m_periodicFlag == b.m_periodicFlag);
    points(a.controlPoints, b.controlPoints);
    points(a.fitPoints, b.fitPoints);
}

struct Source {
    const LC_OffsetCurve& curve;
    const RS_SplineData data;
    const LC_EllipseOffsetDefinition definition;
    const std::vector<RS_Vector> grips;
    const RS_Vector* storage;
    const unsigned long long id;
    const unsigned long long lineage;
    RS_EntityContainer* const parent;
    RS_Layer* const layer;
    const RS_Pen pen;
    const bool defined;
    const bool consistent;
    std::vector<const RS_Entity*> children;
    std::vector<RS_Vector> ends;
    explicit Source(const LC_OffsetCurve& c) : curve(c), data(c.getData()), definition(c.definition()),
        grips(c.cachedDefinitionGrips()), storage(c.getData().controlPoints.data()), id(c.getId()),
        lineage(c.lineage()), parent(c.getParent()), layer(c.getLayer(false)), pen(c.getPen(false)),
        defined(c.isDefined()), consistent(c.isConsistent()) {
        for (const auto* child : c) {
            children.push_back(child);
            ends.push_back(child->getStartpoint());
            ends.push_back(child->getEndpoint());
        }
    }
    void check(bool stableObjects = true) const {
        cache(curve.getData(), data);
        for (std::size_t i = 0; i < data.controlPoints.size(); ++i)
            exactPoint(curve.getData().controlPoints[i], data.controlPoints[i]);
        if (stableObjects) CHECK(curve.getData().controlPoints.data() == storage);
        CHECK(curve.getId() == id);
        CHECK(curve.lineage() == lineage);
        CHECK(curve.getParent() == parent);
        CHECK(curve.getLayer(false) == layer);
        CHECK(curve.getPen(false) == pen);
        CHECK(curve.isDefined() == defined);
        CHECK(curve.isConsistent() == consistent);
        exactPoint(curve.definition().basis.center, definition.basis.center);
        exactPoint(curve.definition().basis.majorP, definition.basis.majorP);
        CHECK(curve.definition().basis.ratio == definition.basis.ratio);
        CHECK(curve.definition().basis.angle1 == definition.basis.angle1);
        CHECK(curve.definition().basis.angle2 == definition.basis.angle2);
        CHECK(curve.definition().basis.reversed == definition.basis.reversed);
        CHECK(curve.definition().distance == definition.distance);
        CHECK(curve.definition().towardCentre == definition.towardCentre);
        CHECK(curve.definition().cacheReversed == definition.cacheReversed);
        points(curve.cachedDefinitionGrips(), grips);
        REQUIRE(curve.count() == children.size());
        for (std::size_t i = 0; i < children.size(); ++i) {
            const auto* actual = curve.entityAt(static_cast<int>(i));
            REQUIRE(actual);
            if (stableObjects) CHECK(actual == children[i]);
            exactPoint(actual->getStartpoint(), ends[2 * i]);
            exactPoint(actual->getEndpoint(), ends[2 * i + 1]);
        }
    }
};

RS_Vector sidePoint(const RS_Spline& spline, double distance = .2) {
    const auto a = spline.getStartpoint(), b = spline.getEndpoint();
    const auto d = b - a;
    REQUIRE(d.magnitude() > RS_TOLERANCE);
    return (a + b) / 2 + RS_Vector{-d.y, d.x} * (distance / d.magnitude());
}

void sameGeometry(const RS_Entity& a, const RS_Entity& b) {
    REQUIRE(a.rtti() == b.rtti());
    REQUIRE(a.rtti() != RS2::EntityOffsetCurve);
    if (a.rtti() == RS2::EntitySpline) {
        cache(static_cast<const RS_Spline&>(a).getData(), static_cast<const RS_Spline&>(b).getData());
    } else if (a.isContainer()) {
        const auto& x = static_cast<const RS_EntityContainer&>(a);
        const auto& y = static_cast<const RS_EntityContainer&>(b);
        REQUIRE(x.count() == y.count());
        for (unsigned i = 0; i < x.count(); ++i) sameGeometry(*x.entityAt(i), *y.entityAt(i));
    } else {
        point(a.getStartpoint(), b.getStartpoint());
        point(a.getEndpoint(), b.getEndpoint());
    }
}

void sameOutput(const Output& a, const Output& b) {
    REQUIRE_FALSE(a.entities.isEmpty());
    REQUIRE(a.entities.size() == b.entities.size());
    for (int i = 0; i < a.entities.size(); ++i) sameGeometry(*a.entities[i], *b.entities[i]);
}

void append(std::vector<RS_Entity*>&& entities, Output& output) {
    for (auto* entity : entities) output.entities.append(entity);
}

class ParallelProbe final : public LC_ActionDrawLineParallel {
public:
    explicit ParallelProbe(LC_ActionContext* context) : LC_ActionDrawLineParallel(context, RS2::ActionDrawLineParallel) {}
    using LC_ActionDrawLineParallel::doInitWithContextEntity;
    using LC_ActionDrawLineParallel::doTriggerModifications;
    void hover(const RS_Vector& p) {
        const auto e = lc::test::eventAt(p.x, p.y);
        onMouseMoveEvent(InitialActionStatus, &e);
    }
    void click(const RS_Vector& p) {
        const auto e = lc::test::eventAt(p.x, p.y);
        onMouseLeftButtonRelease(InitialActionStatus, &e);
    }
};

class ThroughProbe final : public LC_ActionDrawLineParallelThrough {
public:
    explicit ThroughProbe(LC_ActionContext* context) : LC_ActionDrawLineParallelThrough(context) {}
    using LC_ActionDrawLineParallelThrough::doInitWithContextEntity;
    using LC_ActionDrawLineParallelThrough::doTriggerModifications;
    RS_Entity* source() const { return m_entity; }
    void through(const RS_Vector& p) { *m_coord = p; }
    void choose(const RS_Vector& p) {
        const auto e = lc::test::eventAt(p.x, p.y);
        onMouseLeftButtonRelease(SetEntity, &e);
    }
};

class OffsetProbe final : public LC_ActionModifyOffset {
public:
    explicit OffsetProbe(LC_ActionContext* context) : LC_ActionModifyOffset(context) {}
    bool acceptsNative() const { return m_catchForSelectionEntityTypes.contains(RS2::EntityOffsetCurve); }
    bool run(RS_Entity* entity, const RS_Vector& p, LC_DocumentModificationBatch& batch) {
        m_selectedEntities = {entity};
        m_offsetData->coord = p;
        m_offsetData->distance = .125;
        m_offsetData->keepOriginals = true;
        m_offsetData->useCurrentLayer = false;
        m_offsetData->useCurrentAttributes = false;
        CHECK_FALSE(m_offsetData->asOffsetCurve);
        return doTriggerModifications(batch);
    }
};

class ReverseProbe final : public LC_ActionModifyRevertDirection {
public:
    explicit ReverseProbe(LC_ActionContext* context) : LC_ActionModifyRevertDirection(context) {}
    using LC_ActionModifyRevertDirection::isEntityAllowedToSelect;
    bool run(const QList<RS_Entity*>& entities, LC_DocumentModificationBatch& batch) {
        m_selectedEntities = entities;
        return doTriggerModifications(batch);
    }
};

class ScaleProbe final : public LC_ActionModifyScale {
public:
    explicit ScaleProbe(LC_ActionContext* context) : LC_ActionModifyScale(context) {}
    bool run(const QList<RS_Entity*>& entities, const double factor, LC_DocumentModificationBatch& batch) {
        m_selectedEntities = entities;
        setExplicitFactor(true); // Selecting the reference point does not trigger the action.
        onCoordinateEvent(SetReferencePoint, false, {0, 0});
        setIsotropicScaling(true);
        setFactorX(factor);
        return doTriggerModifications(batch);
    }
};

class ExplodeProbe final : public LC_ActionSplineExplode {
public:
    explicit ExplodeProbe(LC_ActionContext* context) : LC_ActionSplineExplode(context) {
        setUseCustomSegmentsCount(true);
        setSegmentsCountValue(8);
        setUseCurrentLayer(false);
        setUseCurrentAttributes(false);
    }
    using LC_ActionSplineExplode::mayModifySplineEntity;
    using LC_ActionSplineExplode::createModifiedSplineEntity;
    using LC_ActionSplineExplode::fillStrokePoints;
    using LC_ActionSplineExplode::fillStrokeComponents;
    RS_Preview* preview() { return m_preview.get(); }
    void enableInfoCursor() { m_infoCursorOverlayPrefs->enabled=true; }
    QString infoMessage() const { return m_infoCursorOverlayData->getZone2(); }
    void hover(const RS_Vector& point) {
        const auto event=lc::test::eventAt(point.x,point.y);
        onMouseMove(point, SetEntity, &event);
    }
    bool run(RS_Entity* entity, LC_DocumentModificationBatch& batch) {
        m_entityToModify = entity;
        return doTriggerModifications(batch);
    }
};

template <typename Action>
class ControlProbe final : public Action {
public:
    explicit ControlProbe(LC_ActionContext* context) : Action(context) {}
    using Action::mayModifySplineEntity;
    using LC_ActionSplineModifyBase::doInitWithContextEntity;
    RS_Entity* source() const { return this->m_entityToModify; }
    void click(const RS_Vector& point) {
        const auto event = lc::test::eventAt(point.x, point.y);
        this->onMouseLeftButtonRelease(this->getStatus(), &event);
    }
};

template <typename Action>
void excludesNative(Drawing& drawing, LC_OffsetCurve& curve, RS_Spline& plain) {
    ControlProbe<Action> action(&drawing.context);
    CHECK_FALSE(action.mayModifySplineEntity(&curve));
    CHECK(action.mayModifySplineEntity(&plain));
    action.doInitWithContextEntity(&curve, curve.getStartpoint());
    CHECK(action.source() == nullptr);
    action.doInitWithContextEntity(curve.entityAt(0), curve.getStartpoint());
    CHECK(action.source() == nullptr);
}
}

TEST_CASE("F actions parallel creation offsets the actual native cache as plain geometry", "[lc-offsetcurve][f-actions][parallel]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    const auto plain = curve->toPlainSpline();
    const auto p = sidePoint(*curve);
    Output actual, expected;
    RS_Creation::createParallel(p, .125, 2, curve, false, actual.entities);
    for (int i : {1, 2})
        append(LC_CurveOffset::createLegacyOffset(*plain, p, i * .125), expected);
    sameOutput(actual, expected);
    REQUIRE(actual.entities.size() == 2);
    for (const auto* entity : actual.entities) {
        CHECK(entity->rtti() == RS2::EntityLine);
        CHECK(entity->getLength() == Catch::Approx(curve->getLength()));
        CHECK(entity->getParent() == nullptr);
    }
    CHECK(actual.entities.front()->getStartpoint().distanceTo(curve->getStartpoint()) == Catch::Approx(.125));
    before.check();
}

TEST_CASE("F actions direct parallel creation promotes a native chord to the full cache", "[lc-offsetcurve][f-actions][parallel]") {
    Drawing drawing;
    auto* curve = native(drawing);
    Output owner, chord;
    const auto p = sidePoint(*curve);
    RS_Creation::createParallel(p, .125, 1, curve, false, owner.entities);
    RS_Creation::createParallel(p, .125, 1, curve->entityAt(0), false, chord.entities);
    sameOutput(chord, owner);
    CHECK(chord.entities.front()->getLength() == Catch::Approx(curve->getLength()));
}

TEST_CASE("F actions parallel dispatch covers ellipses and composite polylines",
          "[lc-offsetcurve][f-actions][parallel][source-matrix]") {
    RS_Ellipse ellipse{nullptr, RS_EllipseData{{0, 0}, {3, 0}, .6, 0, 1.4, false}};
    RS_Polyline polyline{nullptr, RS_PolylineData{{0, 0}, {2, 2}, false}};
    polyline.appendVertexs({{{0, 0}, 0.0}, {{2, 0}, 0.0}, {{2, 2}, 0.0}});

    const auto verify = [](RS_Entity& source, const RS_Vector& side) {
        for (const bool preview : {false, true}) {
            CAPTURE(preview, source.rtti());
            Output actual, expected;
            RS_Creation::createParallel(side, .125, 2, &source, false, actual.entities, preview);
            for (int copy = 1; copy <= 2; ++copy)
                append(preview
                    ? LC_CurveOffset::createPreviewOffset(source, side, copy * .125)
                    : LC_CurveOffset::createLegacyOffset(source, side, copy * .125), expected);
            sameOutput(actual, expected);
        }
    };
    verify(ellipse, {0, 4});
    verify(polyline, {1, -1});
}

TEST_CASE("F actions native parallel preview uses the ordinary spline preview engine", "[lc-offsetcurve][f-actions][parallel]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const auto plain = curve->toPlainSpline();
    Output actual, expected;
    const auto p = sidePoint(*curve);
    RS_Creation::createParallel(p, .125, 1, curve, false, actual.entities, true);
    RS_Creation::createParallel(p, .125, 1, plain.get(), false, expected.entities, true);
    sameOutput(actual, expected);
    CHECK(curve->hasEditableDefinition());
}

TEST_CASE("F actions native parallels through a point derive distance from the plain cache", "[lc-offsetcurve][f-actions][parallel]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    const auto plain = curve->toPlainSpline();
    const auto p = sidePoint(*curve);
    for (bool within : {false, true}) {
        CAPTURE(within);
        Output actual, expected;
        RS_Creation::createParallelThrough(p, 2, curve->entityAt(0), false, within, actual.entities);
        for (int i : {1, 2})
            append(LC_CurveOffset::createLegacyOffset(*plain, p, i * (within ? .1 : .2)), expected);
        sameOutput(actual, expected);
        CHECK(actual.entities.back()->getStartpoint().distanceTo(curve->getStartpoint()) ==
            Catch::Approx(within ? .2 : .4).margin(1e-10));
    }
    before.check();
}

TEST_CASE("F actions native parallel requests refuse invalid bounds without adding a prefix", "[lc-offsetcurve][f-actions][parallel][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    for (int count : {0, -1, 100, std::numeric_limits<int>::max()}) {
        CAPTURE(count);
        Output output;
        RS_Creation::createParallel(sidePoint(*curve), .125, count, curve, false, output.entities);
        RS_Creation::createParallelThrough(sidePoint(*curve), count, curve, false, true, output.entities);
        CHECK(output.entities.isEmpty());
    }
    Output output;
    RS_Creation::createParallel({std::numeric_limits<double>::quiet_NaN(), 0}, .125, 1, curve, false, output.entities);
    RS_Creation::createParallel(sidePoint(*curve), std::numeric_limits<double>::infinity(), 1, curve, false, output.entities);
    CHECK(output.entities.isEmpty());
    before.check();
}

TEST_CASE("F actions malformed native cache refuses parallel creation without consuming existing output", "[lc-offsetcurve][f-actions][parallel][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    curve->getData().degree = std::numeric_limits<std::size_t>::max();
    Output output;
    auto* prefix = new RS_Line(nullptr, {0, 0}, {1, 0});
    output.entities.append(prefix);
    RS_Creation::createParallel({2, .2}, .125, 1, curve, false, output.entities);
    RS_Creation::createParallelCurve({2, .2}, .125, 1, curve, output.entities);
    RS_Creation::createParallelThrough({2, .2}, 1, curve, false, false, output.entities);
    REQUIRE(output.entities.size() == 1);
    CHECK(output.entities.front() == prefix);
    CHECK(curve->getData().degree == std::numeric_limits<std::size_t>::max());
    CHECK_FALSE(curve->isDeleted());
}

TEST_CASE("F actions stale but finite native geometry offsets as plain without restoring editability", "[lc-offsetcurve][f-actions][parallel]") {
    Drawing drawing;
    auto* curve = native(drawing);
    curve->getData().controlPoints.front().y += .01;
    REQUIRE_FALSE(curve->hasEditableDefinition());
    const Source before(*curve);
    RS_Spline plain{nullptr, curve->getData()};
    Output actual, expected;
    const auto p = sidePoint(plain);
    RS_Creation::createParallel(p, .125, 1, curve, false, actual.entities);
    append(LC_CurveOffset::createLegacyOffset(plain, p, .125), expected);
    sameOutput(actual, expected);
    before.check();
    CHECK_FALSE(curve->hasEditableDefinition());
}

TEST_CASE("F actions actual parallel hover and click create full-cache plain output undoably", "[lc-offsetcurve][f-actions][parallel][actions]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    ParallelProbe action(&drawing.context);
    action.setDistance(.125);
    const auto p = sidePoint(*curve);
    action.hover(p);
    action.click(p);
    REQUIRE(drawing.graphic.count() == 2);
    const auto* made = drawing.graphic.last();
    REQUIRE(made != curve);
    CHECK(made->rtti() == RS2::EntityLine);
    CHECK(made->getLength() == Catch::Approx(curve->getLength()));
    REQUIRE(drawing.graphic.undo());
    CHECK(made->isDeleted());
    CHECK_FALSE(curve->isDeleted());
    REQUIRE(drawing.graphic.redo());
    CHECK_FALSE(made->isDeleted());
    before.check(false);
}

TEST_CASE("F actions native context chords are accepted by parallel and through actions", "[lc-offsetcurve][f-actions][parallel][actions]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    const auto p = sidePoint(*curve);
    ParallelProbe parallel(&drawing.context);
    parallel.setDistance(.125);
    parallel.doInitWithContextEntity(curve->entityAt(0), p);
    Pending a;
    REQUIRE(parallel.doTriggerModifications(a.batch));
    REQUIRE_FALSE(a.batch.entitiesToAdd.isEmpty());
    CHECK(a.batch.entitiesToAdd.front()->getLength() == Catch::Approx(curve->getLength()));
    ThroughProbe through(&drawing.context);
    through.doInitWithContextEntity(curve->entityAt(0), curve->getStartpoint());
    REQUIRE(through.source() == curve);
    through.through(p);
    Pending b;
    REQUIRE(through.doTriggerModifications(b.batch));
    REQUIRE_FALSE(b.batch.entitiesToAdd.isEmpty());
    CHECK(b.batch.entitiesToAdd.front()->rtti() == RS2::EntityLine);
    CHECK(b.batch.entitiesToAdd.front()->getLength() == Catch::Approx(curve->getLength()));
    before.check();
}

TEST_CASE("F actions parallel callbacks report actual native refusal without claiming a modification", "[lc-offsetcurve][f-actions][parallel][actions][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    ParallelProbe parallel(&drawing.context);
    parallel.setNumber(100);
    parallel.doInitWithContextEntity(curve->entityAt(0), {2, .2});
    Pending a;
    CHECK_FALSE(parallel.doTriggerModifications(a.batch));
    CHECK(a.batch.entitiesToAdd.isEmpty());
    ThroughProbe through(&drawing.context);
    through.doInitWithContextEntity(curve->entityAt(0), curve->getStartpoint());
    through.setNumber(100);
    through.through({2, .2});
    Pending b;
    CHECK_FALSE(through.doTriggerModifications(b.batch));
    CHECK(b.batch.entitiesToAdd.isEmpty());
    CHECK_FALSE(curve->isDeleted());
}

TEST_CASE("Scale action reports whether native transformation was staged",
          "[lc-offsetcurve][f-actions][scale][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    SECTION("Refused scale reports failure and leaves the source untouched") {
        ScaleProbe action(&drawing.context);
        Pending pending;
        CHECK_FALSE(action.run({curve}, std::numeric_limits<double>::infinity(), pending.batch));
        CHECK(pending.batch.entitiesToAdd.isEmpty());
        CHECK(pending.batch.entitiesToDelete.isEmpty());
        CHECK_FALSE(curve->isDeleted());
        before.check();
    }
    SECTION("Accepted scale reports success and stages a replacement") {
        ScaleProbe action(&drawing.context);
        Pending pending;
        REQUIRE(action.run({curve}, 2.0, pending.batch));
        REQUIRE(pending.batch.entitiesToAdd.size() == 1);
        CHECK(pending.batch.entitiesToDelete.contains(curve));
        CHECK_FALSE(curve->isDeleted());
        before.check();
    }
}

TEST_CASE("Scale action reports unrepresentable spline fit tolerance",
          "[lc-offsetcurve][f-actions][scale][refusal]") {
    Drawing drawing;
    for (const bool overflow : {false, true}) {
        INFO("overflow=" << overflow);
        RS_SplineData data{1, false};
        data.controlPoints = {{0, 0}, {2, 0}};
        data.knotslist = {0, 0, 1, 1};
        data.weights = {1, 1};
        data.fitPoints = {{0, 0}, {1, .05}, {2, 0}};
        data.fitTolerance = overflow ? std::numeric_limits<double>::max()
                                     : std::numeric_limits<double>::denorm_min();
        auto* spline = new RS_Spline(&drawing.graphic, data);
        drawing.graphic.addEntity(spline);
        const auto fingerprint = RS_Spline::geometryFingerprint(spline->getData());
        const auto low = spline->getMin(), high = spline->getMax();
        const auto count = spline->count();
        ScaleProbe action(&drawing.context);
        Pending pending;
        CHECK_FALSE(action.run({spline}, overflow ? 2.0 : .25, pending.batch));
        CHECK(pending.batch.entitiesToAdd.isEmpty());
        CHECK(pending.batch.entitiesToDelete.isEmpty());
        CHECK_FALSE(spline->isDeleted());
        CHECK(RS_Spline::geometryFingerprint(spline->getData()) == fingerprint);
        CHECK(spline->hasCurrentFitDefinition());
        point(spline->getMin(), low);
        point(spline->getMax(), high);
        CHECK(spline->count() == count);
    }
}

TEST_CASE("F actions through mouse picking resolves the native owner", "[lc-offsetcurve][f-actions][parallel][actions]") {
    Drawing drawing;
    auto* curve = native(drawing);
    ThroughProbe action(&drawing.context);
    action.choose((curve->getStartpoint() + curve->getEndpoint()) / 2);
    CHECK(action.source() == curve);
}

TEST_CASE("F actions Modify Offset includes native inputs but defaults to plain cache output", "[lc-offsetcurve][f-actions][offset][actions]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    OffsetProbe action(&drawing.context);
    REQUIRE(action.acceptsNative());
    Pending pending;
    REQUIRE(action.run(curve, sidePoint(*curve), pending.batch));
    REQUIRE_FALSE(pending.batch.entitiesToAdd.isEmpty());
    CHECK(pending.batch.entitiesToDelete.isEmpty());
    for (const auto* made : pending.batch.entitiesToAdd) CHECK(made->rtti() != RS2::EntityOffsetCurve);
    Pending chord;
    REQUIRE(action.run(curve->entityAt(0), sidePoint(*curve), chord.batch));
    REQUIRE(chord.batch.entitiesToAdd.size() == pending.batch.entitiesToAdd.size());
    for (int i = 0; i < chord.batch.entitiesToAdd.size(); ++i)
        sameGeometry(*chord.batch.entitiesToAdd[i], *pending.batch.entitiesToAdd[i]);
    before.check();
}

TEST_CASE("F actions native reversal stages real reversed cache and retains a valid transported definition", "[lc-offsetcurve][f-actions][reverse]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    ReverseProbe action(&drawing.context);
    REQUIRE(action.isEntityAllowedToSelect(curve));
    CHECK_FALSE(action.isEntityAllowedToSelect(curve->entityAt(0)));
    Pending pending;
    REQUIRE(action.run({curve}, pending.batch));
    REQUIRE(pending.batch.entitiesToAdd.size() == 1);
    REQUIRE(pending.batch.entitiesToDelete == QList<RS_Entity*>{curve});
    const auto* result = dynamic_cast<const LC_OffsetCurve*>(pending.batch.entitiesToAdd.front());
    REQUIRE(result);
    CHECK(result->hasEditableDefinition());
    CHECK(result->definition().cacheReversed != curve->definition().cacheReversed);
    auto expected = curve->getData().controlPoints;
    std::reverse(expected.begin(), expected.end());
    points(result->getData().controlPoints, expected);
    CHECK_FALSE(pending.batch.setActiveLayer);
    CHECK_FALSE(pending.batch.setActivePen);
    before.check();
}

TEST_CASE("F actions reversal promotes repeated native chords and queues one owner replacement", "[lc-offsetcurve][f-actions][reverse]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    ReverseProbe action(&drawing.context);
    Pending pending;
    REQUIRE(action.run({curve->entityAt(0), curve->entityAt(1), curve}, pending.batch));
    REQUIRE(pending.batch.entitiesToDelete == QList<RS_Entity*>{curve});
    REQUIRE(pending.batch.entitiesToAdd.size() == 1);
    before.check();
}

TEST_CASE("F actions native reversal publishes and undoes without editing its original", "[lc-offsetcurve][f-actions][reverse][undo]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    ReverseProbe action(&drawing.context);
    REQUIRE(drawing.graphic.undoableModify(drawing.view.getViewPort(), [&](LC_DocumentModificationBatch& batch) {
        return action.run({curve}, batch);
    }));
    REQUIRE(curve->isDeleted());
    const auto* made = dynamic_cast<const LC_OffsetCurve*>(drawing.graphic.last());
    REQUIRE(made);
    CHECK(made->hasEditableDefinition());
    REQUIRE(drawing.graphic.undo());
    CHECK_FALSE(curve->isDeleted());
    CHECK(made->isDeleted());
    before.check(false);
    REQUIRE(drawing.graphic.redo());
    CHECK(curve->isDeleted());
    CHECK_FALSE(made->isDeleted());
}

TEST_CASE("F actions refused native reversal retains that source while ordinary siblings still reverse", "[lc-offsetcurve][f-actions][reverse][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    curve->getData().degree = std::numeric_limits<std::size_t>::max();
    auto* line = new RS_Line(&drawing.graphic, {0, 0}, {4, 0});
    drawing.graphic.addEntity(line);
    ReverseProbe action(&drawing.context);
    Pending pending;
    REQUIRE(action.run({curve, line}, pending.batch));
    REQUIRE(pending.batch.entitiesToDelete == QList<RS_Entity*>{line});
    REQUIRE(pending.batch.entitiesToAdd.size() == 1);
    point(pending.batch.entitiesToAdd.front()->getStartpoint(), {4, 0});
    CHECK_FALSE(curve->isDeleted());
    CHECK(curve->getData().degree == std::numeric_limits<std::size_t>::max());
}

TEST_CASE("F actions native reversal refuses uncommitted and borrowed sources without deleting them", "[lc-offsetcurve][f-actions][reverse][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    std::unique_ptr<RS_Entity> uncommitted(curve->clone());
    auto* borrowed = new RS_EntityContainer(&drawing.graphic, false);
    borrowed->addEntity(curve);
    drawing.graphic.addEntity(borrowed);
    ReverseProbe action(&drawing.context);
    Pending pending;
    CHECK_FALSE(action.run({uncommitted.get(), borrowed}, pending.batch));
    CHECK(pending.batch.entitiesToAdd.isEmpty());
    CHECK(pending.batch.entitiesToDelete.isEmpty());
    before.check();
}

TEST_CASE("F actions stale native reversal becomes an ordinary spline rather than a stale native clone", "[lc-offsetcurve][f-actions][reverse]") {
    Drawing drawing;
    auto* curve = native(drawing);
    curve->getData().controlPoints.front().y += .01;
    REQUIRE_FALSE(curve->hasEditableDefinition());
    const Source before(*curve);
    ReverseProbe action(&drawing.context);
    Pending pending;
    REQUIRE(action.run({curve}, pending.batch));
    REQUIRE(pending.batch.entitiesToAdd.size() == 1);
    REQUIRE(pending.batch.entitiesToAdd.front()->rtti() == RS2::EntitySpline);
    auto expected = curve->getData().controlPoints;
    std::reverse(expected.begin(), expected.end());
    points(static_cast<const RS_Spline*>(pending.batch.entitiesToAdd.front())->getData().controlPoints, expected);
    before.check();
}

TEST_CASE("Spline explode keeps disconnected spans separate", "[spline][explode][components]") {
    Drawing drawing;
    RS_SplineData data{1, false};
    data.controlPoints = {{0., 0.}, {1., 0.}, {1. + 5e-11, 0.}, {2., 0.}};
    data.knotslist = {0., 0., .5, .5, 1., 1.};
    data.weights.assign(4, 1.);
    auto* source = new RS_Spline(&drawing.graphic, data);
    drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context);
    action.setSegmentsCountValue(7); // does not place a sample on the break
    action.setKeepOriginals(false);
    for (const bool toPolyline : {false, true}) {
        CAPTURE(toPolyline);
        action.setUsePolyline(toPolyline);
        std::unique_ptr<RS_Entity> preview(action.createModifiedSplineEntity(source, {}, false));
        REQUIRE(preview);
        auto* group = dynamic_cast<RS_EntityContainer*>(preview.get());
        REQUIRE(group);
        REQUIRE(group->count() == 2);
        Pending pending;
        REQUIRE(action.run(source, pending.batch));
        REQUIRE(pending.batch.entitiesToDelete == QList<RS_Entity*>{source});
        REQUIRE(!pending.batch.entitiesToAdd.isEmpty());
        for (const auto* entity : pending.batch.entitiesToAdd) {
            const auto a=entity->getStartpoint(), b=entity->getEndpoint();
            REQUIRE(a.valid);
            REQUIRE(b.valid);
            CHECK(((a.x <= 1. && b.x <= 1.) || (a.x >= 1. + 5e-11 && b.x >= 1. + 5e-11)));
        }
        if (toPolyline) {
            REQUIRE(pending.batch.entitiesToAdd.size() == 2);
            sameGeometry(*group->entityAt(0), *pending.batch.entitiesToAdd[0]);
            sameGeometry(*group->entityAt(1), *pending.batch.entitiesToAdd[1]);
        }
        CHECK_FALSE(source->isDeleted());
    }
}

TEST_CASE("Spline explode preserves tiny breaks and joins only a real closed seam", "[spline][explode][components]") {
    Drawing drawing;
    RS_SplineData data{1, false};
    data.controlPoints = {{0., 0.}, {1., 0.}, {1. + 5e-11, 0.}, {0., 0.}};
    data.knotslist = {0., 0., .5, .5, 1., 1.};
    data.weights.assign(4, 1.);
    auto* source = new RS_Spline(&drawing.graphic, data);
    drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context);
    for (int count : {1, 7, 8}) {
        CAPTURE(count);
        std::vector<std::vector<RS_Vector>> components;
        bool closed=true;
        REQUIRE(action.fillStrokeComponents(source, count, components, closed));
        REQUIRE(components.size() == 2);
        CHECK_FALSE(closed);
        CHECK(components[0].back().x == 1.);
        CHECK(components[1].front().x == 1. + 5e-11);
    }
    source->getData().type=RS_SplineData::SplineType::WrappedClosed;
    std::vector<std::vector<RS_Vector>> components;
    bool closed=true;
    REQUIRE(action.fillStrokeComponents(source, 7, components, closed));
    REQUIRE(components.size()==1);
    CHECK_FALSE(closed);
    CHECK(components.front().front().x == 1. + 5e-11);
    CHECK(components.front().back().x == 1.);
    source->getData().controlPoints.back()={0., 1.};
    const auto prior=components;
    CHECK_FALSE(action.fillStrokeComponents(source, 7, components, closed));
    CHECK(components.size()==prior.size());
    CHECK(components.front().front().x==prior.front().front().x);
    action.setSegmentsCountValue(7);
    action.setKeepOriginals(false);
    Pending batch;
    CHECK_FALSE(action.run(source, batch.batch));
    CHECK(batch.batch.entitiesToAdd.isEmpty());
    CHECK(batch.batch.entitiesToDelete.isEmpty());
    CHECK_FALSE(source->isDeleted());
}

TEST_CASE("Spline explode retains ordinary segment limits and refuses invalid samples", "[spline][explode][components]") {
    Drawing drawing;
    RS_SplineData data{1, false};
    data.controlPoints = {{0., 0.}, {1., 0.}};
    data.knotslist = {0., 0., 1., 1.};
    data.weights.assign(2, 1.);
    auto* source = new RS_Spline(&drawing.graphic, data);
    drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context);
    std::vector<std::vector<RS_Vector>> components;
    bool closed=true;
    REQUIRE(action.fillStrokeComponents(source, 65536, components, closed));
    REQUIRE(components.size()==1);
    CHECK(components.front().size()==65537);
    CHECK_FALSE(closed);
    source->getData().controlPoints.front().x=std::numeric_limits<double>::quiet_NaN();
    action.setKeepOriginals(false);
    action.setSegmentsCountValue(8);
    Pending batch;
    auto* existing = new RS_Line(nullptr, {3., 0.}, {4., 0.});
    batch.batch.entitiesToAdd.append(existing);
    CHECK_FALSE(action.run(source, batch.batch));
    REQUIRE(batch.batch.entitiesToAdd.size()==1);
    CHECK(batch.batch.entitiesToAdd.front()==existing);
    CHECK(batch.batch.entitiesToDelete.isEmpty());
    CHECK(batch.batch.setActiveLayer);
    CHECK(batch.batch.setActivePen);
    CHECK_FALSE(source->isDeleted());
}

TEST_CASE("Spline explode publishes both disconnected polylines in one undo step", "[spline][explode][components][undo]") {
    Drawing drawing;
    RS_SplineData data{1, false};
    data.controlPoints = {{0., 0.}, {1., 0.}, {1. + 5e-11, 0.}, {2., 0.}};
    data.knotslist = {0., 0., .5, .5, 1., 1.};
    data.weights.assign(4, 1.);
    auto* source = new RS_Spline(&drawing.graphic, data);
    drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context);
    action.setKeepOriginals(false);
    action.setUsePolyline(true);
    action.setSegmentsCountValue(7);
    REQUIRE(drawing.graphic.undoableModify(drawing.view.getViewPort(), [&](LC_DocumentModificationBatch& batch) {
        return action.run(source, batch);
    }));
    REQUIRE(drawing.graphic.count()==3);
    auto* first=drawing.graphic.entityAt(1);
    auto* second=drawing.graphic.entityAt(2);
    REQUIRE(first->rtti()==RS2::EntityPolyline);
    REQUIRE(second->rtti()==RS2::EntityPolyline);
    CHECK(source->isDeleted());
    CHECK(first->getEndpoint().x == 1.);
    CHECK(second->getStartpoint().x == 1. + 5e-11);
    REQUIRE(drawing.graphic.undo());
    CHECK_FALSE(source->isDeleted());
    CHECK(first->isDeleted());
    CHECK(second->isDeleted());
    REQUIRE(drawing.graphic.redo());
    CHECK(source->isDeleted());
    CHECK_FALSE(first->isDeleted());
    CHECK_FALSE(second->isDeleted());
}

TEST_CASE("Spline explode checks closed seams using exact source points", "[spline][explode][components][seam]") {
    Drawing drawing;
    const double x=1.6212925077869722;
    const double other=7.914747338778803;
    RS_SplineData data{1, false};
    data.controlPoints={{x,0.}, {0.,0.}, {other,0.}, {x,0.}};
    data.knotslist={0.,0.,.5,.5,1.,1.};
    data.weights={3.6665258003144174,1.,1.,8.553570337858522};
    RS_Spline source(nullptr,data);
    source.getData().type=RS_SplineData::SplineType::WrappedClosed;
    CHECK(source.getPointAt(0.).x != source.getPointAt(1.).x);
    ExplodeProbe action(&drawing.context);
    std::vector<std::vector<RS_Vector>> components;
    bool closed=true;
    REQUIRE(action.fillStrokeComponents(&source,7,components,closed));
    REQUIRE(components.size()==1);
    CHECK_FALSE(closed);
    CHECK(components.front().front().x==other);
    CHECK(components.front().back().x==0.);
    source.getData().knotslist={0.,0.,.5,1.,1.};
    source.getData().controlPoints={{x,0.}, {other,0.}, {x,0.}};
    source.getData().weights={3.6665258003144174,1.,8.553570337858522};
    REQUIRE(action.fillStrokeComponents(&source,7,components,closed));
    REQUIRE(components.size()==1);
    CHECK(closed);
    CHECK(components.front().front().x==components.front().back().x);
    source.getData().controlPoints.back().x=x+0.1;
    CHECK_FALSE(action.fillStrokeComponents(&source,7,components,closed));
}

TEST_CASE("Spline explode hover preserves components beyond the preview limit", "[spline][explode][components][preview]") {
    Drawing drawing;
    struct PreviewSetting {
        int original=LC_GET_ONE_INT("Appearance", "MaxPreview", 100);
        PreviewSetting() { LC_SET_ONE("Appearance", "MaxPreview", 100); }
        ~PreviewSetting() { LC_SET_ONE("Appearance", "MaxPreview", original); }
    } setting;
    RS_SplineData data{1, false};
    data.controlPoints={{0.,0.}, {1.,0.}, {1.+5e-11,0.}, {2.,0.}};
    data.knotslist={0.,0.,.5,.5,1.,1.}; data.weights.assign(4,1.);
    drawing.graphic.addEntity(new RS_Spline(&drawing.graphic,data));
    ExplodeProbe action(&drawing.context);
    action.setSegmentsCountValue(128);
    REQUIRE(action.preview()->getMaxAllowedEntities()==100);
    action.hover({.5,0.});
    REQUIRE(action.preview()->count()==2);
    REQUIRE(action.preview()->countDeep()>100);
    auto* first=dynamic_cast<RS_Polyline*>(action.preview()->entityAt(0));
    auto* second=dynamic_cast<RS_Polyline*>(action.preview()->entityAt(1));
    REQUIRE(first); REQUIRE(second);
    CHECK(first->getEndpoint().x==1.);
    CHECK(second->getStartpoint().x==1.+5e-11);
}

TEST_CASE("Spline explode rejects collapsed samples and preserves directed closing edges", "[spline][explode][components][small-count]") {
    for (const bool closed : {false,true}) {
        for (const bool polyline : {false,true}) {
            CAPTURE(closed,polyline);
            Drawing drawing;
            RS_SplineData data{1, false};
            data.controlPoints={{0.,0.},{2.,0.},{0.,0.}};
            data.knotslist={0.,0.,.5,1.,1.}; data.weights.assign(3,1.);
            auto* source=new RS_Spline(&drawing.graphic,data);
            if (closed) source->getData().type=RS_SplineData::SplineType::WrappedClosed;
            drawing.graphic.addEntity(source);
            ExplodeProbe action(&drawing.context);
            action.setUsePolyline(polyline); action.setKeepOriginals(false);
            action.setSegmentsCountValue(1);
            Pending failed;
            CHECK_FALSE(action.run(source,failed.batch));
            CHECK(failed.batch.entitiesToAdd.isEmpty());
            CHECK(failed.batch.entitiesToDelete.isEmpty());
            CHECK_FALSE(source->isDeleted());
            CHECK_FALSE(action.createModifiedSplineEntity(source,{},false));
            action.setSegmentsCountValue(2);
            Pending success;
            REQUIRE(action.run(source,success.batch));
            REQUIRE(success.batch.entitiesToDelete==QList<RS_Entity*>{source});
            if (polyline) {
                REQUIRE(success.batch.entitiesToAdd.size()==1);
                auto* result=dynamic_cast<RS_Polyline*>(success.batch.entitiesToAdd.front());
                REQUIRE(result); REQUIRE(result->count()==2);
                CHECK(result->isClosed()==closed);
                for (auto* segment:*result)
                    CHECK(segment->getStartpoint().x!=segment->getEndpoint().x);
            } else {
                REQUIRE(success.batch.entitiesToAdd.size()==2);
                for (auto* segment:success.batch.entitiesToAdd)
                    CHECK(segment->getStartpoint().x!=segment->getEndpoint().x);
            }
        }
    }
}

TEST_CASE("Spline points and parabola explode retain nonzero sampled output", "[spline][explode][components][source-kinds]") {
    Drawing drawing;
    LC_SplinePointsData data{false,false};
    data.useControlPoints=true;
    data.controlPoints={{0.,0.},{1.,1.},{0.,0.}};
    auto* source=new LC_SplinePoints(&drawing.graphic,data);
    drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context);
    action.setKeepOriginals(false);
    for (const bool polyline : {false,true}) {
        action.setUsePolyline(polyline); action.setSegmentsCountValue(1);
        Pending collapsed;
        CHECK_FALSE(action.run(source,collapsed.batch));
        CHECK(collapsed.batch.entitiesToAdd.isEmpty());
        CHECK(collapsed.batch.entitiesToDelete.isEmpty());
        action.setSegmentsCountValue(4);
        Pending result;
        REQUIRE(action.run(source,result.batch));
        REQUIRE_FALSE(result.batch.entitiesToAdd.isEmpty());
        CHECK(result.batch.entitiesToDelete==QList<RS_Entity*>{source});
    }
    LC_SplinePointsData lineData{false,false};
    lineData.useControlPoints=true; lineData.controlPoints={{3.,4.},{8.,4.}};
    auto* lineSource=new LC_SplinePoints(&drawing.graphic,lineData);
    drawing.graphic.addEntity(lineSource);
    for (const bool polyline : {false,true}) {
        for (const int count : {1,2,7}) {
            CAPTURE(polyline,count);
            action.setUsePolyline(polyline); action.setSegmentsCountValue(count);
            Pending lineResult;
            REQUIRE(action.run(lineSource,lineResult.batch));
            const RS_EntityContainer* result=nullptr;
            if (polyline) {
                REQUIRE(lineResult.batch.entitiesToAdd.size()==1);
                result=dynamic_cast<const RS_Polyline*>(lineResult.batch.entitiesToAdd.front());
                REQUIRE(result); REQUIRE(result->count()==static_cast<unsigned>(count));
            } else REQUIRE(lineResult.batch.entitiesToAdd.size()==count);
            for (int i=0;i<count;++i) {
                const auto* edge=polyline ? result->entityAt(i) : lineResult.batch.entitiesToAdd[i];
                REQUIRE(edge);
                CHECK(edge->getStartpoint().x==Catch::Approx(3.+5.*i/count));
                CHECK(edge->getEndpoint().x==Catch::Approx(3.+5.*(i+1)/count));
            }
        }
    }
    std::vector<std::vector<RS_Vector>> highCount;
    bool lineClosed=true;
    REQUIRE(action.fillStrokeComponents(lineSource,65536,highCount,lineClosed));
    REQUIRE(highCount.size()==1); CHECK(highCount.front().size()==65537);
    CHECK_FALSE(lineClosed);
    const std::array<RS_Vector,3> controls{{{0.,0.},{1.,1.},{2.,0.}}};
    auto* parabola=new LC_Parabola(&drawing.graphic,LC_ParabolaData(controls));
    drawing.graphic.addEntity(parabola);
    CHECK(action.mayModifySplineEntity(parabola));
    action.setSegmentsCountValue(4);
    for (const bool polyline : {false,true}) {
        action.setUsePolyline(polyline);
        Pending result;
        REQUIRE(action.run(parabola,result.batch));
        REQUIRE_FALSE(result.batch.entitiesToAdd.isEmpty());
        CHECK(result.batch.entitiesToDelete==QList<RS_Entity*>{parabola});
    }
}

TEST_CASE("Two-point spline explode refuses merged samples and handles opposite extremes", "[spline][explode][components][two-point]") {
    Drawing drawing;
    LC_SplinePointsData data{false,false}; data.useControlPoints=true;
    const double largest=std::numeric_limits<double>::max();
    data.controlPoints={{-largest,0.},{largest,0.}};
    auto* extreme=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(extreme);
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(false);
    for (const bool polyline : {false,true}) {
        for (const int count : {1,2,3,4}) {
            CAPTURE(polyline,count);
            action.setUsePolyline(polyline); action.setSegmentsCountValue(count);
            Pending result;
            auto* prefix=new RS_Line(nullptr,{0.,0.},{1.,0.});
            result.batch.entitiesToAdd.append(prefix);
            if (count==1 || polyline) {
                CHECK_FALSE(action.run(extreme,result.batch));
                REQUIRE(result.batch.entitiesToAdd.size()==1);
                CHECK(result.batch.entitiesToAdd.front()==prefix);
                CHECK(result.batch.entitiesToDelete.isEmpty());
                CHECK(result.batch.setActiveLayer); CHECK(result.batch.setActivePen);
                CHECK_FALSE(action.createModifiedSplineEntity(extreme,{},false));
                CHECK_FALSE(extreme->isDeleted());
                continue;
            }
            REQUIRE(action.run(extreme,result.batch));
            REQUIRE(result.batch.entitiesToAdd.size()==count+1);
            for (int i=0;i<count;++i) {
                const auto* edge=result.batch.entitiesToAdd[i+1];
                REQUIRE(edge); CHECK(edge->hasValidBorders()); CHECK(std::isfinite(edge->getLength()));
                const auto a=edge->getStartpoint(), b=edge->getEndpoint();
                CHECK(std::isfinite(a.x)); CHECK(std::isfinite(b.x)); CHECK(a.x<b.x);
                if (i==0) CHECK(a.x==-largest);
                if (i==count-1) CHECK(b.x==largest);
                if (count==2 && i==0) CHECK(b.x==0.);
                if (count==4 && i==0) CHECK(b.x==-largest/2.);
                if (count==4 && i==1) CHECK(b.x==0.);
                if (count==4 && i==2) CHECK(b.x==largest/2.);
            }
            std::unique_ptr<RS_Entity> preview(action.createModifiedSplineEntity(extreme,{},false));
            auto* previewGroup=dynamic_cast<RS_EntityContainer*>(preview.get()); REQUIRE(previewGroup);
            CHECK(previewGroup->count()==static_cast<unsigned>(count));
            for (auto* edge:*previewGroup) {
                CHECK(edge->rtti()==RS2::EntityLine); CHECK(std::isfinite(edge->getLength()));
            }
            if (count==2) {
                action.hover({0.,0.});
                REQUIRE(action.preview()->count()==2);
                for (auto* edge:*action.preview()) {
                    CHECK(edge->rtti()==RS2::EntityLine); CHECK(std::isfinite(edge->getLength()));
                }
            }
        }
    }
    data.controlPoints={{-largest,-largest},{largest,largest}};
    auto* diagonal=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(diagonal);
    for (const bool polyline : {false,true}) {
        for (const int count : {1,2}) {
            action.setUsePolyline(polyline); action.setSegmentsCountValue(count);
            Pending refused;
            CHECK_FALSE(action.run(diagonal,refused.batch));
            CHECK(refused.batch.entitiesToAdd.isEmpty()); CHECK(refused.batch.entitiesToDelete.isEmpty());
            CHECK_FALSE(diagonal->isDeleted());
        }
        action.setSegmentsCountValue(3);
        Pending result;
        if (polyline) CHECK_FALSE(action.run(diagonal,result.batch));
        else {
            REQUIRE(action.run(diagonal,result.batch)); REQUIRE(result.batch.entitiesToAdd.size()==3);
            for (auto* edge:result.batch.entitiesToAdd) {
                CHECK(edge->hasValidBorders()); CHECK(std::isfinite(edge->getLength()));
            }
        }
    }
    const double origin=1e16;
    data.controlPoints={{origin,0.},{std::nextafter(origin,std::numeric_limits<double>::infinity()),0.}};
    auto* adjacent=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(adjacent);
    for (const bool polyline : {false,true}) {
        action.setUsePolyline(polyline); action.setSegmentsCountValue(2);
        Pending refused;
        CHECK_FALSE(action.run(adjacent,refused.batch));
        CHECK(refused.batch.entitiesToAdd.isEmpty()); CHECK(refused.batch.entitiesToDelete.isEmpty());
        CHECK_FALSE(adjacent->isDeleted());
        action.setSegmentsCountValue(1);
        Pending accepted; REQUIRE(action.run(adjacent,accepted.batch));
        CHECK(accepted.batch.entitiesToAdd.size()==1);
    }
}

TEST_CASE("Spline explode refuses grid samples that round together", "[spline][explode][components][grid-rounding]") {
    Drawing drawing;
    const double x=1e16, next=std::nextafter(x,std::numeric_limits<double>::infinity());
    RS_SplineData splineData{1,false};
    splineData.controlPoints={{x,0.},{next,0.}};
    splineData.knotslist={0.,0.,1.,1.}; splineData.weights.assign(2,1.);
    auto* spline=new RS_Spline(&drawing.graphic,splineData); drawing.graphic.addEntity(spline);
    auto* offset=native(drawing);
    offset->getData().controlPoints={{x,0.},{next,0.}};
    LC_SplinePointsData pointData{false,false}; pointData.useControlPoints=true;
    pointData.controlPoints={{x,0.},{next,0.},{next,0.}};
    auto* points=new LC_SplinePoints(&drawing.graphic,pointData); drawing.graphic.addEntity(points);
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(false);
    for (auto* source : {static_cast<RS_Entity*>(spline),static_cast<RS_Entity*>(offset),static_cast<RS_Entity*>(points)}) {
        for (const bool polyline : {false,true}) {
            CAPTURE(source->rtti(),polyline);
            action.setUsePolyline(polyline); action.setSegmentsCountValue(2);
            Pending refused;
            auto* prefix=new RS_Line(nullptr,{0.,0.},{1.,0.}); refused.batch.entitiesToAdd.append(prefix);
            CHECK_FALSE(action.run(source,refused.batch));
            REQUIRE(refused.batch.entitiesToAdd.size()==1); CHECK(refused.batch.entitiesToAdd.front()==prefix);
            CHECK(refused.batch.entitiesToDelete.isEmpty()); CHECK(refused.batch.setActiveLayer); CHECK(refused.batch.setActivePen);
            CHECK_FALSE(source->isDeleted());
            CHECK_FALSE(action.createModifiedSplineEntity(source,{},false));
            action.setSegmentsCountValue(1);
            Pending accepted;
            REQUIRE(action.run(source,accepted.batch));
            CHECK_FALSE(accepted.batch.entitiesToAdd.isEmpty());
        }
    }
}

TEST_CASE("Spline explode retains legitimate span joins on the requested grid", "[spline][explode][components][grid-joins]") {
    Drawing drawing;
    LC_SplinePointsData data{false,false}; data.useControlPoints=true;
    data.controlPoints={{0.,0.},{1.,2.},{3.,2.},{4.,0.}};
    auto* source=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(true); action.setSegmentsCountValue(2);
    for (const bool polyline : {false,true}) {
        action.setUsePolyline(polyline);
        Pending result; REQUIRE(action.run(source,result.batch));
        if (polyline) {
            REQUIRE(result.batch.entitiesToAdd.size()==1);
            auto* path=dynamic_cast<RS_Polyline*>(result.batch.entitiesToAdd.front()); REQUIRE(path);
            CHECK(path->count()==4);
        } else CHECK(result.batch.entitiesToAdd.size()==4);
    }
}

TEST_CASE("Fit-only two-point spline explodes into the requested number of segments", "[spline][explode][components][fit-line]") {
    Drawing drawing;
    LC_SplinePointsData data{false,false}; data.splinePoints={{3.,4.},{8.,4.}};
    auto* source=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(source);
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(true); action.setSegmentsCountValue(4);
    for (const bool polyline : {false,true}) {
        action.setUsePolyline(polyline);
        Pending result; REQUIRE(action.run(source,result.batch));
        CHECK(result.batch.entitiesToDelete.isEmpty());
        if (polyline) {
            REQUIRE(result.batch.entitiesToAdd.size()==1);
            const auto* made=dynamic_cast<const RS_Polyline*>(result.batch.entitiesToAdd.front()); REQUIRE(made);
            CHECK(made->count()==4);
            CHECK(made->getStartpoint().x==3.); CHECK(made->getEndpoint().x==8.);
        } else {
            REQUIRE(result.batch.entitiesToAdd.size()==4);
            CHECK(result.batch.entitiesToAdd.front()->getStartpoint().x==3.);
            CHECK(result.batch.entitiesToAdd.back()->getEndpoint().x==8.);
        }
    }
}

TEST_CASE("Spline explode refuses nonrepresentable edges across source kinds", "[spline][explode][components][finite-output]") {
    Drawing drawing;
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(false); action.setSegmentsCountValue(1);
    const double largest=std::numeric_limits<double>::max();
    RS_SplineData splineData{1,false};
    splineData.controlPoints={{-largest,0.},{largest,0.}};
    splineData.knotslist={0.,0.,1.,1.}; splineData.weights.assign(2,1.);
    auto* spline=new RS_Spline(&drawing.graphic,splineData); drawing.graphic.addEntity(spline);
    LC_SplinePointsData pointData{false,false}; pointData.useControlPoints=true;
    pointData.controlPoints={{-largest,0.},{0.,1.},{largest,0.}};
    auto* points=new LC_SplinePoints(&drawing.graphic,pointData); drawing.graphic.addEntity(points);
    const std::array<RS_Vector,3> controls{{{-largest,0.},{0.,1.},{largest,0.}}};
    auto* parabola=new LC_Parabola(&drawing.graphic,LC_ParabolaData(controls)); drawing.graphic.addEntity(parabola);
    auto* offset=native(drawing);
    offset->getData().controlPoints.front().x=-largest;
    offset->getData().controlPoints.back().x=largest;
    for (auto* source : {static_cast<RS_Entity*>(spline),static_cast<RS_Entity*>(points),
                         static_cast<RS_Entity*>(parabola),static_cast<RS_Entity*>(offset)}) {
        for (const bool polyline : {false,true}) {
            CAPTURE(source->rtti(),polyline);
            action.setUsePolyline(polyline);
            Pending batch;
            auto* prefix=new RS_Line(nullptr,{0.,0.},{1.,0.}); batch.batch.entitiesToAdd.append(prefix);
            CHECK_FALSE(action.run(source,batch.batch));
            REQUIRE(batch.batch.entitiesToAdd.size()==1); CHECK(batch.batch.entitiesToAdd.front()==prefix);
            CHECK(batch.batch.entitiesToDelete.isEmpty()); CHECK(batch.batch.setActiveLayer); CHECK(batch.batch.setActivePen);
            CHECK_FALSE(source->isDeleted());
        }
    }
}

TEST_CASE("Spline explode refuses nonplanar sources without consuming drawing or undo", "[spline][explode][components][nonplanar]") {
    struct CaptureContext final : LC_ActionContext {
        QString message;
        void commandMessage(const QString& value) override { message=value; }
    };
    Drawing drawing;
    CaptureContext context; context.setDocumentAndView(&drawing.graphic,&drawing.view);
    ExplodeProbe action(&context); action.setKeepOriginals(false); action.setSegmentsCountValue(2);
    RS_SplineData splineData{2,false};
    splineData.controlPoints={{0.,0.,0.},{1.,1.,1.},{2.,0.,0.}};
    splineData.knotslist={0.,0.,0.,1.,1.,1.}; splineData.weights.assign(3,1.);
    auto* spline=new RS_Spline(&drawing.graphic,splineData); drawing.graphic.addEntity(spline);
    LC_SplinePointsData pointsData{false,false}; pointsData.useControlPoints=true;
    pointsData.controlPoints={{4.,0.,1.},{6.,0.,2.}};
    auto* points=new LC_SplinePoints(&drawing.graphic,pointsData); drawing.graphic.addEntity(points);
    const std::array<RS_Vector,3> controls{{{8.,0.,0.},{9.,1.,1.},{10.,0.,0.}}};
    auto* parabola=new LC_Parabola(&drawing.graphic,LC_ParabolaData(controls)); drawing.graphic.addEntity(parabola);
    auto* offset=native(drawing); offset->getData().controlPoints.front().z=1.;
    auto* prior=new RS_Line(&drawing.graphic,{20.,0.},{21.,0.});
    REQUIRE(drawing.graphic.undoableModify(drawing.view.getViewPort(),[&](LC_DocumentModificationBatch& batch) {
        batch += prior; return true;
    }));
    REQUIRE(drawing.graphic.undo()); CHECK(prior->isDeleted());
    bool undoBefore=false,redoBefore=false;
    drawing.graphic.collectUndoState(undoBefore,redoBefore);
    REQUIRE(redoBefore);
    const auto countBefore=drawing.graphic.count();
    for (auto* source : {static_cast<RS_Entity*>(spline),static_cast<RS_Entity*>(points),
                         static_cast<RS_Entity*>(parabola),static_cast<RS_Entity*>(offset)}) {
        for (const bool polyline : {false,true}) {
            CAPTURE(source->rtti(),polyline);
            action.setUsePolyline(polyline); context.message.clear();
            Pending batch; auto* prefix=new RS_Line(nullptr,{0.,0.},{1.,0.}); batch.batch.entitiesToAdd.append(prefix);
            CHECK_FALSE(action.run(source,batch.batch));
            REQUIRE(batch.batch.entitiesToAdd.size()==1); CHECK(batch.batch.entitiesToAdd.front()==prefix);
            CHECK(batch.batch.entitiesToDelete.isEmpty()); CHECK(batch.batch.setActiveLayer); CHECK(batch.batch.setActivePen);
            CHECK(context.message.contains("nonzero or invalid Z")); CHECK_FALSE(source->isDeleted());
            CHECK_FALSE(action.createModifiedSplineEntity(source,{},false));
            CHECK_FALSE(drawing.graphic.undoableModify(drawing.view.getViewPort(),[&](LC_DocumentModificationBatch& output) {
                return action.run(source,output);
            }));
            bool undoAfter=false,redoAfter=false; drawing.graphic.collectUndoState(undoAfter,redoAfter);
            CHECK(undoAfter==undoBefore); CHECK(redoAfter==redoBefore);
            CHECK(drawing.graphic.count()==countBefore);
        }
    }
    CHECK(spline->getData().controlPoints[1].z==1.);
    CHECK(points->getData().controlPoints[0].z==1.); CHECK(points->getData().controlPoints[1].z==2.);
    CHECK(parabola->getData().m_controlPoints[1].z==1.);
    CHECK(offset->getData().controlPoints.front().z==1.);
    REQUIRE(drawing.graphic.redo()); CHECK_FALSE(prior->isDeleted());
}

TEST_CASE("Spline explode reports nonplanar refusal on hover", "[spline][explode][components][nonplanar][hover]") {
    for (const int kind : {0,1,2}) {
        CAPTURE(kind);
        Drawing drawing;
        if (kind==0) {
            RS_SplineData data{2,false};
            data.controlPoints={{0.,0.,0.},{1.,1.,1.},{2.,0.,0.}};
            data.knotslist={0.,0.,0.,1.,1.,1.}; data.weights.assign(3,1.);
            drawing.graphic.addEntity(new RS_Spline(&drawing.graphic,data));
        } else if (kind==1) {
            LC_SplinePointsData data{false,false}; data.useControlPoints=true;
            data.controlPoints={{0.,0.,0.},{1.,1.,1.},{2.,0.,0.}};
            drawing.graphic.addEntity(new LC_SplinePoints(&drawing.graphic,data));
        } else {
            const std::array<RS_Vector,3> data{{{0.,0.,0.},{1.,1.,1.},{2.,0.,0.}}};
            drawing.graphic.addEntity(new LC_Parabola(&drawing.graphic,LC_ParabolaData(data)));
        }
        ExplodeProbe action(&drawing.context); action.enableInfoCursor();
        action.hover({0.,0.});
        CHECK(action.preview()->count()==0);
        CHECK(action.infoMessage().contains("nonzero or invalid Z"));
    }
}

TEST_CASE("Planar control curves remain explodable with inactive nonplanar fit metadata", "[spline][explode][components][nonplanar][inactive-fit]") {
    Drawing drawing;
    RS_SplineData data{2,false}; data.controlPoints={{0.,0.},{1.,1.},{2.,0.}};
    data.knotslist={0.,0.,0.,1.,1.,1.}; data.weights.assign(3,1.);
    data.fitPoints={{0.,0.,1.}}; data.fitTangentsConstrained=true;
    data.fitStartTangent={1.,0.,1.}; data.fitEndTangent={1.,0.,1.};
    auto* spline=new RS_Spline(&drawing.graphic,data); drawing.graphic.addEntity(spline);
    LC_SplinePointsData pointsData{false,false}; pointsData.useControlPoints=true;
    pointsData.controlPoints={{4.,0.},{6.,0.}}; pointsData.splinePoints={{4.,0.,1.},{6.,0.,1.}};
    pointsData.fitTangentsConstrained=true; pointsData.fitStartTangent={1.,0.,1.}; pointsData.fitEndTangent={1.,0.,1.};
    auto* points=new LC_SplinePoints(&drawing.graphic,pointsData); drawing.graphic.addEntity(points);
    ExplodeProbe action(&drawing.context); action.setKeepOriginals(true); action.setSegmentsCountValue(2);
    for (auto* source : {static_cast<RS_Entity*>(spline),static_cast<RS_Entity*>(points)}) {
        for (const bool polyline : {false,true}) {
            action.setUsePolyline(polyline);
            Pending result; REQUIRE(action.run(source,result.batch));
            CHECK_FALSE(result.batch.entitiesToAdd.isEmpty()); CHECK(result.batch.entitiesToDelete.isEmpty());
        }
    }
    REQUIRE_FALSE(spline->getData().fitPoints.empty()); CHECK(spline->getData().fitPoints.front().z==1.);
    REQUIRE_FALSE(points->getData().splinePoints.empty()); CHECK(points->getData().splinePoints.front().z==1.);
}

TEST_CASE("Planar spline explode results reopen in DXF for both output modes", "[spline][explode][components][planar-dxf]") {
    REQUIRE(lc::test::ensureSettings());
    const lc::test::OutputDirectory out("spline_explode_planar");
    int fileIndex=0;
    for (const int kind : {0,1,2,3}) {
        for (const bool polyline : {false,true}) {
            CAPTURE(kind,polyline);
            Drawing drawing;
            RS_Entity* source=nullptr;
            if (kind==0) {
                RS_SplineData data{1,false}; data.controlPoints={{0.,0.},{4.,0.}};
                data.knotslist={0.,0.,1.,1.}; data.weights.assign(2,1.);
                source=new RS_Spline(&drawing.graphic,data); drawing.graphic.addEntity(source);
            } else if (kind==1) {
                LC_SplinePointsData data{false,false}; data.useControlPoints=true;
                data.controlPoints={{0.,0.},{4.,0.}};
                source=new LC_SplinePoints(&drawing.graphic,data); drawing.graphic.addEntity(source);
            } else if (kind==2) {
                const std::array<RS_Vector,3> data{{{0.,0.},{2.,2.},{4.,0.}}};
                source=new LC_Parabola(&drawing.graphic,LC_ParabolaData(data)); drawing.graphic.addEntity(source);
            } else source=native(drawing);
            ExplodeProbe action(&drawing.context);
            action.setUsePolyline(polyline); action.setKeepOriginals(false); action.setSegmentsCountValue(4);
            QList<RS_Entity*> expected;
            REQUIRE(drawing.graphic.undoableModify(drawing.view.getViewPort(),[&](LC_DocumentModificationBatch& batch) {
                const bool result=action.run(source,batch);
                expected=batch.entitiesToAdd; return result;
            }));
            REQUIRE_FALSE(expected.isEmpty()); CHECK(source->isDeleted());
            const auto file=out.file("result_"+std::to_string(fileIndex++)+".dxf");
            REQUIRE(lc::test::exportDrawing(drawing.graphic,file,RS2::FormatDXFRW2018));
            RS_Graphic reopened; reopened.initForNewDocument();
            REQUIRE(lc::test::importDrawing(reopened,file,RS2::FormatDXFRW));
            REQUIRE(reopened.count()==static_cast<unsigned>(expected.size()));
            for (int i=0;i<expected.size();++i) {
                REQUIRE(reopened.entityAt(i));
                sameGeometry(*expected[i],*reopened.entityAt(i));
            }
        }
    }
}

TEST_CASE("Closed spline points explode preserves its closing edge", "[spline][explode][components][spline-points-closed]") {
    REQUIRE(lc::test::ensureSettings());
    for (const double size : {10.,1e-5}) {
        CAPTURE(size);
        Drawing drawing;
        LC_SplinePointsData data{true,false}; data.useControlPoints=true;
        data.controlPoints={{0.,0.},{size,0.},{0.,size}};
        auto* source=new LC_SplinePoints(&drawing.graphic,data);
        drawing.graphic.addEntity(source);
        ExplodeProbe action(&drawing.context);
        action.setUsePolyline(true); action.setKeepOriginals(false); action.setSegmentsCountValue(4);
        std::unique_ptr<RS_Entity> preview(action.createModifiedSplineEntity(source,{},false));
        auto* previewPolyline=dynamic_cast<RS_Polyline*>(preview.get()); REQUIRE(previewPolyline);
        REQUIRE(previewPolyline->isClosed()); REQUIRE(previewPolyline->count()>1);
        CHECK(previewPolyline->last()->getEndpoint().x==previewPolyline->first()->getStartpoint().x);
        CHECK(previewPolyline->last()->getEndpoint().y==previewPolyline->first()->getStartpoint().y);
        LC_SplinePointsSegment firstSegment;
        REQUIRE(source->tryGetSegment(0,firstSegment));
        action.hover(firstSegment.start);
        REQUIRE(action.preview()->count()==1);
        sameGeometry(*action.preview()->entityAt(0),*previewPolyline);
        action.setUsePolyline(false);
        Pending lines;
        REQUIRE(action.run(source,lines.batch));
        REQUIRE(lines.batch.entitiesToAdd.size()==previewPolyline->count());
        CHECK(lines.batch.entitiesToAdd.front()->getStartpoint().x==lines.batch.entitiesToAdd.back()->getEndpoint().x);
        CHECK(lines.batch.entitiesToAdd.front()->getStartpoint().y==lines.batch.entitiesToAdd.back()->getEndpoint().y);
        action.setUsePolyline(true);
        REQUIRE(drawing.graphic.undoableModify(drawing.view.getViewPort(),[&](LC_DocumentModificationBatch& batch) {
            return action.run(source,batch);
        }));
        auto* made=dynamic_cast<RS_Polyline*>(drawing.graphic.last()); REQUIRE(made);
        REQUIRE(made->isClosed()); REQUIRE(made->count()==previewPolyline->count());
        sameGeometry(*made,*previewPolyline);
        // Tiny closed-polyline reopen is separately tracked: the shared
        // importer currently drops nonzero closing edges at <= 1e-4.
        if (size<1e-4) continue;
        const lc::test::OutputDirectory out(size==10. ? "explode_points_closed_normal" : "explode_points_closed_tiny");
        const auto file=out.file("closed.dxf");
        REQUIRE(lc::test::exportDrawing(drawing.graphic,file,RS2::FormatDXFRW2018));
        RS_Graphic reopened; reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened,file,RS2::FormatDXFRW));
        RS_Polyline* result=nullptr;
        for (auto* entity:reopened) if (!result) result=dynamic_cast<RS_Polyline*>(entity);
        REQUIRE(result); REQUIRE(result->isClosed());
        CHECK(result->count()==made->count());
    }
}

TEST_CASE("F actions native explode uses ordinary cache stroking for preview and polyline output", "[lc-offsetcurve][f-actions][explode]") {
    Drawing drawing;
    auto* curve = native(drawing, true);
    const Source before(*curve);
    ExplodeProbe action(&drawing.context);
    action.setUsePolyline(true);
    action.setSegmentsCountValue(16);
    CHECK(action.mayModifySplineEntity(curve));
    CHECK(action.mayModifySplineEntity(curve->entityAt(0)));
    const auto plain = curve->toPlainSpline();
    std::vector<RS_Vector> expected, actual;
    plain->fillStrokePoints(16, expected);
    bool closed = true;
    action.fillStrokePoints(curve->entityAt(0), 16, actual, closed);
    points(actual, expected);
    CHECK(closed == plain->isClosed());
    std::unique_ptr<RS_Entity> preview(action.createModifiedSplineEntity(curve, {0, 0}, false));
    REQUIRE(preview);
    CHECK(preview->rtti() == RS2::EntityPolyline);
    Pending pending;
    REQUIRE(action.run(curve->entityAt(0), pending.batch));
    REQUIRE(pending.batch.entitiesToDelete == QList<RS_Entity*>{curve});
    REQUIRE(pending.batch.entitiesToAdd.size() == 1);
    sameGeometry(*pending.batch.entitiesToAdd.front(), *preview);
    before.check();
}

TEST_CASE("F actions native explode to lines produces only plain finite entities and preserves source attributes", "[lc-offsetcurve][f-actions][explode]") {
    Drawing drawing;
    auto* curve = native(drawing);
    const Source before(*curve);
    ExplodeProbe action(&drawing.context);
    action.setUsePolyline(false);
    action.setKeepOriginals(true);
    Pending pending;
    REQUIRE(action.run(curve, pending.batch));
    REQUIRE(pending.batch.entitiesToAdd.size() == 8);
    CHECK(pending.batch.entitiesToDelete.isEmpty());
    for (const auto* line : pending.batch.entitiesToAdd) {
        CHECK(line->rtti() == RS2::EntityLine);
        CHECK(line->hasValidBorders());
        CHECK(line->getLayer(false) == curve->getLayer(false));
        CHECK(line->getPen(false) == curve->getPen(false));
    }
    point(pending.batch.entitiesToAdd.front()->getStartpoint(), curve->getStartpoint());
    point(pending.batch.entitiesToAdd.back()->getEndpoint(), curve->getEndpoint());
    before.check();
}

TEST_CASE("F actions native explode refuses invalid counts caches and uncommitted targets without a deletion", "[lc-offsetcurve][f-actions][explode][refusal]") {
    Drawing drawing;
    auto* curve = native(drawing);
    ExplodeProbe action(&drawing.context);
    for (int count : {0, -1, 65536, std::numeric_limits<int>::max()}) {
        CAPTURE(count);
        action.setSegmentsCountValue(count);
        Pending pending;
        CHECK_FALSE(action.run(curve, pending.batch));
        CHECK(pending.batch.entitiesToAdd.isEmpty());
        CHECK(pending.batch.entitiesToDelete.isEmpty());
    }
    action.setSegmentsCountValue(8);
    std::unique_ptr<RS_Entity> uncommitted(curve->clone());
    Pending missing;
    CHECK_FALSE(action.run(uncommitted.get(), missing.batch));
    CHECK(missing.batch.entitiesToDelete.isEmpty());
    curve->getData().degree = std::numeric_limits<std::size_t>::max();
    Pending invalid;
    CHECK_FALSE(action.run(curve, invalid.batch));
    CHECK(invalid.batch.entitiesToAdd.isEmpty());
    CHECK(invalid.batch.entitiesToDelete.isEmpty());
    CHECK_FALSE(curve->isDeleted());
}

TEST_CASE("F actions ordinary spline control-point actions exclude native owners and native chords", "[lc-offsetcurve][f-actions][control-refusal]") {
    Drawing drawing;
    auto* curve = native(drawing, true);
    const Source before(*curve);
    auto plain = curve->toPlainSpline();
    excludesNative<LC_ActionSplineAddPoint>(drawing, *curve, *plain);
    excludesNative<LC_ActionSplineAppendPoint>(drawing, *curve, *plain);
    excludesNative<LC_ActionRemoveSplinePoints>(drawing, *curve, *plain);
    excludesNative<LC_ActionSplineRemoveBetween>(drawing, *curve, *plain);
    before.check();
}

TEST_CASE("F actions strict control picking skips a nearer native curve and reaches an ordinary spline",
          "[lc-offsetcurve][f-actions][control-refusal][actions]") {
    for (bool nativeFirst : {false, true}) for (double separation : {0., .01}) {
        CAPTURE(nativeFirst, separation);
        Drawing drawing;
        std::unique_ptr<LC_OffsetCurve> pending{native(drawing, true, false)};
        auto plain = pending->toPlainSpline();
        plain->move({0, separation});
        plain->setLayer(drawing.graphic.getActiveLayer());
        auto* ordinary = plain.get();
        auto* curve = pending.get();
        if (nativeFirst) drawing.graphic.addEntity(pending.release());
        drawing.graphic.addEntity(plain.release());
        if (!nativeFirst) drawing.graphic.addEntity(pending.release());
        const Source before(*curve);
        const auto query = curve->entityAt(0)->getStartpoint();
        const auto check = [&](auto* actionType) {
            using Action = std::remove_pointer_t<decltype(actionType)>;
            ControlProbe<Action> action(&drawing.context);
            action.init(0);
            action.click(query);
            CHECK(action.source() == ordinary);
            RS_Selection{&drawing.graphic, drawing.view.getViewPort()}.selectEntitiesList({ordinary}, false);
        };
        check(static_cast<LC_ActionSplineAddPoint*>(nullptr));
        check(static_cast<LC_ActionSplineAppendPoint*>(nullptr));
        check(static_cast<LC_ActionRemoveSplinePoints*>(nullptr));
        check(static_cast<LC_ActionSplineRemoveBetween*>(nullptr));
        before.check();
    }
}
