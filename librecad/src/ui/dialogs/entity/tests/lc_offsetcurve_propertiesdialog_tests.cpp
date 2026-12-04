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

TEST_CASE("Native properties dialog constructs without control net edits or geometry work",
          "[gui][dialog][offsetcurve]") {
    Fixture f; const Snapshot before(*f.curve); f.show();
    auto& widget = native(*f.dialog);
    CHECK(widget.editAttemptCount() == 0); CHECK_FALSE(widget.lastEditResult());
    CHECK_FALSE(widget.lastWorkerResult());
    CHECK_FALSE(widget.isPreparing());
    CHECK(widget.findChildren<QLineEdit*>().size() == 8);
    CHECK(widget.findChild<QTableWidget*>() == nullptr);
    CHECK(widget.findChild<QLabel*>("lRefusal")->wordWrap());
    CHECK(widget.findChild<QLabel*>("lState")->text() == "Defined");
    before.exact(*f.curve);
}

TEST_CASE("Offset properties retains readable controls on initial show and resize",
          "[gui][dialog][offsetcurve][layout]") {
    Fixture f; f.show();
    auto& widget = native(*f.dialog);
    auto* group = widget.findChild<QGroupBox*>("gbDefinition");
    REQUIRE(group != nullptr);
    auto* source = group->findChild<QComboBox*>("cbSource");
    auto* select = group->findChild<QToolButton*>("tbSelectSource");
    REQUIRE(source != nullptr); REQUIRE(select != nullptr);
    const auto checkLayout = [&] {
        for (auto* label : group->findChildren<QLabel*>()) {
            if (!label->buddy() || !label->isVisible()) continue;
            INFO(label->objectName().toStdString());
            CHECK(label->width() >= label->sizeHint().width());
            CHECK(label->geometry().right() < label->buddy()->geometry().left());
            CHECK(group->rect().contains(label->geometry()));
        }
        CHECK(source->width() >= source->fontMetrics().horizontalAdvance(QStringLiteral("Ellipse 12345")));
        CHECK(select->width() >= select->sizeHint().width());
        CHECK(group->rect().contains(select->geometry()));
        for (auto* editor : group->findChildren<QLineEdit*>()) {
            if (!editor->isVisible()) continue;
            INFO(editor->objectName().toStdString());
            CHECK(editor->width() >= editor->fontMetrics().horizontalAdvance(QStringLiteral("-123456.123456")));
            CHECK(group->rect().contains(editor->geometry()));
        }
    };
    checkLayout();
    f.dialog->resize(1, 1);
    QApplication::processEvents();
    checkLayout();
}

TEST_CASE("Native dialog real field completion edits every source and offset scalar once",
          "[gui][dialog][offsetcurve][fields]") {
    struct Case { const char* name; const char* input; };
    for (const auto& test : {Case{"leDistance", ".3"}, Case{"leCenterX", "2"}, Case{"leCenterY", "-3"},
                            Case{"leMajor", "1.25"}, Case{"leMinor", ".875"}, Case{"leRotation", "15"},
                            Case{"leAngle1", "1"}, Case{"leAngle2", "7"}}) {
        CAPTURE(test.name);
        Fixture f; f.show(); auto& widget = native(*f.dialog);
        enter(widget, test.name, test.input);
        REQUIRE(widget.lastEditResult()); const auto& result = *widget.lastEditResult();
        REQUIRE(result); CHECK(result.changed); CHECK(result.engineRuns <= 1);
        CHECK(widget.editAttemptCount() == 1); CHECK(f.curve->hasEditableDefinition());
        if (std::string(test.name).find("Center") == std::string::npos) {
            CHECK(result.engineRuns == 1); REQUIRE(result.engineStatus); REQUIRE(result.checkReason);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            CHECK(*result.checkReason == LC_OffsetCheckResult::Reason::None);
            CHECK(result.checkWork.cacheSpans > 0); CHECK(result.checkWork.vertices > 0);
        }
        const auto& definition = f.curve->definition();
        const std::string field = test.name;
        if (field == "leDistance") CHECK(definition.distance == .3);
        if (field == "leCenterX") CHECK(definition.basis.center.x == 2);
        if (field == "leCenterY") CHECK(definition.basis.center.y == -3);
        if (field == "leMajor") CHECK(definition.basis.majorP.magnitude() == Catch::Approx(1.25));
        if (field == "leMinor") CHECK(definition.basis.ratio == Catch::Approx(.875));
        if (field == "leRotation") CHECK(definition.basis.majorP.angle() == Catch::Approx(RS_Math::deg2rad(15.)));
        if (field == "leAngle1") CHECK(definition.basis.angle1 == Catch::Approx(RS_Math::deg2rad(1.)));
        if (field == "leAngle2") CHECK(definition.basis.angle2 == Catch::Approx(RS_Math::deg2rad(7.)));
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
    }
}

TEST_CASE("Native dialog side and reversed traversal use checked single edits",
          "[gui][dialog][offsetcurve][fields]") {
    for (const auto* name : {"cbTowardCentre", "cbReversed"}) {
        Fixture f; f.show(); auto& widget = native(*f.dialog);
        auto* box = widget.findChild<QCheckBox*>(name); REQUIRE(box);
        click(*box);
        REQUIRE(widget.isPreparing());
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 1);
        CHECK(widget.editAttemptCount() == 1); CHECK(f.curve->hasEditableDefinition());
        if (std::string(name) == "cbTowardCentre") CHECK(f.curve->definition().towardCentre);
        else {
            CHECK(f.curve->definition().basis.reversed);
            CHECK(f.curve->definition().basis.angle1 == .1);
            CHECK(f.curve->definition().basis.angle2 == 0);
        }
    }
}

TEST_CASE("Native dialog refusal and invalid expressions restore exact clone state",
          "[gui][dialog][offsetcurve][refusal]") {
    for (const auto* input : {"0", "-1", "not_a_number("}) {
        CAPTURE(input);
        Fixture f; f.show(); auto& widget = native(*f.dialog);
        const Snapshot before(*f.curve); const auto text = edit(widget, "leDistance").text();
        QGuiApplication::setOverrideCursor(Qt::CrossCursor);
        const auto restoreCursor = qScopeGuard([] { QGuiApplication::restoreOverrideCursor(); });
        submitInput(widget, "leDistance", input);
        CHECK_FALSE(widget.isPreparing());
        CHECK_FALSE(widget.lastWorkerResult());
        REQUIRE(QGuiApplication::overrideCursor()); CHECK(QGuiApplication::overrideCursor()->shape() == Qt::CrossCursor);
        before.exact(*f.curve);
        CHECK(edit(widget, "leDistance").text() == text);
        CHECK_FALSE(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
        if (std::string(input) != "not_a_number(") {
            REQUIRE(widget.lastEditResult());
            CHECK(widget.lastEditResult()->refusal == LC_OffsetCurveRefusal::InvalidInput);
            CHECK(widget.lastEditResult()->engineRuns == 0);
        }
        else { CHECK_FALSE(widget.lastEditResult()); CHECK(widget.editAttemptCount() == 0); }
    }
}

TEST_CASE("Native dialog bounded producer and checker refusals preserve accounting and restore",
          "[gui][dialog][offsetcurve][limits]") {
    for (bool checker : {false, true}) {
        Fixture f;
        const RS_Ellipse source{&f.graphic, RS_EllipseData{{0, 0}, {5, 0}, 1}};
        auto whole = LC_OffsetCurve::create(source, 1, false, {}, 1e-4);
        REQUIRE(whole); f.curve = std::move(whole.entity); f.show();
        auto& widget = native(*f.dialog);
        const Snapshot before(*f.curve);
        auto limits = LC_OffsetCurveUI::sheetLimits();
        if (checker) limits.checkLimits.maxCacheSpans = 1; else limits.maxSamples = 1;
        widget.setEditLimits(limits);
        enter(widget, "leDistance", "2");
        REQUIRE(widget.lastEditResult()); const auto& result = *widget.lastEditResult();
        CHECK_FALSE(result); CHECK(result.engineRuns == 1); CHECK(widget.editAttemptCount() == 1);
        REQUIRE(result.engineStatus);
        if (checker) {
            CHECK(result.refusal == LC_OffsetCurveRefusal::CheckFailed);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
            REQUIRE(result.checkReason); CHECK(*result.checkReason == LC_OffsetCheckResult::Reason::LimitExceeded);
        }
        else {
            CHECK(result.refusal == LC_OffsetCurveRefusal::Engine);
            CHECK(*result.engineStatus == LC_CurveOffsetStatus::LimitExceeded); CHECK_FALSE(result.checkReason);
        }
        before.geometry(*f.curve);
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains("bounded"));
    }
}

TEST_CASE("Native dialog untouched rounded and equivalent exact values do not regenerate",
          "[gui][dialog][offsetcurve][noop]") {
    Fixture f;
    REQUIRE(f.curve->setDistance(.251234567890123));
    f.show(); auto& widget = native(*f.dialog); const Snapshot before(*f.curve);
    for (const auto* name : {"leDistance", "leCenterX", "leCenterY", "leMajor", "leMinor",
                             "leRotation", "leAngle1", "leAngle2"}) {
        auto& editor = edit(widget, name);
        editor.setFocus(); key(editor, Qt::Key_Tab);
    }
    CHECK(widget.editAttemptCount() == 0); before.exact(*f.curve);
    const auto shown = edit(widget, "leDistance").text();
    submitInput(widget, "leDistance", shown); // explicitly typing the rounded display is still unchanged
    CHECK_FALSE(widget.isPreparing());
    CHECK(widget.editAttemptCount() == 0); before.exact(*f.curve);
    submitInput(widget, "leDistance", ".251234567890123+0");
    CHECK_FALSE(widget.isPreparing());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK_FALSE(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 0);
    CHECK_FALSE(widget.lastWorkerResult());
    before.exact(*f.curve);
}

TEST_CASE("Native offset properties resolve, replace, and select a source ellipse",
          "[gui][dialog][offsetcurve][source]") {
    Fixture f;
    auto* matched = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(matched);
    RS_EllipseData replacementData{{10, 2}, {2, 0}, .75, .2, 1.1, false};
    auto* replacement = new RS_Ellipse(nullptr, replacementData);
    f.graphic.addEntity(replacement);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(sourceBox != nullptr);
    REQUIRE(sourceBox->currentData().isValid());
    CHECK(sourceBox->currentData().toULongLong() == matched->getId());

    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(selectSource != nullptr);
    CHECK_FALSE(matched->getFlag(RS2::FlagSelected));
    click(*selectSource);
    CHECK(matched->getFlag(RS2::FlagSelected));

    int replacementIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == replacement->getId()) replacementIndex = i;
    REQUIRE(replacementIndex >= 0);
    sourceBox->setCurrentIndex(replacementIndex);
    awaitPreparation(widget);
    CHECK(clone->definition().basis.center.x == replacementData.center.x);
    CHECK(clone->definition().basis.center.y == replacementData.center.y);
    CHECK(clone->definition().basis.majorP.x == replacementData.majorP.x);
    CHECK(clone->definition().basis.ratio == replacementData.ratio);
    CHECK(f.curve->definition().basis.center.x == 0);
    CHECK(sourceBox->currentData().toULongLong() == replacement->getId());
}

TEST_CASE("Source picker excludes the edited offset but retains other offsets",
          "[gui][dialog][offsetcurve][source][self-source]") {
    for (bool incremental : {false, true}) for (bool cloneMode : {false, true}) {
        CAPTURE(incremental, cloneMode);
        Fixture f; requireNativeHelper();
        auto first = makeArc(f.graphic), second = makeArc(f.graphic);
        auto* edited = first.release();
        auto* other = second.release();
        f.graphic.addEntity(edited);
        f.graphic.addEntity(other);
        if (incremental) for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
        const Snapshot before(*edited);
        std::unique_ptr<LC_OffsetCurve> clone;
        std::unique_ptr<NativeWidget> standalone;
        std::unique_ptr<LC_DlgEntityProperties> dialog;
        NativeWidget* widget = nullptr;
        if (cloneMode) {
            clone.reset(static_cast<LC_OffsetCurve*>(edited->clone()));
            dialog = std::make_unique<LC_DlgEntityProperties>(nullptr, f.view.getViewPort(), clone.get(),
                Input::NOTNEEDED, QString{}, 0, 0, std::function<bool()>{}, edited->getId());
            widget = dialog->findChild<NativeWidget*>();
        } else {
            standalone = std::make_unique<NativeWidget>();
            widget = standalone.get();
            widget->setGraphicViewport(f.view.getViewPort());
            widget->setEntity(edited);
        }
        REQUIRE(widget);
        auto* type = widget->findChild<QComboBox*>("cbSourceType");
        auto* source = widget->findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
        if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
        CHECK(source->findData(QVariant::fromValue<qulonglong>(edited->getId())) < 0);
        CHECK(source->findData(QVariant::fromValue<qulonglong>(other->getId())) >= 0);
        source->addItem(QStringLiteral("Injected self"), QVariant::fromValue<qulonglong>(edited->getId()));
        source->setCurrentIndex(source->count() - 1);
        CHECK(widget->editAttemptCount() == 0);
        if (cloneMode) {
            const int otherIndex = source->findData(QVariant::fromValue<qulonglong>(other->getId()));
            REQUIRE(otherIndex >= 0);
            source->setCurrentIndex(otherIndex);
            REQUIRE(widget->isPreparing());
            const bool settled = pollEventsUntil([&] { return !widget->isPreparing(); },
                static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
            INFO("Worker refusal: " << widget->findChild<QLabel*>("lRefusal")->text().toStdString());
            REQUIRE(settled);
            REQUIRE(widget->lastEditResult()); REQUIRE(*widget->lastEditResult());
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Spline);
            if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
            CHECK(source->currentData().toULongLong() == other->getId());
        }
        before.exact(*edited);
        widget->setEntity(nullptr);
    }
}

TEST_CASE("Modify properties excludes its document original from source choices",
          "[gui][dialog][offsetcurve][source][self-source][action]") {
    for (bool incremental : {false, true}) {
        CAPTURE(incremental);
        ActionFixture f;
        auto other = makeArc(f.graphic);
        auto* otherEntity = other.release();
        f.graphic.addEntity(otherEntity);
        if (incremental) for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
        const Snapshot before(*f.original);
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
            auto& widget = native(dialog);
            auto* type = widget.findChild<QComboBox*>("cbSourceType");
            auto* source = widget.findChild<QComboBox*>("cbSource");
            REQUIRE(type); REQUIRE(source);
            type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
            if (incremental) REQUIRE(pollEventsUntil([&] { return source->isEnabled(); }));
            CHECK(source->findData(QVariant::fromValue<qulonglong>(f.original->getId())) < 0);
            CHECK(source->findData(QVariant::fromValue<qulonglong>(otherEntity->getId())) >= 0);
            CHECK(widget.editAttemptCount() == 0);
            button(dialog, QDialogButtonBox::Cancel);
        });
        before.exact(*f.original);
    }
}

TEST_CASE("Modify properties publishes another offset source with undo and redo",
          "[gui][dialog][offsetcurve][source][self-source][action][undo]") {
    ActionFixture f; requireNativeHelper();
    auto replacement = makeArc(f.graphic);
    auto* other = replacement.release();
    f.graphic.addEntity(other);
    const Snapshot before(*f.original), otherBefore(*other);
    const auto otherGeometry = LC_OffsetSourceGeometry::capture(*other);
    REQUIRE(otherGeometry);
    const auto encoded = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*otherGeometry);
    REQUIRE(encoded);
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
        auto& widget = native(dialog);
        auto* type = widget.findChild<QComboBox*>("cbSourceType");
        auto* source = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline)));
        CHECK(source->findData(QVariant::fromValue<qulonglong>(f.original->getId())) < 0);
        const int index = source->findData(QVariant::fromValue<qulonglong>(other->getId()));
        REQUIRE(index >= 0);
        source->setCurrentIndex(index);
        REQUIRE(widget.isPreparing());
        const bool settled = pollEventsUntil([&] { return !widget.isPreparing(); },
            static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
        INFO("Worker refusal: " << widget.findChild<QLabel*>("lRefusal")->text().toStdString());
        REQUIRE(settled);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        REQUIRE(widget.editedEntity()->sourceDefinition());
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  widget.editedEntity()->sourceDefinition()->source) == encoded);
        before.exact(*f.original);
        otherBefore.exact(*other);
        button(dialog, QDialogButtonBox::Ok);
    });
    LC_OffsetCurve* committed = nullptr;
    for (auto* entity : f.graphic) {
        if (!entity->isDeleted() && entity != other && entity->rtti() == RS2::EntityOffsetCurve) {
            REQUIRE(committed == nullptr);
            committed = static_cast<LC_OffsetCurve*>(entity);
        }
    }
    REQUIRE(committed); CHECK(committed != f.original);
    REQUIRE(committed->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(committed->sourceDefinition()->source) == encoded);
    CHECK(f.graphic.countUndoCycles() == 1);
    otherBefore.exact(*other);
    REQUIRE(f.graphic.undo()); CHECK_FALSE(f.original->isDeleted()); CHECK(committed->isDeleted());
    before.geometry(*f.original, false); otherBefore.exact(*other);
    REQUIRE(f.graphic.redo()); CHECK(f.original->isDeleted()); CHECK_FALSE(committed->isDeleted());
    REQUIRE(committed->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(committed->sourceDefinition()->source) == encoded);
    otherBefore.exact(*other);
}

TEST_CASE("Exported source-picker drawing reopens with resolvable source candidates",
          "[gui][dialog][offsetcurve][source][visible-fixture]") {
    REQUIRE(lc::test::application() != nullptr);
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::OutputDirectory output{"offset-source-picker-visible"};

    Graphic drawing;
    drawing.initForNewDocument();
    const RS_EllipseData sourceData{{0, 0}, {10, 0}, 0.7, 0.1, 1.2, false};
    auto* originalSource = new RS_Ellipse(&drawing, sourceData);
    drawing.addEntity(originalSource);
    RS_Ellipse sourceForOffset{nullptr, sourceData};
    auto created = LC_OffsetCurve::create(sourceForOffset, 0.5, false, {}, 1e-4);
    REQUIRE(created);
    drawing.addEntity(created.entity.release());
    auto* alternateEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{18, 3}, {5, 0}, 0.8, 0.2, 1.4, false});
    drawing.addEntity(alternateEllipse);
    auto* alternateLine = new RS_Line(nullptr, RS_LineData{{-8, -4}, {-2, -4}});
    drawing.addEntity(alternateLine);

    const auto file = output.file("source-picker-visible.dxf");
    REQUIRE(lc::test::exportDrawing(drawing, file, RS2::FormatDXFRW2018));

    Graphic reopened;
    reopened.initForNewDocument();
    REQUIRE(lc::test::importDrawing(reopened, file, RS2::FormatDXFRW2018));
    reopened.onLoadingCompleted();
    LC_OffsetCurve* importedOffset = nullptr;
    RS_Ellipse* importedSource = nullptr;
    RS_Line* importedLine = nullptr;
    for (RS_Entity* entity : reopened) {
        if (entity->isDeleted()) continue;
        if (entity->rtti() == RS2::EntityOffsetCurve) {
            REQUIRE(importedOffset == nullptr);
            importedOffset = dynamic_cast<LC_OffsetCurve*>(entity);
        } else if (auto* ellipse = dynamic_cast<RS_Ellipse*>(entity)) {
            if (ellipse->getData().center == sourceData.center &&
                ellipse->getData().majorP == sourceData.majorP &&
                ellipse->getData().ratio == sourceData.ratio &&
                ellipse->getData().angle1 == sourceData.angle1 &&
                ellipse->getData().angle2 == sourceData.angle2) importedSource = ellipse;
        } else if (auto* line = dynamic_cast<RS_Line*>(entity)) {
            if (line->getStartpoint() == RS_Vector{-8, -4} &&
                line->getEndpoint() == RS_Vector{-2, -4}) importedLine = line;
        }
    }
    REQUIRE(importedOffset);
    REQUIRE(importedSource);
    REQUIRE(importedLine);

    lc::test::TestGraphicView view;
    view.setDocument(&reopened);
    std::unique_ptr<LC_OffsetCurve> editable(
        static_cast<LC_OffsetCurve*>(importedOffset->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(view.getViewPort());
    widget.setEntity(editable.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(sourceBox->currentData().isValid());
    CHECK(sourceBox->currentData().toULongLong() == importedSource->getId());
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(selectSource);
    CHECK(selectSource->isEnabled());

    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    const auto originalCache = RS_Spline::geometryFingerprint(editable->getData());
    const auto originalBasis = editable->definition().basis;
    typeBox->setCurrentIndex(lineType);
    CHECK_FALSE(editable->sourceDefinition());
    CHECK(RS_Spline::geometryFingerprint(editable->getData()) == originalCache);
    CHECK(editable->definition().basis.center == originalBasis.center);
    CHECK(editable->definition().basis.majorP == originalBasis.majorP);
    const int lineIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(importedLine->getId()));
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    awaitPreparation(widget);
    REQUIRE(editable->sourceDefinition());
    CHECK(editable->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    click(*selectSource);
    CHECK(importedLine->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker changes family and replaces the source with a typed curve",
          "[gui][dialog][offsetcurve][source][typed]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    CHECK(typeBox->count() == 10);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    const auto* sourceLine = std::get_if<RS_LineData>(&clone->sourceDefinition()->source.value);
    REQUIRE(sourceLine);
    CHECK(sourceLine->startpoint.x == 0);
    CHECK(sourceLine->startpoint.y == 4);
    CHECK_FALSE(widget.findChild<QLineEdit*>("leCenterX")->isEnabled());
    CHECK(sourceBox->currentData().toULongLong() == line->getId());
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(selectSource);
    click(*selectSource);
    CHECK(line->getFlag(RS2::FlagSelected));

    auto* parabola = new LC_Parabola(nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(parabola);
    const auto parabolaGeometry = LC_OffsetSourceGeometry::capture(*parabola);
    REQUIRE(parabolaGeometry);
    CHECK(parabolaGeometry->kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    const int parabolaType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(parabolaType >= 0);
    typeBox->setCurrentIndex(parabolaType);
    int parabolaIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == parabola->getId()) parabolaIndex = i;
    REQUIRE(parabolaIndex >= 0);
    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);
    click(*selectSource);
    CHECK(parabola->getFlag(RS2::FlagSelected));

    auto* ellipse = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
    f.graphic.addEntity(ellipse);
    const int ellipseType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Ellipse));
    REQUIRE(ellipseType >= 0);
    typeBox->setCurrentIndex(ellipseType);
    int ellipseIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == ellipse->getId()) ellipseIndex = i;
    REQUIRE(ellipseIndex >= 0);
    sourceBox->setCurrentIndex(ellipseIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Ellipse);
}

TEST_CASE("Source picker scan baseline with large same-kind payloads",
          "[gui][dialog][offsetcurve][source][offset-picker-benchmark][.slow]") {
    Fixture f;
    constexpr int candidateCount = 1024;
    constexpr int controlsPerCandidate = 256;
    f.graphic.setAutoUpdateBorders(false);
    LC_SplinePointsData sourceData{false, false};
    sourceData.useControlPoints = true;
    sourceData.controlPoints = {{0, 0}, {1, 2}, {2, 0}};
    auto* source = new LC_SplinePoints(nullptr, std::move(sourceData));
    f.graphic.addEntity(source);
    for (int candidate = 0; candidate < candidateCount; ++candidate) {
        LC_SplinePointsData data{false, false};
        data.useControlPoints = true;
        data.controlPoints.reserve(controlsPerCandidate);
        for (int control = 0; control < controlsPerCandidate; ++control) {
            const double x = static_cast<double>(control) / controlsPerCandidate + candidate * 2.0;
            const double y = std::sin(static_cast<double>(control) * 0.1) + candidate;
            data.controlPoints.emplace_back(x, y);
        }
        f.graphic.addEntity(new LC_SplinePoints(nullptr, std::move(data)));
    }
    f.graphic.setAutoUpdateBorders(true);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    const int splinePointsKind = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsKind >= 0);

    QElapsedTimer elapsed;
    elapsed.start();
    typeBox->setCurrentIndex(splinePointsKind);
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
    const qint64 elapsedNanoseconds = elapsed.nsecsElapsed();
    INFO("Incremental type-filter refresh for " << candidateCount << " candidates x "
         << controlsPerCandidate << " control points: " << elapsedNanoseconds / 1.0e6 << " ms");
    CHECK(sourceBox->count() == candidateCount + 2);
    const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(source->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::SplinePoints);

    auto* highlightTimer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(highlightTimer);
    auto* highlightSliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(highlightSliceTimer);
    QElapsedTimer highlightElapsed;
    highlightElapsed.start();
    REQUIRE(QMetaObject::invokeMethod(highlightTimer, "timeout", Qt::DirectConnection));
    CHECK(highlightSliceTimer->isActive());
    REQUIRE(pollEventsUntil([&] { return !highlightSliceTimer->isActive(); }));
    const qint64 highlightNanoseconds = highlightElapsed.nsecsElapsed();
    INFO("Incremental live-highlight validation for " << candidateCount << " same-kind candidates x "
         << controlsPerCandidate << " control points: " << highlightNanoseconds / 1.0e6 << " ms");
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay);
    CHECK(overlay->getEntityList().size() == 1);
}

TEST_CASE("Source chooser reports the embedded source state in all-types scans",
          "[gui][dialog][offsetcurve][source][incremental]") {
    for (const bool ambiguous : {false, true}) {
        CAPTURE(ambiguous);
        Fixture f;
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{0, 40}, {1, 40}}));
        if (ambiguous) {
            f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
            f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
        }
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        const Snapshot before(*clone);
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(clone.get());
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        auto* select = widget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        REQUIRE(select);
        const int allTypes = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Invalid));
        REQUIRE(allTypes >= 0);
        typeBox->setCurrentIndex(allTypes);
        const QString expected = ambiguous ? QStringLiteral("Embedded source (ambiguous)")
                                           : QStringLiteral("Embedded source (not found)");
        CHECK(sourceBox->currentText() == expected);
        CHECK_FALSE(sourceBox->currentData().isValid());
        CHECK_FALSE(select->isEnabled());

        for (int i = 0; i < 260; ++i)
            f.graphic.addEntity(new RS_Point(nullptr, RS_Vector{double(i), 1000}));
        typeBox->setCurrentIndex(typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Line)));
        typeBox->setCurrentIndex(allTypes);
        REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
        CHECK(sourceBox->currentText() == expected);
        CHECK_FALSE(sourceBox->currentData().isValid());
        CHECK_FALSE(select->isEnabled());
        before.geometry(*clone);
    }
}

TEST_CASE("Large source chooser scans incrementally and discards superseded family results",
          "[gui][dialog][offsetcurve][source][incremental][large-list]") {
    Fixture f;
    auto* parabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{0, 2}, RS_Vector{1, 0}, RS_Vector{2, 2}}});
    REQUIRE(parabola->getData().isValid());
    f.graphic.addEntity(parabola);
    RS_Line* lineCandidate = nullptr;
    for (int i = 0; i < 300; ++i) {
        auto* line = new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}});
        if (i == 0) lineCandidate = line;
        f.graphic.addEntity(line);
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceChoiceSliceTimer");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);

    const Snapshot before(*clone);
    const int lineKind = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    const int parabolaKind = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(lineKind >= 0);
    REQUIRE(parabolaKind >= 0);
    typeBox->setCurrentIndex(lineKind);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->count() == 1);
    CHECK(sourceBox->currentText().contains("Scanning"));
    REQUIRE(sliceTimer->isActive());
    REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->count() == 1);

    CHECK(typeBox->isEnabled());
    typeBox->setCurrentIndex(parabolaKind);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    CHECK(sourceBox->currentText().contains("Scanning"));
    auto* secondParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{10, 2}, RS_Vector{11, 0}, RS_Vector{12, 2}}});
    f.graphic.addEntity(secondParabola);
    CHECK(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(parabola->getId())) >= 0 && sourceBox->findData(
            QVariant::fromValue<qulonglong>(secondParabola->getId())) >= 0;
    }));
    CHECK(sourceBox->count() == 3);
    CHECK(typeBox->isEnabled());
    auto* thirdParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{20, 2}, RS_Vector{21, 0}, RS_Vector{22, 2}}});
    f.graphic.addEntity(thirdParabola);
    auto* highlightTimer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(highlightTimer);
    REQUIRE(QMetaObject::invokeMethod(highlightTimer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(thirdParabola->getId())) >= 0;
    }));
    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->count() == 4);
    widget.hide();
    auto* fourthParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{30, 2}, RS_Vector{31, 0}, RS_Vector{32, 2}}});
    f.graphic.addEntity(fourthParabola);
    widget.show();
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(fourthParabola->getId())) >= 0;
    }));
    CHECK(sourceBox->count() == 5);
    const int parabolaIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(parabolaIndex > 0);
    before.geometry(*clone);

    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Parabola);

    const int allTypesIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Invalid));
    REQUIRE(allTypesIndex >= 0);
    typeBox->setCurrentIndex(allTypesIndex);
    CHECK_FALSE(sourceBox->isEnabled());
    REQUIRE(pollEventsUntil([&] {
        return sourceBox->isEnabled() && sourceBox->findData(
            QVariant::fromValue<qulonglong>(lineCandidate->getId())) >= 0;
    }));
    const int lineSourceIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(lineCandidate->getId()));
    REQUIRE(lineSourceIndex >= 0);
    sourceBox->setCurrentIndex(lineSourceIndex);
    awaitPreparation(widget);
    CHECK(typeBox->currentData().toInt() ==
          static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Line);
}

TEST_CASE("Large source chooser filters every supported family incrementally",
          "[gui][dialog][offsetcurve][source][incremental][family-matrix]") {
    using Kind = LC_OffsetSourceGeometry::Kind;
    const auto geometryFor = [](const Kind kind) {
        switch (kind) {
        case Kind::Line: return LC_OffsetSourceGeometry{RS_LineData{{-4, 0}, {4, 0}}};
        case Kind::Arc: return LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 4, .2, 1.4, false}};
        case Kind::Circle: return LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 4}};
        case Kind::Ellipse: return LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .7, 0, 0, false}};
        case Kind::Spline: {
            RS_SplineData data{2, false};
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::SplinePoints: {
            LC_SplinePointsData data{false, false};
            data.useControlPoints = true;
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::Parabola:
            return LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}}};
        case Kind::BoundedHyperbola:
            return LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .5, -.4, .4}};
        case Kind::Polyline:
            return LC_OffsetSourceGeometry{LC_OffsetPolylineData{{-4, 0}, {4, 0}, false,
                {RS_LineData{{-4, 0}, {0, 2}}, RS_LineData{{0, 2}, {4, 0}}}}};
        case Kind::Invalid: break;
        }
        return LC_OffsetSourceGeometry{RS_LineData{}};
    };

    Fixture f;
    f.graphic.setAutoUpdateBorders(false);
    std::vector<std::pair<qulonglong, Kind>> expectedCandidates;
    for (int i = 0; i < 300; ++i) {
        auto* line = new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}});
        f.graphic.addEntity(line);
        expectedCandidates.emplace_back(static_cast<qulonglong>(line->getId()), Kind::Line);
    }
    for (const Kind kind : LC_OffsetSourceGeometry::SupportedKinds) {
        if (kind == Kind::Line) continue;
        auto geometry = geometryFor(kind);
        REQUIRE(geometry.isWellFormed());
        auto entity = geometry.makeEntity();
        REQUIRE(entity);
        auto* raw = entity.get();
        f.graphic.addEntity(raw);
        expectedCandidates.emplace_back(static_cast<qulonglong>(raw->getId()), kind);
        entity.release();
    }
    f.graphic.setAutoUpdateBorders(true);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);
    const Snapshot before(*clone);

    for (const Kind kind : LC_OffsetSourceGeometry::SupportedKinds) {
        CAPTURE(static_cast<int>(kind));
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        CHECK_FALSE(sourceBox->isEnabled());
        CHECK(sourceBox->currentText().contains("Scanning"));
        REQUIRE(pollEventsUntil([&] { return sourceBox->isEnabled(); }));
        CHECK(typeBox->isEnabled());
        CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        std::vector<qulonglong> expectedIds;
        for (const auto& [id, candidateKind] : expectedCandidates)
            if (candidateKind == kind) expectedIds.push_back(id);
        REQUIRE_FALSE(expectedIds.empty());
        CHECK(visibleIds == expectedIds);
    }
    before.geometry(*clone);
}

TEST_CASE("Source matching maximum encodable single-entity benchmark",
          "[gui][dialog][offsetcurve][source][offset-picker-entity-bound][.slow]") {
    constexpr std::size_t controlCap = LC_OffsetWorkerRequest::Values::MaximumSourceControlPoints;
    constexpr std::size_t fitCap = LC_OffsetWorkerRequest::Values::MaximumSourceFitPoints;
    LC_SplinePointsData data{false, false};
    data.useControlPoints = true;
    data.controlPoints.reserve(controlCap);
    data.splinePoints.reserve(fitCap);
    for (std::size_t i = 0; i < controlCap; ++i) {
        const double x = static_cast<double>(i) * .01;
        const double y = std::sin(static_cast<double>(i) * .013);
        data.controlPoints.emplace_back(x, y);
    }
    for (std::size_t i = 0; i < fitCap; ++i) {
        const double x = static_cast<double>(i) * .04;
        data.splinePoints.emplace_back(x, std::sin(static_cast<double>(i) * .052) + .5);
    }
    LC_SplinePoints entity(nullptr, std::move(data));
    QElapsedTimer elapsed;
    elapsed.start();
    const auto captured = LC_OffsetSourceGeometry::capture(entity);
    const auto encoded = captured
        ? LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*captured) : std::nullopt;
    const qint64 elapsedNanoseconds = elapsed.nsecsElapsed();
    REQUIRE(captured);
    REQUIRE(captured->isWellFormed());
    REQUIRE(encoded);
    INFO("Maximum encodable spline-points capture plus CBOR encoding (" << controlCap
         << " control and " << fitCap << " fit points): "
         << elapsedNanoseconds / 1.0e6 << " ms");
    CHECK(captured->kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    CHECK(std::get<LC_SplinePointsData>(captured->value).controlPoints.size() == controlCap);
    CHECK(std::get<LC_SplinePointsData>(captured->value).splinePoints.size() == fitCap);
}

TEST_CASE("Native source picker preserves highlighted source across family filters",
          "[gui][dialog][offsetcurve][source][highlight][filter]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    auto* parabola = new LC_Parabola(
        nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(line);
    f.graphic.addEntity(parabola);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();

    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    auto* highlightOverlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    REQUIRE(highlightOverlay);
    CHECK(typeBox->isEnabled());

    const auto checkLineHighlight = [&] {
        REQUIRE(highlightOverlay->getEntityList().size() == 1);
        const auto* highlighted = dynamic_cast<const RS_Line*>(highlightOverlay->getEntityList().front());
        REQUIRE(highlighted);
        CHECK(highlighted->getData().startpoint == line->getData().startpoint);
        CHECK(highlighted->getData().endpoint == line->getData().endpoint);
    };

    const int lineType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    checkLineHighlight();
    click(*selectSource);
    CHECK(line->getFlag(RS2::FlagSelected));

    const auto sourceBefore =
        LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    REQUIRE(sourceBefore);
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    for (const auto kind : LC_OffsetSourceGeometry::SupportedKinds) {
        CAPTURE(static_cast<int>(kind));
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);

        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        checkLineHighlight();
        CHECK(line->getFlag(RS2::FlagSelected));

        std::vector<qulonglong> visibleCandidates;
        for (int i = 0; i < sourceBox->count(); ++i) {
            bool hasEntityId = false;
            const auto id = sourceBox->itemData(i).toULongLong(&hasEntityId);
            if (hasEntityId) visibleCandidates.push_back(id);
        }
        const std::size_t expectedCount =
            kind == LC_OffsetSourceGeometry::Kind::Line ||
                    kind == LC_OffsetSourceGeometry::Kind::Parabola
                ? 1 : 0;
        REQUIRE(visibleCandidates.size() == expectedCount);
        if (kind == LC_OffsetSourceGeometry::Kind::Line)
            CHECK(visibleCandidates.front() == line->getId());
        if (kind == LC_OffsetSourceGeometry::Kind::Parabola)
            CHECK(visibleCandidates.front() == parabola->getId());

        REQUIRE(clone->sourceDefinition());
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                  *clone->sourceDefinition()) == sourceBefore);
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    }

    typeBox->setCurrentIndex(lineType);
    checkLineHighlight();
    CHECK(sourceBox->currentData().toULongLong() == line->getId());
    CHECK(line->getFlag(RS2::FlagSelected));

    const int parabolaType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(parabolaType >= 0);
    typeBox->setCurrentIndex(parabolaType);
    checkLineHighlight();
    const int parabolaIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(parabolaIndex >= 0);
    sourceBox->setCurrentIndex(parabolaIndex);
    REQUIRE(widget.isPreparing());
    checkLineHighlight();
    awaitPreparation(widget);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Parabola);
    REQUIRE(pollEventsUntil([&] {
        if (highlightOverlay->getEntityList().size() != 1) return false;
        return dynamic_cast<const LC_Parabola*>(
            highlightOverlay->getEntityList().front()) != nullptr;
    }));
    const auto* highlightedParabola = dynamic_cast<const LC_Parabola*>(
        highlightOverlay->getEntityList().front());
    REQUIRE(highlightedParabola);
    for (std::size_t i = 0; i < parabola->getData().m_controlPoints.size(); ++i)
        CHECK(highlightedParabola->getData().m_controlPoints[i].distanceTo(
                  parabola->getData().m_controlPoints[i]) == 0.0);
}

TEST_CASE("Native source picker filters and replaces every supported source family",
          "[gui][dialog][offsetcurve][source][typed][matrix]") {
    using Kind = LC_OffsetSourceGeometry::Kind;
    const auto geometryFor = [](const Kind kind) {
        switch (kind) {
        case Kind::Line: return LC_OffsetSourceGeometry{RS_LineData{{-4, 0}, {4, 0}}};
        case Kind::Arc: return LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 4, .2, 1.4, false}};
        case Kind::Circle: return LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 4}};
        case Kind::Ellipse: return LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .7, 0, 0, false}};
        case Kind::Spline: {
            RS_SplineData data{2, false};
            data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            data.knotslist = {0, 0, 0, 1, 1, 1};
            data.weights = {1, 1, 1};
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::SplinePoints: {
            LC_SplinePointsData data{false, false};
            data.splinePoints = {{-4, 0}, {-2, 3}, {0, -1}, {2, 3}, {4, 0}};
            data.fitTolerance = 1.0e-3;
            return LC_OffsetSourceGeometry{data};
        }
        case Kind::Parabola:
            return LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}}};
        case Kind::BoundedHyperbola:
            return LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {3, 0}, .5, -.4, .4}};
        case Kind::Polyline:
            return LC_OffsetSourceGeometry{LC_OffsetPolylineData{{-4, 0}, {4, 0}, false,
                {RS_LineData{{-4, 0}, {0, 2}}, RS_LineData{{0, 2}, {4, 0}}}}};
        case Kind::Invalid: break;
        }
        return LC_OffsetSourceGeometry{RS_LineData{}};
    };

    Fixture f;
    std::array<RS_Entity*, LC_OffsetSourceGeometry::SupportedKinds.size()> candidates{};
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        auto geometry = geometryFor(kind);
        REQUIRE(geometry.isWellFormed());
        auto entity = geometry.makeEntity();
        REQUIRE(entity);
        candidates[i] = entity.get();
        f.graphic.addEntity(entity.release());
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);

    const auto initialCache = RS_Spline::geometryFingerprint(clone->getData());
    std::optional<QCborArray> initialSource;
    if (clone->sourceDefinition())
        initialSource = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE("browse-before-select", static_cast<int>(kind));
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        REQUIRE(visibleIds.size() == 1);
        CHECK(visibleIds.front() == candidates[i]->getId());
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == initialCache);
        if (initialSource) CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                                    *clone->sourceDefinition()) == *initialSource);
        else CHECK_FALSE(clone->sourceDefinition());
    }

    widget.show();
    QApplication::processEvents();
    auto* highlightOverlay = f.view.getViewPort()->getOverlayEntitiesContainer(
        RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(highlightOverlay);
    std::optional<LC_OffsetSourceGeometry> previousHighlightedGeometry;
    if (highlightOverlay->getEntityList().size() == 1)
        previousHighlightedGeometry = LC_OffsetSourceGeometry::capture(
            *highlightOverlay->getEntityList().front());
    const auto highlightMatches = [&](const LC_OffsetSourceGeometry& expected) {
        if (highlightOverlay->getEntityList().size() != 1) return false;
        const auto actual = LC_OffsetSourceGeometry::capture(
            *highlightOverlay->getEntityList().front());
        const auto expectedEncoding =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(expected);
        const auto actualEncoding = actual
            ? LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*actual) : std::nullopt;
        return expectedEncoding && actualEncoding && *expectedEncoding == *actualEncoding;
    };

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE(static_cast<int>(kind));
        const auto expectedGeometry = LC_OffsetSourceGeometry::capture(*candidates[i]);
        REQUIRE(expectedGeometry);
        const int kindIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(kindIndex >= 0);
        typeBox->setCurrentIndex(kindIndex);
        CHECK(typeBox->isEnabled());
        CHECK_FALSE(widget.isPreparing());
        if (previousHighlightedGeometry)
            CHECK(highlightMatches(*previousHighlightedGeometry));

        std::vector<qulonglong> visibleIds;
        for (int row = 0; row < sourceBox->count(); ++row) {
            bool hasId = false;
            const qulonglong id = sourceBox->itemData(row).toULongLong(&hasId);
            if (hasId) visibleIds.push_back(id);
        }
        REQUIRE(visibleIds.size() == 1);
        CHECK(visibleIds.front() == candidates[i]->getId());

        std::optional<QCborArray> sourceBefore;
        if (clone->sourceDefinition())
            sourceBefore = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
        const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
        sourceBox->setCurrentIndex(sourceBox->findData(QVariant::fromValue<qulonglong>(candidates[i]->getId())));
        REQUIRE(widget.isPreparing());
        CHECK_FALSE(typeBox->isEnabled());
        CHECK_FALSE(sourceBox->isEnabled());
        if (previousHighlightedGeometry)
            CHECK(highlightMatches(*previousHighlightedGeometry));
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
        if (sourceBefore) CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                                    *clone->sourceDefinition()) == *sourceBefore);
        else CHECK_FALSE(clone->sourceDefinition());
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        const bool highlightUpdated =
            pollEventsUntil([&] { return highlightMatches(*expectedGeometry); });
        REQUIRE(highlightUpdated);
        previousHighlightedGeometry = *expectedGeometry;
        if (kind == Kind::Ellipse) {
            CHECK_FALSE(clone->sourceDefinition());
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                      LC_OffsetSourceGeometry{clone->definition().basis}) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expectedGeometry));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == kind);
        }
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) != cacheBefore);
        CHECK(typeBox->isEnabled());
        CHECK(sourceBox->isEnabled());
    }

    const int allTypesIndex = typeBox->findData(
        static_cast<int>(Kind::Invalid));
    REQUIRE(allTypesIndex >= 0);
    std::vector<std::unique_ptr<LC_OffsetCurve>> externalFixtureCarriers;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Kind kind = LC_OffsetSourceGeometry::SupportedKinds[i];
        CAPTURE("select-from-all-types", static_cast<int>(kind));
        typeBox->setCurrentIndex(allTypesIndex);
        CHECK(typeBox->currentData().toInt() == static_cast<int>(Kind::Invalid));
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(candidates[i]->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));
        REQUIRE(clone->sourceDefinition());
        CHECK(clone->sourceDefinition()->source.kind() == kind);
        auto* carrier = static_cast<LC_OffsetCurve*>(clone->clone());
        REQUIRE(carrier);
        carrier->setSourceHandle(0);
        REQUIRE(carrier->setOwnedExtensions(0x10, {
            {1000, QStringLiteral("owned")}, {1010, RS_Vector{3, 4}},
            {1040, .125}, {1070, std::int16_t{7}}, {1071, std::int32_t{123456}}}));
        externalFixtureCarriers.emplace_back(carrier);
    }

    lc::test::OutputDirectory output{"offset-source-picker-all-families"};
    const auto fixturePath = output.file("offset-source-picker-all-families.dxf");
    for (auto& carrier : externalFixtureCarriers) {
        REQUIRE(carrier);
        f.graphic.addEntity(carrier.release());
    }
    REQUIRE(lc::test::exportDrawing(f.graphic, fixturePath, RS2::FormatDXFRW2018));

    Graphic reopened;
    reopened.initForNewDocument();
    REQUIRE(lc::test::importDrawing(reopened, fixturePath, RS2::FormatDXFRW2018));
    reopened.onLoadingCompleted();
    const auto verifyFamilies = [&](const Graphic& drawing) {
        std::array<bool, LC_OffsetSourceGeometry::SupportedKinds.size()> importedKinds{};
        std::size_t importedCarriers = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset) continue;
            REQUIRE(offset->sourceDefinition());
            const Kind kind = offset->sourceDefinition()->source.kind();
            const auto kindIt = std::find(LC_OffsetSourceGeometry::SupportedKinds.begin(),
                                          LC_OffsetSourceGeometry::SupportedKinds.end(), kind);
            REQUIRE(kindIt != LC_OffsetSourceGeometry::SupportedKinds.end());
            const auto kindIndex = static_cast<std::size_t>(std::distance(
                LC_OffsetSourceGeometry::SupportedKinds.begin(), kindIt));
            CHECK_FALSE(importedKinds[kindIndex]);
            importedKinds[kindIndex] = true;
            const auto expectedGeometry = LC_OffsetSourceGeometry::capture(*candidates[kindIndex]);
            REQUIRE(expectedGeometry);
            const auto actual = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                offset->sourceDefinition()->source);
            const auto expected = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                *expectedGeometry);
            INFO("round-trip source kind: " << static_cast<int>(kind));
            REQUIRE(actual);
            CHECK(actual == expected);
            ++importedCarriers;
        }
        CHECK(importedCarriers == LC_OffsetSourceGeometry::SupportedKinds.size());
        CHECK(std::all_of(importedKinds.begin(), importedKinds.end(), [](bool imported) {
            return imported;
        }));
    };
    verifyFamilies(reopened);

    const QString fixtureDirectory = qEnvironmentVariable("LIBRECAD_DWG_FIXTURE_DIR");
    std::filesystem::path retainedDirectory;
    if (!fixtureDirectory.isEmpty()) {
        retainedDirectory = std::filesystem::path(fixtureDirectory.toStdWString());
        std::error_code error;
        std::filesystem::create_directories(retainedDirectory, error);
        REQUIRE_FALSE(error);
        std::filesystem::copy_file(fixturePath,
            retainedDirectory / "offset-source-picker-all-families.dxf",
            std::filesystem::copy_options::overwrite_existing, error);
        REQUIRE_FALSE(error);
    }
    const std::array<std::pair<RS2::FormatType, const char*>, 7> dxfLanes{{
        {RS2::FormatDXFRW14, "offset-source-picker-all-families-r14.dxf"},
        {RS2::FormatDXFRW2000, "offset-source-picker-all-families-r2000.dxf"},
        {RS2::FormatDXFRW2004, "offset-source-picker-all-families-r2004.dxf"},
        {RS2::FormatDXFRW, "offset-source-picker-all-families-r2007.dxf"},
        {RS2::FormatDXFRW2010, "offset-source-picker-all-families-r2010.dxf"},
        {RS2::FormatDXFRW2013, "offset-source-picker-all-families-r2013.dxf"},
        {RS2::FormatDXFRW2018, "offset-source-picker-all-families-r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto dxfPath = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(reopened, dxfPath, format));
        Graphic dxfReopened;
        dxfReopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(dxfReopened, dxfPath, format));
        dxfReopened.onLoadingCompleted();
        verifyFamilies(dxfReopened);
        if (!retainedDirectory.empty()) {
            std::error_code error;
            std::filesystem::copy_file(dxfPath, retainedDirectory / fileName,
                std::filesystem::copy_options::overwrite_existing, error);
            REQUIRE_FALSE(error);
        }
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 6> dwgLanes{{
        {RS2::FormatDWG, "offset-source-picker-all-families-r2000.dwg"},
        {RS2::FormatDWG2004, "offset-source-picker-all-families-r2004.dwg"},
        {RS2::FormatDWG2007, "offset-source-picker-all-families-r2007.dwg"},
        {RS2::FormatDWG2010, "offset-source-picker-all-families-r2010.dwg"},
        {RS2::FormatDWG2013, "offset-source-picker-all-families-r2013.dwg"},
        {RS2::FormatDWG2018, "offset-source-picker-all-families-r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto dwgPath = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(reopened, dwgPath, format));
        checkLibreDwgSourceKinds(dwgPath);
        Graphic dwgReopened;
        dwgReopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(dwgReopened, dwgPath, format));
        dwgReopened.onLoadingCompleted();
        verifyFamilies(dwgReopened);
        if (!retainedDirectory.empty()) {
            std::error_code error;
            std::filesystem::copy_file(dwgPath, retainedDirectory / fileName,
                std::filesystem::copy_options::overwrite_existing, error);
            REQUIRE_FALSE(error);
        }
    }
#endif
}

TEST_CASE("Rational, high-degree, and periodic spline sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][rational-nurbs]") {
    RS_SplineData quarterCircle{2, false};
    quarterCircle.controlPoints = {{4, 0}, {4, 4}, {0, 4}};
    quarterCircle.knotslist = {0, 0, 0, 1, 1, 1};
    quarterCircle.weights = {1, std::sqrt(.5), 1};
    RS_SplineData nonuniformCubic{3, false};
    nonuniformCubic.controlPoints = {{-4, 0}, {-3, 4}, {0, -4}, {3, 4}, {4, 0}};
    nonuniformCubic.knotslist = {0, 0, 0, 0, .35, 1, 1, 1, 1};
    nonuniformCubic.weights = {1, .6, 1.4, .75, 1};
    const auto multiSpanRationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t count = degree + 4;
        for (std::size_t i = 0; i < count; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(count - 1);
            data.controlPoints.emplace_back(8.0 * t,
                2.5 * t * (1.0 - t) * (1.0 + 0.15 * (2.0 * t - 1.0)));
            data.weights.push_back(0.6 + 0.9 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), {0.35, 0.65, 0.65});
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto periodicHighDegreeSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t controls = degree + 3;
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) /
                                 static_cast<double>(controls);
            data.controlPoints.emplace_back(10.0 * std::cos(angle),
                                            7.0 * std::sin(angle));
        }
        data.weights.assign(controls, 1.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        RS_Spline spline{nullptr, data};
        spline.setClosed(true);
        REQUIRE(spline.validate());
        return spline.getData();
    };
    const auto periodicRationalSpline = [] {
        constexpr std::size_t degree = 3;
        constexpr std::size_t controls = 6;
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        constexpr std::array<double, controls> weights{0.6, 1.4, 0.8, 1.8, 0.9, 1.2};
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) /
                                 static_cast<double>(controls);
            data.controlPoints.emplace_back(8.0 * std::cos(angle),
                                            5.0 * std::sin(angle));
            data.weights.push_back(weights[i]);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        RS_Spline spline{nullptr, data};
        spline.setClosed(true);
        REQUIRE(spline.validate());
        return spline.getData();
    };
    const auto highDegree = multiSpanRationalSpline(4);
    const auto periodic = periodicHighDegreeSpline(4);
    const auto periodicRational = periodicRationalSpline();
    REQUIRE(highDegree.degree == 4);
    REQUIRE(periodic.degree == 4);
    REQUIRE(periodic.isClosed());
    REQUIRE(periodicRational.degree == 3);
    REQUIRE(periodicRational.isClosed());
    REQUIRE(std::any_of(periodicRational.weights.begin(), periodicRational.weights.end(),
                        [](double weight) { return weight != 1.0; }));
    const std::array<LC_OffsetSourceGeometry, 5> profiles{{
        LC_OffsetSourceGeometry{quarterCircle},
        LC_OffsetSourceGeometry{nonuniformCubic},
        LC_OffsetSourceGeometry{highDegree},
        LC_OffsetSourceGeometry{periodic},
        LC_OffsetSourceGeometry{periodicRational}}};
    std::vector<QCborArray> expectedEncodings;
    for (const auto& profile : profiles) {
        REQUIRE(profile.isWellFormed());
        const auto encoded =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(profile);
        REQUIRE(encoded);
        expectedEncodings.push_back(*encoded);
    }

    Fixture f;
    std::vector<std::unique_ptr<LC_OffsetCurve>> carriers;
    for (const auto& profile : profiles) {
        auto source = profile.makeEntity();
        REQUIRE(source);
        RS_Entity* sourceEntity = source.get();
        f.graphic.addEntity(source.release());

        auto carrier = std::unique_ptr<LC_OffsetCurve>(
            static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(carrier.get());
        widget.show();
        QApplication::processEvents();
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        const int splineType = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
        REQUIRE(splineType >= 0);
        typeBox->setCurrentIndex(splineType);
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(sourceEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        checkSourceGenerationWorkerStages(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        REQUIRE(carrier->sourceDefinition());
        CHECK(carrier->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Spline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  carrier->sourceDefinition()->source) == expectedEncodings[carriers.size()]);
        carrier->setSourceHandle(0);
        carriers.push_back(std::move(carrier));
    }
    for (auto& carrier : carriers) f.graphic.addEntity(carrier.release());

    const auto verifyRationalSources = [&](const Graphic& drawing) {
        std::vector<bool> matched(expectedEncodings.size(), false);
        std::size_t splineSources = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset || !offset->sourceDefinition() ||
                offset->sourceDefinition()->source.kind() !=
                    LC_OffsetSourceGeometry::Kind::Spline)
                continue;
            const auto actual = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                offset->sourceDefinition()->source);
            REQUIRE(actual);
            const auto found = std::find(expectedEncodings.begin(), expectedEncodings.end(),
                                         *actual);
            REQUIRE(found != expectedEncodings.end());
            const auto index = static_cast<std::size_t>(
                std::distance(expectedEncodings.begin(), found));
            CHECK_FALSE(matched[index]);
            matched[index] = true;
            ++splineSources;
        }
        CHECK(splineSources == expectedEncodings.size());
        CHECK(std::all_of(matched.begin(), matched.end(), [](bool value) { return value; }));
    };

    lc::test::OutputDirectory output{"offset-rational-spline-source"};
    const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDXFRW2018, "r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyRationalSources(reopened);
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDWG2018, "r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Spline,
                                 expectedEncodings.size());
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyRationalSources(reopened);
    }
#endif
}

TEST_CASE("Mixed-bulge polyline offset sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][mixed-bulge]") {
    LC_OffsetSourceGeometry expectedGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
        {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}};
    REQUIRE(expectedGeometry.isWellFormed());

    Fixture f;
    auto source = expectedGeometry.makeEntity();
    REQUIRE(source);
    RS_Entity* sourceEntity = source.get();
    const auto canonicalGeometry = LC_OffsetSourceGeometry::capture(*sourceEntity);
    REQUIRE(canonicalGeometry);
    const auto expectedEncoding =
        LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*canonicalGeometry);
    REQUIRE(expectedEncoding);
    f.graphic.addEntity(source.release());
    std::unique_ptr<LC_OffsetCurve> carrier(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(carrier.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox);
    REQUIRE(sourceBox);
    const int polylineType = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
    REQUIRE(polylineType >= 0);
    typeBox->setCurrentIndex(polylineType);
    const int sourceIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(sourceEntity->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(carrier->sourceDefinition());
    CHECK(carrier->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Polyline);
    const auto selectedEncoding = LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
        carrier->sourceDefinition()->source);
    REQUIRE(selectedEncoding);
    CHECK(*selectedEncoding == *expectedEncoding);
    carrier->setSourceHandle(0);
    f.graphic.addEntity(carrier.release());

    const auto verifyMixedPolyline = [&](const Graphic& drawing) {
        std::size_t matches = 0;
        for (const RS_Entity* entity : drawing) {
            const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
            if (!offset || !offset->sourceDefinition() ||
                offset->sourceDefinition()->source.kind() !=
                    LC_OffsetSourceGeometry::Kind::Polyline)
                continue;
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                      offset->sourceDefinition()->source) == expectedEncoding);
            ++matches;
        }
        CHECK(matches == 1);
    };

    lc::test::OutputDirectory output{"offset-mixed-bulge-polyline-source"};
    const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
        {RS2::FormatDXFRW14, "r14.dxf"},
        {RS2::FormatDXFRW2000, "r2000.dxf"},
        {RS2::FormatDXFRW2018, "r2018.dxf"}}};
    for (const auto& [format, fileName] : dxfLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyMixedPolyline(reopened);
    }
#ifdef DWGSUPPORT
    const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
        {RS2::FormatDWG, "r2000.dwg"},
        {RS2::FormatDWG2018, "r2018.dwg"}}};
    for (const auto& [format, fileName] : dwgLanes) {
        const auto path = output.file(fileName);
        REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
        checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Polyline);
        Graphic reopened;
        reopened.initForNewDocument();
        REQUIRE(lc::test::importDrawing(reopened, path, format));
        reopened.onLoadingCompleted();
        verifyMixedPolyline(reopened);
    }
#endif
}

TEST_CASE("Closed multi-arc polyline offset sources survive native file lanes",
          "[gui][dialog][offsetcurve][source][typed][variant][closed-polyline]") {
    const auto verifyProfile = [](const LC_OffsetSourceGeometry& geometry,
                                  const std::string& directory) {
        REQUIRE(geometry.isWellFormed());
        Fixture f;
        auto source = geometry.makeEntity();
        REQUIRE(source);
        RS_Entity* sourceEntity = source.get();
        const auto canonicalGeometry = LC_OffsetSourceGeometry::capture(*sourceEntity);
        REQUIRE(canonicalGeometry);
        const auto expectedEncoding =
            LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*canonicalGeometry);
        REQUIRE(expectedEncoding);
        f.graphic.addEntity(source.release());
        std::unique_ptr<LC_OffsetCurve> carrier(
            static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(carrier.get());
        widget.show();
        QApplication::processEvents();
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        const int polylineType = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
        REQUIRE(polylineType >= 0);
        typeBox->setCurrentIndex(polylineType);
        const int sourceIndex = sourceBox->findData(
            QVariant::fromValue<qulonglong>(sourceEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        checkSourceGenerationWorkerStages(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        REQUIRE(carrier->sourceDefinition());
        CHECK(carrier->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Polyline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  carrier->sourceDefinition()->source) == expectedEncoding);
        carrier->setSourceHandle(0);
        f.graphic.addEntity(carrier.release());

        const auto verify = [&](const Graphic& drawing) {
            std::size_t matches = 0;
            for (const RS_Entity* entity : drawing) {
                const auto* offset = dynamic_cast<const LC_OffsetCurve*>(entity);
                if (!offset || !offset->sourceDefinition() ||
                    offset->sourceDefinition()->source.kind() !=
                        LC_OffsetSourceGeometry::Kind::Polyline)
                    continue;
                CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                          offset->sourceDefinition()->source) == expectedEncoding);
                ++matches;
            }
            CHECK(matches == 1);
        };

        lc::test::OutputDirectory output{directory};
        const std::array<std::pair<RS2::FormatType, const char*>, 3> dxfLanes{{
            {RS2::FormatDXFRW14, "r14.dxf"},
            {RS2::FormatDXFRW2000, "r2000.dxf"},
            {RS2::FormatDXFRW2018, "r2018.dxf"}}};
        for (const auto& [format, fileName] : dxfLanes) {
            const auto path = output.file(fileName);
            REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
            Graphic reopened;
            reopened.initForNewDocument();
            REQUIRE(lc::test::importDrawing(reopened, path, format));
            reopened.onLoadingCompleted();
            verify(reopened);
        }
#ifdef DWGSUPPORT
        const std::array<std::pair<RS2::FormatType, const char*>, 2> dwgLanes{{
            {RS2::FormatDWG, "r2000.dwg"},
            {RS2::FormatDWG2018, "r2018.dwg"}}};
        for (const auto& [format, fileName] : dwgLanes) {
            const auto path = output.file(fileName);
            REQUIRE(lc::test::exportDrawing(f.graphic, path, format));
            checkLibreDwgSourceKinds(path, LC_OffsetSourceGeometry::Kind::Polyline);
            Graphic reopened;
            reopened.initForNewDocument();
            REQUIRE(lc::test::importDrawing(reopened, path, format));
            reopened.onLoadingCompleted();
            verify(reopened);
        }
#endif
    };

    SECTION("four quarter-circle arcs") {
        LC_OffsetSourceGeometry geometry{LC_OffsetPolylineData{{1, 0}, {1, 0}, true,
            {RS_ArcData{{0, 0}, 1, 0, M_PI_2, false},
             RS_ArcData{{0, 0}, 1, M_PI_2, M_PI, false},
             RS_ArcData{{0, 0}, 1, M_PI, 3 * M_PI_2, false},
             RS_ArcData{{0, 0}, 1, 3 * M_PI_2, 2 * M_PI, false}}}};
        verifyProfile(geometry, "offset-closed-multi-arc-polyline-source");
    }
    SECTION("closed mixed line and bulge segments") {
        RS_Polyline polyline;
        polyline.addVertex({0, 0}, 0.2);
        polyline.addVertex({8, 0}, -0.2);
        polyline.addVertex({8, 6});
        polyline.addVertex({0, 6});
        polyline.setClosed(true);
        polyline.endPolyline();
        const auto geometry = LC_OffsetSourceGeometry::capture(polyline);
        REQUIRE(geometry);
        verifyProfile(*geometry, "offset-closed-mixed-bulge-polyline-source");
    }
    SECTION("closed mixed-bulge profile with a cyclically shifted seam") {
        RS_Polyline polyline;
        polyline.addVertex({8, 0}, -0.2);
        polyline.addVertex({8, 6});
        polyline.addVertex({0, 6});
        polyline.addVertex({0, 0}, 0.2);
        polyline.setClosed(true);
        polyline.endPolyline();
        const auto geometry = LC_OffsetSourceGeometry::capture(polyline);
        REQUIRE(geometry);
        verifyProfile(*geometry, "offset-closed-mixed-bulge-shifted-seam-source");
    }
}

TEST_CASE("Native source picker retains the picked identity for duplicate geometry",
          "[gui][dialog][offsetcurve][source][identity]") {
    Fixture f;
    auto* first = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    auto* second = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());

    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const int lineType = typeBox->findData(static_cast<int>(
        LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);

    int secondIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == second->getId()) secondIndex = i;
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    awaitPreparation(widget);

    CHECK(sourceBox->currentData().toULongLong() == second->getId());
    click(*selectSource);
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK(second->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker does not guess between identical embedded sources",
          "[gui][dialog][offsetcurve][source][identity]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* second = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());

    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(sourceBox); REQUIRE(selectSource);
    CHECK(sourceBox->currentText().contains("ambiguous"));
    CHECK_FALSE(sourceBox->currentData().isValid());
    CHECK_FALSE(selectSource->isEnabled());
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK_FALSE(second->getFlag(RS2::FlagSelected));

    int secondIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == second->getId()) secondIndex = i;
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(sourceBox->currentData().toULongLong() == second->getId());
    REQUIRE(selectSource->isEnabled());
    click(*selectSource);
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK(second->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source indication is temporary and preserves drawing selection",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    auto* other = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::PermanentHighlights);
    auto* otherHighlight = new RS_Line(nullptr, RS_LineData{{0, 0}, {1, 0}});
    other->addEntity(otherHighlight);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    {
        NativeWidget widget;
        widget.setGraphicViewport(viewport);
        widget.setEntity(clone.get());
        widget.show();
        QApplication::processEvents();
        REQUIRE(overlay->getEntityList().size() == 1);
        CHECK(overlay->getEntityList().front()->isHighlighted());
        CHECK(overlay->getEntityList().front()->getLayer(false) == nullptr);
        CHECK_FALSE(source->getFlag(RS2::FlagSelected));
        CHECK(selected->getFlag(RS2::FlagSelected));
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        REQUIRE(typeBox);
        const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
        REQUIRE(lineType >= 0);
        typeBox->setCurrentIndex(lineType);
        CHECK(overlay->getEntityList().size() == 1);
        CHECK(selected->getFlag(RS2::FlagSelected));
        widget.hide();
        CHECK(overlay->getEntityList().isEmpty());
        widget.show();
        QApplication::processEvents();
        CHECK(overlay->getEntityList().size() == 1);
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        REQUIRE(timer);
        CHECK(timer->isActive());
        source->move({1, 0});
        REQUIRE(pollEventsUntil([&] { return overlay->getEntityList().isEmpty(); }));
        CHECK(overlay->getEntityList().isEmpty());
        source->move({-1, 0});
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
        source->setFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().isEmpty());
        source->delFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
        source->setVisible(false);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().isEmpty());
        source->setVisible(true);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(overlay->getEntityList().size() == 1);
    }
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(other->getEntityList().contains(otherHighlight));
    CHECK(selected->getFlag(RS2::FlagSelected));
    other->removeEntity(otherHighlight);
}

TEST_CASE("Source highlighting follows newly ambiguous and unique matches",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(source);
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sourceBox);
    REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);

    auto* duplicate = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(duplicate);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
    CHECK(timer->isActive());
    CHECK(selected->getFlag(RS2::FlagSelected));

    duplicate->setFlag(RS2::FlagDeleted);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == source->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));

    duplicate->delFlag(RS2::FlagDeleted);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    REQUIRE(overlay->getEntityList().isEmpty());
    int duplicateIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == duplicate->getId()) duplicateIndex = i;
    }
    REQUIRE(duplicateIndex >= 0);
    sourceBox->setCurrentIndex(duplicateIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);
    auto* third = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(third);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == duplicate->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
}

TEST_CASE("Source selection respects live visibility and layer locking",
          "[gui][dialog][offsetcurve][source][highlight][selection]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(timer); REQUIRE(select);
    REQUIRE(timer->isActive());
    REQUIRE(select->isEnabled());

    source->setVisible(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));

    source->setVisible(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
    f.graphic.getActiveLayer()->lock(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
    f.graphic.getActiveLayer()->lock(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
    f.graphic.getActiveLayer()->freeze(true);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
    f.graphic.getActiveLayer()->freeze(false);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(select->isEnabled());
}

TEST_CASE("Source selection starts disabled for hidden or locked sources",
          "[gui][dialog][offsetcurve][source][highlight][selection]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    SECTION("hidden") {
        source->setVisible(false);
        REQUIRE_FALSE(source->isVisible());
    }
    SECTION("locked") {
        f.graphic.getActiveLayer()->lock(true);
        REQUIRE(source->isLocked());
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(select);
    CHECK_FALSE(select->isEnabled());
    REQUIRE(QMetaObject::invokeMethod(select, "clicked", Qt::DirectConnection));
    CHECK_FALSE(source->getFlag(RS2::FlagSelected));
}

TEST_CASE("Source watch resolves matches that become available later",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    RS_Ellipse* first = nullptr;
    RS_Ellipse* second = nullptr;
    bool initiallyAmbiguous = false;
    SECTION("initially missing") {
        REQUIRE(f.graphic.getEntityList().isEmpty());
    }
    SECTION("initially ambiguous") {
        initiallyAmbiguous = true;
        REQUIRE(f.curve->hasEditableDefinition());
    }
    if (initiallyAmbiguous) {
        first = new RS_Ellipse(nullptr, f.curve->definition().basis);
        second = new RS_Ellipse(nullptr, f.curve->definition().basis);
        f.graphic.addEntity(first);
        f.graphic.addEntity(second);
    }
    auto* selected = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(selected);
    f.graphic.select(QList<RS_Entity*>{selected}, true);
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sourceBox);
    REQUIRE(overlay->getEntityList().isEmpty());
    REQUIRE(timer->isActive());
    if (initiallyAmbiguous) second->setFlag(RS2::FlagDeleted);
    else {
        first = new RS_Ellipse(nullptr, f.curve->definition().basis);
        f.graphic.addEntity(first);
    }
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
    REQUIRE(f.graphic.removeEntity(first));
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("not found", Qt::CaseInsensitive));
    auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(replacement);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().size() == 1);
    CHECK(sourceBox->currentData().toULongLong() == replacement->getId());
    CHECK(selected->getFlag(RS2::FlagSelected));
}

TEST_CASE("Incremental source scan restarts after same-count replacement",
          "[gui][dialog][offsetcurve][source][highlight][incremental][revision]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* removed = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(removed);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 20}, {double(i + 1), 20}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());

    const auto oldSize = f.graphic.getEntityList().size();
    const auto oldRevision = f.graphic.entityListRevision();
    REQUIRE(f.graphic.removeEntity(removed));
    auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(replacement);
    CHECK(f.graphic.getEntityList().size() == oldSize);
    CHECK(f.graphic.entityListRevision() > oldRevision);

    REQUIRE(pollEventsUntil([&] { return sliceTimer->isActive(); }));
    INFO("The restarted scan must finish before ambiguity is asserted");
    REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Incremental source scan invalidates for geometry edits and undo",
          "[gui][dialog][offsetcurve][source][highlight][incremental][undo]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* duplicate = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(duplicate);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 30}, {double(i + 1), 30}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());

    auto* movedDuplicate = static_cast<RS_Ellipse*>(duplicate->clone());
    movedDuplicate->move(RS_Vector{1000, 0});
    REQUIRE(f.graphic.undoableModify(viewport, [&](LC_DocumentModificationBatch& batch) {
        batch.replace(duplicate, movedDuplicate);
        return true;
    }));
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 &&
            sourceBox->currentData().toULongLong() == first->getId();
    }));
    CHECK(sourceBox->currentData().toULongLong() == first->getId());

    REQUIRE(f.graphic.undo());
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().isEmpty() &&
            sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive);
    }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Incremental source scan restarts after a layer lock change",
          "[gui][dialog][offsetcurve][source][highlight][incremental][layer]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(f.graphic.getActiveLayer());
    f.graphic.addEntity(source);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 40}, {double(i + 1), 40}}));
    }
    auto* layer = f.graphic.getActiveLayer();
    layer->lock(true);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(sourceBox);
    REQUIRE(select);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK_FALSE(select->isEnabled());

    layer->lock(false);
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 && select->isEnabled();
    }));
    CHECK(sourceBox->currentData().toULongLong() == source->getId());
    CHECK(select->isEnabled());
}

TEST_CASE("Incremental source scan restarts after layer visibility changes",
          "[gui][dialog][offsetcurve][source][highlight][incremental][visibility]") {
    Fixture f;
    auto* layer = f.graphic.getActiveLayer();
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    source->setLayer(layer);
    f.graphic.addEntity(source);
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 45}, {double(i + 1), 45}}));
    }
    layer->freeze(true);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* select = widget.findChild<QToolButton*>("tbSelectSource");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    REQUIRE(select);
    REQUIRE(sliceTimer);
    REQUIRE(sliceTimer->isActive());
    CHECK_FALSE(select->isEnabled());

    layer->freeze(false);
    REQUIRE(pollEventsUntil([&] {
        return overlay->getEntityList().size() == 1 && select->isEnabled();
    }));
    CHECK(overlay->getEntityList().front()->isHighlighted());
}

TEST_CASE("Incremental source scan does not publish across document lifetime changes",
          "[gui][dialog][offsetcurve][source][highlight][incremental][lifetime]") {
    Fixture f;
    SECTION("document replaced") {
        auto initial = std::make_unique<Graphic>();
        initial->initForNewDocument();
        initial->onLoadingCompleted();
        for (int i = 0; i < 100; ++i) {
            initial->addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 50}, {double(i + 1), 50}}));
        }
        auto replacementDocument = std::make_unique<Graphic>();
        replacementDocument->initForNewDocument();
        replacementDocument->onLoadingCompleted();
        auto* replacement = new RS_Ellipse(nullptr, f.curve->definition().basis);
        replacementDocument->addEntity(replacement);
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(initial.get());
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(viewport.get());
        widget.setEntity(clone.get());
        widget.show();
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        REQUIRE(timer);
        REQUIRE(sliceTimer);
        REQUIRE(sourceBox);
        REQUIRE(sliceTimer->isActive());

        viewport->setDocument(replacementDocument.get());
        REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
        overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        CHECK(overlay->getEntityList().size() == 1);
        CHECK(sourceBox->currentData().toULongLong() == replacement->getId());
        viewport.reset();
    }
    SECTION("document destroyed") {
        auto document = std::make_unique<Graphic>();
        document->initForNewDocument();
        document->onLoadingCompleted();
        for (int i = 0; i < 100; ++i) {
            document->addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 60}, {double(i + 1), 60}}));
        }
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(document.get());
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(viewport.get());
        widget.setEntity(clone.get());
        widget.show();
        auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        REQUIRE(timer);
        REQUIRE(sliceTimer);
        REQUIRE(sliceTimer->isActive());

        document.reset();
        QCoreApplication::processEvents();
        CHECK_FALSE(timer->isActive());
        CHECK_FALSE(sliceTimer->isActive());
        CHECK(viewport->getDocument() == nullptr);
        viewport.reset();
    }
}

TEST_CASE("Cancelled incremental source scan cannot publish a stale highlight",
          "[gui][dialog][offsetcurve][source][highlight][incremental][cancel]") {
    Fixture f;
    f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
    f.graphic.addEntity(new RS_Ellipse(nullptr, f.curve->definition().basis));
    for (int i = 0; i < 100; ++i) {
        f.graphic.addEntity(new RS_Line(nullptr, RS_LineData{{double(i), 70}, {double(i + 1), 70}}));
    }
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto* viewport = f.view.getViewPort();
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    NativeWidget widget;
    widget.setGraphicViewport(viewport);
    widget.setEntity(clone.get());
    widget.show();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* sliceTimer = widget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(timer);
    REQUIRE(sliceTimer);
    REQUIRE(sourceBox);
    REQUIRE(sliceTimer->isActive());

    widget.hide();
    CHECK_FALSE(timer->isActive());
    CHECK_FALSE(sliceTimer->isActive());
    CHECK(overlay->getEntityList().isEmpty());
    REQUIRE(QMetaObject::invokeMethod(sliceTimer, "timeout", Qt::DirectConnection));
    CHECK(overlay->getEntityList().isEmpty());

    widget.show();
    REQUIRE(sliceTimer->isActive());
    REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
    CHECK(overlay->getEntityList().isEmpty());
    CHECK(sourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
}

TEST_CASE("Missing source watch stops when viewport or document changes",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(&f.graphic);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer);
    REQUIRE(timer->isActive());
    SECTION("viewport destroyed") {
        viewport.reset();
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK_FALSE(timer->isActive());
    }
    SECTION("document replaced") {
        Graphic other;
        other.initForNewDocument(); other.onLoadingCompleted();
        viewport->setDocument(&other);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(timer->isActive());
        viewport.reset();
    }
}

TEST_CASE("Missing source watch stops when its document is destroyed",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto document = std::make_unique<Graphic>();
    document->initForNewDocument(); document->onLoadingCompleted();
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(document.get());
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer);
    REQUIRE(timer->isActive());
    document.reset();
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(timer->isActive());
    viewport.reset();
}

TEST_CASE("Source highlight monitoring stops after viewport invalidation",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(source);
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(&f.graphic);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    REQUIRE(timer); REQUIRE(timer->isActive());
    SECTION("viewport destroyed") {
        viewport.reset();
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK_FALSE(timer->isActive());
    }
    SECTION("document replaced") {
        Graphic other;
        other.initForNewDocument(); other.onLoadingCompleted();
        viewport->setDocument(&other);
        REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
        CHECK(timer->isActive());
        viewport.reset();
    }
}

TEST_CASE("Source highlight monitoring stops after document destruction",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    Fixture f;
    auto document = std::make_unique<Graphic>();
    document->initForNewDocument(); document->onLoadingCompleted();
    auto* source = new RS_Ellipse(nullptr, f.curve->definition().basis);
    document->addEntity(source);
    auto viewport = std::make_unique<LC_GraphicViewport>();
    viewport->setDocument(document.get());
    struct RedrawObserver final : LC_GraphicViewPortListener {
        int count = 0;
        void onViewportRedrawNeeded(RS2::RedrawMethod, bool) override { ++count; }
    } observer;
    viewport->addViewportListener(&observer);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(viewport.get());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* timer = widget.findChild<QTimer*>("offsetSourceHighlightTimer");
    auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(timer); REQUIRE(timer->isActive());
    REQUIRE(overlay->getEntityList().size() == 1);
    struct TeardownObserver final : RS_LayerListListener {
        LC_GraphicViewport* viewport = nullptr;
        QTimer* timer = nullptr;
        bool called = false, documentExpired = false, timerInvoked = false;
        void layerListDestroyed() override {
            called = true;
            documentExpired = viewport->getDocument() == nullptr;
            timerInvoked = QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection);
        }
    } teardown;
    teardown.viewport = viewport.get();
    teardown.timer = timer;
    document->addLayerListListener(&teardown);
    observer.count = 0;
    document.reset();
    CHECK(teardown.called);
    CHECK(teardown.documentExpired);
    CHECK(teardown.timerInvoked);
    CHECK(viewport->getDocument() == nullptr);
    REQUIRE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK_FALSE(timer->isActive());
    CHECK(overlay->getEntityList().isEmpty());
    QApplication::processEvents();
    CHECK(observer.count == 0);
    viewport.reset();
}

TEST_CASE("Viewport forgets a destroyed block document",
          "[gui][dialog][offsetcurve][source][highlight][overlay][lifetime]") {
    REQUIRE(lc::test::application());
    std::optional<RS_Block> document;
    document.emplace(nullptr, RS_BlockData{"test", {0, 0}, false});
    LC_GraphicViewport viewport;
    auto* const address = &*document;
    viewport.setDocument(address);
    REQUIRE(viewport.getDocument() == address);
    RS_Line source(nullptr, RS_LineData{{0, 0}, {1, 0}});
    auto lease = viewport.highlightOffsetSource(source);
    REQUIRE(lease);
    auto* overlay = viewport.getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay->getEntityList().size() == 1);
    document.reset();
    CHECK(viewport.getDocument() == nullptr);
    document.emplace(nullptr, RS_BlockData{"replacement", {0, 0}, false});
    REQUIRE(&*document == address);
    viewport.setDocument(&*document);
    CHECK(viewport.getDocument() == &*document);
    CHECK(overlay->getEntityList().isEmpty());
}

TEST_CASE("Offset source highlight leases survive viewport document changes and destruction",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    REQUIRE(lc::test::application());
    Graphic first, second;
    first.initForNewDocument(); first.onLoadingCompleted();
    second.initForNewDocument(); second.onLoadingCompleted();
    RS_Line source(nullptr, RS_LineData{{0, 0}, {1, 0}});
    std::shared_ptr<void> lease;
    {
        auto viewport = std::make_unique<LC_GraphicViewport>();
        viewport->setDocument(&first);
        auto* overlay = viewport->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
        lease = viewport->highlightOffsetSource(source);
        REQUIRE(lease);
        CHECK(overlay->getEntityList().size() == 1);
        viewport->setDocument(&second);
        CHECK(overlay->getEntityList().isEmpty());
        lease.reset();
        lease = viewport->highlightOffsetSource(source);
        REQUIRE(lease);
        CHECK(overlay->getEntityList().size() == 1);
    }
    lease.reset();
    QApplication::processEvents();
}

TEST_CASE("Ambiguous embedded sources are not automatically highlighted",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* first = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* second = new RS_Ellipse(nullptr, f.curve->definition().basis);
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    CHECK(overlay->getEntityList().isEmpty());
    CHECK_FALSE(first->getFlag(RS2::FlagSelected));
    CHECK_FALSE(second->getFlag(RS2::FlagSelected));
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(sourceBox);
    const int index = sourceBox->findData(QVariant::fromValue<qulonglong>(second->getId()));
    REQUIRE(index >= 0);
    sourceBox->setCurrentIndex(index);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(overlay->getEntityList().size() == 1);
}

TEST_CASE("Source indication follows successful cross-family replacement",
          "[gui][dialog][offsetcurve][source][highlight][overlay]") {
    Fixture f;
    auto* original = new RS_Ellipse(nullptr, f.curve->definition().basis);
    auto* parabola = new LC_Parabola(
        nullptr, LC_ParabolaData{{RS_Vector{-1, 1}, RS_Vector{0, -1}, RS_Vector{1, 1}}});
    f.graphic.addEntity(original);
    f.graphic.addEntity(parabola);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(RS2::OverlayGraphics::OffsetSourceHighlights);
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<RS_Ellipse*>(overlay->getEntityList().front()) != nullptr);
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int typeIndex = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Parabola));
    REQUIRE(typeIndex >= 0);
    typeBox->setCurrentIndex(typeIndex);
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<RS_Ellipse*>(overlay->getEntityList().front()) != nullptr);
    const int index = sourceBox->findData(QVariant::fromValue<qulonglong>(parabola->getId()));
    REQUIRE(index >= 0);
    sourceBox->setCurrentIndex(index);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(overlay->getEntityList().size() == 1);
    CHECK(dynamic_cast<LC_Parabola*>(overlay->getEntityList().front()) != nullptr);
    CHECK_FALSE(original->getFlag(RS2::FlagSelected));
    CHECK_FALSE(parabola->getFlag(RS2::FlagSelected));
}

TEST_CASE("Cancelling a duplicate source replacement retains the committed identity",
          "[gui][dialog][offsetcurve][source][identity][async]") {
    Fixture f;
    auto* first = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    auto* second = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(first);
    f.graphic.addEntity(second);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    const int firstIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(first->getId()));
    REQUIRE(firstIndex >= 0);
    sourceBox->setCurrentIndex(firstIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto sourceBefore = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition());
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    REQUIRE(sourceBefore);

    const int secondIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(second->getId()));
    REQUIRE(secondIndex >= 0);
    sourceBox->setCurrentIndex(secondIndex);
    REQUIRE(widget.isPreparing());
    widget.cancelPreparation();
    CHECK_FALSE(widget.isPreparing());
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
    REQUIRE(clone->sourceDefinition());
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition()) == sourceBefore);
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    observeCancelledReplies();
    CHECK(sourceBox->currentData().toULongLong() == first->getId());
}

TEST_CASE("Native source replacement refuses a changed or deleted worker input",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    RS_Entity* candidate = nullptr;
    LC_OffsetSourceGeometry::Kind kind;
    bool deleted = false;
    SECTION("generalized line moves") {
        candidate = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        kind = LC_OffsetSourceGeometry::Kind::Line;
        REQUIRE(candidate->rtti() == RS2::EntityLine);
    }
    SECTION("ellipse is deleted") {
        candidate = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
        kind = LC_OffsetSourceGeometry::Kind::Ellipse;
        deleted = true;
        REQUIRE(candidate->rtti() == RS2::EntityEllipse);
    }
    SECTION("generalized line is deleted") {
        candidate = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        kind = LC_OffsetSourceGeometry::Kind::Line;
        deleted = true;
        REQUIRE(candidate->rtti() == RS2::EntityLine);
    }
    SECTION("ellipse moves") {
        candidate = new RS_Ellipse(nullptr, RS_EllipseData{{8, 2}, {2, 0}, .8, 0, 0, false});
        kind = LC_OffsetSourceGeometry::Kind::Ellipse;
        REQUIRE(candidate->rtti() == RS2::EntityEllipse);
    }
    REQUIRE(candidate);
    f.graphic.addEntity(candidate);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    const auto before = clone->definition();
    const auto cacheBefore = RS_Spline::geometryFingerprint(clone->getData());
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int typeIndex = typeBox->findData(static_cast<int>(kind));
    REQUIRE(typeIndex >= 0);
    typeBox->setCurrentIndex(typeIndex);
    const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(candidate->getId()));
    REQUIRE(sourceIndex >= 0);
    sourceBox->setCurrentIndex(sourceIndex);
    REQUIRE(widget.isPreparing());
    if (deleted) candidate->setFlag(RS2::FlagDeleted);
    else candidate->move({1, 0});
    awaitPreparation(widget);
    CHECK(clone->hasEditableDefinition());
    definitionEqual(clone->definition(), before);
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) == cacheBefore);
    auto* refusal = widget.findChild<QLabel*>("lRefusal");
    REQUIRE(refusal);
    CHECK_FALSE(refusal->text().isEmpty());
}

TEST_CASE("Native source picker offers supported spline and polyline variants",
          "[gui][dialog][offsetcurve][source][eligibility][variants]") {
    Fixture f;
    RS_SplineData linear{1, false};
    linear.controlPoints = {{0, 0}, {2, 1}, {4, 0}};
    linear.knotslist = {0, 0, .5, 1, 1};
    RS_SplineData cubic{3, false};
    cubic.controlPoints = {{0, 0}, {1, 2}, {3, 2}, {4, 0}};
    cubic.knotslist = {0, 0, 0, 0, 1, 1, 1, 1};
    cubic.weights = {1, .8, 1.2, 1};
    const auto rationalSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        for (std::size_t i = 0; i <= degree; ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(degree);
            data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
            data.weights.push_back(.75 + .5 * t);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const RS_SplineData quartic = rationalSpline(4);
    const RS_SplineData sextic = rationalSpline(6);
    auto* degreeOne = new RS_Spline(nullptr, linear);
    auto* degreeThree = new RS_Spline(nullptr, cubic);
    auto* degreeFour = new RS_Spline(nullptr, quartic);
    auto* degreeSix = new RS_Spline(nullptr, sextic);
    auto* openBulgePolyline = new RS_Polyline;
    openBulgePolyline->addVertex({0, 0}, .2);
    openBulgePolyline->addVertex({8, 0});
    openBulgePolyline->addVertex({8, 6});
    openBulgePolyline->endPolyline();
    f.graphic.addEntity(degreeOne);
    f.graphic.addEntity(degreeThree);
    f.graphic.addEntity(degreeFour);
    f.graphic.addEntity(degreeSix);
    f.graphic.addEntity(openBulgePolyline);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);

    const auto checkCandidates = [&](LC_OffsetSourceGeometry::Kind kind,
                                     std::initializer_list<RS_Entity*> expected) {
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        std::vector<qulonglong> actual;
        for (int i = 0; i < sourceBox->count(); ++i) {
            bool isEntityId = false;
            const auto id = sourceBox->itemData(i).toULongLong(&isEntityId);
            if (isEntityId) actual.push_back(id);
        }
        REQUIRE(actual.size() == expected.size());
        for (auto* entity : expected) {
            const auto captured = LC_OffsetSourceGeometry::capture(*entity);
            REQUIRE(captured);
            CHECK(captured->kind() == kind);
            CHECK(std::find(actual.begin(), actual.end(),
                            static_cast<qulonglong>(entity->getId())) != actual.end());
        }
        CHECK_FALSE(widget.isPreparing());
        CHECK_FALSE(clone->sourceDefinition());
    };

    checkCandidates(LC_OffsetSourceGeometry::Kind::Spline,
                    {degreeOne, degreeThree, degreeFour, degreeSix});
    checkCandidates(LC_OffsetSourceGeometry::Kind::Polyline, {openBulgePolyline});
}

TEST_CASE("Native source picker disables a deleted source candidate",
          "[gui][dialog][offsetcurve][source][stale]") {
    Fixture f;
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);

    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == line->getId()) lineIndex = i;
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
    CHECK_FALSE(line->getFlag(RS2::FlagSelected));
    CHECK(selectSource->isEnabled());

    line->setFlag(RS2::FlagDeleted);
    typeBox->setCurrentIndex(typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Ellipse)));
    typeBox->setCurrentIndex(lineType);
    CHECK(sourceBox->count() == 1);
    CHECK(sourceBox->itemText(0) == QStringLiteral("Embedded source (not found)"));
    CHECK_FALSE(sourceBox->itemData(0).isValid());
    CHECK_FALSE(selectSource->isEnabled());
    click(*selectSource);
    CHECK_FALSE(line->getFlag(RS2::FlagSelected));
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
}

TEST_CASE("Native source picker refuses a candidate changed during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone);
    const Snapshot before(*clone);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    CHECK_FALSE(typeBox->isEnabled());
    CHECK_FALSE(sourceBox->isEnabled());
    line->move(RS_Vector{0, 3});
    awaitPreparation(widget);

    CHECK(typeBox->isEnabled());
    CHECK(sourceBox->isEnabled());
    CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    before.exact(*clone);
    CHECK_FALSE(clone->sourceDefinition());
}

TEST_CASE("Native source picker refuses a deleted candidate during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone);
    const Snapshot before(*clone);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    line->setFlag(RS2::FlagDeleted);
    awaitPreparation(widget);

    CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    before.exact(*clone);
    CHECK_FALSE(clone->sourceDefinition());
}

TEST_CASE("Native source picker refuses a viewport or document swap during worker preparation",
          "[gui][dialog][offsetcurve][source][stale][async][context]") {
    for (const bool viewportSwap : {false, true}) {
        CAPTURE(viewportSwap);
        Fixture f;
        requireNativeHelper();
        Graphic other;
        other.initForNewDocument();
        other.onLoadingCompleted();
        lc::test::TestGraphicView otherView;
        otherView.setDocument(&other);
        auto* currentView = &f.view;
        auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        f.graphic.addEntity(line);
        auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        REQUIRE(clone);
        const Snapshot before(*clone);
        NativeWidget widget;
        widget.setGraphicViewport(currentView->getViewPort());
        widget.setEntity(clone.get());
        widget.show();
        QApplication::processEvents();
        const auto restoreContext = qScopeGuard([&] {
            widget.cancelPreparation();
            widget.setGraphicViewport(f.view.getViewPort());
            f.view.setDocument(&f.graphic);
        });
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox); REQUIRE(sourceBox);
        const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
        REQUIRE(lineType >= 0);
        typeBox->setCurrentIndex(lineType);
        int lineIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i) {
            if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
        }
        REQUIRE(lineIndex >= 0);
        sourceBox->setCurrentIndex(lineIndex);
        REQUIRE(widget.isPreparing());
        if (viewportSwap) {
            currentView = &otherView;
            widget.setGraphicViewport(currentView->getViewPort());
        }
        else {
            f.view.setDocument(&other);
        }
        awaitPreparation(widget);

        before.exact(*clone);
        CHECK_FALSE(clone->sourceDefinition());
        CHECK(other.isEmpty());
        CHECK_FALSE(widget.lastEditResult());
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().contains(QStringLiteral("input changed")));
    }
}

TEST_CASE("Native source picker ignores a late reply after the edited target changes",
          "[gui][dialog][offsetcurve][source][stale][async][cancel]") {
    Fixture f;
    requireNativeHelper();
    auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
    f.graphic.addEntity(line);
    auto originalTarget = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    auto replacementTarget = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(originalTarget); REQUIRE(replacementTarget);
    const Snapshot originalBefore(*originalTarget);
    const Snapshot replacementBefore(*replacementTarget);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(originalTarget.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int lineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line));
    REQUIRE(lineType >= 0);
    typeBox->setCurrentIndex(lineType);
    int lineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i) {
        if (sourceBox->itemData(i).toULongLong() == static_cast<qulonglong>(line->getId())) lineIndex = i;
    }
    REQUIRE(lineIndex >= 0);
    sourceBox->setCurrentIndex(lineIndex);
    REQUIRE(widget.isPreparing());
    widget.setEntity(replacementTarget.get());
    CHECK_FALSE(widget.isPreparing());
    observeCancelledReplies();

    originalBefore.exact(*originalTarget);
    replacementBefore.exact(*replacementTarget);
    CHECK_FALSE(originalTarget->sourceDefinition());
    CHECK_FALSE(replacementTarget->sourceDefinition());
    CHECK_FALSE(widget.lastEditResult());
}

TEST_CASE("Native source picker replaces every modeled source family without filter side effects",
          "[gui][dialog][offsetcurve][source][typed][matrix]") {
    Fixture f;
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    const auto highDegreeSpline = [](const std::size_t degree, const int profile = 0) {
        RS_SplineData data;
        data.degree = degree;
        data.type = RS_SplineData::SplineType::ClampedOpen;
        data.savedOpenType = data.type;
        if (profile == 2) {
            constexpr std::array<double, 8> yValues{0.0, 1.5, -.4, 2.2, .3, 1.1, -1.0, .5};
            constexpr std::array<double, 8> weights{.7, 1.5, .6, 1.8, .85, 1.3, 2.0, .9};
            for (std::size_t i = 0; i <= degree + 1; ++i) {
                data.controlPoints.emplace_back(8.0 * static_cast<double>(i) + .4 * (i % 2),
                                                10.0 * yValues[i]);
                data.weights.push_back(weights[i]);
            }
        } else {
            const std::size_t last = profile == 1 ? degree + 1 : degree;
            for (std::size_t i = 0; i <= last; ++i) {
                const double t = static_cast<double>(i) / static_cast<double>(last);
                data.controlPoints.emplace_back(4.0 * t, 1.2 * t * (1.0 - t) + 0.1 * t);
                data.weights.push_back(.75 + .5 * t);
            }
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        if (profile == 1) {
            data.knotslist.push_back(.5);
        } else if (profile == 2) {
            data.knotslist.push_back(degree == 4 ? .3 : .62);
        }
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        return data;
    };
    const auto periodicHighDegreeSpline = [](const std::size_t degree) {
        RS_SplineData data;
        data.degree = degree;
        data.type = data.savedOpenType = RS_SplineData::SplineType::ClampedOpen;
        const std::size_t controls = degree + 3;
        for (std::size_t i = 0; i < controls; ++i) {
            const double angle = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(controls);
            data.controlPoints.emplace_back(10.0 * std::cos(angle), 7.0 * std::sin(angle));
        }
        data.weights.assign(controls, 1.0);
        data.knotslist.insert(data.knotslist.end(), degree + 1, 0.0);
        for (std::size_t i = 1; i <= controls - degree - 1; ++i)
            data.knotslist.push_back(static_cast<double>(i) /
                                     static_cast<double>(controls - degree));
        data.knotslist.insert(data.knotslist.end(), degree + 1, 1.0);
        RS_Spline spline{nullptr, data};
        spline.setClosed(true);
        REQUIRE(spline.validate());
        return spline.getData();
    };
    LC_SplinePointsData points{false, false};
    points.useControlPoints = true;
    points.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    LC_SplinePointsData fitPoints{false, false};
    fitPoints.splinePoints = {{0, 0}, {2, 0}};
    const std::array<RS_Vector, 3> parabolaControls{{{0.0, 0.0}, {5.0, 10.0}, {10.0, 0.0}}};
    const auto parabolaAt = [&parabolaControls](const double t) {
        const double u = 1.0 - t;
        return parabolaControls[0] * (u * u) + parabolaControls[1] * (2.0 * u * t) +
               parabolaControls[2] * (t * t);
    };
    const auto parabolaCandidates = LC_ParabolaData::From4Points(
        {parabolaAt(0.0), parabolaAt(0.3), parabolaAt(0.7), parabolaAt(1.0)});
    const auto reconstructedParabola = std::find_if(
        parabolaCandidates.begin(), parabolaCandidates.end(),
        [](const LC_ParabolaData& candidate) { return candidate.isValid(); });
    REQUIRE(reconstructedParabola != parabolaCandidates.end());
    const std::array<LC_OffsetSourceGeometry, 18> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{highDegreeSpline(4)},
        LC_OffsetSourceGeometry{highDegreeSpline(6)},
        LC_OffsetSourceGeometry{highDegreeSpline(4, 1)},
        LC_OffsetSourceGeometry{highDegreeSpline(6, 1)},
        LC_OffsetSourceGeometry{highDegreeSpline(4, 2)},
        LC_OffsetSourceGeometry{highDegreeSpline(6, 2)},
        LC_OffsetSourceGeometry{periodicHighDegreeSpline(4)},
        LC_OffsetSourceGeometry{periodicHighDegreeSpline(6)},
        LC_OffsetSourceGeometry{points},
        LC_OffsetSourceGeometry{fitPoints},
        LC_OffsetSourceGeometry{*reconstructedParabola},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };
    std::array<qulonglong, sources.size()> sourceIds{};
    std::array<RS_Entity*, sources.size()> sourceEntities{};
    for (std::size_t i = 0; i < sources.size(); ++i) {
        auto entity = sources[i].makeEntity();
        REQUIRE(entity);
        auto* raw = entity.get();
        f.graphic.addEntity(raw);
        sourceIds[i] = static_cast<qulonglong>(raw->getId());
        sourceEntities[i] = raw;
        entity.release();
    }

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    widget.show();
    QApplication::processEvents();
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    CHECK(typeBox->isEnabled());
    REQUIRE(typeBox->count() == static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds.size()) + 1);
    for (std::size_t i = 0; i < LC_OffsetSourceGeometry::SupportedKinds.size(); ++i) {
        CHECK(typeBox->itemData(static_cast<int>(i)).toInt() ==
              static_cast<int>(LC_OffsetSourceGeometry::SupportedKinds[i]));
    }

    for (std::size_t i = 0; i < sources.size(); ++i) {
        CAPTURE(i);
        const Snapshot before(*clone);
        const auto kind = sources[i].kind();
        const auto expected = LC_OffsetSourceGeometry::capture(*sourceEntities[i]);
        REQUIRE(expected);
        REQUIRE(expected->kind() == kind);
        CHECK(typeBox->isEnabled());
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(typeBox->isEnabled());
        before.geometry(*clone);
        CHECK_FALSE(widget.isPreparing());

        std::size_t matchingFamilyCount = 0;
        for (const auto& candidate : sources)
            if (candidate.kind() == kind) ++matchingFamilyCount;
        std::size_t candidateCount = 0;
        for (int j = 0; j < sourceBox->count(); ++j) {
            bool hasCandidateId = false;
            const auto candidateId = sourceBox->itemData(j).toULongLong(&hasCandidateId);
            if (!hasCandidateId) continue;
            std::size_t candidateIndex = sourceIds.size();
            for (std::size_t k = 0; k < sourceIds.size(); ++k)
                if (sourceIds[k] == candidateId) candidateIndex = k;
            REQUIRE(candidateIndex < sourceIds.size());
            const auto candidateGeometry = LC_OffsetSourceGeometry::capture(*sourceEntities[candidateIndex]);
            REQUIRE(candidateGeometry);
            CHECK(candidateGeometry->kind() == kind);
            ++candidateCount;
        }
        CHECK(candidateCount == matchingFamilyCount);

        int entityIndex = -1;
        for (int j = 0; j < sourceBox->count(); ++j) {
            if (sourceBox->itemData(j).toULongLong() == sourceIds[i]) entityIndex = j;
        }
        REQUIRE(entityIndex >= 0);
        sourceBox->setCurrentIndex(entityIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->hasEditableDefinition());
            CHECK_FALSE(clone->sourceDefinition());
            const LC_OffsetSourceGeometry actual{clone->definition().basis};
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(actual) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(clone->sourceDefinition()->source.kind() == kind);
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        }
        CHECK(sourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(selectSource->isEnabled());
        click(*selectSource);
        CHECK(sourceEntities[i]->getFlag(RS2::FlagSelected));

        f.graphic.unselect(sourceEntities[i]);
        NativeWidget reopenedWidget;
        reopenedWidget.setGraphicViewport(f.view.getViewPort());
        reopenedWidget.setEntity(clone.get());
        auto* reopenedTypeBox = reopenedWidget.findChild<QComboBox*>("cbSourceType");
        auto* reopenedSourceBox = reopenedWidget.findChild<QComboBox*>("cbSource");
        auto* reopenedSelectSource = reopenedWidget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(reopenedTypeBox); REQUIRE(reopenedSourceBox); REQUIRE(reopenedSelectSource);
        CHECK(reopenedTypeBox->currentData().toInt() == static_cast<int>(kind));
        CHECK(reopenedSourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(reopenedSelectSource->isEnabled());
        click(*reopenedSelectSource);
        CHECK(sourceEntities[i]->getFlag(RS2::FlagSelected));

        sourceEntities[i]->setFlag(RS2::FlagDeleted);
        NativeWidget lateWidget;
        lateWidget.setGraphicViewport(f.view.getViewPort());
        lateWidget.setEntity(clone.get());
        lateWidget.show();
        QApplication::processEvents();
        auto* lateTimer = lateWidget.findChild<QTimer*>("offsetSourceHighlightTimer");
        auto* lateSourceBox = lateWidget.findChild<QComboBox*>("cbSource");
        auto* lateSelectSource = lateWidget.findChild<QToolButton*>("tbSelectSource");
        REQUIRE(lateTimer); REQUIRE(lateSourceBox); REQUIRE(lateSelectSource);
        REQUIRE(lateTimer->isActive());
        CHECK_FALSE(lateSourceBox->currentData().isValid());
        CHECK_FALSE(lateSelectSource->isEnabled());
        sourceEntities[i]->delFlag(RS2::FlagDeleted);
        REQUIRE(QMetaObject::invokeMethod(lateTimer, "timeout", Qt::DirectConnection));
        CHECK(lateSourceBox->currentData().toULongLong() == sourceIds[i]);
        CHECK(lateSelectSource->isEnabled());
        lateWidget.hide();
        widget.activateWindow();
        QApplication::processEvents();

        auto* distance = widget.findChild<QLineEdit*>("leDistance");
        REQUIRE(distance);
        CHECK(distance->isEnabled());
        auto* side = widget.findChild<QCheckBox*>("cbTowardCentre");
        REQUIRE(side);
        CHECK(side->isEnabled());
        const bool requestedRightSide = !side->isChecked();
        side->setChecked(requestedRightSide);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->definition().towardCentre == requestedRightSide);
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK((clone->sourceDefinition()->signedDistance < 0) == requestedRightSide);
        }

        submitInput(widget, "leDistance", ".375");
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        if (kind == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(clone->definition().distance == Catch::Approx(.375));
        } else {
            REQUIRE(clone->sourceDefinition());
            CHECK(std::abs(clone->sourceDefinition()->signedDistance) == Catch::Approx(.375));
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
            if (kind == LC_OffsetSourceGeometry::Kind::Line) {
                const auto committed = LC_OffsetWorkerRequest::Values::encodeSourceDefinition(
                    *clone->sourceDefinition());
                submitInput(widget, "leDistance", "-.5");
                CHECK_FALSE(widget.isPreparing());
                CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*clone->sourceDefinition()) == committed);
                auto* refusal = widget.findChild<QLabel*>("lRefusal");
                REQUIRE(refusal);
                CHECK(refusal->text().contains(QStringLiteral("positive distance")));
            }
        }
    }
}

TEST_CASE("Incremental source matching preserves uniqueness across all modeled families",
          "[gui][dialog][offsetcurve][source][typed][incremental][matrix]") {
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> geometries{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (const auto& geometry : geometries) {
        CAPTURE(geometry.kind());
        Fixture f;
        auto candidate = geometry.makeEntity();
        REQUIRE(candidate);
        auto* candidateEntity = candidate.get();
        f.graphic.addEntity(candidateEntity);
        candidate.release();
        for (int i = 0; i < 70; ++i) {
            f.graphic.addEntity(new RS_Point(nullptr, RS_Vector{double(i), 1000}));
        }

        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget editWidget;
        editWidget.setGraphicViewport(f.view.getViewPort());
        editWidget.setEntity(clone.get());
        auto* typeBox = editWidget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = editWidget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);
        typeBox->setCurrentIndex(typeBox->findData(static_cast<int>(geometry.kind())));
        const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(candidateEntity->getId()));
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(editWidget);
        REQUIRE(editWidget.lastEditResult());
        REQUIRE(*editWidget.lastEditResult());
        editWidget.hide();

        auto duplicate = geometry.makeEntity();
        REQUIRE(duplicate);
        f.graphic.addEntity(duplicate.get());
        duplicate.release();
        NativeWidget scanWidget;
        scanWidget.setGraphicViewport(f.view.getViewPort());
        scanWidget.setEntity(clone.get());
        scanWidget.show();
        auto* scanSourceBox = scanWidget.findChild<QComboBox*>("cbSource");
        auto* sliceTimer = scanWidget.findChild<QTimer*>("offsetSourceHighlightSliceTimer");
        auto* overlay = f.view.getViewPort()->getOverlayEntitiesContainer(
            RS2::OverlayGraphics::OffsetSourceHighlights);
        REQUIRE(scanSourceBox);
        REQUIRE(sliceTimer);
        REQUIRE(overlay);
        REQUIRE(sliceTimer->isActive());
        CHECK(scanSourceBox->currentText().contains("ambiguous", Qt::CaseInsensitive));
        REQUIRE(pollEventsUntil([&] { return !sliceTimer->isActive(); }));
        CHECK(overlay->getEntityList().isEmpty());
        scanWidget.hide();
    }
}

TEST_CASE("Native source replacement covers every ordered family pair",
          "[gui][dialog][offsetcurve][source][typed][family-pairs]") {
    requireNativeHelper();
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> geometries{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{0, 0}, {2, 0}}},
        LC_OffsetSourceGeometry{RS_ArcData{{0, 0}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{0, 0}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (std::size_t origin = 0; origin < geometries.size(); ++origin) {
        CAPTURE(origin);
        Fixture f;
        std::array<qulonglong, geometries.size()> sourceIds{};
        for (std::size_t i = 0; i < geometries.size(); ++i) {
            auto entity = geometries[i].makeEntity();
            REQUIRE(entity);
            auto* raw = entity.get();
            f.graphic.addEntity(raw);
            sourceIds[i] = static_cast<qulonglong>(raw->getId());
            entity.release();
        }
        std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(clone.get());
        auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
        auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(typeBox);
        REQUIRE(sourceBox);

        const auto chooseSource = [&](const std::size_t family) {
            const auto kind = geometries[family].kind();
            const int typeIndex = typeBox->findData(static_cast<int>(kind));
            REQUIRE(typeIndex >= 0);
            typeBox->setCurrentIndex(typeIndex);
            const int sourceIndex = sourceBox->findData(QVariant::fromValue<qulonglong>(sourceIds[family]));
            REQUIRE(sourceIndex >= 0);
            sourceBox->setCurrentIndex(sourceIndex);
            awaitPreparation(widget);
            REQUIRE(widget.lastEditResult());
            REQUIRE(*widget.lastEditResult());
            CHECK(typeBox->currentData().toInt() == static_cast<int>(kind));
            CHECK(sourceBox->currentData().toULongLong() == sourceIds[family]);
            if (clone->sourceDefinition()) {
                CHECK(clone->sourceDefinition()->source.kind() == kind);
            } else {
                CHECK(kind == LC_OffsetSourceGeometry::Kind::Ellipse);
                CHECK(clone->hasEditableDefinition());
            }
        };

        chooseSource(origin);
        for (std::size_t destination = 0; destination < geometries.size(); ++destination) {
            if (destination == origin) continue;
            CAPTURE(destination);
            chooseSource(destination);
        }
    }
}

TEST_CASE("Native source picker explains empty buckets for unsupported curve variants",
          "[gui][dialog][offsetcurve][source][eligibility]") {
    Fixture f;
    RS_SplineData aboveSupportedDegree;
    aboveSupportedDegree.degree = RS_Spline::MaxSupportedDegree + 1;
    aboveSupportedDegree.type = RS_SplineData::SplineType::ClampedOpen;
    aboveSupportedDegree.savedOpenType = aboveSupportedDegree.type;
    for (std::size_t i = 0; i < aboveSupportedDegree.degree + 1; ++i)
        aboveSupportedDegree.controlPoints.emplace_back(static_cast<double>(i), i % 2 ? 1.0 : 0.0);
    aboveSupportedDegree.knotslist.insert(aboveSupportedDegree.knotslist.end(),
        aboveSupportedDegree.degree + 1, 0.0);
    aboveSupportedDegree.knotslist.insert(aboveSupportedDegree.knotslist.end(),
        aboveSupportedDegree.degree + 1, 1.0);
    auto* unsupportedSpline = new RS_Spline(nullptr, aboveSupportedDegree);
    RS_SplineData oversizedWorkerSpline;
    oversizedWorkerSpline.degree = 1;
    oversizedWorkerSpline.type = oversizedWorkerSpline.savedOpenType =
        RS_SplineData::SplineType::ClampedOpen;
    oversizedWorkerSpline.controlPoints.assign(16385, RS_Vector{0, 0});
    oversizedWorkerSpline.knotslist.assign(
        oversizedWorkerSpline.controlPoints.size() + oversizedWorkerSpline.degree + 1, 0.0);
    auto* unsupportedWorkerSpline = new RS_Spline(nullptr, oversizedWorkerSpline);
    auto* unboundedHyperbola = new LC_Hyperbola(nullptr, LC_HyperbolaData{{0, 0}, {2, 0}, .5});
    RS_SplineData constrainedFitSpline{1, false};
    constrainedFitSpline.controlPoints = {{0, 0}, {4, 0}};
    constrainedFitSpline.knotslist = {0, 0, 1, 1};
    constrainedFitSpline.fitPoints = {{0, 0}, {4, 0}};
    constrainedFitSpline.fitTangentsConstrained = true;
    RS_SplineData malformedSplineData{2, false};
    malformedSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    malformedSplineData.knotslist = {0, 0, 0, 1, 1};
    RS_SplineData invalidWeightSplineData{2, false};
    invalidWeightSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    invalidWeightSplineData.knotslist = {0, 0, 0, 1, 1, 1};
    invalidWeightSplineData.weights = {1, 0, 1};
    RS_SplineData unsortedKnotSplineData{2, false};
    unsortedKnotSplineData.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    unsortedKnotSplineData.knotslist = {0, 0, 0, 1, 0, 1};
    auto* constrainedFit = new RS_Spline(nullptr, constrainedFitSpline);
    LC_SplinePointsData constrainedPointsData{false, false};
    constrainedPointsData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    constrainedPointsData.fitTangentsConstrained = true;
    LC_SplinePointsData nonplanarPointsData{false, false};
    nonplanarPointsData.useControlPoints = true;
    nonplanarPointsData.controlPoints = {{0, 0}, {1, 1, .25}};
    LC_SplinePointsData degenerateFitPointsData{false, false};
    degenerateFitPointsData.splinePoints = {{0, 0}, {1, 1}};
    degenerateFitPointsData.fitTolerance = 0.0;
    auto* constrainedPoints = new LC_SplinePoints(nullptr, constrainedPointsData);
    auto* nonplanarPoints = new LC_SplinePoints(nullptr, nonplanarPointsData);
    auto* degenerateFitPoints = new LC_SplinePoints(nullptr, degenerateFitPointsData);
    auto* malformedSpline = new RS_Spline(nullptr, malformedSplineData);
    auto* invalidWeightSpline = new RS_Spline(nullptr, invalidWeightSplineData);
    auto* unsortedKnotSpline = new RS_Spline(nullptr, unsortedKnotSplineData);
    auto* selfIntersectingPolyline = new RS_Polyline;
    selfIntersectingPolyline->addVertex({0, 0});
    selfIntersectingPolyline->addVertex({2, 2});
    selfIntersectingPolyline->addVertex({0, 2});
    selfIntersectingPolyline->addVertex({2, 0});
    selfIntersectingPolyline->endPolyline();
    f.graphic.addEntity(selfIntersectingPolyline);
    auto* lossyProjectedPolyline = new RS_Polyline;
    lossyProjectedPolyline->addVertex({0, 0});
    lossyProjectedPolyline->addVertex({2, 0});
    lossyProjectedPolyline->setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_POLYLINE_OCS"),
        std::make_shared<DRW_Variant>(1040, .125)});
    auto* projectedEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2}, {3, 1}, .4, 0, 0, false});
    projectedEllipse->setDrwExtData({
        std::make_shared<DRW_Variant>(1001, "LibreCAD_CONIC_OCS"),
        std::make_shared<DRW_Variant>(1070, 0),
        std::make_shared<DRW_Variant>(1010, DRW_Coord{.3, .4, .8660254037844386})});
    auto* nonplanarEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2, .25}, {3, 1}, .4, 0, 1, false});
    auto* degenerateEllipse = new RS_Ellipse(nullptr,
        RS_EllipseData{{4, -2}, {0, 0}, .4, 0, 1, false});
    auto* degenerateLine = new RS_Line(nullptr, RS_LineData{{1, 1}, {1, 1}});
    auto* zeroRadiusArc = new RS_Arc(nullptr, RS_ArcData{{0, 0}, 0, .1, 1, false});
    auto* zeroRadiusCircle = new RS_Circle(nullptr, RS_CircleData{{0, 0}, 0});
    auto* invalidParabola = new LC_Parabola(nullptr,
        LC_ParabolaData{{RS_Vector{0, 0}, RS_Vector{1, 0}, RS_Vector{2, 0}}});
    f.graphic.addEntity(unsupportedSpline);
    f.graphic.addEntity(unsupportedWorkerSpline);
    f.graphic.addEntity(unboundedHyperbola);
    f.graphic.addEntity(constrainedFit);
    f.graphic.addEntity(constrainedPoints);
    f.graphic.addEntity(nonplanarPoints);
    f.graphic.addEntity(degenerateFitPoints);
    f.graphic.addEntity(malformedSpline);
    f.graphic.addEntity(invalidWeightSpline);
    f.graphic.addEntity(unsortedKnotSpline);
    f.graphic.addEntity(lossyProjectedPolyline);
    f.graphic.addEntity(projectedEllipse);
    f.graphic.addEntity(nonplanarEllipse);
    f.graphic.addEntity(degenerateEllipse);
    f.graphic.addEntity(degenerateLine);
    f.graphic.addEntity(zeroRadiusArc);
    f.graphic.addEntity(zeroRadiusCircle);
    f.graphic.addEntity(invalidParabola);

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const Snapshot before(*clone);

    for (const auto kind : {LC_OffsetSourceGeometry::Kind::Ellipse,
                            LC_OffsetSourceGeometry::Kind::Spline,
                            LC_OffsetSourceGeometry::Kind::SplinePoints,
                            LC_OffsetSourceGeometry::Kind::Parabola,
                            LC_OffsetSourceGeometry::Kind::BoundedHyperbola,
                            LC_OffsetSourceGeometry::Kind::Line,
                            LC_OffsetSourceGeometry::Kind::Arc,
                            LC_OffsetSourceGeometry::Kind::Circle,
                            LC_OffsetSourceGeometry::Kind::Polyline}) {
        CAPTURE(kind);
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        CHECK(sourceBox->count() == 1);
        const QString expectedPlaceholder = kind == LC_OffsetSourceGeometry::Kind::Ellipse
            ? QStringLiteral("Embedded source (not found)")
            : QStringLiteral("No supported source entities");
        CHECK(sourceBox->itemText(0) == expectedPlaceholder);
        CHECK_FALSE(sourceBox->itemData(0).isValid());
        CHECK_FALSE(selectSource->isEnabled());
        CHECK_FALSE(unsupportedSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(unboundedHyperbola->getFlag(RS2::FlagSelected));
        CHECK_FALSE(constrainedFit->getFlag(RS2::FlagSelected));
        CHECK_FALSE(constrainedPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(nonplanarPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateFitPoints->getFlag(RS2::FlagSelected));
        CHECK_FALSE(malformedSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(invalidWeightSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(unsortedKnotSpline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(selfIntersectingPolyline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(lossyProjectedPolyline->getFlag(RS2::FlagSelected));
        CHECK_FALSE(projectedEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(nonplanarEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateEllipse->getFlag(RS2::FlagSelected));
        CHECK_FALSE(degenerateLine->getFlag(RS2::FlagSelected));
        CHECK_FALSE(zeroRadiusArc->getFlag(RS2::FlagSelected));
        CHECK_FALSE(zeroRadiusCircle->getFlag(RS2::FlagSelected));
        CHECK_FALSE(invalidParabola->getFlag(RS2::FlagSelected));
        before.geometry(*clone);
    }
}

TEST_CASE("Native source picker admits only tangent splines matching their exact curve",
          "[gui][dialog][offsetcurve][source][eligibility][tangents]") {
    Fixture f;
    RS_Spline matched{nullptr, RS_SplineData{3, false}};
    REQUIRE(matched.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    CHECK(matched.fitTangentsMatchCurve());
    auto* supported = new RS_Spline(nullptr, matched.getData());

    RS_SplineData rationalData = matched.getData();
    rationalData.weights.assign(rationalData.controlPoints.size(), 1.0);
    rationalData.weights[1] = 0.75;
    rationalData.weights[rationalData.weights.size() - 2] = 0.8;
    rationalData.fitTolerance = 1e-2;
    rationalData.fitPoints.clear();
    RS_Spline rationalEvaluator{nullptr, rationalData};
    double parameterStart = 0.0;
    double parameterEnd = 0.0;
    REQUIRE(rationalEvaluator.getParameterDomain(parameterStart, parameterEnd));
    for (const double fraction : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        const double parameter = parameterStart +
                                 (parameterEnd - parameterStart) * fraction;
        LC_CurveJet jet;
        REQUIRE(rationalEvaluator.tryEvaluateJet(
            parameter, fraction == 1.0 ? LC_CurveEvaluationSide::Left
                                       : LC_CurveEvaluationSide::Right, jet));
        rationalData.fitPoints.push_back(jet.point);
    }
    auto* supportedRational = new RS_Spline(nullptr, rationalData);
    REQUIRE(supportedRational->fitTangentsMatchCurve());

    RS_SplineData rationalQuadraticData{2, false};
    rationalQuadraticData.controlPoints = {{0, 0}, {2, 3}, {5, 0}};
    rationalQuadraticData.knotslist = {0, 0, 0, 1, 1, 1};
    rationalQuadraticData.weights = {1.0, 0.7, 1.0};
    rationalQuadraticData.fitTangentsConstrained = true;
    rationalQuadraticData.fitTolerance = 1e-2;
    rationalQuadraticData.fitStartTangent = {2, 3};
    rationalQuadraticData.fitEndTangent = {3, -3};
    RS_Spline rationalQuadraticEvaluator{nullptr, rationalQuadraticData};
    for (const double fraction : {0.0, 0.2, 0.5, 0.8, 1.0}) {
        LC_CurveJet jet;
        REQUIRE(rationalQuadraticEvaluator.tryEvaluateJet(
            fraction, fraction == 1.0 ? LC_CurveEvaluationSide::Left
                                      : LC_CurveEvaluationSide::Right, jet));
        rationalQuadraticData.fitPoints.push_back(jet.point);
    }
    auto* supportedRationalQuadratic =
        new RS_Spline(nullptr, rationalQuadraticData);
    REQUIRE(supportedRationalQuadratic->fitTangentsMatchCurve());

    RS_SplineData linearTangentData{1, false};
    linearTangentData.controlPoints = {{0, 0}, {4, 0}};
    linearTangentData.knotslist = {0, 0, 1, 1};
    linearTangentData.weights = {1.0, 1.0};
    linearTangentData.fitPoints = {{0, 0}, {2, 0}, {4, 0}};
    linearTangentData.fitTangentsConstrained = true;
    linearTangentData.fitTolerance = 1e-8;
    linearTangentData.fitStartTangent = {1, 0};
    linearTangentData.fitEndTangent = {2, 0};
    auto* supportedLinear = new RS_Spline(nullptr, linearTangentData);
    REQUIRE(supportedLinear->fitTangentsMatchCurve());
    RS_SplineData oneEndedLinearData = linearTangentData;
    oneEndedLinearData.fitEndTangent = {0, 0};
    auto* supportedOneEndedLinear =
        new RS_Spline(nullptr, oneEndedLinearData);
    REQUIRE(supportedOneEndedLinear->fitTangentsMatchCurve());

    LC_SplinePointsData tangentPointsData{false, false};
    tangentPointsData.splinePoints = {{0, 0}, {1, 2}, {3, 1.5}, {4, 0}};
    LC_SplinePoints tangentPointsEvaluator{nullptr, tangentPointsData};
    LC_CurveJet tangentPointsStart;
    LC_CurveJet tangentPointsEnd;
    REQUIRE(tangentPointsEvaluator.tryEvaluateJet(
        0.0, LC_CurveEvaluationSide::Right, tangentPointsStart));
    REQUIRE(tangentPointsEvaluator.tryEvaluateJet(
        static_cast<double>(tangentPointsEvaluator.getSegmentCount()),
        LC_CurveEvaluationSide::Left, tangentPointsEnd));
    tangentPointsData.fitTangentsConstrained = true;
    tangentPointsData.fitTolerance = 1e-7;
    tangentPointsData.fitStartTangent = tangentPointsStart.first;
    tangentPointsData.fitEndTangent = tangentPointsEnd.first;
    auto* supportedTangentPoints =
        new LC_SplinePoints(nullptr, tangentPointsData);
    REQUIRE(supportedTangentPoints->fitTangentsMatchCurve());

    RS_SplineData inconsistent = matched.getData();
    inconsistent.fitPoints[1].y += 1.0;
    auto* refused = new RS_Spline(nullptr, inconsistent);
    f.graphic.addEntity(supported);
    f.graphic.addEntity(supportedRational);
    f.graphic.addEntity(supportedRationalQuadratic);
    f.graphic.addEntity(supportedLinear);
    f.graphic.addEntity(supportedOneEndedLinear);
    f.graphic.addEntity(supportedTangentPoints);
    f.graphic.addEntity(refused);

    std::unique_ptr<LC_OffsetCurve> clone(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone->setDistance(.05));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    auto* selectSource = widget.findChild<QToolButton*>("tbSelectSource");
    REQUIRE(typeBox); REQUIRE(sourceBox); REQUIRE(selectSource);
    const Snapshot before(*clone);

    const int splineIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineIndex >= 0);
    typeBox->setCurrentIndex(splineIndex);
    CHECK(sourceBox->count() == 6);
    CHECK(sourceBox->isEnabled());
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supported->getId())) > 0);
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedRational->getId())) > 0);
    const int linearCandidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedLinear->getId()));
    CHECK(linearCandidateIndex > 0);
    CHECK(sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedOneEndedLinear->getId())) > 0);
    const int candidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedRationalQuadratic->getId()));
    CHECK(candidateIndex > 0);
    CHECK_FALSE(supported->getFlag(RS2::FlagSelected));
    CHECK_FALSE(supportedRational->getFlag(RS2::FlagSelected));
    CHECK_FALSE(supportedRationalQuadratic->getFlag(RS2::FlagSelected));
    CHECK_FALSE(refused->getFlag(RS2::FlagSelected));
    before.geometry(*clone);

    sourceBox->setCurrentIndex(candidateIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    INFO("edit refusal=" << static_cast<int>(widget.lastEditResult()->refusal)
         << ", worker refusal=" << (widget.lastWorkerResult()
             ? static_cast<int>(widget.lastWorkerResult()->refusal) : -1)
         << ", worker engine=" << (widget.lastWorkerResult() && widget.lastWorkerResult()->engineStatus
             ? static_cast<int>(*widget.lastWorkerResult()->engineStatus) : -1));
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Spline);
    const auto* committed = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committed);
    CHECK(committed->degree == 2);
    CHECK(committed->fitTangentsConstrained);
    CHECK(committed->weights == rationalQuadraticData.weights);
    CHECK(committed->fitStartTangent.distanceTo(
              rationalQuadraticData.fitStartTangent) == 0.0);
    CHECK(committed->fitEndTangent.distanceTo(
              rationalQuadraticData.fitEndTangent) == 0.0);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedRationalQuadratic->getId());

    const int refreshedLinearIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedLinear->getId()));
    REQUIRE(refreshedLinearIndex > 0);
    sourceBox->setCurrentIndex(refreshedLinearIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedLinear = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedLinear);
    CHECK(committedLinear->degree == 1);
    CHECK(committedLinear->fitTangentsConstrained);
    CHECK(committedLinear->fitStartTangent == linearTangentData.fitStartTangent);
    CHECK(committedLinear->fitEndTangent == linearTangentData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() == supportedLinear->getId());

    const int refreshedOneEndedIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedOneEndedLinear->getId()));
    REQUIRE(refreshedOneEndedIndex > 0);
    sourceBox->setCurrentIndex(refreshedOneEndedIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedOneEnded = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedOneEnded);
    CHECK(committedOneEnded->degree == 1);
    CHECK(committedOneEnded->fitTangentsConstrained);
    CHECK(committedOneEnded->fitStartTangent ==
          oneEndedLinearData.fitStartTangent);
    CHECK(committedOneEnded->fitEndTangent ==
          oneEndedLinearData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedOneEndedLinear->getId());

    const int splinePointsIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsIndex >= 0);
    typeBox->setCurrentIndex(splinePointsIndex);
    const int tangentPointsIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(supportedTangentPoints->getId()));
    REQUIRE(tangentPointsIndex > 0);
    sourceBox->setCurrentIndex(tangentPointsIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    const auto* committedTangentPoints = std::get_if<LC_SplinePointsData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committedTangentPoints);
    CHECK(committedTangentPoints->fitTangentsConstrained);
    CHECK(committedTangentPoints->fitStartTangent ==
          tangentPointsData.fitStartTangent);
    CHECK(committedTangentPoints->fitEndTangent ==
          tangentPointsData.fitEndTangent);
    CHECK(sourceBox->currentData().toULongLong() ==
          supportedTangentPoints->getId());
}

TEST_CASE("Tangent spline replacement preserves its typed definition",
          "[gui][dialog][offsetcurve][source][eligibility][tangents]") {
    Fixture f;
    RS_Spline spline{nullptr, RS_SplineData{3, false}};
    REQUIRE(spline.setFitPointsWithTangents(
        {{0, 0}, {2, 3}, {6, 4}, {9, 0}}, {2, 1}, {1, -3}));
    auto* candidate = new RS_Spline(nullptr, spline.getData());
    f.graphic.addEntity(candidate);

    std::unique_ptr<LC_OffsetCurve> clone(
        static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    const auto beforeCache = RS_Spline::geometryFingerprint(clone->getData());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const int splineIndex = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineIndex >= 0);
    typeBox->setCurrentIndex(splineIndex);
    const int candidateIndex = sourceBox->findData(
        QVariant::fromValue<qulonglong>(candidate->getId()));
    REQUIRE(candidateIndex > 0);
    sourceBox->setCurrentIndex(candidateIndex);
    awaitPreparation(widget);

    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    CHECK(widget.lastEditResult()->changed);
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() ==
          LC_OffsetSourceGeometry::Kind::Spline);
    const auto* committed = std::get_if<RS_SplineData>(
        &clone->sourceDefinition()->source.value);
    REQUIRE(committed);
    CHECK(committed->fitTangentsConstrained);
    CHECK(committed->fitStartTangent == spline.getData().fitStartTangent);
    CHECK(committed->fitEndTangent == spline.getData().fitEndTangent);
    const auto expected = LC_OffsetSourceGeometry::capture(*candidate);
    REQUIRE(expected);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
              clone->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
    CHECK(RS_Spline::geometryFingerprint(clone->getData()) != beforeCache);
    CHECK(sourceBox->currentData().toULongLong() == candidate->getId());
    CHECK_FALSE(candidate->getFlag(RS2::FlagSelected));
}

TEST_CASE("Native source picker refuses unrepresentable source variants atomically",
          "[gui][dialog][offsetcurve][source][eligibility]") {
    Fixture f;
    LC_OffsetPolylineData closedSquare{{0, 0}, {0, 0}, true,
        {RS_LineData{{0, 0}, {2, 0}}, RS_LineData{{2, 0}, {2, 2}},
         RS_LineData{{2, 2}, {0, 2}}, RS_LineData{{0, 2}, {0, 0}}}};
    auto polyline = LC_OffsetSourceGeometry{closedSquare}.makeEntity();
    REQUIRE(polyline);
    auto* source = dynamic_cast<RS_Polyline*>(polyline.get());
    REQUIRE(source);
    f.graphic.addEntity(source);
    polyline.release();
    RS_Polyline mixedBulgePolyline;
    mixedBulgePolyline.addVertex({0, 0}, 0.2);
    mixedBulgePolyline.addVertex({8, 0}, -0.2);
    mixedBulgePolyline.addVertex({8, 6});
    mixedBulgePolyline.addVertex({0, 6});
    mixedBulgePolyline.setClosed(true);
    mixedBulgePolyline.endPolyline();
    const auto mixedBulgeSource =
        LC_OffsetSourceGeometry::capture(mixedBulgePolyline);
    REQUIRE(mixedBulgeSource);
    auto mixedPolylineEntity = mixedBulgeSource->makeEntity();
    REQUIRE(mixedPolylineEntity);
    auto* mixedPolyline = dynamic_cast<RS_Polyline*>(mixedPolylineEntity.get());
    REQUIRE(mixedPolyline);
    f.graphic.addEntity(mixedPolyline);
    mixedPolylineEntity.release();
    LC_SplinePointsData smoothFitData{false, false};
    smoothFitData.splinePoints = {{0, 0}, {1, 2}, {2, 0}};
    auto smoothFit = LC_OffsetSourceGeometry{smoothFitData}.makeEntity();
    REQUIRE(smoothFit);
    auto* fitSource = smoothFit.get();
    f.graphic.addEntity(fitSource);
    smoothFit.release();
    RS_SplineData unweightedSpline{1, false};
    unweightedSpline.controlPoints = {{0, 0}, {1, 0}, {2, 0}};
    unweightedSpline.knotslist = {0, 0, .5, 1, 1};
    auto plainSpline = std::make_unique<RS_Spline>(nullptr, unweightedSpline);
    auto* plainSplineSource = plainSpline.get();
    f.graphic.addEntity(plainSplineSource);
    plainSpline.release();

    std::unique_ptr<LC_OffsetCurve> clone(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort());
    widget.setEntity(clone.get());
    auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
    auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
    REQUIRE(typeBox); REQUIRE(sourceBox);
    const auto verifyRefusal = [&](LC_OffsetSourceGeometry::Kind kind, RS_Entity& candidate) {
        CAPTURE(kind, candidate.rtti());
        const Snapshot before(*clone);
        const int typeIndex = typeBox->findData(static_cast<int>(kind));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        int sourceIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i)
            if (sourceBox->itemData(i).toULongLong() == candidate.getId()) sourceIndex = i;
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        CHECK_FALSE(*widget.lastEditResult());
        CHECK_FALSE(widget.lastEditResult()->changed);
        CHECK_FALSE(clone->sourceDefinition());
        before.geometry(*clone);
        CHECK_FALSE(candidate.getFlag(RS2::FlagSelected));
        auto* refusal = widget.findChild<QLabel*>("lRefusal");
        REQUIRE(refusal);
        CHECK_FALSE(refusal->text().isEmpty());
    };
    const auto verifyPolylineReplacement = [&](RS_Polyline& candidate) {
        const auto expected = LC_OffsetSourceGeometry::capture(candidate);
        REQUIRE(expected);
        REQUIRE(expected->kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        const auto beforeCache = RS_Spline::geometryFingerprint(clone->getData());
        const int typeIndex = typeBox->findData(
            static_cast<int>(LC_OffsetSourceGeometry::Kind::Polyline));
        REQUIRE(typeIndex >= 0);
        typeBox->setCurrentIndex(typeIndex);
        int sourceIndex = -1;
        for (int i = 0; i < sourceBox->count(); ++i)
            if (sourceBox->itemData(i).toULongLong() == candidate.getId()) sourceIndex = i;
        REQUIRE(sourceIndex >= 0);
        sourceBox->setCurrentIndex(sourceIndex);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult());
        REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed);
        REQUIRE(clone->sourceDefinition());
        CHECK(clone->sourceDefinition()->source.kind() ==
              LC_OffsetSourceGeometry::Kind::Polyline);
        CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(
                  clone->sourceDefinition()->source) ==
              LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*expected));
        CHECK(RS_Spline::geometryFingerprint(clone->getData()) != beforeCache);
        CHECK(sourceBox->currentData().toULongLong() == candidate.getId());
        CHECK_FALSE(candidate.getFlag(RS2::FlagSelected));
    };
    verifyPolylineReplacement(*source);
    verifyPolylineReplacement(*mixedPolyline);

    const int splinePointsType = typeBox->findData(
        static_cast<int>(LC_OffsetSourceGeometry::Kind::SplinePoints));
    REQUIRE(splinePointsType >= 0);
    typeBox->setCurrentIndex(splinePointsType);
    int fitIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == fitSource->getId()) fitIndex = i;
    REQUIRE(fitIndex >= 0);
    sourceBox->setCurrentIndex(fitIndex);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::SplinePoints);
    const auto capturedFit = LC_OffsetSourceGeometry::capture(*fitSource);
    REQUIRE(capturedFit);
    CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(clone->sourceDefinition()->source) ==
          LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*capturedFit));

    const int splineType = typeBox->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Spline));
    REQUIRE(splineType >= 0);
    typeBox->setCurrentIndex(splineType);
    int plainSplineIndex = -1;
    for (int i = 0; i < sourceBox->count(); ++i)
        if (sourceBox->itemData(i).toULongLong() == plainSplineSource->getId()) plainSplineIndex = i;
    REQUIRE(plainSplineIndex >= 0);
    sourceBox->setCurrentIndex(plainSplineIndex);
    awaitPreparation(widget);
    const auto* refusalLabel = widget.findChild<QLabel*>("lRefusal");
    INFO("plain spline replacement attempts=" << widget.editAttemptCount()
         << ", busy=" << widget.isPreparing()
         << ", selected id=" << sourceBox->currentData().toULongLong()
         << ", ui refusal=" << (refusalLabel ? refusalLabel->text().toStdString() : "missing")
         << ", worker refusal=" << (widget.lastWorkerResult()
             ? static_cast<int>(widget.lastWorkerResult()->refusal) : -1));
    REQUIRE(widget.lastEditResult());
    REQUIRE(*widget.lastEditResult());
    REQUIRE(clone->sourceDefinition());
    CHECK(clone->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Spline);
    REQUIRE(std::holds_alternative<RS_SplineData>(clone->sourceDefinition()->source.value));
    CHECK(std::get<RS_SplineData>(clone->sourceDefinition()->source.value).weights.empty());
}

TEST_CASE("Native field Return followed by focus out does not submit twice",
          "[gui][dialog][offsetcurve][noop]") {
    Fixture f;
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort()); widget.setEntity(f.curve.get());
    widget.show(); widget.activateWindow(); QApplication::processEvents();
    auto& editor = edit(widget, "leDistance");
    type(editor, ".3"); key(editor, Qt::Key_Return);
    REQUIRE(widget.isPreparing());
    key(editor, Qt::Key_Tab);
    CHECK(widget.editAttemptCount() == 1);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(widget.editAttemptCount() == 1); const Snapshot after(*f.curve);
    key(editor, Qt::Key_Tab); QApplication::processEvents();
    CHECK(widget.editAttemptCount() == 1); after.exact(*f.curve);
}

TEST_CASE("Native dialog refresh preserves another unfinished field",
          "[gui][dialog][offsetcurve][fields]") {
    Fixture f; f.show(); auto& widget = native(*f.dialog);
    auto& distance = edit(widget, "leDistance");
    type(distance, ".3");
    REQUIRE(distance.hasFocus());
    // Toggling by a keyboard event does not need to steal the dirty editor's focus.
    auto* side = widget.findChild<QCheckBox*>("cbTowardCentre"); REQUIRE(side);
    key(*side, Qt::Key_Space);
    REQUIRE(widget.isPreparing());
    awaitPreparation(widget);
    CHECK(distance.isModified()); CHECK(distance.text() == ".3");
    CHECK(distance.hasFocus());
    widget.finishPendingInput();
    awaitPreparation(widget);
    CHECK(f.curve->definition().distance == .3);
    CHECK(f.curve->definition().towardCentre); CHECK(widget.editAttemptCount() == 2);
}

TEST_CASE("Native dialog source coordinates and bearings honor UCS while parameters stay raw",
          "[gui][dialog][offsetcurve][ucs]") {
    Fixture f;
    f.view.getViewPort()->createUCS(RS_Vector{10, 20}, RS_Math::deg2rad(90.));
    f.show(); auto& widget = native(*f.dialog);
    enter(widget, "leCenterX", "2");
    const auto center = f.view.getViewPort()->toUCS(f.curve->definition().basis.center);
    CHECK(center.x == Catch::Approx(2)); CHECK(center.y == Catch::Approx(10));
    enter(widget, "leRotation", "15");
    auto* viewport = f.view.getViewPort();
    const auto bearing = viewport->toBasisUCSAngle(viewport->toUCSAngle(f.curve->definition().basis.majorP.angle()));
    CHECK(bearing == Catch::Approx(RS_Math::deg2rad(15.)));
    enter(widget, "leAngle1", "1");
    CHECK(f.curve->definition().basis.angle1 == Catch::Approx(RS_Math::deg2rad(1.)));
}

TEST_CASE("Native dialog unavailable definitions disable geometry but retain attribute editors",
          "[gui][dialog][offsetcurve][state]") {
    for (bool undefined : {false, true}) {
        Fixture f;
        if (undefined) f.curve->scale(RS_Vector{0, 0}, RS_Vector{2, 3});
        else f.curve->getData().controlPoints.front().x += .25;
        const Snapshot before(*f.curve); f.show(); auto& widget = native(*f.dialog);
        CHECK_FALSE(edit(widget, "leDistance").isEnabled());
        CHECK_FALSE(widget.findChild<LC_PointPickButton*>("wPickPointCenter")->isEnabled());
        CHECK(f.dialog->findChild<QG_LayerBox*>("cbLayer")->isEnabled());
        CHECK(f.dialog->findChild<QG_WidgetPen*>("wPen")->isEnabled());
        CHECK(widget.editAttemptCount() == 0); before.exact(*f.curve);
    }
}

TEST_CASE("Native dialog computed length refuses unsafe display caches without geometry work",
          "[gui][dialog][offsetcurve][state]") {
    for (unsigned damage = 0; damage < 3; ++damage) {
        Fixture f;
        auto* child = f.curve->entityAt(0);
        REQUIRE(child);
        const auto restoreParent = qScopeGuard([&] {
            if (damage == 2) child->setParent(f.curve.get());
        });
        if (damage == 0) f.curve->clear();
        if (damage == 1) {
            auto* line = dynamic_cast<RS_Line*>(child);
            REQUIRE(line);
            line->setEndpoint({std::numeric_limits<double>::quiet_NaN(), 1});
        }
        if (damage == 2) child->setParent(nullptr);
        f.show();
        auto& widget = native(*f.dialog);
        auto* length = widget.findChild<QLabel*>("lLengthValue");
        REQUIRE(length);
        CHECK(length->text() == "Unavailable");
        CHECK(widget.editAttemptCount() == 0);
        CHECK_FALSE(widget.lastEditResult());
    }
}

TEST_CASE("Native dialog rechecks a cache invalidated after population",
          "[gui][dialog][offsetcurve][state]") {
    Fixture f; f.show(); auto& widget = native(*f.dialog);
    f.curve->getData().controlPoints.front().x += .25;
    const Snapshot before(*f.curve);
    enter(widget, "leMajor", "-1");
    REQUIRE(widget.lastEditResult());
    CHECK(widget.lastEditResult()->refusal == LC_OffsetCurveRefusal::Inconsistent);
    CHECK(widget.lastEditResult()->engineRuns == 0); before.exact(*f.curve);
    CHECK_FALSE(edit(widget, "leDistance").isEnabled());
}

TEST_CASE("Native dialog real helper preparation keeps the Qt heartbeat alive and seals its clone",
          "[gui][dialog][offsetcurve][async][worker][heartbeat]") {
    Fixture f; requireNativeHelper();
    const Snapshot original(*f.curve);
    auto clone = std::unique_ptr<LC_OffsetCurve>(static_cast<LC_OffsetCurve*>(f.curve->clone()));
    REQUIRE(clone);
    NativeWidget widget;
    widget.setGraphicViewport(f.view.getViewPort()); widget.setEntity(clone.get());
    widget.show(); widget.activateWindow(); QApplication::processEvents();
    const Snapshot before(*clone);
    std::vector<bool> busyChanges;
    QObject observer;
    QObject::connect(&widget, &NativeWidget::preparationBusyChanged, &observer,
        [&](bool busy) { busyChanges.push_back(busy); });
    unsigned heartbeats = 0, busyHeartbeats = 0;
    QTimer heartbeat;
    QObject::connect(&heartbeat, &QTimer::timeout, &observer, [&] {
        ++heartbeats;
        if (widget.isPreparing()) ++busyHeartbeats;
    });
    heartbeat.start(0);
    submitInput(widget, "leDistance", ".3");
    REQUIRE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.editAttemptCount() == 1);
    before.exact(*clone); original.exact(*f.curve);
    awaitPreparation(widget);
    heartbeat.stop();
    CHECK(heartbeats > 0); CHECK(busyHeartbeats > 0);
    CHECK((busyChanges == std::vector<bool>{true, false}));
    REQUIRE(widget.lastEditResult()); const auto& result = *widget.lastEditResult();
    REQUIRE(result); CHECK(result.changed); CHECK(result.engineRuns == 1);
    REQUIRE(result.engineStatus); CHECK(*result.engineStatus == LC_CurveOffsetStatus::Ok);
    REQUIRE(result.checkReason); CHECK(*result.checkReason == LC_OffsetCheckResult::Reason::None);
    CHECK(result.checkWork.cacheSpans > 0); CHECK(result.checkWork.vertices > 0);
    checkGeneratedWorkerStages(widget);
    CHECK(clone->definition().distance == .3); CHECK(clone->hasEditableDefinition());
    CHECK(clone->getId() == before.id); CHECK(clone->getParent() == before.parent);
    CHECK(clone->sourceHandle() == before.handle); CHECK(clone->getFlags() == before.flags);
    CHECK(clone->getPen(false) == before.pen); CHECK(clone->getLayer() == before.layer);
    original.exact(*f.curve);
}

TEST_CASE("Native dialog exact translations remain immediate without a preparation job",
          "[gui][dialog][offsetcurve][async][noop]") {
    Fixture f; f.curve = makeDyadicRing(f.graphic); f.show(); auto& widget = native(*f.dialog);
    std::vector<bool> busyChanges;
    QObject observer;
    QObject::connect(&widget, &NativeWidget::preparationBusyChanged, &observer,
        [&](bool busy) { busyChanges.push_back(busy); });
    const Snapshot before(*f.curve);
    submitInput(widget, "leCenterX", "4");
    CHECK_FALSE(widget.isPreparing()); CHECK(busyChanges.empty());
    CHECK_FALSE(widget.lastWorkerResult());
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 0);
    CHECK(widget.editAttemptCount() == 1);
    CHECK(f.curve->definition().basis.center.x == 4);
    CHECK(f.curve->getId() == before.id); CHECK(f.curve->hasEditableDefinition());
    REQUIRE(f.curve->getData().controlPoints.size() == before.spline.controlPoints.size());
    for (std::size_t i = 0; i < before.spline.controlPoints.size(); ++i)
        pointEqual(f.curve->getData().controlPoints[i], before.spline.controlPoints[i] + RS_Vector{4, 0});
    CHECK(f.curve->getData().knotslist == before.spline.knotslist);
    CHECK(f.curve->getData().weights == before.spline.weights);
    REQUIRE(f.curve->cachedDefinitionGrips().size() == before.grips.size());
    for (std::size_t i = 0; i < before.grips.size(); ++i)
        pointEqual(f.curve->cachedDefinitionGrips()[i], before.grips[i] + RS_Vector{4, 0});
    auto expected = before.definition; expected.basis.center = RS_Vector{4, 0};
    definitionEqual(f.curve->definition(), expected);
    CHECK(bits(f.curve->checkedWorldTolerance()) == bits(before.tolerance));
    CHECK(f.curve->getParent() == before.parent); CHECK(f.curve->getPen(false) == before.pen);
    CHECK(f.curve->sourceHandle() == before.handle); CHECK(f.curve->getLayer() == before.layer);
}

TEST_CASE("Native dialog explicit cancellation and rejection suppress late helper replies and recover",
          "[gui][dialog][offsetcurve][async][cancel]") {
    for (const bool reject : {false, true}) {
        CAPTURE(reject);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        const Snapshot before(*f.curve);
        submitInput(widget, "leDistance", ".3");
        REQUIRE(widget.isPreparing()); before.exact(*f.curve);
        if (reject) f.dialog->reject();
        else widget.cancelPreparation();
        CHECK_FALSE(widget.isPreparing());
        if (reject) CHECK_FALSE(f.dialog->isVisible());
        observeCancelledReplies();
        before.exact(*f.curve);
        if (reject) {
            f.dialog->show(); f.dialog->activateWindow(); QApplication::processEvents();
        }
        enter(widget, "leDistance", ".4");
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 1);
        CHECK(widget.editAttemptCount() == 2); CHECK(f.curve->definition().distance == .4);
        CHECK(f.curve->hasEditableDefinition()); CHECK(f.curve->getId() == before.id);
    }
}

TEST_CASE("Native widget rebinding or clearing its target cancels the old helper generation",
          "[gui][dialog][offsetcurve][async][rebind]") {
    for (const bool clear : {false, true}) {
        CAPTURE(clear);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        auto replacement = makeArc(f.graphic);
        const auto detachTarget = qScopeGuard([&] { widget.setEntity(nullptr); });
        const Snapshot before(*f.curve), other(*replacement);
        submitInput(widget, "leDistance", ".3");
        REQUIRE(widget.isPreparing());
        widget.setEntity(clear ? nullptr : replacement.get());
        CHECK_FALSE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
        CHECK(widget.editAttemptCount() == 0);
        CHECK(widget.editedEntity() == (clear ? nullptr : replacement.get()));
        observeCancelledReplies();
        before.exact(*f.curve); other.exact(*replacement);
        widget.setEntity(replacement.get());
        enter(widget, "leDistance", ".4");
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->engineRuns == 1); CHECK(widget.editAttemptCount() == 1);
        CHECK(replacement->definition().distance == .4); CHECK(replacement->hasEditableDefinition());
        before.exact(*f.curve);
    }
}

TEST_CASE("Native widget destruction cancels an outstanding real helper without applying its reply",
          "[gui][dialog][offsetcurve][async][destruction]") {
    Fixture f; requireNativeHelper(); const Snapshot before(*f.curve);
    auto widget = std::make_unique<NativeWidget>();
    widget->setGraphicViewport(f.view.getViewPort()); widget->setEntity(f.curve.get());
    widget->show(); widget->activateWindow(); QApplication::processEvents();
    const QPointer<NativeWidget> live(widget.get());
    submitInput(*widget, "leDistance", ".3");
    REQUIRE(widget->isPreparing()); before.exact(*f.curve);
    QElapsedTimer elapsed; elapsed.start();
    widget.reset();
    CHECK(live.isNull()); CHECK(elapsed.elapsed() < preparationWatchdogMs);
    observeCancelledReplies(); before.exact(*f.curve);
    f.show(); enter(native(*f.dialog), "leDistance", ".4");
    REQUIRE(native(*f.dialog).lastEditResult()); REQUIRE(*native(*f.dialog).lastEditResult());
    CHECK(native(*f.dialog).lastEditResult()->engineRuns == 1);
    CHECK(f.curve->definition().distance == .4); CHECK(f.curve->hasEditableDefinition());
}

TEST_CASE("Native dialog rapid axis proposals supersede pending preparation",
          "[gui][dialog][offsetcurve][async][supersession]") {
    Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
    const Snapshot before(*f.curve);
    submitInput(widget, "leDistance", ".3"); REQUIRE(widget.isPreparing());
    submitInput(widget, "leMajor", "1.25");
    submitInput(widget, "leMinor", ".875");
    REQUIRE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
    CHECK(widget.editAttemptCount() == 3); before.exact(*f.curve);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 1);
    CHECK(widget.lastEditResult()->checkWork.cacheSpans > 0);
    auto expected = before.definition;
    expected.distance = .3; expected.basis.majorP = RS_Vector{1.25, 0};
    expected.basis.ratio = .875 / 1.25;
    const RS_Ellipse expectedSource{nullptr, expected.basis};
    expected.basis = expectedSource.getData();
    definitionEqual(f.curve->definition(), expected);
    CHECK(f.curve->hasEditableDefinition()); CHECK(f.curve->getId() == before.id);
    const Snapshot latest(*f.curve);
    observeCancelledReplies(); latest.exact(*f.curve);
    CHECK(widget.editAttemptCount() == 3);
}

TEST_CASE("Native dialog invalid axis input cancels pending preparation and can recover",
          "[gui][dialog][offsetcurve][async][supersession][refusal]") {
    for (const auto& input : {QString("not_a_number("), QString("-1")}) {
        CAPTURE(input);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        const Snapshot before(*f.curve);
        submitInput(widget, "leDistance", ".3"); REQUIRE(widget.isPreparing());
        submitInput(widget, "leMajor", input);
        CHECK_FALSE(widget.isPreparing()); before.exact(*f.curve);
        CHECK_FALSE(widget.lastEditResult());
        CHECK_FALSE(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
        const auto attempts = widget.editAttemptCount();
        CHECK(attempts == 1);
        observeCancelledReplies(); before.exact(*f.curve);
        CHECK(widget.editAttemptCount() == attempts);
        enter(widget, "leDistance", ".4");
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->engineRuns == 1);
        CHECK(f.curve->definition().distance == .4); CHECK(f.curve->hasEditableDefinition());
        CHECK(widget.editAttemptCount() == 2);
    }
}

TEST_CASE("Native dialog direct Accept and field Return veto pending preparation then accept once",
          "[gui][dialog][offsetcurve][async][accept][return]") {
    for (const bool returnKey : {false, true}) {
        CAPTURE(returnKey);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        const Snapshot before(*f.curve);
        unsigned accepted = 0;
        QObject observer;
        QObject::connect(f.dialog.get(), &QDialog::accepted, &observer, [&] { ++accepted; });
        auto& editor = edit(widget, "leDistance"); type(editor, ".3");
        if (returnKey) key(editor, Qt::Key_Return);
        else f.dialog->accept();
        CHECK(f.dialog->isVisible()); REQUIRE(widget.isPreparing());
        CHECK(accepted == 0); CHECK(widget.editAttemptCount() == 1);
        CHECK_FALSE(widget.lastEditResult()); before.exact(*f.curve);
        key(editor, Qt::Key_Return);
        CHECK(f.dialog->isVisible()); CHECK(accepted == 0); CHECK(widget.editAttemptCount() == 1);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->engineRuns == 1);
        const Snapshot prepared(*f.curve);
        if (returnKey) key(editor, Qt::Key_Return);
        else f.dialog->accept();
        CHECK_FALSE(f.dialog->isVisible()); CHECK(f.dialog->result() == QDialog::Accepted);
        CHECK(accepted == 1); CHECK(widget.editAttemptCount() == 1);
        prepared.exact(*f.curve);
    }
}

TEST_CASE("Native dialog point picker closure is vetoed until focused pending input finishes",
          "[gui][dialog][offsetcurve][async][picker]") {
    Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
    auto* picker = widget.findChild<LC_PointPickButton*>("wPickPointCenter"); REQUIRE(picker);
    const Snapshot before(*f.curve);
    type(edit(widget, "leDistance"), ".3");
    click(*picker->getButton());
    REQUIRE(widget.isPreparing()); CHECK(f.dialog->isVisible());
    CHECK(f.dialog->isInteractiveInputRequested() == Input::NOTNEEDED);
    CHECK(f.dialog->getInteractiveInputTag().isEmpty());
    before.exact(*f.curve);
    awaitPreparation(widget);
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(widget.lastEditResult()->engineRuns == 1); CHECK(widget.editAttemptCount() == 1);
    const Snapshot prepared(*f.curve);
    click(*picker->getButton());
    CHECK_FALSE(f.dialog->isVisible()); CHECK(f.dialog->result() == QDialog::Accepted);
    CHECK(f.dialog->isInteractiveInputRequested() == Input::POINT);
    CHECK(f.dialog->getInteractiveInputTag() == "center");
    prepared.exact(*f.curve);
}

TEST_CASE("Native dialog helper replies cannot overwrite a changed input snapshot",
          "[gui][dialog][offsetcurve][async][snapshot][stale]") {
    for (unsigned change = 0; change < 4; ++change) {
        CAPTURE(change);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        submitInput(widget, "leDistance", ".3"); REQUIRE(widget.isPreparing());
        if (change == 0) f.curve->getData().controlPoints.front().x += .125;
        if (change == 1) {
            auto basis = f.curve->definition().basis; basis.center = RS_Vector{2, -3};
            const auto translated = f.curve->setBasis(basis);
            REQUIRE(translated); REQUIRE(translated.changed); CHECK(translated.engineRuns <= 1);
        }
        if (change == 2) f.curve->setSourceHandle(0x99);
        if (change == 3) {
            auto* line = dynamic_cast<RS_Line*>(f.curve->entityAt(0)); REQUIRE(line);
            line->setEndpoint(line->getEndpoint() + RS_Vector{.125, 0});
        }
        const Snapshot changed(*f.curve);
        awaitPreparation(widget);
        changed.exact(*f.curve); CHECK(f.curve->definition().distance == .25);
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
        CHECK(widget.editAttemptCount() == 1);
        observeCancelledReplies(); changed.exact(*f.curve);
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
    }
}

TEST_CASE("Native dialog revoked preparation guards retain child stages without adopting the reply",
          "[gui][dialog][offsetcurve][async][context][guard][worker]") {
    for (const bool constructorGuard : {false, true}) {
        CAPTURE(constructorGuard);
        Fixture f; requireNativeHelper();
        bool current = true;
        unsigned guardCalls = 0;
        const auto guard = [&] {
            ++guardCalls;
            return current;
        };
        if (constructorGuard) f.show(guard);
        else f.show();
        auto& widget = native(*f.dialog);
        if (!constructorGuard) widget.setPreparationGuard(guard);
        const auto clearGuard = qScopeGuard([&] {
            widget.cancelPreparation(); widget.setPreparationGuard({});
        });
        const Snapshot before(*f.curve);
        submitInput(widget, "leDistance", ".3");
        REQUIRE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
        CHECK_FALSE(widget.lastWorkerResult()); before.exact(*f.curve);
        const auto admittedCalls = guardCalls; REQUIRE(admittedCalls > 0);
        current = false; // Revoke owner authority before Qt can deliver the real child's reply.
        awaitPreparation(widget);
        CHECK(guardCalls > admittedCalls);
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
        CHECK(widget.editAttemptCount() == 1); CHECK(widget.editedEntity() == f.curve.get());
        CHECK_FALSE(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
        CHECK(f.graphic.countUndoCycles() == 0); before.exact(*f.curve);
        observeCancelledReplies();
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
        before.exact(*f.curve);
        current = true;
        submitInput(widget, "leDistance", ".3");
        REQUIRE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
        CHECK_FALSE(widget.lastWorkerResult()); before.exact(*f.curve);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 1);
        checkGeneratedWorkerStages(widget);
        CHECK(widget.editAttemptCount() == 2); CHECK(widget.editedEntity() == f.curve.get());
        CHECK(f.curve->definition().distance == .3); CHECK(f.curve->hasEditableDefinition());
        CHECK(f.curve->getId() == before.id); CHECK(f.curve->getParent() == before.parent);
        CHECK(f.curve->getLayer() == before.layer); CHECK(f.curve->getPen(false) == before.pen);
        CHECK(f.curve->sourceHandle() == before.handle); CHECK(f.curve->getFlags() == before.flags);
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
        CHECK(f.graphic.countUndoCycles() == 0);
    }
}

TEST_CASE("Native widget viewport or document context swaps invalidate pending helper replies",
          "[gui][dialog][offsetcurve][async][context][stale]") {
    for (const bool viewportSwap : {false, true}) {
        CAPTURE(viewportSwap);
        Fixture f; requireNativeHelper();
        Graphic other; other.initForNewDocument(); other.onLoadingCompleted();
        lc::test::TestGraphicView otherView; otherView.setDocument(&other);
        auto* currentView = &f.view;
        f.show([&] { return currentView == &f.view && currentView->getDocument() == &f.graphic; });
        auto& widget = native(*f.dialog);
        const auto restoreContext = qScopeGuard([&] {
            widget.cancelPreparation(); widget.setPreparationGuard({});
            widget.setGraphicViewport(f.view.getViewPort());
            f.view.setDocument(&f.graphic);
        });
        const Snapshot before(*f.curve);
        submitInput(widget, "leDistance", ".3"); REQUIRE(widget.isPreparing());
        if (viewportSwap) {
            currentView = &otherView; widget.setGraphicViewport(currentView->getViewPort());
        }
        else f.view.setDocument(&other);
        awaitPreparation(widget);
        before.exact(*f.curve); CHECK(other.isEmpty());
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
        CHECK(f.graphic.countUndoCycles() == 0); CHECK(other.countUndoCycles() == 0);
        observeCancelledReplies(); before.exact(*f.curve);
        CHECK_FALSE(widget.lastEditResult()); checkGeneratedWorkerStages(widget);
    }
}

TEST_CASE("Native dialog angle direction changes revoke pending helper adoption",
          "[gui][dialog][offsetcurve][async][context][angle-direction]") {
    Fixture f; requireNativeHelper();
    f.graphic.setAnglesBase(M_PI);
    f.show(); auto& widget = native(*f.dialog);
    const Snapshot before(*f.curve);
    auto* viewport = f.view.getViewPort();
    const auto zero = viewport->toWorldAngle(viewport->toAbsUCSAngle(0));
    const auto nonzero = viewport->toWorldAngle(viewport->toAbsUCSAngle(.25));
    const bool direction = f.graphic.areAnglesCounterClockWise();
    submitInput(widget, "leDistance", ".3"); REQUIRE(widget.isPreparing());
    f.graphic.setAnglesCounterClockwise(!direction);
    CHECK(viewport->toWorldAngle(viewport->toAbsUCSAngle(0)) == zero);
    CHECK(viewport->toWorldAngle(viewport->toAbsUCSAngle(.25)) != nonzero);
    awaitPreparation(widget);
    before.exact(*f.curve); CHECK_FALSE(widget.lastEditResult());
    checkGeneratedWorkerStages(widget);
    CHECK(f.graphic.countUndoCycles() == 0);
    f.graphic.setAnglesCounterClockwise(direction);
    enter(widget, "leDistance", ".4");
    REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
    CHECK(f.curve->definition().distance == .4);
}

TEST_CASE("Actual native Edit Properties commits once and undo redo preserve native state",
          "[gui][dialog][offsetcurve][action][undo]") {
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{4, 1}, {8, 1}}},
        LC_OffsetSourceGeometry{RS_ArcData{{4, 1}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{4, 1}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (const auto& source : sources) {
        CAPTURE(source.kind());
        ActionFixture f;
        auto entity = source.makeEntity();
        REQUIRE(entity);
        auto* replacement = entity.get();
        f.graphic.addEntity(replacement);
        entity.release();
        const auto replacementGeometry = LC_OffsetSourceGeometry::capture(*replacement);
        REQUIRE(replacementGeometry);
        REQUIRE(replacementGeometry->kind() == source.kind());
        const Snapshot before(*f.original);
        std::unique_ptr<Snapshot> edited;
        LC_OffsetSourceDefinition committedSource;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1); auto& widget = native(dialog);
            auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
            auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
            REQUIRE(typeBox); REQUIRE(sourceBox);
            const int typeIndex = typeBox->findData(static_cast<int>(source.kind()));
            REQUIRE(typeIndex >= 0);
            typeBox->setCurrentIndex(typeIndex);
            int sourceIndex = -1;
            for (int i = 0; i < sourceBox->count(); ++i)
                if (sourceBox->itemData(i).toULongLong() == replacement->getId()) sourceIndex = i;
            REQUIRE(sourceIndex >= 0);
            sourceBox->setCurrentIndex(sourceIndex);
            awaitPreparation(widget);
            REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
            CHECK(widget.lastEditResult()->engineRuns == 1);
            REQUIRE(widget.editedEntity());
            if (source.kind() == LC_OffsetSourceGeometry::Kind::Ellipse) {
                CHECK(widget.editedEntity()->hasEditableDefinition());
                const LC_OffsetSourceGeometry actual{widget.editedEntity()->definition().basis};
                CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(actual) ==
                      LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*replacementGeometry));
            } else {
                REQUIRE(widget.editedEntity()->sourceDefinition());
                CHECK(widget.editedEntity()->sourceDefinition()->source.kind() == source.kind());
            }
            edited = std::make_unique<Snapshot>(*widget.editedEntity());
            if (widget.editedEntity()->sourceDefinition())
                committedSource = *widget.editedEntity()->sourceDefinition();
            before.exact(f.current());
            button(dialog, QDialogButtonBox::Ok);
            CHECK(widget.editAttemptCount() == 1);
        });
        CHECK(f.graphic.countUndoCycles() == 1);
        auto& committed = f.current();
        CHECK(&committed != f.original);
        if (source.kind() == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK(committed.hasEditableDefinition());
            CHECK_FALSE(committed.sourceDefinition());
            const LC_OffsetSourceGeometry actual{committed.definition().basis};
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(actual) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*replacementGeometry));
        } else {
            REQUIRE(committed.sourceDefinition());
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceDefinition(*committed.sourceDefinition()) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceDefinition(committedSource));
            CHECK(committed.sourceDefinition()->source.kind() == source.kind());
        }
        CHECK(committed.getPen(false) == before.pen);
        REQUIRE(edited); edited->geometry(committed); // Accept must not rebuild the display children.
        const Snapshot after(committed);
        REQUIRE(f.graphic.undo()); CHECK(&f.current() == f.original); before.geometry(f.current(), false);
        CHECK_FALSE(f.current().sourceDefinition());
        CHECK(f.current().hasEditableDefinition());
        REQUIRE(f.graphic.redo()); CHECK(&f.current() == &committed); after.geometry(f.current(), false);
        if (source.kind() == LC_OffsetSourceGeometry::Kind::Ellipse) {
            CHECK_FALSE(f.current().sourceDefinition());
            const LC_OffsetSourceGeometry actual{f.current().definition().basis};
            CHECK(LC_OffsetWorkerRequest::Values::encodeSourceGeometry(actual) ==
                  LC_OffsetWorkerRequest::Values::encodeSourceGeometry(*replacementGeometry));
        } else {
            REQUIRE(f.current().sourceDefinition());
            CHECK(f.current().sourceDefinition()->source.kind() == source.kind());
        }
        CHECK(f.graphic.countUndoCycles() == 1);
    }
}

TEST_CASE("Actual native Edit Properties cancellation discards prepared source-family replacements",
          "[gui][dialog][offsetcurve][action][cancel][source][matrix]") {
    RS_SplineData spline{2, false};
    spline.controlPoints = {{0, 0}, {1, 2}, {3, 0}};
    spline.knotslist = {0, 0, 0, 1, 1, 1};
    spline.weights = {1, .7, 1};
    LC_SplinePointsData splinePoints{false, false};
    splinePoints.useControlPoints = true;
    splinePoints.controlPoints = {{0, 0}, {1, 1}, {2, 0}};
    const std::array<LC_OffsetSourceGeometry, 9> sources{
        LC_OffsetSourceGeometry{RS_EllipseData{{0, 0}, {5, 0}, .5, 0, 1.5, false}},
        LC_OffsetSourceGeometry{spline},
        LC_OffsetSourceGeometry{splinePoints},
        LC_OffsetSourceGeometry{LC_ParabolaData{{RS_Vector{0, 1}, RS_Vector{1, 0}, RS_Vector{2, 1}}}},
        LC_OffsetSourceGeometry{LC_HyperbolaData{{0, 0}, {2, 0}, .5, -.5, .5}},
        LC_OffsetSourceGeometry{RS_LineData{{4, 1}, {8, 1}}},
        LC_OffsetSourceGeometry{RS_ArcData{{4, 1}, 2, .25, 1.5, false}},
        LC_OffsetSourceGeometry{RS_CircleData{{4, 1}, 2}},
        LC_OffsetSourceGeometry{LC_OffsetPolylineData{{0, 0}, {2, 2}, false,
            {RS_ArcData{{1, 0}, 1, M_PI, 0, false}, RS_LineData{{2, 0}, {2, 2}}}}}
    };

    for (const auto& source : sources) {
        CAPTURE(source.kind());
        ActionFixture f;
        auto entity = source.makeEntity();
        REQUIRE(entity);
        auto* candidate = entity.get();
        f.graphic.addEntity(candidate);
        entity.release();
        const Snapshot before(*f.original);
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1);
            auto& widget = native(dialog);
            auto* typeBox = widget.findChild<QComboBox*>("cbSourceType");
            auto* sourceBox = widget.findChild<QComboBox*>("cbSource");
            REQUIRE(typeBox); REQUIRE(sourceBox);
            const int typeIndex = typeBox->findData(static_cast<int>(source.kind()));
            REQUIRE(typeIndex >= 0);
            typeBox->setCurrentIndex(typeIndex);
            int sourceIndex = -1;
            for (int i = 0; i < sourceBox->count(); ++i)
                if (sourceBox->itemData(i).toULongLong() == candidate->getId()) sourceIndex = i;
            REQUIRE(sourceIndex >= 0);
            sourceBox->setCurrentIndex(sourceIndex);
            awaitPreparation(widget);
            REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
            CHECK((widget.editedEntity()->sourceDefinition().has_value() ||
                   widget.editedEntity()->hasEditableDefinition()));
            before.exact(f.current());
            button(dialog, QDialogButtonBox::Cancel);
        });
        CHECK(f.graphic.countUndoCycles() == 0);
        CHECK(&f.current() == f.original);
        before.exact(f.current());
        CHECK_FALSE(f.current().sourceDefinition());
        CHECK(f.current().hasEditableDefinition());
    }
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

TEST_CASE("Queued native dialog lock or removal before Accept never replaces and releases its clone",
          "[gui][dialog][offsetcurve][action][stale][ownership]") {
    for (const bool remove : {false, true}) {
        CAPTURE(remove);
        ActionFixture f;
        auto* marker = makePendingRedo(f);
        const Snapshot source(*f.original);
        const auto history = dialogUndoHistory(f.graphic);
        const auto initialCount = f.graphic.count();
        const auto cycles = f.graphic.countUndoCycles();
        std::weak_ptr<DRW_Variant> cloneLifetime;
        std::exception_ptr queuedError;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1);
            auto& widget = native(dialog);
            enter(widget, "leDistance", ".3");
            REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
            REQUIRE(widget.lastEditResult()->engineRuns == 1);
            cloneLifetime = cloneOnlyWitness(widget);
            REQUIRE_FALSE(cloneLifetime.expired());
            queueNativeAccept(dialog, queuedError, [&] {
                if (remove) {
                    auto* original = f.original;
                    f.original = nullptr;
                    REQUIRE(f.graphic.removeEntity(original)); // actual owned deletion, not just a flag
                } else {
                    REQUIRE(f.original->getLayer(false));
                    f.original->getLayer(false)->lock(true);
                }
            });
        });
        if (queuedError) std::rethrow_exception(queuedError);
        CHECK(cloneLifetime.expired());
        CHECK(f.graphic.count() == initialCount - (remove ? 1u : 0u));
        CHECK(f.graphic.countUndoCycles() == cycles);
        CHECK(dialogUndoHistory(f.graphic) == history);
        CHECK_FALSE(f.graphic.isModified());
        REQUIRE_FALSE(f.context.messages.isEmpty());
        CHECK(f.context.messages.last().contains("not applied"));
        CHECK(f.action->mayBeTerminatedExternally());
        if (!remove) {
            source.exact(*f.original);
            f.original->getLayer(false)->lock(false);
        }
        REQUIRE(f.graphic.redo()); CHECK_FALSE(marker->isDeleted());
    }
}

TEST_CASE("Queued native dialog context or view swap cannot publish into either document",
          "[gui][dialog][offsetcurve][action][stale][context]") {
    for (const bool viewOnly : {false, true}) {
        CAPTURE(viewOnly);
        ActionFixture f;
        Graphic other; other.initForNewDocument(); other.onLoadingCompleted();
        const auto restoreContext = qScopeGuard([&] {
            f.view.setDocument(&f.graphic); f.context.setDocumentAndView(&f.graphic, &f.view);
        });
        const Snapshot source(*f.original);
        const auto history = dialogUndoHistory(f.graphic);
        const auto otherHistory = dialogUndoHistory(other);
        const auto count = f.graphic.count();
        std::weak_ptr<DRW_Variant> cloneLifetime;
        std::exception_ptr queuedError;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1);
            cloneLifetime = cloneOnlyWitness(native(dialog));
            queueNativeAccept(dialog, queuedError, [&] {
                if (viewOnly) f.view.setDocument(&other);
                else f.context.setDocumentAndView(&other, &f.view);
            });
        });
        if (queuedError) std::rethrow_exception(queuedError);
        CHECK(cloneLifetime.expired());
        CHECK(f.graphic.count() == count); CHECK(other.isEmpty());
        CHECK(dialogUndoHistory(f.graphic) == history); CHECK(dialogUndoHistory(other) == otherHistory);
        source.exact(*f.original);
    }
}

TEST_CASE("Queued native dialog source geometry or owner changes are not overwritten on Accept",
          "[gui][dialog][offsetcurve][action][stale][baseline]") {
    for (const bool changeOwner : {false, true}) {
        CAPTURE(changeOwner);
        ActionFixture f;
        Graphic other; other.initForNewDocument(); other.onLoadingCompleted();
        const auto restoreOwner = qScopeGuard([&] {
            if (f.original) f.original->setParent(&f.graphic);
        });
        const auto history = dialogUndoHistory(f.graphic);
        const auto count = f.graphic.count();
        std::unique_ptr<Snapshot> changedSource;
        std::weak_ptr<DRW_Variant> cloneLifetime;
        std::exception_ptr queuedError;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1);
            cloneLifetime = cloneOnlyWitness(native(dialog));
            queueNativeAccept(dialog, queuedError, [&] {
                if (changeOwner) f.original->setParent(&other);
                else {
                    const auto edit = f.original->setDistance(.4);
                    REQUIRE(edit); REQUIRE(edit.changed); REQUIRE(edit.engineRuns == 1);
                }
                changedSource = std::make_unique<Snapshot>(*f.original);
            });
        });
        if (queuedError) std::rethrow_exception(queuedError);
        REQUIRE(changedSource); changedSource->exact(*f.original);
        CHECK(cloneLifetime.expired()); CHECK(f.graphic.count() == count);
        CHECK(dialogUndoHistory(f.graphic) == history); CHECK_FALSE(f.graphic.isModified());
    }
}

TEST_CASE("Native dialog validates before its first delayed dereference of a removed source",
          "[gui][dialog][offsetcurve][action][stale][delayed]") {
    ActionFixture f;
    auto tag = std::make_shared<DRW_Variant>(1000, std::string("source-and-pending-clone"));
    const std::weak_ptr<DRW_Variant> lifetime(tag);
    f.original->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("H_DIALOG_LIFETIME")), tag});
    tag.reset();
    const auto history = dialogUndoHistory(f.graphic);
    QEventLoop loop;
    QTimer poll, timeout;
    bool dialogOpened = false;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (auto* dialog = qobject_cast<LC_DlgEntityProperties*>(QApplication::activeModalWidget())) {
            dialogOpened = true;
            dialog->reject();
        }
        if (f.action->mayBeTerminatedExternally()) loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start(5); timeout.setSingleShot(true); timeout.start(1000);
    f.action->start(f.original);
    REQUIRE_FALSE(lifetime.expired());
    auto* original = f.original; f.original = nullptr;
    REQUIRE(f.graphic.removeEntity(original));
    REQUIRE_FALSE(lifetime.expired()); // the pending clone still owns the only remaining payload
    loop.exec();
    poll.stop(); timeout.stop();
    CHECK_FALSE(dialogOpened); CHECK(lifetime.expired());
    CHECK(f.action->mayBeTerminatedExternally()); CHECK(f.graphic.isEmpty());
    CHECK(dialogUndoHistory(f.graphic) == history); CHECK_FALSE(f.graphic.isModified());
}

TEST_CASE("Actual native dialog Accept retains attribute only same value and refused geometry edits",
          "[gui][dialog][offsetcurve][action][attributes]") {
    for (bool refused : {false, true}) {
        ActionFixture f; const Snapshot before(*f.original);
        auto* layer = new RS_Layer("H-dialog-target"); f.graphic.addLayer(layer);
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
            auto& widget = native(dialog);
            if (refused) enter(widget, "leDistance", "0");
            else enter(widget, "leDistance", ".25+0");
            REQUIRE(widget.lastEditResult()); CHECK(widget.lastEditResult()->engineRuns == 0);
            auto* layers = dialog.findChild<QG_LayerBox*>("cbLayer"); REQUIRE(layers);
            choose(*layers, layers->findText("H-dialog-target", Qt::MatchExactly));
            REQUIRE(layers->getLayer() == layer);
            auto* pen = dialog.findChild<QG_WidgetPen*>("wPen"); REQUIRE(pen);
            choose(*pen->cbColor, pen->cbColor->findData(QColor(Qt::red)));
            button(dialog, QDialogButtonBox::Ok);
        });
        CHECK(f.graphic.countUndoCycles() == 1); CHECK(&f.current() != f.original);
        before.geometry(f.current(), false); CHECK(f.current().getLayer() == layer);
        const auto finalPen = f.current().getPen(false);
        CHECK(finalPen.getColor() == RS_Color(Qt::red)); CHECK_FALSE(finalPen == before.pen);
        REQUIRE(f.graphic.undo()); CHECK(f.current().getLayer() == before.layer);
        REQUIRE(f.graphic.redo()); CHECK(f.current().getLayer() == layer); CHECK(f.current().getPen(false) == finalPen);
    }
}

TEST_CASE("Actual native dialog Cancel after geometry and layer edits preserves original and undo",
          "[gui][dialog][offsetcurve][action][cancel]") {
    ActionFixture f;
    f.graphic.select(QList<RS_Entity*>{f.original});
    const Snapshot before(*f.original);
    auto* layer = new RS_Layer("H-dialog-target"); f.graphic.addLayer(layer); f.graphic.setModified(false);
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
        enter(native(dialog), "leDistance", ".3");
        auto* layers = dialog.findChild<QG_LayerBox*>("cbLayer"); REQUIRE(layers);
        choose(*layers, layers->findText("H-dialog-target", Qt::MatchExactly));
        auto* pen = dialog.findChild<QG_WidgetPen*>("wPen"); REQUIRE(pen);
        choose(*pen->cbColor, pen->cbColor->findData(QColor(Qt::red)));
        button(dialog, QDialogButtonBox::Cancel);
    });
    CHECK(&f.current() == f.original); before.exact(*f.original);
    CHECK(f.graphic.countUndoCycles() == 0); CHECK_FALSE(f.graphic.isModified());
}

TEST_CASE("Actual center picker closes and reopens native dialog with one atomic edit",
          "[gui][dialog][offsetcurve][action][picker]") {
    ActionFixture f; const Snapshot before(*f.original);
    f.view.getViewPort()->createUCS(RS_Vector{10, 20}, RS_Math::deg2rad(90.));
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
        auto& widget = native(dialog);
        if (opening == 1) {
            auto* picker = widget.findChild<LC_PointPickButton*>("wPickPointCenter"); REQUIRE(picker);
            click(*picker->getButton());
            CHECK(dialog.isInteractiveInputRequested() == Input::POINT);
            CHECK(dialog.getInteractiveInputTag() == "center");
        }
        else {
            REQUIRE(opening == 2);
            awaitPreparation(widget);
            REQUIRE(widget.lastEditResult());
            REQUIRE(*widget.lastEditResult()); CHECK(widget.editAttemptCount() == 1);
            CHECK(widget.lastEditResult()->engineRuns <= 1);
            CHECK(edit(widget, "leCenterX").text() != QString{});
            button(dialog, QDialogButtonBox::Ok);
        }
    });
    CHECK(f.current().definition().basis.center.x == 2); CHECK(f.current().definition().basis.center.y == -3);
    CHECK(f.graphic.countUndoCycles() == 1);
    REQUIRE(f.graphic.undo()); before.geometry(f.current(), false);
    REQUIRE(f.graphic.redo()); CHECK(f.current().definition().basis.center.x == 2);
}


TEST_CASE("Native scalar picker replay uses the same bounded field setter",
          "[gui][dialog][offsetcurve][picker]") {
    struct Case { const char* tag; Input::InputType type; double value; };
    for (const auto& test : {Case{"distance", Input::DISTANCE, .3}, Case{"major", Input::DISTANCE, 1.25},
                            Case{"minor", Input::DISTANCE, .875},
                            Case{"rotation", Input::ANGLE, RS_Math::deg2rad(15.)}}) {
        CAPTURE(test.tag);
        Fixture f;
        f.view.getViewPort()->createUCS(RS_Vector{10, 20}, RS_Math::deg2rad(90.));
        LC_DlgEntityProperties dialog(nullptr, f.view.getViewPort(), f.curve.get(), test.type, test.tag, test.value, 0);
        dialog.show(); QApplication::processEvents(); auto& widget = native(dialog);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.editAttemptCount() == 1); CHECK(widget.lastEditResult()->engineRuns == 1);
        CHECK(widget.lastEditResult()->checkWork.cacheSpans > 0);
        if (std::string(test.tag) == "distance") CHECK(f.curve->definition().distance == .3);
        if (std::string(test.tag) == "major") CHECK(f.curve->definition().basis.majorP.magnitude() == Catch::Approx(1.25));
        if (std::string(test.tag) == "minor") CHECK(f.curve->definition().basis.ratio == Catch::Approx(.875));
        if (std::string(test.tag) == "rotation") {
            auto* viewport = f.view.getViewPort();
            const auto bearing = viewport->toBasisUCSAngle(viewport->toUCSAngle(f.curve->definition().basis.majorP.angle()));
            CHECK(bearing == Catch::Approx(test.value));
        }
    }
}

TEST_CASE("Actual native same-value Accept still publishes one clone without geometry work",
          "[gui][dialog][offsetcurve][action][noop]") {
    ActionFixture f; const Snapshot before(*f.original);
    std::unique_ptr<Snapshot> edited;
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
        auto& widget = native(dialog);
        enter(widget, "leDistance", ".25+0");
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK_FALSE(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 0);
        REQUIRE(widget.editedEntity()); edited = std::make_unique<Snapshot>(*widget.editedEntity());
        button(dialog, QDialogButtonBox::Ok);
        CHECK(widget.editAttemptCount() == 1);
    });
    CHECK(&f.current() != f.original); CHECK(f.graphic.countUndoCycles() == 1);
    REQUIRE(edited); edited->geometry(f.current()); before.geometry(f.current(), false);
    REQUIRE(f.graphic.undo()); CHECK(&f.current() == f.original);
    REQUIRE(f.graphic.redo()); CHECK(&f.current() != f.original);
}

TEST_CASE("Actual native Accept completes its focused dirty field exactly once",
          "[gui][dialog][offsetcurve][action][fields]") {
    ActionFixture f; std::unique_ptr<Snapshot> edited;
    f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
        auto& widget = native(dialog);
        type(edit(widget, "leDistance"), ".3"); // no Tab/Return before clicking OK
        button(dialog, QDialogButtonBox::Ok);
        CHECK(dialog.isVisible()); REQUIRE(widget.isPreparing());
        CHECK_FALSE(widget.lastEditResult());
        CHECK(f.graphic.countUndoCycles() == 0); CHECK(&f.current() == f.original);
        awaitPreparation(widget);
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.editAttemptCount() == 1); CHECK(widget.lastEditResult()->engineRuns == 1);
        REQUIRE(widget.editedEntity()); edited = std::make_unique<Snapshot>(*widget.editedEntity());
        button(dialog, QDialogButtonBox::Ok);
        CHECK(widget.editAttemptCount() == 1);
    });
    CHECK(f.current().definition().distance == .3); CHECK(f.graphic.countUndoCycles() == 1);
    REQUIRE(edited); edited->geometry(f.current());
}

TEST_CASE("Actual native dialog accepts attributes on unavailable definitions without rebuilding",
          "[gui][dialog][offsetcurve][action][state]") {
    for (bool undefined : {false, true}) {
        ActionFixture f;
        if (undefined) f.original->scale(RS_Vector{0, 0}, RS_Vector{2, 3});
        else f.original->getData().controlPoints.front().x += .25;
        const Snapshot before(*f.original);
        auto* layer = new RS_Layer("H-dialog-target"); f.graphic.addLayer(layer);
        std::unique_ptr<Snapshot> edited;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned) {
            auto& widget = native(dialog);
            CHECK_FALSE(edit(widget, "leDistance").isEnabled());
            auto* layers = dialog.findChild<QG_LayerBox*>("cbLayer"); REQUIRE(layers);
            choose(*layers, layers->findText("H-dialog-target", Qt::MatchExactly));
            REQUIRE(widget.editedEntity()); edited = std::make_unique<Snapshot>(*widget.editedEntity());
            button(dialog, QDialogButtonBox::Ok);
            CHECK(widget.editAttemptCount() == 0);
        });
        CHECK(f.current().getLayer() == layer); CHECK(f.graphic.countUndoCycles() == 1);
        REQUIRE(edited); edited->geometry(f.current()); before.geometry(f.current(), false);
        REQUIRE(f.graphic.undo()); CHECK(&f.current() == f.original);
        REQUIRE(f.graphic.redo()); CHECK(f.current().getLayer() == layer);
    }
}

TEST_CASE("Ordinary ellipse properties retain their own widget and existing setters",
          "[gui][dialog][offsetcurve][ordinary]") {
    Fixture f;
    RS_Ellipse ellipse{&f.graphic, RS_EllipseData{{0, 0}, {5, 0}, .5}};
    LC_DlgEntityProperties dialog(nullptr, f.view.getViewPort(), &ellipse, Input::NOTNEEDED, {}, 0, 0);
    dialog.show(); dialog.activateWindow(); QApplication::processEvents();
    CHECK(dialog.findChild<NativeWidget*>() == nullptr);
    auto* widget = dialog.findChild<LC_PropertiesEditingWidgetEllipse*>(); REQUIRE(widget);
    enter(*widget, "leMajor", "6");
    CHECK(ellipse.rtti() == RS2::EntityEllipse);
    CHECK(ellipse.getMajorRadius() == Catch::Approx(6));
    CHECK(ellipse.getMinorRadius() == Catch::Approx(2.5));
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

TEST_CASE("R03 native dialog preserves late provenance tail variables reactors and child attributes",
          "[gui][dialog][offsetcurve][action][r03][metadata]") {
    for (unsigned change = 0; change < 26; ++change) {
        CAPTURE(change);
        ActionFixture f;
        auto* childLayer = new RS_Layer("R03_CHILD_LAYER"); f.graphic.addLayer(childLayer);
        f.original->setLineage(2001); f.original->setOwnerLineage(2002);
        f.original->setXDictHandle(81); f.original->setMaterialHandle(82);
        f.original->setPlotStyleHandle(83); f.original->setShadowMode(1);
        f.original->setShadowHandle(84); f.original->setVisualStyleHandles(85, 86, 87);
        f.original->setReactorHandles({90, 91});
        if (change == 25) REQUIRE(f.original->setOwnedExtensions(0x10, {{1040, 0.}}));
        f.graphic.setModified(false);
        auto before = LC_OffsetCurveEditSnapshot::capture(*f.original); REQUIRE(before);
        const auto history = dialogUndoHistory(f.graphic);
        const auto count = f.graphic.count();
        std::unique_ptr<R03LastEdit> last;
        std::weak_ptr<DRW_Variant> cloneLifetime;
        std::exception_ptr queuedError;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1); auto& widget = native(dialog);
            enter(widget, "leDistance", ".3");
            REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
            REQUIRE(widget.lastEditResult()->engineRuns == 1);
            cloneLifetime = cloneOnlyWitness(widget);
            queueNativeAccept(dialog, queuedError, [&] {
                auto& curve = *f.original; auto* child = curve.entityAt(0); REQUIRE(child);
                switch (change) {
                case 0: curve.setSourceHandle(991); break;
                case 1: curve.setLineage(3001); break;
                case 2: curve.setOwnerLineage(3002); break;
                case 3: curve.setXDictHandle(993); break;
                case 4: curve.setMaterialHandle(994); break;
                case 5: curve.setPlotStyleHandle(995); break;
                case 6: curve.setShadowMode(2); break;
                case 7: curve.setShadowHandle(996); break;
                case 8: curve.setVisualStyleHandles(1001, 86, 87); break;
                case 9: curve.setVisualStyleHandles(85, 1002, 87); break;
                case 10: curve.setVisualStyleHandles(85, 86, 1003); break;
                case 11: curve.setReactorHandles({17, 19}); break;
                case 12: REQUIRE(curve.setOwnedExtensions(0x20, curve.unknownOwnedTail())); break;
                case 13: REQUIRE(curve.setOwnedExtensions(0x10, {{1000, QStringLiteral("last-tail")}})); break;
                case 14:
                    curve.delUserDefVar("H-dialog");
                    curve.setUserDefVar("H-dialog", "last-value");
                    break;
                case 15: curve.setUserDefVar("last-key", "last-value"); break;
                case 16: curve.delUserDefVar("H-dialog"); break;
                case 17: child->setVisible(false); break;
                case 18: child->setPen(RS_Pen(RS_Color(9, 23, 47), RS2::Width11, RS2::DashLine)); break;
                case 19: child->setLayer(childLayer); break;
                case 20: { auto pen = child->getPen(false); pen.setAlpha(.5f); child->setPen(pen); break; }
                case 21: { auto pen = child->getPen(false); pen.setDashOffset(.125); child->setPen(pen); break; }
                case 22: {
                    auto pen = child->getPen(false); auto color = pen.getColor();
                    color.setColorName("R03_CHILD_COLOR"); pen.setColor(color); child->setPen(pen); break;
                }
                case 23: {
                    auto* line = dynamic_cast<RS_Line*>(child); REQUIRE(line);
                    line->setEndpoint(line->getEndpoint() + RS_Vector{.125, 0}); break;
                }
                case 24: curve.setDrwExtData({std::make_shared<DRW_Variant>(1000, std::string("last-stream"))}); break;
                case 25: REQUIRE(curve.setOwnedExtensions(0x10, {{1040, -0.}})); break;
                }
                REQUIRE_FALSE(before->matches(curve)); // Each family must independently invalidate its baseline.
                last = std::make_unique<R03LastEdit>(curve);
            });
        });
        if (queuedError) std::rethrow_exception(queuedError);
        REQUIRE(last); last->check(*f.original);
        CHECK(&f.current() == f.original); CHECK(f.original->definition().distance == .25);
        CHECK(cloneLifetime.expired()); CHECK(f.graphic.count() == count);
        CHECK(dialogUndoHistory(f.graphic) == history); CHECK(f.graphic.countUndoCycles() == 0);
        CHECK_FALSE(f.graphic.isModified());
        REQUIRE_FALSE(f.context.messages.isEmpty()); CHECK(f.context.messages.last().contains("not applied"));
    }
}

TEST_CASE("R03 native dialog checks active EED payload bits and reference provenance in every definition state",
          "[gui][dialog][offsetcurve][action][r03][eed]") {
    for (unsigned state = 0; state < 3; ++state) for (unsigned change = 0; change < 12; ++change) {
        CAPTURE(state, change);
        ActionFixture f;
        if (state == 1) f.original->scale({0, 0}, {2, 3});
        if (state == 2) f.original->getData().controlPoints.front().x += .25;
        const Snapshot source(*f.original);
        std::vector<std::shared_ptr<DRW_Variant>> tags{
            std::make_shared<DRW_Variant>(1001, std::string("FOREIGN_R03")),
            std::make_shared<DRW_Variant>(1000, std::string("before")),
            std::make_shared<DRW_Variant>(1070, std::int32_t{1}),
            std::make_shared<DRW_Variant>(1071, std::int64_t{2}),
            std::make_shared<DRW_Variant>(1040, 0.),
            std::make_shared<DRW_Variant>(1010, DRW_Coord{1, 2, 0}),
            std::make_shared<DRW_Variant>(1004, std::vector<std::uint8_t>{0, 255}),
            std::make_shared<DRW_Variant>(1003, std::string("fixture-layer"))};
        tags.back()->setDwgRawLayerReference(77, DRW::AC1032);
        f.original->setDrwExtData(tags);
        auto before = LC_OffsetCurveEditSnapshot::capture(*f.original); REQUIRE(before);
        const auto history = dialogUndoHistory(f.graphic);
        const auto count = f.graphic.count();
        std::weak_ptr<DRW_Variant> cloneLifetime;
        std::exception_ptr queuedError;
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1); auto& widget = native(dialog);
            auto* pen = dialog.findChild<QG_WidgetPen*>("wPen"); REQUIRE(pen);
            choose(*pen->cbColor, pen->cbColor->findData(QColor(Qt::red)));
            CHECK(widget.editAttemptCount() == 0); CHECK_FALSE(widget.lastEditResult());
            cloneLifetime = cloneOnlyWitness(widget);
            queueNativeAccept(dialog, queuedError, [&] {
                if (change == 0) tags[1]->addString(1000, "after");
                if (change == 1) tags[2]->addInt(1070, 42);
                if (change == 2) tags[3]->addInt64(1071, std::int64_t{1} << 40);
                if (change == 3) tags[4]->addDouble(1040, -0.);
                if (change == 4) tags[5]->setCoordZ(-0.);
                if (change == 5) tags[6]->content.b->front() = 128;
                if (change == 6) tags[7]->setLayerRefName("fixture-layer");
                if (change == 7) tags[7]->setDwgRawLayerReference(99, DRW::AC1032);
                if (change == 8) tags[7]->setDwgRawLayerReference(77, DRW::AC1015);
                if (change == 9) tags[1]->addString(1006, "before");
                if (change == 10) tags[1]->addInt(1000, 42);
                CHECK(before->matches(*f.original) == (change == 11)); // Unchanged full metadata is a positive control.
            });
        });
        if (queuedError) std::rethrow_exception(queuedError);
        if (change == 11) {
            auto& committed = f.current(); CHECK(&committed != f.original);
            source.geometry(committed, false); CHECK(committed.getPen(false).getColor() == RS_Color(Qt::red));
            CHECK_FALSE(cloneLifetime.expired()); CHECK(f.graphic.countUndoCycles() == 1);
            REQUIRE(committed.getDrwExtData().size() == tags.size() + 2);
            for (std::size_t i = 0; i < tags.size(); ++i) CHECK(committed.getDrwExtData()[i] == tags[i]);
            REQUIRE(f.graphic.undo()); CHECK(&f.current() == f.original);
            REQUIRE(f.graphic.redo()); CHECK(&f.current() == &committed);
        } else {
            CHECK(&f.current() == f.original); source.geometry(*f.original);
            r03Pen(f.original->getPen(false), source.pen);
            CHECK(cloneLifetime.expired()); CHECK(f.graphic.count() == count);
            CHECK(dialogUndoHistory(f.graphic) == history); CHECK(f.graphic.countUndoCycles() == 0);
            CHECK_FALSE(f.graphic.isModified()); CHECK(f.original->getDrwExtData() == tags);
            if (change == 0) CHECK(*tags[1]->content.s == "after");
            if (change == 1) CHECK(tags[2]->i_val() == 42);
            if (change == 2) CHECK(tags[3]->i64_val() == (std::int64_t{1} << 40));
            if (change == 3) CHECK(bits(tags[4]->d_val()) == bits(-0.));
            if (change == 4) CHECK(bits(tags[5]->coord()->z) == bits(-0.));
            if (change == 5) CHECK(tags[6]->binary()->front() == 128);
            if (change == 6) CHECK(tags[7]->isLayerRef());
            if (change == 7 || change == 8) {
                const auto reference = tags[7]->activeDwgLayerReference(); REQUIRE(reference);
                CHECK(reference->reference == (change == 7 ? 99 : 77));
                CHECK(reference->sourceVersion == (change == 7 ? DRW::AC1032 : DRW::AC1015));
            }
            if (change == 9) CHECK(tags[1]->code() == 1006);
            if (change == 10) { CHECK(tags[1]->type() == DRW_Variant::INTEGER); CHECK(tags[1]->i_val() == 42); }
        }
    }
}

TEST_CASE("Native dialog rejects unsafe display trees before virtual child cloning",
          "[gui][dialog][offsetcurve][action][r03][display]") {
    class CountedTree final : public RS_EntityContainer {
    public:
        CountedTree(RS_EntityContainer* parent, unsigned& calls) : RS_EntityContainer(parent), calls(calls) {}
        RS_Entity* clone() const override { ++calls; return RS_EntityContainer::clone(); }
        unsigned& calls;
    };
    class CountedLine final : public RS_Line {
    public:
        CountedLine(RS_EntityContainer* parent, const RS_Vector& start, const RS_Vector& end, unsigned& calls)
            : RS_Line(parent, start, end), calls(calls) {}
        RS_Entity* clone() const override { ++calls; return RS_Line::clone(); }
        unsigned& calls;
    };
    for (const bool nested : {false, true}) {
        CAPTURE(nested);
        ActionFixture f;
        RS_EntityContainer foreign(nullptr);
        unsigned clones = 0;
        RS_Entity* displaced = nullptr;
        if (nested) f.original->addEntity(new CountedTree(f.original, clones));
        else {
            const auto start = f.original->getStartpoint(), end = f.original->getEndpoint();
            f.original->clear();
            displaced = new CountedLine(f.original, start, end, clones);
            f.original->addEntity(displaced);
            displaced->setParent(&foreign);
        }
        const auto restore = qScopeGuard([&] { if (displaced) displaced->setParent(f.original); });
        REQUIRE_FALSE(LC_OffsetCurveEditSnapshot::capture(*f.original));
        f.graphic.setModified(false);
        const Snapshot before(*f.original);
        const auto history = dialogUndoHistory(f.graphic);
        f.action->start(f.original);
        QEventLoop loop;
        QTimer poll, timeout;
        bool opened = false;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (auto* dialog = qobject_cast<LC_DlgEntityProperties*>(QApplication::activeModalWidget())) {
                opened = true;
                dialog->reject();
            }
        });
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        poll.start(5);
        timeout.setSingleShot(true);
        timeout.start(60);
        loop.exec();
        CHECK_FALSE(opened);
        CHECK(clones == 0);
        before.exact(*f.original);
        CHECK(f.graphic.countUndoCycles() == 0);
        CHECK(dialogUndoHistory(f.graphic) == history);
        CHECK_FALSE(f.graphic.isModified());
    }
}

TEST_CASE("R03 native snapshot refusals precede cloning and delayed dialog creation",
          "[gui][dialog][offsetcurve][action][r03][budget]") {
    using Guard = LC_OffsetCurveEditSnapshot;
    class CountedLine final : public RS_Line {
    public:
        CountedLine(RS_EntityContainer* parent, const RS_Vector& start, const RS_Vector& end, unsigned& calls)
            : RS_Line(parent, start, end), calls(calls) {}
        RS_Entity* clone() const override { ++calls; return RS_Line::clone(); }
        unsigned& calls;
    };
    for (unsigned kind = 0; kind < 6; ++kind) {
        CAPTURE(kind);
        unsigned clones = 0;
        ActionFixture f;
        const auto start = f.original->getStartpoint(), end = f.original->getEndpoint();
        f.original->clear();
        f.original->addEntity(new CountedLine(f.original, start, end, clones));
        if (kind == 0)
            for (unsigned i = 0; i < LC_OffsetCurve::MaximumOwnedTailItems; ++i)
                f.original->setUserDefVar(QString("extra-%1").arg(i), "v");
        if (kind == 1) f.original->setDrwExtData(std::vector<std::shared_ptr<DRW_Variant>>(
            Guard::MaximumSnapshotItems + 1, std::make_shared<DRW_Variant>(1070, std::int32_t{1})));
        if (kind == 2) f.original->setDrwExtData({std::make_shared<DRW_Variant>(1000,
            std::string(Guard::MaximumSnapshotBytes + 1, 'x'))});
        if (kind == 3) f.original->setDrwExtData({std::make_shared<DRW_Variant>(1004,
            std::vector<std::uint8_t>(Guard::MaximumSnapshotBytes + 1, 128))});
        if (kind == 4) f.original->setDrwExtData({
            std::make_shared<DRW_Variant>(1000, std::string(Guard::MaximumSnapshotBytes/2, 'x')),
            std::make_shared<DRW_Variant>(1004, std::vector<std::uint8_t>(Guard::MaximumSnapshotBytes/2 + 1, 128))});
        if (kind == 5) f.original->setDrwExtData({nullptr});
        f.graphic.setModified(false);
        CHECK_FALSE(Guard::capture(*f.original));
        const auto history = dialogUndoHistory(f.graphic);
        const auto count = f.graphic.count();
        const auto fingerprint = RS_Spline::geometryFingerprint(f.original->getData());
        REQUIRE(f.graphic.countUndoCycles() == 0);
        f.action->start(f.original);
        CHECK(clones == 0);
        QEventLoop loop; QTimer poll, timeout; bool opened = false;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
            if (auto* dialog = qobject_cast<LC_DlgEntityProperties*>(QApplication::activeModalWidget())) {
                opened = true; dialog->reject();
            }
        });
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        poll.start(5); timeout.setSingleShot(true); timeout.start(60); loop.exec();
        poll.stop(); timeout.stop();
        CHECK_FALSE(opened); CHECK(clones == 0); CHECK(&f.current() == f.original);
        CHECK(f.graphic.count() == count); CHECK(dialogUndoHistory(f.graphic) == history);
        CHECK(RS_Spline::geometryFingerprint(f.original->getData()) == fingerprint);
        CHECK(f.original->definition().distance == .25); CHECK_FALSE(f.graphic.isModified());
    }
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

TEST_CASE("Native dialog rejects a removed initial context address before selected or type reads",
          "[gui][dialog][offsetcurve][action][lifetime]") {
    ModalLifetimeFixture f;
    auto* removed = f.original;
    f.drawing->removeEntity(removed); f.original = nullptr;
    const auto history = dialogUndoHistory(*f.drawing);
    const auto count = f.drawing->count();
    CHECK_FALSE(modalOpensDuringDelay([&] { f.action->start(removed); }));
    CHECK(f.drawing->count() == count); CHECK(dialogUndoHistory(*f.drawing) == history);
    CHECK(f.callbacks == 0); REQUIRE_FALSE(f.context.messages.isEmpty());
}

TEST_CASE("Native source removal before delayed opening refuses without constructing stale widgets",
          "[gui][dialog][offsetcurve][action][lifetime]") {
    ModalLifetimeFixture f;
    const auto history = dialogUndoHistory(*f.drawing);
    std::weak_ptr<DRW_Variant> sharedPayload = f.original->getDrwExtData().at(1);
    bool removed = false;
    CHECK_FALSE(modalOpensDuringDelay([&] {
        f.action->start(f.original);
        QTimer::singleShot(0, &f.view, [&] {
            f.drawing->removeEntity(f.original); f.original = nullptr; removed = true;
            CHECK_FALSE(sharedPayload.expired()); // Delayed session still owns the native clone.
        });
    }));
    REQUIRE(removed); CHECK(sharedPayload.expired());
    CHECK(f.drawing->count() == 0); CHECK(dialogUndoHistory(*f.drawing) == history);
    CHECK(f.drawing->countUndoCycles() == 0); CHECK(f.callbacks == 1);
}

TEST_CASE("Native dialog document death cancels before delay and during an active modal",
          "[gui][dialog][offsetcurve][action][lifetime][document]") {
    for (const bool active : {false, true}) {
        CAPTURE(active);
        ModalLifetimeFixture f;
        auto* const deadIdentity = f.drawing.get();
        QPointer<LifetimeAction> liveAction(f.action.get());
        std::weak_ptr<DRW_Variant> clonePayload;
        if (active) {
            observeModalLifetime([&] { f.action->start(f.original); }, [&](LC_DlgEntityProperties& dialog) {
                auto& widget = native(dialog);
                clonePayload = cloneOnlyWitness(widget);
                auto& pending = edit(widget, "leDistance"); pending.setFocus(); REQUIRE(pending.hasFocus()); pending.setText(".3");
                CHECK(widget.editAttemptCount() == 0);
                f.drawing.reset(); f.original = nullptr; // View AND context intentionally retain the dead address.
                CHECK(f.view.getDocument() == deadIdentity);
                CHECK(f.context.getDocument() == deadIdentity);
                CHECK_FALSE(dialog.isVisible());
                CHECK_FALSE(clonePayload.expired()); // The executing stack owns it until dlg's destruction.
                CHECK(widget.editAttemptCount() == 0); CHECK_FALSE(widget.lastEditResult());
            });
        } else {
            clonePayload = f.original->getDrwExtData().at(1);
            CHECK_FALSE(modalOpensDuringDelay([&] {
                f.action->start(f.original);
                QTimer::singleShot(0, &f.view, [&] { f.drawing.reset(); f.original = nullptr; });
            }));
        }
        REQUIRE(liveAction); CHECK(liveAction->isFinished()); CHECK(liveAction->mayBeTerminatedExternally());
        CHECK(f.callbacks == 0); CHECK(clonePayload.expired());
        f.restoreContext(); // Only after modal unwind, not as a substitute for the lifetime guard.
        CHECK(f.fallback.countUndoCycles() == 0); CHECK_FALSE(f.fallback.isModified());
    }
}

TEST_CASE("Native modal action editor and actual handler close retain the clone only until unwind",
          "[gui][dialog][offsetcurve][action][lifetime][close]") {
    for (unsigned destroy = 0; destroy < 3; ++destroy) {
        CAPTURE(destroy);
        ModalLifetimeFixture f;
        const Snapshot original(*f.original);
        auto source = LC_OffsetCurveEditSnapshot::capture(*f.original); REQUIRE(source);
        const auto history = dialogUndoHistory(*f.drawing);
        const auto count = f.drawing->count();
        std::weak_ptr<DRW_Variant> clonePayload;
        QPointer<LifetimeAction> action;
        std::shared_ptr<LifetimeAction> handlerOwner;
        if (destroy == 2) {
            f.action.reset();
            handlerOwner = std::make_shared<LifetimeAction>(f.context, f.callbacks);
            action = handlerOwner.get(); action->prime(f.original);
        } else {
            action = f.action.get();
        }
        observeModalLifetime([&] {
            if (destroy == 2) {
                REQUIRE(f.view.setCurrentAction(handlerOwner)); // The real event handler is the SOLE owner.
                REQUIRE(f.view.getCurrentAction() == handlerOwner.get());
                handlerOwner.reset();
            } else {
                f.action->start(f.original);
            }
        }, [&](LC_DlgEntityProperties& dialog) {
            auto& widget = native(dialog);
            clonePayload = cloneOnlyWitness(widget);
            QPointer<LC_EntityPropertiesEditor> editor = action->findChild<LC_EntityPropertiesEditor*>();
            REQUIRE(editor);
            auto& pending = edit(widget, "leDistance"); pending.setFocus(); REQUIRE(pending.hasFocus()); pending.setText(".3");
            CHECK(widget.editAttemptCount() == 0);
            if (destroy == 0) f.action.reset(); // Queued callback while editor's exec() is active.
            if (destroy == 1) delete editor.data();
            if (destroy == 2) {
                f.view.beginClose(); // quiesceForClose -> actual active action deletion.
                CHECK(f.view.isClosing()); CHECK_FALSE(f.view.getCurrentAction());
            }
            CHECK(editor.isNull());
            CHECK(action.isNull() == (destroy != 1));
            CHECK_FALSE(dialog.isVisible()); CHECK_FALSE(clonePayload.expired());
            CHECK(widget.editAttemptCount() == 0); CHECK_FALSE(widget.lastEditResult());
        });
        CHECK(clonePayload.expired()); CHECK(f.callbacks == 0);
        REQUIRE(source->matches(*f.original)); original.exact(*f.original);
        CHECK(f.drawing->count() == count); CHECK(dialogUndoHistory(*f.drawing) == history);
        CHECK(f.drawing->countUndoCycles() == 0); CHECK_FALSE(f.drawing->isModified());
        if (destroy == 1) { REQUIRE(action); CHECK(action->isFinished()); }
    }
}

TEST_CASE("Native dialog lifetime registration detaches from its exact original selection after context swap",
          "[gui][dialog][offsetcurve][action][lifetime][listeners]") {
    ModalLifetimeFixture f;
    const auto otherListeners = f.fallback.getSelection()->listenerCount();
    REQUIRE(f.drawing->getSelection()->listenerCount() == f.listenersBeforeAction + 1);
    f.restoreContext();
    f.action.reset();
    CHECK(f.drawing->getSelection()->listenerCount() == f.listenersBeforeAction);
    CHECK(f.fallback.getSelection()->listenerCount() == otherListeners);
    CHECK(f.callbacks == 0);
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

TEST_CASE("ModifyEntity drops removed saved context before base init attempts unselection",
          "[gui][dialog][offsetcurve][action][lifetime][context-init]") {
    for (const bool removed : {false, true}) {
        CAPTURE(removed);
        ModalLifetimeFixture f;
        f.drawing->select(QList<RS_Entity*>{f.original});
        REQUIRE(f.original->isSelected());
        f.context.saveContextMenuActionContext(f.original, {1.25, 0}, true);
        if (removed) {
            f.drawing->removeEntity(f.original); f.original = nullptr;
            const auto history = dialogUndoHistory(*f.drawing);
            CHECK_FALSE(modalOpensDuringDelay([&] { f.action->init(RS_ActionInterface::InitialActionStatus); }));
            CHECK(f.context.getContextMenuActionContextEntity() == nullptr);
            CHECK_FALSE(f.context.getContextMenuActionClickPosition().valid);
            CHECK(f.drawing->count() == 0); CHECK(dialogUndoHistory(*f.drawing) == history);
            CHECK(f.callbacks == 0); REQUIRE_FALSE(f.context.messages.isEmpty());
        } else {
            // Live saved context retains normal base-init unselection and native cancellation behavior.
            const auto fingerprint = RS_Spline::geometryFingerprint(f.original->getData());
            observeModalLifetime([&] { f.action->init(RS_ActionInterface::InitialActionStatus); },
                [&](LC_DlgEntityProperties& dialog) { button(dialog, QDialogButtonBox::Cancel); });
            CHECK(f.context.getContextMenuActionContextEntity() == nullptr);
            CHECK_FALSE(f.original->isSelected());
            CHECK(RS_Spline::geometryFingerprint(f.original->getData()) == fingerprint);
            CHECK(f.drawing->countUndoCycles() == 0); CHECK(f.callbacks == 1);
        }
    }
}

TEST_CASE("An ordinary-first reused editor retains native ownership and destruction cleanup",
          "[gui][dialog][offsetcurve][action][lifetime][editor-reuse]") {
    for (const bool firstAccepted : {false, true}) {
        CAPTURE(firstAccepted);
        OrdinaryCloneObservations observations; // Outlives every source/undo-owned clone.
        ModalLifetimeFixture f;
        f.action.reset();
        auto* line = new ObservedDialogLine(*f.drawing, observations); f.drawing->addEntity(line);
        f.drawing->setModified(false);
        auto action = std::make_unique<ReusableDialogAction>(f.context);
        QPointer<LC_EntityPropertiesEditor> firstEditor;
        observeModalLifetime([&] { action->begin(); action->pick({10.5, 0}); },
            [&](LC_DlgEntityProperties& dialog) {
                REQUIRE(dialog.findChild<LC_PropertiesEditingWidgetLine*>());
                firstEditor = action->findChild<LC_EntityPropertiesEditor*>();
                REQUIRE(firstEditor);
                button(dialog, firstAccepted ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel);
            });
        REQUIRE(firstEditor); CHECK_FALSE(action->isFinished()); CHECK(action->mayBeTerminatedExternally());
        CHECK(observations.cloned == 1); CHECK(observations.destroyed == (firstAccepted ? 0 : 1));
        const auto history = dialogUndoHistory(*f.drawing);
        const auto count = f.drawing->count();
        auto source = LC_OffsetCurveEditSnapshot::capture(*f.original); REQUIRE(source);
        std::weak_ptr<DRW_Variant> nativeClone;
        observeModalLifetime([&] {
            f.context.saveContextMenuActionContext(f.original, {1.25, 0}, false);
            action->init(RS_ActionInterface::InitialActionStatus);
        }, [&](LC_DlgEntityProperties& dialog) {
            auto& widget = native(dialog);
            auto* reused = action->findChild<LC_EntityPropertiesEditor*>();
            REQUIRE(reused == firstEditor.data()); // No fresh editor may hide the ordinary-first path.
            nativeClone = cloneOnlyWitness(widget);
            delete reused;
            CHECK(firstEditor.isNull()); CHECK(action->isFinished()); CHECK(action->mayBeTerminatedExternally());
            CHECK_FALSE(nativeClone.expired()); // Active modal session, not the dead editor, owns it.
        });
        CHECK(nativeClone.expired()); REQUIRE(source->matches(*f.original));
        CHECK(f.original->definition().distance == .25);
        CHECK(f.drawing->count() == count); CHECK(dialogUndoHistory(*f.drawing) == history);
        CHECK(f.drawing->countUndoCycles() == (firstAccepted ? 1 : 0));
    }
}

TEST_CASE("Ordinary delayed dialogs abandon Accept and Cancel safely after document or view context swaps",
          "[gui][dialog][offsetcurve][action][lifetime][ordinary-context]") {
    for (const bool accepted : {false, true}) for (const bool differentView : {false, true}) {
        CAPTURE(accepted, differentView);
        OrdinaryCloneObservations observations;
        ModalLifetimeFixture f;
        auto* line = new ObservedDialogLine(*f.drawing, observations); f.drawing->addEntity(line);
        f.drawing->setModified(false);
        Graphic other;
        other.initForNewDocument(); other.onLoadingCompleted(); other.setModified(false);
        lc::test::TestGraphicView otherView; otherView.setDocument(&other);
        const auto history = dialogUndoHistory(*f.drawing);
        const auto count = f.drawing->count();
        const auto start = line->getStartpoint(), end = line->getEndpoint();
        const auto layer = line->getLayer(false);
        const auto pen = line->getPen(false);
        auto nativeSource = LC_OffsetCurveEditSnapshot::capture(*f.original); REQUIRE(nativeSource);
        observeModalLifetime([&] { f.action->start(line); }, [&](LC_DlgEntityProperties& dialog) {
            auto* widget = dialog.findChild<LC_PropertiesEditingWidgetLine*>(); REQUIRE(widget);
            enter(*widget, "leEndX", "12"); // A real widget edit changes only the private ordinary clone.
            REQUIRE(observations.liveClone); CHECK(observations.liveClone->getEndpoint().x == 12);
            pointEqual(line->getEndpoint(), end);
            if (differentView) f.context.setDocumentAndView(&other, &otherView);
            else f.restoreContext();
            button(dialog, accepted ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel);
            CHECK(observations.liveClone != nullptr); // Clone survives its widgets until unwind.
        });
        REQUIRE(f.action); CHECK(f.action->isFinished()); CHECK(f.action->mayBeTerminatedExternally());
        CHECK(observations.cloned == 1); CHECK(observations.destroyed == 1); CHECK_FALSE(observations.liveClone);
        pointEqual(line->getStartpoint(), start); pointEqual(line->getEndpoint(), end);
        CHECK(line->getLayer(false) == layer); r03Pen(line->getPen(false), pen);
        REQUIRE(nativeSource->matches(*f.original));
        CHECK(f.drawing->count() == count); CHECK(dialogUndoHistory(*f.drawing) == history);
        CHECK(f.drawing->countUndoCycles() == 0); CHECK_FALSE(f.drawing->isModified());
        CHECK(other.countUndoCycles() == 0); CHECK_FALSE(other.isModified());
        CHECK(f.fallback.countUndoCycles() == 0); CHECK_FALSE(f.fallback.isModified());
        CHECK(f.callbacks == 1);
        f.restoreContext(); // Restore before the borrowed alternative view is destroyed.
    }
}

TEST_CASE("R03 native modal Accept rechecks undo epoch after a successful final source endpoint read",
          "[gui][dialog][offsetcurve][action][r03][final-read][epoch]") {
    class EndpointReadLine final : public RS_Line {
    public:
        EndpointReadLine(RS_EntityContainer* parent, const RS_Vector& start, const RS_Vector& end)
            : RS_Line(parent, start, end) {}
        std::function<void()> onFinalRead;
        mutable unsigned remaining = 0, callbacks = 0;
        mutable RS_Vector returned{false};
        RS_Vector getEndpoint() const override {
            const auto endpoint = RS_Line::getEndpoint();
            if (remaining && --remaining == 0) {
                ++callbacks; returned = endpoint; onFinalRead();
            }
            return endpoint;
        }
    };
    for (const bool changeEpoch : {false, true}) {
        CAPTURE(changeEpoch);
        ActionFixture f;
        REQUIRE(f.original->count() > 0);
        const auto index = f.original->count() - 1;
        auto* old = dynamic_cast<RS_Line*>(f.original->entityAt(index));
        REQUIRE(old);
        const auto start = old->RS_Line::getStartpoint();
        const auto end = old->RS_Line::getEndpoint();
        auto* line = new EndpointReadLine(f.original, start, end);
        line->setPen(old->getPen(false)); line->setLayer(old->getLayer(false));
        REQUIRE(f.original->removeEntity(old));
        f.original->insertEntity(index, line);
        REQUIRE(f.original->hasEditableDefinition());
        f.graphic.setModified(false);
        const Snapshot before(*f.original);
        const auto undoBefore = dialogUndoHistory(f.graphic);
        const auto cycles = f.graphic.countUndoCycles();
        const auto count = f.graphic.count();
        unsigned admissions = 0;
        bool undoReturned = true;
        std::uint64_t admittedEpoch = 0, readEpoch = 0, afterReadEpoch = 0;
        const auto disarm = qScopeGuard([&] {
            f.action->beforeNativeCommit = {};
            line->remaining = 0; line->onFinalRead = {};
        });
        f.action->beforeNativeCommit = [&] {
            ++admissions; admittedEpoch = f.graphic.undoStateEpoch();
            // Only arm inside the real InEditing transaction, after all modal
            // guards. matches() reads cachedLength's endpoint, then its final
            // point comparison; the latter must still return the original value.
            line->onFinalRead = [&] {
                readEpoch = f.graphic.undoStateEpoch();
                if (changeEpoch) undoReturned = f.graphic.undo();
                afterReadEpoch = f.graphic.undoStateEpoch();
            };
            line->remaining = 2;
        };
        f.drive([&](LC_DlgEntityProperties& dialog, unsigned opening) {
            REQUIRE(opening == 1);
            auto& widget = native(dialog);
            enter(widget, "leDistance", ".3");
            REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
            CHECK(widget.lastEditResult()->changed); CHECK(widget.lastEditResult()->engineRuns == 1);
            CHECK(widget.editAttemptCount() == 1); before.exact(*f.original);
            button(dialog, QDialogButtonBox::Ok);
        });
        REQUIRE(admissions == 1); REQUIRE(line->callbacks == 1); CHECK(line->remaining == 0);
        pointEqual(line->returned, end); pointEqual(line->RS_Line::getEndpoint(), end);
        CHECK(readEpoch == admittedEpoch);
        if (changeEpoch) {
            CHECK_FALSE(undoReturned); CHECK(afterReadEpoch == readEpoch + 1);
            CHECK(f.graphic.undoStateEpoch() == afterReadEpoch);
            CHECK(&f.current() == f.original); before.exact(*f.original);
            CHECK_FALSE(f.original->isDeleted()); CHECK_FALSE(f.graphic.isModified());
            CHECK(f.graphic.count() == count); CHECK(f.graphic.countUndoCycles() == cycles);
            CHECK(dialogUndoHistory(f.graphic) == undoBefore);
        } else {
            // The same getter and real edit must succeed when its callback
            // leaves the admitted context/epoch unchanged.
            CHECK(afterReadEpoch == readEpoch);
            CHECK(&f.current() != f.original); CHECK(f.current().definition().distance == .3);
            CHECK(f.original->isDeleted()); CHECK(f.graphic.count() == count + 1);
            CHECK(f.graphic.countUndoCycles() == cycles + 1); before.geometry(*f.original);
        }
    }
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

TEST_CASE("Native editor initial guard reentry abandons cancelled or destroyed owners",
          "[gui][dialog][offsetcurve][review-regression][guard-reentry][editor-guard-initial]") {
    for (const auto mutation : {EditorGuardMutation::Cancel, EditorGuardMutation::DestroyEditor,
                               EditorGuardMutation::DestroyRequestor}) {
        for (const bool guardResult : {false, true}) {
            CAPTURE(static_cast<int>(mutation), guardResult);
            exerciseEditorGuardReentry(EditorGuardStage::Initial, mutation, guardResult);
        }
    }
}

TEST_CASE("Native editor final modal guard reentry suppresses stale Accept and Cancel completion",
          "[gui][dialog][offsetcurve][review-regression][guard-reentry][editor-guard-final]") {
    for (const auto mutation : {EditorGuardMutation::Cancel, EditorGuardMutation::DestroyEditor,
                               EditorGuardMutation::DestroyRequestor}) {
        for (const bool guardResult : {false, true}) for (const bool accepted : {false, true}) {
            CAPTURE(static_cast<int>(mutation), guardResult, accepted);
            exerciseEditorGuardReentry(EditorGuardStage::Final, mutation, guardResult, accepted);
        }
    }
}

TEST_CASE("Native editor late input guard reentry preserves unrelated input and suppresses reopening",
          "[gui][dialog][offsetcurve][review-regression][guard-reentry][editor-guard-late]") {
    for (const auto mutation : {EditorGuardMutation::Cancel, EditorGuardMutation::DestroyEditor,
                               EditorGuardMutation::DestroyRequestor}) {
        for (const bool guardResult : {false, true}) for (const bool skipped : {false, true}) {
            CAPTURE(static_cast<int>(mutation), guardResult, skipped);
            exerciseEditorGuardReentry(EditorGuardStage::Late, mutation, guardResult, skipped);
        }
    }
}

TEST_CASE("Native widget false busy reentry preserves its newest bound target",
          "[gui][dialog][offsetcurve][review-regression][async][reentrant-rebind]") {
    for (const bool clear : {false, true}) {
        CAPTURE(clear);
        Fixture f; requireNativeHelper(); f.show(); auto& widget = native(*f.dialog);
        auto outerTarget = makeArc(f.graphic), newestTarget = makeArc(f.graphic);
        REQUIRE(newestTarget->setDistance(.4));
        const Snapshot original(*f.curve), outer(*outerTarget), newest(*newestTarget);
        const auto detachTarget = qScopeGuard([&] { widget.setEntity(nullptr); });
        QObject observer;
        unsigned rebound = 0;
        QObject::connect(&widget, &NativeWidget::preparationBusyChanged, &observer, [&](bool busy) {
            if (!busy && !rebound) {
                ++rebound;
                widget.setEntity(newestTarget.get());
            }
        });
        submitInput(widget, "leDistance", ".3");
        REQUIRE(widget.isPreparing());
        widget.setEntity(clear ? nullptr : outerTarget.get());
        REQUIRE(rebound == 1); REQUIRE(widget.editedEntity() == newestTarget.get());
        CHECK_FALSE(widget.isPreparing()); CHECK_FALSE(widget.lastEditResult());
        CHECK(widget.editAttemptCount() == 0);
        observeCancelledReplies();
        REQUIRE(widget.editedEntity() == newestTarget.get());
        original.exact(*f.curve); outer.exact(*outerTarget); newest.exact(*newestTarget);
        enter(widget, "leDistance", ".5");
        REQUIRE(widget.lastEditResult()); REQUIRE(*widget.lastEditResult());
        CHECK(widget.lastEditResult()->changed); CHECK(widget.editAttemptCount() == 1);
        CHECK(newestTarget->definition().distance == .5);
        CHECK(widget.editedEntity() == newestTarget.get());
        original.exact(*f.curve); outer.exact(*outerTarget);
    }
}

TEST_CASE("Distance guard allocation failure respects the current target",
          "[gui][dialog][offsetcurve][guard-reentry][distance-allocation]") {
    for (bool late : {false, true}) for (bool rebind : {false, true}) {
        CAPTURE(late, rebind);
        Fixture f; requireNativeHelper(); f.show();
        auto& widget = native(*f.dialog);
        auto newest = makeArc(f.graphic);
        REQUIRE(newest->setDistance(.4));
        const Snapshot oldSnapshot(*f.curve), newSnapshot(*newest);
        const auto detachTarget = qScopeGuard([&] { widget.setEntity(nullptr); });
        unsigned calls = 0;
        widget.setPreparationGuard([&]() -> bool {
            ++calls;
            if (late && calls == 1) return true;
            if (rebind) widget.setEntity(newest.get());
            throw std::bad_alloc{};
        });
        submitInput(widget, "leDistance", ".3");
        if (late) {
            REQUIRE(widget.isPreparing());
            const bool settled = pollEventsUntil([&] { return !widget.isPreparing(); },
                static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
            INFO("Worker refusal: " << widget.findChild<QLabel*>("lRefusal")->text().toStdString());
            REQUIRE(settled);
        }
        REQUIRE(calls == (late ? 2u : 1u));
        CHECK(widget.editedEntity() == (rebind ? newest.get() : f.curve.get()));
        CHECK_FALSE(widget.isPreparing());
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().isEmpty() == rebind);
        CHECK(widget.editAttemptCount() == (rebind ? 0u : 1u));
        observeCancelledReplies();
        oldSnapshot.exact(*f.curve);
        newSnapshot.exact(*newest);
        widget.setPreparationGuard({});
    }
}

TEST_CASE("Source replacement guard reentry preserves the newly bound target",
          "[gui][dialog][offsetcurve][source][guard-reentry]") {
    for (bool late : {false, true}) for (int guardMode : {0, 1, 2}) {
        CAPTURE(late, guardMode);
        Fixture f; requireNativeHelper();
        auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        f.graphic.addEntity(line);
        auto original = makeArc(f.graphic), newest = makeArc(f.graphic);
        REQUIRE(newest->setDistance(.4));
        const Snapshot oldSnapshot(*original), newSnapshot(*newest);
        NativeWidget widget;
        widget.setGraphicViewport(f.view.getViewPort());
        widget.setEntity(original.get());
        widget.show();
        QApplication::processEvents();
        auto* type = widget.findChild<QComboBox*>("cbSourceType");
        auto* source = widget.findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line)));
        const int index = source->findData(QVariant::fromValue<qulonglong>(line->getId()));
        REQUIRE(index >= 0);
        unsigned calls = 0;
        widget.setPreparationGuard([&] {
            ++calls;
            if (late && calls == 1) return true;
            widget.setEntity(newest.get());
            if (guardMode == 2) throw std::bad_alloc{};
            return guardMode == 1;
        });
        source->setCurrentIndex(index);
        if (late) {
            REQUIRE(widget.isPreparing());
            awaitPreparation(widget);
        }
        REQUIRE(calls == (late ? 2u : 1u));
        CHECK(widget.editedEntity() == newest.get());
        CHECK_FALSE(widget.isPreparing());
        CHECK(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
        CHECK(widget.editAttemptCount() == 0);
        observeCancelledReplies();
        CHECK_FALSE(widget.isPreparing());
        oldSnapshot.exact(*original);
        newSnapshot.exact(*newest);
        widget.setPreparationGuard({});
        widget.setEntity(nullptr);
    }
}

TEST_CASE("Source replacement tolerates destruction from its guard",
          "[gui][dialog][offsetcurve][source][guard-reentry][lifetime]") {
    for (bool late : {false, true}) for (int guardMode : {0, 1, 2}) {
        CAPTURE(late, guardMode);
        Fixture f; requireNativeHelper();
        auto* line = new RS_Line(nullptr, RS_LineData{{0, 4}, {5, 4}});
        f.graphic.addEntity(line);
        auto original = makeArc(f.graphic);
        const Snapshot before(*original);
        auto widget = std::make_unique<NativeWidget>();
        QPointer<NativeWidget> live(widget.get());
        widget->setGraphicViewport(f.view.getViewPort());
        widget->setEntity(original.get());
        widget->show();
        QApplication::processEvents();
        auto* type = widget->findChild<QComboBox*>("cbSourceType");
        auto* source = widget->findChild<QComboBox*>("cbSource");
        REQUIRE(type); REQUIRE(source);
        type->setCurrentIndex(type->findData(static_cast<int>(LC_OffsetSourceGeometry::Kind::Line)));
        const int index = source->findData(QVariant::fromValue<qulonglong>(line->getId()));
        REQUIRE(index >= 0);
        unsigned calls = 0;
        widget->setPreparationGuard([&] {
            ++calls;
            if (late && calls == 1) return true;
            widget.reset();
            if (guardMode == 2) throw std::bad_alloc{};
            return guardMode == 1;
        });
        if (late) {
            source->setCurrentIndex(index);
            REQUIRE(live); REQUIRE(live->isPreparing());
            const bool settled = pollEventsUntil([&] { return live.isNull() || !live->isPreparing(); },
                static_cast<int>(LC_OffsetWorkerClient::Deadlines::commit + 5000));
            INFO("Worker refusal: " << (live ? live->findChild<QLabel*>("lRefusal")->text().toStdString()
                                           : std::string{}));
            REQUIRE(settled);
            REQUIRE(live.isNull());
        } else {
            REQUIRE(QMetaObject::invokeMethod(source, "currentIndexChanged", Qt::DirectConnection,
                                              Q_ARG(int, index)));
        }
        CHECK(live.isNull());
        CHECK(calls == (late ? 2u : 1u));
        observeCancelledReplies();
        before.exact(*original);
    }
}

TEST_CASE("Native field completion keeps committed text after a valid viewport context refusal",
          "[gui][dialog][offsetcurve][review-regression][context-refusal-field]") {
    Fixture f;
    Graphic other; other.initForNewDocument(); other.onLoadingCompleted();
    lc::test::TestGraphicView otherView; otherView.setDocument(&other);
    otherView.getViewPort()->createUCS(RS_Vector{10, 20}, RS_Math::deg2rad(90.));
    f.show(); auto& widget = native(*f.dialog);
    const Snapshot before(*f.curve);
    const std::array<const char*, 8> fields{{"leDistance", "leCenterX", "leCenterY", "leMajor",
        "leMinor", "leRotation", "leAngle1", "leAngle2"}};
    std::array<QString, 8> committed;
    for (std::size_t i = 0; i < fields.size(); ++i) committed[i] = edit(widget, fields[i]).text();
    const auto restoreContext = qScopeGuard([&] {
        widget.cancelPreparation(); widget.setPreparationGuard({});
        widget.setGraphicViewport(f.view.getViewPort());
    });
    unsigned guardCalls = 0;
    widget.setPreparationGuard([&] {
        ++guardCalls;
        widget.setGraphicViewport(otherView.getViewPort());
        return false;
    });
    submitInput(widget, "leDistance", ".3");
    REQUIRE(guardCalls == 1);
    CHECK(widget.editAttemptCount() == 1); CHECK_FALSE(widget.isPreparing());
    CHECK_FALSE(widget.lastEditResult()); CHECK_FALSE(widget.lastWorkerResult());
    CHECK_FALSE(widget.findChild<QLabel*>("lRefusal")->text().isEmpty());
    for (std::size_t i = 0; i < fields.size(); ++i) {
        CAPTURE(fields[i]);
        CHECK(edit(widget, fields[i]).text() == committed[i]);
        CHECK_FALSE(edit(widget, fields[i]).isModified());
    }
    auto& distance = edit(widget, "leDistance");
    distance.setFocus(); key(distance, Qt::Key_Tab);
    CHECK(guardCalls == 1); CHECK(widget.editAttemptCount() == 1);
    before.exact(*f.curve);
    CHECK(f.graphic.countUndoCycles() == 0); CHECK(other.countUndoCycles() == 0);
}
