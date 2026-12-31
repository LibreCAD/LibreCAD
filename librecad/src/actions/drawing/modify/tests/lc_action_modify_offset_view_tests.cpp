/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */

#include <cmath>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPixmap>

#include "lc_cursoroverlayinfo.h"
#include "lc_curveoffsetinternal.h"
#include "lc_graphicviewport.h"
#include "lc_offsetactionprobe.h"
#include "lc_splinepoints.h"
#include "qg_graphicview.h"
#include "rs_ellipse.h"
#include "rs_polyline.h"
#include "rs_preview.h"
#include "rs_selection.h"
#include "rs_spline.h"

namespace {

// Route the actual press, drag and release through the view and its active action.
struct OffsetView {
    std::unique_ptr<Graphic> graphic;
    CapturingContext context;
    std::unique_ptr<QG_GraphicView> view;
    std::shared_ptr<OffsetProbe> action;

    OffsetView() {
        REQUIRE(lc::test::application());
        graphic = std::make_unique<Graphic>();
        graphic->initForNewDocument();
        view = std::make_unique<QG_GraphicView>(nullptr, graphic.get(), &context);
        view->resize(640, 480);
        view->initView();
        RS_SnapMode snap;
        snap.snapFree = true;
        view->setDefaultSnapMode(snap);
    }

    ~OffsetView() { view->beginClose(); }

    void selectForOffset(RS_Entity* source) {
        source->setLayer(graphic->getActiveLayer());
        graphic->addEntity(source);
        RS_Selection(graphic.get(), view->getViewPort()).selectSingle(source);
        action = std::make_shared<OffsetProbe>(&context);
    }

    RS_Ellipse* startEllipse(const RS_EllipseData& data) {
        auto* source = new RS_Ellipse(graphic.get(), data);
        selectForOffset(source);
        action->setDistanceFixed(false);
        action->setKeepOriginals(true);
        action->setEditableOffsetCurve(false);
        REQUIRE(view->setCurrentAction(action));
        return source;
    }

    void sendMouse(QEvent::Type type, const RS_Vector& world, Qt::MouseButton button, Qt::MouseButtons buttons) {
        double x = 0., y = 0.;
        view->getViewPort()->toUI(world, x, y);
        const QPoint position(qRound(x), qRound(y));
        QMouseEvent event(type, QPointF(position), QPointF(view->mapToGlobal(position)), button, buttons,
                          Qt::NoModifier);
        QApplication::sendEvent(view.get(), &event);
    }

    void beginDrag(const RS_Vector& reference, const RS_Vector& side) {
        sendMouse(QEvent::MouseButtonPress, reference, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, reference, Qt::LeftButton, Qt::NoButton);
        CHECK(view->getCurrentAction() == action.get());
        REQUIRE(action->getStatus() == OffsetProbe::SetPosition);
        sendMouse(QEvent::MouseButtonPress, side, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseMove, side, Qt::NoButton, Qt::LeftButton);
        REQUIRE(action->isPreparing());
        observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    }
};

} // namespace

TEST_CASE_METHOD(OffsetView, "Offset preview Escape cancels a held-drag through the view event pipeline",
          "[lc-offsetcurve][creation-worker][cancel][event-pipeline][gui]") {
    auto* source = startEllipse({{0, 0}, {1, 0}, 1, 0, .1, false});
    REQUIRE(view->getCurrentAction() == action.get());
    REQUIRE(action->m_selectionComplete);
    const RS_Vector side{3.0, 2.0};
    beginDrag({3.0, 0.0}, side);
    REQUIRE(action->isPreparing());

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(view.get(), &escape);
    CHECK(escape.isAccepted());
    CHECK(action->isFinished());
    CHECK(view->getCurrentAction() != action.get());
    observeCreation([&] { return !LC_OffsetCreationActionTestAccess::busy(*action); });

    sendMouse(QEvent::MouseButtonRelease, side, Qt::LeftButton, Qt::NoButton);
    QCoreApplication::processEvents();
    CHECK(graphic->count() == 1);
    CHECK_FALSE(source->isDeleted());
    CHECK(view->getCurrentAction() != action.get());
}

TEST_CASE_METHOD(OffsetView, "Offset preview through the view matches the released worker commit",
          "[lc-offsetcurve][creation-worker][preview-parity][event-pipeline][gui]") {
    auto* source = startEllipse({{0, 0}, {2, 0}, .5, 0, M_PI_2, false});
    struct Shape {
        RS2::EntityType type;
        std::vector<RS_Vector> points;
        std::vector<double> values;
    };
    const auto shapeOf = [](const RS_Entity& entity) {
        Shape shape{entity.rtti(), {entity.getStartpoint(), entity.getEndpoint(), entity.getMin(), entity.getMax()}, {}};
        if (entity.rtti() == RS2::EntityEllipse) {
            const auto& ellipse = static_cast<const RS_Ellipse&>(entity);
            const auto& data = ellipse.getData();
            shape.points.push_back(data.center);
            shape.points.push_back(data.majorP);
            shape.values = {data.ratio, data.angle1, data.angle2, data.reversed ? 1.0 : 0.0};
        }
        else if (entity.rtti() == RS2::EntitySpline) {
            const auto& data = static_cast<const RS_Spline&>(entity).getData();
            shape.points.insert(shape.points.end(), data.controlPoints.begin(), data.controlPoints.end());
            shape.points.insert(shape.points.end(), data.fitPoints.begin(), data.fitPoints.end());
            shape.values = {static_cast<double>(data.degree), static_cast<double>(data.type),
                            static_cast<double>(data.savedOpenType), data.m_closedFlag ? 1.0 : 0.0,
                            data.m_periodicFlag ? 1.0 : 0.0};
            shape.values.insert(shape.values.end(), data.knotslist.begin(), data.knotslist.end());
            shape.values.insert(shape.values.end(), data.weights.begin(), data.weights.end());
            shape.values.insert(shape.values.end(), data.savedOpenKnots.begin(), data.savedOpenKnots.end());
        }
        else if (entity.rtti() == RS2::EntityPolyline) {
            const auto& polyline = static_cast<const RS_Polyline&>(entity);
            shape.values.push_back(polyline.isClosed() ? 1.0 : 0.0);
            for (const RS_Entity* segment : polyline) {
                shape.values.push_back(static_cast<double>(segment->rtti()));
                shape.points.push_back(segment->getStartpoint());
                shape.points.push_back(segment->getEndpoint());
                if (segment->rtti() == RS2::EntityArc) {
                    shape.points.push_back(segment->getCenter());
                    shape.values.push_back(segment->getRadius());
                }
            }
        }
        return shape;
    };
    const auto capture = [&](const auto& entities, const RS_Entity* excluded) {
        std::vector<Shape> shapes;
        for (const RS_Entity* entity : entities) {
            if (entity != excluded && !entity->isDeleted()) shapes.push_back(shapeOf(*entity));
        }
        return shapes;
    };
    const auto samePoint = [](const RS_Vector& a, const RS_Vector& b) {
        return a.valid == b.valid && (!a.valid || a.distanceTo(b) <= 1e-9);
    };
    const auto sameShapes = [&](const std::vector<Shape>& a, const std::vector<Shape>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (a[i].type != b[i].type || a[i].points.size() != b[i].points.size() ||
                a[i].values.size() != b[i].values.size()) return false;
            for (std::size_t j = 0; j < a[i].points.size(); ++j) {
                if (!samePoint(a[i].points[j], b[i].points[j])) return false;
            }
            for (std::size_t j = 0; j < a[i].values.size(); ++j) {
                if (!std::isfinite(a[i].values[j]) || !std::isfinite(b[i].values[j]) ||
                    std::abs(a[i].values[j] - b[i].values[j]) > 1e-9) return false;
            }
        }
        return true;
    };

    const RS_Vector side{4.0, 1.0};
    beginDrag({4.0, 0.0}, side);
    lc::test::awaitCreation(*action);

    const std::vector<Shape> preview = capture(*action->m_preview, nullptr);
    REQUIRE_FALSE(preview.empty());
    const int undoCyclesBefore = graphic->countUndoCycles();

    sendMouse(QEvent::MouseButtonRelease, side, Qt::LeftButton, Qt::NoButton);
    REQUIRE(action->isPreparing());
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    lc::test::awaitCreation(*action);

    const std::vector<Shape> committed = capture(*graphic, source);
    CHECK(sameShapes(preview, committed));
    CHECK(graphic->countUndoCycles() == undoCyclesBefore + 1);
    CHECK_FALSE(source->isDeleted());
    REQUIRE(action->workerReport().sources.size() == 1);
    CHECK(action->workerReport().sources.front().cacheEngineRuns == 0);
    CHECK(action->workerReport().sources.front().reusedCacheCopies == preview.size());
}

TEST_CASE_METHOD(OffsetView, "Area hover paints the worker's closed cubic offset in the view",
                 "[curve-offset][action][preview][area][gui]") {
    const double weight = GENERATE(1., .875);
    const bool inward = GENERATE(true, false);
    CAPTURE(weight, inward);
    graphic->setGridOn(false);
    view->loadSettings(); // The renderer caches the grid setting.
    view->setAntialiasing(false);
    view->move(4000, 4000); // Keep the offscreen cursor away from the view.
    view->show();
    QCoreApplication::processEvents();
    auto* viewport = view->getViewPort();
    viewport->justSetOffsetAndFactor(320, 240, 20.);

    auto* source = new RS_Spline(graphic.get(), RS_SplineData{3, false});
    for (int i = 0; i < 8; ++i)
        source->addControlPoint({10. * std::cos(i * M_PI_4), 10. * std::sin(i * M_PI_4)});
    source->setClosed(true);
    source->setWeight(4, weight);
    selectForOffset(source);
    const auto original = RS_Spline::geometryFingerprint(source->getData());
    action->setDistanceFixed(true);
    action->setDistance(.25);
    action->setOffsetMode(LC_OffsetMode::Area);
    REQUIRE(view->setCurrentAction(action));

    // At the leftmost knot the basis weights are 1 : 4w : 1. The preview
    // is five logical pixels from the source, away from either mouse pick.
    const double left = -10. * (std::sqrt(2.) + 4. * weight) / (2. + 4. * weight);
    const double expected = left + (inward ? .25 : -.25);
    const auto sample = [&] {
        const QImage image = view->grab().toImage();
        const double scale = image.devicePixelRatio();
        return image.copy(qRound((viewport->toGuiX(expected) - 2) * scale),
                          qRound((viewport->toGuiY(0.) - 8) * scale), qRound(4 * scale), qRound(16 * scale));
    };
    view->redraw(RS2::RedrawAll, true);
    sendMouse(QEvent::MouseMove, {inward ? 1. : 12., 1.}, Qt::NoButton, Qt::NoButton);
    REQUIRE(action->isPreparing());
    // Keep the same cursor and drawing layers. The event loop below delivers the preview.
    const QImage before = sample();
    lc::test::awaitCreation(*action);
    CHECK(LC_OffsetCreationActionTestAccess::requests(*action) == 1);
    REQUIRE(action->m_preview->count() == 1);
    const auto* preview = action->m_preview->firstEntity();
    REQUIRE(preview->rtti() == RS2::EntitySpline);
    CHECK(std::abs(preview->getMin().x - expected) < 1e-7);
    // Area output is a clamped spline whose two endpoints must coincide.
    const auto start = preview->getStartpoint();
    const auto end = preview->getEndpoint();
    REQUIRE(start.valid);
    REQUIRE(end.valid);
    CHECK(start.distanceTo(end) < 1e-8);
    CHECK(sample() != before);
    action->deletePreviewAndHighlights();
    view->redraw(RS2::RedrawOverlay, true);
    CHECK(sample() == before);
    REQUIRE(graphic->count() == 1);
    REQUIRE(graphic->firstEntity() == source);
    CHECK_FALSE(source->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(source->getData()) == original);
    CHECK(graphic->countUndoCycles() == 0);
}

TEST_CASE_METHOD(OffsetView, "Offset view preserves the drawing when quadratic fit verification exceeds its budget",
          "[curve-offset][action][fit-tangent-budget][event-pipeline][gui]") {
    const auto lineData=[](int count) {
        LC_SplinePointsData data{false,false};
        for (int i=0;i<count;++i) data.splinePoints.emplace_back(double(i),0.);
        data.fitTangentsConstrained=true;
        data.fitStartTangent=data.fitEndTangent=RS_Vector{1.,0.};
        data.fitTolerance=1e-8;
        return data;
    };
    auto* source=new LC_SplinePoints(graphic.get(),lineData(4));
    selectForOffset(source);
    auto* prefs=view->getInfoCursorOverlayPreferences();
    prefs->enabled=true; prefs->showEntityInfoOnModification=true;
    action->setDistanceFixed(true); action->setDistance(.25); action->setKeepOriginals(false);
    REQUIRE(view->setCurrentAction(action));
    const RS_Vector side{1.,2.};
    sendMouse(QEvent::MouseMove,side,Qt::NoButton,Qt::NoButton);
    REQUIRE_FALSE(action->m_preview->isEmpty());

    LC_SplinePoints oversized(nullptr,lineData(515));
    bool exceeded=false;
    REQUIRE_FALSE(oversized.fitTangentsMatchCurve(LC_CurveOffsetInternal::MaxQuadraticFitPointSegmentChecks,exceeded));
    REQUIRE(exceeded);
    source->getData()=oversized.getData(); source->calculateBorders();
    const auto before=source->getData();
    const auto oldMin=source->getMin(),oldMax=source->getMax();
    const auto undo=graphic->countUndoCycles(),redo=graphic->countRedoCycles();
    const auto epoch=graphic->undoStateEpoch();
    REQUIRE(source->isSelected());
    // Holding side and distance fixed must not resurrect the earlier success.
    const auto refusedSide = GENERATE(RS_Vector{2., 2.}, RS_Vector{1., -2.});
    CAPTURE(refusedSide.x, refusedSide.y);
    action->m_infoCursorOverlayData->clear();
    sendMouse(QEvent::MouseMove,refusedSide,Qt::NoButton,Qt::NoButton);
    CHECK(action->m_preview->isEmpty());
    CHECK(action->m_infoCursorOverlayData->getZone2().contains("too complex to preview"));
    CHECK(graphic->count()==1); CHECK(graphic->countUndoCycles()==undo); CHECK(graphic->countRedoCycles()==redo);
    CHECK(graphic->undoStateEpoch()==epoch);
    sendMouse(QEvent::MouseButtonPress,refusedSide,Qt::LeftButton,Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease,refusedSide,Qt::LeftButton,Qt::NoButton);
    CHECK(action->m_preview->isEmpty());
    CHECK_FALSE(source->isDeleted()); CHECK(source->isSelected());
    CHECK(graphic->count()==1); CHECK(graphic->countUndoCycles()==undo); CHECK(graphic->countRedoCycles()==redo);
    // An empty undo section advances the mutation epoch but leaves history intact.
    CHECK(source->getData().splinePoints==before.splinePoints);
    CHECK(source->getData().controlPoints==before.controlPoints);
    CHECK(source->getData().fitTangentsConstrained==before.fitTangentsConstrained);
    CHECK(source->getData().fitStartTangent==before.fitStartTangent);
    CHECK(source->getData().fitEndTangent==before.fitEndTangent);
    CHECK(source->getData().fitTolerance==before.fitTolerance);
    CHECK(source->getMin()==oldMin); CHECK(source->getMax()==oldMax);
    REQUIRE_FALSE(context.messages.isEmpty());
    CHECK(context.messages.join(" ").contains("the offset is too complex"));
    CHECK_FALSE(action->isFinished());
}

TEST_CASE_METHOD(OffsetView, "Offset view refuses a stale peer edit and recovers on a fresh preview",
          "[lc-offsetcurve][creation-worker][stale-peer][event-pipeline][gui]") {
    auto* source = startEllipse({{0, 0}, {2, 0}, .5, 0, M_PI_2, false});
    const RS_Vector side{4.0, 1.0};
    beginDrag({4.0, 0.0}, side);
    lc::test::awaitCreation(*action);

    sendMouse(QEvent::MouseButtonRelease, side, Qt::LeftButton, Qt::NoButton);
    REQUIRE(action->isPreparing());
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    source->setRatio(.75);
    lc::test::awaitCreation(*action);
    CHECK_FALSE(action->isPreparing());
    CHECK(graphic->count() == 1);
    CHECK(graphic->countUndoCycles() == 0);
    CHECK_FALSE(source->isDeleted());
    CHECK(source->getRatio() == Catch::Approx(.75));
    CHECK(action->m_preview->isEmpty());
    CHECK(context.messages.join(" ").contains("inputs changed"));
    CHECK_FALSE(action->isFinished());

    sendMouse(QEvent::MouseMove, side, Qt::NoButton, Qt::NoButton);
    REQUIRE(action->isPreparing());
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    lc::test::awaitCreation(*action);
    REQUIRE_FALSE(action->m_preview->isEmpty());
    sendMouse(QEvent::MouseButtonPress, side, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease, side, Qt::LeftButton, Qt::NoButton);
    REQUIRE(action->isPreparing());
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    lc::test::awaitCreation(*action);

    CHECK(graphic->count() > 1);
    CHECK(graphic->countUndoCycles() == 1);
    CHECK_FALSE(source->isDeleted());
    CHECK(source->getRatio() == Catch::Approx(.75));
}

namespace {
struct PreviewCounts {
    int live = 0;
    bool fail = true;
    bool partial = false;
    bool failDraw = false;
    std::function<void()> nestedHover;
    const RS_EntityContainer* overlay = nullptr;
    bool retiredWhileVisible = false;
};

struct PreviewLine final : RS_Line {
    PreviewCounts& counts;
    bool second;
    PreviewLine(PreviewCounts& counts, double y, bool second)
        : RS_Line(nullptr, {0, y}, {2, y}), counts(counts), second(second) { ++counts.live; }
    ~PreviewLine() override {
        --counts.live;
        if (counts.overlay && !counts.overlay->empty()) counts.retiredWhileVisible = true;
    }
    RS2::EntityType rtti() const override {
        if (second && counts.nestedHover && dynamic_cast<RS_Preview*>(getParent()))
            std::exchange(counts.nestedHover, nullptr)();
        return RS_Line::rtti();
    }
    void calculateBorders() override {
        if (second && counts.failDraw && dynamic_cast<RS_Preview*>(getParent())) throw std::bad_alloc();
        RS_Line::calculateBorders();
    }
    void reparent(RS_EntityContainer* parent) override {
        if (second && dynamic_cast<RS_Preview*>(parent)) {
            counts.partial |= !parent->empty();
            if (counts.fail) throw std::bad_alloc();
        }
        RS_Line::reparent(parent);
    }
};

struct PreviewProducer final : RS_Line {
    using RS_Line::RS_Line;
    mutable PreviewCounts counts;
    std::vector<RS_Entity*> createOffset(const RS_Vector&, const double&) const override {
        auto a = std::make_unique<PreviewLine>(counts, 1., false);
        auto b = std::make_unique<PreviewLine>(counts, 2., true);
        std::vector<RS_Entity*> roots{a.get(), b.get()};
        a.release();
        b.release();
        return roots;
    }
};
} // namespace

TEST_CASE_METHOD(OffsetView, "Offset preview rolls back a failed second adoption and retries",
                 "[curve-offset][action][preview][gui]") {
    auto* source = new PreviewProducer(graphic.get(), RS_Vector{0, 0}, RS_Vector{2, 0});
    selectForOffset(source);
    action->setDistanceFixed(true);
    action->setDistance(1.);
    REQUIRE(view->setCurrentAction(action));
    const auto event = lc::test::eventAt(1., 5.);
    const auto hover = [&] { action->onMouseMoveEventSelected(OffsetProbe::SetReferencePoint, &event); };
    CHECK_NOTHROW(hover());
    CHECK_FALSE(source->counts.partial);
    CHECK(action->m_preview->isEmpty());
    CHECK(source->counts.live == 0);
    CHECK(graphic->count() == 1);
    CHECK(graphic->countUndoCycles() == 0);
    CHECK(source->isSelected());

    source->counts.fail = false;
    REQUIRE_NOTHROW(hover());
    CHECK(action->m_preview->count() == 2);
    CHECK(source->counts.live == 2);
    source->counts.overlay = view->getViewPort()->getOverlayEntitiesContainer(RS2::ActionPreviewEntity);
    SECTION("detach borrowed overlay entries before retiring their owners") {
        action->drawPreviewAndHighlights();
        REQUIRE_FALSE(source->counts.overlay->empty());
        action->deletePreviewAndHighlights();
        CHECK_FALSE(source->counts.retiredWhileVisible);
    }
    SECTION("border calculation fails before overlay publication") {
        action->drawPreviewAndHighlights();
        action->deletePreviewAndHighlights();
        source->counts.failDraw = true;
        CHECK_NOTHROW(hover());
        CHECK(action->m_preview->isEmpty());
        // Other actions can still draw an ordinary, unprepared preview.
        action->m_preview->addEntity(new PreviewLine(source->counts, 2., true));
        CHECK_NOTHROW(action->drawPreviewAndHighlights());
        CHECK(action->m_preview->isEmpty());
    }
    SECTION("a nested hover supersedes the frame during routing") {
        action->drawPreviewAndHighlights();
        action->deletePreviewAndHighlights();
        source->counts.nestedHover = hover;
        REQUIRE_NOTHROW(hover());
        CHECK_FALSE(source->counts.nestedHover);
        CHECK(action->m_preview->count() == 2);
        CHECK(source->counts.live == 2);
        action->drawPreviewAndHighlights();
        action->deletePreviewAndHighlights();
        CHECK(source->counts.live == 0);
    }
    CHECK(source->counts.overlay->empty());
    CHECK(source->counts.live == 0);
    source->counts.overlay = nullptr;
}

TEST_CASE_METHOD(OffsetView, "Full ellipse reference picks on the same side keep the worker preview",
                 "[lc-offsetcurve][creation-worker][ellipse][event-pipeline][gui]") {
    const bool fixed = GENERATE(false, true);
    CAPTURE(fixed);
    view->getViewPort()->justSetOffsetAndFactor(320, 240, 20.);
    auto* source = startEllipse({{0, 0}, {10, 0}, .5, 0, 0, false});
    source->setUserDefVar("ellipse-source", "keep");
    auto pen = source->getPen(false); pen.setWidth(RS2::Width07); source->setPen(pen);
    action->options().useCurrentAttributes = false;
    action->setEditableOffsetCurve(true);
    action->setDistance(1.);
    action->setDistanceFixed(fixed);
    const auto move = [&](double x) { sendMouse(QEvent::MouseMove, {x, 0}, Qt::NoButton, Qt::NoButton); };
    const auto click = [&](double x) {
        sendMouse(QEvent::MouseButtonPress, {x, 0}, Qt::LeftButton, Qt::LeftButton);
        sendMouse(QEvent::MouseButtonRelease, {x, 0}, Qt::LeftButton, Qt::NoButton);
    };
    move(11);
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    for (double x : {12., 13.}) { // In flight, then from the completed preview.
        move(x);
        lc::test::awaitCreation(*action);
        REQUIRE(action->m_preview->count() == 1);
        CHECK(LC_OffsetCreationActionTestAccess::requests(*action) == 1);
        const auto* shown = action->m_preview->firstEntity();
        CHECK(shown->getPen(false) == pen);
        CHECK(shown->userDefVarCount() == 0);
        CHECK(shown->getMax().x == Catch::Approx(11.).margin(1e-4));
    }
    const auto rejectNonplanar = [&](double x) {
        auto event = eventAt(x, 0);
        event.snapPoint.z = 1.;
        action->onMouseMoveEventSelected(action->getStatus(), &event);
        lc::test::awaitCreation(*action);
        CHECK(action->m_preview->isEmpty());
    };
    move(14);
    rejectNonplanar(13); // Neither coalescing nor replay can skip worker input checks.
    move(10); // An exact boundary pick has no side.
    lc::test::awaitCreation(*action);
    CHECK(action->m_preview->isEmpty());
    CHECK_FALSE(action->workerReport().anySourceSucceeded());
    move(9);
    observeCreation([&] { return LC_OffsetCreationActionTestAccess::busy(*action); });
    source->move({.5, 0});
    move(9);
    lc::test::awaitCreation(*action);
    REQUIRE(action->m_preview->count() == 1);
    CHECK(action->m_preview->firstEntity()->getMax().x == Catch::Approx(9.5).margin(1e-4));
    CHECK(graphic->countUndoCycles() == 0);

    click(11);
    if (!fixed) {
        REQUIRE(action->getStatus() == OffsetProbe::SetPosition);
        move(12);
        lc::test::awaitCreation(*action);
        rejectNonplanar(11); // Same distance, invalid fallback.
        move(13);
        click(12);
    }
    lc::test::awaitCreation(*action);
    REQUIRE(graphic->count() == 2);
    CHECK_FALSE(source->isDeleted());
    CHECK(graphic->countUndoCycles() == 1);
    CHECK(graphic->lastEntity()->rtti() == RS2::EntityOffsetCurve);
    CHECK(graphic->lastEntity()->getMax().x == Catch::Approx(11.5).margin(1e-4));
}
