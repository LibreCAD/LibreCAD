/*******************************************************************************
**
** This file is part of the LibreCAD project, unit tests for RS_Modification
**
** Copyright (C) 2026 LibreCAD.org
**
** This program is free software; you can redistribute it and/or
** modify it under the terms of the GNU General Public License
** as published by the Free Software Foundation; either version 2
** of the License, or (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
**********************************************************************/

// RS_Modification::offset() used to queue every selected original for deletion
// when "keep originals" was off, whether or not an offset had been produced for
// it, and to report success unconditionally. An inward offset past a circle's
// radius therefore removed the circle, created nothing, and claimed success.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <QCoreApplication>

#include "drw_base.h"
#include "lc_curveoffset.h"
#include "lc_hyperbola.h"
#include "lc_offsetcurve.h"
#include "lc_offsetresultcheck.h"
#include "lc_parabola.h"
#include "lc_offsetpreviewsnapshot.h"
#include "lc_offsetbatchpreparation.h"
#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_document.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_modification.h"
#include "rs_polyline.h"
#include "rs_settings.h"
#include "rs_spline.h"
#include "rs_vector.h"

namespace {

RS_OffsetData inwardOffset(const double distance) {
    RS_OffsetData data;
    data.coord = RS_Vector{0.0, 0.0}; // the circles below are centred here
    data.distance = distance;
    data.keepOriginals = false;
    data.useCurrentLayer = true;
    data.useCurrentAttributes = true;
    return data;
}

// The batch never owns what it holds; tests that do not apply it free the additions.
struct BatchGuard {
    LC_DocumentModificationBatch ctx;
    ~BatchGuard() { qDeleteAll(ctx.entitiesToAdd); }
};

} // namespace

TEST_CASE("RS_Modification::offset keeps a source it could not offset",
          "[modification][offset]") {
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
    BatchGuard guard;

    const bool result = RS_Modification::offset(inwardOffset(10.0), {&circle}, false, guard.ctx);

    CHECK_FALSE(result);
    CHECK_FALSE(guard.ctx.success);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("RS_Modification::offset removes only the sources it offset",
          "[modification][offset]") {
    RS_Circle small{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
    RS_Circle large{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    BatchGuard guard;

    const bool result = RS_Modification::offset(inwardOffset(10.0), {&small, &large}, false, guard.ctx);

    CHECK(result);
    CHECK(guard.ctx.success);
    REQUIRE(guard.ctx.entitiesToAdd.size() == 1);
    const auto* offsetCircle = dynamic_cast<RS_Circle*>(guard.ctx.entitiesToAdd.front());
    REQUIRE(offsetCircle != nullptr);
    CHECK(offsetCircle->getRadius() == Catch::Approx(10.0));
    REQUIRE(guard.ctx.entitiesToDelete.size() == 1);
    CHECK(guard.ctx.entitiesToDelete.front() == &large);
}

TEST_CASE("RS_Modification::offset ends a series at a copy with nothing left, and keeps the source",
          "[modification][offset]") {
    // Radius 5, three inward copies 2 apart: radii 3 and 1 exist, the third does not.
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
    RS_OffsetData data = inwardOffset(2.0);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard guard;

    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {&circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    const LC_OffsetSourceOutcome& source = outcome.sources.front();
    CHECK(source.succeeded());
    CHECK_FALSE(source.complete());
    CHECK(source.copiesMade == 2);
    CHECK(source.copiesRequested == 3);
    CHECK(guard.ctx.entitiesToAdd.size() == 2);
    CHECK(guard.ctx.entitiesToDelete.isEmpty()); // short of a copy: the source stays

    // every copy made: the source goes
    BatchGuard all;
    data.number = 2;
    CHECK(RS_Modification::offset(data, {&circle}, false, all.ctx));
    CHECK(all.ctx.entitiesToAdd.size() == 2);
    CHECK(all.ctx.entitiesToDelete.size() == 1);

    // nothing left at the first copy
    BatchGuard none;
    const LC_OffsetBatchOutcome vanished =
        RS_Modification::offsetWithOutcome(inwardOffset(6.0), {&circle}, false, LC_OffsetBatchLimits{}, none.ctx);
    CHECK(vanished.sources.front().status == LC_OffsetSourceStatus::Vanished);
    CHECK(vanished.sources.front().copiesMade == 0);
    CHECK(none.ctx.entitiesToAdd.isEmpty());
    CHECK(none.ctx.entitiesToDelete.isEmpty());
    CHECK_FALSE(none.ctx.success);
}

TEST_CASE("RS_Modification::offset keeps the originals when asked to",
          "[modification][offset]") {
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    RS_OffsetData data = inwardOffset(10.0);
    data.keepOriginals = true;
    BatchGuard guard;

    CHECK(RS_Modification::offset(data, {&circle}, false, guard.ctx));
    CHECK(guard.ctx.entitiesToAdd.size() == 1);
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("RS_Modification::offset honours the current layer and pen options",
          "[modification][offset]") {
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    RS_OffsetData data = inwardOffset(10.0);
    data.useCurrentLayer = false;
    data.useCurrentAttributes = false;
    BatchGuard guard;

    REQUIRE(RS_Modification::offset(data, {&circle}, false, guard.ctx));
    CHECK_FALSE(guard.ctx.setActiveLayer);
    CHECK_FALSE(guard.ctx.setActivePen);

    data.useCurrentLayer = true;
    BatchGuard second;
    REQUIRE(RS_Modification::offset(data, {&circle}, false, second.ctx));
    CHECK(second.ctx.setActiveLayer);
    CHECK_FALSE(second.ctx.setActivePen);
}

// ---------------------------------------------------------------------------
// The per-source transaction (offsetWithOutcome), with spline sources.
// ---------------------------------------------------------------------------
namespace {

void ensureSettings() {
    static int argc = 1;
    static char arg0[] = "librecad_tests";
    static char* argv[] = {arg0, nullptr};
    static QCoreApplication* app =
        QCoreApplication::instance() ? QCoreApplication::instance() : new QCoreApplication(argc, argv);
    static bool ready = [] {
        QCoreApplication::setOrganizationName("LibreCAD");
        QCoreApplication::setApplicationName("LibreCAD-tests");
        RS_Settings::init("LibreCAD", "LibreCAD-tests");
        return true;
    }();
    (void)app;
    (void)ready;
}

RS_Spline* sCurve(RS_EntityContainer* parent = nullptr) {
    RS_SplineData d(3, false);
    d.controlPoints = {{0, 0}, {4, 6}, {8, -6}, {12, 0}};
    d.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    d.weights.assign(4, 1.0);
    return new RS_Spline(parent, d);
}

/**
 * An arc of radius 0.5 about (0, 2.6), from 45 to 135 degrees, as a rational
 * quadratic. Offset inwards by its radius it shrinks to the centre, which the
 * engine refuses; (0, 3) lies inside it, nearest to its apex (0, 3.1).
 */
RS_Spline* collapsingArc(RS_EntityContainer* parent = nullptr) {
    RS_SplineData d(2, false);
    const double r = 0.5;
    const RS_Vector c{0.0, 2.6};
    d.controlPoints = {c + RS_Vector{r * M_SQRT1_2, r * M_SQRT1_2}, c + RS_Vector{0.0, r * M_SQRT2},
                       c + RS_Vector{-r * M_SQRT1_2, r * M_SQRT1_2}};
    d.knotslist = {0, 0, 0, 1, 1, 1};
    d.weights = {1.0, M_SQRT1_2, 1.0};
    return new RS_Spline(parent, d);
}

RS_OffsetData towards(const RS_Vector& point, const double distance) {
    RS_OffsetData data;
    data.coord = point;
    data.distance = distance;
    data.keepOriginals = false;
    data.useCurrentLayer = true;
    data.useCurrentAttributes = true;
    return data;
}

const LC_OffsetSourceOutcome& outcomeFor(const LC_OffsetBatchOutcome& outcome, const RS_Entity* source) {
    for (const LC_OffsetSourceOutcome& s : outcome.sources) {
        if (s.source == source) {
            return s;
        }
    }
    FAIL("no outcome for the source");
    return outcome.sources.front();
}

} // namespace

TEST_CASE("Offset copies are clamped for Offset only", "[modification][offset]") {
    RS_OffsetData offset;
    offset.multipleCopies = true;
    offset.number = 250;
    CHECK(offset.obtainNumberOfCopies() == RS_OffsetData::kMaximumOffsetCopies);
    offset.number = 0;
    CHECK(offset.obtainNumberOfCopies() == 1);
    // Move, Rotate and Scale share the base helper and keep its range
    RS_MoveData move;
    move.multipleCopies = true;
    move.number = 250;
    CHECK(move.obtainNumberOfCopies() == 250);
    RS_RotateData rotate;
    rotate.multipleCopies = true;
    rotate.number = 250;
    CHECK(rotate.obtainNumberOfCopies() == 250);
    RS_ScaleData scale;
    scale.multipleCopies = true;
    scale.number = 250;
    CHECK(scale.obtainNumberOfCopies() == 250);
}

TEST_CASE("A spline source is offset by the engine and keeps its own outcome", "[modification][offset]") {
    std::unique_ptr<RS_Spline> spline{sCurve()};
    std::unique_ptr<RS_Spline> singular{collapsingArc()};
    RS_Line line{nullptr, RS_LineData{{0.0, 20.0}, {10.0, 20.0}}};
    BatchGuard guard;

    // Towards (6, 9): 0.75 is regular for the curve, and for the line a parallel.
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(towards(RS_Vector{6.0, 9.0}, 0.75), {spline.get(), &line}, false,
                                           LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 2);
    const LC_OffsetSourceOutcome& fromSpline = outcomeFor(outcome, spline.get());
    CHECK(fromSpline.succeeded());
    CHECK(fromSpline.createdEntities.size() == 1); // one spline, its pieces its spans
    CHECK(fromSpline.usage.outputEntities == static_cast<size_t>(fromSpline.createdEntities.size()));
    CHECK(fromSpline.usage.cubicPieces > 1);
    for (const RS_Entity* piece : fromSpline.createdEntities) {
        CHECK(piece->rtti() == RS2::EntitySpline);
    }
    CHECK(outcomeFor(outcome, &line).succeeded());

    BatchGuard failing;
    const LC_OffsetBatchOutcome refused = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{0.0, 3.0}, 0.5), {singular.get()}, false, LC_OffsetBatchLimits{}, failing.ctx);
    // a spline the engine refuses is not retried by mutating a clone
    CHECK(refused.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(failing.ctx.entitiesToAdd.isEmpty());
    CHECK(failing.ctx.entitiesToDelete.isEmpty());
    CHECK_FALSE(failing.ctx.success);
}

TEST_CASE("A mixed selection offsets and removes only the sources that succeed", "[modification][offset]") {
    // From (0, 3): inside the circle, whose inward offset of 0.5 exists; inside
    // the arc of radius 0.5, whose inward offset of 0.5 shrinks to a point.
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 3.0}, 20.0}};
    std::unique_ptr<RS_Spline> spline{collapsingArc()};
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{0.0, 3.0}, 0.5), {spline.get(), &circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 2);
    CHECK(outcome.sources[0].source == spline.get()); // incoming order is kept
    CHECK(outcome.sources[0].status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(outcome.sources[0].createdEntities.isEmpty());
    CHECK(outcome.sources[1].succeeded());
    REQUIRE(outcome.sources[1].createdEntities.size() == 1);
    CHECK(guard.ctx.entitiesToAdd == outcome.sources[1].createdEntities);
    REQUIRE(guard.ctx.entitiesToDelete.size() == 1);
    CHECK(guard.ctx.entitiesToDelete.front() == &circle);
    CHECK(guard.ctx.success);
}

TEST_CASE("Each source is offset once, in the order given", "[modification][offset]") {
    RS_Circle first{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    RS_Circle second{nullptr, RS_CircleData{RS_Vector{100.0, 0.0}, 20.0}};
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        inwardOffset(5.0), {&second, &first, &second}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 2);
    CHECK(outcome.sources[0].source == &second);
    CHECK(outcome.sources[1].source == &first);
    CHECK(guard.ctx.entitiesToAdd.size() == 2);
}

TEST_CASE("Deleted, hidden and locked sources are left alone", "[modification][offset]") {
    RS_Layer locked{"locked"};
    locked.lock(true);
    RS_Circle onLocked{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    onLocked.setLayer(&locked);
    RS_Circle hidden{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    hidden.setVisible(false);
    RS_Circle deleted{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    deleted.setFlag(RS2::FlagDeleted);
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        inwardOffset(5.0), {&onLocked, &hidden, &deleted, nullptr}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 4);
    CHECK(outcomeFor(outcome, &onLocked).status == LC_OffsetSourceStatus::NotVisibleOrLocked);
    CHECK(outcomeFor(outcome, &hidden).status == LC_OffsetSourceStatus::NotVisibleOrLocked);
    CHECK(outcomeFor(outcome, &deleted).status == LC_OffsetSourceStatus::NotVisibleOrLocked);
    CHECK(outcomeFor(outcome, nullptr).status == LC_OffsetSourceStatus::InvalidSource);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("An unusable current layer stops every source before anything is built", "[modification][offset]") {
    ensureSettings();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    auto* target = new RS_Layer("target");
    graphic.addLayer(target);
    graphic.activateLayer(target);
    auto* circle = new RS_Circle(&graphic, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0});
    graphic.addEntity(circle);
    circle->setLayer(graphic.findLayer("0")); // the source itself stays editable

    for (const bool frozen : {false, true}) {
        target->lock(!frozen);
        target->freeze(frozen);
        BatchGuard guard;
        const LC_OffsetBatchOutcome outcome =
            RS_Modification::offsetWithOutcome(inwardOffset(5.0), {circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
        CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::TargetLayerUnavailable);
        CHECK(guard.ctx.entitiesToAdd.isEmpty());
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
    // with the option off, the source's own layer is kept and the offset proceeds
    target->lock(false);
    target->freeze(true);
    RS_OffsetData data = inwardOffset(5.0);
    data.useCurrentLayer = false;
    BatchGuard guard;
    CHECK(RS_Modification::offsetWithOutcome(data, {circle}, false, LC_OffsetBatchLimits{}, guard.ctx)
              .anySourceSucceeded());
}

TEST_CASE("Output limits count every copy of a source, and the request", "[modification][offset][limits]") {
    std::unique_ptr<RS_Spline> spline{sCurve()};
    RS_OffsetData data = towards(RS_Vector{6.0, 9.0}, 0.5);
    BatchGuard one;
    const LC_OffsetBatchOutcome single =
        RS_Modification::offsetWithOutcome(data, {spline.get()}, false, LC_OffsetBatchLimits{}, one.ctx);
    REQUIRE(single.sources.front().succeeded());
    const LC_OffsetOutputUsage perCopy = single.sources.front().usage;

    // room for one copy's pieces: the first copy fits, the second does not, and
    // neither is published nor the source removed
    LC_OffsetBatchLimits tight;
    REQUIRE(perCopy.cubicPieces > 1);
    tight.perSource.maxCubicPieces = perCopy.cubicPieces + 1;
    data.multipleCopies = true;
    data.number = 2;
    BatchGuard two;
    const LC_OffsetBatchOutcome capped =
        RS_Modification::offsetWithOutcome(data, {spline.get()}, false, tight, two.ctx);
    CHECK(capped.sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(two.ctx.entitiesToAdd.isEmpty());
    CHECK(two.ctx.entitiesToDelete.isEmpty());

    // a source too large for what is left of the request fails without using it,
    // and a smaller later source still fits
    RS_Circle small{nullptr, RS_CircleData{RS_Vector{50.0, 50.0}, 5.0}};
    RS_OffsetData both = towards(RS_Vector{6.0, 9.0}, 0.5);
    LC_OffsetBatchLimits request;
    request.maxDeepEntitiesPerRequest = perCopy.deepEntities - 1;
    BatchGuard three;
    const LC_OffsetBatchOutcome shared =
        RS_Modification::offsetWithOutcome(both, {spline.get(), &small}, false, request, three.ctx);
    CHECK(outcomeFor(shared, spline.get()).status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(outcomeFor(shared, &small).succeeded());
    CHECK(three.ctx.entitiesToAdd.size() == 1);

    // other entities count their copies the same way: a circle's copy is one
    // entity, so room for one fits the first copy and not the second
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    RS_OffsetData copies = towards(RS_Vector{0.0, 0.0}, 1.0);
    copies.multipleCopies = true;
    copies.number = 50;
    LC_OffsetBatchLimits oneEntity;
    oneEntity.perSource.maxOutputEntities = 1;
    BatchGuard four;
    const LC_OffsetBatchOutcome refused =
        RS_Modification::offsetWithOutcome(copies, {&circle}, false, oneEntity, four.ctx);
    CHECK(refused.sources.front().status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(four.ctx.entitiesToAdd.isEmpty());
    CHECK(four.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("A preview batch holds additions only", "[modification][offset]") {
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    BatchGuard guard;
    CHECK(RS_Modification::offsetWithOutcome(inwardOffset(5.0), {&circle}, true, LC_OffsetBatchLimits{}, guard.ctx)
              .anySourceSucceeded());
    CHECK(guard.ctx.entitiesToAdd.size() == 1);
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("A distance that overflows over the copies is refused", "[modification][offset]") {
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 20.0}};
    RS_OffsetData data = inwardOffset(std::numeric_limits<double>::max());
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {&circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
    CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
}

namespace {
/** A closed cubic through 8 points of a circle of radius 10: its radius of curvature is 8.5 to 9.3. */
RS_Spline* ring() {
    auto* spline = new RS_Spline(nullptr, RS_SplineData(3, false));
    for (int k = 0; k < 8; ++k) {
        const double a = k * M_PI / 4.0;
        spline->addControlPoint(RS_Vector{10.0 * std::cos(a), 10.0 * std::sin(a)});
    }
    spline->setClosed(true);
    return spline;
}
} // namespace

TEST_CASE("A spline shrunk away is kept, and its copies stop where nothing is left", "[modification][offset]") {
    std::unique_ptr<RS_Spline> source{ring()};
    BatchGuard none;
    const LC_OffsetBatchOutcome vanished = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{0.0, 0.0}, 20.0), {source.get()}, false, LC_OffsetBatchLimits{}, none.ctx);
    REQUIRE(vanished.sources.size() == 1);
    CHECK(vanished.sources.front().status == LC_OffsetSourceStatus::Vanished);
    CHECK(none.ctx.entitiesToAdd.isEmpty());
    CHECK(none.ctx.entitiesToDelete.isEmpty());

    // 4 and 8 inwards exist; 12 is past every radius of curvature
    RS_OffsetData data = towards(RS_Vector{0.0, 0.0}, 4.0);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard some;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {source.get()}, false, LC_OffsetBatchLimits{}, some.ctx);
    const LC_OffsetSourceOutcome& result = outcome.sources.front();
    CHECK(result.succeeded());
    CHECK(result.copiesMade == 2);
    CHECK(result.copiesRequested == 3);
    CHECK(some.ctx.entitiesToAdd.size() == 2);
    CHECK(some.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("Offsetting a spline cuts the loop past a tight bend", "[modification][offset]") {
    // Inside y = x^2, whose smallest radius of curvature is 0.5, at 1: the Direct
    // offset has two cusps and a loop between them; what the tools make does not.
    RS_SplineData d(2, false);
    d.controlPoints = {{-2, 4}, {0, -4}, {2, 4}};
    d.knotslist = {0, 0, 0, 1, 1, 1};
    d.weights.assign(3, 1.0);
    const RS_Spline parabola(nullptr, d);
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{0.0, 3.0}, 1.0), {const_cast<RS_Spline*>(&parabola)}, false, LC_OffsetBatchLimits{},
        guard.ctx);
    REQUIRE(outcome.sources.front().succeeded());
    REQUIRE_FALSE(guard.ctx.entitiesToAdd.isEmpty());
    const LC_CurveOffsetOptions options = LC_CurveOffset::makeOffsetOptions(parabola, 1.0);
    // the least distance from the source over dense samples of the entities
    const auto nearestApproach = [&](const auto& entities) {
        double least = RS_MAXDOUBLE;
        for (const auto& e : entities) {
            const auto* spline = dynamic_cast<const RS_Spline*>(&*e);
            REQUIRE(spline != nullptr);
            double t0 = 0.0;
            double t1 = 0.0;
            REQUIRE(spline->getParameterDomain(t0, t1));
            for (int k = 0; k <= 200; ++k) {
                LC_CurveJet jet;
                REQUIRE(spline->tryEvaluateJet(t0 + (t1 - t0) * k / 200.0, LC_CurveEvaluationSide::Interior, jet));
                const LC_OffsetSideResolution nearest = LC_CurveOffset::resolveSide(parabola, jet.point, options);
                REQUIRE(nearest.status == LC_CurveOffsetStatus::Ok);
                least = std::min(least, nearest.distance);
            }
        }
        return least;
    };
    CHECK(nearestApproach(guard.ctx.entitiesToAdd) >= 1.0 - 2.0 * options.tolerance.requestedGeometry);
    const LC_CurveOffsetMaterializationResult direct = LC_CurveOffset::createEntities(
        parabola, LC_CurveOffset::makeSideRequest(LC_CurveOffsetSide::Left, 1.0),
        LC_CurveOffset::makeDirectOptions(parabola, 1.0), LC_CurveOffset::makeDirectSourceBudget());
    REQUIRE(direct.status == LC_CurveOffsetStatus::Ok);
    CHECK(nearestApproach(direct.entities) < 0.9);
}

TEST_CASE("The engine's reason for refusing a spline is kept", "[modification][offset]") {
    std::unique_ptr<RS_Spline> spline{sCurve()};
    LC_CurveJet onCurve;
    REQUIRE(spline->tryEvaluateJet(0.3, LC_CurveEvaluationSide::Interior, onCurve));
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        towards(onCurve.point, 0.5), {spline.get()}, false, LC_OffsetBatchLimits{}, guard.ctx);
    CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(outcome.sources.front().engineStatus == LC_CurveOffsetStatus::AmbiguousSide);

    std::unique_ptr<RS_Spline> singular{collapsingArc()};
    BatchGuard failing;
    const LC_OffsetBatchOutcome refused = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{0.0, 3.0}, 0.5), {singular.get()}, false, LC_OffsetBatchLimits{}, failing.ctx);
    CHECK(refused.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(refused.sources.front().engineStatus != LC_CurveOffsetStatus::Ok);
}

TEST_CASE("Preview limits are an eighth of the commit's", "[modification][offset][limits]") {
    const LC_OffsetBatchLimits full;
    const LC_OffsetBatchLimits preview = LC_OffsetBatchLimits::preview();
    CHECK(preview.perSource.maxCubicPieces * 8 == full.perSource.maxCubicPieces);
    CHECK(preview.perSource.maxOutputEntities * 8 == full.perSource.maxOutputEntities);
    CHECK(preview.perSource.maxDeepEntities * 8 == full.perSource.maxDeepEntities);
    CHECK(preview.maxDeepEntitiesPerRequest * 8 == full.maxDeepEntitiesPerRequest);
    CHECK(preview.maxSamples * 8 == LC_CurveOffset::kDefaultMaxSamples);
    CHECK(preview.maxIntersectionPairs * 8 == LC_CurveOffset::kDefaultMaxIntersectionPairs);
    CHECK(isValidOffsetBudget(preview.perSource));
}

TEST_CASE("A preview cache hands back copies of what fits the budget left", "[modification][offset]") {
    std::unique_ptr<RS_Spline> spline{sCurve()};
    LC_OffsetPreviewCache cache;
    const LC_OffsetSourceBudget budget = makeDefaultOffsetSourceBudget();

    // a success is reused while its output fits
    LC_CurveOffsetMaterializationResult made;
    made.status = LC_CurveOffsetStatus::Ok;
    made.entities.emplace_back(new RS_Line(nullptr, RS_LineData{{0, 0}, {1, 1}}));
    made.usage = {1, 1, 1};
    cache.keep(spline.get(), LC_CurveOffsetSide::Left, 0.5, budget, made);
    LC_CurveOffsetMaterializationResult found;
    REQUIRE(cache.find(spline.get(), LC_CurveOffsetSide::Left, 0.5, budget, found));
    CHECK(found.status == LC_CurveOffsetStatus::Ok);
    REQUIRE(found.entities.size() == 1);
    CHECK(found.entities.front().get() != made.entities.front().get()); // a copy
    CHECK(found.entities.front()->getEndpoint() == RS_Vector(1, 1));
    CHECK_FALSE(cache.find(spline.get(), LC_CurveOffsetSide::Right, 0.5, budget, found));
    CHECK_FALSE(cache.find(spline.get(), LC_CurveOffsetSide::Left, 0.75, budget, found));
    CHECK_FALSE(cache.find(spline.get(), LC_CurveOffsetSide::Left, 0.5, LC_OffsetSourceBudget{0, 0, 0}, found));

    // a refusal for want of budget holds for no larger a budget
    LC_CurveOffsetMaterializationResult tooMuch;
    tooMuch.status = LC_CurveOffsetStatus::LimitExceeded;
    const LC_OffsetSourceBudget small{8, 8, 8};
    cache.keep(spline.get(), LC_CurveOffsetSide::Left, 2.0, small, tooMuch);
    CHECK(cache.find(spline.get(), LC_CurveOffsetSide::Left, 2.0, LC_OffsetSourceBudget{4, 8, 8}, found));
    CHECK(found.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK_FALSE(cache.find(spline.get(), LC_CurveOffsetSide::Left, 2.0, budget, found));

    // any other refusal always
    LC_CurveOffsetMaterializationResult singular;
    singular.status = LC_CurveOffsetStatus::SingularOffset;
    cache.keep(spline.get(), LC_CurveOffsetSide::Left, 3.0, small, singular);
    CHECK(cache.find(spline.get(), LC_CurveOffsetSide::Left, 3.0, budget, found));
    CHECK(found.status == LC_CurveOffsetStatus::SingularOffset);

    cache.clear();
    CHECK_FALSE(cache.find(spline.get(), LC_CurveOffsetSide::Left, 0.5, budget, found));
}

TEST_CASE("A preview made through the cache is the preview made without it", "[modification][offset]") {
    std::unique_ptr<RS_Spline> spline{sCurve()};
    LC_OffsetPreviewCache cache;
    const RS_OffsetData data = towards(RS_Vector{6.0, 9.0}, 0.75);
    std::vector<std::vector<RS_Vector>> runs;
    for (int run = 0; run < 3; ++run) {
        LC_DocumentModificationBatch ctx;
        RS_Modification::offsetWithOutcome(data, {spline.get()}, true, LC_OffsetBatchLimits::preview(), ctx,
                                           run == 0 ? nullptr : &cache);
        REQUIRE(ctx.entitiesToAdd.size() == 1);
        const auto* offset = dynamic_cast<const RS_Spline*>(ctx.entitiesToAdd.front());
        REQUIRE(offset != nullptr);
        runs.push_back(offset->getData().controlPoints);
        qDeleteAll(ctx.entitiesToAdd);
    }
    CHECK(runs[1] == runs[0]); // filled the cache
    CHECK(runs[2] == runs[0]); // from the cache
}

TEST_CASE("Portable preview entries rebind to a fresh owned source without producer effort",
          "[modification][offset][preview-portable]") {
    std::unique_ptr<RS_Spline> source{sCurve()}, owned{sCurve()};
    LC_OffsetPreviewCache parent, child;
    const auto data = towards({6, 9}, .75);
    BatchGuard first;
    const auto made = RS_Modification::offsetWithOutcome(data, {source.get()}, true, {}, first.ctx, &parent);
    REQUIRE(made.sources.size() == 1); REQUIRE(made.sources.front().complete());
    REQUIRE(made.sources.front().cacheEngineRuns == 1);
    const auto before = parent.snapshot(source.get()); REQUIRE(before); REQUIRE(before->admitted());
    REQUIRE(before->entries.size() == 1);
    REQUIRE(child.restore(owned.get(), *before));
    LC_OffsetBatchLimits limited; limited.maxSamples = 1; limited.maxIntersectionPairs = 1;
    LC_OffsetSourceOutcome outcome;
    std::vector<std::unique_ptr<RS_Entity>> roots;
    outcome.status = RS_Modification::prepareOffsetSource(data, *owned, true, limited,
        limited.maxDeepEntitiesPerRequest, {}, roots, outcome, &child);
    REQUIRE(outcome.complete()); CHECK(outcome.reusedCacheCopies == 1);
    CHECK(outcome.cacheEngineRuns == 0); CHECK(outcome.rebaseEngineRuns == 0);
    CHECK(outcome.sampleUnits == 0); CHECK(outcome.intersectionPairAllowance == 0);
    REQUIRE(roots.size() == first.ctx.entitiesToAdd.size());
    const auto* expected = dynamic_cast<const RS_Spline*>(first.ctx.entitiesToAdd.front());
    const auto* actual = dynamic_cast<const RS_Spline*>(roots.front().get());
    REQUIRE(expected); REQUIRE(actual);
    CHECK(RS_Spline::geometryFingerprint(expected->getData()) == RS_Spline::geometryFingerprint(actual->getData()));
    const auto after = child.snapshot(owned.get()); REQUIRE(after);
    REQUIRE(parent.merge(source.get(), *before, *after));
    CHECK(parent.snapshot(source.get())->entries.size() == 1);
}

TEST_CASE("Portable preview refusals retain side distance and budget-sensitive reuse",
          "[modification][offset][preview-portable]") {
    RS_Line source{nullptr, {0, 0}, {1, 0}}, owned{nullptr, {0, 0}, {1, 0}};
    LC_OffsetPreviewCache parent, child;
    const LC_OffsetSourceBudget small{8, 8, 8};
    LC_CurveOffsetMaterializationResult refused; refused.status = LC_CurveOffsetStatus::LimitExceeded;
    parent.keep(&source, LC_CurveOffsetSide::Left, 1, small, refused);
    refused.status = LC_CurveOffsetStatus::SingularOffset;
    parent.keep(&source, LC_CurveOffsetSide::Right, 1, small, refused);
    const auto snapshot = parent.snapshot(&source); REQUIRE(snapshot);
    REQUIRE(child.restore(&owned, *snapshot));
    LC_CurveOffsetMaterializationResult found;
    CHECK(child.find(&owned, LC_CurveOffsetSide::Left, 1, {4, 8, 8}, found));
    CHECK(found.status == LC_CurveOffsetStatus::LimitExceeded);
    CHECK_FALSE(child.find(&owned, LC_CurveOffsetSide::Left, 1, makeDefaultOffsetSourceBudget(), found));
    CHECK(child.find(&owned, LC_CurveOffsetSide::Right, 1, makeDefaultOffsetSourceBudget(), found));
    CHECK(found.status == LC_CurveOffsetStatus::SingularOffset);
    CHECK_FALSE(child.find(&source, LC_CurveOffsetSide::Left, 1, small, found));
    CHECK_FALSE(child.find(&owned, LC_CurveOffsetSide::Right, 2, small, found));
    CHECK_FALSE(child.find(&owned, LC_CurveOffsetSide::FromDirectionPoint, 1, small, found));
}

TEST_CASE("Portable preview eviction accounts for entries belonging to other sources",
          "[modification][offset][preview-portable]") {
    for (bool overwrite : {false, true}) {
        CAPTURE(overwrite);
        RS_Line source{nullptr, {0, 0}, {1, 0}}, other{nullptr, {0, 1}, {1, 1}}, owned;
        LC_OffsetPreviewCache parent, child;
        LC_CurveOffsetMaterializationResult made; made.status = LC_CurveOffsetStatus::Ok;
        made.entities.push_back(std::make_unique<RS_Line>(nullptr, RS_Vector{0, 2}, RS_Vector{1, 2}));
        made.usage = {1, 1, 1}; const auto budget = makeDefaultOffsetSourceBudget();
        parent.keep(&source, LC_CurveOffsetSide::Left, 1, budget, made);
        for (unsigned i = 1; i < 256; ++i) parent.keep(&other, LC_CurveOffsetSide::Left, i, budget, made);
        const auto before = parent.snapshot(&source); REQUIRE(before);
        CHECK(before->otherEntries == 255); REQUIRE(before->entries.size() == 1);
        REQUIRE(child.restore(&owned, *before));
        child.keep(&owned, overwrite ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right, 1, budget, made);
        const auto after = child.snapshot(&owned); REQUIRE(after);
        CHECK(after->cleared); CHECK(after->otherEntries == 0); CHECK(after->entries.size() == 1);
        REQUIRE(parent.merge(&source, *before, *after));
        LC_CurveOffsetMaterializationResult found;
        CHECK_FALSE(parent.find(&other, LC_CurveOffsetSide::Left, 255, budget, found));
        CHECK(parent.find(&source, overwrite ? LC_CurveOffsetSide::Left : LC_CurveOffsetSide::Right, 1, budget, found));
        CHECK(parent.snapshot(&source)->otherEntries == 0);
    }
}

TEST_CASE("Portable preview updates refuse stale revisions and malformed records atomically",
          "[modification][offset][preview-portable]") {
    RS_Line source{nullptr, {0, 0}, {1, 0}}, other, owned;
    LC_OffsetPreviewCache parent, child;
    LC_CurveOffsetMaterializationResult made; made.status = LC_CurveOffsetStatus::SingularOffset;
    const auto budget = makeDefaultOffsetSourceBudget();
    parent.keep(&source, LC_CurveOffsetSide::Left, 1, budget, made);
    const auto before = parent.snapshot(&source); REQUIRE(before); REQUIRE(child.restore(&owned, *before));
    child.keep(&owned, LC_CurveOffsetSide::Right, 1, budget, made);
    const auto after = child.snapshot(&owned); REQUIRE(after);
    auto duplicate = *after; duplicate.entries.push_back(duplicate.entries.back());
    CHECK_FALSE(duplicate.admitted()); CHECK_FALSE(parent.merge(&source, *before, duplicate));
    auto nonfinite = *after; nonfinite.entries.front().magnitude = std::numeric_limits<double>::infinity();
    CHECK_FALSE(nonfinite.admitted()); CHECK_FALSE(child.restore(&owned, nonfinite));
    CHECK(child.snapshot(&owned)->revision == after->revision);
    auto forgedOthers = *after; forgedOthers.otherEntries = 1;
    CHECK_FALSE(parent.merge(&source, *before, forgedOthers));
    parent.keep(&other, LC_CurveOffsetSide::Left, 1, budget, made);
    CHECK_FALSE(parent.merge(&source, *before, *after));
    LC_CurveOffsetMaterializationResult found;
    CHECK(parent.find(&source, LC_CurveOffsetSide::Left, 1, budget, found));
    CHECK(parent.find(&other, LC_CurveOffsetSide::Left, 1, budget, found));
    CHECK_FALSE(parent.find(&source, LC_CurveOffsetSide::Right, 1, budget, found));
}

TEST_CASE("Ordered offset staging retains ordinary ownership without rerunning numeric preparation",
          "[modification][offset][ordered-preparation]") {
    class CountedLine final : public RS_Line {
    public:
        using RS_Line::RS_Line;
        mutable unsigned calls = 0;
        std::vector<RS_Entity*> createOffset(const RS_Vector& point, const double& distance) const override {
            ++calls; return RS_Line::createOffset(point, distance);
        }
    };
    CountedLine first{nullptr, {0, 0}, {2, 0}}, second{nullptr, {0, 2}, {2, 2}};
    auto data = towards({4, 4}, .25); data.number = 2; data.multipleCopies = true;
    LC_DocumentModificationBatch batch;
    LC_OffsetBatchPreparation prepared{data, {&first, &first, &second}, false, {}};
    REQUIRE(prepared.advance(batch)); REQUIRE(batch.entitiesToAdd.size() == 4);
    REQUIRE(prepared.outcome().sources.size() == 2);
    CHECK(prepared.outcome().sources[0].source == &first); CHECK(prepared.outcome().sources[1].source == &second);
    CHECK(first.calls == 2); CHECK(second.calls == 2);
    const auto outputs = batch.entitiesToAdd;
    REQUIRE(prepared.advance(batch)); CHECK(batch.entitiesToAdd == outputs);
    CHECK(first.calls == 2); CHECK(second.calls == 2);
    CHECK_FALSE(first.isDeleted()); CHECK_FALSE(second.isDeleted());
    prepared.release(); qDeleteAll(batch.entitiesToAdd); batch.entitiesToAdd.clear();
}

TEST_CASE("Ordered offset staging observes request exhaustion before dispatching a later ellipse",
          "[modification][offset][ordered-preparation]") {
    RS_Line line{nullptr, {0, 0}, {2, 0}};
    RS_Ellipse ellipse{nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false}};
    auto data = towards({3, 2}, .25); data.number = 2; data.multipleCopies = true;
    LC_OffsetBatchLimits limits; limits.maxDeepEntitiesPerRequest = 2;
    LC_OffsetBatchPreparation prepared{data, {&line, &ellipse}, false, limits};
    LC_DocumentModificationBatch batch;
    REQUIRE(prepared.advance(batch)); CHECK_FALSE(prepared.pendingSource());
    REQUIRE(prepared.outcome().sources.size() == 2);
    CHECK(prepared.outcome().sources[0].complete());
    CHECK(prepared.outcome().sources[1].status == LC_OffsetSourceStatus::LimitExceeded);
    CHECK(prepared.outcome().sources[1].cacheEngineRuns == 0);
    CHECK(batch.entitiesToAdd.size() == 2);
    CHECK_FALSE(line.isDeleted()); CHECK_FALSE(ellipse.isDeleted());
}

// ---------------------------------------------------------------------------
// Exact, trimmed polyline chains in Modify > Offset.
// ---------------------------------------------------------------------------
namespace {
/** A polyline through @p vertices, owned by the caller. */
std::unique_ptr<RS_Polyline> polylineThrough(const std::vector<RS_Vector>& vertices, const bool closed) {
    auto polyline = std::make_unique<RS_Polyline>(nullptr);
    for (const RS_Vector& v : vertices) {
        polyline->addVertex(v);
    }
    if (closed) {
        polyline->setClosed(true);
        polyline->endPolyline(); // adds the closing segment
    }
    return polyline;
}

/** Two 4 x 4 squares joined by a neck 1 high. */
std::unique_ptr<RS_Polyline> dumbbell() {
    return polylineThrough({{0, 0}, {4, 0}, {4, 1.5}, {8, 1.5}, {8, 0}, {12, 0}, {12, 4}, {8, 4}, {8, 2.5}, {4, 2.5},
                            {4, 4}, {0, 4}},
                           true);
}

std::unique_ptr<RS_Polyline> rectangle() {
    return polylineThrough({{0, 0}, {10, 0}, {10, 4}, {0, 4}}, true);
}
} // namespace

TEST_CASE("Ordered offset staging preserves polyline run aliases and whole-source coverage",
          "[modification][offset][ordered-preparation]") {
    for (bool whole : {false, true}) {
        const auto source = polylineThrough({{0, 0}, {10, 0}, {10, 10}}, false);
        QList<RS_Entity*> selected{source->entityAt(0), source->entityAt(1)};
        if (whole) selected.append(source.get());
        const auto data = towards({5, -1}, 1);
        BatchGuard expected;
        const auto outcome = RS_Modification::offsetWithOutcome(data, selected, false, {}, expected.ctx);
        LC_OffsetBatchPreparation prepared{data, selected, false, {}};
        LC_DocumentModificationBatch batch;
        REQUIRE_FALSE(prepared.advance(batch));
        CHECK(prepared.pendingSource() == (whole ? source.get() : selected.front()));
        CHECK(batch.entitiesToAdd.empty());
        CHECK(batch.entitiesToDelete.empty());
        REQUIRE(outcome.sources.size() == selected.size());
        REQUIRE(expected.ctx.entitiesToAdd.size() == 1);
        for (const auto& row : outcome.sources) {
            const bool owner = row.source == prepared.pendingSource();
            CHECK(row.complete());
            CHECK(row.createdEntities.size() == int(owner));
            CHECK(row.sourceRemoved == whole);
        }
    }
}

TEST_CASE("Offset checks the parent and selected segments before building a run",
          "[modification][offset][ordered-preparation][provenance]") {
    auto source = rectangle();
    const bool pair = GENERATE(false, true);
    bool valid = false;
    SECTION("projected polyline") {
        source->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS")});
    }
    SECTION("3D polyline") {
        source->setDrwExtData({std::make_shared<DRW_Variant>(1001, "librecad_polyline_3d")});
    }
    SECTION("projected member") {
        source->entityAt(0)->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS")});
    }
    SECTION("nonplanar line") {
        static_cast<RS_Line*>(source->entityAt(0))->setStartpoint({0, 0, 1});
    }
    SECTION("arc with invalid center or rendering data") {
        source = std::make_unique<RS_Polyline>();
        source->addVertex({0, 0}, .5);
        source->addVertex({10, 0});
        source->addVertex({10, 4});
        source->addVertex({0, 4});
        auto* arc = dynamic_cast<RS_Arc*>(source->firstEntity());
        REQUIRE(arc);
        if (GENERATE(false, true)) arc->getData().center.z = 1;
        else arc->getData().angularLength = std::numeric_limits<double>::infinity();
    }
    SECTION("ordinary parent and unrelated sibling") {
        source->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_LWPOLYLINE"),
                               std::make_shared<DRW_Variant>(1000, "LibreCAD_POLYLINE_OCS")});
        source->entityAt(2)->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS")});
        valid = true;
    }
    QList<RS_Entity*> selected{source->entityAt(0)};
    if (pair) selected.prepend(source->entityAt(1));
    const auto data = towards({5, -1}, 1);
    BatchGuard direct;
    const auto outcome = RS_Modification::offsetWithOutcome(data, selected, false, {}, direct.ctx);
    REQUIRE(outcome.sources.size() == selected.size());
    for (const auto& row : outcome.sources) {
        CHECK(row.complete() == valid);
        if (!valid) CHECK(row.engineStatus == LC_CurveOffsetStatus::InvalidSource);
    }
    CHECK(direct.ctx.entitiesToAdd.size() == int(valid));
    CHECK(direct.ctx.entitiesToDelete.isEmpty());

    LC_OffsetBatchPreparation prepared{data, selected, true, {}};
    LC_DocumentModificationBatch batch;
    CHECK(prepared.advance(batch) == !valid);
    CHECK(prepared.pendingSource() == (valid ? selected.front() : nullptr));
    CHECK(batch.entitiesToAdd.isEmpty());
    CHECK(batch.entitiesToDelete.isEmpty());
}

TEST_CASE("Curve offset keeps projected and nonplanar primitives out of both batch paths",
          "[modification][offset][ordered-preparation][provenance]") {
    // A projected bulged LWPOLYLINE can import as separate lines and elliptic arcs.
    RS_Line line{nullptr, RS_LineData{{0, 0}, {10, 0}}};
    line.setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS")});
    RS_Ellipse projected{nullptr, RS_EllipseData{{15, 0}, {5, 0}, .5, M_PI, 2 * M_PI, false}};
    projected.setDrwExtData({std::make_shared<DRW_Variant>(1001, "librecad_conic_ocs")});
    RS_Ellipse tilted{nullptr, RS_EllipseData{{15, 0}, {5, 0, 1}, .5, 0, 0, false}};
    RS_Line elevated{nullptr, RS_LineData{{0, 0, 1}, {10, 0}}};
    RS_Circle circle{nullptr, RS_CircleData{{0, 0, 1}, 5}};
    RS_Arc arc{nullptr, RS_ArcData{{0, 0}, 5, 0, M_PI_2, false}};
    arc.getData().angularLength = std::numeric_limits<double>::infinity();
    RS_Line valid{nullptr, RS_LineData{{0, 3}, {10, 3}}};
    valid.setDrwExtData({std::make_shared<DRW_Variant>(1001, "CUSTOM"),
                         std::make_shared<DRW_Variant>(1000, "LibreCAD_POLYLINE_OCS")});
    const QList<RS_Entity*> selected{&line, &projected, &tilted, &elevated, &circle, &arc, &valid};
    const auto data = towards({15, -6}, 1.);
    const auto check = [&](const LC_OffsetBatchOutcome& outcome, const LC_DocumentModificationBatch& batch) {
        REQUIRE(outcome.sources.size() == selected.size());
        for (const auto& row : outcome.sources) {
            CHECK(row.complete() == (row.source == &valid));
            if (row.source != &valid) CHECK(row.engineStatus == LC_CurveOffsetStatus::InvalidSource);
        }
        CHECK(batch.entitiesToAdd.size() == 1);
        CHECK(batch.entitiesToDelete == QList<RS_Entity*>{&valid});
    };
    BatchGuard direct;
    const auto outcome = RS_Modification::offsetWithOutcome(data, selected, false, {}, direct.ctx);
    check(outcome, direct.ctx);
    LC_OffsetBatchPreparation prepared{data, selected, false, {}};
    LC_DocumentModificationBatch batch;
    REQUIRE(prepared.advance(batch));
    check(prepared.outcome(), batch);
}

TEST_CASE("Curve offset retains a standalone full-turn arc but rejects an empty sweep",
          "[modification][offset][ordered-preparation][provenance]") {
    RS_Arc full{nullptr, RS_ArcData{{0, 0}, 5, 0, 2 * M_PI, false}};
    RS_Arc empty{nullptr, RS_ArcData{{0, 0}, 5, 0, 0, false}};
    RS_Arc projected{nullptr, full.getData()};
    projected.setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS")});
    const QList<RS_Entity*> selected{&full, &empty, &projected};
    const auto data = towards({8, 0}, 1.);
    const auto check = [&](const LC_OffsetBatchOutcome& outcome, const LC_DocumentModificationBatch& batch) {
        REQUIRE(outcome.sources.size() == selected.size());
        CHECK(outcome.sources[0].complete());
        CHECK(outcome.sources[1].engineStatus == LC_CurveOffsetStatus::InvalidSource);
        CHECK(outcome.sources[2].engineStatus == LC_CurveOffsetStatus::InvalidSource);
        CHECK(batch.entitiesToDelete == QList<RS_Entity*>{&full});
        REQUIRE(batch.entitiesToAdd.size() == 1);
        const auto* arc = dynamic_cast<const RS_Arc*>(batch.entitiesToAdd.front());
        REQUIRE(arc);
        CHECK(arc->getRadius() == 6.);
        CHECK(arc->getStartpoint().distanceTo({6, 0}) < 1e-12);
        CHECK(arc->getEndpoint().distanceTo({6, 0}) < 1e-12);
        CHECK(arc->getData().angularLength == 360.);
    };
    BatchGuard direct;
    const auto outcome = RS_Modification::offsetWithOutcome(data, selected, false, {}, direct.ctx);
    check(outcome, direct.ctx);
    LC_OffsetBatchPreparation prepared{data, selected, false, {}};
    LC_DocumentModificationBatch batch;
    REQUIRE(prepared.advance(batch));
    check(prepared.outcome(), batch);
}

TEST_CASE("A nonplanar elliptic segment cannot block a valid line in the same batch",
          "[modification][offset][ordered-preparation][provenance]") {
    RS_Polyline source{nullptr};
    source.addVertex({0, 0});
    source.addVertex({10, 0});
    RS_EllipseData arc{{15, 0}, {5, 0}, .5, M_PI, 2 * M_PI, false};
    bool planar = false;
    SECTION("elevated center") { arc.center.z = 1; }
    SECTION("tilted axis") { arc.majorP.z = 1; }
    SECTION("planar segment") { planar = true; }
    auto* ellipse = new RS_Ellipse(&source, arc);
    source.RS_EntityContainer::addEntity(ellipse);
    const auto data = towards({15, -6}, 1.);
    LC_OffsetBatchPreparation prepared{data, {ellipse, source.firstEntity()}, false, {}};
    LC_DocumentModificationBatch batch;
    REQUIRE(prepared.advance(batch) == !planar);
    if (planar) {
        CHECK(prepared.pendingSource() == ellipse);
    } else {
        REQUIRE(prepared.outcome().sources.size() == 2);
        CHECK(prepared.outcome().sources[0].engineStatus == LC_CurveOffsetStatus::InvalidSource);
        CHECK(prepared.outcome().sources[1].complete());
        CHECK(batch.entitiesToAdd.size() == 1);
        CHECK(batch.entitiesToDelete.isEmpty());
    }
}

TEST_CASE("Curve erosion splits the dumbbell into two closed chains in a single copy", "[modification][offset][join]") {
    const auto source = dumbbell();
    BatchGuard guard;
    const auto outcome = RS_Modification::offsetWithOutcome(towards({1, 2}, .6), {source.get()}, false, {}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    const auto& row = outcome.sources.front();
    REQUIRE(row.complete());
    CHECK(row.copiesMade == 1);
    CHECK(row.copyOutputCounts == std::vector<std::size_t>{2});
    REQUIRE(guard.ctx.entitiesToAdd.size() == 2);
    for (auto* entity : guard.ctx.entitiesToAdd) {
        const auto* path = dynamic_cast<const RS_Polyline*>(entity);
        REQUIRE(path);
        CHECK(path->isClosed());
    }
    CHECK(row.sourceRemoved);

    // At 0.4 the neck survives, including all four sharp joins.
    BatchGuard ring;
    const LC_OffsetBatchOutcome kept = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{1.0, 2.0}, 0.4), {source.get()}, false, LC_OffsetBatchLimits{}, ring.ctx);
    CHECK(kept.sources.front().succeeded());
    REQUIRE(ring.ctx.entitiesToAdd.size() == 1);
    CHECK(static_cast<const RS_Polyline*>(ring.ctx.entitiesToAdd.front())->count() == 12);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A polyline shrunk past its size vanishes and is kept", "[modification][offset]") {
    // the 10 x 4 rectangle shrunk by 3: the legacy offset is an inverted 4 x 2 rectangle
    const auto source = rectangle();
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{5.0, 1.5}, 3.0), {source.get()}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::Vanished);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A polyline series stops where nothing is left", "[modification][offset]") {
    // M-M1: the rectangle at 1, 2 and 3; at 2 its legacy offset is a zero-area loop
    const auto source = rectangle();
    RS_OffsetData data = towards(RS_Vector{5.0, 1.5}, 1.0);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {source.get()}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    const LC_OffsetSourceOutcome& result = outcome.sources.front();
    CHECK(result.succeeded());
    CHECK(result.copiesMade == 1);
    CHECK(result.copiesRequested == 3);
    CHECK(result.stoppedBy == LC_OffsetSourceStatus::Vanished);
    REQUIRE(guard.ctx.entitiesToAdd.size() == 1);
    const auto* copy = static_cast<const RS_Polyline*>(guard.ctx.entitiesToAdd.front());
    CHECK(copy->getMin().distanceTo(RS_Vector{1, 1}) < 1e-9);
    CHECK(copy->getMax().distanceTo(RS_Vector{9, 3}) < 1e-9);
    CHECK(guard.ctx.entitiesToDelete.isEmpty()); // short of copies: the source stays
}

namespace {
/**
 * Straight arms exactly 10 apart (lc_curveoffset_trim_tests.cpp): between
 * them, at 5, their offsets lie on one line, which the engine refuses to trim.
 */
std::unique_ptr<LC_SplinePoints> keyhole(const RS_Vector& shift = RS_Vector{0.0, 0.0}) {
    LC_SplinePointsData d(false, false);
    d.useControlPoints = true;
    for (const RS_Vector& p : {RS_Vector{-20, 0}, RS_Vector{-10, 0}, RS_Vector{0, 0}, RS_Vector{10, -8},
                               RS_Vector{24, -8}, RS_Vector{24, 18}, RS_Vector{10, 18}, RS_Vector{0, 10},
                               RS_Vector{-10, 10}, RS_Vector{-20, 10}}) {
        d.controlPoints.push_back(p + shift);
    }
    return std::make_unique<LC_SplinePoints>(nullptr, d);
}
} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A failure after the first copy keeps the copies made", "[modification][offset]") {
    const auto source = keyhole();
    // between the arms, nearer the lower one: the left of the curve
    RS_OffsetData data = towards(RS_Vector{-10.0, 2.0}, 2.5);
    BatchGuard first;
    const LC_OffsetBatchOutcome one =
        RS_Modification::offsetWithOutcome(data, {source.get()}, false, LC_OffsetBatchLimits{}, first.ctx);
    REQUIRE(one.sources.front().succeeded()); // 2.5 is regular
    data.multipleCopies = true;
    data.number = 2;
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {source.get()}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    const LC_OffsetSourceOutcome& result = outcome.sources.front();
    CHECK(result.succeeded());
    CHECK(result.copiesMade == 1);
    CHECK(result.stoppedBy == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(result.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology);
    CHECK(guard.ctx.entitiesToAdd.size() == static_cast<qsizetype>(result.createdEntities.size()));
    CHECK_FALSE(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
    CHECK_FALSE(result.sourceRemoved);
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A zero-length line and an unbounded hyperbola are refused with their reasons", "[modification][offset]") {
    RS_Line point{nullptr, RS_LineData{{1.0, 1.0}, {1.0, 1.0}}};
    BatchGuard line;
    const LC_OffsetBatchOutcome fromLine = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{1.0, 3.0}, 1.0), {&point}, false, LC_OffsetBatchLimits{}, line.ctx);
    CHECK(fromLine.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(fromLine.sources.front().detail == LC_OffsetFailureDetail::ZeroLength);
    CHECK(line.ctx.entitiesToAdd.isEmpty());

    // x^2/9 - y^2/4 = 1, the whole right branch
    LC_Hyperbola branch{nullptr, LC_HyperbolaData{RS_Vector{0.0, 0.0}, RS_Vector{3.0, 0.0}, 2.0 / 3.0}};
    REQUIRE(branch.isInfinite());
    BatchGuard hyperbola;
    const LC_OffsetBatchOutcome fromHyperbola = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{10.0, 0.0}, 1.0), {&branch}, false, LC_OffsetBatchLimits{}, hyperbola.ctx);
    CHECK(fromHyperbola.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(fromHyperbola.sources.front().detail == LC_OffsetFailureDetail::Unbounded);
    CHECK(hyperbola.ctx.entitiesToAdd.isEmpty());
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("An arc shrunk past its radius vanishes, and an arc series stops", "[modification][offset]") {
    // radius 5 about the origin, 0 to 90 degrees; (1, 1) is inside it
    RS_Arc arc{nullptr, RS_ArcData{RS_Vector{0.0, 0.0}, 5.0, 0.0, M_PI_2, false}};
    BatchGuard none;
    const LC_OffsetBatchOutcome vanished = RS_Modification::offsetWithOutcome(
        towards(RS_Vector{1.0, 1.0}, 6.0), {&arc}, false, LC_OffsetBatchLimits{}, none.ctx);
    CHECK(vanished.sources.front().status == LC_OffsetSourceStatus::Vanished);
    CHECK(none.ctx.entitiesToAdd.isEmpty());
    CHECK(none.ctx.entitiesToDelete.isEmpty());

    RS_OffsetData data = towards(RS_Vector{1.0, 1.0}, 2.0);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard some;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {&arc}, false, LC_OffsetBatchLimits{}, some.ctx);
    const LC_OffsetSourceOutcome& result = outcome.sources.front();
    CHECK(result.succeeded());
    CHECK(result.copiesMade == 2);
    CHECK(result.stoppedBy == LC_OffsetSourceStatus::Vanished);
    REQUIRE(some.ctx.entitiesToAdd.size() == 2);
    CHECK(static_cast<const RS_Arc*>(some.ctx.entitiesToAdd[0])->getRadius() == Catch::Approx(3.0));
    CHECK(static_cast<const RS_Arc*>(some.ctx.entitiesToAdd[1])->getRadius() == Catch::Approx(1.0));
    CHECK(some.ctx.entitiesToDelete.isEmpty());
}

namespace {
/** Whether @p polyline's vertices are @p expected, in any order and from any start. */
bool hasVertices(const RS_Polyline& polyline, const std::vector<RS_Vector>& expected) {
    std::vector<RS_Vector> vertices{polyline.getStartpoint()};
    for (const RS_Entity* segment : polyline) {
        vertices.push_back(segment->getEndpoint());
    }
    if (polyline.isClosed() && vertices.size() > 1 && vertices.front().distanceTo(vertices.back()) < 1e-9) {
        vertices.pop_back();
    }
    if (vertices.size() != expected.size()) {
        return false;
    }
    return std::all_of(vertices.begin(), vertices.end(), [&expected](const RS_Vector& v) {
        return std::any_of(expected.begin(), expected.end(), [&v](const RS_Vector& e) { return v.distanceTo(e) < 1e-9; });
    });
}

/** The one entity @p guard's batch holds. */
const RS_Entity& onlyAdded(const BatchGuard& guard) {
    REQUIRE(guard.ctx.entitiesToAdd.size() == 1);
    return *guard.ctx.entitiesToAdd.front();
}
} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A zero distance is refused for every type", "[modification][offset]") {
    RS_Line line{nullptr, RS_LineData{{0.0, 0.0}, {10.0, 0.0}}};
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
    RS_Arc arc{nullptr, RS_ArcData{RS_Vector{0.0, 0.0}, 5.0, 0.0, M_PI_2, false}};
    RS_Ellipse ellipse{nullptr, RS_EllipseData{RS_Vector{0.0, 0.0}, RS_Vector{10.0, 0.0}, 0.5, 0.0, 0.0, false}};
    const auto polyline = rectangle();
    std::unique_ptr<RS_Spline> spline{sCurve()};
    for (RS_Entity* source : std::initializer_list<RS_Entity*>{&line, &circle, &arc, &ellipse, polyline.get(), spline.get()}) {
        INFO("rtti " << source->rtti());
        BatchGuard guard;
        const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
            towards(RS_Vector{1.0, 1.0}, 0.0), {source}, false, LC_OffsetBatchLimits{}, guard.ctx);
        REQUIRE(outcome.sources.size() == 1);
        CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(outcome.sources.front().detail == LC_OffsetFailureDetail::InvalidDistance);
        CHECK(guard.ctx.entitiesToAdd.isEmpty());
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A negative distance offsets by its size", "[modification][offset]") {
    // the pick decides the side, not the sign: a line flipped over, and a
    // polyline's segments went to alternating sides
    RS_Line line{nullptr, RS_LineData{{0.0, 0.0}, {10.0, 0.0}}};
    BatchGuard fromLine;
    RS_Modification::offsetWithOutcome(towards(RS_Vector{5.0, 1.0}, -2.0), {&line}, false, LC_OffsetBatchLimits{},
                                       fromLine.ctx);
    const RS_Entity& parallel = onlyAdded(fromLine);
    CHECK(parallel.getStartpoint().distanceTo(RS_Vector{0.0, 2.0}) < 1e-9);
    CHECK(parallel.getEndpoint().distanceTo(RS_Vector{10.0, 2.0}) < 1e-9);

    const auto l = polylineThrough({{0, 0}, {10, 0}, {10, 10}}, false);
    BatchGuard fromPolyline;
    RS_Modification::offsetWithOutcome(towards(RS_Vector{5.0, -1.0}, -1.0), {l.get()}, false, LC_OffsetBatchLimits{},
                                       fromPolyline.ctx);
    const RS_Entity& offset = onlyAdded(fromPolyline);
    REQUIRE(offset.rtti() == RS2::EntityPolyline);
    CHECK(hasVertices(static_cast<const RS_Polyline&>(offset), {{0, -1}, {11, -1}, {11, 10}}));
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A point on the entity takes its side from the second click", "[modification][offset]") {
    const auto fromPoints = [](RS_Entity& source, const RS_Vector& reference, const RS_Vector& fallback,
                               const double distance, BatchGuard& guard) {
        RS_OffsetData data = towards(reference, distance);
        data.sideFallback = fallback;
        const LC_OffsetBatchOutcome outcome =
            RS_Modification::offsetWithOutcome(data, {&source}, false, LC_OffsetBatchLimits{}, guard.ctx);
        REQUIRE(outcome.sources.size() == 1);
        CHECK(outcome.sources.front().succeeded());
        return &onlyAdded(guard);
    };
    SECTION("a line") {
        RS_Line line{nullptr, RS_LineData{{0.0, 0.0}, {10.0, 0.0}}};
        BatchGuard guard;
        const RS_Entity* parallel = fromPoints(line, {5.0, 0.0}, {5.0, -3.0}, 3.0, guard);
        CHECK(parallel->getStartpoint().y == Catch::Approx(-3.0));
        CHECK(parallel->getEndpoint().y == Catch::Approx(-3.0));
    }
    SECTION("a circle") {
        RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
        BatchGuard guard;
        const RS_Entity* offset = fromPoints(circle, {5.0, 0.0}, {8.0, 0.0}, 3.0, guard);
        CHECK(offset->getRadius() == Catch::Approx(8.0));
    }
    SECTION("an arc") {
        RS_Arc arc{nullptr, RS_ArcData{RS_Vector{0.0, 0.0}, 5.0, 0.0, M_PI_2, false}};
        const double onIt = 5.0 * std::cos(M_PI_4);
        BatchGuard guard;
        const RS_Entity* offset = fromPoints(arc, {onIt, onIt}, {1.0, 1.0}, 1.0, guard);
        CHECK(offset->getRadius() == Catch::Approx(4.0));
    }
    SECTION("a polyline") {
        const auto source = rectangle();
        struct Row {
            RS_Vector fallback;
            std::vector<RS_Vector> expected;
        };
        for (const Row& row : {Row{{5, 1}, {{1, 1}, {9, 1}, {9, 3}, {1, 3}}},
                               Row{{5, -1}, {{-1, -1}, {11, -1}, {11, 5}, {-1, 5}}},
                               Row{{9.5, 2}, {{1, 1}, {9, 1}, {9, 3}, {1, 3}}}}) { // nearer another segment
            INFO("fallback " << row.fallback.x << ", " << row.fallback.y);
            BatchGuard guard;
            const RS_Entity* offset = fromPoints(*source, {5.0, 0.0}, row.fallback, 1.0, guard);
            REQUIRE(offset->rtti() == RS2::EntityPolyline);
            CHECK(hasVertices(*static_cast<const RS_Polyline*>(offset), row.expected));
        }
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A polyline pick between equally near, same-direction segments needs a second point",
          "[modification][offset][join]") {
    const auto spiral = polylineThrough({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 2}, {8, 2}}, false);
    auto data = towards({5, 1}, .25);
    BatchGuard refused;
    const auto ambiguous = RS_Modification::offsetWithOutcome(data, {spiral.get()}, false, {}, refused.ctx);
    REQUIRE(ambiguous.sources.size() == 1);
    CHECK(ambiguous.sources.front().engineStatus == LC_CurveOffsetStatus::AmbiguousSide);
    CHECK(refused.ctx.entitiesToAdd.empty());
    CHECK(refused.ctx.entitiesToDelete.empty());

    data.sideFallback = {5, -1};
    BatchGuard recovered;
    const auto chosen = RS_Modification::offsetWithOutcome(data, {spiral.get()}, false, {}, recovered.ctx);
    REQUIRE(chosen.sources.front().complete());
    CHECK(chosen.sources.front().resolvedSide == LC_CurveOffsetSide::Right);
    CHECK(onlyAdded(recovered).getStartpoint().distanceTo({0, -.25}) < 1e-7);
}

TEST_CASE("A point on a line with no second click gives no side", "[modification][offset]") {
    RS_Line line{nullptr, RS_LineData{{0.0, 0.0}, {10.0, 0.0}}};
    for (const RS_Vector& onIt : {RS_Vector{5.0, 0.0}, RS_Vector{15.0, 0.0}}) { // its line, beyond its end too
        BatchGuard guard;
        const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
            towards(onIt, 3.0), {&line}, false, LC_OffsetBatchLimits{}, guard.ctx);
        CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(outcome.sources.front().engineStatus == LC_CurveOffsetStatus::AmbiguousSide);
        CHECK(outcome.sources.front().detail == LC_OffsetFailureDetail::AmbiguousSide);
        CHECK(guard.ctx.entitiesToAdd.isEmpty());
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A circle inside the vanish band vanishes", "[modification][offset]") {
    // radius 5: its band is 1.25e-6 of its box's diagonal, 1.77e-5; a circle
    // drawn as two bulges vanishes within the same band
    RS_Circle circle{nullptr, RS_CircleData{RS_Vector{0.0, 0.0}, 5.0}};
    for (const double left : {1e-9, 5e-6}) {
        INFO("radius left " << left);
        BatchGuard guard;
        const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
            inwardOffset(5.0 - left), {&circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
        CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::Vanished);
        CHECK(guard.ctx.entitiesToAdd.isEmpty());
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome = RS_Modification::offsetWithOutcome(
        inwardOffset(5.0 - 1e-4), {&circle}, false, LC_OffsetBatchLimits{}, guard.ctx);
    CHECK(outcome.sources.front().succeeded());
    CHECK(onlyAdded(guard).getRadius() == Catch::Approx(1e-4).epsilon(1e-6));
}

// ---------------------------------------------------------------------------
// Ellipses, offset by the curve-offset engine
// ---------------------------------------------------------------------------
namespace {
/** Points along every entity @p guard holds, as closed polygons. */
std::vector<std::vector<RS_Vector>> polygonsOf(const BatchGuard& guard, const int samples = 800) {
    std::vector<std::vector<RS_Vector>> polygons;
    for (const RS_Entity* e : guard.ctx.entitiesToAdd) {
        const auto* spline = dynamic_cast<const RS_Spline*>(e);
        REQUIRE(spline != nullptr);
        double t0 = 0.0;
        double t1 = 0.0;
        REQUIRE(spline->getParameterDomain(t0, t1));
        std::vector<RS_Vector> points;
        for (int k = 0; k < samples; ++k) {
            LC_CurveJet jet;
            REQUIRE(spline->tryEvaluateJet(t0 + (t1 - t0) * k / samples, LC_CurveEvaluationSide::Interior, jet));
            points.push_back(jet.point);
        }
        polygons.push_back(std::move(points));
    }
    return polygons;
}

double polygonArea(const std::vector<RS_Vector>& p) {
    double area = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const RS_Vector& a = p[i];
        const RS_Vector& b = p[(i + 1) % p.size()];
        area += 0.5 * (a.x * b.y - b.x * a.y);
    }
    return area;
}

bool polygonsCross(const std::vector<RS_Vector>& p, const std::vector<RS_Vector>& q) {
    for (std::size_t i = 0; i < p.size(); ++i) {
        LC_OffsetSegment s;
        s.a = p[i];
        s.b = p[(i + 1) % p.size()];
        for (std::size_t j = 0; j < q.size(); ++j) {
            LC_OffsetSegment t;
            t.a = q[j];
            t.b = q[(j + 1) % q.size()];
            if (segmentsIntersect(s, t, 0.0)) {
                return true;
            }
        }
    }
    return false;
}

/** The least distance from @p p to a closed polygon. */
double nearestOnPolygon(const std::vector<RS_Vector>& polygon, const RS_Vector& p) {
    double least = RS_MAXDOUBLE;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        LC_OffsetSegment side;
        side.a = polygon[i];
        side.b = polygon[(i + 1) % polygon.size()];
        least = std::min(least, pointSegmentDistance(p, side));
    }
    return least;
}
} // namespace

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("An ellipse series keeps every copy, and the copies nest", "[modification][offset][curve-offset][ellipse]") {
    // a = 5, b = 2 inwards by 0.3, three times: the sampler refused from
    // 0.99 b^2/a = 0.79 on, and a refusal discarded the whole series
    RS_Ellipse ellipse{nullptr, RS_EllipseData{RS_Vector{0.0, 0.0}, RS_Vector{5.0, 0.0}, 0.4, 0.0, 0.0, false}};
    RS_OffsetData data = towards(RS_Vector{0.0, 0.0}, 0.3);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {&ellipse}, false, LC_OffsetBatchLimits{}, guard.ctx);
    REQUIRE(outcome.sources.front().succeeded());
    CHECK(outcome.sources.front().complete());
    REQUIRE(guard.ctx.entitiesToAdd.size() == 3);
    const std::vector<std::vector<RS_Vector>> copies = polygonsOf(guard);
    // the third, past b^2/a, has corners where its swallowtails were cut
    const double x = std::sqrt(21.0) * std::sqrt(1.0 - 0.81 / 4.0); // 4.0924
    CHECK(nearestOnPolygon(copies[2], {x, 0.0}) < 1e-2);
    CHECK(nearestOnPolygon(copies[2], {-x, 0.0}) < 1e-2);
    // P18: no copy crosses another, and each shrinks the area
    for (std::size_t i = 0; i < copies.size(); ++i) {
        for (std::size_t j = i + 1; j < copies.size(); ++j) {
            INFO("copies " << i << " and " << j);
            CHECK_FALSE(polygonsCross(copies[i], copies[j]));
        }
    }
    const double source = M_PI * 5.0 * 2.0;
    CHECK(std::abs(polygonArea(copies[0])) < source);
    CHECK(std::abs(polygonArea(copies[1])) < std::abs(polygonArea(copies[0])));
    CHECK(std::abs(polygonArea(copies[2])) < std::abs(polygonArea(copies[1])));
    CHECK(guard.ctx.entitiesToDelete.size() == 1); // every copy made, originals not kept
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("An ellipse series stops where nothing is left", "[modification][offset][curve-offset][ellipse]") {
    // a = 10, b = 5 inwards by 2, three times: nothing is left from b = 5 on
    RS_Ellipse ellipse{nullptr, RS_EllipseData{RS_Vector{0.0, 0.0}, RS_Vector{10.0, 0.0}, 0.5, 0.0, 0.0, false}};
    RS_OffsetData data = towards(RS_Vector{0.0, 0.0}, 2.0);
    data.multipleCopies = true;
    data.number = 3;
    BatchGuard guard;
    const LC_OffsetBatchOutcome outcome =
        RS_Modification::offsetWithOutcome(data, {&ellipse}, false, LC_OffsetBatchLimits{}, guard.ctx);
    const LC_OffsetSourceOutcome& result = outcome.sources.front();
    CHECK(result.succeeded());
    CHECK(result.copiesMade == 2);
    CHECK(result.stoppedBy == LC_OffsetSourceStatus::Vanished);
    CHECK(guard.ctx.entitiesToAdd.size() == 2);
    CHECK(guard.ctx.entitiesToDelete.isEmpty()); // short of a copy: the source stays
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A point on an ellipse takes its side from the second click", "[modification][offset][curve-offset][ellipse]") {
    RS_Ellipse ellipse{nullptr, RS_EllipseData{RS_Vector{0.0, 0.0}, RS_Vector{10.0, 0.0}, 0.5, 0.0, 0.0, false}};
    const auto offsetFrom = [&ellipse](const RS_Vector& reference, const RS_Vector& fallback, BatchGuard& guard) {
        RS_OffsetData data = towards(reference, 1.0);
        data.sideFallback = fallback;
        const LC_OffsetBatchOutcome outcome =
            RS_Modification::offsetWithOutcome(data, {&ellipse}, false, LC_OffsetBatchLimits{}, guard.ctx);
        REQUIRE(outcome.sources.front().succeeded());
        return polygonsOf(guard);
    };
    SECTION("on it, at its vertex: the second click decides") {
        BatchGuard out;
        CHECK(nearestOnPolygon(offsetFrom({10.0, 0.0}, {12.0, 0.0}, out).front(), {11.0, 0.0}) < 1e-2);
        BatchGuard in;
        CHECK(nearestOnPolygon(offsetFrom({10.0, 0.0}, {8.0, 0.0}, in).front(), {9.0, 0.0}) < 1e-2);
    }
    SECTION("0.02 off it: its own side, however the second click lies") {
        // drawn exactly, an ellipse has no drawing tolerance to be within
        BatchGuard guard;
        CHECK(nearestOnPolygon(offsetFrom({10.02, 0.0}, {8.0, 0.0}, guard).front(), {11.0, 0.0}) < 1e-2);
    }
}

// NOLINTNEXTLINE(readability-identifier-naming)
TEST_CASE("A polyline with an elliptic segment is refused", "[modification][offset]") {
    // as a non-uniform scale leaves one: a line, the lower half of an ellipse
    // about (15, 0), 5 by 2.5, and a line
    auto polyline = std::make_unique<RS_Polyline>(nullptr);
    polyline->addVertex(RS_Vector{0, 0});
    polyline->addVertex(RS_Vector{10, 0});
    polyline->RS_EntityContainer::addEntity(new RS_Ellipse(
        polyline.get(), RS_EllipseData{RS_Vector{15, 0}, RS_Vector{5, 0}, 0.5, M_PI, 2.0 * M_PI, false}));
    polyline->setEndpoint(RS_Vector{20, 0});
    polyline->addVertex(RS_Vector{30, 0});
    REQUIRE(polyline->count() == 3);
    auto data = towards({15.0, -6.0}, 1.);
    data.mode = GENERATE(LC_OffsetMode::Curve, LC_OffsetMode::Area);
    BatchGuard guard;
    const auto outcome = RS_Modification::offsetWithOutcome(data, {polyline.get()}, false, {}, guard.ctx);
    REQUIRE(outcome.sources.size() == 1);
    CHECK(outcome.sources.front().status == LC_OffsetSourceStatus::OffsetFailed);
    CHECK(outcome.sources.front().detail == LC_OffsetFailureDetail::EllipticSegments);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

namespace {
RS_OffsetData areaTowards(const RS_Vector& point, double distance) {
    auto data = towards(point, distance);
    data.mode = LC_OffsetMode::Area;
    return data;
}

int windingAt(const std::vector<RS_Vector>& polygon, const RS_Vector& p) {
    double turn = 0.;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const auto u = polygon[i] - p;
        const auto v = polygon[(i + 1) % polygon.size()] - p;
        turn += std::atan2(u.x * v.y - u.y * v.x, RS_Vector::dotP(u, v));
    }
    return static_cast<int>(std::lround(turn / (2 * M_PI)));
}
} // namespace

TEST_CASE("Area uses a boundary fallback and removes only the source of the two lobes",
          "[modification][offset][area]") {
    const auto source = dumbbell();
    const auto open = polylineThrough({{0, 0}, {2, 0}, {2, 2}}, false);
    RS_Ellipse ellipse{nullptr, RS_EllipseData{{0, 0}, {5, 0}, .4, 0, M_PI, false}};
    auto data = areaTowards({2, 0}, .6);
    data.sideFallback = {1, 2};
    BatchGuard guard;
    const auto outcome = RS_Modification::offsetWithOutcome(
        data, {open.get(), source.get(), &ellipse}, false, {}, guard.ctx);
    REQUIRE(outcome.sources.size() == 3);
    for (const auto index : {0, 2}) {
        CHECK(outcome.sources[index].detail == LC_OffsetFailureDetail::RequiresClosedOutline);
        CHECK_FALSE(outcome.sources[index].sourceRemoved);
    }
    const auto& row = outcomeFor(outcome, source.get());
    REQUIRE(row.complete());
    CHECK(row.resolvedSide == LC_CurveOffsetSide::Left);
    CHECK(row.copyOutputCounts == std::vector<std::size_t>{2});
    CHECK(row.sourceRemoved);
    CHECK(guard.ctx.entitiesToDelete == QList<RS_Entity*>{source.get()});
    REQUIRE(guard.ctx.entitiesToAdd.size() == 2);
    for (const auto* root : guard.ctx.entitiesToAdd) {
        REQUIRE(root->rtti() == RS2::EntitySpline);
        CHECK(root->getStartpoint().distanceTo(root->getEndpoint()) < 1e-8);
    }
    const auto lobes = polygonsOf(guard, 96);
    CHECK_FALSE(polygonsCross(lobes[0], lobes[1]));
    int left = 0, right = 0;
    for (const auto& lobe : lobes) {
        const int a = windingAt(lobe, {2, 2}), b = windingAt(lobe, {10, 2});
        CHECK(a + b == 1);
        CHECK(windingAt(lobe, {6, 2}) == 0);
        left += a;
        right += b;
    }
    CHECK(left == 1);
    CHECK(right == 1);
}

TEST_CASE("Area counts whole copies and rolls back the source on output exhaustion",
          "[modification][offset][area][limits]") {
    const auto source = dumbbell();
    BatchGuard guard;
    const auto series = [&](double step, LC_OffsetBatchLimits limits = {}) {
        auto data = areaTowards({1, 2}, step);
        data.multipleCopies = true;
        data.number = 2;
        const auto outcome = RS_Modification::offsetWithOutcome(data, {source.get()}, false, limits, guard.ctx);
        const auto& row = outcomeFor(outcome, source.get());
        CHECK(row.copiesRequested == 2);
        CHECK(row.cacheEngineRuns == 2);
        return row;
    };
    SECTION("the second copy cannot fit in one remaining root") {
        LC_OffsetBatchLimits limits;
        limits.perSource.maxOutputEntities = 2;
        const auto row = series(.3, limits);
        CHECK(row.status == LC_OffsetSourceStatus::LimitExceeded);
        CHECK(row.copiesMade == 0);
        CHECK(row.copyOutputCounts.empty());
        CHECK(row.usage.outputEntities == 0);
        CHECK(row.attemptedOutputUsage.outputEntities >= 1);
        CHECK(guard.ctx.entitiesToAdd.isEmpty());
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
    SECTION("a singular second copy leaves the first and its source") {
        const auto row = series(.25);
        CHECK(row.succeeded());
        CHECK(row.stoppedBy == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(row.engineStatus == LC_CurveOffsetStatus::AmbiguousTopology);
        CHECK(row.copyOutputCounts == std::vector<std::size_t>{1});
        CHECK(guard.ctx.entitiesToAdd.size() == 1);
        CHECK(guard.ctx.entitiesToDelete.isEmpty());
    }
    SECTION("one cycle followed by two") {
        const auto row = series(.3);
        CHECK(row.complete());
        CHECK(row.copiesMade == 2);
        CHECK(row.copyOutputCounts == std::vector<std::size_t>{1, 2});
        CHECK(guard.ctx.entitiesToAdd.size() == 3);
        CHECK(guard.ctx.entitiesToDelete == QList<RS_Entity*>{source.get()});
    }
}

TEST_CASE("Area keeps sources that disappear or fail admission, picking or topology checks",
          "[modification][offset][area]") {
    auto source = rectangle();
    auto data = areaTowards({1, 2}, .6);
    auto status = LC_OffsetSourceStatus::OffsetFailed;
    auto engine = LC_CurveOffsetStatus::InvalidSource;
    SECTION("deleted child") { source->entityAt(1)->setFlag(RS2::FlagDeleted); }
    SECTION("invalid arc data before orienting a reversed child") {
        source = std::make_unique<RS_Polyline>();
        source->addVertex({0, 0}, .5);
        source->addVertex({4, 0});
        source->addVertex({4, 4});
        source->addVertex({0, 4});
        source->setClosed(true);
        source->endPolyline();
        auto* arc = dynamic_cast<RS_Arc*>(source->firstEntity());
        REQUIRE(arc);
        arc->revertDirection();
        arc->getData().angularLength = std::numeric_limits<double>::infinity();
    }
    SECTION("repeated vertex") { source = polylineThrough({{0, 0}, {5, 0}, {5, 3}, {5, 0}, {0, 3}}, true); }
    SECTION("gap") { static_cast<RS_Line*>(source->entityAt(1))->setStartpoint({9, 0}); }
    SECTION("nonplanar") { static_cast<RS_Line*>(source->entityAt(1))->setStartpoint({10, 0, 1}); }
    SECTION("projected child") {
        source->entityAt(1)->revertDirection();
        source->entityAt(1)->setDrwExtData({std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS")});
    }
    SECTION("invalid fill rule") {
        data.fillRule = static_cast<LC_CurveFillRule>(99);
        engine = LC_CurveOffsetStatus::InvalidRequest;
    }
    SECTION("boundary pick without a fallback") { data.coord = {2, 0}; engine = LC_CurveOffsetStatus::AmbiguousSide; }
    SECTION("the eroding disk cannot fit") {
        source = dumbbell();
        data.distance = 2.1;
        status = LC_OffsetSourceStatus::Vanished;
        engine = LC_CurveOffsetStatus::Ok;
    }
    SECTION("the neck pinches exactly") {
        source = dumbbell();
        data.distance = .5;
        engine = LC_CurveOffsetStatus::AmbiguousTopology;
    }
    SECTION("the convex offset is singular") {
        std::vector<RS_Vector> vertices;
        for (int i = 0; i < 256; ++i) {
            const double a = 2 * M_PI * i / 256;
            vertices.emplace_back(10 * std::cos(a), 10 * std::sin(a));
        }
        source = polylineThrough(vertices, true);
        data = areaTowards({0, 0}, 10.1);
        engine = LC_CurveOffsetStatus::SingularOffset;
    }
    BatchGuard guard;
    const auto outcome = RS_Modification::offsetWithOutcome(data, {source.get()}, false, {}, guard.ctx);
    const auto& row = outcomeFor(outcome, source.get());
    CHECK(row.status == status);
    CHECK(row.engineStatus == engine);
    if (engine == LC_CurveOffsetStatus::InvalidSource) CHECK(row.cacheEngineRuns == 0);
    CHECK(guard.ctx.entitiesToAdd.isEmpty());
    CHECK(guard.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("Area resolves the star by winding without adopting or caching the result",
          "[modification][offset][area]") {
    std::vector<RS_Vector> vertices;
    for (int i : {0, 2, 4, 1, 3}) {
        const double a = -M_PI_2 + 2 * M_PI * i / 5;
        vertices.emplace_back(10 * std::cos(a), 10 * std::sin(a));
    }
    const auto star = polylineThrough(vertices, true);
    if (GENERATE(false, true)) star->entityAt(1)->revertDirection();
    const auto original = star->entityAt(1)->getStartpoint();
    LC_OffsetPreviewCache cache;
    for (const auto rule : {LC_CurveFillRule::NonZero, LC_CurveFillRule::EvenOdd}) {
        auto data = areaTowards({0, 0}, .2);
        data.fillRule = rule;
        data.asOffsetCurve = true;
        BatchGuard guard;
        const auto outcome = RS_Modification::offsetWithOutcome(data, {star.get()}, false, {}, guard.ctx, &cache);
        const auto& row = outcomeFor(outcome, star.get());
        const bool hole = rule == LC_CurveFillRule::EvenOdd;
        REQUIRE(row.complete());
        CHECK(row.resolvedSide == (hole ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left));
        CHECK(row.adoptionAttempts == 0);
        CHECK(row.copiesKeptPlain == 0);
        const auto snapshot = cache.snapshot(star.get());
        REQUIRE(snapshot);
        CHECK(snapshot->revision == 0);
        CHECK(star->entityAt(1)->getStartpoint() == original);
        REQUIRE(guard.ctx.entitiesToAdd.size() == (hole ? 2 : 1));
        int positive = 0, negative = 0;
        for (const auto& polygon : polygonsOf(guard, 96)) {
            const int turn = windingAt(polygon, {0, 0});
            positive += turn == 1;
            negative += turn == -1;
        }
        CHECK(positive == 1);
        CHECK(negative == int(hole));
    }
}

TEST_CASE("Area circles remain exact and stop at collapse", "[modification][offset][area][circle]") {
    const RS_Vector center{5, -2};
    RS_Circle circle{nullptr, RS_CircleData{center, 2}};
    auto data = areaTowards(center, 1);
    data.asOffsetCurve = true;
    LC_OffsetSourceStatus status = LC_OffsetSourceStatus::Succeeded;
    double radius = 1;
    SECTION("shrink") {}
    SECTION("grow from a boundary reference") { data.coord = {7, -2}; data.sideFallback = {8, -2}; radius = 3; }
    SECTION("collapse") { data.distance = GENERATE(2., 3.); status = LC_OffsetSourceStatus::Vanished; }
    SECTION("a series stops before the zero-radius copy") { data.multipleCopies = true; data.number = 3; }
    BatchGuard batch;
    const auto outcome = RS_Modification::offsetWithOutcome(data, {&circle}, false, {}, batch.ctx);
    const auto& row = outcomeFor(outcome, &circle);
    REQUIRE(row.status == status);
    CHECK(row.adoptionAttempts == 0);
    CHECK(row.sourceRemoved == row.complete());
    CHECK(circle.getRadius() == 2);
    if (!row.succeeded()) {
        CHECK(batch.ctx.entitiesToAdd.isEmpty());
        CHECK(batch.ctx.entitiesToDelete.isEmpty());
        return;
    }
    CHECK(row.copiesMade == 1);
    CHECK(row.copyOutputCounts == std::vector<std::size_t>{1});
    if (data.multipleCopies) {
        CHECK(row.stoppedBy == LC_OffsetSourceStatus::Vanished);
        CHECK(batch.ctx.entitiesToDelete.isEmpty());
    }
    REQUIRE(batch.ctx.entitiesToAdd.size() == 1);
    const auto* result = dynamic_cast<const RS_Circle*>(batch.ctx.entitiesToAdd.front());
    REQUIRE(result);
    CHECK(result->getCenter() == center);
    CHECK(result->getRadius() == radius);
}

TEST_CASE("Area refuses a wrapped spline whose knot intervals leave a gap at the seam",
          "[modification][offset][area][closed]") {
    std::unique_ptr<RS_Spline> spline{ring()};
    auto& knots = spline->getData().knotslist;
    knots[2] = .5 * (knots[2] + knots[3]);
    double start, end;
    LC_CurveJet first, last;
    REQUIRE(spline->isClosed());
    REQUIRE(spline->getParameterDomain(start, end));
    REQUIRE(spline->tryEvaluateJet(start, LC_CurveEvaluationSide::Right, first));
    REQUIRE(spline->tryEvaluateJet(end, LC_CurveEvaluationSide::Left, last));
    REQUIRE(first.point.distanceTo(last.point) > 1.);
    BatchGuard batch;
    const auto result = RS_Modification::offsetWithOutcome(areaTowards({0, 0}, .5), {spline.get()}, false,
                                                            {}, batch.ctx);
    CHECK(outcomeFor(result, spline.get()).engineStatus == LC_CurveOffsetStatus::InvalidSource);
    CHECK(batch.ctx.entitiesToAdd.empty());
    CHECK(batch.ctx.entitiesToDelete.empty());
}

TEST_CASE("Area requires a continuous outline across an interior full knot",
          "[modification][offset][area][closed]") {
    const double gap = GENERATE(0., 1e-12, 1.);
    CAPTURE(gap);
    RS_SplineData net{1, true};
    net.controlPoints = {{0, 0}, {4, 0}, {4, 4}, {4 - gap, 4}, {0, 4}, {0, 0}};
    net.weights.assign(net.controlPoints.size(), 1.);
    net.knotslist = {-1, 0, 1, 2, 2, 3, 4, 5};
    RS_Spline spline{nullptr, net};
    REQUIRE(spline.validate());
    auto options = LC_CurveOffset::makeDirectOptions(spline, .25);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto request = LC_CurveOffset::makeDirectionRequest({2, 2}, .25);
    const auto pick = LC_CurveOffset::resolveRegionSide(spline, request, options);
    CHECK(pick.status == (gap ? LC_CurveOffsetStatus::InvalidSource : LC_CurveOffsetStatus::Ok));
    BatchGuard batch;
    const auto result = RS_Modification::offsetWithOutcome(areaTowards({2, 2}, .25), {&spline}, false, {}, batch.ctx);
    const auto& row = outcomeFor(result, &spline);
    if (gap) {
        CHECK(row.engineStatus == LC_CurveOffsetStatus::InvalidSource);
        CHECK(batch.ctx.entitiesToAdd.empty());
        CHECK(batch.ctx.entitiesToDelete.empty());
    } else {
        CHECK(row.complete());
    }
}

TEST_CASE("Area picks are independent of a stationary spline seam", "[modification][offset][area][closed]") {
    const bool atSeam = GENERATE(false, true);
    RS_SplineData net{2, true};
    net.controlPoints = {{0, 0}, {0, 0}, {4, 0}, {4, 4}, {0, 4}};
    auto& p = net.controlPoints;
    if (!atSeam) std::rotate(p.begin(), p.begin() + 2, p.end());
    p.push_back(p[0]);
    p.push_back(p[1]);
    net.weights.assign(p.size(), 1.);
    net.knotslist = {-2, -1, 0, 1, 2, 3, 4, 5, 6, 7};
    RS_Spline spline{nullptr, net};
    REQUIRE(spline.validate());
    auto options = LC_CurveOffset::makeDirectOptions(spline, .25);
    options.mode = LC_CurveOffsetMode::RegionBoundary;
    const auto request = LC_CurveOffset::makeDirectionRequest({2, 2}, .25);
    const auto pick = LC_CurveOffset::resolveRegionSide(spline, request, options);
    CAPTURE(atSeam);
    CHECK(pick.status == LC_CurveOffsetStatus::Ok);
    CHECK(pick.side == LC_CurveOffsetSide::Left);
    BatchGuard batch;
    const auto result = RS_Modification::offsetWithOutcome(areaTowards({2, 2}, .25), {&spline}, false, {}, batch.ctx);
    CHECK(outcomeFor(result, &spline).complete());
}

TEST_CASE("Area follows the filled side of closed curves in either orientation",
          "[modification][offset][area][closed]") {
    const bool reversed = GENERATE(false, true);
    LC_OffsetBatchLimits limits;
    limits.perSource.maxOutputEntities = 1;
    RS_Ellipse ellipse{nullptr, RS_EllipseData{{0, 0}, {10, 0}, .5, 0, 0, reversed}};
    std::unique_ptr<RS_Spline> spline{ring()};
    auto& net = spline->getData();
    net.weights.assign(net.controlPoints.size(), 1.);
    net.weights[0] = net.weights[net.controlPoints.size() - net.degree] = 1.25;
    LC_SplinePointsData fit{true, false};
    fit.splinePoints = {{-4, 0}, {0, 3}, {4, 0}, {0, -3}};
    LC_SplinePoints points{nullptr, fit};
    if (reversed) {
        spline->revertDirection();
        points.revertDirection();
    }
    double first, last;
    REQUIRE(spline->getParameterDomain(first, last));
    LC_CurveJet seam, fitSeam;
    REQUIRE(spline->tryEvaluateJet(first, LC_CurveEvaluationSide::Right, seam));
    REQUIRE(points.tryEvaluateJet(0, LC_CurveEvaluationSide::Right, fitSeam));
    const auto check = [&](RS_Entity* source, const RS_Vector& boundary) {
        for (bool grow : {false, true}) {
            CAPTURE(source->rtti(), reversed, grow);
            auto data = areaTowards(grow ? boundary : RS_Vector{0, 0}, .25);
            if (grow) data.sideFallback = {20, 20};
            data.asOffsetCurve = true;
            BatchGuard batch;
            const auto outcome = RS_Modification::offsetWithOutcome(data, {source}, false, limits, batch.ctx);
            const auto& row = outcomeFor(outcome, source);
            CAPTURE(row.engineStatus);
            REQUIRE(row.complete());
            CHECK(row.resolvedSide == (grow ? LC_CurveOffsetSide::Right : LC_CurveOffsetSide::Left));
            CHECK(row.adoptionAttempts == 0);
            REQUIRE(batch.ctx.entitiesToAdd.size() == 1);
            const auto* result = batch.ctx.entitiesToAdd.front();
            REQUIRE(result->rtti() == RS2::EntitySpline);
            CHECK(result->getStartpoint().distanceTo(result->getEndpoint()) < 1e-8);
            const auto polygon = polygonsOf(batch, 96).front();
            CHECK(windingAt(polygon, {0, 0}) == 1);
            CHECK(windingAt(polygon, boundary) == int(grow));
        }
    };
    check(&ellipse, {10, 0});
    check(spline.get(), seam.point);
    check(&points, fitSeam.point);
    RS_Circle circle{nullptr, RS_CircleData{{0, 0}, 2}};
    auto data = areaTowards({0, 0}, .25);
    data.multipleCopies = true;
    data.number = 2;
    BatchGuard batch;
    const auto outcome = RS_Modification::offsetWithOutcome(data, {&ellipse, spline.get(), &points, &circle},
                                                             false, limits, batch.ctx);
    REQUIRE(outcome.sources.size() == 4);
    for (const auto& row : outcome.sources) {
        CHECK(row.status == LC_OffsetSourceStatus::LimitExceeded);
        CHECK(row.usage.outputEntities == 0);
    }
    CHECK(batch.ctx.entitiesToAdd.isEmpty());
    CHECK(batch.ctx.entitiesToDelete.isEmpty());
}

TEST_CASE("Area rejects open curves and existing editable offsets", "[modification][offset][area][open]") {
    RS_Arc arc{nullptr, RS_ArcData{{0, 0}, 5, 0, M_PI, false}};
    LC_Parabola parabola{nullptr, LC_ParabolaData{std::array<RS_Vector, 3>{{{-1, 0}, {0, 1}, {1, 0}}}}};
    LC_Hyperbola hyperbola{nullptr, LC_HyperbolaData{{0, 0}, {3, 0}, .5, -.5, .5}};
    std::unique_ptr<RS_Spline> spline{sCurve()};
    spline->getData().controlPoints.back() = {0, 1e-10};
    LC_SplinePointsData fit{false, false};
    fit.splinePoints = {{0, 0}, {2, 0}, {1, 2}, {0, 1e-10}};
    LC_SplinePoints points{nullptr, fit};
    RS_Ellipse basis{nullptr, RS_EllipseData{{0, 0}, {5, 0}, .8, 0, 0, false}};
    auto native = LC_OffsetCurve::create(basis, .25, false);
    REQUIRE(native);
    BatchGuard batch;
    auto data = areaTowards({0, 0}, .25);
    data.asOffsetCurve = true;
    const auto outcome = RS_Modification::offsetWithOutcome(
        data, {&arc, &parabola, &hyperbola, spline.get(), &points, native.entity.get()}, false, {}, batch.ctx);
    REQUIRE(outcome.sources.size() == 6);
    for (const auto& row : outcome.sources) {
        CAPTURE(row.source->rtti());
        CHECK(row.status == LC_OffsetSourceStatus::OffsetFailed);
        CHECK(row.cacheEngineRuns == 0);
        CHECK(row.rebaseEngineRuns == 0);
    }
    CHECK(batch.ctx.entitiesToAdd.isEmpty());
    CHECK(batch.ctx.entitiesToDelete.isEmpty());
}
