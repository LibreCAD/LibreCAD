/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCURVE_PROPERTIESDIALOG_FIXTURE_H
#define LC_OFFSETCURVE_PROPERTIESDIALOG_FIXTURE_H

// Shared fixtures of the lc_offsetcurve_propertiesdialog_tests* test files.

/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QtWidgets>
#include <QScopeGuard>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <limits>
#include <new>
#include <sstream>
#include <utility>
#include <type_traits>
#include <tuple>
#include <vector>
#include "drw_base.h"
#include "lc_action_modify_entity.h"
#include "lc_actioninteractivepickposition.h"
#include "lc_actiontestsupport.h"
#include "lc_dlg_entityproperties.h"
#include "lc_graphicviewport.h"
#include "lc_graphicviewportlistener.h"
#include "lc_entitypropertieseditor.h"
#include "lc_selectedset.h"
#include "lc_offsetcurve.h"
#include "lc_offsetsource.h"
#include "lc_parabola.h"
#include "lc_offsetcurveeditsnapshot.h"
#include "../../../../lib/offset_worker/lc_offsetworkerclient.h"
#include "rs_point.h"
#include <tuple>
#include "lc_offsetcurveui.h"
#include "lc_pointpickbutton.h"
#include "lc_propertieseditingwidget_offsetcurve.h"
#include "lc_propertieseditingwidget_ellipse.h"
#include "lc_propertieseditingwidget_line.h"
#include "lc_testsettingsisolation.h"
#include "lc_filtertestsupport.h"
#include "qc_applicationwindow.h"
#include "qg_layerbox.h"
#include "qg_widgetpen.h"
#include "rs_coordinateevent.h"
#include "rs_block.h"
#include "rs_debug.h"
#include "rs_ellipse.h"
#include "rs_layer.h"
#include "rs_layerlistlistener.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_spline.h"
#include "lc_splinepoints.h"
#include "rs_system.h"
#include "rs_undo.h"

namespace {
using NativeWidget = LC_PropertiesEditingWidgetOffsetCurve;
using Input = LC_ActionContext::InteractiveInputInfo;
constexpr int preparationWatchdogMs = 3500;

void requireNativeHelper() {
    const auto path = LC_OffsetWorkerClient::helperPath();
    INFO("The real fixed-path offset helper must be built beside this test executable: " << path.toStdString());
    REQUIRE(QFileInfo(path).isFile());
    REQUIRE(QFileInfo(path).isExecutable());
}

void checkLibreDwgSourceKinds(
    const std::filesystem::path& file,
    std::optional<LC_OffsetSourceGeometry::Kind> onlyKind = std::nullopt,
    std::size_t expectedKindCount = 1) {
    QString reader = qEnvironmentVariable("DWGREAD");
    if (reader.isEmpty()) reader = QStandardPaths::findExecutable("dwgread");
    if (reader.isEmpty()) return;

    QProcess process;
    process.start(reader, {"-O", "JSON", lc::test::toQString(file)});
    REQUIRE(process.waitForStarted());
    REQUIRE(process.waitForFinished(30000));
    INFO(process.readAllStandardError().toStdString());
    REQUIRE(process.exitStatus() == QProcess::NormalExit);
    REQUIRE(process.exitCode() == 0);
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(process.readAllStandardOutput(), &parseError);
    REQUIRE(parseError.error == QJsonParseError::NoError);
    REQUIRE(document.isObject());

    std::array<std::size_t, LC_OffsetSourceGeometry::SupportedKinds.size()> sourceKinds{};
    std::size_t carriers = 0;
    for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
        const QJsonObject object = value.toObject();
        if (object.value("entity").toString() != "SPLINE") continue;
        bool inOffsetDefinition = false;
        bool inTypedSource = false;
        QByteArray typedSourcePayload;
        for (const QJsonValue& eedValue : object.value("eed").toArray()) {
            const QJsonObject eed = eedValue.toObject();
            const int code = eed.value("code").toInt(-1);
            const QString text = eed.value("value").toString();
            if (code == 0 && text == QStringLiteral("LC_OFFSET_CURVE")) {
                inOffsetDefinition = true;
                continue;
            }
            if (!inOffsetDefinition) continue;
            if (code == 0 && text == QStringLiteral("TYPED_SOURCE")) {
                inTypedSource = true;
                continue;
            }
            if (inTypedSource && code == 0) break;
            if (inTypedSource && code == 4) {
                REQUIRE((text.size() % 2) == 0);
                const QByteArray chunk = QByteArray::fromHex(text.toLatin1());
                REQUIRE(chunk.size() * 2 == text.size());
                typedSourcePayload.append(chunk);
                continue;
            }
            if (inTypedSource && code == 2 && !typedSourcePayload.isEmpty()) {
                break;
            }
        }
        if (typedSourcePayload.isEmpty()) continue;
        REQUIRE(typedSourcePayload.size() >= 3);
        CHECK(static_cast<unsigned char>(typedSourcePayload.at(0)) == 0x84);
        CHECK(static_cast<unsigned char>(typedSourcePayload.at(1)) == 0x82);
        QCborParserError parseError;
        const QCborValue encodedSource = QCborValue::fromCbor(typedSourcePayload, &parseError);
        REQUIRE(parseError.error == QCborError::NoError);
        REQUIRE(encodedSource.isArray());
        const auto source = LC_OffsetWorkerRequest::Values::decodeSourceDefinition(
            encodedSource.toArray());
        REQUIRE(source);
        const auto reencodedSource =
            LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*source);
        REQUIRE(reencodedSource);
        CHECK(*reencodedSource == encodedSource.toArray());
        const int kind = static_cast<unsigned char>(typedSourcePayload.at(2));
        REQUIRE(kind >= 0);
        REQUIRE(static_cast<std::size_t>(kind) < sourceKinds.size());
        CHECK(static_cast<int>(source->source.kind()) == kind);
        ++sourceKinds[static_cast<std::size_t>(kind)];
        ++carriers;
    }
    const std::size_t expectedCarriers = onlyKind ? expectedKindCount : sourceKinds.size();
    CHECK(carriers == expectedCarriers);
    for (std::size_t i = 0; i < sourceKinds.size(); ++i) {
        const auto kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        const std::size_t expectedCount = !onlyKind ? 1
            : *onlyKind == kind ? expectedKindCount : 0;
        CHECK(sourceKinds[i] == expectedCount);
    }
}

bool pollEventsUntil(const std::function<bool()>& ready, int timeoutMs = preparationWatchdogMs) {
    if (ready()) return true;
    QEventLoop loop;
    QTimer poll, watchdog;
    bool expired = false;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (ready()) loop.quit();
    });
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&] {
        expired = true;
        loop.quit();
    });
    poll.start(1);
    watchdog.setSingleShot(true); watchdog.start(timeoutMs);
    loop.exec();
    return !expired && ready();
}

void awaitPreparation(NativeWidget& widget) {
    const QPointer<NativeWidget> live(&widget);
    const auto cancelOnUnwind = qScopeGuard([&] {
        if (live && live->isPreparing()) live->cancelPreparation();
    });
    if (widget.isPreparing()) requireNativeHelper();
    const bool completed = pollEventsUntil([&] { return !live || !live->isPreparing(); });
    INFO("Native preparation did not settle within the 3500ms GUI-test watchdog");
    REQUIRE(completed);
    REQUIRE(live);
    CHECK_FALSE(live->isPreparing());
}

void checkGeneratedWorkerStages(const NativeWidget& widget) {
    REQUIRE(widget.lastWorkerResult());
    const auto& result = *widget.lastWorkerResult();
    REQUIRE(result); CHECK(result.changed); CHECK(result.engineRuns == 1);
    REQUIRE(result.engineStatus); CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.checkReason); CHECK(*result.checkReason == LC_OffsetCheckResult::Reason::None);
    CHECK(result.checkWork.cacheSpans > 0); CHECK(result.checkWork.vertices > 0);
}

void checkSourceGenerationWorkerStages(const NativeWidget& widget) {
    REQUIRE(widget.lastWorkerResult());
    const auto& result = *widget.lastWorkerResult();
    CHECK(result.refusal == LC_OffsetCurveRefusal::NotCacheRepresentable);
    CHECK_FALSE(result.changed);
    CHECK(result.engineRuns == 1);
    REQUIRE(result.engineStatus);
    CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
}

void observeCancelledReplies() {
    // Cover the complete terminate/reap window, not just one posted callback.
    QEventLoop loop;
    QTimer::singleShot(int(LC_OffsetWorkerClient::Deadlines::terminate +
        LC_OffsetWorkerClient::Deadlines::reap + 25), &loop, &QEventLoop::quit);
    loop.exec();
}

class Graphic final : public RS_Graphic {
public:
    using RS_Graphic::countUndoCycles;
};

std::uint64_t bits(double value) {
    std::uint64_t result;
    static_assert(sizeof(result) == sizeof(value));
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
void pointEqual(const RS_Vector& a, const RS_Vector& b) {
    CHECK(bits(a.x) == bits(b.x)); CHECK(bits(a.y) == bits(b.y));
    CHECK(bits(a.z) == bits(b.z)); CHECK(a.valid == b.valid);
}
void definitionEqual(const LC_EllipseOffsetDefinition& a, const LC_EllipseOffsetDefinition& b) {
    pointEqual(a.basis.center, b.basis.center); pointEqual(a.basis.majorP, b.basis.majorP);
    CHECK(bits(a.basis.ratio) == bits(b.basis.ratio));
    CHECK(bits(a.basis.angle1) == bits(b.basis.angle1)); CHECK(bits(a.basis.angle2) == bits(b.basis.angle2));
    CHECK(a.basis.reversed == b.basis.reversed); CHECK(a.basis.isArc == b.basis.isArc);
    CHECK(bits(a.basis.angleDegrees) == bits(b.basis.angleDegrees));
    CHECK(bits(a.basis.startAngleDegrees) == bits(b.basis.startAngleDegrees));
    CHECK(bits(a.basis.otherAngleDegrees) == bits(b.basis.otherAngleDegrees));
    CHECK(bits(a.basis.angularLength) == bits(b.basis.angularLength));
    CHECK(bits(a.distance) == bits(b.distance)); CHECK(bits(a.relTolerance) == bits(b.relTolerance));
    CHECK(a.towardCentre == b.towardCentre); CHECK(a.cacheReversed == b.cacheReversed);
}

struct Snapshot {
    LC_EllipseOffsetDefinition definition;
    RS_SplineData spline;
    std::vector<RS_Vector> grips;
    LC_OffsetCurve::OwnedTail tail;
    double tolerance;
    bool defined, consistent;
    unsigned flags, ownedFlags;
    unsigned long long id;
    RS_Layer* layer;
    RS_Pen pen;
    RS_EntityContainer* parent;
    quint32 handle;
    const RS_Vector* storage;
    std::vector<const RS_Entity*> children;
    explicit Snapshot(const LC_OffsetCurve& curve)
        : definition(curve.definition()), spline(curve.getData()), grips(curve.cachedDefinitionGrips()),
          tail(curve.unknownOwnedTail()), tolerance(curve.checkedWorldTolerance()),
          defined(curve.isDefined()), consistent(curve.isConsistent()), flags(curve.getFlags()),
          ownedFlags(curve.unknownOwnedFlags()), id(curve.getId()), layer(curve.getLayer()),
          pen(curve.getPen(false)), parent(curve.getParent()), handle(curve.sourceHandle()),
          storage(curve.getData().controlPoints.data()) {
        for (const auto* child : curve) children.push_back(child);
    }
    void geometry(const LC_OffsetCurve& curve, bool stableStorage = true) const {
        definitionEqual(curve.definition(), definition);
        CHECK(RS_Spline::geometryFingerprint(curve.getData()) == RS_Spline::geometryFingerprint(spline));
        REQUIRE(curve.getData().controlPoints.size() == spline.controlPoints.size());
        for (std::size_t i = 0; i < spline.controlPoints.size(); ++i) pointEqual(curve.getData().controlPoints[i], spline.controlPoints[i]);
        CHECK(curve.getData().knotslist == spline.knotslist); CHECK(curve.getData().weights == spline.weights);
        REQUIRE(curve.cachedDefinitionGrips().size() == grips.size());
        for (std::size_t i = 0; i < grips.size(); ++i) pointEqual(curve.cachedDefinitionGrips()[i], grips[i]);
        CHECK(bits(curve.checkedWorldTolerance()) == bits(tolerance));
        CHECK(curve.isDefined() == defined); CHECK(curve.isConsistent() == consistent);
        CHECK(curve.unknownOwnedFlags() == ownedFlags);
        REQUIRE(curve.unknownOwnedTail().size() == tail.size());
        for (std::size_t i = 0; i < tail.size(); ++i) {
            const auto& actual = curve.unknownOwnedTail()[i];
            CHECK(actual.code == tail[i].code);
            REQUIRE(actual.value.index() == tail[i].value.index());
            std::visit([&](const auto& expected) {
                using Value = std::decay_t<decltype(expected)>;
                const auto& value = std::get<Value>(actual.value);
                if constexpr (std::is_same_v<Value, RS_Vector>) pointEqual(value, expected);
                else if constexpr (std::is_same_v<Value, double>) CHECK(bits(value) == bits(expected));
                else CHECK(value == expected);
            }, tail[i].value);
        }
        if (stableStorage) {
            CHECK(curve.getData().controlPoints.data() == storage);
            REQUIRE(curve.count() == children.size());
            for (std::size_t i = 0; i < children.size(); ++i) CHECK(curve.entityAt(static_cast<int>(i)) == children[i]);
        }
    }
    void exact(const LC_OffsetCurve& curve) const {
        geometry(curve);
        CHECK(curve.getId() == id); CHECK(curve.getFlags() == flags);
        CHECK(curve.getLayer() == layer); CHECK(curve.getPen(false) == pen);
        CHECK(curve.getParent() == parent); CHECK(curve.sourceHandle() == handle);
        CHECK(curve.getUserDefVar("H-dialog") == "retained");
        REQUIRE(curve.getDrwExtData().size() == 2);
        CHECK(*curve.getDrwExtData()[0]->content.s == "FOREIGN_H_DIALOG");
        CHECK(*curve.getDrwExtData()[1]->content.s == "unchanged");
    }
};

std::unique_ptr<LC_OffsetCurve> makeArc(Graphic& graphic) {
    LC_EllipseOffsetDefinition definition;
    definition.basis = RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false};
    definition.distance = .25; definition.relTolerance = .01;
    const RS_Line cache{nullptr, RS_Vector{1.25, 0}, RS_Vector{1.25 * std::cos(.1), 1.25 * std::sin(.1)}};
    auto result = LC_OffsetCurve::adopt(cache, definition, .01);
    REQUIRE(result);
    result->setParent(&graphic); result->setLayer(graphic.getActiveLayer());
    result->setPen(RS_Pen{RS_Color{17, 31, 47}, RS2::Width11, RS2::DashLine});
    result->setSourceHandle(0x71);
    result->setUserDefVar("H-dialog", "retained");
    result->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("FOREIGN_H_DIALOG")),
                          std::make_shared<DRW_Variant>(1000, std::string("unchanged"))});
    REQUIRE(result->setOwnedExtensions(0x10, {{1000, QStringLiteral("owned")},
        {1010, RS_Vector{3, 4}}, {1040, .125}, {1070, std::int16_t{7}}}));
    return result;
}

std::unique_ptr<LC_OffsetCurve> makeDyadicRing(Graphic& graphic) {
    // Match the exact-translation fixture used by the native edit tests.
    RS_SplineData data{3, false};
    std::array<RS_Vector, 4> net{{{2, 0}, {2, 9.0/8}, {9.0/8, 2}, {0, 2}}};
    for (unsigned quadrant = 0; quadrant < 4; ++quadrant) {
        for (unsigned i = quadrant ? 1 : 0; i < 4; ++i) data.controlPoints.push_back(net[i]);
        for (auto& point : net) point = {-point.y, point.x};
    }
    for (unsigned i = 0; i <= 4; ++i)
        for (unsigned j = 0; j < (i == 0 || i == 4 ? 4u : 3u); ++j) data.knotslist.push_back(i);
    data.weights.assign(data.controlPoints.size(), 1); data.m_closedFlag = true;
    const RS_Spline cache{nullptr, data};
    LC_EllipseOffsetDefinition definition;
    definition.basis = {{0, 0}, {1, 0}, 1}; definition.distance = 1; definition.relTolerance = .01;
    auto result = LC_OffsetCurve::adopt(cache, definition, .02);
    REQUIRE(result);
    result->setParent(&graphic); result->setLayer(graphic.getActiveLayer());
    return result;
}

void key(QWidget& widget, int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, code, modifiers);
        QApplication::sendEvent(&widget, &event);
    }
}
void click(QWidget& widget) {
    widget.setFocus(Qt::MouseFocusReason);
    QPointF point(widget.rect().center());
    if (auto* checkbox = qobject_cast<QCheckBox*>(&widget)) {
        QStyleOptionButton option;
        option.initFrom(checkbox);
        point = checkbox->style()->subElementRect(QStyle::SE_CheckBoxIndicator, &option, checkbox).center();
    }
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, point, QPointF(widget.mapToGlobal(point.toPoint())), Qt::LeftButton,
            type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&widget, &event);
    }
}
void type(QLineEdit& editor, const QString& text) {
    editor.setFocus(Qt::OtherFocusReason);
    QApplication::processEvents();
    REQUIRE(editor.hasFocus());
    editor.selectAll();
    for (const auto character : text) {
        QKeyEvent event(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QApplication::sendEvent(&editor, &event);
    }
}
QLineEdit& edit(QWidget& widget, const char* name) {
    auto* result = widget.findChild<QLineEdit*>(name);
    REQUIRE(result != nullptr); return *result;
}
NativeWidget& native(LC_DlgEntityProperties& dialog) {
    auto* result = dialog.findChild<NativeWidget*>();
    REQUIRE(result != nullptr); return *result;
}
void submitInput(QWidget& widget, const char* name, const QString& value) {
    auto& editor = edit(widget, name);
    type(editor, value);
    key(editor, Qt::Key_Tab); // actual focus-out editingFinished, not a direct slot invocation
}
void enter(QWidget& widget, const char* name, const QString& value) {
    submitInput(widget, name, value);
    if (auto* offset = qobject_cast<NativeWidget*>(&widget)) awaitPreparation(*offset);
    else QApplication::processEvents();
}
void button(LC_DlgEntityProperties& dialog, QDialogButtonBox::StandardButton which) {
    auto* box = dialog.findChild<QDialogButtonBox*>("buttonBox");
    REQUIRE(box != nullptr); REQUIRE(box->button(which) != nullptr);
    click(*box->button(which));
}
void choose(QComboBox& box, int index) {
    REQUIRE(index >= 0); REQUIRE(index < box.count());
    click(box); // navigate the popup without activating intermediate entries such as Custom Colour
    auto* popup = box.view(); REQUIRE(popup != nullptr);
    key(*popup, Qt::Key_Home);
    for (int i = 0; i < index; ++i) key(*popup, Qt::Key_Down);
    key(*popup, Qt::Key_Return);
    CHECK(box.currentIndex() == index);
}

struct Fixture {
    QApplication* app = lc::test::application();
    Graphic graphic;
    lc::test::TestGraphicView view;
    std::unique_ptr<LC_OffsetCurve> curve;
    std::unique_ptr<LC_DlgEntityProperties> dialog;
    Fixture() {
        REQUIRE(app != nullptr);
        graphic.initForNewDocument(); graphic.onLoadingCompleted(); view.setDocument(&graphic);
        curve = makeArc(graphic);
    }
    void show(std::function<bool()> nativeGuard = {}) {
        dialog = std::make_unique<LC_DlgEntityProperties>(nullptr, view.getViewPort(), curve.get(),
            Input::NOTNEEDED, QString{}, 0, 0, std::move(nativeGuard));
        dialog->show(); dialog->activateWindow();
        QApplication::processEvents();
    }
};

// Exercise the real application singleton required by ModifyEntity, with the
// same isolated settings/source-resource initialization as lc_docklayout_tests.
std::unique_ptr<QC_ApplicationWindow>* windowOwner = nullptr;
class WindowCleanup final : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;
    void testRunEnded(const Catch::TestRunStats&) override {
        if (windowOwner != nullptr) windowOwner->reset();
    }
};
CATCH_REGISTER_LISTENER(WindowCleanup)
QC_ApplicationWindow& actionWindow() {
    REQUIRE(lc::test::application() != nullptr);
    REQUIRE(lc::test::SettingsIsolation::isActive());
    static const bool initialized = [] {
        qApp->setQuitOnLastWindowClosed(false);
        RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
        RS_SYSTEM->init("LibreCAD", "3.0", "librecad", QString(LIBRECAD_SOURCE_DIR) + "/unix");
        QSettings settings;
        settings.setValue("Startup/FirstLoad", true);
        settings.setValue("Defaults/AutoBackupDocument", false);
        settings.setValue("Paths/OtherSettingsDir", lc::test::SettingsIsolation::directory());
        return true;
    }();
    (void)initialized;
    windowOwner = &QC_ApplicationWindow::getAppWindow();
    return **windowOwner;
}

class Context final : public LC_ActionContext {
public:
    QStringList messages;
    void commandMessage(const QString& message) override { messages.append(message); }
    std::unique_ptr<LC_ActionInteractivePickPosition> picker;
    void setCurrentAction(RS2::ActionType type, void*) override {
        REQUIRE(type == RS2::ActionInteractivePickPoint);
        picker = std::make_unique<LC_ActionInteractivePickPosition>(this, type);
        picker->init(0);
        QTimer::singleShot(0, picker.get(), [this] {
            RS_CoordinateEvent position(RS_Vector{2, -3});
            picker->coordinateEvent(&position); // actual picker stores the WCS result and requests reopen
        });
    }
};
class Action final : public LC_ActionModifyEntity {
public:
    explicit Action(LC_ActionContext* context) : LC_ActionModifyEntity(context) {}
    std::function<void()> beforeNativeCommit;
    void start(RS_Entity* entity) {
        doInitWithContextEntity(entity, RS_Vector{0, 0});
        init(ShowDialog); // real delayed editor, trigger and document batch
    }
protected:
    bool doTriggerModifications(LC_DocumentModificationBatch& batch) override {
        if (getStatus() == InEditing && beforeNativeCommit) beforeNativeCommit();
        return LC_ActionModifyEntity::doTriggerModifications(batch);
    }
};

struct ActionFixture {
    QApplication* app = lc::test::application();
    QC_ApplicationWindow& window = actionWindow();
    Graphic graphic;
    lc::test::TestGraphicView view;
    Context context;
    std::unique_ptr<Action> action;
    LC_OffsetCurve* original = nullptr;
    ActionFixture() {
        graphic.initForNewDocument(); graphic.onLoadingCompleted(); view.setDocument(&graphic);
        context.setDocumentAndView(&graphic, &view);
        auto curve = makeArc(graphic); original = curve.release(); graphic.addEntity(original);
        graphic.setModified(false);
        action = std::make_unique<Action>(&context);
    }
    void drive(const std::function<void(LC_DlgEntityProperties&, unsigned)>& script) {
        QEventLoop loop;
        QTimer poll, timeout;
        QPointer<LC_DlgEntityProperties> handled;
        unsigned openings = 0;
        bool expired = false;
        std::exception_ptr exception;
        poll.setInterval(5);
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            auto* dialog = qobject_cast<LC_DlgEntityProperties*>(QApplication::activeModalWidget());
            if (dialog != nullptr && dialog != handled) {
                dialog->activateWindow();
                if (!dialog->isActiveWindow()) return;
                handled = dialog;
                try { script(*dialog, ++openings); }
                catch (...) { exception = std::current_exception(); dialog->reject(); }
            }
            if (openings && action->mayBeTerminatedExternally() && QApplication::activeModalWidget() == nullptr)
                loop.quit();
        });
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
            expired = true;
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
            loop.quit();
        });
        poll.start(); timeout.start(preparationWatchdogMs);
        action->start(original);
        loop.exec();
        poll.stop(); timeout.stop();
        if (exception) std::rethrow_exception(exception);
        REQUIRE_FALSE(expired); REQUIRE(openings > 0);
    }
    LC_OffsetCurve& current() {
        LC_OffsetCurve* result = nullptr;
        for (auto* entity : graphic) if (!entity->isDeleted() && entity->rtti() == RS2::EntityOffsetCurve) {
            REQUIRE(result == nullptr); result = static_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(result != nullptr); return *result;
    }
};
}

namespace {
std::string dialogUndoHistory(const Graphic& graphic) {
    std::ostringstream out;
    out << static_cast<const RS_Undo&>(graphic);
    return out.str();
}
std::weak_ptr<DRW_Variant> cloneOnlyWitness(NativeWidget& widget) {
    auto* clone = const_cast<LC_OffsetCurve*>(widget.editedEntity());
    REQUIRE(clone);
    auto data = clone->getDrwExtData();
    data.push_back(std::make_shared<DRW_Variant>(1001, std::string("H_DIALOG_CLONE_ONLY")));
    auto witness = std::make_shared<DRW_Variant>(1000, std::string("staged-only"));
    data.push_back(witness);
    clone->setDrwExtData(data);
    return witness;
}
void queueNativeAccept(LC_DlgEntityProperties& dialog, std::exception_ptr& error,
    std::function<void()> mutation) {
    const QPointer<LC_DlgEntityProperties> live(&dialog);
    QTimer::singleShot(0, &dialog, [live, &error, mutation = std::move(mutation)] {
        if (!live) return;
        try {
            mutation();
            button(*live, QDialogButtonBox::Ok);
        } catch (...) {
            error = std::current_exception();
            if (live) live->reject();
        }
    });
}
RS_Line* makePendingRedo(ActionFixture& fixture) {
    auto* marker = new RS_Line(&fixture.graphic, RS_Vector{-2, 0}, RS_Vector{-1, 0});
    REQUIRE(fixture.graphic.undoableModify(fixture.view.getViewPort(), [&](LC_DocumentModificationBatch& batch) {
        batch.add(marker); return true;
    }));
    REQUIRE(fixture.graphic.undo());
    REQUIRE(marker->isDeleted());
    fixture.graphic.setModified(false);
    return marker;
}
}

namespace {
auto r03Metadata(const LC_OffsetCurve& curve) {
    return std::make_tuple(curve.sourceHandle(), curve.lineage(), curve.ownerLineage(),
        curve.xDictHandle(), curve.materialHandle(), curve.plotStyleHandle(), curve.shadowMode(),
        curve.shadowHandle(), curve.fullVisualStyleHandle(), curve.faceVisualStyleHandle(),
        curve.edgeVisualStyleHandle());
}
void r03Pen(const RS_Pen& actual, const RS_Pen& expected) {
    CHECK(actual == expected); CHECK(actual.getFlags() == expected.getFlags());
    CHECK(actual.getLineTypeId() == expected.getLineTypeId());
    CHECK(bits(actual.getScreenWidth()) == bits(expected.getScreenWidth()));
    CHECK(bits(actual.getAlpha()) == bits(expected.getAlpha()));
    CHECK(bits(actual.dashOffset()) == bits(expected.dashOffset()));
    CHECK(actual.getColor().colorName() == expected.getColor().colorName());
}
/** Independent getter observations AFTER the late edit, before Accept. */
struct R03LastEdit {
    Snapshot geometry;
    decltype(r03Metadata(std::declval<const LC_OffsetCurve&>())) metadata;
    std::vector<quint32> reactors;
    std::vector<std::pair<QString, QString>> variables;
    RS_Vector start, end;
    unsigned childFlags;
    RS_Pen childPen;
    RS_Layer* childLayer;
    explicit R03LastEdit(const LC_OffsetCurve& curve)
        : geometry(curve), metadata(r03Metadata(curve)), reactors(curve.reactorHandles()),
          start(curve.entityAt(0)->getStartpoint()), end(curve.entityAt(0)->getEndpoint()),
          childFlags(curve.entityAt(0)->getFlags()), childPen(curve.entityAt(0)->getPen(false)),
          childLayer(curve.entityAt(0)->getLayer(false)) {
        for (const auto& key : curve.getAllKeys()) variables.emplace_back(key, curve.getUserDefVar(key));
    }
    void check(const LC_OffsetCurve& curve) const {
        geometry.geometry(curve);
        CHECK(curve.getId() == geometry.id); CHECK(curve.getFlags() == geometry.flags);
        CHECK(curve.getLayer() == geometry.layer); r03Pen(curve.getPen(false), geometry.pen);
        CHECK(r03Metadata(curve) == metadata); CHECK(curve.reactorHandles() == reactors);
        REQUIRE(curve.userDefVarCount() == variables.size());
        for (const auto& variable : variables) CHECK(curve.getUserDefVar(variable.first) == variable.second);
        CHECK(curve.entityAt(0)->getFlags() == childFlags);
        r03Pen(curve.entityAt(0)->getPen(false), childPen);
        CHECK(curve.entityAt(0)->getLayer(false) == childLayer);
        pointEqual(curve.entityAt(0)->getStartpoint(), start); pointEqual(curve.entityAt(0)->getEndpoint(), end);
    }
};
}

// Lifetime controls run the real delayed editor and nested QDialog::exec loop.
namespace {
class LifetimeAction final : public LC_ActionModifyEntity {
public:
    explicit LifetimeAction(Context& context, unsigned& callbacks)
        : LC_ActionModifyEntity(&context), m_callbacks(callbacks) {}
    void prime(RS_Entity* entity) { doInitWithContextEntity(entity, {0, 0}); }
    void start(RS_Entity* entity) { prime(entity); init(ShowDialog); }
    void onLateRequestCompleted(bool skip) override {
        ++m_callbacks;
        LC_ActionModifyEntity::onLateRequestCompleted(skip);
    }
private:
    unsigned& m_callbacks;
};

struct ModalLifetimeFixture {
    QApplication* app = lc::test::application();
    QC_ApplicationWindow& window = actionWindow();
    std::unique_ptr<Graphic> drawing = std::make_unique<Graphic>();
    Graphic fallback;
    lc::test::TestGraphicView view;
    Context context;
    unsigned callbacks = 0;
    int listenersBeforeAction = 0;
    LC_OffsetCurve* original = nullptr;
    std::unique_ptr<LifetimeAction> action;
    ModalLifetimeFixture() {
        REQUIRE(app);
        drawing->initForNewDocument(); drawing->onLoadingCompleted();
        fallback.initForNewDocument(); fallback.onLoadingCompleted(); fallback.setModified(false);
        view.setDocument(drawing.get()); context.setDocumentAndView(drawing.get(), &view);
        auto curve = makeArc(*drawing); original = curve.release(); drawing->addEntity(original);
        drawing->setModified(false);
        listenersBeforeAction = drawing->getSelection()->listenerCount();
        action = std::make_unique<LifetimeAction>(context, callbacks);
    }
    void restoreContext() {
        // setDocument(nullptr) is not a supported viewport operation.
        view.setDocument(&fallback); context.setDocumentAndView(&fallback, &view);
    }
    ~ModalLifetimeFixture() {
        restoreContext();
        action.reset();
        view.beginClose();
    }
};

void observeModalLifetime(const std::function<void()>& start,
    const std::function<void(LC_DlgEntityProperties&)>& queuedOperation) {
    QEventLoop loop;
    QTimer poll, timeout;
    QPointer<LC_DlgEntityProperties> modal;
    bool opened = false, expired = false;
    std::exception_ptr error;
    poll.setInterval(5);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        auto* dialog = qobject_cast<LC_DlgEntityProperties*>(QApplication::activeModalWidget());
        if (dialog && !opened) {
            dialog->activateWindow();
            if (!dialog->isActiveWindow()) return;
            opened = true; modal = dialog;
            QTimer::singleShot(0, &loop, [&, live = modal] {
                try {
                    REQUIRE(live);
                    REQUIRE(QApplication::activeModalWidget() == live.data());
                    queuedOperation(*live);
                } catch (...) {
                    error = std::current_exception();
                    if (live) live->reject();
                }
            });
        }
        if (opened && modal.isNull() && !QApplication::activeModalWidget()) loop.quit();
    });
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        expired = true;
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
        loop.quit();
    });
    poll.start(); timeout.start(3000);
    start(); loop.exec();
    poll.stop(); timeout.stop();
    if (error) std::rethrow_exception(error);
    REQUIRE_FALSE(expired); REQUIRE(opened); REQUIRE(modal.isNull());
}

// Wait beyond the 20ms delayed-opening timer; an unexpected dialog is rejected so
// this negative control cannot hang the test process.
bool modalOpensDuringDelay(const std::function<void()>& start) {
    QEventLoop loop;
    QTimer poll, timeout;
    bool opened = false;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            opened = true; dialog->reject();
        }
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start(5); timeout.setSingleShot(true); timeout.start(80);
    start(); loop.exec();
    return opened;
}
}

// These controls cover the base-init context route and reuse after an ordinary dialog.
namespace {
class ReusableDialogAction final : public LC_ActionModifyEntity {
public:
    explicit ReusableDialogAction(Context& context) : LC_ActionModifyEntity(&context) {}
    void begin() { init(InitialActionStatus); }
    void pick(const RS_Vector& point) {
        auto event = lc::test::eventAt(point.x, point.y);
        onMouseLeftButtonRelease(ShowDialog, &event);
    }
};

struct OrdinaryCloneObservations {
    unsigned cloned = 0, destroyed = 0;
    RS_Line* liveClone = nullptr;
};
class ObservedDialogLine final : public RS_Line {
public:
    ObservedDialogLine(Graphic& document, OrdinaryCloneObservations& observations)
        : RS_Line(&document, {10, 0}, {11, 0}), m_observations(observations) {
        setLayer(document.getActiveLayer());
    }
    RS_Entity* clone() const override {
        auto* result = new ObservedDialogLine(*this);
        result->m_isClone = true;
        ++m_observations.cloned;
        m_observations.liveClone = result;
        return result;
    }
    ~ObservedDialogLine() override {
        if (m_isClone) {
            ++m_observations.destroyed;
            if (m_observations.liveClone == this) m_observations.liveClone = nullptr;
        }
    }
private:
    OrdinaryCloneObservations& m_observations;
    bool m_isClone = false;
};
}

namespace {
class GuardCompletionRequestor final : public QObject, public LC_LateCompletionRequestor {
public:
    explicit GuardCompletionRequestor(unsigned& callbacks) : m_callbacks(callbacks) {}
    void onLateRequestCompleted(bool) override { ++m_callbacks; }
private:
    unsigned& m_callbacks;
};

enum class EditorGuardStage { Initial, Final, Late };
enum class EditorGuardMutation { Cancel, DestroyEditor, DestroyRequestor };

void exerciseEditorGuardReentry(EditorGuardStage stage, EditorGuardMutation mutation,
    bool guardResult, bool acceptedOrSkipped = false) {
    Fixture f;
    Context context;
    context.setDocumentAndView(&f.graphic, &f.view);
    const Snapshot before(*f.curve);
    unsigned callbacks = 0, unrelatedCallbacks = 0;
    auto requestor = std::make_unique<GuardCompletionRequestor>(callbacks);
    GuardCompletionRequestor unrelated(unrelatedCallbacks);
    QPointer<LC_EntityPropertiesEditor> editor = new LC_EntityPropertiesEditor(&context, requestor.get());
    editor->setParent(requestor.get());
    auto session = std::make_shared<LC_EntityPropertiesEditSession>();
    session->entity.reset(f.curve->clone());
    REQUIRE(session->entity);
    auto token = std::make_shared<unsigned>(1);
    const std::weak_ptr<unsigned> captureLifetime(token);
    bool armed = stage != EditorGuardStage::Final;
    bool guardReturned = false, captureRetained = false;
    unsigned guardCalls = 0, mutations = 0;
    const auto input = context.getInteractiveInputInfo();
    const auto clearInput = qScopeGuard([&] {
        input->requestor = nullptr; input->state = Input::NONE;
    });
    const auto start = [&] {
        editor->editEntity(nullptr, session->entity.get(), f.view.getViewPort(),
            [&, keep = std::move(token)] {
                ++guardCalls;
                if (!armed) return true;
                ++mutations;
                switch (mutation) {
                case EditorGuardMutation::Cancel: editor->cancelGuardedEdit(); break;
                case EditorGuardMutation::DestroyEditor: delete editor.data(); break;
                case EditorGuardMutation::DestroyRequestor: requestor.reset(); break;
                }
                // The executing callable must survive clearing its owning editor's guard.
                captureRetained = !captureLifetime.expired() && *keep == 1;
                guardReturned = true;
                return guardResult;
            }, session);
    };
    if (stage == EditorGuardStage::Final) {
        observeModalLifetime(start, [&](LC_DlgEntityProperties& dialog) {
            REQUIRE(guardCalls == 1);
            armed = true;
            if (acceptedOrSkipped) dialog.accept();
            else dialog.reject();
        });
    } else {
        CHECK_FALSE(modalOpensDuringDelay([&] {
            start();
            if (stage == EditorGuardStage::Late) {
                // Cancellation must not clear another live requestor's input state.
                input->requestor = &unrelated; input->state = Input::REQUESTED;
                editor->onLateRequestCompleted(acceptedOrSkipped);
            }
        }));
    }
    CHECK(guardCalls == (stage == EditorGuardStage::Final ? 2u : 1u));
    CHECK(mutations == 1); CHECK(guardReturned); CHECK(captureRetained);
    CHECK(captureLifetime.expired());
    CHECK(editor.isNull() == (mutation != EditorGuardMutation::Cancel));
    CHECK(bool(requestor) == (mutation != EditorGuardMutation::DestroyRequestor));
    CHECK(callbacks == 0); CHECK(unrelatedCallbacks == 0);
    if (stage == EditorGuardStage::Late) {
        CHECK(input->requestor == &unrelated); CHECK(input->state == Input::REQUESTED);
    }
    before.exact(*f.curve);
    CHECK(f.graphic.countUndoCycles() == 0);
}
}

#endif
