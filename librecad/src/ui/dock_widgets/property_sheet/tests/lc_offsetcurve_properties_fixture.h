/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef LC_OFFSETCURVE_PROPERTIES_FIXTURE_H
#define LC_OFFSETCURVE_PROPERTIES_FIXTURE_H

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QShortcut>
#include <QShortcutEvent>
#include <QTimer>
#include <QToolButton>
#include <cstring>
#include <limits>
#include <algorithm>
#include <cmath>
#include <memory>
#include <new>
#include <optional>
#include <vector>
#include "lc_actioncontext.h"
#include "lc_actiongroupmanager.h"
#include "lc_actiontestsupport.h"
#include "lc_offsetcurvepropertyqueue.h"
#include "../../../../lib/offset_worker/lc_offsetworkerclient.h"
#include "lc_offsetcurveui.h"
#include "lc_offsetcurvereadutils.h"
#include "lc_property_lineedit_with_button.h"
#include "rs_layer.h"
#include "drw_base.h"
#include "lc_properties_sheet.h"
#include "lc_property_bool.h"
#include "lc_property_container.h"
#include "lc_property_double.h"
#include "lc_property_layer.h"
#include "lc_property_linetype.h"
#include "lc_property_linetype_combobox.h"
#include "lc_property_linewidth.h"
#include "lc_propertysheetwidget.h"
#include "lc_linetype.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_line.h"
#include "rs_math.h"

namespace {
class Graphic final : public RS_Graphic {
public:
    using RS_Graphic::countUndoCycles;
    using RS_Graphic::startUndoCycle;
    using RS_Graphic::endUndoCycle;
};

class Context final : public LC_ActionContext {
public:
    void commandMessage(const QString& message) override { messages.append(message); }
    QStringList messages;
    RS2::ActionType interactiveAction = RS2::ActionNone;
    void setCurrentAction(RS2::ActionType type, void*) override { interactiveAction = type; }
};

QList<LC_Property*> namedRows(const LC_PropertyContainer* root, const QString& name) {
    QList<LC_Property*> rows;
    for (auto* row : root->findChildren<LC_Property*>()) {
        if (row->getName() == name || row->getName().endsWith('$' + name)) rows.append(row);
    }
    return rows;
}

void requireOffsetWorker() {
    const QFileInfo helper(LC_OffsetWorkerClient::helperPath());
    INFO("Required native property worker: " << helper.absoluteFilePath().toStdString());
    REQUIRE(helper.isAbsolute());
    REQUIRE(helper.isFile());
    REQUIRE(helper.isExecutable());
    REQUIRE(helper.absolutePath() == QDir(QCoreApplication::applicationDirPath()).absolutePath());
#ifdef Q_OS_WIN
    REQUIRE(helper.fileName() == QStringLiteral("LibreCADOffsetWorker.exe"));
#else
    REQUIRE(helper.fileName() == QStringLiteral("LibreCADOffsetWorker"));
#endif
}

constexpr int PreparationWaitMs = 3500;

template<class Predicate>
void waitUntil(Predicate ready) {
    if (ready()) return;
    QEventLoop loop;
    QTimer poll, deadline;
    deadline.setSingleShot(true);
    deadline.setTimerType(Qt::PreciseTimer);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (ready()) loop.quit(); });
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start(1);
    deadline.start(PreparationWaitMs);
    loop.exec();
    INFO("Bounded Qt condition wait: " << PreparationWaitMs << "ms");
    REQUIRE(ready());
}

void waitForPreparation(LC_OffsetCurvePropertyQueue* queue) {
    const QPointer<LC_OffsetCurvePropertyQueue> guarded(queue);
    const auto settled = [&] { return !guarded || !guarded->isPreparing(); };
    if (settled()) return;
    const auto count = guarded->lastAttempts().size();
    REQUIRE(count > 0); REQUIRE(count <= LC_OffsetCurvePropertyQueue::MaximumSnapshotItems);
    const auto totalBound = std::min<qint64>(LC_OffsetWorkerClient::Deadlines::commit,
        qint64(count) * PreparationWaitMs);
    QElapsedTimer elapsed; elapsed.start();
    QEventLoop loop;
    QTimer poll, deadline;
    deadline.setSingleShot(true); deadline.setTimerType(Qt::PreciseTimer);
    qint64 jobStarted = 0;
    std::size_t observedJob = 0;
    bool expired = false;
    const auto observe = [&] {
        const auto now = elapsed.elapsed();
        if (now >= totalBound || now - jobStarted >= PreparationWaitMs) {
            expired = true; loop.quit(); return;
        }
        if (settled()) { loop.quit(); return; }
        const auto& attempts = guarded->lastAttempts();
        std::size_t submitted = 0;
        for (std::size_t i = 0; i < attempts.size(); ++i)
            if (attempts[i].workerReservation) submitted = i;
        // Only a different peer can start another watchdog window. Repeated
        // callbacks/heartbeats cannot extend a stalled job or the batch bound.
        if (submitted > observedJob) {
            observedJob = submitted; jobStarted = now;
            deadline.start(int(std::min<qint64>(PreparationWaitMs, totalBound - now)));
        }
    };
    QObject::connect(guarded.data(), &LC_OffsetCurvePropertyQueue::preparationChanged, &loop, [&](bool) { observe(); });
    QObject::connect(guarded.data(), &QObject::destroyed, &loop, &QEventLoop::quit);
    QObject::connect(&poll, &QTimer::timeout, &loop, observe);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] { expired = true; loop.quit(); });
    poll.start(1); deadline.start(int(std::min<qint64>(PreparationWaitMs, totalBound)));
    while (!settled() && !expired) loop.exec();
    INFO("Per-peer watchdog=" << PreparationWaitMs << "ms; batch bound=" << totalBound << "ms");
    REQUIRE_FALSE(expired); REQUIRE(settled());
    // Return in the completion signal's event turn, before the 30 ms commit.
}

void waitForCommit(LC_OffsetCurvePropertyQueue* queue = nullptr) {
    if (queue) waitForPreparation(queue);
    QEventLoop loop;
    QTimer::singleShot(80, &loop, &QEventLoop::quit);
    loop.exec();
}
void key(QWidget& widget, int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, code, modifiers);
        QApplication::sendEvent(&widget, &event);
    }
}
void type(QWidget& widget, const QString& text) {
    for (auto character : text) {
        QKeyEvent event(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QApplication::sendEvent(&widget, &event);
    }
}

LC_OffsetCurve* addArc(Graphic& graphic, RS_Vector center = {0, 0}, double distance = .25) {
    LC_EllipseOffsetDefinition definition;
    definition.basis = RS_EllipseData{center, {1, 0}, 1, 0, .1, false};
    definition.distance = distance;
    definition.relTolerance = .01;
    const double radius = 1 + distance;
    const RS_Line cache{nullptr, center + RS_Vector{radius, 0},
        center + RS_Vector{radius * std::cos(.1), radius * std::sin(.1)}};
    auto curve = LC_OffsetCurve::adopt(cache, definition, .01);
    REQUIRE(curve);
    curve->setParent(&graphic);
    curve->setLayer(graphic.getActiveLayer());
    auto* result = curve.release();
    graphic.addEntity(result);
    return result;
}

struct Snapshot {
    std::uint64_t fingerprint;
    LC_EllipseOffsetDefinition definition;
    unsigned long long id;
    const RS_Vector* controls;
    RS_Layer* layer;
    RS_Pen pen;
    bool defined, consistent;
    std::vector<const RS_Entity*> children;
    explicit Snapshot(const LC_OffsetCurve& curve)
        : fingerprint(RS_Spline::geometryFingerprint(curve.getData())), definition(curve.definition()),
          id(curve.getId()), controls(curve.getData().controlPoints.data()), layer(curve.getLayer()),
          pen(curve.getPen(false)), defined(curve.isDefined()), consistent(curve.isConsistent()) {
        for (const auto* child : curve) children.push_back(child);
    }
    void check(const LC_OffsetCurve& curve, bool exactStorage = true) const {
        CHECK(RS_Spline::geometryFingerprint(curve.getData()) == fingerprint);
        if (exactStorage) CHECK(curve.getData().controlPoints.data() == controls);
        CHECK(curve.getId() == id);
        CHECK(curve.getLayer() == layer);
        CHECK(curve.getPen(false) == pen);
        CHECK(curve.isDefined() == defined);
        CHECK(curve.isConsistent() == consistent);
        const auto& now = curve.definition();
        CHECK(now.distance == definition.distance);
        CHECK(now.towardCentre == definition.towardCentre);
        CHECK(now.cacheReversed == definition.cacheReversed);
        CHECK(now.relTolerance == definition.relTolerance);
        CHECK(now.basis.center.x == definition.basis.center.x);
        CHECK(now.basis.center.y == definition.basis.center.y);
        CHECK(now.basis.majorP.x == definition.basis.majorP.x);
        CHECK(now.basis.majorP.y == definition.basis.majorP.y);
        CHECK(now.basis.ratio == definition.basis.ratio);
        CHECK(now.basis.angle1 == definition.basis.angle1);
        CHECK(now.basis.angle2 == definition.basis.angle2);
        CHECK(now.basis.reversed == definition.basis.reversed);
        REQUIRE(curve.count() == children.size());
        if (exactStorage)
            for (std::size_t i = 0; i < children.size(); ++i) CHECK(curve.entityAt(static_cast<int>(i)) == children[i]);
    }
};

struct Fixture {
    QApplication* app = lc::test::application();
    Graphic graphic;
    Context context;
    LC_ActionGroupManager actions{nullptr};
    lc::test::TestGraphicView view;
    std::unique_ptr<LC_PropertySheetWidget> sheet;
    Fixture() {
        REQUIRE(app != nullptr);
        app->setQuitOnLastWindowClosed(false);
        requireOffsetWorker();
        graphic.initForNewDocument();
        view.setDocument(&graphic);
        context.setDocumentAndView(&graphic, &view);
        sheet = std::make_unique<LC_PropertySheetWidget>(nullptr, &context, &actions);
        sheet->getOptions()->noSelectionWorkspace = false;
        sheet->getOptions()->noSelectionGraphicView = false;
        sheet->getOptions()->showComputed = true;
        sheet->getOptions()->showSingleEntityCommands = false;
        sheet->getOptions()->showMultiEntityCommands = false;
        sheet->resize(620, 900);
    }
    ~Fixture() {
        if (sheet) sheet->setGraphicView(nullptr);
        context.setDocumentAndView(nullptr, nullptr);
    }
    void show(const QList<RS_Entity*>& entities) {
        for (auto* entity : entities)
            if (!entity->isSelected()) graphic.select(QList<RS_Entity*>{entity});
        sheet->show();
        sheet->setGraphicView(&view);
        QApplication::processEvents();
        auto* root = properties()->getPropertyContainer();
        REQUIRE(root);
        for (auto* child : root->childProperties()) child->expand();
        QApplication::processEvents();
    }
    LC_PropertiesSheet* properties() const {
        auto* result = sheet->findChild<LC_PropertiesSheet*>();
        REQUIRE(result);
        return result;
    }
    LC_Property* property(const QString& name) const {
        const auto rows = namedRows(properties()->getPropertyContainer(), name);
        QStringList available;
        for (auto* row : properties()->getPropertyContainer()->findChildren<LC_Property*>())
            available.append(row->getName());
        INFO("Requested " << name.toStdString() << "; available: " << available.join(',').toStdString());
        REQUIRE(rows.size() == 1);
        return rows.front();
    }
    LC_OffsetCurvePropertyQueue* queue() const { return sheet->offsetPropertyQueue(); }
    QLineEdit* beginNumber(const QString& name) {
        auto* props = properties();
        props->stopInplaceEdit(false, false);
        auto* row = property(name);
        REQUIRE(row->isEditableByUser());
        for (auto* parent = row->parent(); parent != nullptr; parent = parent->parent())
            if (auto* container = qobject_cast<LC_PropertyContainer*>(parent)) container->expand();
        props->setActiveProperty(row, true);
        REQUIRE(props->activeProperty() == row);
        // Event routing uses the painted value parts; a refill invalidates them.
        // Synchronous repaint avoids flushing the delayed native commit timer.
        props->viewport()->repaint();
        props->setFocus();
        const auto oldEditors = props->findChildren<QLineEdit*>();
        key(*props, Qt::Key_Return);
        for (auto* editor : props->findChildren<QLineEdit*>()) {
            if (!oldEditors.contains(editor) && editor->isVisible()) return editor;
        }
        FAIL("The real property view did not create a visible QLineEdit");
        return nullptr;
    }
    void editNumber(const QString& name, const QString& text, bool useReturn = true) {
        QPointer<QLineEdit> editor = beginNumber(name);
        editor->setFocus();
        key(*editor, Qt::Key_A, Qt::ControlModifier);
        type(*editor, text);
        if (useReturn) key(*editor, Qt::Key_Return);
        if (editor) {
            QFocusEvent focusOut(QEvent::FocusOut, Qt::TabFocusReason);
            QApplication::sendEvent(editor, &focusOut);
        }
        waitForPreparation(queue());
    }
    void toggleSide() {
        auto* props = properties();
        props->stopInplaceEdit(false, false);
        props->setActiveProperty(property("towardCentre"), true);
        props->viewport()->repaint();
        props->setFocus();
        key(*props, Qt::Key_Space);
        REQUIRE(queue()->isPreparing());
        waitForPreparation(queue());
    }
};

void ranOnce(const LC_OffsetCurveEditResult& result) {
    REQUIRE(result);
    CHECK(result.changed);
    CHECK(result.engineRuns == 1);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.checkReason);
    CHECK(*result.checkReason == LC_OffsetCheckResult::Reason::None);
    CHECK(result.checkWork.cacheSpans > 0);
}
std::vector<LC_OffsetCurve*> live(const Graphic& graphic) {
    std::vector<LC_OffsetCurve*> result;
    for (auto* entity : graphic) {
        if (!entity->isDeleted() && entity->rtti() == RS2::EntityOffsetCurve) {
            result.push_back(static_cast<LC_OffsetCurve*>(entity));
        }
    }
    return result;
}

void waitForWorker(LC_OffsetCurvePropertyQueue* queue, std::size_t index = 0) {
    waitUntil([&] {
        return !queue->isPreparing() || (queue->lastAttempts().size() > index &&
            queue->lastAttempts()[index].workerReservation.has_value());
    });
    REQUIRE(queue->isPreparing());
    REQUIRE(queue->lastAttempts().size() > index);
    REQUIRE(queue->lastAttempts()[index].workerReservation);
}
}

#endif
