/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 * ********************************************************************************
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <memory>
#include <vector>

#include "lc_action_draw_spline.h"
#include "lc_action_draw_spline_points.h"
#include "lc_actioncontext.h"
#include "lc_actionhandlerfactory.h"
#include "lc_defaultactioncontext.h"
#include "lc_settingguard.h"
#include "lc_snapmanager.h"
#include "lc_splinepoints.h"
#include "lc_undosection.h"
#include "qg_actionhandler.h"
#include "qg_commandedit.h"
#include "rs_commandevent.h"
#include "rs_commands.h"
#include "rs_coordinateevent.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_line.h"
#include "rs_settings.h"
#include "rs_system.h"
#include "rs_spline.h"

namespace {

QApplication* application() {
    static int argc = 1;
    static char name[] = "librecad_tests";
    static char* argv[] = {name, nullptr};
    static QApplication* app = [] {
        auto* existing = qobject_cast<QApplication*>(QCoreApplication::instance());
        return existing != nullptr ? existing : new QApplication(argc, argv);
    }();
    static bool settingsReady = [] {
        QCoreApplication::setOrganizationName("LibreCAD");
        QCoreApplication::setApplicationName("LibreCAD-tests");
        RS_Settings::init("LibreCAD", "LibreCAD-tests");
        return true;
    }();
    (void)settingsReady;
    return app;
}

class SplineActionTestView final : public RS_GraphicView {
public:
    SplineActionTestView() : RS_GraphicView(nullptr) {}

    int getWidth() const override { return 640; }
    int getHeight() const override { return 480; }
    void redraw([[maybe_unused]] RS2::RedrawMethod method = RS2::RedrawAll,
                [[maybe_unused]] bool immediately = false) override {}
    void adjustOffsetControls() override {}
    void adjustZoomControls() override {}
    void setMouseCursor([[maybe_unused]] RS2::CursorType cursor) override {}
    void updateGridStatusWidget([[maybe_unused]] QString status) override {}
};

class SplineActionProbe final : public LC_ActionDrawSpline {
public:
    explicit SplineActionProbe(LC_ActionContext* actionContext)
        : LC_ActionDrawSpline(actionContext) {}

    using LC_ActionDrawSpline::doProcessCommand;
    using LC_ActionDrawSpline::onCoordinateEvent;
    using LC_ActionDrawSpline::onMouseRightButtonRelease;
};

struct SplineActionFixture {
    const bool m_qtReady{application() != nullptr};
    RS_Graphic m_graphic;
    SplineActionTestView m_view;
    LC_ActionContext m_context;

    SplineActionFixture() {
        m_graphic.initForNewDocument();
        m_view.setDocument(&m_graphic);
        m_context.setDocumentAndView(&m_graphic, &m_view);
    }

    ~SplineActionFixture() {
        m_view.beginClose();
    }
};

class TestDefaultAction final : public RS_ActionInterface {
public:
    explicit TestDefaultAction(LC_ActionContext* context)
        : RS_ActionInterface("Default", context, RS2::ActionDefault) {}
};

// Keep the normal command and document-history dispatch, without opening the
// application window for the spline's tool options.
class SplineCommandHandler final : public QG_ActionHandler {
public:
    explicit SplineCommandHandler(SplineActionFixture& fixture)
        : QG_ActionHandler(nullptr), m_context(&fixture.m_context) {
        fixture.m_view.setDefaultAction(new TestDefaultAction(m_context));
        setActionContext(&m_handlerContext);
        setDocumentAndView(&fixture.m_graphic, &fixture.m_view);
        setSnapManager(&m_snaps);
    }

    std::shared_ptr<RS_ActionInterface> createActionInstance(RS2::ActionType id, void* data) const override {
        if (id == RS2::ActionDrawSplinePoints) {
            return std::make_shared<LC_ActionDrawSplinePoints>(m_context);
        }
        return LC_ActionsHandlerFactory::createActionInstance(id, m_context, data);
    }

private:
    LC_ActionContext* m_context;
    LC_DefaultActionContext m_handlerContext{this};
    LC_SnapManager m_snaps{nullptr};
};

} // namespace

TEST_CASE("Spline reference markers survive immediate disposal of the curve", "[spline][preview][3442]") {
    struct DiscardCurve : RS_Preview {
        using RS_Preview::RS_Preview;
        void addEntity(const RS_Entity* entity) override {
            if (entity->rtti() == RS2::EntitySpline) {
                delete entity;
                return;
            }
            RS_Preview::addEntity(entity);
        }
    };
    struct Probe : LC_ActionDrawSpline {
        using LC_ActionDrawSpline::LC_ActionDrawSpline;
        using LC_ActionDrawSpline::onMouseRightButtonRelease;
        void move(const LC_MouseEvent& event, bool markers, RS_EntityContainer& refs) {
            m_preview = std::make_unique<DiscardCurve>(m_document, m_viewport);
            m_showRefEntitiesOnPreview = markers;
            onMouseMoveEvent(getStatus(), &event);
            m_preview->addReferenceEntitiesToContainer(&refs);
        }
    };
    const bool markers = GENERATE(false, true);
    SplineActionFixture fixture;
    Probe action(&fixture.m_context);
    action.setDegree(3);
    const auto addPoint = [&action](const RS_Vector& point) {
        RS_CoordinateEvent event(point);
        action.coordinateEvent(&event);
    };
    addPoint({0., 0.});
    addPoint({10., 0.});
    addPoint({10., 10.});
    LC_MouseEvent move;
    move.snapPoint = RS_Vector{3., 4.};
    RS_EntityContainer refs(nullptr, false);
    action.move(move, markers, refs);
    REQUIRE(refs.count() == (markers ? 4 : 0));
    if (markers) {
        for (int i = 0; i < 3; ++i) {
            CHECK_FALSE(refs.entityAt(i)->isHighlighted());
        }
        CHECK(refs.entityAt(3)->isHighlighted());
        CHECK(refs.entityAt(3)->getStartpoint() == move.snapPoint);
    }

    addPoint({0., 10.});
    action.onMouseRightButtonRelease(action.getStatus(), nullptr);
    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const RS_Spline*>(fixture.m_graphic.first());
    REQUIRE(spline);
    CHECK(spline->getControlPoints() == std::vector<RS_Vector>{{0., 0.}, {10., 0.}, {10., 10.}, {0., 10.}});
}

TEST_CASE("spline close command creates a valid closed spline", "[spline][command]") {
    SplineActionFixture fixture;
    SplineActionProbe action(&fixture.m_context);
    action.setDegree(3);
    const auto addPoint = [&action](const double x, const double y) {
        action.onCoordinateEvent(action.getStatus(), false, RS_Vector{x, y});
    };

    addPoint(0.0, 0.0);
    addPoint(10.0, 0.0);
    addPoint(10.0, 10.0);

    CHECK_FALSE(action.getAvailableCommands().contains("close"));
    const int nextPointStatus = action.getStatus();
    action.onMouseRightButtonRelease(nextPointStatus, nullptr);
    CHECK(action.getStatus() == nextPointStatus);
    CHECK(fixture.m_graphic.count() == 0);

    addPoint(0.0, 10.0);
    REQUIRE(action.getAvailableCommands().contains("close"));
    REQUIRE(action.doProcessCommand(action.getStatus(), "close"));

    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const RS_Spline*>(fixture.m_graphic.first());
    REQUIRE(spline != nullptr);
    CHECK(spline->isClosed());
    CHECK(spline->validate());
    CHECK(spline->getNumberOfControlPoints() == 4);
    CHECK_FALSE(action.isClosed());
    CHECK(action.getStatus() == RS_ActionInterface::InitialActionStatus);
}

TEST_CASE("Spline point preview ignores a pending move after reset", "[spline][preview][3441]") {
    struct Probe : LC_ActionDrawSplinePoints {
        using LC_ActionDrawSplinePoints::LC_ActionDrawSplinePoints;
        using LC_ActionDrawSplinePoints::onMouseMoveEvent;
        using LC_ActionDrawSplinePoints::m_preview;
    };
    SplineActionFixture fixture;
    Probe action(&fixture.m_context);
    RS_CoordinateEvent first(RS_Vector{1., 2.});
    action.coordinateEvent(&first);
    const int pending = action.getStatus();
    LC_MouseEvent move;
    move.snapPoint = RS_Vector{3., 4.};
    action.onMouseMoveEvent(pending, &move);
    REQUIRE(action.m_preview->count() == 1);
    const auto* curve = dynamic_cast<const LC_SplinePoints*>(action.m_preview->first());
    REQUIRE(curve);
    CHECK(curve->getPoints() == std::vector<RS_Vector>{{1., 2.}, {3., 4.}});

    action.m_preview->clear();
    action.reset();
    action.onMouseMoveEvent(pending, &move);
    CHECK(action.m_preview->empty());
    CHECK(fixture.m_graphic.empty());
}

TEST_CASE("Spline through points keeps the curve and ends the action on k, ki or kill",
          "[spline][command][issue2154]") {
    const auto command = GENERATE("k", "ki", "kill", " KI ", "Kill");
    CAPTURE(command);
    SplineActionFixture fixture;
    LC_ActionDrawSplinePoints action(&fixture.m_context);
    const std::vector<RS_Vector> points{{0.0, 0.0}, {1.0, 1.0}, {2.0, 0.0}};
    for (const auto& point : points) {
        RS_CoordinateEvent coordinate(point);
        action.coordinateEvent(&coordinate);
    }

    RS_CommandEvent end(QString::fromLatin1(command));
    action.commandEvent(&end);
    CHECK(end.isAccepted());
    CHECK(action.isFinished());
    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const LC_SplinePoints*>(fixture.m_graphic.first());
    REQUIRE(spline != nullptr);
    CHECK_FALSE(spline->isClosed());
    CHECK(spline->getPoints() == points);
}

TEST_CASE("Load Command File finishes a spline through points", "[spline][command][issue2154]") {
    SplineActionFixture fixture;
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    QFile file(dir.filePath("spline.txt"));
    REQUIRE(file.open(QIODevice::WriteOnly));
    const QByteArray script = GENERATE(QStringLiteral("stp; 0,0; 1,1; 2,0; k;"),
                                       QStringLiteral("spline2\n0,0\n1,1\n2,0\nki\n"),
                                       QStringLiteral("stp; 0,0; 1,1; 2,0; 撤销; 重做; 终止;"),
                                       QStringLiteral("样条曲线2; 0,0; 1,1; 2,0; 撤销; 重做; 终止;")).toUtf8();
    REQUIRE(file.write(script) == script.size());
    file.close();

    REQUIRE(RS_COMMANDS->cmdToAction("stp", false) == RS2::ActionDrawSplinePoints);
    lc::test::SettingGuard translations{RS_SETTINGS, "Paths", "Translations"};
    translations.set(QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));
    const auto restore = qScopeGuard([] { RS_SYSTEM->loadTranslation("en_US", "en_US"); });
    RS_SYSTEM->loadTranslation("en_US", "zh_CN");
    QG_CommandEdit input;
    SplineCommandHandler handler(fixture);
    QObject::connect(&input, &QG_CommandEdit::command, [&](const QString& command) {
        if (!command.isEmpty()) {
            CHECK(handler.command(command));
        }
    });
    input.readCommandFile(file.fileName());
    CHECK(handler.getCurrentAction() == fixture.m_view.getDefaultAction());
    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const LC_SplinePoints*>(fixture.m_graphic.first());
    REQUIRE(spline != nullptr);
    CHECK(spline->getPoints() == std::vector<RS_Vector>{{0., 0.}, {1., 1.}, {2., 0.}});
}

TEST_CASE("Exhausting spline point history leaves document undo and redo alone",
          "[spline][command][issue2154][translation]") {
    SplineActionFixture fixture;
    SplineCommandHandler handler(fixture);
    lc::test::SettingGuard translations{RS_SETTINGS, "Paths", "Translations"};
    translations.set(QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));
    const auto restore = qScopeGuard([] { RS_SYSTEM->loadTranslation("en_US", "en_US"); });
    RS_SYSTEM->loadTranslation("en_US", "zh_CN");
    auto* line = new RS_Line(&fixture.m_graphic, RS_Vector{0., 20.}, RS_Vector{10., 20.});
    {
        LC_UndoSection undo{&fixture.m_graphic, fixture.m_view.getViewPort()};
        undo.undoableExecute([&](LC_DocumentModificationBatch& batch) {
            batch.entitiesToAdd.append(line);
            return true;
        });
    }
    const bool redo = GENERATE(false, true);
    const QString command = redo
        ? GENERATE(QStringLiteral("redo"), QStringLiteral("rd"), QStringLiteral("r"), QStringLiteral("重做"))
        : GENERATE(QStringLiteral("undo"), QStringLiteral("un"), QStringLiteral("u"), QStringLiteral("撤销"));
    CAPTURE(command);
    if (redo) {
        REQUIRE(fixture.m_graphic.undo());
    }
    REQUIRE(handler.command("stp"));
    auto* spline = dynamic_cast<LC_ActionDrawSplinePoints*>(handler.getCurrentAction());
    REQUIRE(spline != nullptr);
    const bool beforeFirstPoint = GENERATE(false, true);
    CAPTURE(beforeFirstPoint);
    if (!beforeFirstPoint) {
        REQUIRE(handler.command("0,0"));
        REQUIRE(handler.command("1,1"));
        REQUIRE(handler.command("undo"));
        if (redo) {
            REQUIRE(handler.command("2,0")); // Replacing the undone point clears local redo.
        }
    }
    CHECK(handler.command(command));
    CHECK(handler.getCurrentAction() == spline);
    CHECK(line->isVisible() == !redo);
    bool canUndo = false;
    bool canRedo = false;
    fixture.m_graphic.collectUndoState(canUndo, canRedo);
    CHECK(canUndo == !redo);
    CHECK(canRedo == redo);
}

TEST_CASE("Spline commands follow the command language independently of the interface",
          "[spline][command][issue2154][translation]") {
    SplineActionFixture fixture;
    // The command table may have been created before the language changed.
    REQUIRE(RS_COMMANDS->cmdToAction("kill", false) == RS2::ActionEditKillAllActions);
    lc::test::SettingGuard translations{RS_SETTINGS, "Paths", "Translations"};
    translations.set(QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));
    const auto restore = qScopeGuard([] { RS_SYSTEM->loadTranslation("en_US", "en_US"); });
    RS_SYSTEM->loadTranslation("en_US", "zh_CN");
    LC_ActionDrawSplinePoints action(&fixture.m_context);
    for (const auto& point : {RS_Vector{0., 0.}, RS_Vector{1., 1.}, RS_Vector{2., 0.}}) {
        RS_CoordinateEvent event(point);
        action.coordinateEvent(&event);
    }
    const auto send = [&](const QString& command) {
        RS_CommandEvent event(command);
        action.commandEvent(&event);
        return event.isAccepted();
    };
    REQUIRE(RS_Commands::localizedCommand("kill", "kill all actions") == QStringLiteral("终止"));
    CHECK(action.getAvailableCommands().contains(QStringLiteral("终止")));
    bool expectClosed = false;
    SECTION("Chinese editing and finish commands") {
        REQUIRE(send(QStringLiteral("撤销")));
        CHECK_FALSE(action.getAvailableCommands().contains(QStringLiteral("终止")));
        CHECK(action.getAvailableCommands().contains(QStringLiteral("重做")));
        REQUIRE(send(QStringLiteral("重做")));
        REQUIRE(send(QStringLiteral("闭合")));
        expectClosed = true;
        REQUIRE(send(QStringLiteral("终止")));
    }
    SECTION("English commands remain available") {
        REQUIRE(send(GENERATE("k", "ki", "kill")));
    }
    SECTION("A second language change updates the running action") {
        REQUIRE(RS_COMMANDS->cmdToAction(QStringLiteral("终止"), false) == RS2::ActionEditKillAllActions);
        RS_SYSTEM->loadTranslation("en_US", "fr");
        CHECK(RS_COMMANDS->cmdToAction(QStringLiteral("终止"), false) == RS2::ActionNone);
        CHECK_FALSE(send(QStringLiteral("终止")));
        CHECK(RS_COMMANDS->cmdToAction("TUER", false) == RS2::ActionEditKillAllActions);
        CHECK(action.getAvailableCommands().contains("tuer"));
        CHECK(action.getAvailableCommands().contains("annuler"));
        REQUIRE(send("FER")); // translated short form of close
        expectClosed = true;
        REQUIRE(send("TUER"));
    }
    CHECK(action.isFinished());
    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const LC_SplinePoints*>(fixture.m_graphic.first());
    REQUIRE(spline != nullptr);
    CHECK(spline->isClosed() == expectClosed);
}

TEST_CASE("Spline commands respect exact aliases and reject ambiguous spellings",
          "[spline][command][issue2154][translation]") {
    SplineActionFixture fixture;
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    lc::test::SettingGuard translations{RS_SETTINGS, "Paths", "Translations"};
    translations.set(QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));
    lc::test::SettingGuard aliasDir{RS_SETTINGS, "Paths", "OtherSettingsDir"};
    aliasDir.set(dir.path());
    QFile file(dir.filePath("librecad.alias"));
    REQUIRE(file.open(QIODevice::WriteOnly));
    const QByteArray aliases = "KILL\tline2p\nTUER\tline2p\nCLOSE\tline2p\nC\tline2p\nFER\tline2p\n"
                               "c\tcircle\n"
                               "U\tline2p\nR\tline2p\ndone\tkill\n";
    REQUIRE(file.write(aliases) == aliases.size());
    file.close();
    const auto restore = qScopeGuard([&] {
        if (file.remove()) {
            RS_COMMANDS->updateAlias();
        }
        RS_SYSTEM->loadTranslation("en_US", "en_US");
    });
    RS_COMMANDS->updateAlias();
    RS_SYSTEM->loadTranslation("en_US", "fr");

    LC_ActionDrawSplinePoints action(&fixture.m_context);
    for (const auto& point : {RS_Vector{0., 0.}, RS_Vector{1., 1.}, RS_Vector{2., 0.}}) {
        RS_CoordinateEvent event(point);
        action.coordinateEvent(&event);
    }
    const auto send = [&](const QString& command) {
        RS_CommandEvent event(command);
        action.commandEvent(&event);
        return event.isAccepted();
    };
    for (const auto* name : {"KILL", "TUER", "CLOSE", "C", "FER", "U", "R"}) {
        CAPTURE(name);
        REQUIRE(RS_COMMANDS->cmdToAction(name, false) == RS2::ActionDrawLine);
        CHECK_FALSE(send(name));
        CHECK_FALSE(action.isClosed());
        CHECK_FALSE(action.isFinished());
    }
    for (const auto* name : {"Kill", "Tuer"}) {
        CAPTURE(name);
        CHECK(RS_COMMANDS->cmdToAction(name, false) == RS2::ActionNone);
        CHECK_FALSE(send(name));
        CHECK_FALSE(action.isFinished());
    }
    CHECK(fixture.m_graphic.count() == 0);
    // The built-in global shortcut for Circle still means Close in the spline.
    REQUIRE(RS_COMMANDS->cmdToAction("c", false) == RS2::ActionDrawCircleCenterPoint);
    REQUIRE(send("c"));
    CHECK(action.isClosed());
    REQUIRE(send("done"));
    CHECK(action.isFinished());
    CHECK(fixture.m_graphic.count() == 1);
    REQUIRE(file.remove());
    RS_COMMANDS->updateAlias();
    CHECK(RS_COMMANDS->cmdToAction("Tuer", false) == RS2::ActionEditKillAllActions);
    CHECK(RS_COMMANDS->cmdToAction("done", false) == RS2::ActionNone);
}

TEST_CASE("A kill alias does not commit a spline before the third point",
          "[spline][command][issue2154]") {
    SplineActionFixture fixture;
    LC_ActionDrawSplinePoints action(&fixture.m_context);
    RS_CoordinateEvent first(RS_Vector{0.0, 0.0});
    RS_CoordinateEvent second(RS_Vector{1.0, 1.0});
    action.coordinateEvent(&first);
    action.coordinateEvent(&second);

    RS_CommandEvent end(QStringLiteral("k"));
    action.commandEvent(&end);
    CHECK_FALSE(end.isAccepted());
    CHECK(fixture.m_graphic.count() == 0);
}

TEST_CASE("Spline completion uses the points left by command file edits",
          "[spline][command][issue2154]") {
    SplineActionFixture fixture;
    LC_ActionDrawSplinePoints action(&fixture.m_context);
    std::vector<RS_Vector> points{{0., 0.}, {1., 1.}, {2., 0.}};
    const auto add = [&](const RS_Vector& point) {
        RS_CoordinateEvent event(point);
        action.coordinateEvent(&event);
    };
    const auto send = [&](const QString& command) {
        RS_CommandEvent event(command);
        action.commandEvent(&event);
        return event.isAccepted();
    };
    for (const auto& point : points) {
        add(point);
    }
    REQUIRE(send("undo"));
    REQUIRE_FALSE(action.getAvailableCommands().contains("kill"));
    SECTION("redo restores the third point") {
        REQUIRE(send("redo"));
    }
    SECTION("a new point replaces the undone one") {
        points.back() = {3., 2.};
        add(points.back());
        CHECK_FALSE(action.getAvailableCommands().contains("redo"));
    }
    REQUIRE(send("ki"));
    CHECK(action.isFinished());
    REQUIRE(fixture.m_graphic.count() == 1);
    const auto* spline = dynamic_cast<const LC_SplinePoints*>(fixture.m_graphic.first());
    REQUIRE(spline != nullptr);
    CHECK(spline->getPoints() == points);
}
