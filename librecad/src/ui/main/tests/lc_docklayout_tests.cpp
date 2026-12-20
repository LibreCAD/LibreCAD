// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 librecad.org
// Copyright (C) 2026 Dongxu Li (github.com/dxli)

#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <QtWidgets>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "lc_actiontestsupport.h"
#include "lc_graphicviewport.h"
#include "lc_overlayentitiescontainer.h"
#include "lc_settingguard.h"
#include "lc_shortcuts_manager.h"
#include "lc_testsettingsisolation.h"
#include "lc_workspacesmanager.h"
#include "lc_menufactory.h"
#include "qc_applicationwindow.h"
#include "qc_mdiwindow.h"
#include "qg_activelayername.h"
#include "qg_graphicview.h"
#include "qg_layerwidget.h"
#include "rs_actioninterface.h"
#include "rs_debug.h"
#include "rs_layer.h"
#include "rs_system.h"
#include "qg_blockwidget.h"
#include "qg_dlgoptionsdrawing.h"
#include "rs_block.h"
#include "rs_line.h"
#include "rs_dimaligned.h"

struct LC_DockLayoutTestAccess {
    using Workspace = LC_WorkspacesManager::LC_Workspace;
    static void showLeftPair(QC_ApplicationWindow& window) {
        window.m_requestedDockAreas[int(Qt::LeftDockWidgetArea)] = true;
        window.m_requestedDockAreas[int(Qt::RightDockWidgetArea)] = false;
        window.m_requestedDockVisibility["dock_line"] = true;
        window.m_requestedDockVisibility["dock_circle"] = true;
        window.applyRequestedDockVisibility();
    }
    static void restoreWorkspace(const Workspace& workspace, QC_ApplicationWindow& window) {
        LC_WorkspacesManager().restoreGeometryAndState(workspace, window);
    }
    static QC_ApplicationWindow* createWindow() { return new QC_ApplicationWindow; }
    static QMenu* dimensionPopup(QC_ApplicationWindow& window, QG_GraphicView* view, RS_Entity* entity) {
        QStringList actions;
        return window.m_menuFactory->createGraphicViewPopupMenu(view, entity, RS_Vector(0, 0), actions, true);
    }
    static void fit(QC_ApplicationWindow& window) { window.fitDocksToWindow(); }
    static void activate(QC_ApplicationWindow& window, QMdiSubWindow* mdi) { window.doWindowActivated(mdi, true); }
    static void isolate(QC_ApplicationWindow& window) {
        window.m_autoCollapsedGroups.clear();
        window.m_collapsedGroupMembers.clear();
        window.m_collapsedMemberKey.clear();
        window.m_collapsedSelectedTabs.clear();
        window.m_collapsedPressure.clear();
        for (auto it = window.m_requestedDockVisibility.begin(); it != window.m_requestedDockVisibility.end(); ++it)
            it.value() = false;
        window.applyRequestedDockVisibility();
        for (auto* toolbar : window.findChildren<QToolBar*>()) toolbar->hide();
        window.statusBar()->hide();
        window.menuBar()->hide();
        window.m_fittedDockState.clear();
    }
    static void add(QC_ApplicationWindow& window, QDockWidget* dock) {
        window.m_requestedDockVisibility[dock->objectName()] = true;
        dock->installEventFilter(&window);
    }
    static void collapse(QC_ApplicationWindow& window, QDockWidget* dock) {
        window.collapseDockGroup({dock}, window.dockGroupKey(dock), dock, Qt::Vertical);
    }
    static QStringList collapsedGroups(QC_ApplicationWindow& window) { return window.m_autoCollapsedGroups; }
    static int surfaceBlocks(QC_ApplicationWindow& window, RS_Graphic& graphic) {
        lc::test::TestGraphicView view;
        view.setDocument(&graphic);
        window.m_blockWidget->setGraphicView(&view);
        const int count = window.maybeSurfaceBlocksDock(&graphic);
        window.m_blockWidget->setGraphicView(nullptr);
        return count;
    }
    static Workspace capture() {
        Workspace workspace;
        LC_WorkspacesManager().fillByState(workspace);
        return workspace;
    }
    static Workspace settingsRoundTrip(const Workspace& workspace) {
        LC_WorkspacesManager manager;
        manager.applyToSettings(workspace);
        Workspace restored;
        manager.fillBySettings(restored);
        return restored;
    }
    static Workspace fileRoundTrip(const Workspace& workspace, bool legacy) {
        LC_WorkspacesManager writer;
        writer.m_workspacesList.append(new Workspace(workspace));
        writer.saveWorkspaces();
        if (legacy) {
            QFile file(writer.getWorkspacesFileName());
            REQUIRE(file.open(QIODevice::ReadOnly));
            auto root = QJsonDocument::fromJson(file.readAll()).object();
            file.close();
            auto entries = root["workspaces"].toArray();
            auto entry = entries[0].toObject();
            entry.remove("dockVisibility");
            entries[0] = entry;
            root["workspaces"] = entries;
            REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            REQUIRE(file.write(QJsonDocument(root).toJson()) > 0);
        }
        LC_WorkspacesManager reader;
        reader.loadWorkspaces();
        REQUIRE(reader.m_workspacesList.size() == 1);
        return *reader.m_workspacesList.first();
    }
};

namespace {
std::unique_ptr<QC_ApplicationWindow>* testWindowOwner = nullptr;

class DockWindowCleanup final : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;
    void testRunEnded(const Catch::TestRunStats&) override {
        // Match main(): destroy widgets before Qt's static resources are torn down.
        if (testWindowOwner) testWindowOwner->reset();
    }
};

CATCH_REGISTER_LISTENER(DockWindowCleanup)

void settle(int milliseconds = 250) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

QC_ApplicationWindow& testWindow() {
    REQUIRE(lc::test::application() != nullptr);
    REQUIRE(lc::test::SettingsIsolation::isActive());
    static bool initialized = [] {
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
    if (!testWindowOwner) testWindowOwner = &QC_ApplicationWindow::getAppWindow();
    else {
        testWindowOwner->reset();
        testWindowOwner->reset(LC_DockLayoutTestAccess::createWindow());
    }
    return **testWindowOwner;
}

struct DockFixture {
    QC_ApplicationWindow& window {testWindow()};
    QList<QWidget*> extras;
    DockFixture() {
        window.resize(700, 500);
        window.prepareWindowForShow();
        window.show();
        settle();
    }
    ~DockFixture() {
        window.hide();
        for (QWidget* widget : extras) delete widget;
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    void isolate() { LC_DockLayoutTestAccess::isolate(window); }
    QDockWidget* addDock(const QString& name, QSize minimum = QSize(150, 60)) {
        auto* dock = new QDockWidget(name, &window);
        dock->setObjectName(name);
        auto* content = new QWidget(dock);
        content->setMinimumSize(minimum);
        dock->setWidget(content);
        window.addDockWidget(Qt::RightDockWidgetArea, dock);
        LC_DockLayoutTestAccess::add(window, dock);
        extras.append(dock);
        return dock;
    }
};

// A window as main() builds it on the first start, shown at a realistic size. The offscreen
// platform has an 800x600 screen unless given a larger one: run these tests with
// QT_QPA_PLATFORM=offscreen:configfile=librecad/src/ui/main/tests/lc_docklayout_screen.json
struct FirstStart {
    QC_ApplicationWindow& window {testWindow()};
    ~FirstStart() { window.hide(); }
    void show(QSize size, bool maximized = false) {
        window.prepareWindowForShow();
        window.resize(size);
        if (maximized) window.showMaximized();
        else window.show();
        settle();
    }
    QDockWidget* dock(const char* name) {
        auto* dock = window.findChild<QDockWidget*>(name);
        REQUIRE(dock != nullptr);
        return dock;
    }
    bool shown(QDockWidget* dock) const {
        return !dock->isHidden() && window.rect().intersects(dock->geometry());
    }
    int rightStrip() const { return window.width() - window.centralWidget()->geometry().right() - 1; }
};

void requireScreen(QSize size) {
    REQUIRE(lc::test::application() != nullptr);
    const QScreen* screen = QGuiApplication::primaryScreen();
    REQUIRE(screen != nullptr);
    const QSize available = screen->availableGeometry().size();
    if (available.width() < size.width() + 8 || available.height() < size.height() + 8)
        SKIP("needs a screen larger than " << size.width() << 'x' << size.height()
             << ", see lc_docklayout_screen.json");
}

void checkDefaultRightDocks(FirstStart& start) {
    auto& window = start.window;
    INFO("window=" << window.width() << 'x' << window.height()
         << " canvas=" << window.getMdiArea()->width() << 'x' << window.getMdiArea()->height()
         << " strip=" << start.rightStrip()
         << " collapsed=" << LC_DockLayoutTestAccess::collapsedGroups(window).join(',').toStdString());
    CHECK(start.shown(start.dock("layer_dockwidget")));
    CHECK(start.shown(start.dock("command_dockwidget")));
    CHECK(LC_DockLayoutTestAccess::collapsedGroups(window).isEmpty());
    CHECK(start.rightStrip() * 4 <= window.width());
    CHECK(window.getMdiArea()->width() >= 480);
    CHECK(window.getMdiArea()->height() >= 320);
}

QStringList tabOrder(QC_ApplicationWindow& window, const QString& first, const QString& second) {
    for (auto* bar : window.findChildren<QTabBar*>()) {
        QStringList names;
        for (int i = 0; i < bar->count(); ++i) {
            if (bar->tabText(i) == first || bar->tabText(i) == second) names.append(bar->tabText(i));
        }
        if (names.size() == 2) return names;
    }
    return {};
}
}

TEST_CASE("Print does not inherit the print preview checked state", "[.gui][printing][issue3105]") {
    DockFixture fixture;
    REQUIRE(fixture.window.getCurrentMDIWindow() == nullptr);
    QAction* print = fixture.window.getAction("FilePrint");
    QAction* preview = fixture.window.getAction("FilePrintPreview");
    REQUIRE(print != nullptr);
    REQUIRE(preview != nullptr);
    print->setEnabled(true);

    QObject receiver;
    int triggered = 0;
    bool checked = true;
    QObject::connect(print, &QAction::triggered, &receiver, [&](bool value) {
        ++triggered;
        checked = value;
    });
    for (const bool active : {false, true, false, true}) {
        CAPTURE(active);
        fixture.window.printPreviewChanged(active);
        CHECK(preview->isChecked() == active);
        CHECK_FALSE(print->isCheckable());
        print->trigger();
        CHECK_FALSE(checked);
    }
    CHECK(triggered == 4);
}

TEST_CASE("Main window fits its available screen", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.resize(1600, 1024);
    window.prepareWindowForShow();
    settle();
    REQUIRE(window.windowHandle());
    CHECK(window.windowHandle()->screen()->availableGeometry().contains(window.frameGeometry()));
    CHECK(window.getMdiArea()->width() >= 480);
    CHECK(window.getMdiArea()->height() >= 320);
}

TEST_CASE("Draft toggling preserves the drawing title", "[.gui][draft][3018]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.slotFileNewFromDefaultTemplate();
    auto* mdi = window.getCurrentMDIWindow();
    REQUIRE(mdi != nullptr);
    auto* view = mdi->getGraphicView();
    REQUIRE(view != nullptr);
    auto* draft = window.getAction("ViewDraft");
    REQUIRE(draft != nullptr);
    REQUIRE(draft->isEnabled());
    window.slotViewDraft(false);
    const QString normalTitle = mdi->windowTitle();

    for (bool enabled : {true, false, true, false}) {
        draft->trigger();
        CHECK(view->isDraftMode() == enabled);
        CHECK(draft->isChecked() == enabled);
        const QString expectedTitle = enabled
            ? normalTitle + " [" + QC_ApplicationWindow::tr("Draft Mode") + "]" : normalTitle;
        CHECK(mdi->windowTitle() == expectedTitle);
        settle(0);
    }
}

TEST_CASE("Chinese UI translations preserve default keyboard shortcuts", "[gui][issue3135]") {
    REQUIRE(lc::test::application() != nullptr);
    const QVariant oldTranslations = RS_SETTINGS->getSettings()->value("/Paths/Translations");
    LC_SET_ONE("Paths", "Translations", QStringLiteral(LIBRECAD_TEST_TRANSLATION_DIR));

    const std::pair<const char*, QKeySequence> shortcuts[] = {
        {"DeselectAll", QKeySequence(Qt::CTRL | Qt::Key_K)},
        {"ViewGrid", QKeySequence(Qt::CTRL | Qt::Key_G)},
        {"ViewDraft", QKeySequence(Qt::CTRL | Qt::Key_D)},
        {"ViewStatusBar", QKeySequence(Qt::CTRL | Qt::Key_I)},
    };
    for (const QString& locale : {QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
        RS_SYSTEM->loadTranslation(locale, "en");
        DockFixture fixture;
        for (const auto& [actionName, expected] : shortcuts) {
            QAction* action = fixture.window.getAction(actionName);
            CHECK(action != nullptr);
            if (action != nullptr) {
                CHECK(action->shortcut() == expected);
            }
        }
    }

    RS_SYSTEM->loadTranslation("en", "en");
    const auto groupGuard = RS_SETTINGS->beginGroupGuard("Paths");
    if (oldTranslations.isValid()) {
        RS_SETTINGS->write("Translations", oldTranslations);
    }
    else {
        RS_SETTINGS->remove("Translations");
    }
}

// QObject::receivers() is protected; a member pointer formed through a subclass reaches it.
struct SignalReceivers : QObject {
    template <typename Signal>
    static int count(const QObject* sender, Signal signal) {
        const QByteArray signature = QByteArray::number(QSIGNAL_CODE) + QMetaMethod::fromSignal(signal).methodSignature();
        return (sender->*&SignalReceivers::receivers)(signature.constData());
    }
};

TEST_CASE("A replaced main window leaves no listeners on the settings", "[gui][settings-listeners]") {
    testWindow();
    const int options = SignalReceivers::count(RS_SETTINGS, &RS_Settings::optionsChanged);
    const int option = SignalReceivers::count(RS_SETTINGS, &RS_Settings::optionChanged);

    // destroys the window above and builds another
    testWindow();
    REQUIRE(SignalReceivers::count(RS_SETTINGS, &RS_Settings::optionsChanged) == options);
    REQUIRE(SignalReceivers::count(RS_SETTINGS, &RS_Settings::optionChanged) == option);
    // a listener left by the destroyed window crashed here
    RS_SETTINGS->emitOptionsChanged();
}

TEST_CASE("Save actions follow the drawing name after Save As", "[.gui][dock-window][1539]") {
    DockFixture fixture;
    auto& window = fixture.window;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    lc::test::SettingGuard useQtDialog(RS_SETTINGS, "Defaults", "UseQtFileOpenDialog");
    useQtDialog.set(true);
    window.slotFileNewFromDefaultTemplate();
    auto* mdi = window.getCurrentMDIWindow();
    REQUIRE(mdi != nullptr);
    REQUIRE(mdi->getGraphic() != nullptr);

    QString path = directory.filePath("first.dxf");
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (auto* fileDialog = qobject_cast<QFileDialog*>(dialog); fileDialog && !path.isEmpty()) {
            fileDialog->setFocus();
            fileDialog->selectFile(path);
            dialog->accept();
        }
        if (dialog->isVisible()) dialog->reject();
    });
    driver.start(10);

    auto* menu = window.menuBar()->findChild<QMenu*>("file_menu");
    auto* toolbar = window.findChild<QToolBar*>("file_toolbar");
    REQUIRE(menu != nullptr);
    REQUIRE(toolbar != nullptr);
    lc::test::SettingGuard hints(RS_SETTINGS, "Appearance", "ShowKeyboardShortcutsInTooltips");
    const QMap<QString, QAction*> actions{{"FileSave", window.getAction("FileSave")},
                                         {"FileSaveAs", window.getAction("FileSaveAs")}};
    for (auto* action : actions) {
        REQUIRE(action != nullptr);
        REQUIRE(menu->actions().contains(action));
        REQUIRE(toolbar->widgetForAction(action) != nullptr);
    }
    auto showHints = [&](bool enabled) {
        hints.set(enabled);
        LC_ShortcutsManager{}.updateActionTooltips(actions);
    };
    showHints(true);
    auto checkName = [&](const QString& name, bool withHints = true) {
        CAPTURE(name);
        REQUIRE(mdi->getFileName() == directory.filePath(name));
        REQUIRE(QFileInfo::exists(mdi->getFileName()));
        for (const auto* id : {"FileSave", "FileSaveAs"}) {
            CAPTURE(id);
            auto* action = window.getAction(id);
            REQUIRE(action != nullptr);
            CHECK(action->text().contains(QString(name).replace("&", "&&")));
            CHECK(LC_ShortcutsManager::getPlainActionToolTip(action).contains(name));
            const QString tip = toolbar->widgetForAction(action)->toolTip();
            CHECK(tip == action->toolTip());
            const QString shown = Qt::mightBeRichText(tip) ? QTextDocumentFragment::fromHtml(tip).toPlainText() : tip;
            CHECK(shown.contains(name));
            if (!action->shortcut().isEmpty()) {
                CHECK(shown.contains(action->shortcut().toString(QKeySequence::NativeText)) == withHints);
            }
        }
    };

    mdi->getGraphic()->setModified(true);
    actions.value("FileSave")->trigger();
    checkName("first.dxf");

    const QString second = QStringLiteral("R&D...rev…2.dxf");
    path = directory.filePath(second);
    mdi->getGraphic()->setModified(true);
    actions.value("FileSaveAs")->trigger();
    checkName(second);
    CHECK_FALSE(window.getAction("FileSave")->isEnabled());

    for (int pass = 0; pass < 2; ++pass) {
        showHints(false);
        checkName(second, false);
    }
    showHints(true);
    checkName(second);

    path.clear(); // Cancel the next Save As.
    actions.value("FileSaveAs")->trigger();
    checkName(second);

    auto* save = window.getAction("FileSave");
    // The next Save must still target the renamed drawing after a cancelled Save As.
    mdi->getGraphic()->setModified(true);
    REQUIRE(save->isEnabled());
    save->trigger();
    CHECK_FALSE(mdi->isModified());
    checkName(second);

    const auto key = save->shortcut();
    REQUIRE_FALSE(key.isEmpty());
    save->setShortcut({});
    showHints(true);
    CHECK_FALSE(save->toolTip().contains(key.toString(QKeySequence::NativeText)));
    save->setShortcut(key);
    showHints(true);
    checkName(second);

#ifndef Q_OS_WIN
    // On Unix, a filename can look like HTML to Qt.
    const QString tagged = QStringLiteral("A<b>rev.dxf");
    path = directory.filePath(tagged);
    showHints(false);
    mdi->getGraphic()->setModified(true);
    actions.value("FileSaveAs")->trigger();
    checkName(tagged, false);
    showHints(true);
    checkName(tagged);
    showHints(false);
    checkName(tagged, false);
#endif
}

TEST_CASE("Shortcut hints preserve an action's rich tooltip", "[.gui][dock-window][1539]") {
    (void)lc::test::application();
    lc::test::SettingGuard hints(RS_SETTINGS, "Appearance", "ShowKeyboardShortcutsInTooltips");
    QAction action;
    action.setShortcut(QKeySequence::Copy);
    const QString original = QStringLiteral("<b>Copy</b> &amp; paste");
    action.setToolTip(original);
    const QMap<QString, QAction*> actions{{"Copy", &action}};
    hints.set(true);
    LC_ShortcutsManager{}.updateActionTooltips(actions);
    const auto displayed = QTextDocumentFragment::fromHtml(action.toolTip()).toPlainText();
    CHECK(displayed.startsWith("Copy & paste"));
    CHECK(displayed.contains(action.shortcut().toString(QKeySequence::NativeText)));
    hints.set(false);
    LC_ShortcutsManager{}.updateActionTooltips(actions);
    CHECK(action.toolTip() == original);
}

TEST_CASE("Opening a drawing keeps its saved current layer", "[.gui][dock-window][saved-current-layer]") {
    DockFixture fixture;
    auto& window = fixture.window;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    for (const int flags : {0, 4, 1, 5}) {
        CAPTURE(flags);
        const QString fileName = directory.filePath(QString("layer-%1.dxf").arg(flags));
        QFile file(fileName);
        REQUIRE(file.open(QIODevice::WriteOnly));
        const QByteArray dxf =
            "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1021\n9\n$CLAYER\n8\nSaved\n"
            "0\nENDSEC\n0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n2\n"
            "0\nLAYER\n5\n10\n2\n0\n70\n0\n62\n7\n6\nCONTINUOUS\n"
            "0\nLAYER\n5\n11\n2\nSaved\n70\n" + QByteArray::number(flags) +
            "\n62\n1\n6\nCONTINUOUS\n0\nENDTAB\n0\nENDSEC\n"
            "0\nSECTION\n2\nENTITIES\n0\nLINE\n5\n20\n8\nSaved\n"
            "10\n0\n20\n0\n11\n10\n21\n0\n0\nENDSEC\n0\nEOF\n";
        REQUIRE(file.write(dxf) == dxf.size());
        file.close();

        window.openFile(fileName);
        settle(0);
        auto* mdi = window.getCurrentMDIWindow();
        REQUIRE(mdi != nullptr);
        auto* graphic = mdi->getGraphic();
        REQUIRE(graphic != nullptr);
        // a hidden saved current layer stays current (#3229); a locked one cannot be current, so the
        // first layer that is shown and not locked is
        auto* saved = graphic->findLayer("Saved");
        REQUIRE(saved != nullptr);
        CHECK(saved->isLocked() == bool(flags & 4));
        CHECK(saved->isFrozen() == bool(flags & 1));
        const bool locked = flags & 4;
        auto* expected = locked ? graphic->findLayer("0") : saved;
        REQUIRE(expected != nullptr);
        CHECK(graphic->getActiveLayer() == expected);

        // the status bar names the current layer and shows an icon for each state it is in
        auto* label = window.findChild<QLabel*>("lActiveLayerName");
        REQUIRE(label != nullptr);
        CHECK(label->text().toStdString() == expected->getName().toStdString());
        auto* name = window.findChild<QG_ActiveLayerName*>();
        REQUIRE(name != nullptr);
        CHECK(name->hiddenIcon()->isVisibleTo(name) == (!locked && bool(flags & 1)));
        CHECK_FALSE(name->lockedIcon()->isVisibleTo(name));

        auto* widget = window.findChild<QG_LayerWidget*>();
        REQUIRE(widget != nullptr);
        auto* table = widget->findChild<QTableView*>();
        REQUIRE(table != nullptr);
        auto* model = dynamic_cast<QG_LayerModel*>(table->model());
        REQUIRE(model != nullptr);
        CHECK(model->getActiveLayer() == expected);
        CHECK(table->currentIndex().row() == model->getIndex(expected).row());
        CHECK_FALSE(graphic->isModified());
    }
}

TEST_CASE("Lock all layers and Toggle layer lock are disabled when the lock would be refused",
          "[.gui][dock-window][layers][3229]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.slotFileNewFromDefaultTemplate();
    settle(0);
    auto* mdi = window.getCurrentMDIWindow();
    REQUIRE(mdi != nullptr);
    auto* graphic = mdi->getGraphic();
    REQUIRE(graphic != nullptr);
    QAction* lockAll = window.getAction("LayersLockAll");
    QAction* toggleLock = window.getAction("LayersToggleLock");
    REQUIRE(lockAll != nullptr);
    REQUIRE(toggleLock != nullptr);

    // a new drawing has layer "0" alone, and it is current: locking it would be refused. Activating
    // a drawing window enables the layer actions with the print preview ones, which must not
    // override that.
    REQUIRE(graphic->countLayers() == 1);
    CHECK_FALSE(lockAll->isEnabled());
    CHECK_FALSE(toggleLock->isEnabled());

    // another layer that is not locked takes the current layer's place when it is locked
    graphic->addLayer(new RS_Layer(QStringLiteral("Walls")));
    settle(0);
    CHECK(lockAll->isEnabled());
    CHECK(toggleLock->isEnabled());

    // and a window activated again keeps them as the layers say
    graphic->findLayer(QStringLiteral("Walls"))->lock(true);
    LC_DockLayoutTestAccess::activate(window, mdi);
    CHECK(lockAll->isEnabled() == graphic->getLayerList()->canLockAll());
    CHECK(toggleLock->isEnabled() == graphic->getLayerList()->canToggleLockOfSelection());
}

TEST_CASE("Legacy UTF-8 recovery has a separate File menu action", "[.gui][legacy-utf8-ui]") {
    DockFixture fixture;
    auto& window = fixture.window;
    auto* ordinary = window.getAction("FileOpen");
    auto* recovery = window.getAction("FileOpenLegacyLibreCadUtf8");
    REQUIRE(ordinary != nullptr);
    REQUIRE(recovery != nullptr);
    CHECK(ordinary != recovery);
    CHECK(ordinary->shortcuts().contains(QKeySequence(QKeySequence::Open)));
    CHECK(recovery->shortcuts().isEmpty());
    CHECK_FALSE(recovery->isCheckable());
    bool besideOrdinaryOpen = false;
    for (auto* topLevel : window.menuBar()->actions()) {
        if (auto* menu = topLevel->menu()) {
            const auto actions = menu->actions();
            const int index = actions.indexOf(ordinary);
            if (index >= 0)
                besideOrdinaryOpen = actions.value(index + 1) == recovery;
        }
    }
    CHECK(besideOrdinaryOpen);
}

TEST_CASE("Line Types and Dimension Styles open their own tabs in Drawing Preferences",
          "[gui][linetype][options-menu]") {
    DockFixture fixture;
    auto& window = fixture.window;
    QAction* drawingPreferences = window.getAction("OptionsDrawing");
    QAction* lineTypes = window.getAction("LineTypes");
    QAction* dimStyles = window.getAction("DimStyles");
    REQUIRE(drawingPreferences != nullptr);
    REQUIRE(lineTypes != nullptr);
    REQUIRE(dimStyles != nullptr);
    CHECK_FALSE(lineTypes->isCheckable());
    const int iconSize = window.style()->pixelMetric(QStyle::PM_SmallIconSize);
    for (const QAction* action : {drawingPreferences, lineTypes}) {
        CAPTURE(action->objectName().toStdString());
        const QPixmap drawn = action->icon().pixmap(iconSize);
        REQUIRE_FALSE(drawn.isNull());
        CHECK(drawn.width() == drawn.height());
    }
    CHECK(lineTypes->icon().pixmap(iconSize).toImage() ==
          QIcon(QStringLiteral(":/icons/line_types.lci")).pixmap(iconSize).toImage());
    const auto followsDrawingPreferences = [&](const QMenu& menu) {
        const auto actions = menu.actions();
        const int index = actions.indexOf(drawingPreferences);
        return index >= 0 && actions.value(index + 1) == lineTypes;
    };
    int menusListingIt = 0;
    for (auto* topLevel : window.menuBar()->actions()) {
        if (topLevel->menu() != nullptr && followsDrawingPreferences(*topLevel->menu()))
            ++menusListingIt;
    }
    CHECK(menusListingIt == 1);

    // Each Drawing Preferences the action opens is closed at once; record the page in front.
    QStringList pagesShown;
    QTimer closeDialog;
    QObject::connect(&closeDialog, &QTimer::timeout, &window, [&pagesShown] {
        auto* dialog = qobject_cast<QG_DlgOptionsDrawing*>(QApplication::activeModalWidget());
        if (dialog == nullptr) return;
        const auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("tabWidget"));
        pagesShown << (tabs != nullptr && tabs->currentWidget() != nullptr ? tabs->currentWidget()->objectName()
                                                                             : QString());
        static_cast<QDialog*>(dialog)->reject();
    });
    closeDialog.start(10);

    // No drawing is open, as after a start whose files could not be opened: greyed, and
    // asking for the tab without a drawing opens nothing.
    REQUIRE(window.getCurrentMDIWindow() == nullptr);
    CHECK_FALSE(drawingPreferences->isEnabled());
    CHECK_FALSE(lineTypes->isEnabled());
    lineTypes->trigger();
    window.changeDrawingOptions(QG_DlgOptionsDrawing::kLineTypesTabIndex);
    settle(50);
    CHECK(pagesShown.isEmpty());

    window.slotFileNewFromDefaultTemplate();
    settle(0);
    QC_MDIWindow* drawing = window.getCurrentMDIWindow();
    REQUIRE(drawing != nullptr);
    CHECK(lineTypes->isEnabled());
    lineTypes->trigger();
    CHECK(pagesShown == QStringList{QStringLiteral("tabLineTypes")});
    dimStyles->trigger();
    CHECK(pagesShown == QStringList{QStringLiteral("tabLineTypes"), QStringLiteral("tabDims")});

    // the drawing's context menu, opened where there is no entity
    std::unique_ptr<QMenu> popup(LC_DockLayoutTestAccess::dimensionPopup(window, drawing->getGraphicView(), nullptr));
    REQUIRE(popup != nullptr);
    int submenusListingIt = 0;
    for (const auto* item : popup->actions()) {
        if (item->menu() != nullptr && followsDrawingPreferences(*item->menu()))
            ++submenusListingIt;
    }
    CHECK(submenusListingIt == 1);

    // Print preview greys it with Current Drawing Preferences, also once the preview is
    // activated again after the drawing, as a click on its tab does. The states are read
    // before events run: the offscreen MDI area may hand activation back to the drawing.
    window.slotFilePrintPreview(true);
    QC_MDIWindow* preview = drawing->getPrintPreview();
    REQUIRE(preview != nullptr);
    REQUIRE(preview->getGraphicView()->isPrintPreview());
    CHECK_FALSE(lineTypes->isEnabled());
    CHECK_FALSE(drawingPreferences->isEnabled());
    LC_DockLayoutTestAccess::activate(window, drawing);
    CHECK(lineTypes->isEnabled());
    LC_DockLayoutTestAccess::activate(window, preview);
    CHECK_FALSE(lineTypes->isEnabled());
    CHECK_FALSE(drawingPreferences->isEnabled());

    window.slotFilePrintPreview(false);
    settle(0);
    CHECK(lineTypes->isEnabled());

    closeDialog.stop();
    CHECK(pagesShown.size() == 2);
}

TEST_CASE("First-run maximization fits the available client area", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.prepareWindowForShow();
    window.showMaximized();
    settle();
    const QSize available = window.windowHandle()->screen()->availableGeometry().size();
    CHECK(window.isMaximized());
    CHECK(window.width() <= available.width());
    CHECK(window.height() <= available.height());
    CHECK(window.getMdiArea()->width() >= 480);
    CHECK(window.getMdiArea()->height() >= 320);
}

TEST_CASE("An overall 1024 by 768 window keeps a usable drawing area", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    const QSize frameMargins = window.frameGeometry().size() - window.size();
    INFO("initial minimum=" << window.minimumWidth() << 'x' << window.minimumHeight()
         << " frame=" << window.frameGeometry().width() << 'x' << window.frameGeometry().height());
    window.resize(QSize(1024, 768) - frameMargins);
    settle();
    INFO("fitted minimum=" << window.minimumWidth() << 'x' << window.minimumHeight()
         << " canvas=" << window.getMdiArea()->width() << 'x' << window.getMdiArea()->height());
    CHECK(window.frameGeometry().width() <= 1024);
    CHECK(window.frameGeometry().height() <= 768);
    CHECK(window.getMdiArea()->width() >= 480);
    CHECK(window.getMdiArea()->height() >= 320);
}

TEST_CASE("Window Zoom receives snap modifier changes through the main window", "[.gui][issue1999]") {
    DockFixture fixture;
    auto& window = fixture.window;
    lc::test::SettingGuard lines{RS_SETTINGS, "Appearance", "indicator_lines_state"};
    lines.set(true);
    window.slotFileNewFromDefaultTemplate();
    REQUIRE(window.getCurrentMDIWindow());
    auto* view = window.getCurrentMDIWindow()->getGraphicView();
    REQUIRE(view);
    auto* zoom = window.getAction("ZoomWindow");
    REQUIRE(zoom);
    zoom->trigger();
    REQUIRE(view->getCurrentAction());
    REQUIRE(view->getCurrentAction()->rtti() == RS2::ActionZoomWindow);

    const QPointF start(20, 20), end(90, 70);
    QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view, &press);
    QApplication::sendEvent(view, &move);
    auto* marker = view->getViewPort()->getOverlaysDrawablesContainer(RS2::Snapper);
    CHECK(marker->first() == nullptr);
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier);
    QApplication::sendEvent(&window, &down);
    CHECK(marker->first() != nullptr);
    QKeyEvent up(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier);
    QApplication::sendEvent(&window, &up);
    CHECK(marker->first() == nullptr);
}

TEST_CASE("Hiding Tool Options returns its keyboard input to the command line", "[.gui][dock-window][2629]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.resize(1600, 950);
    window.slotFileNewFromDefaultTemplate();
    REQUIRE(window.getCurrentMDIWindow());
    auto* view = window.getCurrentMDIWindow()->getGraphicView();
    REQUIRE(view);
    auto* options = window.findChild<QToolBar*>("tooloptions_toolbar");
    auto* dock = window.findChild<QDockWidget*>("command_dockwidget");
    REQUIRE(options);
    REQUIRE(dock);
    auto* input = dock->findChild<QLineEdit*>("leCommand");
    REQUIRE(input);
    window.requestDockVisible(dock);
    auto* field = new QLineEdit;
    options->addWidget(field);
    options->show();
    window.QWidget::activateWindow();
    settle();
    REQUIRE(input->isVisible());
    REQUIRE(input->isEnabled());

    SECTION("The next command reaches the drawing") {
        SECTION("Close the toolbar while editing a tool option") {
            field->setFocus();
            REQUIRE(field->hasFocus());
            options->close();
        }
        SECTION("Hide the toolbar from the menu") {
            SECTION("Editing a tool option") { field->setFocus(); REQUIRE(field->hasFocus()); }
            SECTION("Typing a command") { input->setFocus(); REQUIRE(input->hasFocus()); }
            SECTION("Drawing on the canvas") { view->setFocus(); REQUIRE(view->hasFocus()); }

            QMenu menu(&window);
            auto* toggle = options->toggleViewAction();
            menu.addAction(toggle);
            menu.popup(QPoint(20, 20));
            QCoreApplication::processEvents();
            menu.setActiveAction(toggle);
            QKeyEvent select(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(&menu, &select);
        }
        QCoreApplication::processEvents();
        REQUIRE(options->isHidden());
        REQUIRE(input->hasFocus());
        QKeyEvent line(QEvent::KeyPress, Qt::Key_L, Qt::NoModifier, "l");
        QCoreApplication::sendEvent(QApplication::focusWidget(), &line);
        REQUIRE(input->text() == "l");
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(QApplication::focusWidget(), &enter);
        REQUIRE(view->getCurrentAction());
        CHECK(view->getCurrentAction()->rtti() == RS2::ActionDrawLine);
    }

    SECTION("An unrelated editor keeps its input") {
        QLineEdit other(&window);
        other.show();
        other.setFocus();
        REQUIRE(other.hasFocus());
        options->hide();
        QCoreApplication::processEvents();
        CHECK(other.hasFocus());
    }

    SECTION("A hidden command line stays hidden") {
        dock->close();
        field->setFocus();
        REQUIRE(field->hasFocus());
        options->close();
        QCoreApplication::processEvents();
        CHECK(dock->isHidden());
        CHECK_FALSE(input->hasFocus());
    }
}

TEST_CASE("Command remains visible after moving into a disabled dock area", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.toggleBottomDockArea(false);
    auto* command = window.findChild<QDockWidget*>("command_dockwidget");
    REQUIRE(command);
    window.requestDockVisible(command);
    window.addDockWidget(Qt::BottomDockWidgetArea, command);
    CHECK(window.dockAreaRequested(Qt::BottomDockWidgetArea));
    window.slotFileNewFromDefaultTemplate();
    CHECK_FALSE(command->isHidden());
}

TEST_CASE("Fullscreen transition preserves a fitting dock", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto* dock = fixture.addDock("fullscreen_panel");
    settle();
    fixture.window.showFullScreen();
    settle(1500);
    INFO("fullscreen frame=" << fixture.window.width() << 'x' << fixture.window.height()
         << " canvas=" << fixture.window.getMdiArea()->width() << 'x' << fixture.window.getMdiArea()->height()
         << " dock=" << dock->width() << 'x' << dock->height());
    CHECK(fixture.window.isFullScreen());
    CHECK_FALSE(dock->isHidden());
    fixture.window.showNormal();
    settle(1500);
    CHECK_FALSE(dock->isHidden());
}

TEST_CASE("Split groups reclaim a shared column together", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto* first = fixture.addDock("split_first");
    auto* second = fixture.addDock("split_second");
    settle();
    fixture.window.resize(420, 500);
    settle();
    INFO("split frame=" << fixture.window.width() << 'x' << fixture.window.height()
         << " minimum=" << fixture.window.minimumWidth() << 'x' << fixture.window.minimumHeight()
         << " canvas=" << fixture.window.getMdiArea()->width() << 'x' << fixture.window.getMdiArea()->height());
    CHECK(first->isHidden());
    CHECK(second->isHidden());
    CHECK(fixture.window.getMdiArea()->width() >= 320);
}

TEST_CASE("Explicit priority cannot force oversized split panes beyond the screen", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    const QRect available = window.windowHandle()->screen()->availableGeometry();
    auto* first = fixture.addDock("oversized_first", QSize(available.width() + 100, 60));
    auto* second = fixture.addDock("oversized_second", QSize(available.width() + 100, 60));
    window.requestDockVisible(second);
    LC_DockLayoutTestAccess::fit(window);
    CHECK(first->isHidden());
    CHECK(second->isHidden());
    CHECK(available.contains(window.frameGeometry()));
    CHECK(window.requestedDockVisibility().value(second->objectName()));
}

TEST_CASE("Hiding a toolbar restores docks without growing the window", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* first = fixture.addDock("restore_first");
    auto* second = fixture.addDock("restore_second");
    auto* toolbar = new QToolBar(&window);
    toolbar->setObjectName("fixture_toolbar");
    toolbar->installEventFilter(&window);
    fixture.extras.append(toolbar);
    auto* content = new QWidget(toolbar);
    content->setFixedSize(170, 100);
    toolbar->addWidget(content);
    window.addToolBar(Qt::LeftToolBarArea, toolbar);
    toolbar->show();
    window.resize(760, 500);
    settle();
    REQUIRE(first->isHidden());
    REQUIRE(second->isHidden());
    const QSize size = window.size();
    toolbar->hide();
    settle();
    INFO("restored frame=" << window.width() << 'x' << window.height()
         << " canvas=" << window.getMdiArea()->width() << 'x' << window.getMdiArea()->height());
    CHECK(window.size() == size);
    CHECK_FALSE(first->isHidden());
    CHECK_FALSE(second->isHidden());
}

TEST_CASE("Saving intended docks does not change the effective geometry or layout", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* first = fixture.addDock("save_first", QSize(150, 400));
    fixture.addDock("save_second", QSize(150, 400));
    LC_DockLayoutTestAccess::collapse(window, first);
    window.resize(700, 500);
    settle();
    const QByteArray state = window.saveState();
    const QRect geometry = window.geometry();
    const auto requested = window.requestedDockVisibility();
    CHECK_FALSE(window.dockLayoutStateForSaving().isEmpty());
    settle();
    CHECK(window.geometry() == geometry);
    CHECK(window.saveState() == state);
    CHECK(window.requestedDockVisibility() == requested);
}

TEST_CASE("Area toggles preserve individually hidden dock choices", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* layers = window.findChild<QDockWidget*>("layer_dockwidget");
    auto* command = window.findChild<QDockWidget*>("command_dockwidget");
    REQUIRE(layers);
    REQUIRE(command);
    window.requestDockVisible(layers);
    window.requestDockVisible(command);
    command->close();
    const auto requested = window.requestedDockVisibility();
    window.toggleRightDockArea(false);
    CHECK(layers->isHidden());
    window.toggleRightDockArea(true);
    CHECK_FALSE(layers->isHidden());
    CHECK(command->isHidden());
    CHECK(window.requestedDockVisibility() == requested);
}

TEST_CASE("Collapsed tabs retain user order and selection", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* first = fixture.addDock("tab_first");
    auto* second = fixture.addDock("tab_second");
    window.tabifyDockWidget(first, second);
    fixture.addDock("tab_split");
    window.resize(760, 500);
    settle();
    for (auto* bar : window.findChildren<QTabBar*>()) {
        if (bar->count() == 2 && bar->tabText(0) == first->windowTitle()) bar->moveTab(0, 1);
    }
    second->raise();
    const QStringList intended = tabOrder(window, first->windowTitle(), second->windowTitle());
    REQUIRE(intended.size() == 2);
    window.resize(420, 500);
    settle();
    REQUIRE(first->isHidden());
    REQUIRE(second->isHidden());
    window.resize(760, 500);
    settle();
    CHECK_FALSE(first->isHidden());
    CHECK_FALSE(second->isHidden());
    CHECK(tabOrder(window, first->windowTitle(), second->windowTitle()) == intended);
    CHECK(second->isVisible());
}

TEST_CASE("Command focus and floating geometry survive deferred fitting", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.slotFocusCommandLine();
    settle();
    auto* command = window.findChild<QDockWidget*>("command_dockwidget");
    REQUIRE(command);
    CHECK_FALSE(command->isHidden());
    window.toggleFloatingDockwidgets(false);
    command->setFloating(true);
    command->move(-10000, -10000);
    settle();
    CHECK(window.floatingDocksRequested());
    CHECK_FALSE(command->isHidden());
    CHECK(command->windowHandle()->screen()->availableGeometry().contains(command->frameGeometry()));
}

TEST_CASE("Failed and legacy state restore preserve visibility intent", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    const QHash<int, bool> areas{{Qt::RightDockWidgetArea, true}};
    auto* layers = window.findChild<QDockWidget*>("layer_dockwidget");
    REQUIRE(layers);
    window.requestDockVisible(layers);
    layers->hide();
    const QByteArray legacy = window.saveState();
    window.restoreDockLayout({}, false, areas, legacy);
    CHECK_FALSE(window.requestedDockVisibility().value(layers->objectName()));
    window.restoreDockLayout({{"unknown_dock", true}}, true, areas, QByteArray("invalid"));
    CHECK_FALSE(window.requestedDockVisibility().contains("unknown_dock"));
    CHECK(window.requestedDockVisibility().value(layers->objectName()));
    CHECK_FALSE(layers->isHidden());
}

TEST_CASE("Blocks auto-surfacing enables its disabled dock area", "[.gui][dock-window]") {
    DockFixture fixture;
    auto& window = fixture.window;
    window.toggleRightDockArea(false);
    RS_Graphic graphic;
    auto* block = new RS_Block(&graphic, RS_BlockData("fixture block", RS_Vector{0, 0}, false));
    block->addEntity(new RS_Line(block, RS_LineData(RS_Vector{0, 0}, RS_Vector{1, 0})));
    graphic.addBlock(block);
    CHECK(LC_DockLayoutTestAccess::surfaceBlocks(window, graphic) == 1);
    CHECK(window.dockAreaRequested(Qt::RightDockWidgetArea));
    auto* dock = window.findChild<QDockWidget*>("block_dockwidget");
    REQUIRE(dock);
    CHECK(window.requestedDockVisibility().value(dock->objectName()));
    CHECK_FALSE(dock->isHidden());
}

TEST_CASE("Temporary toolbar wrapping is not persisted or left mutated by saving", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    QToolBar* second = nullptr;
    for (int i = 0; i < 2; ++i) {
        auto* toolbar = new QToolBar(&window);
        toolbar->setObjectName(QString("bottom_fixture_%1").arg(i));
        toolbar->installEventFilter(&window);
        fixture.extras.append(toolbar);
        auto* content = new QWidget(toolbar);
        content->setFixedSize(280, 20);
        toolbar->addWidget(content);
        window.addToolBar(Qt::BottomToolBarArea, toolbar);
        toolbar->show();
        second = toolbar;
    }
    window.resize(420, 500);
    settle();
    REQUIRE(window.toolBarBreak(second));
    const auto state = window.saveState();
    const auto geometry = window.geometry();
    const auto intended = window.dockLayoutStateForSaving();
    CHECK(intended != state);
    settle();
    CHECK(window.saveState() == state);
    CHECK(window.geometry() == geometry);
    CHECK(window.toolBarBreak(second));
}

TEST_CASE("Bottom toolbar wrapping follows the user's reordered layout", "[.gui][dock-window]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    SECTION("left to right") { window.setLayoutDirection(Qt::LeftToRight); }
    SECTION("right to left") { window.setLayoutDirection(Qt::RightToLeft); }
    QList<QToolBar*> toolbars;
    for (int i = 0; i < 3; ++i) {
        auto* toolbar = new QToolBar(&window);
        toolbar->setObjectName(QString("reordered_toolbar_%1").arg(i));
        toolbar->installEventFilter(&window);
        fixture.extras.append(toolbar);
        auto* content = new QWidget(toolbar);
        content->setFixedSize(260, 20);
        toolbar->addWidget(content);
        window.addToolBar(Qt::BottomToolBarArea, toolbar);
        toolbar->show();
        toolbars.append(toolbar);
    }
    window.insertToolBar(toolbars.first(), toolbars.last());
    settle();
    window.resize(500, 500);
    settle();
    QStringList itemOrder;
    for (int i = 0; i < window.layout()->count(); ++i) {
        if (auto* toolbar = qobject_cast<QToolBar*>(window.layout()->itemAt(i)->widget()))
            itemOrder.append(toolbar->objectName());
    }
    INFO("Qt toolbar item order: " << qPrintable(itemOrder.join(',')));
    CHECK_FALSE(window.toolBarBreak(toolbars.last()));
    CHECK(window.toolBarBreak(toolbars.first()));
    CHECK(window.toolBarBreak(toolbars[1]));
    CHECK(window.layout()->minimumSize().width() <= window.width());
}

TEST_CASE("Named and global workspaces round-trip requested dock preferences", "[.gui][dock-window]") {
    DockFixture fixture;
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    {
        auto paths = RS_SETTINGS->beginGroupGuard("Paths");
        RS_SETTINGS->writeEntry("OtherSettingsDir", directory.path());
    }
    auto workspace = LC_DockLayoutTestAccess::capture();
    workspace.name = "dock regression";
    workspace.windowWidth = 777;
    workspace.windowHeight = 444;
    workspace.dockAreaBottomActive = false;
    workspace.docAreaFloatingActive = true;
    workspace.dockVisibility["layer_dockwidget"] = true;
    workspace.dockVisibility["command_dockwidget"] = false;
    const auto settings = LC_DockLayoutTestAccess::settingsRoundTrip(workspace);
    CHECK(settings.hasDockVisibility);
    CHECK(settings.dockVisibility == workspace.dockVisibility);
    CHECK(settings.windowWidth == 777);
    CHECK(settings.windowHeight == 444);
    const auto named = LC_DockLayoutTestAccess::fileRoundTrip(workspace, false);
    CHECK(named.hasDockVisibility);
    CHECK(named.dockVisibility == workspace.dockVisibility);
    CHECK(named.windowWidth == 777);
    CHECK(named.windowHeight == 444);
    CHECK(named.docAreaFloatingActive);
    CHECK_FALSE(named.dockAreaBottomActive);
    const auto legacy = LC_DockLayoutTestAccess::fileRoundTrip(workspace, true);
    CHECK_FALSE(legacy.hasDockVisibility);
    CHECK(legacy.windowWidth == 777);
    CHECK(legacy.windowHeight == 444);
    {
        auto paths = RS_SETTINGS->beginGroupGuard("Paths");
        RS_SETTINGS->writeEntry("OtherSettingsDir", lc::test::SettingsIsolation::directory());
    }
}

TEST_CASE("A first start shows the Layer List and the Command Line beside the drawing",
          "[.gui][dock-window][first-start]") {
    for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
        CAPTURE(size.width(), size.height());
        requireScreen(size);
        FirstStart start;
        start.show(size);
        checkDefaultRightDocks(start);
    }
    requireScreen({1280, 720});
    FirstStart start;
    start.show({1280, 720}, true);
    CHECK(start.window.isMaximized());
    checkDefaultRightDocks(start);
}

TEST_CASE("A saved window geometry does not skip the first-start dock widths", "[.gui][dock-window][first-start]") {
    for (const QSize size : {QSize(1366, 768), QSize(1920, 1080)}) {
        CAPTURE(size.width(), size.height());
        requireScreen(size);
        // As in a profile copied from 2.2.x: the geometry is there, the dock layout is not restored.
        LC_SET_ONE("Geometry", "WindowGeometry", QString("AA=="));
        FirstStart start;
        {
            const auto geometry = RS_SETTINGS->beginGroupGuard("Geometry");
            RS_SETTINGS->remove("WindowGeometry");
        }
        for (QDockWidget* dock : start.window.findChildren<QDockWidget*>()) {
            if (start.window.dockWidgetArea(dock) == Qt::RightDockWidgetArea) {
                CAPTURE(dock->objectName().toStdString());
                CHECK(dock->width() <= 390);
            }
        }
        start.show(size);
        checkDefaultRightDocks(start);
    }
}

TEST_CASE("First-start dock widths follow the window until the user sizes the docks",
          "[.gui][dock-window][first-start]") {
    requireScreen({1920, 1080});
    FirstStart start;
    auto& window = start.window;
    start.show({1280, 720});
    const int small = start.rightStrip();
    window.resize(1920, 1080);
    settle();
    INFO("strips " << small << " then " << start.rightStrip());
    CHECK(start.rightStrip() > small);
    checkDefaultRightDocks(start);

    window.resizeDocks({start.dock("layer_dockwidget")}, {500}, Qt::Horizontal);
    settle();
    const int chosen = start.rightStrip();
    CHECK(chosen > 480);
    window.resize(1600, 900);
    settle();
    CHECK(start.rightStrip() == chosen);
}

TEST_CASE("Narrowing the window shrinks the right docks by the tab on screen", "[.gui][dock-window][first-start]") {
    requireScreen({1920, 1080});
    FirstStart start;
    auto& window = start.window;
    start.show({1920, 1080});
    start.dock("command_dockwidget")->close();
    // The Pens Palette is the first of its group and keeps the width it had when it was last on screen.
    auto* palette = start.dock("pen_palette_dockwidget");
    auto* layers = start.dock("layer_dockwidget");
    palette->raise();
    settle();
    window.resizeDocks({palette}, {1100}, Qt::Horizontal);
    settle();
    layers->raise();
    settle();
    window.resizeDocks({layers}, {360}, Qt::Horizontal);
    settle();
    INFO("palette=" << palette->width() << " layers=" << layers->width());
    REQUIRE_FALSE(start.shown(palette));
    REQUIRE(palette->width() > 900);
    REQUIRE(layers->width() - layers->minimumSizeHint().width() > 20);
    // 10 pixels too narrow for the drawing area beside the docks as they are
    window.resize(window.width() - window.getMdiArea()->width() + 480 - 10, window.height());
    settle();
    INFO("canvas=" << window.getMdiArea()->width() << " strip=" << start.rightStrip()
         << " collapsed=" << LC_DockLayoutTestAccess::collapsedGroups(window).join(',').toStdString());
    CHECK(start.shown(layers));
    CHECK(LC_DockLayoutTestAccess::collapsedGroups(window).isEmpty());
    CHECK(window.getMdiArea()->width() >= 480);
}

TEST_CASE("A short window gives up the Command Line before the Layer List", "[.gui][dock-window][first-start]") {
    requireScreen({1366, 768});
    FirstStart start;
    start.show({1366, 460});
    INFO("collapsed=" << LC_DockLayoutTestAccess::collapsedGroups(start.window).join(',').toStdString());
    CHECK(start.shown(start.dock("layer_dockwidget")));
    CHECK_FALSE(start.shown(start.dock("command_dockwidget")));
    CHECK(start.window.layout()->minimumSize().height() <= start.window.height());
}

TEST_CASE("Docks hidden by a narrow first start come back at the first-start width",
          "[.gui][dock-window][first-start]") {
    requireScreen({1920, 1080});
    int expected = 0;
    {
        FirstStart start;
        start.show({1920, 1080});
        expected = start.rightStrip();
    }
    FirstStart start;
    start.show({700, 700});
    CHECK_FALSE(start.shown(start.dock("layer_dockwidget")));
    start.window.resize(1920, 1080);
    settle();
    checkDefaultRightDocks(start);
    CHECK(start.rightStrip() == expected);
}

TEST_CASE("A restored layout gets the first-start width only if its right docks are over-wide",
          "[.gui][dock-window][first-start]") {
    requireScreen({1920, 1080});
    const QHash<int, bool> areas{{Qt::RightDockWidgetArea, true}};
    for (const int saved : {1100, 560}) {
        CAPTURE(saved);
        QByteArray state;
        int savedStrip = 0;
        {
            FirstStart start;
            start.show({1920, 1080});
            start.window.resizeDocks({start.dock("layer_dockwidget")}, {saved}, Qt::Horizontal);
            settle();
            savedStrip = start.rightStrip();
            state = start.window.saveState();
        }
        FirstStart start;
        start.window.restoreDockLayout({}, false, areas, state);
        start.show({1920, 1080});
        INFO("saved strip=" << savedStrip << " restored strip=" << start.rightStrip());
        CHECK(start.shown(start.dock("layer_dockwidget")));
        if (5 * savedStrip > 2 * start.window.width()) CHECK(start.rightStrip() * 4 <= start.window.width());
        else CHECK(start.rightStrip() == savedStrip);
    }
}

TEST_CASE("Toggling the left dock area preserves custom group sizes", "[.gui][dock-window][3185]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    LC_DockLayoutTestAccess::showLeftPair(window);
    window.resize(796, 550);
    settle();
    auto* line = window.findChild<QDockWidget*>("dock_line");
    auto* circle = window.findChild<QDockWidget*>("dock_circle");
    REQUIRE(line != nullptr);
    REQUIRE(circle != nullptr);
    window.resizeDocks({line}, {260}, Qt::Horizontal);
    window.resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
    settle();
    const QSize lineSize = line->size();
    const QSize circleSize = circle->size();
    for (const bool viaDock : {false, true}) {
        CAPTURE(viaDock);
        window.toggleLeftDockArea(false);
        settle();
        if (viaDock) window.requestDockVisible(line);
        else window.toggleLeftDockArea(true);
        settle();
        CHECK(line->size() == lineSize);
        CHECK(circle->size() == circleSize);
    }
}

TEST_CASE("Tabbed dock groups retain their custom sizes and selection", "[.gui][dock-window][3185]") {
    const auto position = GENERATE(QTabWidget::North, QTabWidget::South, QTabWidget::West, QTabWidget::East);
    enum class Scenario { AreaToggle, HiddenWorkspace, MaximizedWorkspace };
    const auto scenario = GENERATE(Scenario::AreaToggle, Scenario::HiddenWorkspace, Scenario::MaximizedWorkspace);
    CAPTURE(int(position), int(scenario));
    const char* firstTab = scenario == Scenario::HiddenWorkspace ? "dock_line" : "dock_polyline";
    const char* secondTab = scenario == Scenario::HiddenWorkspace ? "dock_circle" : "dock_curve";
    LC_DockLayoutTestAccess::Workspace workspace;
    QSize firstSize, secondSize;
    const auto checkLayout = [&](QC_ApplicationWindow& window) {
        auto* first = window.findChild<QDockWidget*>(firstTab);
        auto* second = window.findChild<QDockWidget*>(secondTab);
        REQUIRE(first != nullptr);
        REQUIRE(second != nullptr);
        CAPTURE(first->width(), first->height(), firstSize.width(), firstSize.height(),
                second->width(), second->height(), secondSize.width(), secondSize.height());
        CHECK(window.rect().intersects(first->geometry()));
        CHECK(window.rect().intersects(second->geometry()));
        CHECK(first->size() == firstSize);
        CHECK(second->size() == secondSize);
        CHECK(window.dockAreaSizes().isEmpty());
    };
    {
        DockFixture fixture;
        fixture.isolate();
        auto& window = fixture.window;
        window.setTabPosition(Qt::LeftDockWidgetArea, position);
        LC_DockLayoutTestAccess::showLeftPair(window);
        auto* first = window.findChild<QDockWidget*>(firstTab);
        auto* second = window.findChild<QDockWidget*>(secondTab);
        REQUIRE(first != nullptr);
        REQUIRE(second != nullptr);
        window.requestDockVisible(window.findChild<QDockWidget*>("dock_polyline"));
        window.requestDockVisible(window.findChild<QDockWidget*>("dock_curve"));
        if (scenario == Scenario::MaximizedWorkspace) window.showMaximized();
        else window.resize(796, 550);
        first->raise();
        second->raise();
        settle();
        window.resizeDocks({first}, {260}, Qt::Horizontal);
        window.resizeDocks({first, second}, {140, 360}, Qt::Vertical);
        settle();
        firstSize = first->size();
        secondSize = second->size();
        REQUIRE(window.rect().intersects(first->geometry()));
        REQUIRE(window.rect().intersects(second->geometry()));
        if (scenario != Scenario::MaximizedWorkspace) {
            window.toggleLeftDockArea(false);
            settle();
        }
        if (scenario == Scenario::AreaToggle) {
            window.toggleLeftDockArea(true);
            settle();
            checkLayout(window);
            return;
        }
        workspace = LC_DockLayoutTestAccess::settingsRoundTrip(LC_DockLayoutTestAccess::capture());
        workspace.showMainMenu = false;
        workspace.showStatusBar = false;
    }

    FirstStart restored;
    restored.window.setTabPosition(Qt::LeftDockWidgetArea, position);
    LC_DockLayoutTestAccess::restoreWorkspace(workspace, restored.window);
    restored.window.show();
    settle();
    if (scenario == Scenario::HiddenWorkspace) {
        restored.window.toggleLeftDockArea(true);
        settle();
    } else {
        CHECK(restored.window.isMaximized());
    }
    checkLayout(restored.window);
}

TEST_CASE("Pending dock sizes follow a visible peer when the saved tab is hidden",
          "[.gui][dock-window][3185]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* saved = fixture.addDock("saved_tab");
    auto* peer = fixture.addDock("peer_tab");
    window.addDockWidget(Qt::LeftDockWidgetArea, saved);
    window.tabifyDockWidget(saved, peer);
    window.resize(796, 550);
    window.requestDockVisible(saved);
    window.requestDockVisible(peer);
    saved->raise();
    settle();
    window.resizeDocks({saved}, {260}, Qt::Horizontal);
    window.resizeDocks({saved}, {220}, Qt::Vertical);
    settle();
    const QSize savedSize = saved->size();

    window.toggleLeftDockArea(false);
    settle();
    window.resize(420, 400);
    window.toggleLeftDockArea(true);
    settle();
    CHECK(window.dockAreaSizes().contains(QString::number(int(Qt::LeftDockWidgetArea))));
    saved->toggleViewAction()->trigger();
    window.requestDockVisible(peer);
    settle();
    CHECK(saved->isHidden());
    CHECK_FALSE(peer->isHidden());

    window.resize(796, 550);
    settle();
    CHECK(peer->size() == savedSize);
    CHECK(window.dockAreaSizes().isEmpty());
}

TEST_CASE("A moved dock does not block a new area snapshot", "[.gui][dock-window][3185]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    auto* line = window.findChild<QDockWidget*>("dock_line");
    auto* circle = window.findChild<QDockWidget*>("dock_circle");
    REQUIRE(line != nullptr);
    REQUIRE(circle != nullptr);
    window.requestDockVisible(line);
    window.resize(796, 550);
    settle();
    window.toggleLeftDockArea(false);
    settle();
    REQUIRE_FALSE(window.dockAreaSizes().isEmpty());
    window.resize(600, 450);
    window.toggleLeftDockArea(true);
    settle();
    REQUIRE_FALSE(window.dockAreaSizes().isEmpty());

    window.addDockWidget(Qt::RightDockWidgetArea, line);
    window.resize(796, 550);
    settle();
    CHECK(window.dockAreaSizes().isEmpty());

    window.requestDockVisible(circle);
    settle();
    window.toggleLeftDockArea(false);
    settle();
    const QString leftKey = QString::number(int(Qt::LeftDockWidgetArea));
    CHECK(window.dockAreaSizes().value(leftKey).toMap().contains(circle->objectName()));
}

TEST_CASE("Hidden dock sizes survive workspace and settings restoration", "[.gui][dock-window][3185]") {
    LC_DockLayoutTestAccess::Workspace workspace;
    QSize lineSize, circleSize;
    {
        DockFixture fixture;
        fixture.isolate();
        auto& window = fixture.window;
        LC_DockLayoutTestAccess::showLeftPair(window);
        window.resize(796, 550);
        settle();
        auto* line = window.findChild<QDockWidget*>("dock_line");
        auto* circle = window.findChild<QDockWidget*>("dock_circle");
        REQUIRE(line != nullptr);
        REQUIRE(circle != nullptr);
        window.resizeDocks({line}, {260}, Qt::Horizontal);
        window.resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
        settle();
        lineSize = line->size();
        circleSize = circle->size();
        window.toggleLeftDockArea(false);
        settle();
        const auto saved = LC_DockLayoutTestAccess::capture();
        workspace = LC_DockLayoutTestAccess::settingsRoundTrip(saved);
        CHECK(workspace.dockAreaSizes == saved.dockAreaSizes);
        const auto file = LC_DockLayoutTestAccess::fileRoundTrip(saved, false);
        CHECK(file.dockAreaSizes == saved.dockAreaSizes);
        workspace.showMainMenu = false;
        workspace.showStatusBar = false;
    }
    FirstStart restored;
    LC_DockLayoutTestAccess::restoreWorkspace(workspace, restored.window);
    restored.window.show();
    settle();
    restored.window.toggleLeftDockArea(true);
    settle();
    CHECK(restored.dock("dock_line")->size() == lineSize);
    CHECK(restored.dock("dock_circle")->size() == circleSize);
}

TEST_CASE("Dock sizes survive reopening in a smaller window", "[.gui][dock-window][3185]") {
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    LC_DockLayoutTestAccess::showLeftPair(window);
    window.resize(796, 550);
    settle();
    auto* line = window.findChild<QDockWidget*>("dock_line");
    auto* circle = window.findChild<QDockWidget*>("dock_circle");
    REQUIRE(line != nullptr);
    REQUIRE(circle != nullptr);
    window.resizeDocks({line}, {260}, Qt::Horizontal);
    window.resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
    settle();
    const QSize lineSize = line->size();
    const QSize circleSize = circle->size();
    window.toggleLeftDockArea(false);
    settle();
    const QVariantMap savedSizes = window.dockAreaSizes();
    window.resize(420, 400);
    settle();
    window.toggleLeftDockArea(true);
    settle();
    CHECK(window.dockAreaSizes() == savedSizes);
    SECTION("Area stays open") {}
    SECTION("Area is hidden again before the window grows") {
        window.toggleLeftDockArea(false);
        settle();
        CHECK(window.dockAreaSizes() == savedSizes);
    }
    window.resize(796, 550);
    settle();
    if (!window.dockAreaRequested(Qt::LeftDockWidgetArea)) {
        window.toggleLeftDockArea(true);
        settle();
    }
    CHECK_FALSE(line->isHidden());
    CHECK_FALSE(circle->isHidden());
    CHECK(line->size() == lineSize);
    CHECK(circle->size() == circleSize);
    CHECK(window.dockAreaSizes().isEmpty());
}

TEST_CASE("Restoring dock sizes preserves changes in another area", "[.gui][dock-window][3185]") {
    requireScreen(QSize(1600, 900));
    DockFixture fixture;
    fixture.isolate();
    auto& window = fixture.window;
    LC_DockLayoutTestAccess::showLeftPair(window);
    auto* right = fixture.addDock("test_right_size");
    window.requestDockVisible(right);
    window.resize(1600, 900);
    settle();
    window.toggleLeftDockArea(false);
    settle();
    window.resizeDocks({right}, {480}, Qt::Horizontal);
    settle();
    const int width = right->width();
    window.toggleLeftDockArea(true);
    settle();
    CHECK(right->width() == width);
}

TEST_CASE("Pending dock sizes survive restarting in a smaller window", "[.gui][dock-window][3185]") {
    LC_DockLayoutTestAccess::Workspace workspace;
    QSize lineSize, circleSize;
    {
        DockFixture fixture;
        fixture.isolate();
        auto& window = fixture.window;
        LC_DockLayoutTestAccess::showLeftPair(window);
        window.resize(796, 550);
        settle();
        auto* line = window.findChild<QDockWidget*>("dock_line");
        auto* circle = window.findChild<QDockWidget*>("dock_circle");
        REQUIRE(line != nullptr);
        REQUIRE(circle != nullptr);
        window.resizeDocks({line}, {260}, Qt::Horizontal);
        window.resizeDocks({line, circle}, {140, 360}, Qt::Vertical);
        settle();
        lineSize = line->size();
        circleSize = circle->size();
        window.toggleLeftDockArea(false);
        window.resize(420, 400);
        settle();
        window.toggleLeftDockArea(true);
        settle();
        const auto saved = LC_DockLayoutTestAccess::capture();
        workspace = LC_DockLayoutTestAccess::settingsRoundTrip(saved);
        CHECK(workspace.dockAreaSizes == saved.dockAreaSizes);
        CHECK(LC_DockLayoutTestAccess::fileRoundTrip(saved, false).dockAreaSizes == saved.dockAreaSizes);
        workspace.showMainMenu = false;
        workspace.showStatusBar = false;
    }
    FirstStart restored;
    LC_DockLayoutTestAccess::restoreWorkspace(workspace, restored.window);
    restored.window.show();
    settle();
    restored.window.resize(796, 550);
    settle();
    CHECK(restored.dock("dock_line")->size() == lineSize);
    CHECK(restored.dock("dock_circle")->size() == circleSize);
}

TEST_CASE("Dimension popup restores temporary highlighting", "[gui][clipboard][popup]") {
    QC_ApplicationWindow& window = testWindow();
    QClipboard* clipboard = QApplication::clipboard();
    auto savedClipboard = std::make_unique<QMimeData>();
    if (const auto* current = clipboard->mimeData()) {
        for (const QString& format : current->formats()) savedClipboard->setData(format, current->data(format));
    }
    struct RestoreClipboard {
        QClipboard* clipboard;
        std::unique_ptr<QMimeData> saved;
        ~RestoreClipboard() { clipboard->setMimeData(saved.release()); }
    } restore{clipboard, std::move(savedClipboard)};
    struct TestGraphic : RS_Graphic { using RS_Undo::countUndoCycles; } graphic;
    graphic.initForNewDocument();
    LC_ActionContext context;
    QG_GraphicView view(nullptr, &graphic, &context);
    view.initView();
    RS_DimensionData data;
    data.definitionPoint = RS_Vector(0, 3);
    data.middleOfText = RS_Vector(5, 3);
    data.style = "Standard";
    data.text = "fixed label";
    auto* dimension = new RS_DimAligned(&graphic, data, {RS_Vector(0, 0), RS_Vector(10, 0)});
    auto* selected = new RS_Line(&graphic, RS_Vector(0, 0), RS_Vector(1, 0));
    graphic.addEntity(dimension);
    graphic.addEntity(selected);
    dimension->update();
    graphic.select(QList<RS_Entity*>{selected}, true);
    graphic.setModified(false);
    const auto entities = graphic.getEntityList();
    const auto children = dimension->getEntityList();
    const auto measurement = dimension->getMeasurement();
    const auto undoCount = graphic.countUndoCycles();
    const QString previousClipboard = clipboard->text();

    std::unique_ptr<QMenu> menu(LC_DockLayoutTestAccess::dimensionPopup(window, &view, dimension));
    REQUIRE(menu != nullptr);
    CHECK(clipboard->text() == previousClipboard);
    CHECK(selected->isSelected());
    CHECK(dimension->isSelected());
    int copyActions = 0;
    QAction* copyValue = nullptr;
    for (auto* action : menu->actions()) {
        if (action->text() == "Copy value" || action->text() == "Copy formatted") ++copyActions;
        if (action->text() == "Copy value") copyValue = action;
    }
    CHECK(copyActions == 2);
    REQUIRE(copyValue != nullptr);
    menu->popup(QPoint(20, 20));
    QCoreApplication::processEvents();
    menu->setActiveAction(copyValue);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(menu.get(), &enter);
    QCoreApplication::processEvents();
    CHECK_FALSE(menu->isVisible());
    CHECK(clipboard->text() == "10");
    CHECK(selected->isSelected());
    CHECK_FALSE(dimension->isSelected());
    CHECK_FALSE(graphic.isModified());
    CHECK(graphic.countUndoCycles() == undoCount);
    CHECK(graphic.getEntityList() == entities);
    CHECK(dimension->getEntityList() == children);
    CHECK(dimension->getMeasurement() == measurement);

    graphic.select(QList<RS_Entity*>{dimension}, true);
    menu.reset(LC_DockLayoutTestAccess::dimensionPopup(window, &view, dimension));
    REQUIRE(menu != nullptr);
    menu->popup(QPoint(20, 20));
    QCoreApplication::processEvents();
    menu->hide();
    QCoreApplication::processEvents();
    CHECK(dimension->isSelected());
    CHECK(selected->isSelected());
    dimension->setExtensionPoint2(RS_Vector(11, 0));
    dimension->update();
    CHECK(dimension->getMeasuredValueText() == "11");
}
